// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_CHORUS_H_
#define MULTIVOICER_DSP_CHORUS_H_

#include <cstdint>

#include "dsp/filter.h"
#include "dsp/inlining.h"

namespace multivoicer {

// A stereo ensemble chorus for the end of a strip:
//   out = x - (1 - d) h + g (sum of three echoes of h)
// where h (`high` in the code) is x above 120 Hz. With amount a, g = -0.41 a /
// sqrt(3), and d^2 + (0.41 a)^2 = 1 keeps the loudness.
//
// The echoes swing 1.8 ms around 8.85, 12.85 and 17.45 ms at 0.2 Hz, a third of
// a turn apart, the right side opposite to the left. So their detunings add up
// to nothing, and a tone bends by at most 9.4 cents in the mix. The spacing and
// the sign of g were searched for: no held note from 80 to 1000 Hz changes by 1
// dB.
//
// At amount 0 it costs one addition. Turned up, it fills for 20 ms and then
// fades in. Too big for the stack: 128 KB.
class Chorus {
 public:
  // Sets the sample rate in Hz and empties the chorus, at amount 0.
  void Prepare(float sample_rate);

  // Empties the chorus at once and sets amount 0.
  void Clear();
  // Does the same for a jump in the song, but lets what the chorus was doing
  // fade out over 5 ms.
  void Jump();

  // Sets the amount to glide to, 0 to 1.
  void SetAmount(float amount);

  // Counts a sample that is not heard, since the strip is off.
  void Skip();

  // Replaces the input frame with the output frame, including the tail of a
  // jump.
  void Process(float& left, float& right);

 private:
  static constexpr int kMaxRingFrames = 1 << 14;  // 50 ms up to 192 kHz
  static constexpr int kEchoes = 6;  // three left, then three right
  // Samples between points of the glide and movement, linear in between.
  static constexpr int kSamplesPerUpdate = 32;

  // The state of the echoes at a jump, which fade out after it.
  struct Tail {
    double echo_delay[kEchoes];
    double echo_delay_step[kEchoes];
    float echo_gain;
    float dry_cut;
    Filter high_pass;
    float left, right;
  };

  // Runs the chorus itself, without the tail of a jump.
  void ProcessCurrent(float& left, float& right);
  // Begins to fill the ring; the echoes sound once it is full enough.
  void StartFilling();
  // Moves the amount and the echoes on by kSamplesPerUpdate samples.
  void UpdateEchoes();
  // Writes where the echoes are, in samples back, `samples_since_start` after
  // the start.
  void PlaceEchoes(uint32_t samples_since_start, double* delays) const;
  // Adds what the chorus did to the sound before a jump. Takes values and is
  // not inlined, so that -ffast-math sums in the same order with or without a
  // jump.
  MULTIVOICER_NOINLINE void ProcessTail(float left, float right);
  // Returns the sound `delay` samples ago by four-point Lagrange interpolation:
  // 5 kHz within 0.05 dB at 44.1 kHz. Six points would cost too much.
  float Read(double delay, int channel) const;

  float sample_rate_ = 48000;
  uint32_t ring_mask_ = 0;

  // Samples since Clear() or Jump(), and before that. Both place the ring.
  uint32_t samples_since_start_ = 0;
  uint32_t samples_before_start_ = 0;
  // `samples_since_start_` when the ring began to fill, and how long it fills
  // before the echoes sound.
  uint32_t filling_since_ = 0;
  int fill_samples_ = 0;
  uint32_t phase_per_sample_ = 0;  // of the movement, 2^32 to a turn

  bool running_ = false;
  bool sounding_ = false;

  float wanted_amount_ = 0;
  float first_stage_amount_ = 0;  // the amount glides through two stages
  float amount_ = 0;
  float glide_coefficient_ = 0;  // per step
  // The echo gain g and the part 1 - d taken from h, gliding between steps.
  float echo_gain_ = 0, echo_gain_step_ = 0, next_echo_gain_ = 0;
  float dry_cut_ = 0, dry_cut_step_ = 0, next_dry_cut_ = 0;

  // The three delays about which the echoes swing.
  double center_delay_[3] = {};
  double echo_delay_[kEchoes] = {};
  double echo_delay_step_[kEchoes] = {};
  double next_echo_delay_[kEchoes] = {};

  Filter high_pass_;  // makes `high`
  // The high-passed input per channel, its first three samples repeated so that
  // Read() never wraps.
  float ring_[2][kMaxRingFrames + 3];

  Tail tail_;

  int tail_left_ = 0;    // samples of the tail still to come
  int tail_length_ = 1;  // 5 ms in samples
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_CHORUS_H_
