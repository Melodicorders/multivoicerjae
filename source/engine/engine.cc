// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/engine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

#include "dsp/effects_strip.h"
#include "engine/auto_voices.h"
#include "engine/engine_settings.h"
#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/pitch_corrector.h"
#include "engine/pressed_keys.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

constexpr int kUpdateInterval = PitchCorrector::kUpdateInterval;
constexpr int kTriadInterval = 64;

bool IsKey(int key) { return key >= 0 && key < PressedKeys::kNumKeys; }

int FindCopies(const EngineSettings::Chord& chord) {
  if (chord.pan.mode == PanMode::kChoir) return 3;
  return std::clamp(chord.copies, 1, 3);
}

// Returns the effects without those that belong to the microphone.
EffectsSettings WithoutDynamics(EffectsSettings effects) {
  effects.gate_db = -80;
  effects.de_ess_percent = 0;
  effects.threshold_db = 0;
  effects.trim = 1;
  return effects;
}

EffectsSettings FindChordEffects(const EngineSettings::Chord& chord) {
  EffectsSettings effects = WithoutDynamics(chord.effects);
  if (chord.wheel > 0.001f) {
    effects.low_pass_hz *=
        std::exp2(chord.wheel * std::log2(250 / effects.low_pass_hz));
  }
  return effects;
}

LayerSound FindChordSound(const EngineSettings& settings, float bend) {
  const EngineSettings::Chord& chord = settings.chord;
  const EngineSettings::Auto& autos = settings.autos;
  return {chord.gain,
          chord.drift_cents,
          chord.vibrato,
          chord.formant_semitones,
          bend,
          FindCopies(chord),
          chord.pan,
          FindChordEffects(chord),
          autos.gain,
          autos.formant_semitones,
          WithoutDynamics(autos.effects),
          chord.room_send,
          autos.room_send};
}

// Leaves everything below -3 dBFS as it is, and never reaches 1.
float Limit(float sample) {
  const float size = std::fabs(sample);
  if (size <= 0.7f) return sample;
  const float limited = 0.7f + 0.29f * std::tanh((size - 0.7f) / 0.29f);
  return sample < 0 ? -limited : limited;
}

}  // namespace

Engine::Engine(float sample_rate)
    : sample_rate_(std::clamp(sample_rate, 8000.f, 384000.f)),
      fader_step_(0.004f * (44100 / sample_rate_)),
      pitch_step_(0.002f * (44100 / sample_rate_)),
      chord_({&source_, &periods_, &pitch_, &history_, &window_, nullptr}),
      pad_({&source_, &periods_, &pitch_, &history_, &window_, nullptr},
           &chord_.group(), &keys_),
      autos_(
          {&source_.random, &periods_, &history_, &window_, &chord_.group()}) {
  autos_.Prepare(sample_rate_);
  room_.Prepare(sample_rate_);
  Reset();
}

void Engine::Reset() {
  now_ = 0;
  has_jumped_ = false;
  history_.Prepare(sample_rate_);
  pitch_.Prepare(sample_rate_, history_.coarse_step());
  periods_.Prepare(sample_rate_);
  source_ = VoiceGroupSource();
  keys_.LiftAll();

  chord_.Prepare(sample_rate_, settings_.chord.pan);
  copies_ = FindCopies(settings_.chord);
  is_choir_ = settings_.chord.pan.mode == PanMode::kChoir;
  // The pad starts with the sound of a new engine, whatever is set, or a second
  // export would differ from the first at its first catch.
  pad_.Prepare(sample_rate_, settings_.chord.pan,
               FindChordSound(EngineSettings(), 0));
  pad_gain_ = 1;
  pad_effects_.Prepare(sample_rate_);
  pad_room_effects_.Prepare(sample_rate_);
  autos_.Reset();

  microphone_effects_.Prepare(sample_rate_, 1);
  corrector_.Prepare(sample_rate_);
  singer_triad_ = {-1, Third::kMajor};
  singer_voice_ = {};
  singer_voice_mix_ = 0;
  singer_gain_ = 0;
  bend_ = bend_target_ = 0;
  reference_ = 0;

  room_.Reset();
  std::fill(std::begin(sends_), std::end(sends_), 0.f);
  caught_send_ = caught_auto_send_ = 0;
  std::fill(std::begin(peaks_), std::end(peaks_), 0.f);
}

void Engine::Restart() {
  autos_.ClearDelays();
  room_.Cut();
  chord_.group().tuner().ForgetTriad();
  chord_.group().tuner().CancelJudgement();
  singer_triad_.root = -1;
  for (Voice& voice : chord_.group()) voice.is_on = false;
  keys_.LiftAll();
  history_.Clear();
  pitch_.Clear();
  periods_.Clear(now_);
  pad_.Restart();
}

void Engine::Jump() {
  autos_.Jump();
  pad_effects_.Jump();
  pad_room_effects_.Jump();
  chord_.Jump();
  pad_.layer().Jump();
  room_.Cut();
  has_jumped_ = true;
  keys_.ForgetRepeats();
}

PlayingRules Engine::Rules() const {
  return {settings_.chord.slide_ms, settings_.chord.max_slide,
          settings_.scale_mask, is_just_};
}

LayerSound Engine::ChordSound() const {
  return FindChordSound(settings_, bend_ + reference_);
}

LayerSound Engine::PadSound() const {
  LayerSound sound = pad_.sound();
  sound.formant_semitones += settings_.pad.formant_semitones;
  sound.auto_formant_semitones += settings_.pad.formant_semitones;
  return sound;
}

AutoSettings Engine::FindAutoSettings(float attack, float release) const {
  const EngineSettings::Auto& autos = settings_.autos;
  AutoSettings result = {};
  for (int i = 0; i < AutoSettings::kNumVoices; i++) {
    AutoVoiceSettings& voice = result.voices[i];
    voice = autos.voices[i];
    voice.is_listed = voice.is_listed && autos.is_on;
    voice.delay_ms *= autos.delay_range;
    voice.copies = std::clamp(voice.copies, 1, 3);
  }
  result.pan_range = autos.pan_range;
  result.is_quantized = autos.is_quantized;
  result.is_singer_corrected = settings_.singer.is_corrected;
  result.is_diatonic = autos.is_diatonic;
  result.vibrato = settings_.chord.vibrato;
  result.attack = attack;
  result.release = release;
  result.drift_cents = settings_.chord.drift_cents;
  result.formant_tracking = settings_.formant_tracking;
  result.formant_semitones = autos.formant_semitones;
  result.rules = Rules();
  return result;
}

CorrectionSettings Engine::FindCorrectionSettings() const {
  const EngineSettings::Singer& singer = settings_.singer;
  const int keys = singer.follows_keys ? keys_.FindPitchClasses() : 0;
  return {singer.is_corrected,  keys != 0 ? keys : settings_.scale_mask,
          settings_.scale_mask, singer.speed_ms,
          singer.amount,        singer.vibrato,
          singer.hold};
}

float Engine::EnvelopeStep(float milliseconds) const {
  if (milliseconds <= 0) return 1;
  return 1 - std::exp(-1 / (milliseconds * 0.001f * sample_rate_));
}

void Engine::UpdatePadSettings() {
  pad_.Set({settings_.pad.length_ms, settings_.pad.motion, settings_.pad.width,
            Rules()});
}

void Engine::SetSustain(bool is_on) {
  UpdatePadSettings();
  pad_.SetSustain(is_on, ChordSound());
}

void Engine::SetPadFollowsKeys(bool follows_keys) {
  UpdatePadSettings();
  pad_.SetFollowsKeys(follows_keys);
}

void Engine::LoadPad(const PadSnapshot& snapshot, bool is_open) {
  UpdatePadSettings();
  pad_.Load(snapshot, is_open);
}

void Engine::SetJustIntonation(bool is_just) {
  if (is_just == is_just_) return;
  is_just_ = is_just;
  for (Layer* layer : {&chord_, &pad_.layer()}) {
    if (layer != &chord_ && !pad_.follows_keys()) continue;
    if (is_just) {
      layer->group().tuner().ExpectNewChord();
      layer->group().Retune(Rules(), now_);
    } else {
      layer->group().ReleaseTuning(now_);
    }
  }
}

void Engine::NoteOn(int key, float velocity) {
  if (!IsKey(key)) return;
  keys_.Press(key, has_jumped_);
  const float level = 0.35f + 0.65f * velocity;
  chord_.group().Press(key, level, {FindCopies(settings_.chord)}, Rules(),
                       now_);
  UpdatePadSettings();
  pad_.Press(key, level);
}

void Engine::NoteOff(int key) {
  if (!IsKey(key) || !keys_.Lift(key)) return;
  chord_.group().Lift(key, Rules(), now_);
  UpdatePadSettings();
  pad_.Lift(key);
}

void Engine::AllNotesOff() {
  autos_.ClearDelays();
  chord_.group().tuner().ForgetTriad();
  for (Voice& voice : chord_.group()) voice.is_held = false;
  pad_.LiftAll();
  keys_.LiftAll();
}

bool Engine::HoldsKeysOf(const PadSnapshot& snapshot) const {
  bool is_stored[PressedKeys::kNumKeys] = {};
  for (int i = 0; i < snapshot.num_notes; i++) {
    const PadSnapshot::Note& note = snapshot.notes[i];
    if (!note.is_auto && IsKey(note.key)) is_stored[note.key] = true;
  }
  for (int key = 0; key < PressedKeys::kNumKeys; key++) {
    if (is_stored[key] != keys_.IsDown(key)) return false;
  }
  return true;
}

void Engine::UpdateCopies() {
  const int copies = FindCopies(settings_.chord);
  const bool is_choir = settings_.chord.pan.mode == PanMode::kChoir;
  if (copies == copies_ && is_choir == is_choir_) return;
  copies_ = copies;
  is_choir_ = is_choir;

  VoiceGroup& group = chord_.group();
  for (int key = 0; key < PressedKeys::kNumKeys; key++) {
    if (!keys_.IsDown(key)) continue;
    float level = 0;
    for (Voice& voice : group) {
      if (!voice.is_on || !voice.is_held || voice.key != key) continue;
      level = voice.level;
      voice.is_held = false;
      voice.release_speed = 3;
    }
    if (level > 0) {
      group.StartNote(key, static_cast<float>(key), level, {copies}, now_);
    }
  }
  group.Balance(now_);
  group.tuner().ExpectNewChord();
  group.Retune(Rules(), now_);
}

void Engine::StartBlock() {
  has_jumped_ = false;
  room_.SetShape(settings_.room_decay_seconds, settings_.room_tone);
  chord_.group().SetPan(settings_.chord.pan, 1);
  UpdateCopies();
  UpdatePadSettings();
  pad_.StartBlock();

  // 440 Hz gives exactly 0, whatever the compiler makes of the division.
  reference_target_ = settings_.reference_hz == 440
                          ? 0
                          : 12 * std::log2(settings_.reference_hz / 440);
  if (now_ == 0) {
    reference_ = reference_target_;
    sends_[kSingerSend] = settings_.singer.room_send;
    sends_[kChordSend] = settings_.chord.room_send;
    sends_[kAutoSend] = settings_.autos.room_send;
    sends_[kPadSend] = settings_.pad.room_send;
  }
  chord_sound_ = ChordSound();
  pad_sound_ = PadSound();

  // The settings are times for 90% of the way, that is 2.2 time constants.
  const float attack = EnvelopeStep(settings_.chord.attack_ms / 2.2f);
  const float release = EnvelopeStep(settings_.chord.release_ms / 2.2f);
  chord_.Set({attack, release, settings_.formant_tracking, 0, Rules()});
  pad_.layer().Set({EnvelopeStep(settings_.pad.attack_ms / 2.2f),
                    EnvelopeStep(settings_.pad.release_ms / 2.2f),
                    settings_.formant_tracking, settings_.pad.motion, Rules()});
  autos_.Set(FindAutoSettings(attack, release));

  microphone_effects_.SetTarget(settings_.microphone_effects);
  chord_.SetEffects(chord_sound_);
  pad_.layer().SetEffects(pad_.sound());
  pad_effects_.SetTarget(WithoutDynamics(settings_.pad.effects));
  pad_room_effects_.SetTarget(WithoutDynamics(settings_.pad.effects));
}

void Engine::Process(const float* input, float* left, float* right,
                     int num_samples) {
  StartBlock();
  for (int i = 0; i < num_samples; i++) {
    const float microphone = Listen(input[i]);
    if (pad_.Update(chord_sound_)) {
      pad_sound_ = PadSound();
      pad_.layer().SetEffects(pad_.sound());
    }
    MoveGlides();
    if (now_ % kUpdateInterval == 0) UpdateTuning();

    float chord_left = 0;
    float chord_right = 0;
    PlayChord(chord_left, chord_right);
    PlayPad(chord_left, chord_right);
    const float singer = PlaySinger(microphone);

    float room_left = chord_left + singer;
    float room_right = chord_right + singer;
    room_.Process(room_left, room_right);
    left[i] = Limit(room_left);
    right[i] = Limit(room_right);
  }
}

float Engine::Listen(float input) {
  Measure(Part::kMicrophone, input, input);
  float left = input;
  float right = input;
  microphone_effects_.Process(left, right, input);
  history_.Write(left);
  now_ = history_.end();
  pitch_.Update(history_);
  periods_.Update(history_, pitch_);
  return left;
}

void Engine::MoveGlides() {
  bend_ += pitch_step_ * (bend_target_ - bend_);
  if (std::fabs(reference_target_ - reference_) < 1e-6f) {
    reference_ = reference_target_;
  } else {
    reference_ += pitch_step_ * (reference_target_ - reference_);
  }
  chord_sound_.bend = bend_ + reference_;
  if (pad_.follows_keys()) pad_sound_.bend = bend_ + reference_;

  singer_gain_ += fader_step_ * (settings_.singer.gain - singer_gain_);
  MoveSend(settings_.singer.room_send, sends_[kSingerSend]);
  MoveSend(settings_.chord.room_send, sends_[kChordSend]);
  MoveSend(settings_.autos.room_send, sends_[kAutoSend]);
  MoveSend(settings_.pad.room_send, sends_[kPadSend]);
}

void Engine::UpdateTuning() {
  if (pad_.layer().group().tuner().triad().root >= 0) pad_.UpdateWobble();
  if (now_ % kTriadInterval == 0) UpdateSingerTriad();
  corrector_.Update(FindCorrectionSettings(), singer_triad_, reference_, pitch_,
                    periods_, now_);
  autos_.Follow(corrector_, pitch_.voiced(), singer_triad_, reference_, now_);
}

void Engine::UpdateSingerTriad() {
  singer_triad_.root = -1;
  if (!is_just_) return;
  // That of the chord, or without one that of the pad.
  const VoiceGroup& chord = chord_.group();
  const bool has_chord = std::any_of(
      chord.begin(), chord.end(),
      [](const Voice& voice) { return voice.is_on && voice.is_held; });
  const Layer& layer = has_chord ? chord_ : pad_.layer();
  const Triad& triad = layer.group().tuner().triad();
  if (triad.root >= 0 && (has_chord || pad_.HasVoices())) singer_triad_ = triad;
}

void Engine::PlayChord(float& left, float& right) {
  LayerFrame frame = chord_.PlayVoices(chord_sound_, 0, now_);
  autos_.Process(now_, frame.auto_left, frame.auto_right);
  chord_.Finish(chord_sound_, now_, frame);
  Measure(Part::kChord, frame.left, frame.right);
  Measure(Part::kAuto, frame.auto_left, frame.auto_right);

  const float send = sends_[kChordSend];
  const float auto_send = sends_[kAutoSend];
  if (send > 0 || auto_send > 0) {
    room_.Send(send * frame.left + auto_send * frame.auto_left,
               send * frame.right + auto_send * frame.auto_right);
  }
  left += frame.left + frame.auto_left;
  right += frame.right + frame.auto_right;
}

void Engine::PlayPad(float& left, float& right) {
  LayerFrame frame = pad_.layer().PlayVoices(pad_sound_, pad_.wobble(), now_);
  pad_.layer().Finish(pad_sound_, now_, frame);

  // What it was caught with goes into the room besides what the pad sends.
  float room_left = 0;
  float room_right = 0;
  MoveSend(pad_sound_.room_send, caught_send_);
  MoveSend(pad_sound_.auto_room_send, caught_auto_send_);
  const bool has_caught_send = caught_send_ > 0 || caught_auto_send_ > 0;
  if (has_caught_send) {
    room_left = caught_send_ * frame.left + caught_auto_send_ * frame.auto_left;
    room_right =
        caught_send_ * frame.right + caught_auto_send_ * frame.auto_right;
    pad_room_effects_.Process(room_left, room_right, 0);
  }

  float pad_left = frame.left + frame.auto_left;
  float pad_right = frame.right + frame.auto_right;
  pad_effects_.Process(pad_left, pad_right, 0);
  pad_gain_ += fader_step_ * (settings_.pad.gain - pad_gain_);
  pad_left *= pad_gain_;
  pad_right *= pad_gain_;
  Measure(Part::kPad, pad_left, pad_right);
  const float send = sends_[kPadSend];
  if (send > 0 || has_caught_send) {
    room_.Send(send * pad_left + pad_gain_ * room_left,
               send * pad_right + pad_gain_ * room_right);
  }
  left += pad_left;
  right += pad_right;
}

float Engine::PlaySinger(float microphone) {
  float sample = microphone;
  const bool is_corrected = settings_.singer.is_corrected;
  singer_voice_mix_ +=
      pitch_step_ * ((is_corrected ? 1.f : 0.f) - singer_voice_mix_);
  if (!is_corrected && singer_voice_mix_ < 1e-3f) singer_voice_mix_ = 0;
  if (is_corrected || singer_voice_mix_ > 0) {
    double& next_grain = singer_voice_.next_grain;
    if (next_grain < now_ - 4000) next_grain = static_cast<double>(now_);
    if (now_ >= next_grain) {
      AddSungGrain({(corrector_.pitch() - 69) / 12 + std::log2(440.f), 1},
                   periods_, true, now_, sample_rate_, singer_voice_);
    }
    sample += singer_voice_mix_ *
              (singer_voice_.grains.Play(now_, history_, window_) - sample);
  }
  sample *= singer_gain_ * 0.75f;
  Measure(Part::kSinger, sample, sample);
  const float send = sends_[kSingerSend];
  if (send > 0) room_.Send(send * sample, send * sample);
  return sample;
}

void Engine::MoveSend(float target, float& send) const {
  if (send == target) return;
  send += fader_step_ * (target - send);
  if (std::fabs(target - send) < 1e-5f) send = target;
}

void Engine::Measure(Part part, float left, float right) {
  float& peak = peaks_[static_cast<int>(part)];
  peak = std::max(peak, std::max(std::fabs(left), std::fabs(right)));
}

float Engine::TakePeak(Part part) {
  float& peak = peaks_[static_cast<int>(part)];
  const float result = peak;
  peak = 0;
  return result;
}

int Engine::FindTailSamples() {
  const bool has_send =
      settings_.singer.room_send > 0 || settings_.chord.room_send > 0 ||
      settings_.autos.room_send > 0 || settings_.pad.room_send > 0 ||
      pad_.sound().room_send > 0 || pad_.sound().auto_room_send > 0;
  if (!room_.IsRunning() && !has_send) return 0;
  room_.SetShape(settings_.room_decay_seconds, settings_.room_tone);
  return room_.FindTailSamples();
}

}  // namespace multivoicer
