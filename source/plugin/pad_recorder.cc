// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/pad_recorder.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "engine/caught_pad.h"
#include "engine/engine.h"
#include "engine/pad_snapshot.h"
#include "plugin/ui_bridge.h"
#include "song/pad_track.h"
#include "song/pad_track_file.h"

namespace multivoicer {

namespace {

using Kind = PadEvent::Kind;
using Source = PadEvent::Source;

// A note this far from its event, in seconds, is still the same: hosts shift
// recordings by their latency.
constexpr double kTolerance = 0.15;

}  // namespace

void PadRecorder::Reset(Engine& engine, bool is_sustained) {
  engine_ = &engine;
  num_waiting_events_ = 0;
  is_playing_ = false;
  must_chase_ = false;
  replaces_clicks_ = false;
  pending_.is_on = false;
  pad_is_of_song_ = false;
  pad_is_mirrored_ = false;
  pedal_is_down_ = false;
  pedal_holds_pad_ = false;
  was_sustained_ = is_sustained;
  caught_again_ = false;
  clicked_until_ = 0;
  ForgetTranspose();
}

int64_t PadRecorder::Samples(float seconds) const {
  return static_cast<int64_t>(seconds * engine_->sample_rate());
}

bool PadRecorder::Records(Source source) const {
  return is_playing_ && (source == Source::kHost || is_recording_);
}

void PadRecorder::BeginBlock(bool is_recording) {
  lock_ = std::unique_lock<std::mutex>(track_.mutex(), std::try_to_lock);
  is_recording_ = is_recording;
}

void PadRecorder::EndBlock() {
  if (!lock_) return;
  FileEvents();
  StorePending(CatchEnd::kNone);
  if (is_playing_) EraseMissedEvents();
  num_catches_ = track_.NumCatches();
  lock_.unlock();
}

void PadRecorder::Start(double time, uint32_t pass) {
  StorePending(CatchEnd::kSong);
  is_playing_ = true;
  time_ = pass_begin_ = clicks_begin_ = time;
  pass_ = pass;
  replaces_clicks_ = false;
  pending_.is_on = false;
  chased_at_ = -1;
  pedal_is_down_ = pedal_holds_pad_ = false;
  must_chase_ = true;
}

void PadRecorder::Stop() {
  StorePending(CatchEnd::kSong);
  if (pad_is_of_song_) engine_->SetSustain(false);
  is_playing_ = false;
  pad_is_of_song_ = false;
  pending_.is_on = false;
  replaces_clicks_ = false;
  must_chase_ = false;
}

void PadRecorder::Chase() {
  must_chase_ = false;
  RestorePad();
  RestoreTranspose();
}

int PadRecorder::FindAwaitedChord(int index) const {
  const PadEvent& event = track_.event(index);
  if (event.kind != Kind::kLetGo || event.source != Source::kHost ||
      event.value == 0) {
    return -1;
  }
  int next = index + 1;
  while (next < track_.num_events() &&
         track_.event(next).kind == Kind::kTranspose) {
    next++;
  }
  if (next == track_.num_events()) return -1;
  const PadEvent& chord = track_.event(next);
  const bool is_chord = chord.kind == Kind::kCatch &&
                        chord.source == Source::kHost && chord.value != 0;
  return is_chord ? next : -1;
}

void PadRecorder::RestorePad() {
  int index = track_.FindPadBefore(pass_begin_ - 0.001);
  const int chord = index >= 0 ? FindAwaitedChord(index) : -1;
  if (chord >= 0) {
    // The vowel is there and waits. The host brings the chord, but not the
    // catch again.
    index = chord;
    track_.SetPass(chord, pass_);
  }

  if (index >= 0 && track_.event(index).kind == Kind::kCatch) {
    const PadEvent& event = track_.event(index);
    engine_->LoadPad(track_.snapshot(event.snapshot), chord >= 0);
    pad_is_of_song_ = true;
    pad_is_mirrored_ = event.source == Source::kHost;
    pedal_holds_pad_ = false;
    caught_at_ = engine_->now();
    chased_at_ = pass_begin_;
  } else if (pad_is_of_song_) {
    engine_->SetSustain(false);
    pad_is_of_song_ = false;
  }
}

void PadRecorder::RestoreTranspose() {
  const int index = track_.FindTransposeBefore(pass_begin_ - 0.001);
  if (index >= 0) {
    transpose_ = track_.event(index).value;
    transpose_is_of_song_ = true;
  } else if (transpose_is_of_song_) {
    ForgetTranspose();
  }
}

void PadRecorder::PlayClicks() {
  if (!lock_ || !is_playing_) return;
  for (int i = 0; i < track_.num_events();) {
    const PadEvent& event = track_.event(i);
    const bool is_due = event.source == Source::kClick &&
                        event.time >= clicks_begin_ &&
                        event.time <= time_ + 1e-9;
    if (is_due && replaces_clicks_) {
      track_.Erase(i);
      continue;
    }
    if (is_due) PlayClick(event);
    i++;
  }
  clicks_begin_ = std::nextafter(time_, kNever);
}

void PadRecorder::PlayClick(const PadEvent& event) {
  if (event.kind == Kind::kCatch) {
    engine_->LoadPad(track_.snapshot(event.snapshot), false);
    pad_is_of_song_ = true;
    pad_is_mirrored_ = false;
    pedal_holds_pad_ = false;
    caught_at_ = engine_->now();
    pending_.is_on = false;
  } else if (event.kind == Kind::kLetGo) {
    engine_->SetSustain(false);
    pending_.is_on = false;
  }
}

double PadRecorder::NextClick() const {
  if (!lock_ || !is_playing_) return kNever;
  for (int i = 0; i < track_.num_events(); i++) {
    const PadEvent& event = track_.event(i);
    if (event.source == Source::kClick && event.time >= clicks_begin_) {
      return event.time;
    }
  }
  return kNever;
}

void PadRecorder::FinishPiece() {
  if (!pending_.is_on || !pending_.waits_for_vowel ||
      engine_->pad().state() != PadState::kRinging) {
    return;
  }
  pending_.time = time_;
  pending_.is_late = true;
  pending_.waits_for_vowel = false;
}

void PadRecorder::TakeCommand(UiCommand command) {
  if (command != UiCommand::kNone) {
    clicked_until_ = engine_->now() + Samples(0.3f);
  }
  switch (command) {
    case UiCommand::kCatch:
      Catch(Source::kClick, false);
      break;
    case UiCommand::kLetGo:
      LetGo(Source::kClick);
      break;
    case UiCommand::kCatchAgain:
      Catch(Source::kClick, true);
      break;
    case UiCommand::kUseTransposeKnob:
      ForgetTranspose();
      break;
    case UiCommand::kClearPadTrack:
      must_clear_ = true;
      break;
    default:
      break;
  }
}

void PadRecorder::ClearIfAsked() {
  if (!must_clear_ || !lock_) return;
  track_.Clear();
  must_clear_ = false;
}

void PadRecorder::SetButtons(bool is_sustained, bool catches_again,
                             bool is_ignored) {
  if (!is_ignored && is_sustained != was_sustained_) SetSustain(is_sustained);
  was_sustained_ = is_sustained;

  if (!is_ignored && catches_again && !caught_again_ &&
      engine_->pad().is_on()) {
    Catch(is_playing_ && is_recording_ ? Source::kClick : Source::kHost, true);
  }
  caught_again_ = catches_again;
}

void PadRecorder::SetSustain(bool is_on) {
  // While recording this is stored as a click, since nothing else may remember
  // it. If the host then plays it by itself it was automation after all, and
  // from there on the event only mirrors it.
  if (is_playing_ && !is_recording_ && lock_ &&
      engine_->now() >= clicked_until_) {
    const int index = track_.Find(time_, is_on ? Kind::kCatch : Kind::kLetGo,
                                  Source::kClick, kTolerance);
    if (index >= 0) track_.GiveToHost(index, pass_);
  }

  const Source source =
      is_playing_ && is_recording_ ? Source::kClick : Source::kHost;
  if (is_on) {
    Catch(source, false);
  } else {
    LetGo(source);
  }
}

void PadRecorder::SetPad(float length_ms, bool follows_keys) {
  pad_length_ms_ = length_ms;
  const CaughtPad& pad = engine_->pad();
  if (!follows_keys && pad.follows_keys() && pad.is_on() && is_playing_ &&
      is_recording_ && pad.HasVoices()) {
    // It was stored without keys, since it followed them. Now it keeps these.
    pending_ = {true, time_, Source::kClick, false, false};
  }
  engine_->SetPadFollowsKeys(follows_keys);
}

void PadRecorder::SetPedal(bool is_down) {
  if (is_down && !pedal_is_down_) {
    const bool was_on = engine_->pad().is_on();
    if (chased_at_ >= 0 && time_ - chased_at_ < 0.06 && was_on) {
      // The host repeats a pedal that is held across the start. Its pad is
      // already back.
      pedal_holds_pad_ = true;
    } else if (Catch(Source::kHost, true)) {
      pedal_holds_pad_ = !was_on;
    }
  } else if (!is_down && pedal_holds_pad_) {
    LetGo(Source::kHost);
  }
  pedal_is_down_ = is_down;
}

void PadRecorder::NoteOn(int note, float velocity) {
  const CaughtPad& pad = engine_->pad();
  const bool waits = pad.is_open() && pad.first_key_at() < 0;
  engine_->NoteOn(note, velocity);
  if (waits && pad.first_key_at() >= 0) {
    pending_.time = time_;
    pending_.is_late = true;
  }
}

void PadRecorder::PlayTranspose(int semitones) {
  transpose_ = semitones;
  transpose_is_of_song_ = is_playing_;
  AddEvent(Kind::kTranspose, Source::kHost, semitones);
}

void PadRecorder::ForgetTranspose() {
  transpose_.reset();
  transpose_is_of_song_ = false;
}

bool PadRecorder::Catch(Source source, bool is_new) {
  const CaughtPad& pad = engine_->pad();
  if (pad.is_on() &&
      (!is_new || engine_->now() - caught_at_ < Samples(0.08f))) {
    return false;
  }
  pedal_holds_pad_ = false;
  caught_at_ = engine_->now();
  pad_is_of_song_ = is_playing_;
  pending_.is_on = false;
  if (source == Source::kClick && is_recording_) replaces_clicks_ = true;
  if (source == Source::kHost && RepeatCatch()) return true;

  // The old pad fades out under the new one.
  if (pad.is_on()) engine_->SetSustain(false);
  engine_->SetSustain(true);
  if (Records(source)) StartPending(source);
  pad_is_mirrored_ = source == Source::kHost;
  return true;
}

bool PadRecorder::RepeatCatch() {
  if (!is_playing_ || is_recording_ || !lock_) return false;
  const int index = track_.Find(time_, Kind::kCatch, Source::kHost, kTolerance);
  if (index < 0) return false;
  const PadSnapshot& snapshot = track_.snapshot(track_.event(index).snapshot);
  // If the chord was edited it is caught anew.
  if (!engine_->HoldsKeysOf(snapshot)) return false;
  engine_->LoadPad(snapshot, false);
  track_.SetPass(index, pass_);
  pad_is_mirrored_ = true;
  return true;
}

void PadRecorder::LetGo(Source source) {
  pedal_holds_pad_ = false;
  if (!engine_->pad().is_on()) return;
  if (source == Source::kClick && is_recording_) replaces_clicks_ = true;
  StorePending(CatchEnd::kLetGo);
  if (!pending_.is_on && Records(source)) AddEvent(Kind::kLetGo, source, 0);
  pending_.is_on = false;
  engine_->SetSustain(false);
}

void PadRecorder::StartPending(Source source) {
  const CaughtPad& pad = engine_->pad();
  const bool waits_for_vowel =
      source == Source::kClick && pad.state() == PadState::kArmed;
  pending_ = {true, time_, source, false, waits_for_vowel};
  if ((pad.is_open() && !pad.follows_keys()) || waits_for_vowel) {
    AddEvent(Kind::kLetGo, source, 1);
  }
}

bool PadRecorder::HasSucceeded(CatchEnd end) const {
  const CaughtPad& pad = engine_->pad();
  // However short a vowel was when it was let go, it rang.
  const bool has_vowel =
      pad.state() == PadState::kRinging ||
      (end == CatchEnd::kLetGo && pad.state() == PadState::kCatching);
  if (!has_vowel) return false;
  if (!pad.follows_keys() && !pad.HasVoices()) return false;
  if (end != CatchEnd::kNone) return true;

  // More keys may come.
  if (pad.is_open() && !pad.follows_keys()) return false;
  return engine_->now() - caught_at_ >=
         Samples(pad_length_ms_ * 0.001f + 0.12f);
}

void PadRecorder::StorePending(CatchEnd end) {
  if (!pending_.is_on) return;
  if (!engine_->pad().is_on()) {
    pending_.is_on = false;
    return;
  }
  if (!lock_ || !HasSucceeded(end)) return;

  if (pending_.source == Source::kHost) {
    EraseMirror(pending_.time, Kind::kCatch);
  }
  const int snapshot = track_.FindFreeSnapshot(pending_.time);
  if (snapshot >= 0 && engine_->SavePad(track_.snapshot(snapshot))) {
    track_.Insert({pending_.time, pass_, snapshot, Kind::kCatch,
                   pending_.source, static_cast<int8_t>(pending_.is_late)});
  }
  pending_.is_on = false;
}

void PadRecorder::AddEvent(Kind kind, Source source, int value) {
  if (!is_playing_ || num_waiting_events_ == kMaxWaitingEvents) return;
  waiting_events_[num_waiting_events_] = {
      time_, 0, -1, kind, source, static_cast<int8_t>(value)};
  num_waiting_events_++;
}

void PadRecorder::FileEvents() {
  for (int i = 0; i < num_waiting_events_; i++) {
    PadEvent& event = waiting_events_[i];
    if (event.source == Source::kHost) EraseMirror(event.time, event.kind);
    event.pass = pass_;
    track_.Insert(event);
  }
  num_waiting_events_ = 0;
}

void PadRecorder::EraseMirror(double time, Kind kind) {
  const int index = track_.Find(time, kind, Source::kHost, kTolerance);
  if (index >= 0) track_.Erase(index);
}

void PadRecorder::EraseMissedEvents() {
  for (int i = 0; i < track_.num_events();) {
    const PadEvent& event = track_.event(i);
    const bool is_missed = event.source == Source::kHost &&
                           event.pass != pass_ && event.time >= pass_begin_ &&
                           event.time < time_ - kTolerance - 0.1;
    // A pad stays while the vowel of another is being caught: that one may be
    // about to take its place, and a stop now would lose both.
    const bool is_catching =
        pending_.is_on && engine_->pad().state() == PadState::kCatching;
    if (!is_missed || (event.kind == Kind::kCatch && is_catching)) {
      i++;
      continue;
    }
    if (event.kind == Kind::kLetGo && event.value == 0 && pad_is_mirrored_ &&
        pad_is_of_song_) {
      engine_->SetSustain(false);
    }
    track_.Erase(i);
  }
}

void PadRecorder::Load(const std::vector<uint8_t>& bytes) {
  const auto loaded = std::make_unique<PadTrack>();
  if (!bytes.empty()) ReadPadTrack(bytes.data(), bytes.size(), *loaded);
  const std::lock_guard<std::mutex> lock(track_.mutex());
  track_.Clear();
  loaded->CopyTo(track_);
}

std::vector<uint8_t> PadRecorder::Save() const {
  const auto copy = std::make_unique<PadTrack>();
  {
    const std::lock_guard<std::mutex> lock(track_.mutex());
    track_.CopyTo(*copy);
  }
  if (copy->num_events() == 0) return {};
  return WritePadTrack(*copy);
}

}  // namespace multivoicer
