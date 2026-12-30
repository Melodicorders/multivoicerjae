// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_FILTER_H_
#define MULTIVOICER_DSP_FILTER_H_

#include <cmath>
#include <cstring>

namespace multivoicer {

// Returns tan(pi f / sample_rate), with f limited to 0.45 of the sample rate.
inline float WarpFrequency(float hz, float sample_rate) {
  const float limit = 0.45f * sample_rate;
  return std::tan(static_cast<float>(M_PI) * (limit < hz ? limit : hz) /
                  sample_rate);
}

// A two-channel, second-order state-variable filter with Q = 1/sqrt(2) (A.
// Simper, "Solving the continuous SVF equations using trapezoidal integration",
// Cytomic, 2013): exact at any setting and safe to sweep. Cutoffs are given as
// WarpFrequency() returns them. Unset, it passes its input unchanged.
class Filter {
 public:
  void SetHighPass(float warped_cutoff) {
    SetCutoff(warped_cutoff);
    SetMix(1, -kDamping, -1);
  }
  void SetLowPass(float warped_cutoff) {
    SetCutoff(warped_cutoff);
    SetMix(0, 0, 1);
  }

  // The shelves turn at the warped frequency, halfway in dB.
  void SetLowShelf(float warped_cutoff, float gain_db) {
    const float amplitude = Amplitude(gain_db);
    SetCutoff(warped_cutoff / std::sqrt(amplitude));
    SetMix(1, kDamping * (amplitude - 1), amplitude * amplitude - 1);
  }
  void SetHighShelf(float warped_cutoff, float gain_db) {
    SetHighShelfByAmplitude(warped_cutoff, Amplitude(gain_db));
  }
  // The same shelf with its gain as A = 10^(dB / 40). 1 / A undoes A exactly,
  // which the rounding of a negated dB value would not.
  void SetHighShelfByAmplitude(float warped_cutoff, float amplitude) {
    SetCutoff(warped_cutoff * std::sqrt(amplitude));
    SetMix(amplitude * amplitude, kDamping * (1 - amplitude) * amplitude,
           1 - amplitude * amplitude);
  }

  static float Amplitude(float gain_db) {
    return std::exp2(gain_db * 0.0830482f);  // log2(10) / 40
  }

  void Clear() { std::memset(state_, 0, sizeof state_); }

  // Sets the state a low-pass would have after a long stretch of `value`.
  void SettleAt(int channel, float value) {
    state_[channel][0] = 0;
    state_[channel][1] = value;
  }

  // Filters one sample of a channel.
  float Process(int channel, float input) {
    float* state = state_[channel];
    const float v3 = input - state[1];
    const float v1 = a1_ * state[0] + a2_ * v3;
    const float v2 = state[1] + a2_ * state[0] + a3_ * v3;
    state[0] = 2 * v1 - state[0];
    state[1] = 2 * v2 - state[1];
    return m0_ * input + m1_ * v1 + m2_ * v2;
  }

 private:
  static constexpr float kDamping = 1.41421356f;  // 1 / Q

  void SetCutoff(float g) {
    a1_ = 1 / (1 + g * (g + kDamping));
    a2_ = g * a1_;
    a3_ = g * a2_;
  }

  void SetMix(float input, float band, float low) {
    m0_ = input;
    m1_ = band;
    m2_ = low;
  }

  float a1_ = 1, a2_ = 0, a3_ = 0;
  float m0_ = 1, m1_ = 0, m2_ = 0;
  float state_[2][2] = {};  // the two integrators of each channel
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_FILTER_H_
