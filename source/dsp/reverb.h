// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_REVERB_H_
#define MULTIVOICER_DSP_REVERB_H_

#include <cstdint>

#include "dsp/filter.h"

namespace multivoicer {

// A stereo room. Process() returns the wet sound only.
//
// Signal path: 120 Hz low cut, a low-pass set by tone, 14 ms of pre-delay, six
// allpass diffusers a side, then eight delay lines with an allpass each, fed
// back through an 8x8 Hadamard matrix (Schroeder, JAES 10(3), 1962; Jot and
// Chaigne, AES 90th Convention, 1991). The matrix and the allpasses keep all
// energy; one shelf on each of the 28 delays makes the sound fall by 60 dB in
// the decay time at 1 kHz, faster above.
//
// Once IsRinging() is false the caller may stop calling Process(), but must
// then Clear() before going on. The input must be finite. Too big for the
// stack: 1.8 MB.
class Reverb {
 public:
  // Sets the sample rate in Hz, and claims the memory off the audio thread.
  void Prepare(float sample_rate);

  // Empties the room and returns to decay 2 s, tone 0.5.
  void Clear();

  // Sets the decay time, 0.3 to 6 s, and the tone, 0 (dark) to 1 (bright).
  // Glides there in about 0.2 s; before any sound it holds at once.
  void SetShape(float decay_seconds, float tone);

  // Takes one frame in and gives the wet frame that comes out.
  void Process(float in_left, float in_right, float& out_left,
               float& out_right);

  // Returns whether anything above -120 dBFS can still come.
  bool IsRinging() const { return frame_index_ < silent_from_; }

  // Returns the samples from the end of the input until the sound has fallen by
  // 60 dB for good, at the settings asked for.
  int TailSamples() const;

 private:
  static constexpr int kLines = 8;
  static constexpr int kDiffusersPerSide = 6;
  // Delays in all: the lines, their allpasses, the diffusers left and right.
  static constexpr int kDelays = 2 * kLines + 2 * kDiffusersPerSide;
  // Frames of the rings. At 192 kHz the longest line is 154 ms, its allpass 74
  // and a diffuser 20; above that rate the room shrinks, but not its decay.
  static constexpr int kLineFrames = 1 << 15;
  static constexpr int kAllpassFrames = 1 << 14;
  static constexpr int kDiffuserFrames = 1 << 12;  // also of the pre-delay
  static constexpr float kAllpassGain = 0.53f;
  static constexpr float kDiffuserGain = 0.7f;
  static constexpr float kEarlyGain = 0.47f;  // diffusers heard directly
  static constexpr float kSilence = 5e-7f;
  static constexpr float kHadamardScale = 0.35355339f;  // 1 / sqrt(8)
  static constexpr int kGlideStep = 16;  // samples between glide steps

  // Where each kind of coefficient starts: per delay the gain below and above
  // the shelf and the shelf's pole, then gain and low-pass at the way in.
  enum {
    kLowGain = 0,
    kHighGain = kDelays,
    kPole = 2 * kDelays,
    kInputGain = 3 * kDelays,
    kInputPole,
    kCoefficients = 3 * kDelays + 4
  };

  // Low-cuts and low-passes the input, and gives what leaves the pre-delay.
  void FilterInput(float left, float right, float early[2]);

  // Returns a delay's output.
  template <int kFrames, int kWidth>
  float Read(const float (&ring)[kFrames][kWidth], int delay, int column) const;
  void ReadDelays(float taps[kDelays]) const;

  // Applies the shelf of each delay.
  void Damp(float taps[kDelays]);

  // Runs `early` through the diffusers, whose delayed values are in `taps`.
  void Diffuse(const float* taps, float early[2]);

  // Runs the output of each line through its allpass.
  void LoopAllpasses(const float taps[kDelays], float out[kLines]);

  // Mixes the stereo wet output.
  static void TapOutput(const float early[2], const float values[kLines],
                        float& left, float& right);

  // Mixes the lines into one another.
  static void Hadamard(float values[kLines]);

  // Feeds the lines with their mix and the input, and returns the peak written.
  float WriteLines(const float line_outputs[kLines], const float early[2]);

  // Empties the room but keeps the settings asked for, which hold at once.
  void Restart();
  // Moves the settings one step, and works out the coefficients to reach by the
  // next.
  void Glide();
  // Writes the kCoefficients coefficients of a setting to `out`.
  void ComputeCoefficients(const float setting[2], float* out) const;
  // Returns the longest way from the input to the lines.
  int SamplesBeforeLines() const;

  float lines_[kLineFrames][kLines];
  float allpasses_[kAllpassFrames][kLines];
  float diffusers_[kDiffuserFrames][2 * kDiffusersPerSide];
  float pre_delay_[kDiffuserFrames][2];

  uint64_t frame_index_;  // frames since Clear(), and the next one's index
  uint64_t silent_from_;  // silent from there on

  int length_[kDelays];  // of each delay, in samples
  int pre_delay_samples_;
  int longest_path_;  // the longest way through

  float coefficients_[kCoefficients];
  float next_coefficients_[kCoefficients];
  float coefficient_step_[kCoefficients];

  float shelf_state_[kDelays];
  float input_state_[2];

  // log2 of the decay time, and tone. Two glide stages, so no corners.
  float wanted_setting_[2], first_stage_setting_[2], current_setting_[2];

  float sample_rate_;
  float glide_coefficient_;
  bool moving_;

  Filter high_pass_;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_REVERB_H_
