#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

#include "DistrhoPlugin.hpp"
#include "music/scale.h"
#include "plugin/parameters.h"
#include "plugin/presets.h"
#include "plugin/version.h"
START_NAMESPACE_DISTRHO
// Until the window is refactored too, its code and this file use these names
// without their namespace.
using namespace multivoicer;
// Three neighbouring keys, by default the lowest of a piano, too low to sing,
// are commands. Being notes, they are recorded with the performance, to the
// sample, and so survive an export. First (A0): catch. Second: let go. Third
// held + a key: transpose by that key's distance from middle C, which is 39
// above the first. A keyboard with a transpose of its own sends A0 as another
// note, so the first key can be taught (kCatchKey), and all else is measured
// from it
static constexpr int kMiddle = 39;
// What the window draws. Written once per block by the audio thread, read by
// the window; relaxed atomics, no locks.
static constexpr int kDots = 96 + 3 * kNumAutoVoices;
struct Snapshot {
  struct V {
    std::atomic<float> pitch{0}, pan{0}, level{0};
    std::atomic<int> state{0};
  } v[kDots];  // 48 live, 48 of the pad, 6 x 3 of the harmonizer: voice i's
               // copy c at 96+i+6c. state: 0 off, 1 live, 2 pad, 3 pad waiting
               // for a vowel, 4 harmonizer
  std::atomic<float> sung{0}, wheel{0}, fixed{0}, press{0}, ess{0},
      meter[5] =
          {};  // fixed: how far the singer's pitch is being moved, cents.
               // press, ess: dB taken off by the compressor and the de-esser.
               // meter: microphone, singer, chord, harmonizer, pad. heard: the
               // last key, exactly as the keyboard sent it, + 128 x a count
  std::atomic<int> sustained{0}, engaged{0}, padState{0}, offset{0},
      choosing{0}, root{-1}, third{4}, note{0}, learnt{-1}, learning{0},
      heard{-1}, saved{0}, recording{0};
  std::atomic<uint32_t> seq{0};
  // the song memory. rules: the settings are the song's, and v holds them, not
  // the parameters. taken: the last turn of the window that v knows of. marked:
  // it changes in the song. moves: how many changes, a ride as one
  struct S {
    std::atomic<float> v{0};
    std::atomic<uint32_t> taken{0};
    std::atomic<bool> marked{false};
  } now[kNumParameters];
  std::atomic<int> moves{0};
  std::atomic<bool> rules{false}, full{false};
};
class MvPlugin : public Plugin {
 public:
  Snapshot snap;
  std::atomic<int> uiCommand{
      0}; /* from the window: 1 catch, 2 let go, 3 the Transpose knob was
             touched, 4 catch again, 5 empty the pad track, 6 learn the catch
             key, 7 never mind */
  std::atomic<bool> forgetSong{
      false}; /* empty the song memory and keep what the window last told of
                 every setting; apart from the others, so that none overwrites
                 it */
  // a setting turned in the window, told directly: the way through the host
  // does not say who turned it. n goes up at each turn, and the latest one
  // counts Its last LOG values are kept, to know them again when the host hands
  // them back
  static constexpr int LOG = 256;
  struct Mail {
    std::atomic<float> x{0}, log[LOG] = {};
    std::atomic<uint32_t> n{0};
  } mail[kNumParameters];
  std::atomic<uint32_t> mails{0};
  void post(int i, float x) {
    mail[i].log[mail[i].n.load(std::memory_order_relaxed) % LOG].store(
        x, std::memory_order_relaxed);
    mail[i].x.store(x, std::memory_order_relaxed);
    mail[i].n.fetch_add(1, std::memory_order_release);
    mails.fetch_add(1, std::memory_order_release);
  }
  MvPlugin() : Plugin(kNumParameters, kNumPresets, 2) {}
};
END_NAMESPACE_DISTRHO
