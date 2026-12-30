// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// window_link.h for the reference version, whose names no longer change.
//
// The only test code that reaches into the plugin: what the window sends it and
// reads from it does not pass through the host interface.
#ifndef MULTIVOICER_TESTS_COMPARE_REFERENCE_WINDOW_LINK_H_
#define MULTIVOICER_TESTS_COMPARE_REFERENCE_WINDOW_LINK_H_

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
  void Click(int command) { plugin_->uiCommand.store(command); }

  void ForgetSong() { plugin_->forgetSong.store(true); }

  // What the window does besides telling the host.
  void Turn(int parameter, float value) {
    if (DISTRHO_NAMESPACE::remembered(parameter)) {
      plugin_->post(parameter, value);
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
    const auto& s = plugin_->snap;
    for (const auto& v : s.v) {
      add(v.pitch);
      add(v.pan);
      add(v.level);
      add(v.state);
    }
    add(s.sung);
    add(s.wheel);
    add(s.fixed);
    add(s.press);
    add(s.ess);
    for (const auto& meter : s.meter) add(meter);
    add(s.sustained);
    add(s.engaged);
    add(s.padState);
    add(s.offset);
    add(s.choosing);
    add(s.root);
    add(s.third);
    add(s.note);
    add(s.learnt);
    add(s.learning);
    add(s.heard);
    add(s.saved);
    add(s.recording);
    add(s.seq);
    for (const auto& now : s.now) {
      add(now.v);
      add(now.taken);
      add(now.marked);
    }
    add(s.moves);
    add(s.rules);
    add(s.full);
    return hash;
  }

 private:
  DISTRHO_NAMESPACE::MvPlugin* plugin_;
};

#endif  // MULTIVOICER_TESTS_COMPARE_REFERENCE_WINDOW_LINK_H_
