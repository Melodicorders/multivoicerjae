// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_PAD_RECORDER_H_
#define MULTIVOICER_PLUGIN_PAD_RECORDER_H_

#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "engine/engine.h"
#include "plugin/ui_bridge.h"
#include "song/pad_track.h"

namespace multivoicer {

// Catches the pad and lets it go, records both in the pad track, and brings the
// pad back when the song is played again.
//
// Button, pedal and keys all lead here, and the last action wins. The host
// plays keys, pedal and automation again by itself. The track only mirrors
// those, so that a start after them finds the pad. Clicks in the window are in
// no other record, so the track plays them. The transpose that is played on the
// keys is recorded too, since a start in the middle must find it as well.
//
// All without a comment on threads is for the audio thread, in this order:
// BeginBlock(), Start() or Stop() if the song does, Chase(), what was clicked
// and set, then for each piece of the block SetTime(), PlayClicks(), the MIDI
// events and FinishPiece(), and at last EndBlock().
class PadRecorder {
 public:
  static constexpr double kNever = 1e12;  // a time after every song

  // Starts anew with an engine, which must outlive its use here. The track
  // stays. Only a change of Sustain counts, not where it was left.
  void Reset(Engine& engine, bool is_sustained);
  // Goes on after the host has stopped the audio.
  void Restart(bool is_sustained) { was_sustained_ = is_sustained; }

  // `is_recording` is the host, and only matters while it plays. If a save
  // holds the track, what happens in this block is filed with the next.
  void BeginBlock(bool is_recording);
  void EndBlock();

  // The song starts or jumps to a time, in seconds. `pass` counts these.
  void Start(double time, uint32_t pass);
  // The song stops, and a pad that belongs to it ends.
  void Stop();
  // Returns whether Chase() has something to do.
  bool must_chase() const { return must_chase_ && lock_ && is_playing_; }
  // Makes pad and transpose what they would be if the song had been played
  // from the top. The engine needs the settings of this place first.
  void Chase();

  // Sets the time in the song.
  void SetTime(double time) { time_ = time; }
  // Plays the clicks that are due.
  void PlayClicks();
  // Returns the time of the next click to play, or kNever.
  double NextClick() const;
  // To be called whenever the engine has processed a piece of the block.
  void FinishPiece();

  // A click in the window. Commands that are not about pad or transpose only
  // count as a sign that somebody is there.
  void TakeCommand(UiCommand command);
  // Empties the track if a click asked for it. To be called after SetButtons():
  // a parameter that a click moves too must still find its event.
  void ClearIfAsked();
  // The parameters Sustain and Catch again. While `is_ignored` they are only
  // noted.
  void SetButtons(bool is_sustained, bool catches_again, bool is_ignored);
  void SetPad(float length_ms, bool follows_keys);

  void CatchByKey() { Catch(PadEvent::Source::kHost, true); }
  void LetGoByKey() { LetGo(PadEvent::Source::kHost); }
  void SetPedal(bool is_down);
  // Plays a note, which a pad without a chord may be waiting for.
  void NoteOn(int note, float velocity);

  // The transpose that was played on the keys, in semitones, if it counts and
  // not the knob.
  std::optional<int> transpose() const { return transpose_; }
  void PlayTranspose(int semitones);
  void ForgetTranspose();

  int num_catches() const { return num_catches_; }

  // Replaces the track by one that was saved, or by an empty one if there are
  // no bytes. For the main thread.
  void Load(const std::vector<uint8_t>& bytes);
  // Returns what to save, nothing if the track is empty. For the main thread.
  std::vector<uint8_t> Save() const;

 private:
  // Holds the track as a save does.
  friend class PadRecorderTest;

  static constexpr int kMaxWaitingEvents = 32;

  // A catch that is stored once it has its vowel and chord.
  struct PendingCatch {
    bool is_on = false;
    double time = 0;
    PadEvent::Source source = PadEvent::Source::kHost;
    // It waited for its chord, or a click for its vowel, which came at `time`.
    bool is_late = false;
    bool waits_for_vowel = false;  // a click
  };
  // What may end a catch that is not stored yet.
  enum class CatchEnd { kNone, kSong, kLetGo };

  int64_t Samples(float seconds) const;
  // Returns whether what comes from `source` is to be recorded now. The host's
  // events are, even if it only plays them again.
  bool Records(PadEvent::Source source) const;

  // Catches the pad. If one rings it is replaced if `is_new`, else it stays.
  // Returns whether there was a catch.
  bool Catch(PadEvent::Source source, bool is_new);
  // Rings the pad again that was stored here for the same keys, if there is
  // one.
  bool RepeatCatch();
  void LetGo(PadEvent::Source source);
  // Sustain was moved past the window, by a controller or by automation.
  void SetSustain(bool is_on);

  void StartPending(PadEvent::Source source);
  // Stores the pending catch if it has succeeded.
  void StorePending(CatchEnd end);
  bool HasSucceeded(CatchEnd end) const;

  // If an event is the host's catch without a key, returns that of its chord,
  // else -1.
  int FindAwaitedChord(int index) const;
  void RestorePad();
  void RestoreTranspose();
  void PlayClick(const PadEvent& event);

  // Notes an event. It is filed at the end of the block, so that a save that
  // holds the track loses none.
  void AddEvent(PadEvent::Kind kind, PadEvent::Source source, int value);
  void FileEvents();
  // Erases the event of the host that one at `time` takes the place of.
  void EraseMirror(double time, PadEvent::Kind kind);
  // Erases the host's events that did not come again: they were deleted there.
  void EraseMissedEvents();

  Engine* engine_ = nullptr;
  float pad_length_ms_ = 0;

  PadTrack track_;
  std::unique_lock<std::mutex> lock_;  // on track_, during a block
  PadEvent waiting_events_[kMaxWaitingEvents];
  int num_waiting_events_ = 0;
  bool must_clear_ = false;
  int num_catches_ = 0;

  // The song.
  bool is_playing_ = false;
  bool is_recording_ = false;
  double time_ = 0;
  uint32_t pass_ = 0;
  double pass_begin_ = 0;
  double clicks_begin_ = 0;  // those before were played
  bool must_chase_ = false;
  double chased_at_ = -1;         // when that brought a pad back, or -1
  bool replaces_clicks_ = false;  // a click was recorded in this pass

  // The pad.
  PendingCatch pending_;
  int64_t caught_at_ = 0;         // in samples
  bool pad_is_of_song_ = false;   // and ends with it
  bool pad_is_mirrored_ = false;  // the host caught it
  bool pedal_is_down_ = false;
  bool pedal_holds_pad_ = false;
  bool was_sustained_ = false;
  bool caught_again_ = false;
  int64_t clicked_until_ = 0;  // until then Sustain may move due to a click

  std::optional<int> transpose_;
  bool transpose_is_of_song_ = false;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_PAD_RECORDER_H_
