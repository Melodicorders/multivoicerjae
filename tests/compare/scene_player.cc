// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// scene_player --list | scene_player <scene> <output directory>
#include <cstdio>
#include <cstring>

#include "tests/compare/player.h"
#include "tests/compare/scenes.h"

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], "--list") == 0) {
    for (const Scene& scene : AllScenes()) std::puts(scene.name);
    return 0;
  }
  for (const Scene& scene : AllScenes()) {
    if (argc == 3 && std::strcmp(argv[1], scene.name) == 0) {
      Player player(scene.sample_rate, argv[2]);
      scene.play(player);
      return 0;
    }
  }
  std::fprintf(stderr, "usage: scene_player --list | <scene> <output dir>\n");
  return 2;
}
