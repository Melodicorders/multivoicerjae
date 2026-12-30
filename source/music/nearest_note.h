// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_MUSIC_NEAREST_NOTE_H_
#define MULTIVOICER_MUSIC_NEAREST_NOTE_H_

#include "music/just_intonation.h"

namespace multivoicer {

struct NearestNote {
  int note;
  float pitch;  // the note's, in tune with the triad
};

// Returns the note nearest to `pitch` among those of the scale and the triad.
// `current` is the note in hand: another must be nearer by `hold` semitones.
// Without a note within reach, 6 semitones, it is the nearest of all, and the
// pitch stays as it is.
NearestNote FindNearestNote(float pitch, int scale_mask, const Triad& triad,
                            int current, float hold);

}  // namespace multivoicer

#endif  // MULTIVOICER_MUSIC_NEAREST_NOTE_H_
