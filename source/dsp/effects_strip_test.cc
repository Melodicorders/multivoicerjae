// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// What the strip adds to its stages: their order, gliding and switching. The
// stages have tests of their own.
#include "dsp/effects_strip.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::LargestStep;
using testing_support::Noise;
using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;

std::unique_ptr<EffectsStrip> NewStrip(const EffectsSettings& settings) {
  auto strip = std::make_unique<EffectsStrip>();
  strip->Prepare(kRate);
  strip->SetTarget(settings);
  return strip;
}

// Runs the same signal through both sides, as its own gate key, and returns the
// left one.
std::vector<float> Play(EffectsStrip& strip, std::vector<float> signal) {
  for (float& sample : signal) {
    float right = sample;
    strip.Process(sample, right, sample);
  }
  return signal;
}

TEST(EffectsStripTest, ChangesNothingWhenNeutralOrSwitchedOff) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  EffectsSettings settings;
  EXPECT_EQ(Play(*NewStrip(settings), input), input);

  settings.drive_percent = 50;
  settings.low_pass_hz = 1000;
  settings.trim = 0.5f;
  auto strip = NewStrip(settings);
  EXPECT_NE(Play(*strip, input), input);
  settings.enabled = false;
  strip->SetTarget(settings);
  Play(*strip, input);
  EXPECT_EQ(Play(*strip, input), input);
}

TEST(EffectsStripTest, EverySettingIsHeard) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  const auto expect_heard = [&input](float EffectsSettings::* setting,
                                     float value) {
    EffectsSettings settings;
    settings.*setting = value;
    EXPECT_NE(Play(*NewStrip(settings), input), input) << value;
  };
  expect_heard(&EffectsSettings::gate_db, 0);
  expect_heard(&EffectsSettings::high_pass_hz, 22);
  expect_heard(&EffectsSettings::de_ess_percent, 100);
  expect_heard(&EffectsSettings::threshold_db, -30);
  expect_heard(&EffectsSettings::drive_percent, 10);
  expect_heard(&EffectsSettings::low_boost_db, 1);
  expect_heard(&EffectsSettings::low_boost_db, -1);
  expect_heard(&EffectsSettings::high_boost_db, 1);
  expect_heard(&EffectsSettings::high_boost_db, -1);
  expect_heard(&EffectsSettings::low_pass_hz, 19000);
  expect_heard(&EffectsSettings::trim, 0.9f);
  expect_heard(&EffectsSettings::chorus, 0.1f);
}

TEST(EffectsStripTest, HoldsItsFirstSettingsAtOnceAndGlidesToLaterOnes) {
  const std::vector<float> constant(9600, 0.5f);
  EffectsSettings settings;
  settings.trim = 0.5f;
  auto strip = NewStrip(settings);
  EXPECT_EQ(Play(*strip, constant), std::vector<float>(9600, 0.25f));

  settings.trim = 1;
  strip->SetTarget(settings);
  const std::vector<float> output = Play(*strip, constant);
  EXPECT_LT(LargestStep(output), 0.01f);
  EXPECT_NEAR(output.front(), 0.25f, 0.01);
  EXPECT_NEAR(output.back(), 0.5f, 1e-4);
}

TEST(EffectsStripTest, LowPassWakesUpWhereTheSoundIs) {
  const std::vector<float> constant(9600, 0.5f);
  EffectsSettings settings;
  auto strip = NewStrip(settings);
  Play(*strip, constant);
  settings.low_pass_hz = 200;
  strip->SetTarget(settings);
  for (float sample : Play(*strip, constant)) EXPECT_NEAR(sample, 0.5f, 1e-6);
}

TEST(EffectsStripTest, HighPassForgetsTheSoundWhenSwitchedOff) {
  EffectsSettings off, on;
  on.high_pass_hz = 100;
  auto played = NewStrip(on), silent = NewStrip(on);
  Play(*played, Noise(1, 0.5f, 24000));
  Play(*silent, std::vector<float>(24000));
  for (EffectsStrip* strip : {played.get(), silent.get()}) {
    strip->SetTarget(off);
    Play(*strip, std::vector<float>(24000));
    strip->SetTarget(on);
  }
  const std::vector<float> input = Noise(2, 0.5f, 24000);
  EXPECT_EQ(Play(*played, input), Play(*silent, input));
}

TEST(EffectsStripTest, ChorusStartsAnewAfterAJumpAndAfterBeingOff) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  const std::vector<float> tail(input.begin(), input.begin() + 240);  // 5 ms
  const std::vector<float> filling(input.begin() + 240, input.begin() + 960);
  EffectsSettings settings;
  settings.chorus = 1;
  auto strip = NewStrip(settings);
  Play(*strip, input);
  strip->Jump();
  Play(*strip, tail);
  EXPECT_EQ(Play(*strip, filling), filling);

  Play(*strip, input);
  settings.enabled = false;
  strip->SetTarget(settings);
  Play(*strip, input);
  settings.enabled = true;
  strip->SetTarget(settings);
  EXPECT_EQ(Play(*strip, filling), filling);
}

TEST(EffectsStripTest, ChangesTheDriveModelWhileItIsSilent) {
  const std::vector<float> input = Sine(440, 0.5f, kRate, 24000);
  EffectsSettings settings;
  settings.drive_percent = 80;
  auto strip = NewStrip(settings);
  const std::vector<float> before = Play(*strip, input);
  settings.drive_model = DriveModel::kClip;
  strip->SetTarget(settings);
  const std::vector<float> after = Play(*strip, input);

  // Between the two models the undriven sound is heard for one glide step.
  const auto undriven = [&input](const std::vector<float>& output) {
    int longest = 0, run = 0;
    for (size_t i = 0; i < output.size(); i++) {
      run = output[i] == input[i] ? run + 1 : 0;
      longest = std::max(longest, run);
    }
    return longest;
  };
  EXPECT_LT(undriven(before), 4);
  EXPECT_GE(undriven(after), 4);
}

TEST(EffectsStripTest, GateListensToTheKeyOnly) {
  EffectsSettings settings;
  settings.gate_db = -40;
  auto strip = NewStrip(settings);
  float left = 0, right = 0;
  for (int i = 0; i < 48000; i++) {
    left = right = 0.5f;
    strip->Process(left, right, 0);
  }
  EXPECT_NEAR(left, 0, 1e-4);
  for (int i = 0; i < 4800; i++) {
    left = right = 1e-3f;
    strip->Process(left, right, 1);
  }
  EXPECT_NEAR(left, 1e-3f, 1e-6);
}

TEST(EffectsStripTest, CompressesBeforeItDrives) {
  // Drive after the compressor hears an even level, so a voice 20 dB louder
  // comes out little louder.
  EffectsSettings settings;
  settings.threshold_db = -40;
  settings.ratio = 20;
  settings.drive_percent = 50;
  const std::vector<float> quiet = Sine(440, 0.05f, kRate, 48000);
  const std::vector<float> loud = Sine(440, 0.5f, kRate, 48000);
  const double difference =
      RmsDb(Play(*NewStrip(settings), loud), 24000, 48000) -
      RmsDb(Play(*NewStrip(settings), quiet), 24000, 48000);
  EXPECT_NEAR(difference, 0, 2);
}

}  // namespace
}  // namespace multivoicer
