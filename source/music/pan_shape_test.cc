// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/pan_shape.h"

#include <gtest/gtest.h>

namespace multivoicer {
namespace {

TEST(PanShapeTest, StandardIsAParabolaFromA2) {
  PanShape shape;
  shape.width = 0.8f;
  EXPECT_EQ(shape.LimitAt(30), 0);
  EXPECT_EQ(shape.LimitAt(45), 0);
  EXPECT_FLOAT_EQ(shape.LimitAt(54), 0.4f);  // a quarter of the way: half
  EXPECT_FLOAT_EQ(shape.LimitAt(81), 0.8f);
  EXPECT_FLOAT_EQ(shape.LimitAt(100), 0.8f);
}

TEST(PanShapeTest, CustomAndChoirAreAFloorThenALine) {
  PanShape shape;
  shape.start_note = 50;
  shape.floor = 0.2f;
  shape.slope = 0.05f;
  for (PanMode mode : {PanMode::kCustom, PanMode::kChoir}) {
    shape.mode = mode;
    EXPECT_FLOAT_EQ(shape.LimitAt(40), 0.2f);
    EXPECT_FLOAT_EQ(shape.LimitAt(50), 0.2f);
    EXPECT_FLOAT_EQ(shape.LimitAt(54), 0.4f);
    EXPECT_FLOAT_EQ(shape.LimitAt(100), 1);
  }
}

}  // namespace
}  // namespace multivoicer
