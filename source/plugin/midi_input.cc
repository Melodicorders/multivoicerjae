// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/midi_input.h"

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "engine/engine.h"
#include "plugin/pad_recorder.h"
#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {

namespace {

enum Status { kNoteOff = 0x80, kNoteOn = 0x90, kControl = 0xB0, kBend = 0xE0 };

enum Controller {
  kModulationWheel = 1,
  kSustainPedal = 64,
  kSostenutoPedal = 66,
  kAllSoundOff = 120,
  kAllNotesOff = 123
};

}  // namespace

MidiInput::MidiInput(std::atomic<float>* parameters, UiBridge& bridge,
                     PadRecorder& pads)
    : parameters_(parameters), snapshot_(bridge.snapshot), pads_(pads) {
  ForgetNotes();
}

void MidiInput::Reset(Engine& engine) {
  engine_ = &engine;
  Restart();
  last_key_ = -1;
  wheel_ = 0;
  is_learning_ = false;
  learned_key_ = -1;
}

void MidiInput::Restart() {
  ForgetNotes();
  is_choosing_transpose_ = false;
}

bool MidiInput::Receive(uint8_t status, uint8_t first, uint8_t second) {
  first &= 127;
  second &= 127;
  switch (status & 0xF0) {
    case kNoteOn:
      if (second > 0) {
        Press(first, second / 127.f);
      } else {
        Lift(first);
      }
      return false;
    case kNoteOff:
      Lift(first);
      return false;
    case kBend:
      engine_->SetBend(((second << 7 | first) - 8192) / 8192.f * 2);
      return false;
    case kControl:
      return Control(first, second);
    default:
      return false;
  }
}

void MidiInput::SetTransposeKnob(int semitones) {
  if (semitones == transpose_knob_) return;
  transpose_knob_ = semitones;
  pads_.ForgetTranspose();
}

int MidiInput::FirstCommandKey() const {
  return static_cast<int>(
      parameters_[kCatchKey].load(std::memory_order_relaxed) + 0.5f);
}

bool MidiInput::IsCommandKey(int key) const {
  const int command = key - FirstCommandKey();
  return command >= 0 && command < kNumCommandKeys &&
         parameters_[kControlKeys].load(std::memory_order_relaxed) > 0.5f;
}

void MidiInput::Press(int key, float velocity) {
  num_presses_ = (num_presses_ + 1) & 255;
  snapshot_.last_key.store(key + 128 * num_presses_, std::memory_order_relaxed);
  if (is_learning_) {
    LearnKey(key);
  } else if (IsCommandKey(key)) {
    PressCommandKey(key);
  } else if (is_choosing_transpose_) {
    ChooseTranspose(key);
  } else {
    PlayNote(key, velocity);
  }
}

void MidiInput::Lift(int key) {
  if (key == learned_key_) {
    learned_key_ = -1;
  } else if (!IsCommandKey(key)) {
    EndNote(key);
  } else if (key == FirstCommandKey() + 2) {
    is_choosing_transpose_ = false;
  }
}

void MidiInput::LearnKey(int key) {
  is_learning_ = false;
  learned_key_ = key;
  // The other two must fit above it. The window sets the parameter once more,
  // so that the host hears of it.
  const int first = std::min(key, kNumKeys - kNumCommandKeys);
  parameters_[kCatchKey].store(static_cast<float>(first),
                               std::memory_order_relaxed);
  snapshot_.learned_key.store(first, std::memory_order_relaxed);
}

void MidiInput::PressCommandKey(int key) {
  switch (key - FirstCommandKey()) {
    case 0:
      pads_.CatchByKey();
      break;
    case 1:
      pads_.LetGoByKey();
      break;
    default:
      is_choosing_transpose_ = true;
      // A quantised clip may put the other key a hair before this one.
      if (last_key_ >= 0 &&
          engine_->now() - last_key_at_ <
              static_cast<int64_t>(0.03f * engine_->sample_rate())) {
        EndNote(last_key_);
        ChooseTranspose(last_key_);
      }
      break;
  }
}

void MidiInput::PlayNote(int key, float velocity) {
  const int note = key + transpose();
  if (note < 0 || note >= kNumKeys) return;
  StartedNote& started = notes_[key];
  if (started.note != note) {
    while (started.num_presses > 0) EndNote(key);
  }
  started.note = note;
  started.num_presses++;
  last_key_ = key;
  last_key_at_ = engine_->now();
  pads_.NoteOn(note, velocity);
}

void MidiInput::EndNote(int key) {
  StartedNote& started = notes_[key];
  if (started.num_presses == 0) return;
  engine_->NoteOff(started.note);
  started.num_presses--;
}

void MidiInput::ForgetNotes() { std::fill_n(notes_, kNumKeys, StartedNote()); }

void MidiInput::ChooseTranspose(int key) {
  pads_.PlayTranspose(std::clamp(key - FirstCommandKey() - kMiddleC,
                                 -kMaxTranspose, kMaxTranspose));
}

bool MidiInput::Control(int controller, int value) {
  switch (controller) {
    case kModulationWheel:
      wheel_ = value / 127.f;
      return true;
    case kSustainPedal:
    case kSostenutoPedal:
      pads_.SetPedal(value >= 64);
      return false;
    case kAllSoundOff:
    case kAllNotesOff:
      engine_->AllNotesOff();
      Restart();
      return false;
    default:
      return false;
  }
}

}  // namespace multivoicer
