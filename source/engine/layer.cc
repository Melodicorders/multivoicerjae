// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/layer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/copy_leveler.h"
#include "engine/in_order.h"
#include "engine/layer_sound.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

constexpr int kUpdateInterval = 16;

}  // namespace

Layer::Layer(const LayerSource& source)
    : source_(source), group_(source.vowels != nullptr, source.group_source) {}

void Layer::Prepare(float sample_rate, const PanShape& pan) {
  sample_rate_ = sample_rate;
  const float rate_ratio = 44100 / sample_rate;
  num_sounding_step_ = 0.0003f * rate_ratio;
  gain_step_ = 0.004f * rate_ratio;

  num_sounding_ = 1;
  gain_ = 0;
  auto_gain_ = 0;
  group_.Prepare(sample_rate, pan);
  for (CopyLeveler& leveler : levelers_) leveler.Prepare(sample_rate);
  effects_.Prepare(sample_rate);
  auto_effects_.Prepare(sample_rate);
}

void Layer::Jump() {
  effects_.Jump();
  auto_effects_.Jump();
}

void Layer::SetEffects(const LayerSound& sound) {
  effects_.SetTarget(sound.effects);
  auto_effects_.SetTarget(sound.auto_effects);
}

void Layer::SetNumSounding(int num_sounding) {
  num_sounding_ = std::max(num_sounding, 1);
}

void Layer::JumpToGains(const LayerSound& sound) {
  gain_ = sound.gain;
  auto_gain_ = sound.auto_gain;
}

LayerFrame Layer::PlayVoices(const LayerSound& sound, float wobble,
                             int64_t now) {
  LayerFrame frame;
  CopySum sums[kNumLevelers] = {};
  bool has_copies = false;
  for (Voice& voice : group_) {
    if (!voice.is_on) continue;
    UpdateHold(now, voice, frame);
    if (is_pad() && voice.vowel < 0) continue;
    StepVoice(sound, wobble, now, voice);
    if (!voice.is_on) {
      frame.has_ended = true;
      continue;
    }

    const float sample =
        voice.grains.Play(now, *source_.history, *source_.window) *
        voice.envelope * voice.level * 1.2f;
    const float left = sample * voice.pan_gains[0];
    const float right = sample * voice.pan_gains[1];
    if (voice.even_group != 0) {
      has_copies = true;
      CopySum& sum = sums[voice.even_group - 1];
      sum.is_playing = true;
      sum.left += left;
      sum.right += right;
      sum.left_power += left * left;
      sum.right_power += right * right;
    } else if (voice.is_auto) {
      frame.auto_left += left;
      frame.auto_right += right;
    } else {
      frame.left += left;
      frame.right += right;
    }
  }
  if (has_copies) AddCopies(sums, now, frame);
  return frame;
}

void Layer::UpdateHold(int64_t now, Voice& voice, LayerFrame& frame) const {
  if (voice.release_in > 0 && --voice.release_in == 0) {
    voice.is_held = false;
    frame.has_ended = true;
  }
  if (!voice.is_held && voice.released_at == 0) voice.released_at = now;
  if (!voice.is_auto && (voice.is_held || voice.envelope > 0.05f)) {
    frame.num_sounding++;
  }
}

void Layer::StepVoice(const LayerSound& sound, float wobble, int64_t now,
                      Voice& voice) {
  if (now % kUpdateInterval == 0 || voice.pan == kNoPan) {
    group_.UpdateVoice(settings_.rules, now, voice);
  }
  voice.half_way += voice.glide_step * (voice.target - voice.half_way);
  voice.pitch += voice.glide_step * (voice.half_way - voice.pitch);
  if (now % kDriftInterval == 0) {
    UpdateDrift(sample_rate_, source_.group_source->random, voice);
  }
  if (now >= voice.next_grain) AddGrain(sound, wobble, now, voice);
  UpdateEnvelope(settings_.attack, settings_.release, voice);
}

void Layer::AddCopies(CopySum (&sums)[kNumLevelers], int64_t now,
                      LayerFrame& frame) {
  for (int i = 0; i < kNumLevelers; i++) {
    CopySum& sum = sums[i];
    if (!sum.is_playing) continue;
    levelers_[i].Process(sum.left_power, sum.right_power, true, now, sum.left,
                         sum.right);
    frame.auto_left += sum.left;
    frame.auto_right += sum.right;
  }
}

void Layer::AddGrain(const LayerSound& sound, float wobble, int64_t now,
                     Voice& voice) {
  // Drifting apart is what makes voices beat, so a locked triad does not.
  const float cents = sound.drift_cents * voice.drift * (1 - voice.just_share) +
                      voice.just_cents;
  const float bend = InOrder(sound.bend + voice.bend_offset);
  const float formant_semitones =
      voice.is_auto ? sound.auto_formant_semitones : sound.formant_semitones;
  GrainTone tone = {
      std::log2(440.f) + (voice.pitch + bend + cents * 0.01f - 69) / 12,
      std::exp2((voice.pitch - 57) * settings_.formant_tracking / 12 +
                formant_semitones / 12 + voice.formant_offset)};

  if (!is_pad()) {
    tone.log2_hz += sound.vibrato * source_.pitch->vibrato_octaves();
    AddSungGrain(tone, *source_.periods, false, now, sample_rate_, voice);
    return;
  }
  // Each voice carries the wobble of the period it happens to be on, like a
  // choir. In a locked triad that would pull the ratios apart, so there all of
  // them share one.
  const Vowel& vowel = source_.vowels[voice.vowel];
  tone.log2_hz += sound.vibrato * settings_.motion *
                  (vowel.pitch_offset[voice.period] * (1 - voice.just_share) +
                   wobble * voice.just_share);
  AddCaughtGrain(tone, vowel, settings_.motion, now, sample_rate_,
                 source_.group_source->random, voice);
}

void Layer::Finish(const LayerSound& sound, int64_t now, LayerFrame& frame) {
  group_.Update(frame.has_ended, settings_.rules, now);
  if (frame.num_sounding > 0) {
    num_sounding_ += num_sounding_step_ * (frame.num_sounding - num_sounding_);
  }
  gain_ += gain_step_ * (sound.gain - gain_);
  auto_gain_ += gain_step_ * (sound.auto_gain - auto_gain_);

  // A chord is as loud as one note. An automatic voice has a fader of its own
  // and is left alone.
  const float chord_gain = 1 / std::sqrt(std::max(num_sounding_, 1.f));
  frame.left *= chord_gain;
  frame.right *= chord_gain;
  effects_.Process(frame.left, frame.right, 0);
  auto_effects_.Process(frame.auto_left, frame.auto_right, 0);
  frame.left *= gain_;
  frame.right *= gain_;
  frame.auto_left *= auto_gain_;
  frame.auto_right *= auto_gain_;
}

}  // namespace multivoicer
