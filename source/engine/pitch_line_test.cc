// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_line.h"

#include <gtest/gtest.h>

#include <cmath>

namespace multivoicer {
namespace {

constexpr int kRate = 48000;

TEST(PitchLineTest, IsBlindToAVibratoOf5Point6Hz) {
  PitchLine line;
  line.Prepare(kRate);
  line.Start(60, 0);
  for (int now = 1; now < kRate; now++) {
    const double phase = 2 * M_PI * now / (0.18 * kRate);
    line.Add(static_cast<float>(60 + 0.5 * std::sin(phase)), now);
    if (now > 0.18 * kRate) {
      ASSERT_NEAR(line.mean(), 60, 0.005) << now;
    }
  }
}

TEST(PitchLineTest, IsTheMeanOfTheLast180Points) {
  PitchLine line;
  line.Prepare(kRate);
  line.Start(0, 0);
  for (int i = 1; i <= 1000; i++) {
    line.Add(static_cast<float>(i), i * 48);
    ASSERT_FLOAT_EQ(line.mean(), i < 180 ? i / 2.f : i - 89.5f);
  }
}

TEST(PitchLineTest, TakesOnePointPerMs) {
  PitchLine line;
  line.Prepare(kRate);
  line.Start(60, 100);
  line.Add(62, 147);
  EXPECT_EQ(line.mean(), 60);
  line.Add(62, 148);
  EXPECT_EQ(line.mean(), 61);
}

TEST(PitchLineTest, RoundingErrorsDoNotLast) {
  PitchLine line;
  line.Prepare(kRate);
  line.Start(1e20f, 0);  // the points after it are lost in the sum
  for (int i = 1; i < 600; i++) line.Add(60, i * 48);
  EXPECT_EQ(line.mean(), 60);
}

TEST(PitchLineTest, ANewNoteForgetsTheLast) {
  PitchLine line;
  line.Prepare(kRate);
  EXPECT_EQ(line.mean(), 69);
  line.Start(60, 0);
  line.Add(61, 48);
  line.Start(70, 49);
  EXPECT_EQ(line.mean(), 70);
}

}  // namespace
}  // namespace multivoicer
