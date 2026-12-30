// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/de_esser.h"

#include <algorithm>
#include <cmath>

#include "dsp/decibels.h"
#include "dsp/filter.h"

namespace multivoicer {

namespace {

constexpr float kBandReleaseSeconds = 0.012f;
constexpr float kFullReleaseSeconds = 0.03f;
constexpr float kDownSeconds = 0.0015f;
constexpr float kUpSeconds = 0.05f;
constexpr float kLevelFloor = 1e-7f;  // keeps the ratio finite

}  // namespace

void DeEsser::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  band_release_ = std::exp(-1 / (kBandReleaseSeconds * sample_rate));
  full_release_ = std::exp(-1 / (kFullReleaseSeconds * sample_rate));
  down_coefficient_ = 1 - std::exp(-1 / (kDownSeconds * sample_rate));
  up_coefficient_ = 1 - std::exp(-1 / (kUpSeconds * sample_rate));
}

void DeEsser::Configure(bool in_use) {
  if (in_use) {
    split_.SetHighPass(WarpFrequency(kSplitHz, sample_rate_));
  } else {
    split_.Clear();
    gain_ = target_ = 1;
  }
}

void DeEsser::Update(bool in_use, float amount_percent) {
  if (!in_use) {
    reported_gain_ = 1;
    return;
  }

  const float ratio = band_envelope_ / (full_envelope_ + kLevelFloor);
  const float threshold = 0.62f - 0.004f * amount_percent;
  target_ = ratio > threshold
                ? std::max(std::pow(threshold / ratio,
                                    1.2f + 0.018f * amount_percent),
                           DbToGain(-3 - 0.15f * amount_percent))
                : 1;
  reported_gain_ = gain_;
}

void DeEsser::Process(int channels, float weight, float frame[2]) {
  const float high_left = split_.Process(0, frame[0]);
  const float high_right =
      channels > 1 ? split_.Process(1, frame[1]) : high_left;

  const float band = std::fabs(high_left + high_right) * 0.5f;
  const float full = std::fabs(frame[0] + frame[1]) * 0.5f;
  band_envelope_ =
      band > band_envelope_ ? band : band_envelope_ * band_release_;
  full_envelope_ =
      full > full_envelope_ ? full : full_envelope_ * full_release_;

  gain_ += (target_ < gain_ ? down_coefficient_ : up_coefficient_) *
           (target_ - gain_);

  const float cut = weight * (1 - gain_);
  frame[0] -= cut * high_left;
  frame[1] -= cut * high_right;
}

}  // namespace multivoicer
