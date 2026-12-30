// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_LAYER_SOUND_H_
#define MULTIVOICER_ENGINE_LAYER_SOUND_H_

#include "dsp/effects_strip.h"
#include "music/pan_shape.h"

namespace multivoicer {

// What a layer, the chord of MIDI or a caught pad, plays with. The automatic
// voices in it have settings of their own.
struct LayerSound {
  float gain;
  float drift_cents;
  float vibrato;  // how much of the singer's, 0 to 1
  float formant_semitones;
  float bend;  // in semitones, with the reference pitch
  int copies;  // of each note, 1 to 3
  PanShape pan;
  EffectsSettings effects;

  float auto_gain;
  float auto_formant_semitones;
  EffectsSettings auto_effects;

  // How much goes into the room.
  float room_send = 0;
  float auto_room_send = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_LAYER_SOUND_H_
