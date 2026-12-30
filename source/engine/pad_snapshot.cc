// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pad_snapshot.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"

namespace multivoicer {
namespace {

constexpr float kLargestStep = 32767;

}  // namespace

void StoreVowel(const Vowel& vowel, float sample_rate, PadSnapshot& snapshot) {
  // Each stored sample is the mean of `ratio` samples.
  int ratio =
      std::max(1, static_cast<int>(std::ceil(sample_rate / 48000 - 0.01f)));
  while (vowel.num_samples / ratio > PadSnapshot::kMaxSamples) ratio++;
  snapshot.sample_rate = sample_rate / ratio;
  snapshot.num_samples = vowel.num_samples / ratio;

  float peak = 1e-6f;
  for (int i = 0; i < vowel.num_samples; i++) {
    peak = std::max(peak, std::fabs(vowel.samples[i]));
  }
  snapshot.scale = peak / kLargestStep;
  for (int i = 0; i < snapshot.num_samples; i++) {
    float sum = 0;
    for (int k = 0; k < ratio; k++) sum += vowel.samples[i * ratio + k];
    snapshot.samples[i] = static_cast<int16_t>(std::lround(std::clamp(
        sum / (ratio * snapshot.scale), -kLargestStep, kLargestStep)));
  }

  snapshot.num_periods = vowel.num_periods;
  for (int i = 0; i < vowel.num_periods; i++) {
    snapshot.place[i] = vowel.place[i] / ratio;
    snapshot.length[i] = vowel.length[i] / ratio;
    snapshot.gain[i] = vowel.gain[i];
    snapshot.pitch_offset[i] = vowel.pitch_offset[i];
  }
}

void RestoreVowel(const PadSnapshot& snapshot, float sample_rate,
                  Vowel& vowel) {
  const float ratio = sample_rate / snapshot.sample_rate;
  vowel.num_samples = std::min(static_cast<int>(snapshot.num_samples * ratio),
                               Vowel::kMaxSamples);
  if (std::fabs(ratio - 1) < 1e-4f) {
    for (int i = 0; i < vowel.num_samples; i++) {
      vowel.samples[i] = snapshot.samples[i] * snapshot.scale;
    }
  } else {
    for (int i = 0; i < vowel.num_samples; i++) {
      const double position = i / static_cast<double>(ratio);
      const int before =
          std::min(static_cast<int>(position), snapshot.num_samples - 2);
      const auto fraction = static_cast<float>(position - before);
      const int16_t* const sample = snapshot.samples + before;
      vowel.samples[i] =
          (sample[0] + fraction * (sample[1] - sample[0])) * snapshot.scale;
    }
  }

  vowel.num_periods = snapshot.num_periods;
  for (int i = 0; i < snapshot.num_periods; i++) {
    vowel.place[i] = std::min(snapshot.place[i] * ratio,
                              static_cast<float>(vowel.num_samples - 1));
    vowel.length[i] = snapshot.length[i] * ratio;
    vowel.gain[i] = snapshot.gain[i];
    vowel.pitch_offset[i] = snapshot.pitch_offset[i];
  }
}

void StoreNotes(const VoiceGroup& group, PadSnapshot& snapshot) {
  snapshot.num_notes = 0;
  for (const Voice& voice : group) {
    if (!voice.is_on || !voice.is_held) continue;
    snapshot.notes[snapshot.num_notes++] = {
        voice.key,          voice.copy,       voice.copies,
        voice.side,         voice.group,      voice.level,
        voice.target,       voice.spread,     voice.formant_offset,
        voice.glide_factor, voice.vowel_home, voice.just_target,
        voice.is_just,      voice.is_auto,    voice.auto_pan};
  }
}

}  // namespace multivoicer
