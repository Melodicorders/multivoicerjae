// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/engine_display.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "engine/caught_pad.h"
#include "engine/engine.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {

namespace {

constexpr auto kRelaxed = std::memory_order_relaxed;

float Pan(const Voice& voice) { return voice.pan == kNoPan ? 0 : voice.pan; }

void ShowChord(const Engine& engine, UiSnapshot& snapshot) {
  for (int i = 0; i < VoiceGroup::kMaxVoices; i++) {
    const Voice& voice = engine.chord().begin()[i];
    UiSnapshot::Voice& shown = snapshot.voices[i];
    shown.pitch.store(voice.pitch + voice.just_cents * 0.01f + engine.bend(),
                      kRelaxed);
    shown.pan.store(Pan(voice), kRelaxed);
    shown.level.store(voice.envelope * voice.level, kRelaxed);
    shown.state.store(voice.is_on ? kVoiceOfChord : kVoiceOff, kRelaxed);
  }
}

void ShowPad(const Engine& engine, UiSnapshot& snapshot) {
  const CaughtPad& pad = engine.pad();
  // A pad that keeps its chord keeps the pitch it was caught at too.
  const float bend = pad.follows_keys() ? engine.bend()
                                        : pad.sound().bend - engine.reference();
  int num_notes = 0;
  for (int i = 0; i < VoiceGroup::kMaxVoices; i++) {
    const Voice& voice = pad.layer().group().begin()[i];
    const bool waits = voice.vowel < 0;
    UiSnapshot::Voice& shown = snapshot.voices[UiSnapshot::kFirstPadVoice + i];
    shown.pitch.store(voice.pitch + voice.just_cents * 0.01f + bend, kRelaxed);
    shown.pan.store(Pan(voice), kRelaxed);
    shown.level.store(waits ? 1 : voice.envelope * voice.level, kRelaxed);
    shown.state.store(!voice.is_on ? kVoiceOff
                      : waits      ? kVoiceOfWaitingPad
                                   : kVoiceOfPad,
                      kRelaxed);
    if (voice.is_on && voice.is_held && voice.copy == 0) num_notes++;
  }
  snapshot.num_pad_notes.store(num_notes, kRelaxed);
  snapshot.is_pad_on.store(pad.is_on(), kRelaxed);
  snapshot.pad_state.store(static_cast<int>(pad.state()), kRelaxed);
}

void ShowAutos(const Engine& engine, UiSnapshot& snapshot) {
  const bool is_voiced = engine.pitch().voiced();
  const bool is_singing = engine.corrector().is_singing();
  for (int i = 0; i < 3 * kNumAutoVoices; i++) {
    const int index = i % kNumAutoVoices;
    const Voice& voice = engine.autos().voice(index, i / kNumAutoVoices);
    UiSnapshot::Voice& shown = snapshot.voices[UiSnapshot::kFirstAutoVoice + i];
    shown.pitch.store(engine.autos().pitch(index) - engine.reference(),
                      kRelaxed);
    shown.pan.store(Pan(voice), kRelaxed);
    shown.level.store(is_voiced ? voice.envelope * voice.level : 0, kRelaxed);
    shown.state.store(voice.is_on && is_singing ? kVoiceIsAutomatic : kVoiceOff,
                      kRelaxed);
  }
}

void ShowSinger(const Engine& engine, bool is_corrected, UiSnapshot& snapshot) {
  const bool is_voiced = engine.pitch().voiced();
  const float hz = engine.sample_rate() / engine.pitch().period();
  snapshot.singer_note.store(
      is_voiced ? 69 + 12 * std::log2(hz / 440.f) - engine.reference() : 0,
      kRelaxed);
  snapshot.correction_cents.store(
      is_voiced && is_corrected ? 100 * engine.corrector().correction() : 0,
      kRelaxed);
  snapshot.tuned_note.store(engine.corrector().note(), kRelaxed);
  snapshot.triad_root.store(engine.singer_triad().root, kRelaxed);
  snapshot.triad_third.store(static_cast<int>(engine.singer_triad().third),
                             kRelaxed);
}

void ShowMeters(Engine& engine, int num_samples, UiSnapshot& snapshot) {
  constexpr float kHalfLife = 0.12f;  // s

  snapshot.compressor_db.store(
      engine.microphone_effects().compressor_reduction_db(), kRelaxed);
  const float de_esser_gain =
      std::max(engine.microphone_effects().de_esser_gain(), 1e-3f);
  snapshot.de_esser_db.store(-20 * std::log10(de_esser_gain), kRelaxed);

  const float fall = std::exp2(-static_cast<float>(num_samples) /
                               (kHalfLife * engine.sample_rate()));
  for (int i = 0; i < Engine::kNumParts; i++) {
    const float peak = engine.TakePeak(static_cast<Engine::Part>(i));
    std::atomic<float>& meter = snapshot.meters[i];
    meter.store(std::max(peak, meter.load(kRelaxed) * fall), kRelaxed);
  }
}

}  // namespace

void ShowEngine(Engine& engine, bool is_corrected, int num_samples,
                UiSnapshot& snapshot) {
  ShowChord(engine, snapshot);
  ShowPad(engine, snapshot);
  ShowAutos(engine, snapshot);
  ShowSinger(engine, is_corrected, snapshot);
  ShowMeters(engine, num_samples, snapshot);
}

}  // namespace multivoicer
