// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// How far to the side a note may stand, by its pitch.
#ifndef MULTIVOICER_MUSIC_PAN_SHAPE_H_
#define MULTIVOICER_MUSIC_PAN_SHAPE_H_

#include <algorithm>
#include <cmath>

namespace multivoicer {

// kStandard: pitch goes as pan squared, a parabola with its tip at A2, full
// width three octaves up. kCustom: a floor, then a straight line. kChoir: fills
// the custom shape with three voices to a note.
enum class PanMode { kStandard = 0, kCustom = 1, kChoir = 2 };

struct PanShape {
  PanMode mode = PanMode::kStandard;
  float width = 0.7f;     // of the standard shape, 0 to 1
  float start_note = 45;  // MIDI note where the custom line starts
  float floor = 0;        // of the custom shape, 0 to 1
  float slope = 0.0208f;  // of the custom line, per semitone

  // Returns the limit for a note, 0 (middle) to 1 (hard to the side).
  float LimitAt(float note) const {
    if (mode == PanMode::kStandard) {
      const float position = std::clamp((note - 45) / 36.f, 0.f, 1.f);
      return width * std::sqrt(position);
    }
    return std::clamp(floor + slope * std::max(note - start_note, 0.f), 0.f,
                      1.f);
  }
};

}  // namespace multivoicer

#endif  // MULTIVOICER_MUSIC_PAN_SHAPE_H_
