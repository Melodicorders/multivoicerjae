// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/mono_input.h"

#include <gtest/gtest.h>

#include <limits>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

// Returns the last sample of a second of two constant inputs.
float MixConstants(float left, float right) {
  MonoInput input;
  const std::vector<float> lefts(48000, left);
  const std::vector<float> rights(48000, right);
  std::vector<float> mono(48000);
  input.Mix(lefts.data(), rights.data(), mono.data(), 48000);
  return mono.back();
}

TEST(MonoInputTest, MixesBothSides) {
  EXPECT_FLOAT_EQ(MixConstants(0.4f, 0.2f), 0.3f);
}

TEST(MonoInputTest, OneSideAloneIsAtFullLevel) {
  EXPECT_EQ(MixConstants(0.4f, 0), 0.4f);
  EXPECT_EQ(MixConstants(0, 0.4f), 0.4f);
  EXPECT_EQ(MixConstants(0.4f, 0.012f), 0.4f);  // 30.5 dB below
  EXPECT_FLOAT_EQ(MixConstants(0.4f, 0.013f), 0.2065f);
  EXPECT_EQ(MixConstants(0.012f, 0.4f), 0.4f);
}

TEST(MonoInputTest, APauseOnOneSideIsNotTakenForAnEmptyOne) {
  MonoInput input;
  std::vector<float> left(4800, 0.4f);
  std::vector<float> right(4800, 0.4f);
  std::vector<float> mono(4800);
  for (int i = 0; i < 10; i++) {
    input.Mix(left.data(), right.data(), mono.data(), 4800);
  }
  right.assign(4800, 0);
  input.Mix(left.data(), right.data(), mono.data(), 4800);
  EXPECT_FLOAT_EQ(mono.back(), 0.2f);
}

TEST(MonoInputTest, BrokenSamplesBecomeSilence) {
  const float broken[] = {std::numeric_limits<float>::infinity(),
                          -std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN(), 8, -1e30f};
  for (float sample : broken) {
    SCOPED_TRACE(sample);
    MonoInput input;
    const float left[] = {sample, 0.5f};
    const float right[] = {sample, 0.5f};
    float mono[2];
    input.Mix(left, right, mono, 2);
    EXPECT_EQ(mono[0], 0);
    EXPECT_EQ(mono[1], 0.5f);
  }
  EXPECT_FLOAT_EQ(MixConstants(7.9f, 7.9f), 7.9f);
}

}  // namespace
}  // namespace multivoicer
