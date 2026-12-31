// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/nearest_note.h"

#include <cmath>

#include "music/just_intonation.h"
#include "music/scale.h"

namespace multivoicer {

NearestNote FindNearestNote(float pitch, int scale_mask, const Triad& triad,
                            int current, float hold) {
  NearestNote nearest = {static_cast<int>(std::lround(pitch)), pitch};
  float smallest_distance = 99;
  const int middle = static_cast<int>(pitch);
  for (int note = middle - 6; note <= middle + 7; note++) {
    if (!IsInScale(scale_mask, note) && !IsInTriad(note, triad)) continue;
    const float note_pitch = note + SemitonesFromEqual(note, triad);
    const float distance =
        std::fabs(note_pitch - pitch) - (note == current ? hold : 0);
    if (distance < smallest_distance) {
      smallest_distance = distance;
      nearest = {note, note_pitch};
    }
  }
  return nearest;
}

}  // namespace multivoicer
