// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/de_esser.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;
constexpr int kSamplesPerUpdate = 8;

// Runs a stereo signal through the de-esser, in place.
void Play(DeEsser& de_esser, float amount_percent, std::vector<float>& left,
          std::vector<float>& right) {
  for (size_t i = 0; i < left.size(); i++) {
    if (i % kSamplesPerUpdate == 0) de_esser.Update(true, amount_percent);
    float frame[2] = {left[i], right[i]};
    de_esser.Process(2, 1, frame);
    left[i] = frame[0];
    right[i] = frame[1];
  }
}

TEST(DeEsserTest, ActsAlikeAtEveryLevel) {
  float gains[2];
  for (int k = 0; k < 2; k++) {
    const float level = k == 0 ? 0.3f : 0.01f;
    std::vector<float> signal = Sine(200, level, kRate, 48000);
    const std::vector<float> hiss = Sine(8000, 1.9f * level, kRate, 48000);
    for (size_t i = 0; i < signal.size(); i++) signal[i] += hiss[i];
    std::vector<float> right = signal;
    DeEsser de_esser;
    de_esser.Prepare(kRate);
    de_esser.Configure(true);
    Play(de_esser, 20, signal, right);
    gains[k] = de_esser.reported_gain();
  }
  EXPECT_NEAR(gains[0], gains[1], 0.001);
  // On the slope of its curve: neither idle nor at its floor, 0.5.
  EXPECT_GT(gains[0], 0.55f);
  EXPECT_LT(gains[0], 0.95f);
}

TEST(DeEsserTest, StopsAtItsFloor) {
  std::vector<float> left = Sine(9000, 0.5f, kRate, 48000), right = left;
  DeEsser de_esser;
  de_esser.Prepare(kRate);
  de_esser.Configure(true);
  Play(de_esser, 100, left, right);
  EXPECT_NEAR(20 * std::log10(de_esser.reported_gain()), -18, 0.05);
}

TEST(DeEsserTest, LeavesLowNotesAlone) {
  const std::vector<float> input = Sine(100, 0.5f, kRate, 48000);
  std::vector<float> left = input, right = input;
  DeEsser de_esser;
  de_esser.Prepare(kRate);
  de_esser.Configure(true);
  Play(de_esser, 100, left, right);
  EXPECT_EQ(left, input);
}

TEST(DeEsserTest, CutsEachChannelByItsOwnHiss) {
  // Far above the split at 5.5 kHz, where the filter hardly shifts the phase.
  const std::vector<float> hiss = Sine(16000, 0.5f, kRate, 48000);
  std::vector<float> left(hiss.size()), right = hiss;
  DeEsser de_esser;
  de_esser.Prepare(kRate);
  de_esser.Configure(true);
  Play(de_esser, 100, left, right);
  EXPECT_EQ(left, std::vector<float>(hiss.size()));
  EXPECT_LT(RmsDb(right, 24000, 48000), RmsDb(hiss, 24000, 48000) - 6);
}

TEST(DeEsserTest, ForgetsItsFilterWhenSwitchedOff) {
  // A filter that still held the low note would hear its end as hiss.
  std::vector<float> left = Sine(100, 1, kRate, 48120), right = left;
  DeEsser de_esser;
  de_esser.Prepare(kRate);
  de_esser.Configure(true);
  Play(de_esser, 100, left, right);

  de_esser.Configure(false);
  de_esser.Configure(true);
  float lowest_gain = 1;
  for (int i = 0; i < 60; i++) {
    std::vector<float> silence(kSamplesPerUpdate), same = silence;
    Play(de_esser, 100, silence, same);
    lowest_gain = std::min(lowest_gain, de_esser.reported_gain());
  }
  EXPECT_EQ(lowest_gain, 1);
}

}  // namespace
}  // namespace multivoicer
