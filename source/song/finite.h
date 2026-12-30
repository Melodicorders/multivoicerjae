// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_SONG_FINITE_H_
#define MULTIVOICER_SONG_FINITE_H_

#include <cstdint>
#include <cstring>

namespace multivoicer {

// Returns whether x is neither infinite nor NaN. Under -ffast-math the compiler
// believes that there are no such numbers. It drops std::isfinite(), and a test
// of the bits as well, unless they are volatile.
inline bool IsFinite(double x) {
  constexpr uint64_t kExponent = 0x7FF0000000000000;
  uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  const volatile uint64_t kept_bits = bits;
  return (kept_bits & kExponent) != kExponent;
}

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_FINITE_H_
