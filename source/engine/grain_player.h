// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_GRAIN_PLAYER_H_
#define MULTIVOICER_ENGINE_GRAIN_PLAYER_H_

#include <cstdint>

#include "engine/audio_history.h"
#include "engine/vowel.h"

namespace multivoicer {

// The shape of a grain: a Hann window, which fades in and out so that grains
// half their length apart add up to one.
class GrainWindow {
 public:
  GrainWindow();

  // Returns the window at `distance` from its centre, from 0 to below 1, where
  // it ends.
  float At(float distance) const;

 private:
  static constexpr int kSteps = 2048;

  float values_[kSteps + 2];
};

// Two periods of sound around the centre of one, played at a chosen time.
struct Grain {
  double centre;      // when the middle sounds, in samples
  float half_length;  // in samples
  float gain;
  float speed;         // of reading: above 1 raises the formants, not the pitch
  double source;       // the place in the sound that is heard at the centre
  const Vowel* vowel;  // the sound, or null for the microphone's history
};

// Plays the overlapping grains of one voice. How far apart they are makes the
// pitch, whatever pitch the sound in them had (PSOLA: Moulines & Charpentier,
// "Pitch-synchronous waveform processing techniques for text-to-speech
// synthesis using diphones", 1990).
class GrainPlayer {
 public:
  static constexpr int kMaxGrains = 20;

  // Adds a grain, or drops it when kMaxGrains are playing.
  void Add(const Grain& grain);

  // Stops all grains at once.
  void Clear();

  // Returns the sum of the grains at the time `now`, which must not go back.
  float Play(int64_t now, const AudioHistory& history,
             const GrainWindow& window);

  // Returns whether a grain of `vowel` is playing or waiting.
  bool IsPlaying(const Vowel& vowel) const;

 private:
  struct Slot {
    Grain grain;
    bool is_on;
  };

  Slot slots_[kMaxGrains] = {};
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_GRAIN_PLAYER_H_
