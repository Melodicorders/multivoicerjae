// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/settings.h"

#include <gtest/gtest.h>

#include <cmath>

#include "dsp/drive.h"
#include "dsp/effects_strip.h"
#include "engine/engine_settings.h"
#include "music/pan_shape.h"
#include "music/scale.h"
#include "plugin/parameters.h"

namespace multivoicer {
namespace {

using Settings = EngineSettings;

class SettingsTest : public testing::Test {
 protected:
  SettingsTest() {
    for (int k = 0; k < kNumParameters; k++) {
      values_[k] = kParameters[k].default_value;
    }
  }

  Settings Make(float wheel = 0) const {
    return MakeEngineSettings(values_, wheel);
  }

  // Sets a parameter and expects what the engine gets, and that this was
  // something else before.
  struct Case {
    int parameter;
    float value;
    float (*find)(const Settings&);
    float expected;
  };
  template <int kCount>
  void Check(const Case (&cases)[kCount]) {
    for (const Case& c : cases) {
      SCOPED_TRACE(kParameters[c.parameter].symbol);
      EXPECT_NE(c.find(Make()), c.expected);
      values_[c.parameter] = c.value;
      EXPECT_FLOAT_EQ(c.find(Make()), c.expected);
      values_[c.parameter] = kParameters[c.parameter].default_value;
    }
  }

  float values_[kNumParameters];
};

// A field of the settings as a number.
#define FIELD(name) [](const Settings& s) { return static_cast<float>(s.name); }

TEST_F(SettingsTest, OfTheSinger) {
  Check({{kSingerLevel, -20, FIELD(singer.gain), 0.1f},
         {kTuneOn, 1, FIELD(singer.is_corrected), 1},
         {kTuneTarget, 1, FIELD(singer.follows_keys), 1},
         {kTuneSpeed, 77, FIELD(singer.speed_ms), 77},
         {kTuneAmount, 41, FIELD(singer.amount), 0.41f},
         {kTuneVibrato, 42, FIELD(singer.vibrato), 0.42f},
         {kTuneHold, 43, FIELD(singer.hold), 0.43f},
         {kSingerRoom, 44, FIELD(singer.room_send), 0.44f}});
}

TEST_F(SettingsTest, OfTheChord) {
  Check({{kChordLevel, -20, FIELD(chord.gain), 0.09f},
         {kAttack, 33, FIELD(chord.attack_ms), 33},
         {kRelease, 444, FIELD(chord.release_ms), 444},
         {kSlide, 55, FIELD(chord.slide_ms), 55},
         {kSlideLimit, 1, FIELD(chord.max_slide), 1},
         {kCopies, 3, FIELD(chord.copies), 3},
         {kPanMode, 2, FIELD(chord.pan.mode), 2},
         {kWidth, 41, FIELD(chord.pan.width), 0.41f},
         {kPanStart, 50, FIELD(chord.pan.start_note), 50},
         {kPanFloor, 42, FIELD(chord.pan.floor), 0.42f},
         {kPanSlope, 48, FIELD(chord.pan.slope), 0.04f},
         {kVibrato, 43, FIELD(chord.vibrato), 0.43f},
         {kDrift, 12, FIELD(chord.drift_cents), 12},
         {kFormant, 3, FIELD(chord.formant_semitones), 3},
         {kChordRoom, 44, FIELD(chord.room_send), 0.44f}});
  EXPECT_EQ(Make(0.6f).chord.wheel, 0.6f);
}

TEST_F(SettingsTest, OfTheAutomaticVoices) {
  Check({{kAutoOn, 1 - values_[kAutoOn], FIELD(autos.is_on),
          1 - values_[kAutoOn]},
         {kAutoLevel, -20, FIELD(autos.gain), 0.09f},
         {kAutoPanRange, 41, FIELD(autos.pan_range), 0.41f},
         {kAutoDelayRange, 42, FIELD(autos.delay_range), 0.42f},
         {kAutoQuantize, 1, FIELD(autos.is_quantized), 1},
         {kAutoFormant, 3, FIELD(autos.formant_semitones), 3},
         {kAutoRoom, 44, FIELD(autos.room_send), 0.44f}});
  values_[kScale] = 0;
  EXPECT_FALSE(Make().autos.is_diatonic);
  values_[kScale] = 1;
  EXPECT_TRUE(Make().autos.is_diatonic);
}

TEST_F(SettingsTest, OfEachAutomaticVoice) {
  for (int i = 0; i < kNumAutoVoices; i++) {
    SCOPED_TRACE(i);
    values_[AutoVoiceParameter(i, kAutoVoiceOn)] = i % 2;
    values_[kAutoVoiceActive + i] = i / 2 % 2;
    values_[AutoVoiceParameter(i, kAutoVoiceInterval)] = -3.f - i;
    values_[AutoVoiceParameter(i, kAutoVoicePan)] = 10.f * i;
    values_[AutoVoiceParameter(i, kAutoVoiceLevel)] = -6.f * i;
    values_[kAutoVoiceDelay + i] = 20.f * i;
    values_[kAutoVoiceCopies + i] = 1.f + i % 3;
  }
  const Settings settings = Make();
  for (int i = 0; i < kNumAutoVoices; i++) {
    SCOPED_TRACE(i);
    const auto& voice = settings.autos.voices[i];
    EXPECT_EQ(voice.is_listed, i % 2 == 1);
    EXPECT_EQ(voice.is_lit, i / 2 % 2 == 1);
    EXPECT_EQ(voice.semitones, -3 - i);
    EXPECT_FLOAT_EQ(voice.pan, 0.1f * i);
    EXPECT_FLOAT_EQ(voice.gain, std::pow(10.f, -0.3f * i));
    EXPECT_EQ(voice.delay_ms, 20 * i);
    EXPECT_EQ(voice.copies, 1 + i % 3);
  }
}

TEST_F(SettingsTest, OfThePad) {
  Check({{kPadLevel, -20, FIELD(pad.gain), 0.1f},
         {kPadWidth, 41, FIELD(pad.width), 0.41f},
         {kPadMotion, 42, FIELD(pad.motion), 0.42f},
         {kPadFormant, 3, FIELD(pad.formant_semitones), 3},
         {kPadAttack, 33, FIELD(pad.attack_ms), 33},
         {kPadRelease, 444, FIELD(pad.release_ms), 444},
         {kPadLength, 111, FIELD(pad.length_ms), 111},
         {kPadRoom, 44, FIELD(pad.room_send), 0.44f}});
}

TEST_F(SettingsTest, OfTheMicrophoneEffects) {
  Check(
      {{kInputEffectsOn, 1 - values_[kInputEffectsOn],
        FIELD(microphone_effects.enabled), 1 - values_[kInputEffectsOn]},
       {kInputGate, -41, FIELD(microphone_effects.gate_db), -41},
       {kInputHighPass, 111, FIELD(microphone_effects.high_pass_hz), 111},
       {kInputDeEss, 42, FIELD(microphone_effects.de_ess_percent), 42},
       {kInputThreshold, -13, FIELD(microphone_effects.threshold_db), -13},
       {kInputRatio, 5, FIELD(microphone_effects.ratio), 5},
       {kInputDrive, 43, FIELD(microphone_effects.drive_percent), 43},
       {kInputLowBoostHz, 222, FIELD(microphone_effects.low_boost_hz), 222},
       {kInputLowBoost, 2, FIELD(microphone_effects.low_boost_db), 2},
       {kInputHighBoostHz, 3333, FIELD(microphone_effects.high_boost_hz), 3333},
       {kInputHighBoost, 4, FIELD(microphone_effects.high_boost_db), 4},
       {kInputLowPass, 9999, FIELD(microphone_effects.low_pass_hz), 9999},
       {kInputDriveModel, 2, FIELD(microphone_effects.drive_model), 2}});
}

TEST_F(SettingsTest, OfTheOtherEffects) {
  const struct {
    int first;
    int drive_model;
    int chorus;
    EffectsSettings (*find)(const Settings&);
  } strips[] = {
      {kChordEffectsOn, kChordDriveModel, kChordChorus,
       [](const Settings& s) { return s.chord.effects; }},
      {kAutoEffectsOn, kAutoDriveModel, kAutoChorus,
       [](const Settings& s) { return s.autos.effects; }},
      {kPadEffectsOn, kPadDriveModel, kPadChorus,
       [](const Settings& s) { return s.pad.effects; }},
  };
  for (const auto& strip : strips) {
    SCOPED_TRACE(kParameters[strip.first].symbol);
    const float set[] = {0, 111, 43, 222, 2, 3333, 4, 9999};
    for (int i = 0; i < 8; i++) values_[strip.first + i] = set[i];
    values_[strip.drive_model] = 1;
    values_[strip.chorus] = 44;
    const EffectsSettings effects = strip.find(Make());
    EXPECT_FALSE(effects.enabled);
    EXPECT_EQ(effects.high_pass_hz, 111);
    EXPECT_EQ(effects.drive_percent, 43);
    EXPECT_EQ(effects.low_boost_hz, 222);
    EXPECT_EQ(effects.low_boost_db, 2);
    EXPECT_EQ(effects.high_boost_hz, 3333);
    EXPECT_EQ(effects.high_boost_db, 4);
    EXPECT_EQ(effects.low_pass_hz, 9999);
    EXPECT_EQ(effects.drive_model, DriveModel::kTube);
    EXPECT_FLOAT_EQ(effects.chorus, 0.44f);
    // They have none of these.
    EXPECT_EQ(effects.gate_db, EffectsSettings().gate_db);
    EXPECT_EQ(effects.threshold_db, EffectsSettings().threshold_db);
    values_[strip.first] = 1;
    EXPECT_TRUE(strip.find(Make()).enabled);
  }
}

TEST_F(SettingsTest, OfRoomAndTuning) {
  Check({{kRoomDecay, 5, FIELD(room_decay_seconds), 5},
         {kRoomTone, 41, FIELD(room_tone), 0.41f},
         {kReferenceHz, 432, FIELD(reference_hz), 432}});
}

#undef FIELD

TEST_F(SettingsTest, TheLowestLevelIsSilence) {
  values_[kSingerLevel] = -40;
  EXPECT_EQ(Make().singer.gain, 0);
  values_[kSingerLevel] = -39;
  EXPECT_FLOAT_EQ(Make().singer.gain, std::pow(10.f, -1.95f));
}

TEST_F(SettingsTest, TheScaleStartsAtItsKey) {
  values_[kScale] = 1;  // major
  values_[kKey] = 0;
  EXPECT_EQ(Make().scale_mask, 0xAB5);
  values_[kKey] = 2;
  EXPECT_EQ(Make().scale_mask, ScaleMaskInKey(0xAB5, 2));
}

TEST_F(SettingsTest, TheCustomScaleHasItsOwnNotes) {
  values_[kScale] = kCustomScale;
  values_[kKey] = 0;
  values_[kScaleMask] = 0x91;
  EXPECT_EQ(Make().scale_mask, 0x91);
  values_[kScaleMask] = 0;  // the tonic at least
  EXPECT_EQ(Make().scale_mask, 1);
  values_[kKey] = 3;
  EXPECT_EQ(Make().scale_mask, 8);
}

TEST_F(SettingsTest, TheToneOfOldProjectsClosesTheLowPass) {
  values_[kChordLowPass] = 20000;
  values_[kRetiredTone] = 50;
  EXPECT_FLOAT_EQ(Make().chord.effects.low_pass_hz, 250 * std::sqrt(72.f));
  values_[kRetiredTone] = 0;
  EXPECT_EQ(Make().chord.effects.low_pass_hz, 300);
  values_[kChordLowPass] = 1000;
  values_[kRetiredTone] = 99;
  EXPECT_EQ(Make().chord.effects.low_pass_hz, 1000);
  values_[kChordLowPass] = 20000;
  values_[kRetiredTone] = 100;
  EXPECT_EQ(Make().chord.effects.low_pass_hz, 20000);
}

TEST(ReleaseSamplesTest, LastsUntilTheLongestTailIsOver) {
  Settings settings;
  settings.chord.release_ms = 100;
  settings.pad.release_ms = 1000;
  EXPECT_NEAR(FindReleaseSamples(settings, 1000), 2200, 1);
  EXPECT_NEAR(FindReleaseSamples(settings, 2000), 4400, 1);
  settings.pad.release_ms = 50;
  EXPECT_NEAR(FindReleaseSamples(settings, 1000), 220, 1);
  settings.autos.voices[4].delay_ms = 300;
  EXPECT_NEAR(FindReleaseSamples(settings, 1000), 520, 1);
  settings.autos.delay_range = 0.5f;
  EXPECT_NEAR(FindReleaseSamples(settings, 1000), 370, 1);
}

}  // namespace
}  // namespace multivoicer
