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

constexpr int kCMajorScale = 0xAB5;
constexpr int kCMajorPentatonic = 0x295;

TEST(NoteAtIntervalTest, CountsTheStepsOfASevenNoteScale) {
  // Thirds above C, D and E: C-E, D-F, E-G, whichever third was asked for.
  for (int third : {3, 4}) {
    EXPECT_EQ(NoteAtInterval(60, third, kCMajorScale), 64);
    EXPECT_EQ(NoteAtInterval(62, third, kCMajorScale), 65);
    EXPECT_EQ(NoteAtInterval(64, third, kCMajorScale), 67);
    EXPECT_EQ(NoteAtInterval(64, -third, kCMajorScale), 60);
  }
  EXPECT_EQ(NoteAtInterval(62, 12, kCMajorScale), 74);
  EXPECT_EQ(NoteAtInterval(62, 0, kCMajorScale), 62);
}

TEST(NoteAtIntervalTest, TakesTheNearestNoteOfOtherScales) {
  // The scale is C D E G A.
  EXPECT_EQ(NoteAtInterval(60, 7, kCMajorPentatonic), 67);
  EXPECT_EQ(NoteAtInterval(60, 5, kCMajorPentatonic), 64);
  EXPECT_EQ(NoteAtInterval(60, 11, kCMajorPentatonic), 72);
  // Of two as near, the one nearer to C.
  EXPECT_EQ(NoteAtInterval(60, 8, kCMajorPentatonic), 67);
  EXPECT_EQ(NoteAtInterval(60, -4, kCMajorPentatonic), 57);
}

TEST(NoteAtIntervalTest, TheUnisonIsTheNoteAlsoOutsideTheScale) {
  EXPECT_EQ(NoteAtInterval(61, 0, kCMajorPentatonic), 61);
}

TEST(NoteAtIntervalTest, AnyOtherIntervalIsAnotherNote) {
  // One semitone above C the nearest are C and D.
  EXPECT_EQ(NoteAtInterval(60, 1, kCMajorPentatonic), 62);
  EXPECT_EQ(NoteAtInterval(60, 1, 1), 72);  // C alone
}

TEST(NoteAtIntervalTest, WithoutAScaleIsExact) {
  EXPECT_EQ(NoteAtInterval(60, 4, 0xFFF), 64);
  EXPECT_EQ(NoteAtInterval(60, 4, 0), 64);
}

}  // namespace
}  // namespace multivoicer
