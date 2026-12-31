// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_VERSION_H_
#define MULTIVOICER_PLUGIN_VERSION_H_

// The one place the version is set: plugin info and window both read it.
#define MV_MAJOR 0
#define MV_MINOR 0
#define MV_PATCH 2
#define MV_STR2(a, b, c) #a "." #b "." #c
#define MV_STR(a, b, c) MV_STR2(a, b, c)
#define MV_VERSION MV_STR(MV_MAJOR, MV_MINOR, MV_PATCH)

#endif  // MULTIVOICER_PLUGIN_VERSION_H_
