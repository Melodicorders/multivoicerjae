// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/nearest_note.h"

#include <gtest/gtest.h>

#include "music/just_intonation.h"

namespace multivoicer {
namespace {

constexpr int kChromatic = 0xFFF;
constexpr int kCMajorScale = 0xAB5;
constexpr int kNoNote = -100;

TEST(FindNearestNoteTest, FindsTheNearestNoteOfTheScale) {
  for (int octave = 0; octave < 10; octave++) {
    const int c = 12 * octave;
    EXPECT_EQ(FindNearestNote(c + 1.4f, kChromatic, {}, kNoNote, 0).note,
              c + 1);
    EXPECT_EQ(FindNearestNote(c + 0.9f, kCMajorScale, {}, kNoNote, 0).note, c);
    EXPECT_EQ(FindNearestNote(c + 1.1f, kCMajorScale, {}, kNoNote, 0).note,
              c + 2);
  }
  // C alone: up to an octave apart, so there is always one within reach.
  EXPECT_EQ(FindNearestNote(65.9f, 1, {}, kNoNote, 0).note, 60);
  EXPECT_EQ(FindNearestNote(66.1f, 1, {}, kNoNote, 0).note, 72);
}

TEST(FindNearestNoteTest, HoldsOnToTheNoteInHand) {
  EXPECT_EQ(FindNearestNote(60.7f, kChromatic, {}, 60, 0.25f).note, 61);
  EXPECT_EQ(FindNearestNote(60.6f, kChromatic, {}, 60, 0.25f).note, 60);
  EXPECT_EQ(FindNearestNote(60.6f, kChromatic, {}, 60, 0).note, 61);
  // Also at the end of its reach.
  EXPECT_EQ(FindNearestNote(66.2f, 1, {}, 60, 1).note, 60);
}

TEST(FindNearestNoteTest, AddsTheTriadToTheScaleInTune) {
  // E major in C major: its third is G sharp.
  const Triad e_major = {4, Third::kMajor};
  const NearestNote third =
      FindNearestNote(68, kCMajorScale, e_major, kNoNote, 0);
  EXPECT_EQ(third.note, 68);
  EXPECT_NEAR(third.pitch, 68 - 0.1369, 1e-4);
  const NearestNote other =
      FindNearestNote(69.1f, kCMajorScale, e_major, kNoNote, 0);
  EXPECT_EQ(other.note, 69);
  EXPECT_EQ(other.pitch, 69);
}

TEST(FindNearestNoteTest, WithoutNotesLeavesThePitchAsItIs) {
  const NearestNote nearest = FindNearestNote(60.6f, 0, {}, kNoNote, 0);
  EXPECT_EQ(nearest.note, 61);
  EXPECT_EQ(nearest.pitch, 60.6f);
}

}  // namespace
}  // namespace multivoicer
