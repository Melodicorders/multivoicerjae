// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/drive.h"

#include <algorithm>
#include <cmath>

#include "dsp/decibels.h"
#include "dsp/filter.h"

namespace multivoicer {

namespace {

constexpr float kEmphasisDb = 9;
constexpr float kEmphasisHz = 3000;
constexpr float kOffsetHz = 12;
// Per model: the start of the drive's range, and the loudness made up at full
// drive, both in dB and measured on a voice.
constexpr float kStartDb[3] = {0, -10, 4};
constexpr float kMakeUpDb[3] = {-4.5f, -0.5f, -6.3f};

}  // namespace

void Drive::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  offset_coefficient_ =
      1 - std::exp(-2 * static_cast<float>(M_PI) * kOffsetHz / sample_rate);

  const float warped = WarpFrequency(kEmphasisHz, sample_rate);
  const float emphasis = Filter::Amplitude(kEmphasisDb);
  emphasis_.SetHighShelfByAmplitude(warped, emphasis);
  deemphasis_.SetHighShelfByAmplitude(warped, 1 / emphasis);
}

void Drive::Configure(DriveModel model, float drive_percent) {
  model_ = model;
  const int index = static_cast<int>(model);

  input_gain_ = DbToGain(drive_percent * 0.36f + kStartDb[index]);

  // The level a voice reaches the curve at is -20 dBFS times the gain.
  const float reference_level = 0.1f;
  const float driven_level = input_gain_ * reference_level;
  if (model == DriveModel::kClip) {
    output_gain_ = reference_level / std::min(driven_level, 1.f);
  } else if (model == DriveModel::kTube) {
    output_gain_ =
        reference_level /
        (0.5f * (Curve(driven_level + kBias) - Curve(kBias - driven_level)));
  } else {
    output_gain_ = reference_level *
                   std::sqrt(1 + driven_level * driven_level) / driven_level;
  }
  output_gain_ *=
      DbToGain(kMakeUpDb[index] * drive_percent * drive_percent * 1e-4f);
}

void Drive::Rest() {
  const float resting_bias = model_ == DriveModel::kTube ? kBias : 0;
  for (int c = 0; c < 2; c++) {
    previous_[c] = resting_bias;
    previous_integral_[c] = model_ == DriveModel::kClip
                                ? 0
                                : std::sqrt(1 + resting_bias * resting_bias);
    offset_[c] = 0;
  }

  emphasis_.Clear();
  deemphasis_.Clear();
}

float Drive::HalfBand::BranchA(float x) {
  return Allpass(state_[1], 0.6632020224193995f,
                 Allpass(state_[0], 0.12073211751675449f, x));
}

float Drive::HalfBand::BranchB(float x) {
  return Allpass(state_[1] + 2, 0.890786832653497f,
                 Allpass(state_[0] + 2, 0.3903621872345006f, x));
}

float Drive::HalfBand::Allpass(float* state, float coefficient, float x) {
  const float output = state[0] + coefficient * (x - state[1]);
  state[0] = x;
  state[1] = output;
  return output;
}

void Drive::Process(int channels, float weight, float frame[2]) {
  for (int c = 0; c < channels; c++) {
    const bool tape = model_ == DriveModel::kTape;
    const float input =
        (tape ? emphasis_.Process(c, frame[c]) : frame[c]) * input_gain_;

    // The order matters: the curve remembers the sample before.
    const float first_half_sample =
        downsamplers_[c].BranchB(Shape(c, upsamplers_[c].BranchA(input)));
    const float second_half_sample =
        downsamplers_[c].BranchA(Shape(c, upsamplers_[c].BranchB(input)));
    float out = 0.5f * (first_half_sample + second_half_sample) * output_gain_;

    if (tape) {
      out = deemphasis_.Process(c, out);
    } else if (model_ == DriveModel::kTube) {
      offset_[c] += offset_coefficient_ * (out - offset_[c]);
      out -= offset_[c];
    }

    frame[c] += weight * (out - frame[c]);
  }
}

float Drive::Curve(float x) { return x / std::sqrt(1 + x * x); }

float Drive::Shape(int c, float x) {
  if (model_ == DriveModel::kClip) {
    const float integral =
        std::fabs(x) < 1 ? 0.5f * x * x : std::fabs(x) - 0.5f;
    const float difference = x - previous_[c];
    const float out = std::fabs(difference) > 1e-3f
                          ? (integral - previous_integral_[c]) / difference
                          : std::clamp(0.5f * (x + previous_[c]), -1.f, 1.f);
    previous_[c] = x;
    previous_integral_[c] = integral;
    return out;
  }

  const bool tube = model_ == DriveModel::kTube;
  const float u = tube ? x + kBias : x;
  const float integral = std::sqrt(1 + u * u);
  const float out = (u + previous_[c]) / (integral + previous_integral_[c]);
  previous_[c] = u;
  previous_integral_[c] = integral;
  return tube ? out - Curve(kBias) : out;
}

}  // namespace multivoicer
