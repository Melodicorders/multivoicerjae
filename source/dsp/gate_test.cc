// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/gate.h"

#include <gtest/gtest.h>

#include <cmath>

namespace multivoicer {
namespace {

constexpr float kThresholdDb = -20;  // a key of 0.1

// Runs the gate on ones and returns the last output, which is its gain.
float Play(Gate& gate, float threshold_db, float key, int samples) {
  float frame[2] = {1, 1};
  for (int i = 0; i < samples; i++) {
    frame[0] = frame[1] = 1;
    gate.Process(threshold_db, key, frame);
  }
  EXPECT_EQ(frame[0], frame[1]);
  return frame[0];
}

class GateTimingTest : public testing::TestWithParam<float> {};

TEST_P(GateTimingTest, MatchesTheStatedTimes) {
  const float rate = GetParam();
  Gate gate;
  gate.Prepare(rate);
  Play(gate, kThresholdDb, 1, static_cast<int>(0.1f * rate));

  // The envelope takes 12 ms x ln 20 to fall from 1 to half the threshold, and
  // the gate then holds for 60 ms.
  int samples_open = 0;
  while (Play(gate, kThresholdDb, 0, 1) > 0.999f) samples_open++;
  EXPECT_NEAR(samples_open / rate, 0.012 * std::log(20.) + 0.06, 0.0005);

  EXPECT_NEAR(Play(gate, kThresholdDb, 0, static_cast<int>(0.05f * rate)),
              std::exp(-1.), 0.005);
  Play(gate, kThresholdDb, 0, static_cast<int>(rate));
  EXPECT_NEAR(Play(gate, kThresholdDb, 1, static_cast<int>(0.002f * rate)),
              1 - std::exp(-1.), 0.01);
}

INSTANTIATE_TEST_SUITE_P(SampleRates, GateTimingTest,
                         testing::Values(44100.f, 48000.f, 96000.f, 192000.f));

TEST(GateTest, StaysAsItIsBetweenHalfAndFullThreshold) {
  Gate gate;
  gate.Prepare(48000);
  Play(gate, kThresholdDb, 1, 4800);
  EXPECT_GT(Play(gate, kThresholdDb, 0.07f, 48000), 0.999f);

  Play(gate, kThresholdDb, 0, 96000);
  EXPECT_LT(Play(gate, kThresholdDb, 0.07f, 48000), 0.001f);
}

TEST(GateTest, OpensFullyWhenSwitchedOff) {
  Gate gate;
  gate.Prepare(48000);
  EXPECT_LT(Play(gate, kThresholdDb, 0, 96000), 0.001f);
  EXPECT_EQ(Play(gate, -80, 0, 4800), 1);
}

}  // namespace
}  // namespace multivoicer
