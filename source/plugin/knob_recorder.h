// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_KNOB_RECORDER_H_
#define MULTIVOICER_PLUGIN_KNOB_RECORDER_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"
#include "song/song_memory.h"

namespace multivoicer {

// Records in the song memory what is turned, and says what each setting is.
//
// While nothing was recorded the settings are the parameters. Afterwards they
// are the song's, and a parameter only tells what the host said last.
//
// A setting can be turned in the window, which says so in the TurnMailbox, or
// by the host. The host hands every turn of the window back, late and slightly
// rounded. What is not such an echo is automation if the song plays, and a turn
// if not. A setting that automation has taken stays with it until it is turned.
// While recording, a controller and a curve look alike, and both are stored.
//
// BeginBlock() to EndBlock(), and all without a comment, are for the audio
// thread.
class KnobRecorder {
 public:
  // Where the song is at the start of a block.
  struct Moment {
    double time;  // in the song, in seconds
    bool is_playing;
    bool is_recording;  // the host; only matters while it plays
    bool is_offline;    // the host exports
    uint32_t pass;      // counts the starts and jumps
    int64_t now;        // in samples, never jumps
    // The host may still be setting parameters after it loaded a project.
    bool ignores_parameters;
  };

  // Both must outlive the recorder. A song that is forgotten sets parameters.
  KnobRecorder(std::atomic<float>* parameters, UiBridge& bridge,
               int capacity = SongMemory::kDefaultCapacity);

  // Starts to count samples anew.
  void Reset(float sample_rate);

  // Takes in what was turned since the last block. Returns whether a setting
  // may have changed. If a save holds the memory all of it waits for the next
  // block, and nothing is lost.
  bool BeginBlock(const Moment& moment, bool parameters_changed);
  // Ends at a time in the song, and tells the window.
  void EndBlock(double end_time, int64_t now);

  // Returns a setting as it is heard.
  float Setting(int parameter) const;

  // Returns whether settings can change within this block. If so they do at
  // next_change(), where MoveTo() must be called.
  bool FollowsSong() const { return lock_ && is_active_ && moment_.is_playing; }
  double next_change() const { return next_change_; }
  void MoveTo(double time);

  // Says that a preset has set all parameters. For any thread.
  void AnnouncePreset() { preset_was_chosen_ = true; }

  // Replaces the song memory by one that was saved, or by an empty one if
  // there are no bytes. For the main thread.
  void Load(const std::vector<uint8_t>& bytes);
  // Returns what to save, nothing if nothing was recorded. Turns that wait are
  // saved as if the song had been played from where it stands. For the main
  // thread.
  std::vector<uint8_t> Save() const;

 private:
  // Holds the memory as a save does.
  friend class KnobRecorderTest;

  // What is known of a setting besides its value.
  struct Knob {
    float parameter = 0;  // when last looked at
    // The last turn of the window that was dealt with, and when.
    float turned_to = 0;
    int64_t turned_at = 0;
    uint32_t num_turns = 0;
    // Turned while the song stands: is stored when it plays.
    bool is_waiting = false;
    float waiting_value = 0;
  };

  float Parameter(int k) const {
    return parameters_[k].load(std::memory_order_relaxed);
  }
  int64_t EchoTime() const { return static_cast<int64_t>(2 * sample_rate_); }
  // Returns whether the host only hands back a turn of the window.
  bool IsEcho(int k, float value) const;
  // Notes the latest turn of the window. Returns whether it is a new one.
  bool TakeTurn(int k);

  // The steps of BeginBlock(). They return whether a setting may have changed.
  bool FinishLoading();
  bool ForgetSong();
  bool EndPass();
  bool BeginPass();
  bool FollowPlayhead();
  bool TakeTurns();
  bool TakePreset();
  bool TakeParameters();

  // Gives the memory its base values: what the window said last counts, though
  // the host may not have handed it back yet.
  void SetBase();
  void Turn(int k, float value);

  std::atomic<float>* const parameters_;
  UiBridge& bridge_;
  float sample_rate_ = 48000;

  SongMemory song_;
  std::unique_lock<std::mutex> lock_;  // on song_, during a block
  Moment moment_ = {};

  float values_[kNumParameters] = {};
  Knob knobs_[kNumParameters];
  uint32_t total_turns_ = 0;  // dealt with

  bool is_active_ = false;  // the settings are the song's
  bool parameters_changed_ = true;
  bool was_loaded_ = false;
  std::atomic<bool> preset_was_chosen_{false};

  bool has_pass_ = false;
  bool pass_records_ = false;
  uint32_t pass_ = 0;
  double pass_end_ = 0;  // so far
  double playhead_ = 0;
  double next_change_ = SongMemory::kNever;
  int64_t last_count_ = 0;  // when the changes were last counted
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_KNOB_RECORDER_H_
