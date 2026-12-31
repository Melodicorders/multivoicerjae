// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/support/signal.h"

#include <gtest/gtest.h>

#include <limits>

namespace multivoicer::testing_support {
namespace {

// Fails if the tests are ever built with fast maths.
TEST(IsFiniteTest, RejectsNanAndInfinity) {
  EXPECT_TRUE(IsFinite({0, 1e30f}));
  EXPECT_FALSE(IsFinite({0, std::numeric_limits<float>::quiet_NaN()}));
  EXPECT_FALSE(IsFinite({0, std::numeric_limits<float>::infinity()}));
}

TEST(RmsDbTest, MeasuresASine) {
  EXPECT_NEAR(RmsDb(Sine(1000, 1, 48000, 48000), 0, 48000), -3.0103, 1e-3);
}

}  // namespace
}  // namespace multivoicer::testing_support
