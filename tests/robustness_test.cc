// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// What every class that handles sound must survive, whatever it computes.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <vector>

#include "dsp/delay.h"
#include "dsp/effects_strip.h"
#include "dsp/reverb.h"
#include "engine/audio_history.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::IsFinite;
using testing_support::Noise;
using testing_support::Voice;

float Between(std::mt19937& random, float low, float high) {
  return low + (high - low) * static_cast<float>(random() / 4294967295.);
}

// Returns a value in the range, and each end of it a quarter of the time.
float Setting(std::mt19937& random, float low, float high) {
  const unsigned choice = random() % 4;
  if (choice == 0) return low;
  if (choice == 1) return high;
  return Between(random, low, high);
}

EffectsSettings RandomSettings(std::mt19937& random) {
  EffectsSettings settings;
  settings.enabled = random() % 8 != 0;
  settings.gate_db = Setting(random, -80, 0);
  settings.high_pass_hz = Setting(random, 20, 1000);
  settings.de_ess_percent = Setting(random, 0, 100);
  settings.threshold_db = Setting(random, -60, 0);
  settings.ratio = Setting(random, 1, 20);
  settings.drive_percent = Setting(random, 0, 100);
  settings.low_boost_hz = Setting(random, 60, 600);
  settings.low_boost_db = Setting(random, -12, 12);
  settings.high_boost_hz = Setting(random, 1500, 12000);
  settings.high_boost_db = Setting(random, -12, 12);
  settings.low_pass_hz = Setting(random, 200, 20000);
  settings.trim = Setting(random, 0, 2);
  settings.drive_model = static_cast<DriveModel>(random() % 3);
  settings.chorus = Setting(random, 0, 1);
  return settings;
}

// Silence, full scale, numbers near the smallest there are, or noise.
float RandomSample(std::mt19937& random, int kind) {
  switch (kind) {
    case 0:
      return 0;
    case 1:
      return random() % 2 ? 1 : -1;
    case 2:
      return 1e-38f * Between(random, -1, 1);
    default:
      return Between(random, -1, 1);
  }
}

TEST(RobustnessTest, RandomUseStaysFiniteAndBounded) {
  for (unsigned seed = 0; seed < 100; seed++) {
    SCOPED_TRACE(testing::Message() << "seed " << seed);
    std::mt19937 random(seed);
    const float rates[] = {8000, 44100, 48000, 96000, 192000, 384000};
    const float rate = rates[random() % 6];
    auto strip = std::make_unique<EffectsStrip>();
    auto delay = std::make_unique<Delay>();
    auto reverb = std::make_unique<Reverb>();
    strip->Prepare(rate, 1 + random() % 2);
    delay->Prepare(rate);
    reverb->Prepare(rate);

    std::vector<float> output;
    for (int block = 0; block < 100; block++) {
      if (random() % 4 == 0) strip->SetTarget(RandomSettings(random));
      if (random() % 4 == 0) {
        delay->SetDelay(static_cast<int>(Setting(random, -1, 0.5f) * rate));
      }
      if (random() % 4 == 0) {
        reverb->SetShape(Setting(random, 0, 10), Setting(random, -1, 2));
      }
      if (random() % 16 == 0) strip->Jump();
      if (random() % 8 == 0) delay->Jump();
      if (random() % 32 == 0) delay->Clear();
      if (random() % 32 == 0) reverb->Clear();

      const int kind = random() % 4;
      const int samples = 1 + random() % 300;
      for (int i = 0; i < samples; i++) {
        float left = RandomSample(random, kind), right = left;
        strip->Process(left, right, left);
        delay->Process(left, right);
        float wet_left, wet_right;
        reverb->Process(left, right, wet_left, wet_right);
        output.insert(output.end(), {left, right, wet_left, wet_right});
      }
    }
    ASSERT_TRUE(IsFinite(output));
    EXPECT_LT(*std::max_element(output.begin(), output.end()), 1e4f);
    EXPECT_GT(*std::min_element(output.begin(), output.end()), -1e4f);
  }
}

TEST(RobustnessTest, ListeningToAnythingStaysFiniteAndInRange) {
  for (unsigned seed = 0; seed < 30; seed++) {
    SCOPED_TRACE(testing::Message() << "seed " << seed);
    std::mt19937 random(seed);
    const float rates[] = {8000, 44100, 48000, 96000, 192000, 384000};
    const float rate = rates[seed % 6];
    auto history = std::make_unique<AudioHistory>();
    PitchDetector pitch;
    auto periods = std::make_unique<PeriodTracker>();
    history->Prepare(rate);
    pitch.Prepare(rate, history->coarse_step());
    periods->Prepare(rate);

    for (int block = 0; block < 60; block++) {
      if (random() % 32 == 0) {
        history->Clear();
        pitch.Clear();
        periods->Clear(history->end());
      }
      // A tone two times out of three, or there would hardly be a pitch.
      const int kind = random() % 12;
      const float step = Between(random, 60, 1000) / rate;
      const int samples = 1 + random() % static_cast<int>(rate / 20);
      for (int i = 0; i < samples; i++) {
        const float phase = i * step - std::floor(i * step);
        history->Write(kind < 4 ? RandomSample(random, kind) : phase - 0.5f);
        pitch.Update(*history);
        periods->Update(*history, pitch);

        const PeriodTracker::Period& newest =
            periods->period(periods->count() - 1);
        ASSERT_TRUE(IsFinite({pitch.level(), pitch.vibrato_octaves(),
                              newest.rms, newest.similarity}));
        ASSERT_GT(pitch.period(), rate / 900 - 2 * history->coarse_step());
        ASSERT_LT(pitch.period(), rate / 75 + 2 * history->coarse_step());
        ASSERT_LE(newest.sample, history->end());
        ASSERT_GT(newest.sample, history->end() - rate / 10);
      }
    }
  }
}

TEST(RobustnessTest, PreparingAgainForgetsWhatWasHeard) {
  std::vector<double> heard[2];
  for (const bool is_used : {false, true}) {
    auto history = std::make_unique<AudioHistory>();
    PitchDetector pitch;
    auto periods = std::make_unique<PeriodTracker>();
    const auto prepare = [&](float sample_rate) {
      history->Prepare(sample_rate);
      pitch.Prepare(sample_rate, history->coarse_step());
      periods->Prepare(sample_rate);
    };
    const auto hear = [&](float sample) {
      history->Write(sample);
      pitch.Update(*history);
      periods->Update(*history, pitch);
    };
    if (is_used) {
      // Louder than what follows, with an end, and in the middle of a sound.
      prepare(96000);
      const std::vector<float> voice = Voice(330, 96000, 48000);
      for (float sample : voice) hear(4 * sample);
      for (int i = 0; i < 9600; i++) hear(0);
      for (float sample : voice) hear(4 * sample);
    }

    prepare(48000);
    for (float sample : Voice(220, 48000, 24000)) {
      hear(sample);
      const PeriodTracker::Period& newest =
          periods->period(periods->count() - 1);
      heard[is_used].insert(
          heard[is_used].end(),
          {history->CoarseAt(history->end() / history->coarse_step() - 1),
           pitch.period(), pitch.level(), pitch.vibrato_octaves(), newest.place,
           newest.similarity, static_cast<double>(periods->is_held()),
           static_cast<double>(periods->last_held())});
    }
  }
  EXPECT_EQ(heard[0], heard[1]);
}

TEST(RobustnessTest, PreparingAgainGivesANewEffect) {
  EffectsSettings settings;
  settings.drive_percent = 50;
  settings.threshold_db = -30;
  settings.low_pass_hz = 5000;
  settings.chorus = 1;
  auto old_strip = std::make_unique<EffectsStrip>();
  auto old_delay = std::make_unique<Delay>();
  auto old_reverb = std::make_unique<Reverb>();
  old_strip->Prepare(96000);
  old_delay->Prepare(96000);
  old_reverb->Prepare(96000);
  old_strip->SetTarget(settings);
  old_delay->SetDelay(5000);
  const auto run = [](EffectsStrip& strip, Delay& delay, Reverb& reverb) {
    std::vector<float> output;
    for (float sample : Noise(1, 0.5f, 24000)) {
      float left = sample, right = sample;
      strip.Process(left, right, sample);
      output.push_back(left);
      delay.Process(left, right);
      output.push_back(left);
      reverb.Process(sample, sample, left, right);
      output.push_back(left);
    }
    return output;
  };
  run(*old_strip, *old_delay, *old_reverb);

  auto new_strip = std::make_unique<EffectsStrip>();
  auto new_delay = std::make_unique<Delay>();
  auto new_reverb = std::make_unique<Reverb>();
  for (EffectsStrip* strip : {old_strip.get(), new_strip.get()}) {
    strip->Prepare(48000);
    strip->SetTarget(settings);
  }
  for (Delay* delay : {old_delay.get(), new_delay.get()}) {
    delay->Prepare(48000);
    delay->SetDelay(1000);
  }
  old_reverb->Prepare(48000);
  new_reverb->Prepare(48000);
  EXPECT_EQ(run(*old_strip, *old_delay, *old_reverb),
            run(*new_strip, *new_delay, *new_reverb));
}

}  // namespace
}  // namespace multivoicer
