// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// How far the notes of a root-position triad move from twelve-tone equal
// temperament to sound just. The root keeps its equal-tempered pitch. Cents are
// 1200 log2 of a frequency ratio; an equal semitone is 100.
#ifndef MULTIVOICER_MUSIC_JUST_INTONATION_H_
#define MULTIVOICER_MUSIC_JUST_INTONATION_H_

#include "music/scale.h"

namespace multivoicer {

// The triad's third, in semitones above the root.
enum class Third { kNone = 0, kMinor = 3, kMajor = 4 };

// Returns the offset for a note 0 to 11 semitones above the root; 0 unless it
// is the triad's third or fifth. With `third` kNone, ask only about triad
// notes: the root then takes the minor third's value.
inline float CentsFromEqual(int semitones_above_root, Third third) {
  if (semitones_above_root == static_cast<int>(third)) {
    return third == Third::kMajor ? -13.6863f  // 5/4: 1200 log2(5/4) - 400
                                  : 15.6413f;  // 6/5: 1200 log2(6/5) - 300
  }
  return semitones_above_root == 7 ? 1.9550f  // 3/2: 1200 log2(3/2) - 700
                                   : 0.f;
}

struct Triad {
  int root = -1;  // the pitch class, 0 to 11 from C, or -1 for no triad
  Third third = Third::kNone;
};

// Returns whether a note is one of the triad's three.
inline bool IsInTriad(int note, const Triad& triad) {
  if (triad.root < 0) return false;
  const int above = PitchClass(note - triad.root);
  return above == 0 || above == 7 || above == static_cast<int>(triad.third);
}

// Returns how far a note lies from equal temperament in tune with the triad; 0
// for notes that are not in it.
inline float SemitonesFromEqual(int note, const Triad& triad) {
  if (!IsInTriad(note, triad)) return 0;
  return CentsFromEqual(PitchClass(note - triad.root), triad.third) * 0.01f;
}

}  // namespace multivoicer

#endif  // MULTIVOICER_MUSIC_JUST_INTONATION_H_
