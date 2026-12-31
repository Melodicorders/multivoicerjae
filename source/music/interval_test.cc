// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/interval.h"

#include <gtest/gtest.h>

namespace multivoicer {
namespace {

TEST(GenericStepsTest, MatchesTheIntervalNames) {
  // From the unison to the octave; the tritone, 6, counts as a fourth.
  const int expected[] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6, 7};
  for (int semitones = 0; semitones <= 12; semitones++) {
    EXPECT_EQ(GenericSteps(semitones), expected[semitones]) << semitones;
  }
}

TEST(GenericStepsTest, KeepsTheSignAndAddsSevenPerOctave) {
  for (int semitones = 0; semitones <= 36; semitones++) {
    EXPECT_EQ(GenericSteps(-semitones), -GenericSteps(semitones)) << semitones;
    EXPECT_EQ(GenericSteps(semitones + 12), GenericSteps(semitones) + 7)
        << semitones;
  }
}

}  // namespace
}  // namespace multivoicer
