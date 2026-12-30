// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_DRIVE_H_
#define MULTIVOICER_DSP_DRIVE_H_

#include "dsp/filter.h"

namespace multivoicer {

//   Tape  f(u) = u / sqrt(1 + u^2), behind a +9 dB treble shelf at 3 kHz and in
//         front of its inverse, so that the highs saturate first.
//   Tube  f(u + b) - f(b) with b = 0.6: lopsided, hence even harmonics. A 12 Hz
//         high-pass removes the offset they bring.
//   Clip  u limited to -1 .. 1.
enum class DriveModel { kTape = 0, kTube = 1, kClip = 2 };

// Saturation in three models that no amount of drive turns into one another.
//
// Anti-aliased by the antiderivative method at twice the sample rate (Parker,
// Zavalishin and Le Bivic, DAFx-16): the output is the mean of the curve
// between two samples, (F(u) - F(u')) / (u - u') with F' = f. For tape and tube
// F(u) = sqrt(1 + u^2), so this is (u + u') / (F(u) + F(u')). Half-band allpass
// pairs double and halve the rate.
class Drive {
 public:
  // Sets the sample rate in Hz.
  void Prepare(float sample_rate);

  // Sets the model and the drive, 0 to 100 percent: a range of 36 dB, ending at
  // +36 dB for tape, +26 for tube and +40 for clip. A voice at -20 dBFS comes
  // out as loud as it went in.
  void Configure(DriveModel model, float drive_percent);

  // Drives the first `channels` samples of a frame, mixed in by `weight`, 0 to
  // 1.
  void Process(int channels, float weight, float frame[2]);

  // Puts the curve at rest, for while the drive is out of use.
  void Rest();

 private:
  // Two allpass branches of two sections each.
  class HalfBand {
   public:
    // Each filters one sample through its branch.
    float BranchA(float x);
    float BranchB(float x);

   private:
    // Filters one sample through a section, whose last input and output are in
    // `state`.
    static float Allpass(float* state, float coefficient, float x);

    float state_[2][4] = {};
  };

  static constexpr float kBias = 0.6f;  // the tube's operating point

  // Returns x / sqrt(1 + x^2), the curve of tape and tube.
  static float Curve(float x);

  // Returns the mean of the curve from the sample before to this one, on
  // channel c.
  float Shape(int c, float x);

  DriveModel model_ = DriveModel::kTape;
  float sample_rate_ = 48000;
  float input_gain_ = 1, output_gain_ = 1;

  float previous_[2] = {};               // the sample before, biased
  float previous_integral_[2] = {1, 1};  // and F of it
  float offset_[2] = {};                 // of the tube, to be removed
  float offset_coefficient_ = 0;

  HalfBand upsamplers_[2], downsamplers_[2];
  Filter emphasis_, deemphasis_;  // the tape's treble shelf and its inverse
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_DRIVE_H_
