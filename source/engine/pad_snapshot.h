// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PAD_SNAPSHOT_H_
#define MULTIVOICER_ENGINE_PAD_SNAPSHOT_H_

#include <cstdint>

#include "engine/layer_sound.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/just_intonation.h"

namespace multivoicer {

// A caught pad as a value: everything needed to make it ring again, at any
// sample rate. Times are in samples.
struct PadSnapshot {
  static constexpr int kMaxSamples = 44000;

  // A voice of the pad, with the fields of Voice.
  struct Note {
    int key;
    int copy;
    int copies;
    int side;
    int group;
    float level;
    float target;
    float spread;
    float formant_offset;
    float glide_factor;
    float vowel_home;
    float just_target;
    bool is_just;
    bool is_auto;
    float auto_pan;
  };

  bool is_used;
  // It was caught before keys and automatic voices were counted apart. The file
  // keeps this. It is heard only if a pad of automatic voices alone is made to
  // follow the keys, whose first ones then start as quiet as they did.
  bool is_version_3;

  LayerSound sound;
  Triad triad;
  int num_notes;
  Note notes[VoiceGroup::kMaxVoices];

  // The vowel, with the fields of Vowel.
  float sample_rate;
  int num_periods;
  float place[Vowel::kMaxPeriods];
  float length[Vowel::kMaxPeriods];
  float gain[Vowel::kMaxPeriods];
  float pitch_offset[Vowel::kMaxPeriods];

  // The samples come last, so that no more than are used need to be copied. One
  // step is worth `scale`.
  float scale;
  int num_samples;
  int16_t samples[kMaxSamples];
};

// Stores a vowel at 48 kHz or somewhat less, or lower still if it would not
// fit.
void StoreVowel(const Vowel& vowel, float sample_rate, PadSnapshot& snapshot);

// Brings the vowel of a snapshot to a sample rate.
void RestoreVowel(const PadSnapshot& snapshot, float sample_rate, Vowel& vowel);

// Stores the held voices of a pad.
void StoreNotes(const VoiceGroup& group, PadSnapshot& snapshot);

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PAD_SNAPSHOT_H_
