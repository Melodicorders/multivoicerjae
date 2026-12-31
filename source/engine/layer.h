// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_LAYER_H_
#define MULTIVOICER_ENGINE_LAYER_H_

#include <cstdint>

#include "dsp/effects_strip.h"
#include "engine/audio_history.h"
#include "engine/copy_leveler.h"
#include "engine/grain_player.h"
#include "engine/layer_sound.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/pan_shape.h"

namespace multivoicer {

struct LayerSettings {
  // For each sample, the share of the way that envelopes go.
  float attack;
  float release;
  // How far the formants go along with the pitch, 0 to 1.
  float formant_tracking;
  // Of a pad: how much of the caught vowel moves, 0 to 1.
  float motion;
  PlayingRules rules;
};

// What the layers of an engine share.
struct LayerSource {
  VoiceGroupSource* group_source;
  const PeriodTracker* periods;
  const PitchDetector* pitch;
  const AudioHistory* history;
  const GrainWindow* window;
  // The caught vowels of a pad, or null for a layer that sings along.
  const Vowel* vowels;
};

// One frame of a layer, with its automatic voices apart.
struct LayerFrame {
  float left = 0;
  float right = 0;
  float auto_left = 0;
  float auto_right = 0;

  int num_sounding = 0;    // voices with a key
  bool has_ended = false;  // see VoiceGroup::Update()
};

// A group of voices with its faders and effects: the chord of MIDI, or the pad.
// Each frame takes two steps, PlayVoices() and Finish(), so that more can be
// added in between.
//
// `now` is always the time in samples.
class Layer {
 public:
  explicit Layer(const LayerSource& source);

  // Sets the sample rate and starts anew, with the faders down.
  void Prepare(float sample_rate, const PanShape& pan);
  // Lets the old sound of the effects fade out for a jump in the song.
  void Jump();

  void Set(const LayerSettings& settings) { settings_ = settings; }
  void SetEffects(const LayerSound& sound);

  VoiceGroup& group() { return group_; }
  const VoiceGroup& group() const { return group_; }

  // Says at once how many voices are to be heard, instead of gliding there.
  void SetNumSounding(int num_sounding);
  // Puts the faders where they are to be.
  void JumpToGains(const LayerSound& sound);

  // Returns the next frame of the voices. `wobble` is what the voices of a
  // locked triad share in place of their own, in octaves.
  LayerFrame PlayVoices(const LayerSound& sound, float wobble, int64_t now);

  // Passes a frame through the effects and faders.
  void Finish(const LayerSound& sound, int64_t now, LayerFrame& frame);

 private:
  static constexpr int kNumLevelers = 6;

  // The sum of the copies of one automatic voice.
  struct CopySum {
    bool is_playing;
    float left;
    float right;
    float left_power;
    float right_power;
  };

  bool is_pad() const { return source_.vowels != nullptr; }

  // Lets a voice go that has waited long enough for a new key, and counts it if
  // it sounds.
  void UpdateHold(int64_t now, Voice& voice, LayerFrame& frame) const;
  // Moves a voice on by one sample.
  void StepVoice(const LayerSound& sound, float wobble, int64_t now,
                 Voice& voice);
  // Adds the copies of automatic voices, their sums held even.
  void AddCopies(CopySum (&sums)[kNumLevelers], int64_t now, LayerFrame& frame);
  void AddGrain(const LayerSound& sound, float wobble, int64_t now,
                Voice& voice);

  const LayerSource source_;
  LayerSettings settings_ = {};
  float sample_rate_ = 0;
  float num_sounding_step_ = 0;  // for each sample, 0 to 1
  float gain_step_ = 0;

  float num_sounding_ = 1;
  float gain_ = 0;
  float auto_gain_ = 0;
  VoiceGroup group_;
  CopyLeveler levelers_[kNumLevelers];
  EffectsStrip effects_;
  EffectsStrip auto_effects_;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_LAYER_H_
