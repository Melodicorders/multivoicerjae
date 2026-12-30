// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// Plays one scene into the plugin as a host would, and writes down everything
// that comes out.
#ifndef MULTIVOICER_TESTS_COMPARE_PLAYER_H_
#define MULTIVOICER_TESTS_COMPARE_PLAYER_H_

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct SavedState {
  std::string pads;
  std::string moves;
};

class Player {
 public:
  Player(double sample_rate, const std::string& output_dir);
  ~Player();
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  // Audio. Events queued since the last call go into its first block.
  void Sing(float midi_note, double seconds);
  void Silence(double seconds);
  void Input(double seconds, const std::function<void(float&, float&)>& source);

  // MIDI, at a sample offset within the next block.
  void NoteOn(int key, float velocity = 0.8f, int offset = 0);
  void NoteOff(int key, int offset = 0);
  void Control(int controller, int value);
  void Bend(float amount);  // -1 to 1

  // Parameters are named by their symbol, e.g. "comp".
  void SetByHost(const char* symbol, float value);
  void TurnInWindow(const char* symbol, float value);
  float Get(const char* symbol) const;
  int NumParameters() const;
  std::string Symbol(int index) const;
  float Minimum(const char* symbol) const;
  float Maximum(const char* symbol) const;
  float Default(const char* symbol) const;

  void Click(int command);
  void ForgetSong();

  // Transport.
  void Play(double song_seconds, bool recording);
  void Stop();
  void SetOffline(bool offline);
  void SetBlockSize(int frames);
  void SetSampleRate(double sample_rate);
  void Restart();

  void LoadProgram(int program);
  SavedState Save();
  void Load(const SavedState& state);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

#endif  // MULTIVOICER_TESTS_COMPARE_PLAYER_H_
