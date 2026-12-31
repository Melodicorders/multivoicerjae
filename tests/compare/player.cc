// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/compare/player.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "DistrhoPluginInternal.hpp"
#ifdef MULTIVOICER_REFERENCE
#include "tests/compare/reference_window_link.h"
#else
#include "tests/compare/window_link.h"
#endif

namespace {

constexpr int kMaxBlock = 8192;
constexpr double kPi = 3.14159265358979323846;

FILE* OpenOutput(const std::string& dir, const char* name) {
  FILE* file = std::fopen((dir + "/" + name).c_str(), "wb");
  if (!file) {
    std::fprintf(stderr, "cannot write %s/%s\n", dir.c_str(), name);
    std::exit(2);
  }
  return file;
}

// The plugin reads these while it is being constructed.
void* Announce(double sample_rate) {
  DISTRHO_NAMESPACE::d_nextBufferSize = kMaxBlock;
  DISTRHO_NAMESPACE::d_nextSampleRate = sample_rate;
  DISTRHO_NAMESPACE::d_nextCanRequestParameterValueChanges = true;
  return nullptr;
}

}  // namespace

struct Player::Impl {
  Impl(double rate, const std::string& dir)
      : announced(Announce(rate)),
        plugin(nullptr, nullptr, nullptr, nullptr),
        window(plugin.getInstancePointer()),
        sample_rate(rate),
        output_dir(dir),
        audio(OpenOutput(dir, "audio.f32")),
        states(OpenOutput(dir, "states.txt")),
        tail(OpenOutput(dir, "tail.txt")),
        snapshot(OpenOutput(dir, "window.txt")) {
    plugin.activate();
  }

  DISTRHO_NAMESPACE::Plugin* Instance() {
    return static_cast<DISTRHO_NAMESPACE::Plugin*>(plugin.getInstancePointer());
  }

  uint32_t Index(const char* symbol) const {
    for (uint32_t i = 0; i < plugin.getParameterCount(); ++i) {
      if (plugin.getParameterSymbol(i) == symbol) return i;
    }
    std::fprintf(stderr, "no parameter %s\n", symbol);
    std::exit(2);
  }

  void Midi(int offset, uint8_t status, uint8_t a, uint8_t b) {
    DISTRHO_NAMESPACE::MidiEvent event{};
    event.frame = static_cast<uint32_t>(offset);
    event.size = 3;
    event.data[0] = status;
    event.data[1] = a;
    event.data[2] = b;
    size_t at = events.size();
    while (at > 0 && events[at - 1].frame > event.frame) --at;
    events.insert(events.begin() + at, event);
  }

  void Block(int frames, const std::function<void(float&, float&)>& source) {
    std::vector<float> in_left(frames), in_right(frames);
    std::vector<float> out_left(frames), out_right(frames);
    for (int i = 0; i < frames; ++i) source(in_left[i], in_right[i]);

    DISTRHO_NAMESPACE::TimePosition position;
    position.playing = playing;
    position.frame = static_cast<uint64_t>(song_frame);
    plugin.setTimePosition(position);
    Instance()->hostIsRecording = recording;
    Instance()->hostIsOffline = offline;

    for (auto& event : events) {
      if (event.frame >= static_cast<uint32_t>(frames))
        event.frame = frames - 1;
    }
    const float* inputs[2] = {in_left.data(), in_right.data()};
    float* outputs[2] = {out_left.data(), out_right.data()};
    plugin.run(inputs, outputs, frames, events.data(),
               static_cast<uint32_t>(events.size()));
    events.clear();
    if (playing) song_frame += frames;

    for (int i = 0; i < frames; ++i) {
      const float frame[2] = {out_left[i], out_right[i]};
      std::fwrite(frame, sizeof frame, 1, audio);
    }
    std::fprintf(snapshot, "%016llx\n",
                 static_cast<unsigned long long>(window.SnapshotHash()));
    if (Instance()->hostTailSamples != last_tail) {
      last_tail = Instance()->hostTailSamples;
      std::fprintf(tail, "%lld %u\n", static_cast<long long>(blocks),
                   last_tail);
    }
    ++blocks;
  }

  // First, so that Announce() runs before the plugin is constructed.
  void* announced;
  // mutable: DPF's getters are not const.
  mutable DISTRHO_NAMESPACE::PluginExporter plugin;
  WindowLink window;
  double sample_rate;
  std::string output_dir;
  FILE* audio;
  FILE* states;
  FILE* tail;
  FILE* snapshot;
  std::vector<DISTRHO_NAMESPACE::MidiEvent> events;
  int block_size = 256;
  bool playing = false;
  bool recording = false;
  bool offline = false;
  int64_t song_frame = 0;
  int64_t blocks = 0;
  uint32_t last_tail = 0;
  // The synthetic singer.
  double phase = 0;
  double time = 0;
  float smoothed = 0;
  uint32_t noise = 1;
};

Player::Player(double sample_rate, const std::string& output_dir)
    : impl_(new Impl(sample_rate, output_dir)) {}

Player::~Player() {
  FILE* file = OpenOutput(impl_->output_dir, "parameters.txt");
  auto& plugin = impl_->plugin;
  for (uint32_t i = 0; i < plugin.getParameterCount(); ++i) {
    const auto& range = plugin.getParameterRanges(i);
    std::fprintf(file, "%u %s|%s|%s|%u %.9g %.9g %.9g", i,
                 plugin.getParameterSymbol(i).buffer(),
                 plugin.getParameterName(i).buffer(),
                 plugin.getParameterUnit(i).buffer(),
                 plugin.getParameterHints(i), range.def, range.min, range.max);
    const auto& choices = plugin.getParameterEnumValues(i);
    for (uint32_t k = 0; k < choices.count; ++k) {
      std::fprintf(file, " %.9g=%s", choices.values[k].value,
                   choices.values[k].label.buffer());
    }
    std::fprintf(file, " now %.9g\n", plugin.getParameterValue(i));
  }
  for (uint32_t i = 0; i < plugin.getProgramCount(); ++i) {
    std::fprintf(file, "program %s\n", plugin.getProgramName(i).buffer());
  }
  std::fprintf(file, "plugin %s|%s|%s|%u %ld\n", plugin.getLabel(),
               plugin.getDescription(), plugin.getMaker(), plugin.getVersion(),
               plugin.getUniqueId());
  std::fclose(file);
  std::fclose(impl_->audio);
  std::fclose(impl_->states);
  std::fclose(impl_->tail);
  std::fclose(impl_->snapshot);
}

void Player::Input(double seconds,
                   const std::function<void(float&, float&)>& source) {
  int64_t left = static_cast<int64_t>(seconds * impl_->sample_rate);
  do {
    const int frames = static_cast<int>(
        std::min<int64_t>(impl_->block_size, std::max<int64_t>(left, 1)));
    impl_->Block(frames, source);
    left -= frames;
  } while (left > 0);
}

void Player::Sing(float midi_note, double seconds) {
  Impl& s = *impl_;
  Input(seconds, [&s, midi_note](float& left, float& right) {
    // A pulse wave with 0.3 semitones of vibrato at 5.3 Hz and faint noise.
    const double note = midi_note + 0.3 * std::sin(2 * kPi * 5.3 * s.time);
    s.phase += 440 * std::exp2((note - 69) / 12) / s.sample_rate;
    if (s.phase >= 1) s.phase -= 1;
    s.noise = s.noise * 1664525u + 1013904223u;
    const float raw = static_cast<float>(
        (s.phase < 0.5 ? s.phase * 0.5 : 0) +
        1e-3 * (static_cast<int32_t>(s.noise) / 2147483648.0));
    s.smoothed += 0.25f * (raw - s.smoothed);
    left = right = s.smoothed;
    s.time += 1 / s.sample_rate;
  });
}

void Player::Silence(double seconds) {
  Input(seconds, [](float& left, float& right) { left = right = 0; });
}

void Player::NoteOn(int key, float velocity, int offset) {
  impl_->Midi(offset, 0x90, key, static_cast<uint8_t>(velocity * 127));
}
void Player::NoteOff(int key, int offset) { impl_->Midi(offset, 0x80, key, 0); }
void Player::Control(int controller, int value) {
  impl_->Midi(0, 0xB0, controller, value);
}
void Player::Bend(float amount) {
  const int value = std::min(16383, static_cast<int>(8192 + amount * 8192));
  impl_->Midi(0, 0xE0, value & 127, value >> 7);
}

void Player::SetByHost(const char* symbol, float value) {
  impl_->plugin.setParameterValue(impl_->Index(symbol), value);
}
void Player::TurnInWindow(const char* symbol, float value) {
  const uint32_t index = impl_->Index(symbol);
  impl_->window.Turn(index, value);
  impl_->plugin.setParameterValue(index, value);
}
float Player::Get(const char* symbol) const {
  return impl_->plugin.getParameterValue(impl_->Index(symbol));
}
int Player::NumParameters() const { return impl_->plugin.getParameterCount(); }
std::string Player::Symbol(int index) const {
  return impl_->plugin.getParameterSymbol(index).buffer();
}
float Player::Minimum(const char* symbol) const {
  return impl_->plugin.getParameterRanges(impl_->Index(symbol)).min;
}
float Player::Maximum(const char* symbol) const {
  return impl_->plugin.getParameterRanges(impl_->Index(symbol)).max;
}
float Player::Default(const char* symbol) const {
  return impl_->plugin.getParameterRanges(impl_->Index(symbol)).def;
}

void Player::Click(int command) { impl_->window.Click(command); }
// As the window does it: the settings stay as they are, each posted before the
// plugin is told to forget, or it would take values that were never sent.
void Player::ForgetSong() {
  for (int i = 0; i < NumParameters(); ++i) {
    impl_->window.Turn(i, impl_->plugin.getParameterValue(i));
  }
  impl_->window.ForgetSong();
}

void Player::Play(double song_seconds, bool recording) {
  impl_->playing = true;
  impl_->recording = recording;
  impl_->song_frame = static_cast<int64_t>(song_seconds * impl_->sample_rate);
}
void Player::Stop() { impl_->playing = impl_->recording = false; }
void Player::SetOffline(bool offline) { impl_->offline = offline; }
void Player::SetBlockSize(int frames) {
  impl_->block_size = std::min(frames, kMaxBlock);
}
void Player::SetSampleRate(double sample_rate) {
  impl_->sample_rate = sample_rate;
  impl_->plugin.setSampleRate(sample_rate, true);
}
void Player::Restart() {
  impl_->plugin.deactivate();
  impl_->plugin.activate();
}
void Player::LoadProgram(int program) { impl_->plugin.loadProgram(program); }

SavedState Player::Save() {
  SavedState state;
  state.moves = impl_->plugin.getStateValue("moves").buffer();
  state.pads = impl_->plugin.getStateValue("pads").buffer();
  std::fprintf(impl_->states, "moves %s\npads %s\n", state.moves.c_str(),
               state.pads.c_str());
  return state;
}

void Player::Load(const SavedState& state) {
  // A host restores states in the order of their names.
  impl_->plugin.setState("moves", state.moves.c_str());
  impl_->plugin.setState("pads", state.pads.c_str());
}
