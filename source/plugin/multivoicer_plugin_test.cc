// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/multivoicer_plugin.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "DistrhoPluginInternal.hpp"
#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {
namespace {

constexpr uint32_t kBlockSize = 480;  // 10 ms

// DPF's side of the host reads these while it makes the plugin.
struct HostSettings {
  HostSettings() {
    DISTRHO_NAMESPACE::d_nextBufferSize = kBlockSize;
    DISTRHO_NAMESPACE::d_nextSampleRate = 48000;
  }
};

// Drives the plugin as a host does. The sound itself is compared with the
// reference in tests/compare.
class MultivoicerPluginTest : public testing::Test {
 protected:
  MultivoicerPluginTest() { host_.activate(); }

  void Run(const std::vector<DISTRHO_NAMESPACE::MidiEvent>& events = {}) {
    const std::vector<float> silence(kBlockSize);
    std::vector<float> left(kBlockSize);
    std::vector<float> right(kBlockSize);
    const float* inputs[] = {silence.data(), silence.data()};
    float* outputs[] = {left.data(), right.data()};
    host_.setTimePosition(position_);
    host_.run(inputs, outputs, kBlockSize, events.data(),
              static_cast<uint32_t>(events.size()));
    if (position_.playing) position_.frame += kBlockSize;
  }

  // Runs a block with a pressed key, and returns whether it sounds after it.
  bool PlaysNote(uint32_t frame, uint32_t size) {
    DISTRHO_NAMESPACE::MidiEvent event{};
    event.frame = frame;
    event.size = size;
    event.data[0] = 0x90;
    event.data[1] = 60;
    event.data[2] = 100;
    Run({event});
    Run();
    const UiSnapshot& shown = plugin().bridge().snapshot;
    return std::any_of(
        shown.voices, shown.voices + UiSnapshot::kFirstPadVoice,
        [](const UiSnapshot::Voice& v) { return v.state == kVoiceOfChord; });
  }

  // Returns a song memory in which one setting was turned.
  std::string RecordSongMemory() {
    position_.playing = true;
    plugin().hostIsRecording = true;
    for (int i = 0; i < 20; i++) {
      host_.setParameterValue(kFormant, 0.1f * static_cast<float>(i));
      Run();
    }
    position_.playing = false;
    plugin().hostIsRecording = false;
    Run();
    return host_.getStateValue("moves").buffer();
  }

  MultivoicerPlugin& plugin() {
    return *static_cast<MultivoicerPlugin*>(
        static_cast<DISTRHO_NAMESPACE::Plugin*>(host_.getInstancePointer()));
  }

  const HostSettings settings_;
  DISTRHO_NAMESPACE::PluginExporter host_{nullptr, nullptr, nullptr, nullptr};
  DISTRHO_NAMESPACE::TimePosition position_;
};

TEST_F(MultivoicerPluginTest, KeepsParametersInTheirRange) {
  const float highest = kParameters[kFormant].highest;
  host_.setParameterValue(kFormant, highest + 1);
  EXPECT_EQ(host_.getParameterValue(kFormant), highest);
  host_.setParameterValue(kFormant, 1);
  for (float broken : {std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::infinity(), -1e7f}) {
    SCOPED_TRACE(broken);
    host_.setParameterValue(kFormant, broken);
    EXPECT_EQ(host_.getParameterValue(kFormant), 1);
  }
}

TEST_F(MultivoicerPluginTest, ChoicesAllowNothingBetween) {
  const auto& choices = host_.getParameterEnumValues(kKey);
  ASSERT_EQ(choices.count, 12);
  EXPECT_TRUE(choices.restrictedMode);
  EXPECT_EQ(choices.values[11].value, 11);
  EXPECT_STREQ(choices.values[11].label, "B");
  EXPECT_EQ(host_.getParameterEnumValues(kFormant).count, 0);
}

TEST_F(MultivoicerPluginTest, AProjectWithoutASongMemoryForgetsTheLastOne) {
  const std::string memory = RecordSongMemory();
  ASSERT_GT(memory.size(), 10);
  host_.setState("moves", memory.c_str());
  host_.setState("pads", "-");
  Run();
  EXPECT_GT(host_.getStateValue("moves").length(), 10);
  host_.setState("pads", "-");
  Run();
  EXPECT_STREQ(host_.getStateValue("moves"), "-");
}

TEST_F(MultivoicerPluginTest, PlaysEventsPastTheEndOfTheBlock) {
  EXPECT_TRUE(PlaysNote(kBlockSize + 5, 3));
}

TEST_F(MultivoicerPluginTest, IgnoresLongAndEmptyEvents) {
  EXPECT_FALSE(PlaysNote(0, 0));
  EXPECT_FALSE(PlaysNote(0, 4));
  EXPECT_TRUE(PlaysNote(0, 3));
}

TEST_F(MultivoicerPluginTest, RecordsOnlyWhileTheSongPlays) {
  plugin().hostIsRecording = true;
  Run();
  EXPECT_FALSE(plugin().bridge().snapshot.is_recording);
  position_.playing = true;
  Run();
  EXPECT_TRUE(plugin().bridge().snapshot.is_recording);
}

}  // namespace
}  // namespace multivoicer
