// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/scale.h"

#include <gtest/gtest.h>

#include <vector>

namespace multivoicer {
namespace {

TEST(PitchClassTest, CountsFromCInEveryOctave) {
  EXPECT_EQ(PitchClass(0), 0);
  EXPECT_EQ(PitchClass(127), 7);
  EXPECT_EQ(PitchClass(-1), 11);
  EXPECT_EQ(PitchClass(-12), 0);
}

TEST(ScalesTest, HaveTheRightNotes) {
  // In semitones above the tonic, in the order of kScales. The custom scale has
  // no notes of its own.
  const std::vector<int> expected[kNumScales] = {
      {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
      {0, 2, 4, 5, 7, 9, 11},
      {0, 2, 3, 5, 7, 8, 10},
      {0, 2, 3, 5, 7, 8, 11},
      {0, 2, 3, 5, 7, 9, 11},
      {0, 2, 3, 5, 7, 9, 10},
      {0, 1, 3, 5, 7, 8, 10},
      {0, 2, 4, 6, 7, 9, 11},
      {0, 2, 4, 5, 7, 9, 10},
      {0, 1, 3, 5, 6, 8, 10},
      {0, 2, 4, 7, 9},
      {0, 3, 5, 7, 10},
      {0, 3, 5, 6, 7, 10},
      {}};
  for (int i = 0; i < kNumScales; i++) {
    std::vector<int> notes;
    for (int note = 0; note < 12; note++) {
      if (IsInScale(kScales[i].mask, note)) notes.push_back(note);
    }
    EXPECT_EQ(notes, expected[i]) << kScales[i].name;
    EXPECT_EQ(NumNotes(kScales[i].mask), expected[i].size()) << kScales[i].name;
  }
}

TEST(ScaleMaskInKeyTest, MovesEveryNoteByTheKey) {
  for (const Scale& scale : kScales) {
    for (int key = 0; key < 12; key++) {
      const int moved = ScaleMaskInKey(scale.mask, key);
      EXPECT_EQ(moved & ~0xFFF, 0) << scale.name << " in " << key;
      for (int note = 0; note < 12; note++) {
        EXPECT_EQ(IsInScale(moved, note + key), IsInScale(scale.mask, note))
            << scale.name << " in " << key << ", note " << note;
      }
    }
  }
}

}  // namespace
}  // namespace multivoicer
