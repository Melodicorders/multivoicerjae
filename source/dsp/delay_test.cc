// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/delay.h"

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Noise;

constexpr float kRate = 48000;
constexpr int kFadeSamples = 960;     // 20 ms
constexpr int kTailSamples = 240;     // 5 ms
constexpr int kLongestDelay = 19200;  // 0.4 s

std::unique_ptr<Delay> NewDelay(int samples) {
  auto delay = std::make_unique<Delay>();
  delay->Prepare(kRate);
  delay->SetDelay(samples);
  return delay;
}

// Runs the signal through the left side, with silence on the right.
std::vector<float> Play(Delay& delay, std::vector<float> signal) {
  for (float& sample : signal) {
    float right = 0;
    delay.Process(sample, right);
    EXPECT_EQ(right, 0);
  }
  return signal;
}

// Expects `output` to be `input`, `delay` samples late, from sample `begin` on.
void ExpectDelayed(const std::vector<float>& output,
                   const std::vector<float>& input, int delay, int begin) {
  for (size_t i = begin; i < output.size(); i++) {
    const float expected =
        i < static_cast<size_t>(delay) ? 0 : input[i - delay];
    ASSERT_EQ(output[i], expected) << "sample " << i;
  }
}

TEST(DelayTest, DelaysFromTheFirstSampleWithinItsLimits) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  const int asked_and_given[][2] = {
      {-5, 0}, {0, 0}, {1, 1}, {4800, 4800}, {30000, kLongestDelay}};
  for (const auto& [asked, given] : asked_and_given) {
    SCOPED_TRACE(asked);
    auto delay = NewDelay(asked);
    ExpectDelayed(Play(*delay, input), input, given, 0);
  }
}

TEST(DelayTest, CrossfadesWithoutChangingAConstant) {
  auto delay = NewDelay(0);
  const std::vector<float> constant(4800, 0.5f);
  Play(*delay, constant);
  delay->SetDelay(480);
  for (float sample : Play(*delay, constant)) EXPECT_NEAR(sample, 0.5f, 1e-6);
}

TEST(DelayTest, LatestRequestDuringAFadeWinsAfterIt) {
  const std::vector<float> input = Noise(1, 0.5f, 4800);
  for (int latest : {0, 300}) {
    SCOPED_TRACE(latest);
    auto delay = NewDelay(0);
    std::vector<float> output;
    for (size_t i = 0; i < input.size(); i++) {
      if (i == 1) delay->SetDelay(100);
      if (i == 11) delay->SetDelay(200);
      if (i == 21) delay->SetDelay(latest);
      output.push_back(Play(*delay, {input[i]})[0]);
    }
    // The first fade goes to 100, and only then does the second begin.
    EXPECT_EQ(output[kFadeSamples + 1], input[kFadeSamples + 1 - 100]);
    ExpectDelayed(output, input, latest, 2 * kFadeSamples + 1);
  }
}

TEST(DelayTest, JumpFadesTheOldSoundOutAndTheNewOneIn) {
  const std::vector<float> ones(4800, 1);
  auto delay = NewDelay(1000);
  Play(*delay, ones);
  delay->Jump();
  delay->SetDelay(kTailSamples);
  const std::vector<float> output = Play(*delay, ones);
  for (int i = 0; i < kTailSamples; i++) {
    EXPECT_NEAR(output[i], 1 - i / 240.f, 1e-6) << i;
    EXPECT_NEAR(output[kTailSamples + i], i / 240.f, 1e-6) << i;
  }
}

TEST(DelayTest, ClearForgetsAtOnce) {
  auto delay = NewDelay(1000);
  Play(*delay, Noise(1, 0.5f, 4800));
  delay->Jump();
  Play(*delay, {0});
  EXPECT_TRUE(delay->IsRinging());
  delay->Clear();
  EXPECT_FALSE(delay->IsRinging());
  EXPECT_TRUE(delay->IsAtStart());
  delay->SetDelay(1000);
  const std::vector<float> silence(4800);
  EXPECT_EQ(Play(*delay, silence), silence);
}

TEST(DelayTest, RingsUntilTheLastSampleIsOut) {
  auto delay = NewDelay(100);
  EXPECT_FALSE(delay->IsRinging());
  Play(*delay, {1});
  std::vector<float> output;
  while (delay->IsRinging() && output.size() < 1000) {
    output.push_back(Play(*delay, {0})[0]);
  }
  ASSERT_EQ(output.size(), 100);
  EXPECT_EQ(output.back(), 1);
}

TEST(DelayTest, DropsOnlyTheOldestSoundAfterManyJumps) {
  // 80 passages would be heard at once, and it remembers 64. What sounds here
  // comes from the latest ten, so every jump must sound like the one before.
  auto delay = NewDelay(30);
  std::vector<float> output;
  for (int i = 0; i < 200; i++) {
    for (float sample : Play(*delay, {1, 1, 1})) output.push_back(sample);
    delay->Jump();
    delay->SetDelay(30);
  }
  EXPECT_GT(output[99] + output[100] + output[101], 0);
  for (size_t i = 99; i < output.size(); i++) {
    ASSERT_EQ(output[i], output[i - 3]) << "sample " << i;
  }
}

}  // namespace
}  // namespace multivoicer
