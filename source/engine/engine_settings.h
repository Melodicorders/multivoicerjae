// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_ENGINE_SETTINGS_H_
#define MULTIVOICER_ENGINE_ENGINE_SETTINGS_H_

#include "dsp/effects_strip.h"
#include "engine/auto_voices.h"
#include "music/pan_shape.h"

namespace multivoicer {

// What the knobs say. The gate, de-esser and compressor belong to the
// microphone: the other effects leave them out.
struct EngineSettings {
  struct Singer {
    float gain = 1;
    // The pitch correction, see CorrectionSettings.
    bool is_corrected = false;
    bool follows_keys = false;  // to the keys that are down, if any
    float speed_ms = 35;
    float amount = 1;
    float vibrato = 1;
    float hold = 0.25f;
    float room_send = 0;
  };

  // The voices of MIDI keys.
  struct Chord {
    float gain = 0.9f;
    float attack_ms = 15;
    float release_ms = 120;
    float slide_ms = 250;  // see PlayingRules
    int max_slide = 5;
    int copies = 1;  // of each note, 1 to 3
    PanShape pan;
    float vibrato = 0.45f;  // how much of the singer's, 0 to 1
    float drift_cents = 5;
    float formant_semitones = 0;
    float wheel = 0;  // closes the low-pass filter, 0 to 1
    EffectsSettings effects;
    float room_send = 0;
  };

  // The voices at an interval from the singer.
  struct Auto {
    bool is_on = true;
    float gain = 0.9f;
    AutoVoiceSettings voices[AutoSettings::kNumVoices];
    float pan_range = 1;  // these scale every pan and every delay, 0 to 1
    float delay_range = 1;
    bool is_quantized = false;  // see AutoSettings
    bool is_diatonic = false;
    float formant_semitones = 0;
    EffectsSettings effects;
    float room_send = 0;
  };

  // The pad. All but its times is relative to the sound that was caught, so the
  // neutral setting is exactly that sound.
  struct Pad {
    float gain = 1;
    float width = 1;
    float motion = 0.6f;
    float formant_semitones = 0;
    float attack_ms = 120;
    float release_ms = 900;
    float length_ms = 200;  // of the vowel to catch
    EffectsSettings effects;
    float room_send = 0;
  };

  EffectsSettings microphone_effects;
  Singer singer;
  Chord chord;
  Auto autos;
  Pad pad;

  float room_decay_seconds = 2;
  float room_tone = 0.5f;  // 0 (dark) to 1 (bright)

  int scale_mask = 0xFFF;
  float reference_hz = 440;  // of MIDI note 69, 400 to 480
  // How far the formants go along with the pitch, 0 to 1.
  float formant_tracking = 0.08f;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_ENGINE_SETTINGS_H_
