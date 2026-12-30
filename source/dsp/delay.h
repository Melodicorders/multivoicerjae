// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_DELAY_H_
#define MULTIVOICER_DSP_DELAY_H_

#include <cstdint>

#include "dsp/inlining.h"

namespace multivoicer {

// Delays one voice's stereo signal: out(t) = in(t - d), d from 0 to 0.4 s in
// whole samples (less above 327 kHz, where the ring limits it). The input is
// recorded even at d = 0.
//
// Prepare(), Clear() and Jump() leave d = 0, so call SetDelay() after them.
// Whoever stops calling Process() must Clear() before going on, or old sound
// returns. Too big for the stack: 1 MB.
class Delay {
 public:
  // Sets the sample rate in Hz, and claims the memory off the audio thread.
  void Prepare(float sample_rate);

  // Forgets all sound at once.
  void Clear();
  // Does the same for a jump in the song, but lets the old sound fade out over
  // 5 ms.
  void Jump();

  // Asks for a delay of `samples`. Holds at once before the first sample.
  void SetDelay(int samples);

  // Records the input frame and replaces it with the delayed one.
  void Process(float& left, float& right);

  // Returns whether silence in can still give something else out.
  bool IsRinging() const;

  // Returns whether nothing was written since Prepare(), Clear() or Jump().
  bool IsAtStart() const { return frames_written_ == passage_start_; }

 private:
  // What was written between two jumps and is still heard.
  struct Passage {
    uint64_t begin;
    uint64_t end;
    int tap;
    int next_tap;
    int fade_left;
    int tail_left;
  };

  static constexpr int kRingFrames = 1 << 17;
  static constexpr int kRingMask = kRingFrames - 1;
  static constexpr int kMaxPassages = 64;

  // Returns the frame `delay` samples back, or silence from before the passage.
  const float* Tap(int delay) const;

  // Returns the weight of the new tap when `left` samples of the fade remain.
  float FadeWeight(int left) const;

  // Applies the rise after a jump to the frame just written.
  MULTIVOICER_NOINLINE void FadeIn(float* frame);
  // Replaces the frame with the delayed one, and crossfades when the delay
  // changes.
  void ReadTaps(float& left, float& right);
  // Adds what is still heard from before the latest jumps.
  MULTIVOICER_NOINLINE void AddOldPassages(float& left, float& right);
  // Removes the first of the passages; there must be one.
  void DropOldestPassage();

  float ring_[kRingFrames][2];   // stereo frames, indexed by frame & kRingMask
  uint64_t frames_written_ = 0;  // frames since Clear(); the next one's index
  uint64_t sound_end_ = 0;       // one past the last frame not silent, or 0
  uint64_t passage_start_ = 0;   // where the current passage begins

  int tap_ = 0;         // the delay being read, in samples
  int next_tap_ = 0;    // the one being faded to
  int wanted_tap_ = 0;  // the latest one asked for
  int fade_left_ = 0;   // samples of the fade still to come

  int fade_length_ = 1;  // 20 ms in samples
  int longest_tap_ = 0;  // 0.4 s in samples
  int tail_length_ = 1;  // 5 ms in samples
  int rise_left_ = 0;    // samples until what is written has its full gain

  Passage passages_[kMaxPassages];  // oldest first
  int passage_count_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_DELAY_H_
