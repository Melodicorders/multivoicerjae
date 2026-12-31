// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pressed_keys.h"

#include <gtest/gtest.h>

namespace multivoicer {
namespace {

TEST(PressedKeysTest, AKeyIsUpWhenAllItsNotesHaveEnded) {
  PressedKeys keys;
  EXPECT_FALSE(keys.IsDown(60));
  keys.Press(60, false);
  keys.Press(60, false);
  EXPECT_FALSE(keys.Lift(60));
  EXPECT_TRUE(keys.IsDown(60));
  EXPECT_TRUE(keys.Lift(60));
  EXPECT_FALSE(keys.IsDown(60));
  EXPECT_TRUE(keys.Lift(60));
  keys.Press(60, false);
  EXPECT_TRUE(keys.IsDown(60));
}

TEST(PressedKeysTest, MayIgnoreOrForgetRepeats) {
  PressedKeys keys;
  keys.Press(60, true);
  keys.Press(60, true);
  EXPECT_TRUE(keys.Lift(60));

  for (int i = 0; i < 3; i++) keys.Press(60, false);
  keys.ForgetRepeats();
  EXPECT_FALSE(keys.IsDown(61));
  EXPECT_TRUE(keys.Lift(60));
}

TEST(PressedKeysTest, StaysDownAfterAnyNumberOfRepeats) {
  PressedKeys keys;
  for (int i = 0; i < 256; i++) keys.Press(60, false);
  EXPECT_TRUE(keys.IsDown(60));
}

TEST(PressedKeysTest, FindsThePitchClassesAndLiftsAll) {
  PressedKeys keys;
  for (int key : {0, 60, 64, 127}) keys.Press(key, false);
  EXPECT_EQ(keys.FindPitchClasses(), 1 << 0 | 1 << 4 | 1 << 7);
  keys.LiftAll();
  EXPECT_EQ(keys.FindPitchClasses(), 0);
}

}  // namespace
}  // namespace multivoicer
