// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_line.h"

#include <cstdint>

namespace multivoicer {

void PitchLine::Prepare(float sample_rate) {
  *this = PitchLine();
  interval_ = static_cast<int64_t>(0.001f * sample_rate);
}

void PitchLine::Start(float pitch, int64_t now) {
  num_points_ = 0;
  next_ = 0;
  sum_ = 0;
  Add(pitch, now);
}

void PitchLine::Add(float pitch, int64_t now) {
  if (num_points_ > 0 && now - added_at_ < interval_) return;
  added_at_ = now;
  if (num_points_ == kMaxPoints) {
    sum_ -= points_[(next_ - kMaxPoints) & kMask];
  } else {
    num_points_++;
  }
  points_[next_ & kMask] = pitch;
  sum_ += pitch;
  next_++;
  // Once per round the sum is made anew, or its rounding errors would grow.
  if ((next_ & kMask) == 0) {
    sum_ = 0;
    for (int i = 1; i <= num_points_; i++) sum_ += points_[(next_ - i) & kMask];
  }
  mean_ = static_cast<float>(sum_ / num_points_);
}

}  // namespace multivoicer
