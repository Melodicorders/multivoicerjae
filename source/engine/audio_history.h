// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_AUDIO_HISTORY_H_
#define MULTIVOICER_ENGINE_AUDIO_HISTORY_H_

#include <cstdint>

namespace multivoicer {

// The recent microphone signal, and a coarse copy of it for the first, quick
// pitch search.
//
// Samples are counted from Prepare() on. Positions before the first sample read
// as silence. Too big for the stack: 2 MB.
class AudioHistory {
 public:
  static constexpr int kSamples = 1 << 19;
  static constexpr int kLargestCoarseStep = 32;

  // Sets the sample rate, 8000 to 384000 Hz, and starts anew.
  void Prepare(float sample_rate);

  // Forgets the sound but goes on counting, for when the host merely stops.
  void Clear();

  void Write(float sample);

  // Returns how many samples were written. The newest is at end() - 1.
  int64_t end() const { return end_; }

  // Returns a sample, which must be one of the newest kSamples.
  float At(int64_t position) const { return samples_[position & kMask]; }

  // Returns how many samples one coarse sample stands for: a power of two that
  // keeps the coarse rate between 10.5 and 21 kHz.
  int coarse_step() const { return coarse_step_; }

  // Returns the mean of the low-passed samples from index * coarse_step() on.
  // It must be one of the newest 16384.
  float CoarseAt(int64_t index) const { return coarse_[index & kCoarseMask]; }

 private:
  static constexpr int kMask = kSamples - 1;
  static constexpr int kCoarseSamples = 1 << 14;
  static constexpr int kCoarseMask = kCoarseSamples - 1;

  int64_t end_ = 0;
  int coarse_step_ = 1;
  float smoothing_ = 0;
  float once_smoothed_ = 0;
  float twice_smoothed_ = 0;
  float coarse_sum_ = 0;
  float samples_[kSamples];
  float coarse_[kCoarseSamples];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_AUDIO_HISTORY_H_
