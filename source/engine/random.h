// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_RANDOM_H_
#define MULTIVOICER_ENGINE_RANDOM_H_

#include <cstdint>

namespace multivoicer {

// Random numbers that are the same on every platform for the same seed, so that
// two exports of a song are alike. Uniform, but not independent enough for
// noise. A linear congruential generator modulo 2^32: `ranqd1` of Press et al.,
// "Numerical Recipes in C", 2nd ed., section 7.1.
class Random {
 public:
  explicit Random(uint32_t seed) : state_(seed) {}

  // Returns a number from -1 to 1, both included.
  float Next() {
    state_ = state_ * 1664525u + 1013904223u;
    return static_cast<int32_t>(state_) * (1.0f / 2147483648.0f);
  }

 private:
  uint32_t state_;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_RANDOM_H_
