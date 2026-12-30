// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// The only test code that reaches into the plugin: what the window sends it and
// reads from it does not pass through the host interface.
#ifndef MULTIVOICER_TESTS_COMPARE_WINDOW_LINK_H_
#define MULTIVOICER_TESTS_COMPARE_WINDOW_LINK_H_

#include <atomic>
#include <cstdint>
#include <cstring>

#include "DistrhoPluginInternal.hpp"
#include "Shared.hpp"

class WindowLink {
 public:
  explicit WindowLink(void* instance)
      : plugin_(static_cast<DISTRHO_NAMESPACE::MvPlugin*>(
            static_cast<DISTRHO_NAMESPACE::Plugin*>(instance))) {}

  // 1 catch, 2 let go, 3 transpose knob touched, 4 catch again, 5 empty the pad
  // track, 6 learn the catch key, 7 stop learning.
  void Click(int command) {
    plugin_->bridge().command.store(
        static_cast<multivoicer::UiCommand>(command));
  }

  void ForgetSong() { plugin_->bridge().forget_song.store(true); }

  // What the window does besides telling the host.
  void Turn(int parameter, float value) {
    if (DISTRHO_NAMESPACE::IsRemembered(parameter)) {
      plugin_->bridge().turns.Post(parameter, value);
    }
  }

  // Everything the window is sent to draw, as one number.
  uint64_t SnapshotHash() const {
    uint64_t hash = 1469598103934665603ull;
    const auto add = [&hash](const auto& atomic) {
      const auto value = atomic.load();
      unsigned char bytes[sizeof value];
      std::memcpy(bytes, &value, sizeof value);
      for (unsigned char byte : bytes) hash = (hash ^ byte) * 1099511628211ull;
    };
    const auto& s = plugin_->bridge().snapshot;
    for (const auto& v : s.voices) {
      add(v.pitch);
      add(v.pan);
      add(v.level);
      add(v.state);
    }
    add(s.singer_note);
    add(s.wheel);
    add(s.correction_cents);
    add(s.compressor_db);
    add(s.de_esser_db);
    for (const auto& meter : s.meters) add(meter);
    add(s.num_pad_notes);
    add(AsInt(s.is_pad_on));
    add(s.pad_state);
    add(s.transpose);
    add(AsInt(s.is_choosing_transpose));
    add(s.triad_root);
    add(s.triad_third);
    add(s.tuned_note);
    add(s.learned_key);
    add(AsInt(s.is_learning));
    add(s.last_key);
    add(s.num_catches);
    add(AsInt(s.is_recording));
    add(s.num_blocks);
    for (const auto& now : s.settings) {
      add(now.value);
      add(now.last_turn);
      add(now.has_changes);
    }
    add(s.num_moves);
    add(s.is_song_active);
    add(s.is_song_full);
    return hash;
  }

 private:
  // The reference version has a number for each of these.
  static std::atomic<int> AsInt(const std::atomic<bool>& flag) {
    return std::atomic<int>(flag.load());
  }

  DISTRHO_NAMESPACE::MvPlugin* plugin_;
};

#endif  // MULTIVOICER_TESTS_COMPARE_WINDOW_LINK_H_
