// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_SETTINGS_H_
#define MULTIVOICER_PLUGIN_SETTINGS_H_

#include <cstdint>

#include "engine/engine_settings.h"

namespace multivoicer {

// Returns what the parameters mean to the engine. `values` has one for each
// ParameterId. `wheel` is the modulation wheel, 0 to 1.
EngineSettings MakeEngineSettings(const float* values, float wheel);

// Returns how many samples pass until every release and delay is over. The room
// comes on top, see Engine::FindTailSamples().
uint32_t FindReleaseSamples(const EngineSettings& settings, float sample_rate);

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_SETTINGS_H_
