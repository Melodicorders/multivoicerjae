// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/random.h"

#include <gtest/gtest.h>

namespace multivoicer {
namespace {

TEST(RandomTest, MatchesTheGenerator) {
  // Whole-number arithmetic, so these hold for every compiler.
  Random random(12345);
  EXPECT_FLOAT_EQ(random.Next(), 0.0408053696f);
  EXPECT_FLOAT_EQ(random.Next(), 0.0330956951f);
  EXPECT_FLOAT_EQ(random.Next(), -0.913688421f);
}

}  // namespace
}  // namespace multivoicer
