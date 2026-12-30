#pragma once
// The pad track. MIDI carries transitions; whether a pad is ringing depends on
// every one before it, so a song started in the middle has lost it. This
// second, internal track stores the state instead: a catch is committed iff it
// succeeded, with its vowel, chord and effects, at its place in the song.
//   Click entries have no other record. The pad track plays them.
//   Host entries mirror an A0, a pedal or automation that the host itself plays
//   back. They keep the sound for starts after that point, and lapse if the
//   note is gone.
//   A catch without a key waits for its chord, and only the chord makes a pad.
//   So it is two entries: the older pad let go at the catch, and the catch
//   where the chord came in. Both have the value 1. A click that waits for the
//   voice is filed the same way; an A0 is not, since on playback it waits for
//   the voice again.
// The audio thread only ever try-locks. The main thread holds the lock for a
// memcpy, when a project is saved or loaded.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "dsp/effects_strip.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/just_intonation.h"
struct PadTrack {
  static constexpr int MAXE = 1024, NS = 96, NF = 31, NF3 = 27;
  enum Kind : uint8_t { Catch = 1, LetGo = 2, Transpose = 3 };
  enum Src : uint8_t { Host = 0, Click = 1 };
  struct E {
    double t;
    uint32_t pass;
    int shot;
    uint8_t kind, src;
    int8_t value;
  };
  std::mutex m;
  E e[MAXE];
  int n = 0;
  multivoicer::PadSnapshot shot[NS];
  PadTrack() {
    for (auto& s : shot) s.is_used = false;
  }
  void erase(int i) {
    if (e[i].shot >= 0) shot[e[i].shot].is_used = false;
    for (; i + 1 < n; i++) e[i] = e[i + 1];
    n--;
  }
  void clear() {
    while (n) erase(n - 1);
  }
  int catches() const {
    int c = 0;
    for (int i = 0; i < n; i++) c += e[i].kind == Catch;
    return c;
  }
  int find(double t, int kind, int src, double tol) const {
    int b = -1;
    for (int i = 0; i < n; i++)
      if (e[i].kind == kind && e[i].src == src &&
          std::fabs(e[i].t - t) <= tol &&
          (b < 0 || std::fabs(e[i].t - t) < std::fabs(e[b].t - t)))
        b = i;
    return b;
  }
  int before(double t, bool pad) const {
    int b = -1;
    for (int i = 0; i < n && e[i].t < t; i++)
      if ((e[i].kind == Transpose) != pad) b = i;
    return b;
  }
  int insert(double t, uint8_t kind, uint8_t src, int value, uint32_t pass) {
    if (n == MAXE) {
      int k = 0;
      while (k < n && e[k].src != Host) k++;
      if (k == n) return -1;
      erase(k);
    }
    int i = n;
    while (i > 0 && e[i - 1].t > t) {
      e[i] = e[i - 1];
      i--;
    }
    e[i] = {t, pass, -1, kind, src, (int8_t)value};
    n++;
    return i;
  }
  int room(double t) {
    for (int i = 0; i < NS; i++)
      if (!shot[i].is_used) return i;
    int b = -1;
    for (int i = 0; i < n; i++)
      if (e[i].shot >= 0 && e[i].src == Host &&
          (b < 0 || std::fabs(e[i].t - t) > std::fabs(e[b].t - t)))
        b = i;
    if (b < 0) return -1;
    const int s = e[b].shot;
    erase(b);
    return s;
  }  // full: the farthest mirrored one gives way; clicks never do
  // ---- the project file
  void copyTo(PadTrack& o) const {
    o.n = n;
    std::memcpy(o.e, e, sizeof(E) * n);
    for (int i = 0; i < NS; i++) {
      o.shot[i].is_used = shot[i].is_used;
      if (shot[i].is_used)
        std::memcpy(&o.shot[i], &shot[i],
                    offsetof(multivoicer::PadSnapshot, samples) +
                        sizeof(int16_t) * shot[i].num_samples);
    }
  }
  std::vector<uint8_t> pack() const {
    std::vector<uint8_t> b;
    auto put = [&](const void* p, size_t z) {
      const uint8_t* q = (const uint8_t*)p;
      b.insert(b.end(), q, q + z);
    };
    auto I = [&](int32_t x) { put(&x, 4); };
    put("MVP4", 4);
    I(n);
    for (int i = 0; i < n; i++) {
      put(&e[i].t, 8);
      b.push_back(e[i].kind);
      b.push_back(e[i].src);
      b.push_back((uint8_t)e[i].value);
      b.push_back(e[i].shot >= 0);
      if (e[i].shot < 0) continue;
      const multivoicer::PadSnapshot& s = shot[e[i].shot];
      put(&s.sample_rate, 4);
      put(&s.scale, 4);
      I(s.num_samples);
      I(s.num_periods);
      I(s.num_notes);
      I(s.triad.root);
      I(static_cast<int>(s.triad.third));
      const multivoicer::EffectsSettings &x = s.sound.effects,
                                         &y = s.sound.auto_effects;
      const float f[NF] = {s.sound.gain,
                           s.sound.drift_cents,
                           s.sound.vibrato,
                           s.sound.formant_semitones,
                           s.sound.bend,
                           s.sound.pan.width,
                           s.sound.pan.start_note,
                           s.sound.pan.floor,
                           s.sound.pan.slope,
                           x.high_pass_hz,
                           x.drive_percent,
                           x.low_boost_hz,
                           x.low_boost_db,
                           x.high_boost_hz,
                           x.high_boost_db,
                           x.low_pass_hz,
                           x.trim,
                           s.sound.auto_gain,
                           s.sound.auto_formant_semitones,
                           y.high_pass_hz,
                           y.drive_percent,
                           y.low_boost_hz,
                           y.low_boost_db,
                           y.high_boost_hz,
                           y.high_boost_db,
                           y.low_pass_hz,
                           y.trim,
                           x.chorus,
                           y.chorus,
                           s.sound.room_send,
                           s.sound.auto_room_send};
      put(f, 4 * NF);
      I(s.sound.copies);
      I(static_cast<int>(s.sound.pan.mode));
      I(x.enabled | y.enabled << 1 | static_cast<int>(x.drive_model) << 2 |
        static_cast<int>(y.drive_model) << 4 | s.is_version_3 << 6);
      for (int k = 0; k < s.num_notes; k++) {
        const auto& v = s.notes[k];
        I(v.key);
        I(v.copy);
        I(v.copies);
        I(v.side);
        I(v.group);
        I(v.is_just);
        I(v.is_auto);
        const float g[8] = {v.level,          v.target,       v.spread,
                            v.formant_offset, v.glide_factor, v.vowel_home,
                            v.just_target,    v.auto_pan};
        put(g, 32);
      }
      put(s.place, 4 * s.num_periods);
      put(s.length, 4 * s.num_periods);
      put(s.gain, 4 * s.num_periods);
      put(s.pitch_offset, 4 * s.num_periods);
      put(s.samples, 2 * s.num_samples);
    }
    return b;
  }
  // A project file is outside data: every size is checked, and anything odd
  // leaves the track empty
  bool unpack(const uint8_t* p, size_t z) {
    clear();
    size_t q = 0;
    auto get = [&](void* d, size_t k) {
      if (z - q < k) return false;
      std::memcpy(d, p + q, k);
      q += k;
      return true;
    };
    auto fin = [](const float* f, int k, float lim) {
      for (int i = 0; i < k; i++) {
        uint32_t b;
        std::memcpy(&b, f + i, 4);
        if ((b & 0x7F800000u) == 0x7F800000u || std::fabs(f[i]) > lim)
          return false;
      }
      return true;
    };
    char h[4];
    int32_t N;
    if (!get(h, 4) ||
        (std::memcmp(h, "MVP1", 4) && std::memcmp(h, "MVP3", 4) &&
         std::memcmp(h, "MVP4", 4)) ||
        !get(&N, 4) || N < 0 || N > MAXE)
      return false;
    const bool old = h[3] == '1';
    const int nf = old ? 10 : h[3] == '3' ? NF3 : NF;
    int ns = 0;
    double last = -1e9;  // MVP1: pads caught by the first 0.0.1. Its tone
                         // becomes a low-pass, its width a straight pan line
                         // from A2; its detune is dropped. MVP3: caught before
                         // there were a chorus and a room, so without them
    for (int i = 0; i < N; i++) {
      E x;
      uint8_t has;
      x.pass = 0;
      x.shot = -1;
      uint8_t val;
      if (!get(&x.t, 8) || !get(&x.kind, 1) || !get(&x.src, 1) ||
          !get(&val, 1) || !get(&has, 1))
        return clear(), false;
      x.value = (int8_t)val;
      uint64_t tb;
      std::memcpy(&tb, &x.t, 8);
      if ((tb & 0x7FF0000000000000ull) == 0x7FF0000000000000ull || x.t < last ||
          x.t > 1e7 || x.kind < 1 || x.kind > 3 || x.src > 1 || has > 1 ||
          (has != 0) != (x.kind == Catch) || std::abs((int)x.value) > 24)
        return clear(), false;
      last = x.t;
      if (has) {
        if (ns == NS) return clear(), false;
        multivoicer::PadSnapshot& s = shot[ns];
        float f[NF] = {};
        int32_t a[5], u[3] = {1, 0, 1};
        if (!get(&s.sample_rate, 4) || !get(&s.scale, 4) || !get(a, 20) ||
            !get(f, 4 * nf) || !get(u, old ? 4 : 12))
          return clear(), false;
        if (!fin(&s.sample_rate, 1, 4e5f) || s.sample_rate < 4000 ||
            !fin(&s.scale, 1, 1) || a[0] < 16 ||
            a[0] > multivoicer::PadSnapshot::kMaxSamples || a[1] < 4 ||
            a[1] > multivoicer::Vowel::kMaxPeriods || a[2] < 0 ||
            a[2] > multivoicer::VoiceGroup::kMaxVoices || a[3] < -1 ||
            a[3] > 11 || (a[3] >= 0 && (a[4] < 3 || a[4] > 4)) ||
            !fin(f, nf, 1e5f) || u[0] < 1 || u[0] > 3 || u[1] < 0 || u[1] > 2)
          return clear(), false;
        s.num_samples = a[0];
        s.num_periods = a[1];
        s.num_notes = a[2];
        s.triad.root = a[3];
        s.triad.third = static_cast<multivoicer::Third>(a[4]);
        auto C = [](float x, float lo, float hi) {
          return std::clamp(x, lo, hi);
        };
        multivoicer::LayerSound& F = s.sound;
        F = multivoicer::LayerSound();
        F.effects = F.auto_effects = multivoicer::EffectsSettings();
        F.auto_gain = 0.9f;
        F.auto_formant_semitones = 0;
        s.is_version_3 = true;
        if (old) {
          F.gain = f[4];
          F.drift_cents = f[6];
          F.vibrato = f[7];
          F.formant_semitones = f[8];
          F.bend = f[9];
          F.pan.mode = multivoicer::PanMode::kCustom;
          F.pan.start_note = 45;
          F.pan.floor = 0;
          F.pan.slope = C(f[3], 0, 1) / 36;
          const float t = C(f[2], 0, 1);
          F.effects.low_pass_hz = t > 0.95f ? 20000 : 250 * std::pow(72.f, t);
        } else {
          F.gain = f[0];
          F.drift_cents = f[1];
          F.vibrato = f[2];
          F.formant_semitones = f[3];
          F.bend = f[4];
          F.pan.mode = static_cast<multivoicer::PanMode>(u[1]);
          F.pan.width = C(f[5], 0, 1);
          F.pan.start_note = C(f[6], 0, 127);
          F.pan.floor = C(f[7], 0, 1);
          F.pan.slope = C(f[8], 0, 1);
          const int m = u[2];
          if (m < 0 || m > 127 || (m >> 2 & 3) > 2 || (m >> 4 & 3) > 2)
            return clear(), false;
          auto G = [&](multivoicer::EffectsSettings& x, const float* q) {
            x.high_pass_hz = C(q[0], 20, 1000);
            x.drive_percent = C(q[1], 0, 100);
            x.low_boost_hz = C(q[2], 60, 600);
            x.low_boost_db = C(q[3], -12, 12);
            x.high_boost_hz = C(q[4], 1500, 12000);
            x.high_boost_db = C(q[5], -12, 12);
            x.low_pass_hz = C(q[6], 200, 20000);
            x.trim = C(q[7], 0, 16);
          };
          G(F.effects, f + 9);
          F.auto_gain = C(f[17], 0, 8);
          F.auto_formant_semitones = C(f[18], -24, 24);
          G(F.auto_effects, f + 19);
          F.effects.chorus = C(f[27], 0, 1);
          F.auto_effects.chorus = C(f[28], 0, 1);
          F.room_send = C(f[29], 0, 1);
          F.auto_room_send = C(f[30], 0, 1);
          F.effects.enabled = m & 1;
          F.auto_effects.enabled = m >> 1 & 1;
          F.effects.drive_model =
              static_cast<multivoicer::DriveModel>(m >> 2 & 3);
          F.auto_effects.drive_model =
              static_cast<multivoicer::DriveModel>(m >> 4 & 3);
          s.is_version_3 = nf != NF || m >> 6;
        }
        F.copies = u[0];
        F.gain = C(F.gain, 0, 8);
        F.drift_cents = C(F.drift_cents, 0, 100);
        F.vibrato = C(F.vibrato, 0, 2);
        F.formant_semitones = C(F.formant_semitones, -24, 24);
        F.bend = C(F.bend, -24, 24);
        for (int k = 0; k < s.num_notes; k++) {
          int32_t w[7] = {0};
          float g[8] = {0};
          if (!get(w, old ? 24 : 28) || !get(g, old ? 28 : 32) || w[0] < 0 ||
              w[0] > 127 || w[1] < 0 || w[1] > 2 || w[2] < 1 || w[2] > 3 ||
              w[1] >= w[2] || std::abs(w[3]) != 1 || !fin(g, 8, 200) ||
              g[1] < 0 || g[1] > 127)
            return clear(), false;
          const float pos = old ? (w[2] > 1 ? 2.f * w[1] / (w[2] - 1) - 1 : 0)
                                : C(g[2], -1, 1);
          s.notes[k] = {
              w[0],          w[1], w[2],      w[3],           w[4],
              C(g[0], 0, 8), g[1], pos,       C(g[3], -1, 1), C(g[4], 0.5f, 2),
              C(g[5], 0, 1), g[6], w[5] != 0, w[6] != 0,      C(g[7], -1, 1)};
        }
        if (!get(s.place, 4 * s.num_periods) ||
            !get(s.length, 4 * s.num_periods) ||
            !get(s.gain, 4 * s.num_periods) ||
            !get(s.pitch_offset, 4 * s.num_periods) ||
            !get(s.samples, 2 * s.num_samples) ||
            !fin(s.place, s.num_periods, 1e6f) ||
            !fin(s.length, s.num_periods, 1e5f) ||
            !fin(s.gain, s.num_periods, 1e5f) ||
            !fin(s.pitch_offset, s.num_periods, 1))
          return clear(), false;
        for (int k = 0; k < s.num_periods; k++)
          if (s.place[k] < 0 || s.place[k] >= s.num_samples || s.length[k] < 4)
            return clear(), false;
        s.is_used = true;
        x.shot = ns++;
      }
      e[n++] = x;
    }
    return true;
  }
};
