// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_PRESETS_H_
#define MULTIVOICER_PLUGIN_PRESETS_H_

namespace multivoicer {

inline constexpr int kNumPresets = 8;

extern const char* const kPresetNames[kNumPresets];

// Returns the value that a preset gives to a parameter.
float PresetValue(int preset, int parameter);

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_PRESETS_H_
