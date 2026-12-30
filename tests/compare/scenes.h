// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// The scripted performances both versions of the plugin are given.
#ifndef MULTIVOICER_TESTS_COMPARE_SCENES_H_
#define MULTIVOICER_TESTS_COMPARE_SCENES_H_

#include <vector>

#include "tests/compare/player.h"

struct Scene {
  const char* name;
  double sample_rate;
  void (*play)(Player& player);
};

const std::vector<Scene>& AllScenes();

#endif  // MULTIVOICER_TESTS_COMPARE_SCENES_H_
