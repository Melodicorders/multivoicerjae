// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/parameters.h"

#include <gtest/gtest.h>

#include <set>
#include <string>

#include "DistrhoDetails.hpp"

namespace multivoicer {
namespace {

TEST(ParametersTest, KeepTheirPlacesInTheSavedFormat) {
  const struct {
    int parameter;
    int place;
    const char* symbol;
  } cases[] = {
      {kSustain, 0, "sustain"},
      {kKey, 16, "key"},
      {kPadLevel, 18, "padlevel"},
      {kCatchAgain, 28, "padagain"},
      {kCatchKey, 41, "keybase"},
      {kInputEffectsOn, 42, "fx"},
      {kInputLowPass, 53, "lp"},
      {kPadEffectsOn, 55, "padfx"},
      {kPadLowPass, 62, "padlp"},
      {AutoVoiceParameter(0, kAutoVoiceOn), 63, "iv1on"},
      {AutoVoiceParameter(1, kAutoVoiceInterval), 68, "iv2int"},
      {AutoVoiceParameter(2, kAutoVoicePan), 73, "iv3pan"},
      {AutoVoiceParameter(5, kAutoVoiceLevel), 86, "iv6lvl"},
      {kAutoOn, 87, "harmon"},
      {kChordEffectsOn, 90, "chordfx"},
      {kChordDriveModel, 98, "chordmodel"},
      {kAutoEffectsOn, 99, "harmfx"},
      {kAutoDriveModel, 107, "harmmodel"},
      {kScaleMask, 110, "scalemask"},
      {kAutoVoiceActive, 112, "iv1act"},
      {kAutoVoiceDelay + 5, 123, "iv6delay"},
      {kReferenceHz, 127, "refhz"},
      {kAutoVoiceCopies, 128, "iv1copies"},
      {kChordChorus, 134, "chordchorus"},
      {kSingerRoom, 137, "roomyou"},
      {kRoomTone, 142, "roomtone"},
  };
  for (const auto& c : cases) {
    SCOPED_TRACE(c.symbol);
    EXPECT_EQ(c.parameter, c.place);
    EXPECT_STREQ(kParameters[c.parameter].symbol, c.symbol);
  }
}

TEST(ParametersTest, HaveNamesAndSymbolsOfTheirOwn) {
  std::set<std::string> names;
  std::set<std::string> symbols;
  for (const ParameterInfo& parameter : kParameters) {
    EXPECT_TRUE(names.insert(parameter.name).second) << parameter.name;
    EXPECT_TRUE(symbols.insert(parameter.symbol).second) << parameter.symbol;
  }
}

TEST(ParametersTest, HaveUsableRanges) {
  for (const ParameterInfo& parameter : kParameters) {
    SCOPED_TRACE(parameter.symbol);
    EXPECT_LT(parameter.lowest, parameter.highest);
    EXPECT_GE(parameter.default_value, parameter.lowest);
    EXPECT_LE(parameter.default_value, parameter.highest);
    if (parameter.hints & DISTRHO_NAMESPACE::kParameterIsLogarithmic) {
      EXPECT_GT(parameter.lowest, 0);
    }
    if (parameter.hints & DISTRHO_NAMESPACE::kParameterIsBoolean) {
      EXPECT_EQ(parameter.lowest, 0);
      EXPECT_EQ(parameter.highest, 1);
    }
  }
}

TEST(ParametersTest, EveryValueOfAChoiceHasAName) {
  int num_choices = 0;
  for (int i = 0; i < kNumParameters; i++) {
    SCOPED_TRACE(kParameters[i].symbol);
    const auto names = ParameterChoices(i);
    if (names.empty()) continue;
    num_choices++;
    EXPECT_EQ(names.size(), kParameters[i].highest - kParameters[i].lowest + 1);
  }
  EXPECT_EQ(num_choices, 13);
  EXPECT_STREQ(ParameterChoices(kKey)[9], "A");
  EXPECT_STREQ(ParameterChoices(kScale)[1], "Major");
  EXPECT_STREQ(ParameterChoices(kPadDriveModel)[1], "Tube");
}

TEST(ParametersTest, TheSongRemembersAllButCommandsAndHabits) {
  const std::set<int> forgotten = {
      kSustain,        kCatchAgain,       kTranspose,           kControlKeys,
      kCatchKey,       kWheelOrder,       kRetiredDetune,       kRetiredFrozen,
      kRetiredPadTone, kRetiredPadDetune, kRetiredSingerEffects};
  for (int i = 0; i < kNumParameters; i++) {
    EXPECT_EQ(IsRemembered(i), forgotten.count(i) == 0)
        << kParameters[i].symbol;
  }
}

}  // namespace
}  // namespace multivoicer
