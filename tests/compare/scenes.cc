#include "scenes.h"

#include <initializer_list>

namespace {

void Down(Player& p, std::initializer_list<int> keys) {
  for (int key : keys) p.NoteOn(key);
}
void Up(Player& p, std::initializer_list<int> keys) {
  for (int key : keys) p.NoteOff(key);
}

void Chord(Player& p) {
  p.Sing(57, 0.5);
  Down(p, {60, 64, 67});
  p.Sing(57, 2);
  Up(p, {60, 64, 67});
  Down(p, {57, 60, 64});
  p.Sing(59, 2);
  Up(p, {57, 60, 64});
  p.Sing(59, 0.5);
  p.Silence(0.5);
  p.Save();
}

void Full(Player& p) {
  p.SetByHost("tune", 1);
  p.SetByHost("justtriads", 1);
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv2on", 1);
  p.SetByHost("iv2delay", 120);
  p.SetByHost("iv2copies", 2);
  p.SetByHost("comp", -24);
  p.SetByHost("drive", 20);
  p.SetByHost("low", 3);
  p.SetByHost("chorddrive", 30);
  p.SetByHost("chordlp", 8000);
  p.SetByHost("chordchorus", 50);
  for (const char* send : {"roomyou", "roommidi", "roomauto", "roompad"}) {
    p.SetByHost(send, 30);
  }
  p.Play(0, true);
  Down(p, {60, 64, 67});
  p.Sing(57, 2);
  p.Click(1);
  p.Sing(57, 1.5);
  Up(p, {60, 64, 67});
  Down(p, {53, 57, 60});
  p.TurnInWindow("width", 90);
  p.Sing(62, 2);
  p.Click(2);
  p.Sing(60, 1);
  Up(p, {53, 57, 60});
  p.Silence(1.5);
  p.Stop();
  p.Silence(0.2);
  p.Save();
}

}  // namespace

const std::vector<Scene>& AllScenes() {
  static const std::vector<Scene> scenes = {
      {"chord", 48000, Chord},
      {"full", 48000, Full},
  };
  return scenes;
}
