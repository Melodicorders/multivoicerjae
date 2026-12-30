// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_SMOOTHING_H_
#define MULTIVOICER_ENGINE_SMOOTHING_H_

#include <cmath>

namespace multivoicer {

// What need not move at every sample is updated this often, in samples.
inline constexpr int kUpdateInterval = 16;

// Returns the share of the way, 0 to 1, that a smoother with a time constant of
// `seconds` goes in `samples` samples.
inline float SmoothingStep(float seconds, int samples, float sample_rate) {
  return 1 - std::exp(-samples / (seconds * sample_rate));
}

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_SMOOTHING_H_
