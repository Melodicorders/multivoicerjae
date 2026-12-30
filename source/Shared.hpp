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
class MvPlugin : public Plugin {
 public:
  UiBridge bridge;
  MvPlugin() : Plugin(kNumParameters, kNumPresets, 2) {}
};
END_NAMESPACE_DISTRHO
