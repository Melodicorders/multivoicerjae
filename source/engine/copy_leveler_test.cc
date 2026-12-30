// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/copy_leveler.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>

namespace multivoicer {
namespace {

constexpr int kRate = 48000;

class CopyLevelerTest : public testing::Test {
 protected:
  CopyLevelerTest() { leveler_.Prepare(kRate); }

  // Plays two copies for `seconds`: a tone of power 1 and the same tone times
  // `second` on the left, one alone on the right. Returns the gains at the end.
  struct Gains {
    double left;
    double right;
  };
  Gains Play(double second, double seconds, bool has_copies = true) {
    Gains gains = {};
    for (int i = 0; i < seconds * kRate; i++) {
      now_++;
      const auto tone = static_cast<float>(
          std::sqrt(2) * std::sin(2 * M_PI * 1000.3 * now_ / kRate));
      const auto other = static_cast<float>(second * tone);
      const float sum = tone + other;
      float left = sum;
      float right = tone;
      leveler_.Process(tone * tone + other * other, tone * tone, has_copies,
                       now_, left, right);
      if (std::fabs(tone) > 0.1) gains = {left / sum, right / tone};
    }
    return gains;
  }

  CopyLeveler leveler_;
  int64_t now_ = 0;
};

TEST_F(CopyLevelerTest, HoldsTheSumAtThePowerOfStrangers) {
  // Two that add up would have four times the power of one, not twice.
  const Gains gains = Play(1, 2);
  EXPECT_NEAR(gains.left, std::sqrt(0.5), 0.01);
  EXPECT_NEAR(gains.right, 1, 0.01);
  // One that takes half of the other away: 1.25 instead of 0.25.
  EXPECT_NEAR(Play(-0.5, 2).left, std::sqrt(5), 0.02);
}

TEST_F(CopyLevelerTest, RaisesTheSumByAtMost12Db) {
  EXPECT_NEAR(Play(-0.99, 3).left, 4, 0.01);
}

TEST_F(CopyLevelerTest, ReactsIn120Ms) {
  // After a time constant the powers are at 63% of the new and 37% of the old.
  Play(0, 2);
  const double gain = Play(1, 0.12).left;
  const double expected = std::sqrt((2 * 0.63 + 0.37) / (4 * 0.63 + 0.37));
  EXPECT_NEAR(gain, expected, 0.02);
}

TEST_F(CopyLevelerTest, GoesBackToNeutralWithoutCopies) {
  EXPECT_TRUE(leveler_.IsNeutral());
  Play(1, 1);
  EXPECT_FALSE(leveler_.IsNeutral());
  Play(1, 0.5, false);
  EXPECT_TRUE(leveler_.IsNeutral());
}

TEST_F(CopyLevelerTest, StartsAnewWhenPrepared) {
  Play(1, 1);
  leveler_.Prepare(kRate);
  EXPECT_TRUE(leveler_.IsNeutral());
}

}  // namespace
}  // namespace multivoicer
