// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_MULTIVOICER_PLUGIN_H_
#define MULTIVOICER_PLUGIN_MULTIVOICER_PLUGIN_H_

#include <atomic>
#include <cstdint>
#include <memory>

#include "DistrhoPlugin.hpp"
#include "engine/engine.h"
#include "engine/engine_settings.h"
#include "plugin/knob_recorder.h"
#include "plugin/midi_input.h"
#include "plugin/mono_input.h"
#include "plugin/pad_recorder.h"
#include "plugin/parameters.h"
#include "plugin/playhead.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {

// The plugin as DPF and the host see it. It hands everything on: to the engine,
// which makes the sound, to the two recorders, which make a performance part of
// the song, and to the MIDI input.
//
// Parameters may arrive on any thread, so they are only stored, and the audio
// thread applies them at the start of a block. Saving and loading is for the
// main thread.
class MultivoicerPlugin : public DISTRHO_NAMESPACE::Plugin {
 public:
  MultivoicerPlugin();

  // What the window shares with the plugin.
  UiBridge& bridge() { return bridge_; }

 protected:
  const char* getLabel() const override { return "Multivoicer"; }
  const char* getDescription() const override {
    return "Sing, and play the harmony on a MIDI keyboard.";
  }
  const char* getMaker() const override { return "Jae"; }
  const char* getLicense() const override { return "GPL-3.0-or-later"; }
  uint32_t getVersion() const override;
  int64_t getUniqueId() const override;

  void initParameter(uint32_t index,
                     DISTRHO_NAMESPACE::Parameter& parameter) override;
  void initProgramName(uint32_t index,
                       DISTRHO_NAMESPACE::String& name) override;
  void initState(uint32_t index, DISTRHO_NAMESPACE::State& state) override;

  float getParameterValue(uint32_t index) const override;
  void setParameterValue(uint32_t index, float value) override;
  void loadProgram(uint32_t index) override;
  DISTRHO_NAMESPACE::String getState(const char* key) const override;
  void setState(const char* key, const char* value) override;

  void sampleRateChanged(double sample_rate) override;
  void activate() override;
  void run(const float** inputs, float** outputs, uint32_t num_samples,
           const DISTRHO_NAMESPACE::MidiEvent* events,
           uint32_t num_events) override;

 private:
  // The most that is played at once.
  static constexpr uint32_t kPieceSize = 256;

  // Makes a new engine for a sample rate.
  void MakeEngine(double sample_rate);
  // Starts all but the song anew.
  void Reset();
  // Goes on after the host has reset the plugin.
  void Restart();

  // The steps of run().
  void FollowPlayhead(uint32_t num_samples);
  void TakeChanges();
  void Play(const float** inputs, float** outputs, uint32_t num_samples,
            const DISTRHO_NAMESPACE::MidiEvent* events, uint32_t num_events);
  void ShowState(uint32_t num_samples);

#ifdef MV_DEMO
  // For screenshots only: plays a chord, and returns a singer.
  const float** PlayDemo(uint32_t num_samples);
#endif

  // Takes the settings that the song has at `sample` of the block. `begin` is
  // where the block begins, in seconds.
  void MoveSettings(double begin, uint32_t sample);
  void ReceiveMidi(const DISTRHO_NAMESPACE::MidiEvent& event);

  // Gives the settings, as they are heard, to the engine.
  void ApplySettings();
  // The parameters that do something when they change.
  void ApplyCommands();

  bool IsOn(int parameter) const { return knobs_.Setting(parameter) > 0.5f; }
  // Returns whether the host may still be setting parameters after it has
  // loaded a project.
  bool IgnoresParameters() const { return engine_->now() < ignored_until_; }

  // The parameters as the host knows them.
  std::atomic<float> parameters_[kNumParameters];
  std::atomic<bool> parameters_changed_{true};
  UiBridge bridge_;

  std::unique_ptr<Engine> engine_;
  EngineSettings settings_;
  uint32_t release_samples_ = 0;  // see FindReleaseSamples()

  KnobRecorder knobs_{parameters_, bridge_};
  PadRecorder pads_;
  MidiInput midi_{parameters_, bridge_, pads_};
  MonoInput input_;
  Playhead playhead_;

  bool must_restart_ = false;
  std::atomic<bool> was_loaded_{false};
  bool song_memory_was_loaded_ = false;  // of the project being loaded
  int64_t ignored_until_ = 0;            // see IgnoresParameters()
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_MULTIVOICER_PLUGIN_H_
