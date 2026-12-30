// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/audio_history.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace multivoicer {
namespace {

constexpr int kLowestCoarseRate = 10500;  // Hz
constexpr float kCoarseCutoffHz = 2707;

}  // namespace

void AudioHistory::Prepare(float sample_rate) {
  coarse_step_ = 1;
  while (coarse_step_ < kLargestCoarseStep &&
         sample_rate / (coarse_step_ * 2) > kLowestCoarseRate) {
    coarse_step_ *= 2;
  }
  smoothing_ = 1 - std::exp(-2 * static_cast<float>(M_PI) * kCoarseCutoffHz /
                            sample_rate);
  once_smoothed_ = twice_smoothed_ = coarse_sum_ = 0;
  end_ = 0;
  Clear();
}

void AudioHistory::Clear() {
  std::fill(std::begin(samples_), std::end(samples_), 0.f);
  std::fill(std::begin(coarse_), std::end(coarse_), 0.f);
}

void AudioHistory::Write(float sample) {
  samples_[end_ & kMask] = sample;

  once_smoothed_ += smoothing_ * (sample - once_smoothed_);
  twice_smoothed_ += smoothing_ * (once_smoothed_ - twice_smoothed_);
  coarse_sum_ += twice_smoothed_;
  if ((end_ + 1) % coarse_step_ == 0) {
    coarse_[(end_ / coarse_step_) & kCoarseMask] = coarse_sum_ / coarse_step_;
    coarse_sum_ = 0;
  }
  end_++;
}

}  // namespace multivoicer
