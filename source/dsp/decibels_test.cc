// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/decibels.h"

#include <gtest/gtest.h>

#include <cmath>

namespace multivoicer {
namespace {

TEST(DbToGainTest, MatchesTheFormula) {
  for (int db = -80; db <= 40; db += 5) {
    EXPECT_NEAR(DbToGain(static_cast<float>(db)) / std::pow(10, db / 20.), 1,
                1e-5)
        << db;
  }
}

}  // namespace
}  // namespace multivoicer
