// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/presets.h"

#include <gtest/gtest.h>

#include "plugin/parameters.h"

namespace multivoicer {
namespace {

TEST(PresetsTest, TheFirstOneIsTheDefault) {
  for (int i = 0; i < kNumParameters; i++) {
    EXPECT_EQ(PresetValue(0, i), kParameters[i].default_value)
        << kParameters[i].symbol;
  }
}

TEST(PresetsTest, ChangeOnlyTheirOwnParameters) {
  EXPECT_STREQ(kPresetNames[1], "Pitch correction only");
  EXPECT_EQ(PresetValue(1, kTuneOn), 1);
  EXPECT_EQ(PresetValue(1, kTuneSpeed), 25);
  EXPECT_EQ(PresetValue(1, kWidth), kParameters[kWidth].default_value);
  EXPECT_STREQ(kPresetNames[7], "Vowel keyboard");
  EXPECT_EQ(PresetValue(7, kPadNotes), 1);
  EXPECT_EQ(PresetValue(7, kTuneOn), 0);
}

TEST(PresetsTest, StayWithinTheRanges) {
  for (int preset = 0; preset < kNumPresets; preset++) {
    for (int i = 0; i < kNumParameters; i++) {
      SCOPED_TRACE(testing::Message()
                   << kPresetNames[preset] << ", " << kParameters[i].symbol);
      EXPECT_GE(PresetValue(preset, i), kParameters[i].lowest);
      EXPECT_LE(PresetValue(preset, i), kParameters[i].highest);
    }
  }
}

}  // namespace
}  // namespace multivoicer
