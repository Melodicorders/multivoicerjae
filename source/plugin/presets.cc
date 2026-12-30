// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/presets.h"

#include "plugin/parameters.h"

namespace multivoicer {

namespace {

struct Change {
  int preset;
  ParameterId parameter;
  float value;
};

// A preset is the default values with these changes.
constexpr Change kChanges[] = {
    {1, kChordLevel, -40}, {1, kTuneOn, 1},          {1, kTuneSpeed, 25},
    {2, kSlide, 0},        {2, kAttack, 14},         {3, kWidth, 80},
    {4, kSlide, 350},      {4, kChordLowPass, 2000}, {4, kWidth, 90},
    {4, kCopies, 2},       {4, kAttack, 40},         {4, kRelease, 220},
    {4, kDrift, 6},        {4, kFormant, -0.6f},     {5, kPanMode, 2},
    {5, kPanSlope, 30},    {5, kDrift, 8},           {5, kAttack, 30},
    {6, kPadAttack, 350},  {6, kPadRelease, 2800},   {6, kPadMotion, 75},
    {6, kPadWidth, 130},   {7, kChordLevel, -40},    {7, kPadNotes, 1},
    {7, kPadAttack, 25},   {7, kPadRelease, 350},
};

}  // namespace

const char* const kPresetNames[kNumPresets] = {
    "Start here", "Pitch correction only",
    "Re-attack",  "Slide",
    "Dark slide", "Choir",
    "Vowel pad",  "Vowel keyboard",
};

float PresetValue(int preset, int parameter) {
  for (const Change& change : kChanges) {
    if (change.preset == preset && change.parameter == parameter) {
      return change.value;
    }
  }
  return kParameters[parameter].default_value;
}

}  // namespace multivoicer
