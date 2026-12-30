// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_VOICE_H_
#define MULTIVOICER_ENGINE_VOICE_H_

#include <cstdint>

#include "engine/grain_player.h"
#include "engine/period_tracker.h"
#include "engine/random.h"
#include "engine/vowel.h"

namespace multivoicer {

// One voice: what it is to sing, and how far it has come. Times are in samples,
// pitches in MIDI notes. All zero is a voice that is off.
struct Voice {
  bool is_on;
  bool is_held;     // by its key; else it is fading out
  bool is_carried;  // it slid here from another note
  bool is_auto;     // at an interval from the singer; else it has a key

  int key;
  int group;  // the voices that sing one note together
  int copy;   // which of them this is, from 0
  int copies;

  // The gesture that brought it here.
  int64_t assigned_at;
  int64_t split_at;     // when another voice last started from this one
  int64_t released_at;  // or 0
  int64_t release_in;   // time left for a new key to take it over, or 0
  float start_pitch;
  float limited_start;  // where the longest slide allowed begins, or -1

  // The pitch follows `target` through two smoothing steps.
  float target;
  float half_way;
  float pitch;
  float glide_step;    // for each sample, 0 to 1
  float glide_factor;  // makes each voice a little slower or faster
  float drift;         // wanders around 0
  float bend_offset;   // semitones that keep a fading pad where it was when the
                       // next catch changed the bend all pad voices share

  // Just intonation, in cents.
  bool is_just;
  float just_target;
  float just_cents;
  float just_share;  // how far it is locked, 0 to 1

  float level;
  float envelope;
  float release_speed;  // 1 is as set

  int side;        // of a single voice: -1 or 1
  float spread;    // of a copy: its place, -1 to 1
  float auto_pan;  // of an automatic voice
  float pan;       // where it is now, or kNoPan
  float pan_gains[2];

  float delay_seconds;   // copies sing a little late
  float formant_offset;  // in octaves

  // In the pad: the vowel and the walk through its periods.
  int vowel;  // or -1
  int period;
  int direction;
  float vowel_position;
  float vowel_home;  // 0 to 1, where it stands without motion

  // In the pad, 1 to 6 for the copies of one automatic voice, whose sum is held
  // even; else 0.
  int8_t even_group;

  double next_grain;  // when it is due
  GrainPlayer grains;
};

// The pan of a voice that has not been placed yet.
inline constexpr float kNoPan = 99;

// What a grain is to sound like.
struct GrainTone {
  float log2_hz;
  float speed;  // see Grain
};

// Returns a held voice for `key` that starts at the pitch `from`.
Voice MakeVoice(int key, int copy, int copies, float from, int64_t now,
                float sample_rate, Random& random);

// Adds the next grain, from the newest period the singer sang. In between
// vowels the lead goes on with the sound as it is and the others pause.
void AddSungGrain(const GrainTone& tone, const PeriodTracker& periods,
                  bool is_lead, int64_t now, float sample_rate, Voice& voice);

// Adds the next grain, from a caught vowel that the voice scans back and forth.
// `motion`, 0 to 1, sets how much of it and how fast. At 0 it stands still on
// one period.
void AddCaughtGrain(const GrainTone& tone, const Vowel& vowel, float motion,
                    int64_t now, float sample_rate, Random& random,
                    Voice& voice);

// Lets the pitch wander. To be called every kDriftInterval samples.
inline constexpr int kDriftInterval = 64;

// A time before all others, for what has not happened yet.
inline constexpr int64_t kLongAgo = -1000000;
void UpdateDrift(float sample_rate, Random& random, Voice& voice);

// Moves the envelope by one sample; `attack` and `release` are the shares of
// the way it goes. Switches the voice off once it has faded out.
void UpdateEnvelope(float attack, float release, Voice& voice);

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_VOICE_H_
