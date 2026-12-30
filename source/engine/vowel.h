// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_VOWEL_H_
#define MULTIVOICER_ENGINE_VOWEL_H_

namespace multivoicer {

// A caught vowel: a stretch of sound and the periods found in it.
struct Vowel {
  static constexpr int kMaxSamples = 1 << 17;
  static constexpr int kMaxPeriods = 720;

  float samples[kMaxSamples];

  // For each period: its centre and length, in samples, the gain that brings
  // it to the loudness of the others, and its pitch against theirs, in octaves.
  float place[kMaxPeriods];
  float length[kMaxPeriods];
  float gain[kMaxPeriods];
  float pitch_offset[kMaxPeriods];

  int num_periods;
  int num_samples;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_VOWEL_H_
