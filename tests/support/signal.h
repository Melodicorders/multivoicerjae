// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// Test signals, and what the tests measure in them.
#ifndef MULTIVOICER_TESTS_SUPPORT_SIGNAL_H_
#define MULTIVOICER_TESTS_SUPPORT_SIGNAL_H_

#include <vector>

namespace multivoicer::testing_support {

std::vector<float> Sine(float hz, float amplitude, float sample_rate,
                        int samples);

// Returns a steady tone with the harmonics of a voice: eight, the k-th 1/k as
// strong as the first, which has an amplitude of 0.15.
std::vector<float> Voice(float hz, float sample_rate, int samples);

// Returns white noise between -amplitude and amplitude, the same on every
// platform for the same seed.
std::vector<float> Noise(unsigned seed, float amplitude, int samples);

// Returns the level from `begin` up to `end` in dB, where a constant 1 is 0 dB.
double RmsDb(const std::vector<float>& signal, int begin, int end);

// Returns the largest difference between two samples in a row.
float LargestStep(const std::vector<float>& signal);

bool IsFinite(const std::vector<float>& signal);

}  // namespace multivoicer::testing_support

#endif  // MULTIVOICER_TESTS_SUPPORT_SIGNAL_H_
