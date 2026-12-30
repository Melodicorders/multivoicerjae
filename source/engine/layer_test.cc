// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/layer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/audio_history.h"
#include "engine/grain_player.h"
#include "engine/layer_sound.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/pan_shape.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

constexpr float kRate = 48000;
constexpr PlayingRules kRules = {0, 5, 0xFFF, false};

LayerSound PlainSound() {
  LayerSound sound = {};
  sound.gain = sound.auto_gain = 1;
  sound.copies = 1;
  return sound;
}

// Returns the pitch heard at the end of a sound.
float PitchOf(const std::vector<float>& sound) {
  const auto history = std::make_unique<AudioHistory>();
  history->Prepare(kRate);
  PitchDetector detector;
  detector.Prepare(kRate, history->coarse_step());
  for (float sample : sound) {
    history->Write(sample);
    detector.Update(*history);
  }
  return 69 + 12 * std::log2(kRate / detector.period() / 440);
}

float Peak(const std::vector<float>& sound) {
  float peak = 0;
  for (float sample : sound) peak = std::max(peak, std::fabs(sample));
  return peak;
}

// A layer of either kind with a singer at 200 Hz. The pad has a vowel of the
// same sound.
class LayerTest : public testing::Test {
 protected:
  LayerTest() {
    history_->Prepare(kRate);
    pitch_.Prepare(kRate, history_->coarse_step());
    periods_->Prepare(kRate);
    vowel_->num_samples = static_cast<int>(voice_.size());
    std::copy(voice_.begin(), voice_.end(), vowel_->samples);
    vowel_->num_periods = 40;
    for (int i = 0; i < 40; i++) {
      vowel_->place[i] = 1000 + 240 * i;
      vowel_->length[i] = 240;
      vowel_->gain[i] = 1;
      vowel_->pitch_offset[i] = 0;
    }
    for (Layer* layer : {&live_, &pad_}) {
      layer->Prepare(kRate, PanShape());
      layer->Set({0.01f, 0.01f, 0, 0, kRules});
      layer->JumpToGains(sound_);
    }
  }

  // Starts a voice at once at its pitch, and returns it.
  Voice& Start(Layer& layer, int key) {
    layer.group().StartNote(key, key, 1, {1, &layer == &pad_ ? 0 : -1, 40},
                            now_);
    Voice* newest = nullptr;
    for (Voice& voice : layer.group()) {
      if (voice.is_on && voice.key == key) newest = &voice;
    }
    return *newest;
  }

  // Plays a layer while the singer sings. Keeps the left side of its voices,
  // before the faders.
  void Play(Layer& layer, double seconds, float wobble = 0) {
    chord_.clear();
    autos_.clear();
    for (int i = 0; i < std::lround(seconds * kRate); i++) {
      history_->Write(voice_[now_ % 48000]);
      now_ = history_->end();
      pitch_.Update(*history_);
      periods_->Update(*history_, pitch_);
      frame_ = layer.PlayVoices(sound_, wobble, now_);
      chord_.push_back(frame_.left);
      autos_.push_back(frame_.auto_left);
      if (frame_.has_ended) num_ended_++;
      layer.Finish(sound_, now_, frame_);
    }
  }

  // Passes ones through the faders, as the voices of `num_sounding` keys.
  LayerFrame Finish(Layer& layer, int num_sounding, int samples = 1) {
    LayerFrame frame;
    for (int i = 0; i < samples; i++) {
      frame = {1, 1, 1, 1, num_sounding, false};
      layer.Finish(sound_, ++now_, frame);
    }
    return frame;
  }

  const std::vector<float> voice_ =
      testing_support::Voice(200, kRate, static_cast<int>(kRate));
  const std::unique_ptr<AudioHistory> history_ =
      std::make_unique<AudioHistory>();
  const std::unique_ptr<PeriodTracker> periods_ =
      std::make_unique<PeriodTracker>();
  const std::unique_ptr<Vowel> vowel_ = std::make_unique<Vowel>();
  PitchDetector pitch_;
  GrainWindow window_;
  VoiceGroupSource source_;
  LayerSound sound_ = PlainSound();
  Layer live_{
      {&source_, periods_.get(), &pitch_, history_.get(), &window_, nullptr}};
  Layer pad_{{&source_, periods_.get(), &pitch_, history_.get(), &window_,
              vowel_.get()}};

  int64_t now_ = 0;
  LayerFrame frame_;
  std::vector<float> chord_;
  std::vector<float> autos_;
  int num_ended_ = 0;
};

TEST_F(LayerTest, SingsItsKeysWithTheVoiceOrTheVowel) {
  for (Layer* layer : {&live_, &pad_}) {
    SCOPED_TRACE(layer == &pad_ ? "pad" : "live");
    Play(*layer, 0.2);
    Start(*layer, 60);
    Play(*layer, 0.5);
    EXPECT_NEAR(PitchOf(chord_), 60, 0.03);
    EXPECT_GT(Peak(chord_), 0.05);
    EXPECT_EQ(Peak(autos_), 0);
  }
}

TEST_F(LayerTest, BendsAllVoicesAndEachByItself) {
  Start(pad_, 60).bend_offset = 0.5f;
  sound_.bend = 1;
  Play(pad_, 0.5);
  EXPECT_NEAR(PitchOf(chord_), 61.5, 0.03);
}

TEST_F(LayerTest, DriftsUnlessItIsLocked) {
  sound_.drift_cents = 50;
  Voice& voice = Start(pad_, 60);
  for (float just_share : {0.f, 1.f}) {
    SCOPED_TRACE(just_share);
    float furthest = 0;
    for (int i = 0; i < 20; i++) {
      voice.just_share = just_share;
      voice.is_just = just_share == 1;
      Play(pad_, 0.1);
      furthest = std::max(furthest, std::fabs(PitchOf(chord_) - 60));
    }
    if (just_share == 0) {
      EXPECT_GT(furthest, 0.1);
    } else {
      EXPECT_LT(furthest, 0.03);
    }
  }
}

TEST_F(LayerTest, AddsTheTuningOfTheTriad) {
  Voice& voice = Start(pad_, 60);
  voice.just_target = voice.just_cents = -14;
  Play(pad_, 0.5);
  EXPECT_NEAR(PitchOf(chord_), 59.86, 0.03);
}

TEST_F(LayerTest, LockedVoicesShareOneWobble) {
  std::fill_n(vowel_->pitch_offset, 40, 0.05f);
  sound_.vibrato = 1;
  pad_.Set({0.01f, 0.01f, 0, 0.5f, kRules});
  Voice& voice = Start(pad_, 60);
  Play(pad_, 0.5, -0.05f);
  EXPECT_NEAR(PitchOf(chord_), 60 + 12 * 0.5 * 0.05, 0.03);
  voice.is_just = true;
  voice.just_share = 1;
  Play(pad_, 0.5, -0.05f);
  EXPECT_NEAR(PitchOf(chord_), 60 - 12 * 0.5 * 0.05, 0.03);
}

TEST_F(LayerTest, KeepsAutomaticVoicesApart) {
  Start(pad_, 60).is_auto = true;
  Play(pad_, 0.3);
  EXPECT_EQ(Peak(chord_), 0);
  EXPECT_GT(Peak(autos_), 0.05);
  EXPECT_EQ(frame_.num_sounding, 0);
}

TEST_F(LayerTest, HoldsCopiesOfAnAutomaticVoiceEven) {
  // Two copies in step are twice as loud as one, and are held at root two.
  float peaks[2];
  for (int8_t even_group : {0, 3}) {
    pad_.Prepare(kRate, PanShape());
    for (int copy = 0; copy < 2; copy++) {
      Voice& voice = pad_.group().FindFreeVoice();
      voice = Start(live_, 60);
      voice.vowel = 0;
      voice.period = 20;
      voice.vowel_home = 0.5f;
      voice.vowel_position = 20;
      voice.next_grain = static_cast<double>(now_) + 10;
      voice.is_auto = true;
      voice.even_group = even_group;
    }
    Play(pad_, 1);
    Play(pad_, 0.1);
    peaks[even_group == 0 ? 0 : 1] = Peak(autos_);
  }
  EXPECT_NEAR(peaks[1] / peaks[0], std::sqrt(0.5), 0.02);
}

TEST_F(LayerTest, APadVoiceWaitsForItsVowel) {
  Voice& voice = Start(pad_, 60);
  voice.vowel = -1;
  Play(pad_, 0.2);
  EXPECT_EQ(Peak(chord_), 0);
  EXPECT_EQ(voice.envelope, 0);
  EXPECT_EQ(frame_.num_sounding, 1);
}

TEST_F(LayerTest, LetsAWaitingVoiceGoInTime) {
  Voice& voice = Start(live_, 60);
  Play(live_, 0.1);
  voice.release_in = 480;
  Play(live_, 479 / kRate);
  EXPECT_TRUE(voice.is_held);
  EXPECT_EQ(num_ended_, 0);
  Play(live_, 1 / kRate);
  EXPECT_FALSE(voice.is_held);
  EXPECT_EQ(voice.released_at, now_);
  EXPECT_EQ(num_ended_, 1);

  // It counts until it is hardly heard, and ends once more when it is off.
  EXPECT_EQ(frame_.num_sounding, 1);
  Play(live_, 0.01);
  EXPECT_EQ(frame_.num_sounding, 0);
  EXPECT_TRUE(voice.is_on);
  Play(live_, 0.1);
  EXPECT_FALSE(voice.is_on);
  EXPECT_EQ(num_ended_, 2);
}

TEST_F(LayerTest, AChordIsAsLoudAsOneNote) {
  EXPECT_NEAR(Finish(live_, 1).left, 1, 1e-3);
  const LayerFrame chord = Finish(live_, 4, 48000);
  EXPECT_NEAR(chord.left, 0.5, 1e-3);
  EXPECT_NEAR(chord.right, 0.5, 1e-3);
  EXPECT_NEAR(chord.auto_left, 1, 1e-3);
  // The last to fade keep their loudness.
  EXPECT_NEAR(Finish(live_, 0, 48000).left, 0.5, 1e-3);

  live_.SetNumSounding(9);
  EXPECT_NEAR(Finish(live_, 9).left, 1 / 3., 1e-3);
  live_.SetNumSounding(0);
  EXPECT_NEAR(Finish(live_, 1).left, 1, 1e-3);
}

TEST_F(LayerTest, MovesItsFadersOrJumps) {
  sound_.gain = 0.5f;
  sound_.auto_gain = 0.25f;
  EXPECT_NEAR(Finish(live_, 1).left, 1, 0.01);
  // The time constant is 5.7 ms.
  EXPECT_NEAR(Finish(live_, 1, 272).left, 0.5 + 0.5 * 0.368, 0.01);
  const LayerFrame frame = Finish(live_, 1, 4800);
  EXPECT_NEAR(frame.left, 0.5, 1e-3);
  EXPECT_NEAR(frame.auto_right, 0.25, 1e-3);

  sound_.gain = sound_.auto_gain = 2;
  live_.JumpToGains(sound_);
  EXPECT_NEAR(Finish(live_, 1).left, 2, 1e-3);
  EXPECT_NEAR(Finish(live_, 1).auto_left, 2, 1e-3);
}

TEST_F(LayerTest, StartsAnewWithTheFadersDown) {
  Start(live_, 60);
  Finish(live_, 9, 48000);
  live_.Prepare(kRate, PanShape());
  EXPECT_LT(Finish(live_, 1).left, 0.01);
  live_.JumpToGains(sound_);
  EXPECT_NEAR(Finish(live_, 1).left, 1, 1e-3);
  Play(live_, 0.1);
  EXPECT_EQ(frame_.num_sounding, 0);
}

}  // namespace
}  // namespace multivoicer
