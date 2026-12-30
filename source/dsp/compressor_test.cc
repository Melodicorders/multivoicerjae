// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/compressor.h"

#include <gtest/gtest.h>

#include <cmath>

namespace multivoicer {
namespace {

constexpr float kRate = 48000;

// Sends a constant through the compressor and returns the last left output.
// `samples` must be a multiple of kSamplesPerUpdate.
float Play(Compressor& compressor, float threshold_db, float ratio, float left,
           float right, int samples) {
  float frame[2] = {left, right};
  for (int i = 0; i < samples; i++) {
    if (i % Compressor::kSamplesPerUpdate == 0) {
      compressor.Update(threshold_db, ratio);
    }
    frame[0] = left;
    frame[1] = right;
    compressor.Process(threshold_db, frame);
  }
  return frame[0];
}

float FromDb(double db) { return static_cast<float>(std::pow(10, db / 20)); }

TEST(CompressorTest, FollowsTheKnee) {
  const float threshold = -30, ratio = 4;
  const double knee = 8;
  const double slope = 1 - 1 / ratio;
  for (double over : {-6., -2., 0., 2., 6., 20.}) {
    double expected = 0;
    if (over >= knee / 2) {
      expected = over * slope;
    } else if (over > -knee / 2) {
      expected = slope * std::pow(over + knee / 2, 2) / (2 * knee);
    }
    // The louder channel counts, whichever it is.
    const float level = FromDb(threshold + over);
    Compressor left, right;
    left.Prepare(kRate);
    right.Prepare(kRate);
    Play(left, threshold, ratio, level, 0, 48000);
    Play(right, threshold, ratio, 0, level, 48000);
    EXPECT_NEAR(left.reduction_db(), expected, 0.01) << over;
    EXPECT_NEAR(right.reduction_db(), expected, 0.01) << over;
  }
}

TEST(CompressorTest, MakesUpHalfOfWhatAFullScalePeakLoses) {
  Compressor compressor;
  compressor.Prepare(kRate);
  const float quiet = 1e-4f;
  // Full scale is 30 dB over the threshold and loses 22.5.
  EXPECT_NEAR(
      20 * std::log10(Play(compressor, -30, 4, quiet, quiet, 48000) / quiet),
      11.25, 0.01);
}

TEST(CompressorTest, SmoothsWithItsAttackAndRelease) {
  Compressor compressor;
  compressor.Prepare(kRate);
  // 20 dB over the threshold: 15 dB of reduction, through a 6 ms stage.
  Play(compressor, -30, 4, FromDb(-10), 0, 288);
  EXPECT_NEAR(compressor.reduction_db(), 15 * (1 - std::exp(-1.)), 0.4);

  Play(compressor, -30, 4, FromDb(-10), 0, 48000);
  Play(compressor, -30, 4, 0, 0, 6720);  // 140 ms
  const double both_stages =
      (0.14 * std::exp(-1.) - 0.006 * std::exp(-0.14 / 0.006)) / (0.14 - 0.006);
  EXPECT_NEAR(compressor.reduction_db(), 15 * both_stages, 0.2);
}

TEST(CompressorTest, ChangesNothingOnceSwitchedOff) {
  Compressor compressor;
  compressor.Prepare(kRate);
  Play(compressor, -30, 4, 0.5f, 0.5f, 48000);
  EXPECT_NE(Play(compressor, -30, 4, 0.5f, 0.5f, 8), 0.5f);
  EXPECT_EQ(Play(compressor, 0, 4, 0.5f, 0.5f, 48000), 0.5f);
}

}  // namespace
}  // namespace multivoicer
