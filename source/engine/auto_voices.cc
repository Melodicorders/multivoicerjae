// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/auto_voices.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/copy_leveler.h"
#include "engine/pitch_corrector.h"
#include "engine/random.h"
#include "engine/voice.h"
#include "music/interval.h"
#include "music/just_intonation.h"

namespace multivoicer {
namespace {

constexpr int kUpdateInterval = PitchCorrector::kUpdateInterval;

// -ffast-math reorders a sum whenever the code around it changes, and with it
// the last bits of a pitch. A sum that passes through here stays in order.
float InOrder(float sum) {
  volatile float kept = sum;
  return kept;
}

// Returns the gain of each of `copies` that makes them as loud as one.
float GainForCopies(int copies) {
  static constexpr float kGains[4] = {1, 1, 0.70710678f, 0.57735027f};
  return kGains[copies];
}

float HzOf(float pitch) { return 440 * std::exp2((pitch - 69) / 12); }

}  // namespace

void AutoVoices::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  interval_step_ = 1 - std::exp(-kUpdateInterval / (0.02f * sample_rate));
  quantized_step_ = 1 - std::exp(-kUpdateInterval / (0.003f * sample_rate));
  for (Delay& delay : delays_) delay.Prepare(sample_rate);
  Reset();
}

void AutoVoices::Reset() {
  copies_random_ = Random(kCopiesSeed);
  for (int i = 0; i < kNumVoices; i++) {
    intervals_[i] = 0;
    pitches_[i] = 69;
    copy_gains_[i] = 1;
    levelers_[i].Prepare(sample_rate_);
    for (Seat& seat : seats_[i]) seat = Seat();
  }
  ClearDelays();
}

void AutoVoices::ClearDelays() {
  for (Delay& delay : delays_) delay.Clear();
}

void AutoVoices::Jump() {
  for (Delay& delay : delays_) delay.Jump();
}

void AutoVoices::Follow(const PitchCorrector& singer, bool is_voiced,
                        const Triad& triad, float reference, int64_t now) {
  UpdatePitches(singer, is_voiced, triad, reference);
  for (int i = 0; i < kNumVoices; i++) UpdateCopyGain(i);
  // All the voices before their copies: the order in which they draw random
  // numbers.
  for (int copy = 0; copy < kMaxCopies; copy++) {
    for (int i = 0; i < kNumVoices; i++) UpdateSeat(i, copy, now);
  }
}

int AutoVoices::FindNote(int index, const PitchCorrector& singer) const {
  // Quantized, it stands on the note the singer is moved to.
  const int from = settings_.is_quantized && settings_.is_singer_corrected
                       ? singer.note()
                       : singer.scale_note();
  const int semitones = settings_.voices[index].semitones;
  return settings_.is_diatonic
             ? NoteAtInterval(from, semitones, settings_.rules.scale_mask)
             : from + semitones;
}

void AutoVoices::UpdatePitches(const PitchCorrector& singer, bool is_voiced,
                               const Triad& triad, float reference) {
  for (int i = 0; i < kNumVoices; i++) {
    const int note = FindNote(i, singer);
    const bool starts = singer.was_silent() || !seats_[i][0].voice.is_on;
    if (is_voiced) {
      const float interval = static_cast<float>(note - singer.scale_note());
      intervals_[i] =
          starts ? interval
                 : intervals_[i] + interval_step_ * (interval - intervals_[i]);
    }

    // The note itself, with the singer's vibrato as deep as a chord's voice has
    // it. It glides there within 10 cents in 15 ms after a leap. The interval
    // follows, so that switching off starts from here.
    if (settings_.is_quantized) {
      const float target = InOrder(
          note + reference + SemitonesFromEqual(note, triad) +
          settings_.vibrato * 0.48f * std::tanh(singer.wobble() / 0.48f));
      pitches_[i] =
          starts ? target
                 : pitches_[i] + quantized_step_ * (target - pitches_[i]);
      intervals_[i] = pitches_[i] - singer.pitch();
    } else {
      pitches_[i] = singer.pitch() + intervals_[i];
    }

    // A voice in tune with the triad does not drift, as a key's does not.
    const bool is_just = settings_.is_quantized && IsInTriad(note, triad);
    for (Seat& seat : seats_[i]) seat.voice.is_just = is_just;
  }
}

void AutoVoices::UpdateCopyGain(int index) {
  // By how far each copy has come up or died away.
  float loudest = 0;
  float power = 0;
  for (const Seat& seat : seats_[index]) {
    if (!seat.voice.is_on) continue;
    loudest = std::max(loudest, seat.voice.envelope);
    power += seat.voice.envelope * seat.voice.envelope;
  }
  const float target = loudest > 1e-3f
                           ? std::sqrt(loudest * loudest / power)
                           : GainForCopies(settings_.voices[index].copies);
  float& gain = copy_gains_[index];
  gain = std::fabs(target - gain) < 1e-4f ? target
                                          : gain + 0.05f * (target - gain);
}

void AutoVoices::UpdateSeat(int index, int copy, int64_t now) {
  const AutoVoiceSettings& settings = settings_.voices[index];
  Seat& seat = seats_[index][copy];
  Voice& voice = seat.voice;

  seat.is_listed = settings.is_listed && copy < settings.copies;
  if (seat.is_listed && !seat.is_taken) TakeSeat(index, copy, now);
  voice.is_held = seat.is_listed && settings.is_lit;
  if (voice.is_held) {
    if (!voice.is_on) voice.pan = kNoPan;
    voice.is_on = true;
  }

  if (!seat.is_listed && !voice.is_on) return;
  voice.level += 0.05f * (settings.gain * copy_gains_[index] - voice.level);
  if (copy < settings.copies) voice.auto_pan = PanOf(index, copy);
}

void AutoVoices::TakeSeat(int index, int copy, int64_t now) {
  Seat& seat = seats_[index][copy];
  seat.is_taken = true;
  seat.lit_envelope = 0;

  Voice& voice = seat.voice;
  voice = MakeVoice(60, copy, settings_.voices[index].copies, 60, now,
                    sample_rate_, RandomOf(copy));
  voice.is_auto = true;
  if (copy == 0) return;
  voice.delay_seconds = copy == 1 ? 0.012f : 0.021f;
  // Each copy starts a part of a period after the first, the two sides the same
  // distance from the middle, so that none of three leans on another.
  voice.next_grain =
      std::max(seats_[index][0].voice.next_grain, static_cast<double>(now)) +
      (copy == 1 ? 0.19 : 0.81) * sample_rate_ / HzOf(pitches_[index]);
}

float AutoVoices::PanOf(int index, int copy) const {
  static constexpr float kOffsets[4][kMaxCopies] = {
      {0, 0, 0}, {0, 0, 0}, {-0.35f, 0.35f, 0}, {0, 0.35f, -0.35f}};
  const AutoVoiceSettings& settings = settings_.voices[index];
  if (settings.copies == 1) return settings.pan * settings_.pan_range;
  return std::clamp(
      (settings.pan + kOffsets[settings.copies][copy]) * settings_.pan_range,
      -1.f, 1.f);
}

void AutoVoices::Process(int64_t now, float& left, float& right) {
  for (int i = 0; i < kNumVoices; i++) {
    float sum[2] = {0, 0};
    float powers[2] = {0, 0};
    int num_playing = 0;
    for (int copy = 0; copy < kMaxCopies; copy++) {
      ProcessSeat(i, copy, now);
      Voice& voice = seats_[i][copy].voice;
      if (!voice.is_on) continue;
      num_playing++;
      const float sample =
          voice.grains.Play(now, *source_.history, *source_.window) *
          voice.envelope * voice.level * 1.2f;
      for (int side = 0; side < 2; side++) {
        const float gain = voice.pan_gains[side];
        sum[side] += sample * gain;
        powers[side] += sample * gain * (sample * gain);
      }
    }

    if (num_playing > 1 || settings_.voices[i].copies > 1 ||
        !levelers_[i].IsNeutral()) {
      levelers_[i].Process(powers[0], powers[1], num_playing > 1, now, sum[0],
                           sum[1]);
    }

    PassThroughDelay(i, num_playing > 0, now, sum);
    left += sum[0];
    right += sum[1];
  }
}

void AutoVoices::PassThroughDelay(int index, bool is_playing, int64_t now,
                                  float (&frame)[2]) {
  Delay& delay = delays_[index];
  // A voice that has gone off is followed until its tail is over.
  if (!is_playing && !delay.IsRinging()) {
    delay.Clear();
    return;
  }
  if (now % kUpdateInterval == 0 || delay.IsAtStart()) {
    delay.SetDelay(static_cast<int>(
        std::lround(settings_.voices[index].delay_ms * 0.001f * sample_rate_)));
  }
  delay.Process(frame[0], frame[1]);
}

void AutoVoices::ProcessSeat(int index, int copy, int64_t now) {
  Seat& seat = seats_[index][copy];
  Voice& voice = seat.voice;
  if (seat.is_taken) {
    if (!voice.is_on && now % kDriftInterval == 0) RandomOf(copy).Next();
    seat.lit_envelope +=
        (seat.is_listed ? settings_.attack : settings_.release) *
        ((seat.is_listed ? 1.f : 0.f) - seat.lit_envelope);
    if (!seat.is_listed && seat.lit_envelope < 1e-4f) seat.is_taken = false;
  }
  if (!voice.is_on) return;

  if (now % kUpdateInterval == 0 || voice.pan == kNoPan) {
    source_.group->UpdateVoice(settings_.rules, now, voice);
  }
  if (now >= voice.next_grain) AddGrain(index, now, voice);
  if (now % kDriftInterval == 0) {
    UpdateDrift(sample_rate_, RandomOf(copy), voice);
  }
  UpdateEnvelope(settings_.attack, settings_.release, voice);
}

void AutoVoices::AddGrain(int index, int64_t now, Voice& voice) {
  const float pitch = pitches_[index];
  const float drifted = InOrder(pitch + voice.drift * (1 - voice.just_share) *
                                            settings_.drift_cents * 0.01f);
  const GrainTone tone = {
      std::log2(440.f) + (drifted - 69) / 12,
      std::exp2((pitch - 57) * settings_.formant_tracking / 12 +
                settings_.formant_semitones / 12 + voice.formant_offset)};
  AddSungGrain(tone, *source_.periods, false, now, sample_rate_, voice);
}

}  // namespace multivoicer
