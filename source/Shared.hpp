#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

#include "DistrhoPlugin.hpp"
#include "music/scale.h"
#include "plugin/parameters.h"
#include "plugin/presets.h"
#include "plugin/ui_bridge.h"
#include "plugin/version.h"
START_NAMESPACE_DISTRHO
// Until the window is refactored too, its code and this file use these names
// without their namespace.
using namespace multivoicer;
// Three neighbouring keys, by default the lowest of a piano, too low to sing,
// are commands. Being notes, they are recorded with the performance, to the
// sample, and so survive an export. First (A0): catch. Second: let go. Third
// held + a key: transpose by that key's distance from middle C, which is 39
// above the first. A keyboard with a transpose of its own sends A0 as another
// note, so the first key can be taught (kCatchKey), and all else is measured
// from it
static constexpr int kMiddle = 39;
class MvPlugin : public Plugin {
 public:
  UiBridge bridge;
  MvPlugin() : Plugin(kNumParameters, kNumPresets, 2) {}
};
END_NAMESPACE_DISTRHO
