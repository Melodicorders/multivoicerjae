// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "music/interval.h"

#include <cstdlib>

#include "music/scale.h"

namespace multivoicer {

int NoteAtInterval(int note, int semitones, int scale_mask) {
  if (semitones == 0) return note;
  const int direction = semitones < 0 ? -1 : 1;

  if (NumNotes(scale_mask) == 7) {
    int result = note;
    for (int i = std::abs(GenericSteps(semitones)); i > 0; i--) {
      do {
        result += direction;
      } while (!IsInScale(scale_mask, result));
    }
    return result;
  }

  const int target = note + semitones;
  for (int distance = 0; distance < 12; distance++) {
    const int nearer = target - direction * distance;
    if (nearer != note && IsInScale(scale_mask, nearer)) return nearer;
    const int further = target + direction * distance;
    if (IsInScale(scale_mask, further)) return further;
  }
  return target;
}

}  // namespace multivoicer
