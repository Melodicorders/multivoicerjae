// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// Function specifiers that overrule the compiler's choice to inline, spelled
// for each compiler. Use them only where `compare.py` shows the need.
#ifndef MULTIVOICER_DSP_INLINING_H_
#define MULTIVOICER_DSP_INLINING_H_

// MULTIVOICER_ALWAYS_INLINE takes the place of `inline`.
#if defined(_MSC_VER) && !defined(__clang__)
#define MULTIVOICER_ALWAYS_INLINE __forceinline
#define MULTIVOICER_NOINLINE __declspec(noinline)
#else
#define MULTIVOICER_ALWAYS_INLINE [[gnu::always_inline]] inline
#define MULTIVOICER_NOINLINE [[gnu::noinline]]
#endif

#endif  // MULTIVOICER_DSP_INLINING_H_
