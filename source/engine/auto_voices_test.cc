// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/auto_voices.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "engine/audio_history.h"
#include "engine/grain_player.h"
#include "engine/period_tracker.h"
#include "engine/pitch_corrector.h"
#include "engine/pitch_detector.h"
#include "engine/random.h"
#include "engine/smoothing.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

constexpr float kRate = 48000;
constexpr int kChromatic = 0xFFF;
constexpr int kCMajorScale = 0xAB5;

// A singer and the automatic voices that follow them. By default one voice, a
// third above.
class Ensemble {
 public:
  Ensemble() {
    history_.Prepare(kRate);
    detector_.Prepare(kRate, history_.coarse_step());
    periods_.Prepare(kRate);
    corrector_.Prepare(kRate);
    group_.Prepare(kRate, PanShape());
    autos.Prepare(kRate);

    for (AutoVoiceSettings& voice : settings.voices) {
      voice = {false, true, 4, 0, 1, 0, 1};
    }
    settings.voices[0].is_listed = true;
    settings.pan_range = 1;
    settings.vibrato = 1;
    settings.attack = settings.release = 0.01f;
    settings.rules = {0, 5, kChromatic, false};
  }

  // Sings a pitch with a vibrato of 5.6 Hz, `depth` semitones to either side.
  // Appends what the voices sing to `left` and `right`.
  void Sing(double pitch, double seconds, double depth = 0) {
    for (int i = 0; i < std::lround(seconds * kRate); i++) {
      const double time = static_cast<double>(history_.end()) / kRate;
      const double now = pitch + depth * std::sin(2 * M_PI * 5.6 * time);
      phase_ += 440 * std::exp2((now - 69) / 12) / kRate;
      double sample = 0;
      for (int k = 1; k <= 6; k++) {
        sample += std::sin(2 * M_PI * k * phase_) / k;
      }
      Hear(static_cast<float>(0.15 * sample));
    }
  }
  void Pause(double seconds) {
    for (int i = 0; i < std::lround(seconds * kRate); i++) Hear(0);
  }

  // Returns the next of the random numbers shared with the engine.
  float NextRandom() { return random_.Next(); }

  AutoSettings settings = {};
  CorrectionSettings correction = {false, kChromatic, kChromatic, 10,
                                   1,     1,          0.25f};
  Triad triad;
  float reference = 0;
  std::vector<float> left;
  std::vector<float> right;

 private:
  void Hear(float sample) {
    history_.Write(sample);
    detector_.Update(history_);
    periods_.Update(history_, detector_);
    autos.Set(settings);
    if (history_.end() % kUpdateInterval == 0) {
      corrector_.Update(correction, triad, reference, detector_, periods_,
                        history_.end());
      autos.Follow(corrector_, detector_.voiced(), triad, reference,
                   history_.end());
    }
    left.push_back(0);
    right.push_back(0);
    autos.Process(history_.end(), left.back(), right.back());
  }

  Random random_{12345};
  VoiceGroupSource group_source_;
  VoiceGroup group_{false, &group_source_};
  GrainWindow window_;
  PitchDetector detector_;
  PeriodTracker periods_;
  PitchCorrector corrector_;
  double phase_ = 0;
  AudioHistory history_;

 public:
  AutoVoices autos{{&random_, &periods_, &history_, &window_, &group_}};
};

// Returns the loudest sample from `begin` seconds on, up to `end`.
float Peak(const std::vector<float>& sound, double begin, double end) {
  float peak = 0;
  for (auto i = static_cast<size_t>(begin * kRate);
       i < std::min(sound.size(), static_cast<size_t>(end * kRate)); i++) {
    peak = std::max(peak, std::fabs(sound[i]));
  }
  return peak;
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

class AutoVoicesTest : public testing::Test {
 protected:
  const std::unique_ptr<Ensemble> ensemble_ = std::make_unique<Ensemble>();
  AutoSettings& settings_ = ensemble_->settings;
  const AutoVoices& autos_ = ensemble_->autos;
};

TEST_F(AutoVoicesTest, SingsInParallelToTheSinger) {
  ensemble_->Sing(52.3, 0.8);
  EXPECT_NEAR(autos_.pitch(0), 56.3, 0.01);
  EXPECT_NEAR(PitchOf(ensemble_->left), 56.3, 0.05);
}

TEST_F(AutoVoicesTest, QuantizedSingsTheNoteItself) {
  settings_.is_quantized = true;
  ensemble_->reference = 0.2f;
  ensemble_->Sing(52.4, 0.5);
  EXPECT_NEAR(autos_.pitch(0), 56.2, 0.001);

  // The way back starts from there.
  settings_.is_quantized = false;
  ensemble_->Sing(52.4, 0.001);
  EXPECT_NEAR(autos_.pitch(0), 56.2, 0.05);
  ensemble_->Sing(52.4, 0.2);
  EXPECT_NEAR(autos_.pitch(0), 56.4, 0.01);
}

TEST_F(AutoVoicesTest, QuantizedStandsOnTheNoteTheSingerIsMovedTo) {
  settings_.is_quantized = true;
  ensemble_->correction.note_mask = 1;  // C alone
  ensemble_->Sing(57.8, 0.5);
  EXPECT_NEAR(autos_.pitch(0), 62, 0.001);
  settings_.is_singer_corrected = true;
  ensemble_->Sing(57.8, 0.1);
  EXPECT_NEAR(autos_.pitch(0), 64, 0.001);
}

TEST_F(AutoVoicesTest, QuantizedIsInTuneWithTheTriad) {
  ensemble_->triad = {5, Third::kMajor};  // F, with A as its third
  ensemble_->Sing(53, 0.5);
  EXPECT_FALSE(autos_.voice(0, 0).is_just);
  settings_.is_quantized = true;
  ensemble_->Sing(53, 0.2);
  EXPECT_NEAR(autos_.pitch(0), 57 - 0.137, 0.001);
  EXPECT_TRUE(autos_.voice(0, 0).is_just);
  settings_.voices[0].semitones = 5;
  ensemble_->Sing(53, 0.2);
  EXPECT_FALSE(autos_.voice(0, 0).is_just);
}

TEST_F(AutoVoicesTest, QuantizedKeepsTheVibratoAsDeepAsSet) {
  settings_.is_quantized = true;
  for (float vibrato : {0.f, 1.f}) {
    SCOPED_TRACE(vibrato);
    settings_.vibrato = vibrato;
    ensemble_->Sing(52, 0.6, 0.2);
    float lowest = 1000;
    float highest = 0;
    for (int i = 0; i < 200; i++) {
      ensemble_->Sing(52, 0.001, 0.2);
      lowest = std::min(lowest, autos_.pitch(0));
      highest = std::max(highest, autos_.pitch(0));
    }
    EXPECT_NEAR(highest - lowest, 0.38 * vibrato, 0.05);
  }
}

TEST_F(AutoVoicesTest, DiatonicFollowsTheScale) {
  settings_.rules.scale_mask = kCMajorScale;
  ensemble_->Sing(50, 0.5);
  EXPECT_NEAR(autos_.pitch(0), 54, 0.01);
  settings_.is_diatonic = true;
  ensemble_->Sing(50, 0.3);
  EXPECT_NEAR(autos_.pitch(0), 53, 0.01);
}

TEST_F(AutoVoicesTest, AVoiceThatStartsDoesNotGlide) {
  settings_.voices[0].is_listed = false;
  ensemble_->Sing(50, 0.5);
  settings_.voices[0].semitones = 12;
  ensemble_->Sing(50, 0.001);
  EXPECT_NEAR(autos_.pitch(0), 62, 0.01);
}

TEST_F(AutoVoicesTest, GlidesToANewInterval) {
  ensemble_->Sing(50, 0.5);
  settings_.voices[0].semitones = 5;
  ensemble_->Sing(50, 0.02);
  EXPECT_NEAR(autos_.pitch(0), 54.63, 0.03);

  settings_.is_quantized = true;
  ensemble_->Sing(50, 0.1);
  settings_.voices[0].semitones = 12;
  ensemble_->Sing(50, 0.005);
  EXPECT_LT(autos_.pitch(0), 61.5);
  ensemble_->Sing(50, 0.01);
  EXPECT_NEAR(autos_.pitch(0), 62, 0.1);
}

TEST_F(AutoVoicesTest, GoesToItsGainAndItsPlace) {
  settings_.voices[0].gain = 0.5f;
  settings_.voices[0].pan = -0.8f;
  settings_.pan_range = 0.5f;
  ensemble_->Sing(52, 1);
  EXPECT_NEAR(autos_.voice(0, 0).level, 0.5, 0.001);
  EXPECT_NEAR(autos_.voice(0, 0).pan, -0.4, 0.001);
  EXPECT_GT(Peak(ensemble_->left, 0.8, 1), Peak(ensemble_->right, 0.8, 1));
}

TEST_F(AutoVoicesTest, ADarkVoiceIsReadyToComeBack) {
  settings_.voices[0].copies = 2;
  settings_.voices[0].is_lit = false;
  ensemble_->Sing(52, 0.5);
  EXPECT_NEAR(autos_.voice(0, 0).level, 1 / std::sqrt(2), 0.001);

  // It comes back where it is to be, whatever it did before.
  settings_.voices[0].is_lit = true;
  ensemble_->Sing(52, 0.2);
  settings_.voices[0].is_lit = false;
  ensemble_->Sing(52, 0.2);
  settings_.voices[0].pan = -0.5f;
  settings_.voices[0].is_lit = true;
  ensemble_->Sing(52, 0.001);
  EXPECT_NEAR(autos_.voice(0, 0).pan, -0.85, 0.001);
}

TEST_F(AutoVoicesTest, CopiesSpreadAroundTheirPlace) {
  const float expected[4][3] = {{}, {0.8f}, {0.45f, 1}, {0.8f, 1, 0.45f}};
  for (int copies = 1; copies <= 3; copies++) {
    SCOPED_TRACE(copies);
    settings_.voices[0].copies = copies;
    settings_.voices[0].pan = 0.8f;
    ensemble_->Sing(52, 1.5);
    for (int copy = 0; copy < copies; copy++) {
      EXPECT_NEAR(autos_.voice(0, copy).pan, expected[copies][copy], 0.001);
      EXPECT_NEAR(autos_.voice(0, copy).level, 1 / std::sqrt(copies), 0.001);
    }
  }
}

TEST_F(AutoVoicesTest, AFadingCopyHandsItsLoudnessOver) {
  settings_.voices[0].copies = 2;
  ensemble_->Sing(52, 0.5);
  settings_.voices[0].copies = 1;
  settings_.release = 0.0001f;  // it takes 0.2 s to die away
  ensemble_->Sing(52, 0.05);
  const float level = autos_.voice(0, 0).level;
  EXPECT_GT(level, 0.73);
  EXPECT_LT(level, 0.95);
  EXPECT_NEAR(autos_.voice(0, 1).pan, 0.35, 0.001);  // it stays there
}

TEST_F(AutoVoicesTest, CopiesStartApart) {
  settings_.voices[0].copies = 3;
  settings_.is_quantized = true;
  ensemble_->Pause(16 / kRate);
  const double period = kRate / (440 * std::exp2((autos_.pitch(0) - 69) / 12));
  const double first = autos_.voice(0, 0).next_grain;
  EXPECT_NEAR(autos_.voice(0, 1).next_grain - first, 0.19 * period, 0.01);
  EXPECT_NEAR(autos_.voice(0, 2).next_grain - first, 0.81 * period, 0.01);
  EXPECT_EQ(autos_.voice(0, 0).delay_seconds, 0);
  EXPECT_EQ(autos_.voice(0, 1).delay_seconds, 0.012f);
  EXPECT_EQ(autos_.voice(0, 2).delay_seconds, 0.021f);
  EXPECT_EQ(autos_.voice(0, 2).copies, 3);
}

TEST_F(AutoVoicesTest, SingsLaterByItsDelay) {
  const auto late = std::make_unique<Ensemble>();
  late->settings.voices[0].delay_ms = 100;
  ensemble_->Sing(52, 0.5);
  late->Sing(52, 0.5);
  EXPECT_EQ(Peak(late->left, 0, 0.1), 0);
  ASSERT_GT(Peak(late->left, 0.1, 0.5), 0.05);
  for (size_t i = 4800; i < late->left.size(); i++) {
    ASSERT_EQ(late->left[i], ensemble_->left[i - 4800]) << i;
  }
}

TEST_F(AutoVoicesTest, IsHeardUntilItsDelayIsOver) {
  settings_.voices[0].delay_ms = 200;
  ensemble_->Sing(52, 0.5);
  settings_.voices[0].is_listed = false;
  ensemble_->Sing(52, 0.5);
  EXPECT_FALSE(autos_.voice(0, 0).is_on);
  EXPECT_GT(Peak(ensemble_->left, 0.6, 0.69), 0.05);
  EXPECT_EQ(Peak(ensemble_->left, 0.8, 1), 0);
}

TEST_F(AutoVoicesTest, ClearingAndJumpingSilenceTheDelays) {
  for (bool is_jump : {false, true}) {
    SCOPED_TRACE(is_jump);
    const auto ensemble = std::make_unique<Ensemble>();
    ensemble->settings.voices[0].delay_ms = 200;
    ensemble->Sing(52, 0.5);
    if (is_jump) {
      ensemble->autos.Jump();
    } else {
      ensemble->autos.ClearDelays();
    }
    ensemble->Sing(52, 0.1);
    EXPECT_EQ(Peak(ensemble->left, 0.5, 0.505) > 0, is_jump);
    EXPECT_EQ(Peak(ensemble->left, 0.506, 0.6), 0);
  }
}

TEST_F(AutoVoicesTest, ResetSwitchesEverythingOff) {
  settings_.voices[0].delay_ms = 200;
  ensemble_->Sing(52, 0.5);
  ensemble_->autos.Reset();
  EXPECT_FALSE(autos_.voice(0, 0).is_on);
  EXPECT_EQ(autos_.pitch(0), 69);
  settings_.voices[0].is_listed = false;
  ensemble_->Sing(52, 0.3);
  EXPECT_EQ(Peak(ensemble_->left, 0.5, 0.8), 0);
}

TEST_F(AutoVoicesTest, AfterAResetCopiesStartAsTheFirstTime) {
  settings_.voices[0].copies = 2;
  ensemble_->Pause(16 / kRate);
  const Voice first = autos_.voice(0, 1);
  ensemble_->Sing(52, 0.5);
  ensemble_->autos.Reset();
  ensemble_->Pause(16 / kRate);
  EXPECT_EQ(autos_.voice(0, 1).formant_offset, first.formant_offset);
  EXPECT_EQ(autos_.voice(0, 1).level, first.level);
}

// Plays a voice that is taken off the list after a while. Returns what random
// number comes after it.
float RandomAfter(bool is_lit, int copies) {
  const auto ensemble = std::make_unique<Ensemble>();
  AutoVoiceSettings& voice = ensemble->settings.voices[0];
  voice.is_lit = is_lit;
  voice.copies = copies;
  ensemble->settings.release = 0.001f;
  ensemble->Sing(52, 0.3);
  EXPECT_EQ(Peak(ensemble->left, 0, 0.3) > 0, is_lit);
  voice.is_listed = false;
  ensemble->Sing(52, 0.5);
  EXPECT_FALSE(ensemble->autos.voice(0, 0).is_on);
  return ensemble->NextRandom();
}

TEST(AutoVoicesRandomTest, OthersDoNotHearTheLampOrTheCopies) {
  const float expected = RandomAfter(true, 1);
  EXPECT_EQ(RandomAfter(false, 1), expected);
  EXPECT_EQ(RandomAfter(true, 3), expected);
}

}  // namespace
}  // namespace multivoicer
