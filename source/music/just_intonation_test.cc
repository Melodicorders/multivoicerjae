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

}  // namespace
}  // namespace multivoicer
