// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_detector.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/audio_history.h"

namespace multivoicer {
namespace {

constexpr float kLowestHz = 75;
constexpr float kHighestHz = 900;
constexpr float kIntervalSeconds = 0.0025f;

constexpr float kQuietestRms = 0.0022f;  // -53 dBFS
constexpr float kLevelDecay = 0.9995f;

// How alike two periods must be for a voice to begin, and to go on.
constexpr float kSimilarityToStart = 0.80f;
constexpr float kSimilarityToStay = 0.62f;

// A peak counts from this share of the highest one on. Among those, each octave
// below the highest pitch costs 0.018, or the double period would win as often
// as the period, and each octave away from the pitch so far costs 0.12.
constexpr float kPeakShare = 0.8f;
constexpr float kOctaveCost = 0.03f;
constexpr float kLeapCost = 0.12f;

// A fraction of the lag found, down to a sixth, is the period instead if it is
// this share as alike. At 0.85, voices with weak odd harmonics leap up an
// octave.
constexpr int kSmallestFraction = 6;
constexpr float kFractionShare = 0.9f;

// Up to this step in octaves, a new period is averaged with the one before.
constexpr float kLargestSmoothStep = 0.12f;

constexpr float kQuickSeconds = 0.008f;
constexpr float kSlowSeconds = 0.15f;
constexpr float kMaxVibratoOctaves = 0.04f;

// Returns the normalised square difference between the `length` samples up to
// `newest` and those `lag` samples earlier.
float Similarity(const AudioHistory& history, int64_t newest, int length,
                 int lag) {
  float products = 0, squares = 1e-9f;
  for (int i = 0; i < length; i++) {
    const float x = history.At(newest - i), y = history.At(newest - i - lag);
    products += x * y;
    squares += x * x + y * y;
  }
  return 2 * products / squares;
}

}  // namespace

void PitchDetector::Prepare(float sample_rate, int coarse_step) {
  sample_rate_ = sample_rate;
  coarse_step_ = coarse_step;
  interval_ = std::max(1, static_cast<int>(sample_rate * kIntervalSeconds /
                                           coarse_step)) *
              coarse_step;
  shortest_period_ = static_cast<int>(sample_rate / kHighestHz);
  longest_period_ = static_cast<int>(sample_rate / kLowestHz);

  voiced_ = false;
  period_ = sample_rate / 200;
  level_ = 0;
  quick_pitch_ = slow_pitch_ = 0;
  vibrato_octaves_ = 0;
}

void PitchDetector::Update(const AudioHistory& history) {
  if (history.end() % interval_ == 0 && history.end() > 4 * longest_period_) {
    Detect(history);
  }
}

void PitchDetector::Detect(const AudioHistory& history) {
  float similarity[kMaxCoarseLags];
  const float rms = CompareCoarsely(history, similarity);
  level_ = std::max(rms, level_ * kLevelDecay);

  float best = 0;
  for (int lag = shortest_period_ / coarse_step_;
       lag <= longest_period_ / coarse_step_ + 1; lag++) {
    best = std::max(best, similarity[lag]);
  }
  const float needed = voiced_ ? kSimilarityToStay : kSimilarityToStart;
  const int coarse_lag =
      best >= needed && rms > kQuietestRms ? ChooseLag(similarity, best) : 0;
  if (coarse_lag == 0) {
    voiced_ = false;
    return;
  }
  const float found = FindPeriod(history, coarse_lag);
  const bool was_voiced = voiced_;
  voiced_ = true;
  const bool is_near =
      was_voiced && std::fabs(std::log2(found / period_)) < kLargestSmoothStep;
  period_ = is_near ? 0.5f * period_ + 0.5f * found : found;

  const float pitch = std::log2(sample_rate_ / period_);
  if (!was_voiced) quick_pitch_ = slow_pitch_ = pitch;
  const float seconds = interval_ / sample_rate_;
  quick_pitch_ +=
      (pitch - quick_pitch_) * (1 - std::exp(-seconds / kQuickSeconds));
  slow_pitch_ +=
      (pitch - slow_pitch_) * (1 - std::exp(-seconds / kSlowSeconds));
  vibrato_octaves_ =
      kMaxVibratoOctaves *
      std::tanh((quick_pitch_ - slow_pitch_) / kMaxVibratoOctaves);
}

float PitchDetector::CompareCoarsely(const AudioHistory& history,
                                     float* similarity) const {
  const int shortest = shortest_period_ / coarse_step_;
  const int longest = longest_period_ / coarse_step_;
  const int64_t newest = history.end() / coarse_step_ - 1;

  float recent[1024];  // the newest first
  const int needed = std::min(1024, 2 * longest + 4);
  for (int i = 0; i < needed; i++) recent[i] = history.CoarseAt(newest - i);

  for (int lag = shortest - 1; lag <= longest + 1; lag++) {
    const int length = std::min(longest, std::max(lag * 2, 60));
    float products = 0, squares = 1e-7f;
    for (int i = 0; i < length; i++) {
      products += recent[i] * recent[i + lag];
      squares += recent[i] * recent[i] + recent[i + lag] * recent[i + lag];
    }
    similarity[lag] = 2 * products / squares;
  }

  float energy = 0;
  for (int i = 0; i < longest; i++) energy += recent[i] * recent[i];
  return std::sqrt(energy / longest);
}

int PitchDetector::ChooseLag(const float* similarity, float best) const {
  const int shortest = shortest_period_ / coarse_step_;
  const int longest = longest_period_ / coarse_step_;
  int chosen = 0;
  float highest_score = -1;
  for (int lag = shortest; lag <= longest; lag++) {
    const bool is_peak = similarity[lag] >= similarity[lag - 1] &&
                         similarity[lag] > similarity[lag + 1];
    if (!is_peak || similarity[lag] <= kPeakShare * best) continue;

    // Two factors rather than their product, which would round differently.
    float score =
        similarity[lag] -
        kOctaveCost * std::log2(static_cast<float>(lag) / shortest) * 0.6f;
    if (voiced_) {
      const float leap = std::fabs(std::log2(lag * coarse_step_ / period_));
      score -= kLeapCost * std::min(leap, 1.0f);
    }
    if (score > highest_score) {
      highest_score = score;
      chosen = lag;
    }
  }
  return chosen;
}

float PitchDetector::FindPeriod(const AudioHistory& history,
                                int coarse_lag) const {
  const Peak whole = Refine(history, coarse_lag);
  for (int divisor = kSmallestFraction; divisor > 1; divisor--) {
    const float expected = whole.lag / divisor;
    if (expected < shortest_period_) continue;

    const Peak peak =
        Refine(history, static_cast<int>(std::lround(expected / coarse_step_)));
    if (peak.similarity >= kFractionShare * whole.similarity) return peak.lag;
  }
  return whole.lag;
}

PitchDetector::Peak PitchDetector::Refine(const AudioHistory& history,
                                          int coarse_lag) const {
  float similarity[2 * AudioHistory::kLargestCoarseStep + 3];
  const int count = 2 * coarse_step_ + 3;
  const int first_lag = coarse_lag * coarse_step_ - coarse_step_ - 1;
  int best = 1;
  for (int i = 0; i < count; i++) {
    const int lag = first_lag + i;
    similarity[i] =
        Similarity(history, history.end() - 1, std::max(lag * 2, 160), lag);
    const bool has_neighbours = i > 0 && i < count - 1;
    if (has_neighbours && similarity[i] > similarity[best]) best = i;
  }

  // The top of the parabola through the best lag and its neighbours.
  const float before = similarity[best - 1], after = similarity[best + 1];
  const float curvature = before - 2 * similarity[best] + after;
  const float offset =
      std::fabs(curvature) > 1e-9f
          ? std::clamp(0.5f * (before - after) / curvature, -1.f, 1.f)
          : 0;
  return {first_lag + best + offset, similarity[best]};
}

}  // namespace multivoicer
