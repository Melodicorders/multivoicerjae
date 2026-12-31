// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_MIDI_INPUT_H_
#define MULTIVOICER_PLUGIN_MIDI_INPUT_H_

#include <atomic>
#include <cstdint>

#include "engine/engine.h"
#include "plugin/pad_recorder.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {

// Plays what the keyboard sends.
//
// Three neighbouring keys, by default the lowest of a piano, too low to sing,
// are commands. Being notes, they are recorded with the performance, to the
// sample, and so survive an export. The first catches the pad, the second lets
// it go. The third is held while another key is pressed, which transposes by
// its distance from middle C.
//
// A keyboard with a transpose of its own sends the first key as another note,
// so that key can be taught, and all else is measured from it. Commands go by
// the key as it arrives, before any transpose of ours.
//
// For the audio thread.
class MidiInput {
 public:
  static constexpr int kNumCommandKeys = 3;
  // How far middle C is above the first command key.
  static constexpr int kMiddleC = 39;
  static constexpr int kMaxTranspose = 24;  // and -24 at least

  // All must outlive the input. A key that is taught sets a parameter.
  MidiInput(std::atomic<float>* parameters, UiBridge& bridge,
            PadRecorder& pads);

  // Starts anew with an engine, which must outlive its use here.
  void Reset(Engine& engine);
  // Goes on after the host has stopped the audio, with all keys up.
  void Restart();

  // Takes a message, with 0 for bytes that it does not have. Returns whether
  // the wheel was moved, which is a setting of the engine.
  bool Receive(uint8_t status, uint8_t first, uint8_t second);

  // Waits for the next key and makes it the first command key, or stops to.
  void SetLearning(bool is_learning) { is_learning_ = is_learning; }
  // The knob counts from when it is moved until a transpose is played.
  void SetTransposeKnob(int semitones);

  float wheel() const { return wheel_; }  // 0 to 1
  int transpose() const { return pads_.transpose().value_or(transpose_knob_); }
  bool is_learning() const { return is_learning_; }
  bool is_choosing_transpose() const { return is_choosing_transpose_; }

 private:
  static constexpr int kNumKeys = 128;

  struct StartedNote {
    int note = -1;  // only while num_presses is not 0
    // Notes of one key may overlap in a clip. Each has an end of its own.
    int num_presses = 0;
  };

  int FirstCommandKey() const;
  bool IsCommandKey(int key) const;

  void Press(int key, float velocity);
  void Lift(int key);
  void LearnKey(int key);
  void PressCommandKey(int key);
  void PlayNote(int key, float velocity);
  // Ends what one press of the key started, if anything.
  void EndNote(int key);
  void ForgetNotes();
  // Transposes by the distance of a key from middle C.
  void ChooseTranspose(int key);
  // Returns whether the wheel was moved.
  bool Control(int controller, int value);

  std::atomic<float>* const parameters_;
  UiSnapshot& snapshot_;
  PadRecorder& pads_;
  Engine* engine_ = nullptr;

  // For each key the note it started. The key always ends that note, whatever
  // the transpose is by then.
  StartedNote notes_[kNumKeys];
  int last_key_ = -1;         // that started a note
  int64_t last_key_at_ = -1;  // in samples
  int num_presses_ = 0;

  float wheel_ = 0;
  int transpose_knob_ = 0;
  bool is_choosing_transpose_ = false;  // the third command key is down
  bool is_learning_ = false;
  int learned_key_ = -1;  // until it is lifted
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_MIDI_INPUT_H_
