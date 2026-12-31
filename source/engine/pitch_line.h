// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PITCH_LINE_H_
#define MULTIVOICER_ENGINE_PITCH_LINE_H_

#include <cstdint>

namespace multivoicer {

// The slow line of a sung note: its mean pitch over the last 0.18 s, from one
// point per ms. A window one vibrato period long is blind to the vibrato; the
// first zero of this one is at 5.6 Hz.
class PitchLine {
 public:
  // Sets the sample rate and starts anew, at the pitch 69.
  void Prepare(float sample_rate);

  // Begins a new note. `now` is the time in samples.
  void Start(float pitch, int64_t now);
  void Add(float pitch, int64_t now);

  float mean() const { return mean_; }

 private:
  static constexpr int kMaxPoints = 180;
  static constexpr int kSize = 256;  // a power of two
  static constexpr int kMask = kSize - 1;

  int64_t interval_ = 0;
  float points_[kSize] = {};
  int num_points_ = 0;
  int next_ = 0;
  int64_t added_at_ = 0;
  double sum_ = 0;
  float mean_ = 69;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PITCH_LINE_H_
