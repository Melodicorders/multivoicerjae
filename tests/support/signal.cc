// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/support/signal.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace multivoicer::testing_support {

std::vector<float> Sine(float hz, float amplitude, float sample_rate,
                        int samples) {
  std::vector<float> signal(samples);
  for (int i = 0; i < samples; i++) {
    signal[i] = static_cast<float>(
        amplitude *
        std::sin(2 * M_PI * hz * i / static_cast<double>(sample_rate)));
  }
  return signal;
}

std::vector<float> Voice(float hz, float sample_rate, int samples) {
  std::vector<float> signal(samples);
  for (int i = 0; i < samples; i++) {
    const double cycles = hz * i / static_cast<double>(sample_rate);
    double sum = 0;
    for (int k = 1; k <= 8; k++) {
      sum += std::sin(2 * M_PI * k * cycles + 0.7 * k * k) / k;
    }
    signal[i] = static_cast<float>(0.15 * sum);
  }
  return signal;
}

std::vector<float> Noise(unsigned seed, float amplitude, int samples) {
  std::mt19937 random(seed);
  std::vector<float> signal(samples);
  for (float& sample : signal) {
    sample = static_cast<float>(amplitude * (random() / 2147483647.5 - 1));
  }
  return signal;
}

double RmsDb(const std::vector<float>& signal, int begin, int end) {
  double energy = 0;
  for (int i = begin; i < end; i++) {
    energy += static_cast<double>(signal[i]) * signal[i];
  }
  return 10 * std::log10(energy / (end - begin));
}

float LargestStep(const std::vector<float>& signal) {
  float largest = 0;
  for (size_t i = 1; i < signal.size(); i++) {
    largest = std::max(largest, std::fabs(signal[i] - signal[i - 1]));
  }
  return largest;
}

bool IsFinite(const std::vector<float>& signal) {
  return std::all_of(signal.begin(), signal.end(),
                     [](float sample) { return std::isfinite(sample); });
}

}  // namespace multivoicer::testing_support
