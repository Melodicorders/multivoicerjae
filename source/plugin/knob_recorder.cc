// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/knob_recorder.h"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"
#include "song/song_memory.h"
#include "song/song_memory_file.h"

namespace multivoicer {

namespace {

constexpr int64_t kNeverTurned = -1000000;

float RangeOf(int k) { return kParameters[k].highest - kParameters[k].lowest; }

}  // namespace

KnobRecorder::KnobRecorder(std::atomic<float>* parameters, UiBridge& bridge,
                           int capacity)
    : parameters_(parameters),
      bridge_(bridge),
      song_(kNumParameters, capacity) {
  for (int k = 0; k < kNumParameters; k++) {
    knobs_[k].parameter = kParameters[k].default_value;
  }
}

void KnobRecorder::Reset(float sample_rate) {
  sample_rate_ = sample_rate;
  last_count_ = 0;
  for (Knob& knob : knobs_) knob.turned_at = kNeverTurned;
}

bool KnobRecorder::BeginBlock(const Moment& moment, bool parameters_changed) {
  moment_ = moment;
  parameters_changed_ |= parameters_changed;
  lock_ = std::unique_lock<std::mutex>(song_.mutex(), std::try_to_lock);
  if (!lock_) return false;

  const bool was_active = is_active_;
  bool changed = FinishLoading();
  changed |= ForgetSong();
  changed |= EndPass();
  changed |= BeginPass();
  changed |= FollowPlayhead();
  changed |= TakeTurns();
  changed |= TakePreset();
  changed |= TakeParameters();

  is_active_ = song_.IsActive();
  if (is_active_ && changed) MoveTo(moment.time);
  return changed && (is_active_ || was_active);
}

void KnobRecorder::EndBlock(double end_time, int64_t now) {
  if (lock_ && has_pass_) song_.MoveTo(end_time);
  if (moment_.is_playing && (lock_ || moment_.pass == pass_)) {
    pass_end_ = end_time;
  }
  if (!lock_) return;

  UiSnapshot& snapshot = bridge_.snapshot;
  for (int k = 0; k < kNumParameters; k++) {
    snapshot.settings[k].value.store(values_[k], std::memory_order_relaxed);
    snapshot.settings[k].last_turn.store(knobs_[k].num_turns,
                                         std::memory_order_release);
  }
  snapshot.is_song_active.store(is_active_, std::memory_order_release);
  if (now - last_count_ > static_cast<int64_t>(0.03f * sample_rate_)) {
    last_count_ = now;
    snapshot.num_moves.store(song_.NumMoves(), std::memory_order_relaxed);
    snapshot.is_song_full.store(song_.NumChanges() >= song_.capacity() - 2,
                                std::memory_order_relaxed);
    for (int k = 0; k < kNumParameters; k++) {
      snapshot.settings[k].has_changes.store(song_.NumChanges(k) > 0,
                                             std::memory_order_relaxed);
    }
  }
  lock_ = std::unique_lock<std::mutex>();
}

float KnobRecorder::Setting(int parameter) const {
  return is_active_ && IsRemembered(parameter) ? values_[parameter]
                                               : Parameter(parameter);
}

void KnobRecorder::MoveTo(double time) {
  song_.ValuesAt(time, values_);
  next_change_ = song_.NextChange(time);
  for (int k = 0; k < kNumParameters; k++) {
    if (song_.IsLeftToHost(k)) {
      values_[k] = Parameter(k);
    } else if (knobs_[k].is_waiting) {
      values_[k] = knobs_[k].waiting_value;
    }
  }
}

void KnobRecorder::Load(const std::vector<uint8_t>& bytes) {
  const auto loaded =
      std::make_unique<SongMemory>(kNumParameters, song_.capacity());
  float defaults[kNumParameters];
  float lowest[kNumParameters];
  float highest[kNumParameters];
  for (int k = 0; k < kNumParameters; k++) {
    defaults[k] = kParameters[k].default_value;
    lowest[k] = kParameters[k].lowest;
    highest[k] = kParameters[k].highest;
  }
  loaded->SetBase(defaults);
  if (!bytes.empty()) {
    ReadSongMemory(bytes.data(), bytes.size(), lowest, highest, *loaded);
  }

  const std::lock_guard<std::mutex> lock(song_.mutex());
  loaded->CopyTo(song_);
  was_loaded_ = true;
  bridge_.forget_song = false;
}

std::vector<uint8_t> KnobRecorder::Save() const {
  const auto copy =
      std::make_unique<SongMemory>(kNumParameters, song_.capacity());
  {
    const std::lock_guard<std::mutex> lock(song_.mutex());
    if (bridge_.forget_song) return {};
    song_.CopyTo(*copy);
    for (int k = 0; k < kNumParameters && !was_loaded_; k++) {
      // A host may fall silent at a stop, before a block could take the turn.
      const bool is_new =
          IsRemembered(k) && bridge_.turns.Count(k) != knobs_[k].num_turns;
      if (!is_new && !knobs_[k].is_waiting) continue;
      copy->LeaveToHost(k, false);
      copy->Turn(copy->IsRecording() ? copy->head() : playhead_, k,
                 is_new ? bridge_.turns.Latest(k) : knobs_[k].waiting_value);
    }
  }
  if (copy->IsRecording()) copy->EndPass(copy->head());
  if (!copy->IsActive()) return {};
  return WriteSongMemory(*copy);
}

bool KnobRecorder::IsEcho(int k, float value) const {
  const int64_t age = moment_.now - knobs_[k].turned_at;
  if (age >= EchoTime()) return false;
  // Nobody goes from the mouse to a controller so fast, and a fast mouse may
  // have said more than the mailbox remembers.
  if (age < static_cast<int64_t>(0.25f * sample_rate_)) return true;
  return bridge_.turns.Remembers(k, value, 1e-4f * RangeOf(k));
}

bool KnobRecorder::TakeTurn(int k) {
  const uint32_t count = bridge_.turns.Count(k);
  if (count == knobs_[k].num_turns) return false;
  knobs_[k].num_turns = count;
  knobs_[k].turned_to = bridge_.turns.Latest(k);
  knobs_[k].turned_at = moment_.now;
  return true;
}

bool KnobRecorder::FinishLoading() {
  if (!was_loaded_) return false;
  was_loaded_ = has_pass_ = false;
  for (int k = 0; k < kNumParameters; k++) {
    knobs_[k].num_turns = bridge_.turns.Count(k);
    knobs_[k].is_waiting = false;
  }
  return true;
}

bool KnobRecorder::ForgetSong() {
  if (!bridge_.forget_song.exchange(false, std::memory_order_acq_rel)) {
    return false;
  }
  has_pass_ = false;
  song_.Clear();
  for (int k = 0; k < kNumParameters; k++) {
    if (!IsRemembered(k)) continue;
    Knob& knob = knobs_[k];
    knob.num_turns = bridge_.turns.Count(k);
    knob.turned_to = knob.parameter = bridge_.turns.Latest(k);
    knob.turned_at = moment_.now;
    knob.is_waiting = false;
    parameters_[k].store(knob.turned_to, std::memory_order_relaxed);
  }
  return true;
}

bool KnobRecorder::EndPass() {
  const bool goes_on = moment_.is_playing && moment_.pass == pass_;
  if (!has_pass_ || (goes_on && moment_.is_recording == pass_records_)) {
    return false;
  }
  song_.EndPass(goes_on ? moment_.time : pass_end_);
  has_pass_ = false;
  return true;
}

bool KnobRecorder::BeginPass() {
  if (!moment_.is_playing || has_pass_) return false;
  if (!song_.IsActive()) SetBase();
  song_.BeginPass(moment_.time, moment_.is_recording);
  has_pass_ = true;
  pass_records_ = moment_.is_recording;
  pass_ = moment_.pass;
  for (int k = 0; k < kNumParameters; k++) {
    if (!knobs_[k].is_waiting) continue;
    knobs_[k].is_waiting = false;
    // An export must sound as the project would if it were saved now.
    song_.Turn(moment_.is_offline ? playhead_ : moment_.time, k,
               knobs_[k].waiting_value);
  }
  return true;
}

bool KnobRecorder::FollowPlayhead() {
  // An export is no performance, so it leaves the playhead where it is.
  if (moment_.is_playing && moment_.is_offline) return false;
  const bool has_moved = !moment_.is_playing && playhead_ != moment_.time;
  playhead_ = moment_.time;
  return has_moved;
}

bool KnobRecorder::TakeTurns() {
  const uint32_t total = bridge_.turns.total();
  if (total == total_turns_) return false;
  total_turns_ = total;
  bool changed = false;
  for (int k = 0; k < kNumParameters; k++) {
    if (!TakeTurn(k)) continue;
    Turn(k, knobs_[k].turned_to);
    changed = true;
  }
  return changed;
}

bool KnobRecorder::TakePreset() {
  if (!preset_was_chosen_.exchange(false) || moment_.ignores_parameters) {
    return false;
  }
  parameters_changed_ = false;
  for (int k = 0; k < kNumParameters; k++) {
    if (!IsRemembered(k)) continue;
    knobs_[k].parameter = Parameter(k);
    Turn(k, knobs_[k].parameter);
  }
  return true;
}

bool KnobRecorder::TakeParameters() {
  if (!parameters_changed_) return false;
  parameters_changed_ = false;
  bool changed = false;
  for (int k = 0; k < kNumParameters; k++) {
    if (!IsRemembered(k)) continue;
    const float value = Parameter(k);
    // The host rounds.
    if (std::fabs(value - knobs_[k].parameter) <= 1e-5f * RangeOf(k)) {
      continue;
    }
    knobs_[k].parameter = value;
    changed |= song_.IsLeftToHost(k);
    if (moment_.ignores_parameters || IsEcho(k, value)) continue;
    knobs_[k].turned_at = kNeverTurned;

    // The last quarter of the memory is for turns: from there on a curve is
    // left to the host, which plays it by itself.
    const bool has_room = song_.NumChanges() < song_.capacity() * 3 / 4;
    if (moment_.is_playing && (!moment_.is_recording || !has_room)) {
      if (!song_.IsActive() && !moment_.is_recording) continue;
      song_.LeaveToHost(k, true);
      changed = true;
    } else if (moment_.is_playing || !song_.IsLeftToHost(k)) {
      Turn(k, value);
      changed = true;
    }
  }
  return changed;
}

void KnobRecorder::SetBase() {
  float base[kNumParameters];
  for (int k = 0; k < kNumParameters; k++) {
    TakeTurn(k);
    knobs_[k].parameter = Parameter(k);
    base[k] = moment_.now - knobs_[k].turned_at < EchoTime()
                  ? knobs_[k].turned_to
                  : knobs_[k].parameter;
  }
  song_.SetBase(base);
}

void KnobRecorder::Turn(int k, float value) {
  song_.LeaveToHost(k, false);
  if (moment_.is_playing) {
    song_.Turn(moment_.time, k, value);
  } else if (song_.IsActive()) {
    knobs_[k].is_waiting = true;
    knobs_[k].waiting_value = value;
  }
}

}  // namespace multivoicer
