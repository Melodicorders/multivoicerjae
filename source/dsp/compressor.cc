// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/compressor.h"

#include <algorithm>
#include <cmath>

#include "dsp/decibels.h"

namespace multivoicer {

namespace {

constexpr float kAttackSeconds = 0.006f;
constexpr float kReleaseSeconds = 0.14f;
constexpr float kPeakDecay = 0.5f;    // per update
constexpr float kMakeUpShare = 0.5f;  // of what a full-scale peak would lose
constexpr float kLevelFloor = 1e-7f;  // keeps the logarithm finite
constexpr float kUnityTolerance = 1e-3f;  // of the gain, to stop once off

}  // namespace

void Compressor::Prepare(float sample_rate) {
  attack_coefficient_ =
      std::exp(-kSamplesPerUpdate / (kAttackSeconds * sample_rate));
  release_coefficient_ =
      std::exp(-kSamplesPerUpdate / (kReleaseSeconds * sample_rate));
}

void Compressor::Update(float threshold_db, float ratio) {
  if (IsOn(threshold_db)) {
    const float level_db = 20 * std::log10(peak_ + kLevelFloor);
    const float reduction = Reduction(level_db, threshold_db, ratio);
    release_stage_db_ =
        std::max(reduction, release_coefficient_ * release_stage_db_ +
                                (1 - release_coefficient_) * reduction);
    attack_stage_db_ = attack_coefficient_ * attack_stage_db_ +
                       (1 - attack_coefficient_) * release_stage_db_;
  } else {
    release_stage_db_ = attack_stage_db_ = 0;
  }

  const float wanted_gain =
      DbToGain(MakeUpDb(threshold_db, ratio) - attack_stage_db_);
  gain_step_ = (wanted_gain - gain_) * (1.0f / kSamplesPerUpdate);
  reduction_db_ = attack_stage_db_;
  peak_ *= kPeakDecay;
}

void Compressor::Process(float threshold_db, float frame[2]) {
  gain_ += gain_step_;
  if (IsOn(threshold_db) || std::fabs(gain_ - 1) > kUnityTolerance) {
    peak_ = std::max(peak_, std::max(std::fabs(frame[0]), std::fabs(frame[1])));
    frame[0] *= gain_;
    frame[1] *= gain_;
  } else {
    gain_ = 1;
  }
}

float Compressor::Reduction(float level_db, float threshold_db, float ratio) {
  const float slope = 1 - 1 / ratio;
  const float over_db = level_db - threshold_db;
  if (over_db <= -kKneeDb / 2) return 0;
  if (over_db >= kKneeDb / 2) return over_db * slope;
  return slope * (over_db + kKneeDb / 2) * (over_db + kKneeDb / 2) /
         (2 * kKneeDb);
}

float Compressor::MakeUpDb(float threshold_db, float ratio) {
  return IsOn(threshold_db) ? kMakeUpShare * Reduction(0, threshold_db, ratio)
                            : 0;
}

}  // namespace multivoicer
