// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/settings.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp/drive.h"
#include "dsp/effects_strip.h"
#include "engine/auto_voices.h"
#include "engine/engine_settings.h"
#include "music/pan_shape.h"
#include "music/scale.h"
#include "plugin/parameters.h"

namespace multivoicer {

namespace {

bool IsOn(float value) { return value > 0.5f; }

int Round(float value) { return static_cast<int>(value + 0.5f); }

// The lowest setting of a level is silence.
float Gain(float db) { return db <= -39.5f ? 0.f : std::pow(10.f, db / 20); }

DriveModel ToDriveModel(float value) {
  return static_cast<DriveModel>(std::clamp(Round(value), 0, 2));
}

EffectsSettings MakeMicrophoneEffects(const float* values) {
  EffectsSettings effects;
  effects.enabled = IsOn(values[kInputEffectsOn]);
  effects.gate_db = values[kInputGate];
  effects.high_pass_hz = values[kInputHighPass];
  effects.de_ess_percent = values[kInputDeEss];
  effects.threshold_db = values[kInputThreshold];
  effects.ratio = values[kInputRatio];
  effects.drive_percent = values[kInputDrive];
  effects.low_boost_hz = values[kInputLowBoostHz];
  effects.low_boost_db = values[kInputLowBoost];
  effects.high_boost_hz = values[kInputHighBoostHz];
  effects.high_boost_db = values[kInputHighBoost];
  effects.low_pass_hz = values[kInputLowPass];
  effects.drive_model = ToDriveModel(values[kInputDriveModel]);
  return effects;
}

// The other three strips have their parameters in the same order. `first` is
// the switch.
EffectsSettings MakeEffects(const float* values, int first, int drive_model,
                            int chorus) {
  EffectsSettings effects;
  effects.enabled = IsOn(values[first]);
  effects.high_pass_hz = values[first + 1];
  effects.drive_percent = values[first + 2];
  effects.low_boost_hz = values[first + 3];
  effects.low_boost_db = values[first + 4];
  effects.high_boost_hz = values[first + 5];
  effects.high_boost_db = values[first + 6];
  effects.low_pass_hz = values[first + 7];
  effects.drive_model = ToDriveModel(values[drive_model]);
  effects.chorus = values[chorus] * 0.01f;
  return effects;
}

EngineSettings::Singer MakeSinger(const float* values) {
  EngineSettings::Singer singer;
  singer.gain = Gain(values[kSingerLevel]);
  singer.is_corrected = IsOn(values[kTuneOn]);
  singer.follows_keys = IsOn(values[kTuneTarget]);
  singer.speed_ms = values[kTuneSpeed];
  singer.amount = values[kTuneAmount] * 0.01f;
  singer.vibrato = values[kTuneVibrato] * 0.01f;
  singer.hold = values[kTuneHold] * 0.01f;
  singer.room_send = values[kSingerRoom] * 0.01f;
  return singer;
}

EngineSettings::Chord MakeChord(const float* values, float wheel) {
  EngineSettings::Chord chord;
  chord.gain = 0.9f * Gain(values[kChordLevel]);
  chord.attack_ms = values[kAttack];
  chord.release_ms = values[kRelease];
  chord.slide_ms = values[kSlide];
  chord.max_slide = Round(values[kSlideLimit]);
  chord.copies = Round(values[kCopies]);
  chord.pan = {static_cast<PanMode>(Round(values[kPanMode])),
               values[kWidth] * 0.01f, values[kPanStart],
               values[kPanFloor] * 0.01f, values[kPanSlope] * 0.01f / 12};
  chord.vibrato = values[kVibrato] * 0.01f;
  chord.drift_cents = values[kDrift];
  chord.formant_semitones = values[kFormant];
  chord.wheel = wheel;
  chord.effects =
      MakeEffects(values, kChordEffectsOn, kChordDriveModel, kChordChorus);
  if (values[kRetiredTone] < 99.5f) {
    // Projects of 0.0.1 have one knob for the tone.
    const float low_pass_hz =
        250 * std::pow(72.f, values[kRetiredTone] * 0.01f);
    chord.effects.low_pass_hz =
        std::min(chord.effects.low_pass_hz, std::max(300.f, low_pass_hz));
  }
  chord.room_send = values[kChordRoom] * 0.01f;
  return chord;
}

AutoVoiceSettings MakeAutoVoice(const float* values, int voice) {
  AutoVoiceSettings settings;
  settings.is_listed = IsOn(values[AutoVoiceParameter(voice, kAutoVoiceOn)]);
  settings.is_lit = IsOn(values[kAutoVoiceActive + voice]);
  settings.semitones = static_cast<int>(
      std::lround(values[AutoVoiceParameter(voice, kAutoVoiceInterval)]));
  settings.pan = values[AutoVoiceParameter(voice, kAutoVoicePan)] * 0.01f;
  settings.gain = Gain(values[AutoVoiceParameter(voice, kAutoVoiceLevel)]);
  settings.delay_ms = values[kAutoVoiceDelay + voice];
  settings.copies = std::clamp(Round(values[kAutoVoiceCopies + voice]), 0, 3);
  return settings;
}

EngineSettings::Auto MakeAutos(const float* values) {
  EngineSettings::Auto autos;
  autos.is_on = IsOn(values[kAutoOn]);
  autos.gain = 0.9f * Gain(values[kAutoLevel]);
  for (int i = 0; i < kNumAutoVoices; i++) {
    autos.voices[i] = MakeAutoVoice(values, i);
  }
  autos.pan_range = values[kAutoPanRange] * 0.01f;
  autos.delay_range = values[kAutoDelayRange] * 0.01f;
  autos.is_quantized = IsOn(values[kAutoQuantize]);
  autos.is_diatonic = IsOn(values[kScale]);  // the first is chromatic
  autos.formant_semitones = values[kAutoFormant];
  autos.effects =
      MakeEffects(values, kAutoEffectsOn, kAutoDriveModel, kAutoChorus);
  autos.room_send = values[kAutoRoom] * 0.01f;
  return autos;
}

EngineSettings::Pad MakePad(const float* values) {
  EngineSettings::Pad pad;
  pad.gain = Gain(values[kPadLevel]);
  pad.width = values[kPadWidth] * 0.01f;
  pad.motion = values[kPadMotion] * 0.01f;
  pad.formant_semitones = values[kPadFormant];
  pad.attack_ms = values[kPadAttack];
  pad.release_ms = values[kPadRelease];
  pad.length_ms = values[kPadLength];
  pad.effects = MakeEffects(values, kPadEffectsOn, kPadDriveModel, kPadChorus);
  pad.room_send = values[kPadRoom] * 0.01f;
  return pad;
}

int FindScaleMask(const float* values) {
  const int scale = std::clamp(Round(values[kScale]), 0, kNumScales - 1);
  int mask = kScales[scale].mask;
  if (scale == kCustomScale) mask = Round(values[kScaleMask]) & 0xFFF;
  if (mask == 0) mask = 1;  // a scale has at least its tonic
  return ScaleMaskInKey(mask, std::clamp(Round(values[kKey]), 0, 11));
}

}  // namespace

EngineSettings MakeEngineSettings(const float* values, float wheel) {
  EngineSettings settings;
  settings.microphone_effects = MakeMicrophoneEffects(values);
  settings.singer = MakeSinger(values);
  settings.chord = MakeChord(values, wheel);
  settings.autos = MakeAutos(values);
  settings.pad = MakePad(values);
  settings.room_decay_seconds = values[kRoomDecay];
  settings.room_tone = values[kRoomTone] * 0.01f;
  settings.scale_mask = FindScaleMask(values);
  settings.reference_hz = values[kReferenceHz];
  return settings;
}

uint32_t FindReleaseSamples(const EngineSettings& settings, float sample_rate) {
  // Also of voices that are switched off: one that just was still has its tail
  // to play.
  float longest_delay_ms = 0;
  for (const AutoVoiceSettings& voice : settings.autos.voices) {
    longest_delay_ms =
        std::max(longest_delay_ms, voice.delay_ms * settings.autos.delay_range);
  }
  // A release is inaudible after 2.2 times its length.
  return static_cast<uint32_t>(
      0.0022f *
      std::max(settings.chord.release_ms + longest_delay_ms / 2.2f,
               settings.pad.release_ms) *
      sample_rate);
}

}  // namespace multivoicer
