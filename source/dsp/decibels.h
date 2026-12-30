// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_DECIBELS_H_
#define MULTIVOICER_DSP_DECIBELS_H_

#include <cmath>

namespace multivoicer {

// Returns 10^(db / 20).
inline float DbToGain(float db) {
  return std::exp2(db * 0.166096405f);  // log2(10) / 20
}

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_DECIBELS_H_
