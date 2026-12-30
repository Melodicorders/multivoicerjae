// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_MUSIC_INTERVAL_H_
#define MULTIVOICER_MUSIC_INTERVAL_H_

#include <cstdlib>

namespace multivoicer {

// Returns the steps of a seven-note scale that an interval is named after: 3 or
// 4 semitones are a third, so 2; an octave is 7; the tritone counts as a
// fourth. Keeps the sign.
inline int GenericSteps(int semitones) {
  static constexpr int kSteps[12] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6};
  const int magnitude = std::abs(semitones);
  const int steps = magnitude / 12 * 7 + kSteps[magnitude % 12];
  return semitones < 0 ? -steps : steps;
}

}  // namespace multivoicer

#endif  // MULTIVOICER_MUSIC_INTERVAL_H_
