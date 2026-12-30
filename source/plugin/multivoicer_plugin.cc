// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/multivoicer_plugin.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "DistrhoPlugin.hpp"
#include "engine/engine.h"
#include "extra/Base64.hpp"
#include "extra/ScopedDenormalDisable.hpp"
#include "plugin/engine_display.h"
#include "plugin/parameters.h"
#include "plugin/playhead.h"
#include "plugin/presets.h"
#include "plugin/settings.h"
#include "plugin/ui_bridge.h"
#include "plugin/version.h"

namespace multivoicer {

namespace {

using DISTRHO_NAMESPACE::MidiEvent;
using DISTRHO_NAMESPACE::String;

constexpr auto kRelaxed = std::memory_order_relaxed;

// What a project holds besides the parameters. Hosts restore the states in the
// order of their names.
constexpr int kNumStates = 2;
constexpr char kSongMemoryKey[] = "moves";
constexpr char kPadTrackKey[] = "pads";
constexpr char kNothing[] = "-";

// Returns false for infinity, for what is no number, and from 1e6 up. Looks at
// the bits, since fast maths would remove a check for what is no number.
bool IsUsable(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, sizeof bits);
  constexpr uint32_t kWithoutSign = 0x7FFFFFFF;
  constexpr uint32_t kMillion = 0x49742400;
  return (bits & kWithoutSign) < kMillion;
}

std::vector<uint8_t> Decode(const char* text) {
  if (!text || !text[0] || text[0] == kNothing[0]) return {};
  return d_getChunkFromBase64String(text);
}

String Encode(const std::vector<uint8_t>& bytes) {
  if (bytes.empty()) return String(kNothing);
  return String::asBase64(bytes.data(), bytes.size());
}

}  // namespace

MultivoicerPlugin::MultivoicerPlugin()
    : Plugin(kNumParameters, kNumPresets, kNumStates) {
  for (int i = 0; i < kNumParameters; i++) {
    parameters_[i] = kParameters[i].default_value;
  }
  MakeEngine(getSampleRate());
}

uint32_t MultivoicerPlugin::getVersion() const {
  return d_version(MV_MAJOR, MV_MINOR, MV_PATCH);
}

int64_t MultivoicerPlugin::getUniqueId() const {
  return d_cconst('J', 'M', 'v', 'c');
}

void MultivoicerPlugin::initParameter(uint32_t index,
                                      DISTRHO_NAMESPACE::Parameter& parameter) {
  const ParameterInfo& info = kParameters[index];
  parameter.name = info.name;
  parameter.symbol = info.symbol;
  parameter.unit = info.unit;
  parameter.hints = info.hints;
  parameter.ranges.def = info.default_value;
  parameter.ranges.min = info.lowest;
  parameter.ranges.max = info.highest;

  const std::vector<const char*> choices =
      ParameterChoices(static_cast<int>(index));
  if (choices.empty()) return;
  // DPF deletes these.
  auto* const values =
      new DISTRHO_NAMESPACE::ParameterEnumerationValue[choices.size()];
  for (size_t i = 0; i < choices.size(); i++) {
    values[i].value = info.lowest + static_cast<float>(i);
    values[i].label = choices[i];
  }
  parameter.enumValues.count = static_cast<uint8_t>(choices.size());
  parameter.enumValues.restrictedMode = true;
  parameter.enumValues.values = values;
}

void MultivoicerPlugin::initProgramName(uint32_t index, String& name) {
  name = kPresetNames[index];
}

void MultivoicerPlugin::initState(uint32_t index,
                                  DISTRHO_NAMESPACE::State& state) {
  const bool is_song_memory = index == 1;
  state.key = is_song_memory ? kSongMemoryKey : kPadTrackKey;
  state.label = is_song_memory ? "Song memory" : "Pad track";
  state.defaultValue = kNothing;
  state.hints = DISTRHO_NAMESPACE::kStateIsOnlyForDSP;
}

float MultivoicerPlugin::getParameterValue(uint32_t index) const {
  return parameters_[index].load(kRelaxed);
}

void MultivoicerPlugin::setParameterValue(uint32_t index, float value) {
  if (index >= kNumParameters) return;
  if (!IsUsable(value)) return;
  const ParameterInfo& info = kParameters[index];
  parameters_[index].store(std::clamp(value, info.lowest, info.highest),
                           kRelaxed);
  parameters_changed_.store(true, std::memory_order_release);
}

void MultivoicerPlugin::loadProgram(uint32_t index) {
  for (int k = 0; k < kNumParameters; k++) {
    parameters_[k].store(PresetValue(static_cast<int>(index), k), kRelaxed);
  }
  knobs_.AnnouncePreset();
  parameters_changed_.store(true, std::memory_order_release);
}

String MultivoicerPlugin::getState(const char* key) const {
  if (std::strcmp(key, kSongMemoryKey) == 0) return Encode(knobs_.Save());
  if (std::strcmp(key, kPadTrackKey) == 0) return Encode(pads_.Save());
  return String();
}

void MultivoicerPlugin::setState(const char* key, const char* value) {
  if (std::strcmp(key, kSongMemoryKey) == 0) {
    knobs_.Load(Decode(value));
    song_memory_was_loaded_ = true;
  } else if (std::strcmp(key, kPadTrackKey) == 0) {
    // A project without a song memory must not keep the one that was here.
    if (!song_memory_was_loaded_) knobs_.Load({});
    song_memory_was_loaded_ = false;
    pads_.Load(Decode(value));
  } else {
    return;
  }
  was_loaded_ = true;
}

void MultivoicerPlugin::sampleRateChanged(double sample_rate) {
  MakeEngine(sample_rate);
  must_restart_ = false;
}

void MultivoicerPlugin::activate() {
  // Hosts reset plugins when the song starts or stops. A ringing pad lives
  // through it.
  if (std::fabs(engine_->sample_rate() - getSampleRate()) < 1) {
    must_restart_ = true;
  } else {
    MakeEngine(getSampleRate());
  }
}

void MultivoicerPlugin::run(const float** inputs, float** outputs,
                            uint32_t num_samples, const MidiEvent* events,
                            uint32_t num_events) {
  const DISTRHO_NAMESPACE::ScopedDenormalDisable denormals_are_zero;
  if (must_restart_) Restart();
  if (was_loaded_.exchange(false)) {
    ignored_until_ =
        engine_->now() + static_cast<int64_t>(0.2f * engine_->sample_rate());
  }

  pads_.BeginBlock(hostIsRecording);
  FollowPlayhead(num_samples);
  TakeChanges();
  Play(inputs, outputs, num_samples, events, num_events);
  knobs_.EndBlock(playhead_.end_time(), engine_->now());
  pads_.EndBlock();

  // The room may begin or end without a setting being touched, so the host is
  // told after each block.
  hostTailSamples = release_samples_ + engine_->FindTailSamples();
  ShowState(num_samples);
}

void MultivoicerPlugin::MakeEngine(double sample_rate) {
  engine_ = std::make_unique<Engine>(
      sample_rate > 1000 ? static_cast<float>(sample_rate) : 48000.f);
  Reset();
}

void MultivoicerPlugin::Reset() {
  pads_.Reset(*engine_, IsOn(kSustain));
  midi_.Reset(*engine_);
  playhead_.Reset(engine_->sample_rate());
  knobs_.Reset(engine_->sample_rate());
  ignored_until_ = 0;
  parameters_changed_ = true;
}

void MultivoicerPlugin::Restart() {
  must_restart_ = false;
  if (hostIsOffline) {
    // The same project must always give the same file.
    engine_->Reset();
    Reset();
  } else {
    engine_->Restart();
    midi_.Restart();
    pads_.Restart(IsOn(kSustain));
  }
}

void MultivoicerPlugin::FollowPlayhead(uint32_t num_samples) {
  const DISTRHO_NAMESPACE::TimePosition& position = getTimePosition();
  const Playhead::Change change =
      playhead_.Update(position.playing, static_cast<int64_t>(position.frame),
                       static_cast<int>(num_samples));
  if (change == Playhead::Change::kStart) {
    engine_->Jump();
    pads_.Start(playhead_.time(), playhead_.pass());
  } else if (change == Playhead::Change::kStop) {
    pads_.Stop();
  }
  if (playhead_.is_playing()) pads_.SetTime(playhead_.time());
}

void MultivoicerPlugin::TakeChanges() {
  const bool parameters_changed =
      parameters_changed_.exchange(false, std::memory_order_acquire);
  const bool settings_changed = knobs_.BeginBlock(
      {playhead_.time(), playhead_.is_playing(), hostIsRecording, hostIsOffline,
       playhead_.pass(), engine_->now(), IgnoresParameters()},
      parameters_changed);
  const bool has_changes = parameters_changed || settings_changed;

  // The pad of this place comes back under the settings of this place.
  if (pads_.must_chase()) {
    if (has_changes) ApplySettings();
    pads_.Chase();
  }

  // A click comes before the parameter that it moves too, or that would be
  // taken for the host's.
  const UiCommand command =
      bridge_.command.exchange(UiCommand::kNone, std::memory_order_acquire);
  pads_.TakeCommand(command);
  if (command == UiCommand::kLearnCatchKey) midi_.SetLearning(true);
  if (command == UiCommand::kStopLearning) midi_.SetLearning(false);
  if (has_changes) {
    ApplySettings();
    ApplyCommands();
  }
  pads_.ClearIfAsked();
}

void MultivoicerPlugin::Play(const float** inputs, float** outputs,
                             uint32_t num_samples, const MidiEvent* events,
                             uint32_t num_events) {
#ifdef MV_DEMO
  inputs = PlayDemo(num_samples);
#endif
  const double sample_rate = engine_->sample_rate();
  // While the song stands the pads count from 0.
  const double begin = playhead_.is_playing() ? playhead_.time() : 0;
  uint32_t next_event = 0;
  uint32_t end = 0;
  for (uint32_t i = 0; i < num_samples; i = end) {
    // What lies between two samples is due on the second.
    const auto find_sample = [&](double time) {
      const double sample = (time - begin) * sample_rate;
      if (sample >= num_samples) return num_samples;
      return std::max(i + 1, static_cast<uint32_t>(std::ceil(sample - 1e-6)));
    };
    const double time = begin + i / sample_rate;
    pads_.SetTime(time);
    end = std::min(num_samples, i + kPieceSize);

    if (knobs_.FollowsSong()) {
      MoveSettings(begin, i);
      end = std::min(end, find_sample(knobs_.next_change()));
    }
    pads_.PlayClicks();
    end = std::min(end, find_sample(pads_.NextClick()));
    while (next_event < num_events && events[next_event].frame <= i) {
      ReceiveMidi(events[next_event++]);
    }
    if (next_event < num_events) {
      end = std::min(end, std::max(i + 1, events[next_event].frame));
    }

    const int count = static_cast<int>(end - i);
    float mono[kPieceSize];
    input_.Mix(inputs[0] + i, inputs[1] + i, mono, count);
    engine_->Process(mono, outputs[0] + i, outputs[1] + i, count);
    pads_.FinishPiece();
  }
  while (next_event < num_events) ReceiveMidi(events[next_event++]);
}

void MultivoicerPlugin::MoveSettings(double begin, uint32_t sample) {
  const double sample_rate = engine_->sample_rate();
  const double time = begin + sample / sample_rate;
  const auto is_due = [&] {
    return (knobs_.next_change() - begin) * sample_rate <= sample + 1e-6;
  };
  if (!is_due()) return;
  while (is_due()) knobs_.MoveTo(std::max(time, knobs_.next_change()));
  ApplySettings();
}

void MultivoicerPlugin::ReceiveMidi(const MidiEvent& event) {
  if (event.size < 1 || event.size > 3) return;
  if (midi_.Receive(event.data[0], event.data[1], event.data[2])) {
    ApplySettings();
    ApplyCommands();
  }
}

void MultivoicerPlugin::ApplySettings() {
  float values[kNumParameters];
  for (int k = 0; k < kNumParameters; k++) values[k] = knobs_.Setting(k);
  settings_ = MakeEngineSettings(values, midi_.wheel());
  release_samples_ = FindReleaseSamples(settings_, engine_->sample_rate());
  engine_->Set(settings_);
  pads_.SetPad(settings_.pad.length_ms, IsOn(kPadNotes));
  engine_->SetJustIntonation(IsOn(kJustTriads));
}

void MultivoicerPlugin::ApplyCommands() {
  pads_.SetButtons(IsOn(kSustain), IsOn(kCatchAgain), IgnoresParameters());
  midi_.SetTransposeKnob(
      static_cast<int>(std::lround(knobs_.Setting(kTranspose))));
}

void MultivoicerPlugin::ShowState(uint32_t num_samples) {
  UiSnapshot& snapshot = bridge_.snapshot;
  ShowEngine(*engine_, settings_.singer.is_corrected,
             static_cast<int>(num_samples), snapshot);
  snapshot.num_catches.store(pads_.num_catches(), kRelaxed);
  snapshot.is_recording.store(playhead_.is_playing() && hostIsRecording,
                              kRelaxed);
  snapshot.wheel.store(midi_.wheel(), kRelaxed);
  snapshot.is_learning.store(midi_.is_learning(), kRelaxed);
  snapshot.transpose.store(midi_.transpose(), kRelaxed);
  snapshot.is_choosing_transpose.store(midi_.is_choosing_transpose(), kRelaxed);
  snapshot.num_blocks.fetch_add(1, kRelaxed);
}

#ifdef MV_DEMO
const float** MultivoicerPlugin::PlayDemo(uint32_t num_samples) {
  constexpr int kLongestBlock = 8192;
  static int64_t begin = 0;
  static float phase = 0;
  static float smoothed = 0;
  static float left[kLongestBlock];
  static float right[kLongestBlock];
  static const float* inputs[2] = {left, right};

  const float sample_rate = engine_->sample_rate();
  for (uint32_t i = 0; i < num_samples; i++) {
    const float seconds = static_cast<float>(begin + i) / sample_rate;
    const float vibrato = 0.002f * std::sin(2 * 3.14159f * 5 * seconds);
    phase += 233.1f * std::exp2(vibrato) / sample_rate;
    if (phase >= 1) phase -= 1;
    const float pulse = phase < 0.5f ? 0.4f * phase : 0;
    smoothed += 0.2f * (pulse - smoothed);
    left[i] = right[i] = smoothed;
  }

  const auto is_due = [&](double seconds) {
    const auto sample = static_cast<int64_t>(seconds * sample_rate);
    return sample >= begin && sample < begin + num_samples;
  };
  constexpr int kChord[] = {18, 30, 46, 54, 58, 61};
  constexpr int kNextChord[] = {23, 35, 44, 51, 59, 63};
  constexpr int kMelody[] = {63, 68, 73};
  if (is_due(0.6)) {
    for (int key : kChord) engine_->NoteOn(key, 0.9f);
  }
  if (std::getenv("MV_SLIDE") && is_due(2.55)) {
    for (int key : kChord) engine_->NoteOff(key);
    for (int key : kNextChord) engine_->NoteOn(key, 1);
  }
  if (is_due(3)) {
    parameters_[kSustain] = 1;
    ApplySettings();
    ApplyCommands();
    for (int key : kChord) engine_->NoteOff(key);
  }
  if (is_due(3.6)) {
    for (int key : kMelody) engine_->NoteOn(key, 1);
  }
  begin += num_samples;
  return inputs;
}
#endif

}  // namespace multivoicer

START_NAMESPACE_DISTRHO

Plugin* createPlugin() { return new multivoicer::MultivoicerPlugin(); }

END_NAMESPACE_DISTRHO
