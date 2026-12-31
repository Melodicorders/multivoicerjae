// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_ENGINE_DISPLAY_H_
#define MULTIVOICER_PLUGIN_ENGINE_DISPLAY_H_

#include "engine/engine.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {

// Writes down what the window draws of the engine, after a block of
// `num_samples`. The meters fall slowly, and start again from what the engine
// played since the last call.
void ShowEngine(Engine& engine, bool is_corrected, int num_samples,
                UiSnapshot& snapshot);

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_ENGINE_DISPLAY_H_
