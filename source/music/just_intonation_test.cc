// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/just_intonation.h"

#include <gtest/gtest.h>

#include <cmath>

namespace multivoicer {
namespace {

TEST(CentsFromEqualTest, MatchesTheRatios) {
  EXPECT_NEAR(CentsFromEqual(4, Third::kMajor), 1200 * std::log2(5 / 4.) - 400,
              1e-4);
  EXPECT_NEAR(CentsFromEqual(3, Third::kMinor), 1200 * std::log2(6 / 5.) - 300,
              1e-4);
  for (Third third : {Third::kNone, Third::kMinor, Third::kMajor}) {
    EXPECT_NEAR(CentsFromEqual(7, third), 1200 * std::log2(3 / 2.) - 700, 1e-4);
  }
}

TEST(CentsFromEqualTest, LeavesOtherNotesAlone) {
  for (int semitones : {0, 1, 2, 3, 5, 6, 8, 9, 10, 11}) {
    EXPECT_EQ(CentsFromEqual(semitones, Third::kMajor), 0) << semitones;
  }
  EXPECT_EQ(CentsFromEqual(4, Third::kMinor), 0);
}

TEST(TriadTest, HasItsThreeNotesInEveryOctave) {
  const Triad a_minor = {9, Third::kMinor};
  for (int note = 0; note < 128; note++) {
    const int pitch_class = note % 12;
    const bool is_in = pitch_class == 9 || pitch_class == 0 || pitch_class == 4;
    EXPECT_EQ(IsInTriad(note, a_minor), is_in) << note;
    EXPECT_FALSE(IsInTriad(note, Triad())) << note;
  }
  EXPECT_FALSE(IsInTriad(3, {0, Third::kNone}));
  EXPECT_FALSE(IsInTriad(4, {0, Third::kNone}));
}

TEST(TriadTest, TunesOnlyItsOwnNotes) {
  const Triad a_minor = {9, Third::kMinor};
  EXPECT_EQ(SemitonesFromEqual(69, a_minor), 0);
  EXPECT_FLOAT_EQ(SemitonesFromEqual(72, a_minor),
                  CentsFromEqual(3, Third::kMinor) / 100);
  EXPECT_FLOAT_EQ(SemitonesFromEqual(76, a_minor),
                  CentsFromEqual(7, Third::kMinor) / 100);
  EXPECT_EQ(SemitonesFromEqual(70, a_minor), 0);
}

}  // namespace
}  // namespace multivoicer
