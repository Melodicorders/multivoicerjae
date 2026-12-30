// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/reverb.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "dsp/filter.h"

namespace multivoicer {

namespace {

// The delays in ms: 8 lines, 8 allpasses, 6 diffusers left, 6 right. These
// lengths and the gains in reverb.h come from a search over 2500 rooms for an
// even late tail, an echo density of 0.9 within 100 ms and equal loudness left
// and right. In samples they are primes.
constexpr float kDelayLengthsMs[] = {
    81.83f, 108.32f, 139.99f, 126.52f, 88.46f, 154.17f, 101.15f,
    75.71f, 33.43f,  63.16f,  72.01f,  38.98f, 51.63f,  74.17f,
    28.01f, 46.16f,  3.15f,   4.52f,   8.11f,  9.86f,   15.66f,
    20.11f, 4.07f,   4.69f,   7.29f,   8.59f,  16.92f,  19.9f};
constexpr float kPreDelayMs = 14;
constexpr float kLowCutHz = 120;
constexpr float kShortestDecay = 0.3f, kLongestDecay = 6;  // seconds
constexpr float kGlideSeconds = 0.03f;                     // of each stage
constexpr float kDenormalGuard = 1e-20f;

// How fast the highs fall. The shelf turns at kShelfHz and the decay time holds
// at kReferenceHz. Far above the shelf more is lost: on top of the plain loss
// in dB, that loss times a ratio, which is kDarkLossRatio at tone 0 and halves
// kLossHalvings times on the way to tone 1.
constexpr float kShelfHz = 7000;
constexpr float kReferenceHz = 1000;
constexpr float kDarkLossRatio = 6;
constexpr float kLossHalvings = 4;
constexpr float kDeepestShelfOctaves = 4.5f;  // of gain: 27 dB

// The way in: a low-pass that opens with the tone, and a gain that evens out
// loudness over decay, 2.45 / sqrt(decay - 0.06 s).
constexpr float kDarkInputHz = 2800;
constexpr float kInputOctaves = 2.6f;
constexpr float kInputGainScale = 2.45f;
constexpr float kInputGainOffset = 0.06f;  // seconds

constexpr float kLog2Of60Db = -9.9657843f;  // log2(1/1000)
constexpr float kLog2Of75Db = 12.45723f;    // log2(5623)

// Returns the first prime not below x rounded to a whole number.
int NextPrime(float x) {
  for (int candidate = std::max(2, static_cast<int>(std::lround(x)));;
       candidate++) {
    int divisor = 2;
    while (divisor * divisor <= candidate && candidate % divisor) divisor++;
    if (divisor * divisor > candidate) return candidate;
  }
}

}  // namespace

void Reverb::Prepare(float sample_rate) {
  static_assert(sizeof kDelayLengthsMs / sizeof *kDelayLengthsMs == kDelays,
                "one per delay");
  std::memset(lines_, 0, sizeof lines_);
  std::memset(allpasses_, 0, sizeof allpasses_);
  std::memset(diffusers_, 0, sizeof diffusers_);
  std::memset(pre_delay_, 0, sizeof pre_delay_);

  sample_rate_ = sample_rate;
  const float samples_per_ms = std::min(sample_rate, 192000.f) * 0.001f;
  for (int i = 0; i < kDelays; i++) {
    length_[i] = NextPrime(kDelayLengthsMs[i] * samples_per_ms);
  }
  pre_delay_samples_ =
      static_cast<int>(std::lround(kPreDelayMs * samples_per_ms));

  longest_path_ = 0;
  for (int i = 0; i < kLines; i++) {
    longest_path_ = std::max(longest_path_, length_[i] + length_[kLines + i]);
  }
  longest_path_ += SamplesBeforeLines();

  glide_coefficient_ =
      1 - std::exp(-kGlideStep / (kGlideSeconds * sample_rate_));
  high_pass_ = Filter();
  high_pass_.SetHighPass(WarpFrequency(kLowCutHz, sample_rate_));

  Clear();
}

void Reverb::FilterInput(float left, float right, float early[2]) {
  const float in[2] = {left, right};
  for (int c = 0; c < 2; c++) {
    // The guard keeps every filter and ring above the denormal numbers
    const float filtered = high_pass_.Process(
        c, in[c] * coefficients_[kInputGain] + kDenormalGuard);
    const float step = (filtered - input_state_[c]) * coefficients_[kInputPole];
    const float low = input_state_[c] + step;
    input_state_[c] = low + step;
    pre_delay_[frame_index_ & (kDiffuserFrames - 1)][c] = low;
    early[c] = frame_index_ >= static_cast<uint64_t>(pre_delay_samples_)
                   ? pre_delay_[(frame_index_ - pre_delay_samples_) &
                                (kDiffuserFrames - 1)][c]
                   : 0;
  }
}

// Silence where nothing was written yet.
template <int kFrames, int kWidth>
float Reverb::Read(const float (&ring)[kFrames][kWidth], int delay,
                   int column) const {
  const uint64_t length = length_[delay];
  return frame_index_ >= length
             ? ring[(frame_index_ - length) & (kFrames - 1)][column]
             : 0.f;
}

void Reverb::ReadDelays(float taps[kDelays]) const {
  for (int i = 0; i < kLines; i++) taps[i] = Read(lines_, i, i);
  for (int i = 0; i < kLines; i++) {
    taps[kLines + i] = Read(allpasses_, kLines + i, i);
  }
  for (int i = 0; i < 2 * kDiffusersPerSide; i++) {
    taps[2 * kLines + i] = Read(diffusers_, 2 * kLines + i, i);
  }
}

// One first-order shelf per delay: this is what makes the sound fall.
void Reverb::Damp(float taps[kDelays]) {
  for (int i = 0; i < kDelays; i++) {
    const float step = (taps[i] - shelf_state_[i]) * coefficients_[kPole + i];
    const float low = shelf_state_[i] + step;
    shelf_state_[i] = low + step;
    taps[i] =
        coefficients_[kHighGain + i] * taps[i] +
        (coefficients_[kLowGain + i] - coefficients_[kHighGain + i]) * low;
  }
}

void Reverb::Diffuse(const float* taps, float early[2]) {
  float* write = diffusers_[frame_index_ & (kDiffuserFrames - 1)];
  for (int i = 0; i < kDiffusersPerSide; i++) {
    for (int c = 0; c < 2; c++) {
      const float delayed = taps[i + kDiffusersPerSide * c];
      const float fed_back = early[c] - kDiffuserGain * delayed;
      write[i + kDiffusersPerSide * c] = fed_back;
      early[c] = delayed + kDiffuserGain * fed_back;
    }
  }
}

void Reverb::LoopAllpasses(const float taps[kDelays], float out[kLines]) {
  float* write = allpasses_[frame_index_ & (kAllpassFrames - 1)];
  for (int i = 0; i < kLines; i++) {
    const float fed_back = taps[i] - kAllpassGain * taps[kLines + i];
    write[i] = fed_back;
    out[i] = taps[kLines + i] + kAllpassGain * fed_back;
  }
}

// The signs of one side are at right angles to the other's.
void Reverb::TapOutput(const float early[2], const float values[kLines],
                       float& left, float& right) {
  left = kEarlyGain * early[0] +
         kHadamardScale * (values[0] - values[1] + values[2] + values[3] -
                           values[4] + values[5] + values[6] - values[7]);
  right = kEarlyGain * early[1] +
          kHadamardScale * (values[0] + values[1] - values[2] + values[3] +
                            values[4] + values[5] - values[6] - values[7]);
}

// Multiplies by the 8x8 Hadamard matrix H (Sylvester's), in three rounds of
// butterflies. H's rows are at right angles and H H' = 8 I, so H / sqrt(8)
// keeps the energy of any vector. The division is left to WriteLines().
void Reverb::Hadamard(float values[kLines]) {
  float sums[kLines];
  for (int round = 0; round < 3; round++) {
    for (int i = 0; i < kLines / 2; i++) {
      sums[2 * i] = values[i] + values[i + kLines / 2];
      sums[2 * i + 1] = values[i] - values[i + kLines / 2];
    }
    std::memcpy(values, sums, sizeof sums);
  }
}

float Reverb::WriteLines(const float line_outputs[kLines],
                         const float early[2]) {
  float* write = lines_[frame_index_ & (kLineFrames - 1)];
  float peak = 0;
  for (int i = 0; i < kLines; i++) {
    write[i] = kHadamardScale * line_outputs[i] +
               (i & 2 ? -0.5f : 0.5f) * early[i & 1];
    const float level = std::fabs(write[i]);
    peak = peak < level ? level : peak;
  }
  return peak;
}

void Reverb::Process(float in_left, float in_right, float& out_left,
                     float& out_right) {
  const float left_level = std::fabs(in_left);
  const float right_level = std::fabs(in_right);
  const bool has_input =
      (left_level < right_level ? right_level : left_level) > kSilence;
  if (!has_input && frame_index_ >= silent_from_) {
    if (frame_index_) Restart();
    out_left = out_right = 0;
    return;
  }

  if (moving_ && (frame_index_ & (kGlideStep - 1)) == 0) Glide();
  if (moving_) {
    for (int i = 0; i < kCoefficients; i++) {
      coefficients_[i] += coefficient_step_[i];
    }
  }

  float early[2];
  FilterInput(in_left, in_right, early);
  float taps[kDelays];
  ReadDelays(taps);
  Damp(taps);
  Diffuse(taps + 2 * kLines, early);
  float line_outputs[kLines];
  LoopAllpasses(taps, line_outputs);
  TapOutput(early, line_outputs, out_left, out_right);
  Hadamard(line_outputs);

  const float peak = WriteLines(line_outputs, early);

  frame_index_++;
  if (has_input || peak > kSilence) silent_from_ = frame_index_ + longest_path_;
}

int Reverb::SamplesBeforeLines() const {
  int left = 0, right = 0;
  for (int i = 0; i < kDiffusersPerSide; i++) {
    left += length_[2 * kLines + i];
    right += length_[2 * kLines + kDiffusersPerSide + i];
  }
  return pre_delay_samples_ + std::max(left, right);
}

void Reverb::Clear() {
  wanted_setting_[0] = 1;  // 2 s
  wanted_setting_[1] = 0.5f;
  Restart();
}

// The rings need no wiping: nothing older than frame_index_ is read.
void Reverb::Restart() {
  frame_index_ = silent_from_ = 0;
  high_pass_.Clear();
  std::memset(shelf_state_, 0, sizeof shelf_state_);
  input_state_[0] = input_state_[1] = 0;

  for (int i = 0; i < 2; i++) {
    first_stage_setting_[i] = current_setting_[i] = wanted_setting_[i];
  }
  ComputeCoefficients(current_setting_, coefficients_);
  moving_ = false;
}

void Reverb::SetShape(float decay_seconds, float tone) {
  const float decay =
      std::log2(std::clamp(decay_seconds, kShortestDecay, kLongestDecay));
  const float brightness = std::clamp(tone, 0.f, 1.f);

  if (decay == wanted_setting_[0] && brightness == wanted_setting_[1]) return;
  wanted_setting_[0] = decay;
  wanted_setting_[1] = brightness;

  if (frame_index_ == 0) {
    Restart();
  } else if (!moving_) {
    moving_ = true;
    std::memcpy(next_coefficients_, coefficients_, sizeof coefficients_);
    std::memset(coefficient_step_, 0, sizeof coefficient_step_);
  }
}

// Lows ring longest, so they decide. Reckons to 75 dB on average, since a
// single tone can stop in a dip between two modes and then rise 13 dB.
int Reverb::TailSamples() const {
  float wanted_coefficients[kCoefficients];
  ComputeCoefficients(wanted_setting_, wanted_coefficients);

  float loop_samples = 0;    // of all loops together
  float log2_loop_gain = 0;  // negated, so above 0
  for (int i = 0; i < 2 * kLines; i++) {
    loop_samples += length_[i];
    log2_loop_gain -= std::log2(wanted_coefficients[kLowGain + i]);
  }

  return SamplesBeforeLines() +
         static_cast<int>(
             std::ceil(kLog2Of75Db * loop_samples / log2_loop_gain));
}

void Reverb::ComputeCoefficients(const float setting[2], float* out) const {
  const float decay = std::exp2(setting[0]);
  const float gain_per_sample = kLog2Of60Db / (decay * sample_rate_);  // log2
  // How many times that is lost on top of it, far above the shelf.
  const float loss_ratio =
      kDarkLossRatio * std::exp2(-kLossHalvings * setting[1]);

  const float warped_shelf = WarpFrequency(kShelfHz, sample_rate_);
  const float warped_reference = WarpFrequency(kReferenceHz, sample_rate_);

  for (int i = 0; i < kDelays; i++) {
    const float extra_loss = gain_per_sample * length_[i] * loss_ratio;
    // Depth of the shelf in octaves of gain, never beyond the deepest.
    const float depth =
        extra_loss / (1 - extra_loss * (1 / kDeepestShelfOctaves));
    const float high_gain_ratio = std::exp2(depth);
    const float shelf_cutoff = warped_shelf * std::exp2(0.5f * depth);
    const float cutoff_ratio = warped_reference / shelf_cutoff;
    // The root puts the reference frequency where it belongs.
    out[kLowGain + i] = std::exp2(gain_per_sample * length_[i]) *
                        std::sqrt((1 + cutoff_ratio * cutoff_ratio) /
                                  (1 + high_gain_ratio * high_gain_ratio *
                                           cutoff_ratio * cutoff_ratio));
    out[kHighGain + i] = out[kLowGain + i] * high_gain_ratio;
    out[kPole + i] = shelf_cutoff / (1 + shelf_cutoff);
  }

  // Evens out loudness over decay at the input, so that what already rings does
  // not jump.
  out[kInputGain] = kInputGainScale / std::sqrt(decay - kInputGainOffset);

  const float input_cutoff = WarpFrequency(
      kDarkInputHz * std::exp2(kInputOctaves * setting[1]), sample_rate_);
  out[kInputPole] = input_cutoff / (1 + input_cutoff);
  for (int i = kInputPole + 1; i < kCoefficients; i++) out[i] = 0;
}

void Reverb::Glide() {
  std::memcpy(coefficients_, next_coefficients_, sizeof coefficients_);
  if (current_setting_[0] == wanted_setting_[0] &&
      current_setting_[1] == wanted_setting_[1]) {
    moving_ = false;
    return;
  }

  for (int i = 0; i < 2; i++) {
    const auto glide_towards = [this](float& value, float target) {
      value += glide_coefficient_ * (target - value);
      if (std::fabs(target - value) < 1e-4f) value = target;
    };
    glide_towards(first_stage_setting_[i], wanted_setting_[i]);
    glide_towards(current_setting_[i], first_stage_setting_[i]);
  }

  ComputeCoefficients(current_setting_, next_coefficients_);
  for (int i = 0; i < kCoefficients; i++) {
    coefficient_step_[i] =
        (next_coefficients_[i] - coefficients_[i]) * (1.0f / kGlideStep);
  }
}

}  // namespace multivoicer
