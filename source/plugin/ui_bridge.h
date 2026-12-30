// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// What the plugin and its window tell each other directly, past the host. The
// two run on different threads, so all of it is atomic and nothing locks.
#ifndef MULTIVOICER_PLUGIN_UI_BRIDGE_H_
#define MULTIVOICER_PLUGIN_UI_BRIDGE_H_

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "engine/voice_group.h"
#include "plugin/parameters.h"

namespace multivoicer {

// What a voice is drawn as.
enum DisplayState {
  kVoiceOff = 0,
  kVoiceOfChord = 1,
  kVoiceOfPad = 2,
  kVoiceOfWaitingPad = 3,  // the pad has no vowel yet
  kVoiceIsAutomatic = 4
};

// What the window draws. The audio thread writes it once per block.
struct UiSnapshot {
  // The voices: those of the chord, then those of the pad, then copy c of
  // automatic voice i at kFirstAutoVoice + i + c * kNumAutoVoices.
  static constexpr int kFirstPadVoice = VoiceGroup::kMaxVoices;
  static constexpr int kFirstAutoVoice = 2 * VoiceGroup::kMaxVoices;
  static constexpr int kNumVoices = kFirstAutoVoice + 3 * kNumAutoVoices;

  struct Voice {
    std::atomic<float> pitch{0};  // MIDI note
    std::atomic<float> pan{0};
    std::atomic<float> level{0};
    std::atomic<int> state{kVoiceOff};
  };

  // A setting as the song has it.
  struct Setting {
    std::atomic<float> value{0};
    // The last turn of the window that `value` knows of, see TurnMailbox.
    std::atomic<uint32_t> last_turn{0};
    std::atomic<bool> has_changes{false};
  };

  Voice voices[kNumVoices];
  std::atomic<float> singer_note{0};  // MIDI note, 0 if there is no pitch
  std::atomic<float> wheel{0};
  std::atomic<float> correction_cents{0};
  std::atomic<float> compressor_db{0};  // taken off
  std::atomic<float> de_esser_db{0};    // taken off
  std::atomic<float> meters[5] = {};    // see Engine::Part

  std::atomic<int> num_pad_notes{0};
  std::atomic<bool> is_pad_on{false};
  std::atomic<int> pad_state{0};  // PadState
  std::atomic<int> transpose{0};
  std::atomic<bool> is_choosing_transpose{false};
  std::atomic<int> triad_root{-1};
  std::atomic<int> triad_third{4};
  std::atomic<int> tuned_note{0};
  // A new catch key, for the window to tell the host, or -1.
  std::atomic<int> learned_key{-1};
  std::atomic<bool> is_learning{false};
  // The last key as the keyboard sent it, plus 128 times a count, so that a
  // key that is repeated shows.
  std::atomic<int> last_key{-1};
  std::atomic<int> num_catches{0};
  std::atomic<bool> is_recording{false};
  std::atomic<uint32_t> num_blocks{0};

  // The song memory. If it is active the settings are those here, not the
  // parameters.
  Setting settings[kNumParameters];
  std::atomic<int> num_moves{0};
  std::atomic<bool> is_song_active{false};
  std::atomic<bool> is_song_full{false};
};

enum class UiCommand {
  kNone = 0,
  kCatch = 1,
  kLetGo = 2,
  kUseTransposeKnob = 3,  // not the transpose that was played
  kCatchAgain = 4,
  kClearPadTrack = 5,
  kLearnCatchKey = 6,
  kStopLearning = 7
};

// The settings that were turned in the window. The host hands them on too, but
// does not say who turned them. The window writes and the audio thread reads.
class TurnMailbox {
 public:
  static constexpr int kNumRemembered = 256;

  void Post(int parameter, float value) {
    Slot& slot = slots_[parameter];
    const uint32_t count = slot.count.load(std::memory_order_relaxed);
    slot.recent[count % kNumRemembered].store(value, std::memory_order_relaxed);
    slot.latest.store(value, std::memory_order_relaxed);
    slot.count.fetch_add(1, std::memory_order_release);
    total_.fetch_add(1, std::memory_order_release);
  }

  // Return how often all parameters, or one, were turned.
  uint32_t total() const { return total_.load(std::memory_order_acquire); }
  uint32_t Count(int parameter) const {
    return slots_[parameter].count.load(std::memory_order_acquire);
  }

  // Returns the latest value, which is at least as new as the last Count().
  float Latest(int parameter) const {
    return slots_[parameter].latest.load(std::memory_order_relaxed);
  }

  // Returns whether one of the last kNumRemembered values was this one, or not
  // further than `tolerance` from it.
  bool Remembers(int parameter, float value, float tolerance) const {
    const Slot& slot = slots_[parameter];
    const int count =
        std::min(static_cast<int>(Count(parameter)), kNumRemembered);
    for (int i = 0; i < count; i++) {
      const float recent = slot.recent[i].load(std::memory_order_relaxed);
      if (std::fabs(value - recent) <= tolerance) return true;
    }
    return false;
  }

 private:
  struct Slot {
    std::atomic<float> latest{0};
    std::atomic<float> recent[kNumRemembered] = {};
    std::atomic<uint32_t> count{0};
  };

  Slot slots_[kNumParameters];
  std::atomic<uint32_t> total_{0};
};

struct UiBridge {
  UiSnapshot snapshot;
  std::atomic<UiCommand> command{UiCommand::kNone};
  // Asks to empty the song memory, and to keep the settings that the window
  // posted last. Not a command, so that no command can overwrite it.
  std::atomic<bool> forget_song{false};
  TurnMailbox turns;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_UI_BRIDGE_H_
