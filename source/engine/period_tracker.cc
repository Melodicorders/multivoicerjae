// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/period_tracker.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/audio_history.h"
#include "engine/pitch_detector.h"

namespace multivoicer {
namespace {

constexpr float kUnvoicedSeconds = 0.005f;
constexpr float kReach = 0.15f;  // how far a period may come early or late

constexpr int kLoudnessReach = 8;  // samples to each side

// How many periods of steady vowel count as held.
constexpr int kPeriodsToHold = 3;

// The wave at a place between samples, and its slope there.
struct Reading {
  float value;
  float slope;
};

// Reads through a cubic B-spline. It is no exact reading, but it dulls breath
// nearly alike wherever the place falls. Cubic interpolation dulls it most half
// way between two samples, and periods would lock to such places as they did to
// whole ones.
Reading ReadSmoothly(const AudioHistory& history, double place) {
  const int64_t sample = static_cast<int64_t>(std::floor(place));
  const float f = static_cast<float>(place - sample);
  const float a = history.At(sample - 1), b = history.At(sample),
              c = history.At(sample + 1), d = history.At(sample + 2);
  const float u = 0.5f * (c - a);
  const float v = a - 2 * b + c;
  const float w = 0.5f * (d - a + 3 * (b - c));
  return {(a + 4 * b + c) * (1 / 6.f) +
              f * (u + f * (0.5f * v + f * w * (1 / 3.f))),
          u + f * (v + f * w)};
}

// Returns `start` plus the size of the samples around `sample`.
float Loudness(const AudioHistory& history, int64_t sample, float start) {
  float sum = start;
  for (int i = -kLoudnessReach; i <= kLoudnessReach; i += 2) {
    sum += std::fabs(history.At(sample + i));
  }
  return sum;
}

// Returns the sample within `reach` of `expected` around which the wave is most
// like the wave around the last period, with a preference of up to 2% for
// louder places. After a pause it is the loudest sample.
int64_t FindSample(const AudioHistory& history,
                   const PeriodTracker::Period& last, int64_t expected,
                   int reach, int half_length) {
  int64_t best = expected;
  float highest_score = -1e9f;
  for (int64_t sample = expected - reach; sample <= expected + reach;
       sample++) {
    float score;
    if (last.voiced) {
      float products = 0, squares = 1e-9f;
      for (int i = -half_length; i <= half_length; i += 2) {
        const float x = history.At(sample + i);
        products += x * history.At(last.sample + i);
        squares += x * x;
      }
      const float loudness = Loudness(history, sample, 0);
      score = products / std::sqrt(squares) *
              (1 + 0.02f * loudness / (loudness + 0.3f));
    } else {
      score = std::fabs(history.At(sample));
    }
    if (score > highest_score) {
      highest_score = score;
      best = sample;
    }
  }
  return best;
}

// Returns the place between `lowest` and `highest` around which the wave is
// most like the wave around `last_place`, found from `start` on by Newton's
// steps on their correlation.
//
// Both are read between samples, so what the reading shifts depends on the
// fraction of each place alone and cancels from period to period. The bias of a
// parabola through the correlation would add up.
double AlignPlace(const AudioHistory& history, double last_place, double start,
                  int64_t nearest_sample, int half_length, float length,
                  double lowest, double highest) {
  double place = start;
  float curvature = 0;
  for (int step = 0; step < 3; step++) {
    float wave_last = 0, wave_wave = 1e-9f;
    float slope_last = 0, slope_wave = 0, slope_slope = 1e-9f;
    for (int i = -half_length; i <= half_length - 2; i += 2) {
      const float last = ReadSmoothly(history, last_place + i).value;
      const Reading now = ReadSmoothly(history, place + i);
      wave_last += now.value * last;
      wave_wave += now.value * now.value;
      slope_last += now.slope * last;
      slope_wave += now.slope * now.value;
      slope_slope += now.slope * now.slope;
    }
    const float gain = wave_last / wave_wave;
    if (gain < 0.1f) break;
    place = std::clamp(place + std::clamp((slope_last - gain * slope_wave) /
                                              (gain * slope_slope),
                                          -1.f, 1.f),
                       lowest, highest);
    curvature = slope_slope / wave_wave;
  }
  if (curvature <= 0) return place;

  // A little towards the louder side, as far as the preference in FindSample()
  // moves the top of the correlation: without it the places drift off the pulse
  // of a real voice. At most 0.00025 of a period, 0.43 cents while it lasts.
  const float loudness = Loudness(history, nearest_sample, 0.3f);
  const float pull =
      0.02f * 0.3f * 0.5f *
      (std::fabs(history.At(nearest_sample + kLoudnessReach + 1)) -
       std::fabs(history.At(nearest_sample - kLoudnessReach - 1))) /
      (loudness * loudness);
  return std::clamp(
      place + std::clamp(pull / curvature, -2.5e-4f * length, 2.5e-4f * length),
      lowest, highest);
}

float Rms(const AudioHistory& history, int64_t sample, int half_length) {
  float energy = 0;
  int count = 0;
  for (int i = -half_length; i <= half_length; i += 2, count++) {
    const float x = history.At(sample + i);
    energy += x * x;
  }
  return std::sqrt(energy / std::max(count, 1));
}

// Returns the normalised correlation of the waves around two samples.
float Similarity(const AudioHistory& history, int64_t sample, int64_t last,
                 int half_length) {
  float products = 0, squares = 1e-9f, last_squares = 1e-9f;
  for (int i = -half_length; i <= half_length; i += 2) {
    const float x = history.At(sample + i), y = history.At(last + i);
    products += x * y;
    squares += x * x;
    last_squares += y * y;
  }
  return products / std::sqrt(squares * last_squares);
}

}  // namespace

void PeriodTracker::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  const Period first = {0, 0, sample_rate / 200, 0, 0, false};
  std::fill(periods_, periods_ + kPeriods, first);
  count_ = 1;

  recent_rms_ = 0;
  steady_periods_ = 0;
  is_held_ = false;
  held_since_ = 0;
  last_held_ = -1000000;  // long ago
}

void PeriodTracker::Clear(int64_t now) {
  for (Period& period : periods_) period.voiced = false;
  steady_periods_ = 0;
  is_held_ = false;
  last_held_ = now - static_cast<int64_t>(sample_rate_);
}

void PeriodTracker::Update(const AudioHistory& history,
                           const PitchDetector& pitch) {
  const Period& last = period(count_ - 1);
  const bool voiced = pitch.voiced();
  const float length =
      voiced ? pitch.period() : sample_rate_ * kUnvoicedSeconds;
  const int half_length = static_cast<int>(length * 0.5f);
  const int reach = voiced ? static_cast<int>(length * kReach) + 1 : 0;
  const int64_t expected = last.sample + static_cast<int64_t>(length + 0.5f);
  const int needed_after = std::max(half_length, kLoudnessReach + 1);
  if (history.end() - 1 < expected + reach + needed_after) return;

  const int64_t sample =
      voiced ? FindSample(history, last, expected, reach, half_length)
             : expected;
  const float rms = Rms(history, sample, half_length);
  const bool is_loud = voiced && rms > 0.07f * pitch.level();
  const float similarity =
      is_loud && last.voiced
          ? Similarity(history, sample, last.sample, half_length)
          : 0;
  recent_rms_ =
      std::max(rms, recent_rms_ * std::exp(-length / (0.30f * sample_rate_)));

  const double fraction = last.place - last.sample;
  const double place =
      voiced && last.voiced
          ? AlignPlace(history, last.place, sample + fraction, sample,
                       half_length, length, expected - reach + fraction,
                       expected + reach + fraction)
          : static_cast<double>(sample);
  periods_[count_ % kPeriods] = {std::llround(place), place,  length, rms,
                                 similarity,          is_loud};
  count_++;

  UpdateHold(
      is_loud && rms > 0.42f * recent_rms_ && rms > 0.12f * pitch.level(),
      history.end());
}

void PeriodTracker::UpdateHold(bool is_steady, int64_t now) {
  steady_periods_ = is_steady ? steady_periods_ + 1 : 0;
  if (!is_steady && is_held_) {
    is_held_ = false;
    last_held_ = now;
  } else if (steady_periods_ >= kPeriodsToHold && !is_held_) {
    is_held_ = true;
    held_since_ = now;
  }
}

}  // namespace multivoicer
