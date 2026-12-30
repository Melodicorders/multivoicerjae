// One room for everything that is sent to it. run() gives the wet sound alone;
// the caller adds it to the dry one. Low cut 120 Hz and a low-pass that follows
// tone, 14 ms of pre-delay, six allpass diffusers a side, then eight delay
// lines, each with an allpass in its loop, that feed one another through a
// Hadamard matrix (Jot 1991; Schroeder 1962). The matrix and the allpasses keep
// all energy. What makes the sound fall is one filter on each of the 28 delays,
// which takes from it what the time it spent there calls for: 60 dB in `decay`
// seconds at 1 kHz, faster above. So every part of the sound falls alike, the
// diffusers' too, and at any decay. Lengths and gains come from a search over
// 2500 rooms for a late tail as even as noise, an echo density of 0.9 within
// 100 ms, and equal loudness left and right. All are primes in samples and
// never change while it runs, hence no bend in pitch. Nothing is modulated. A
// new setting glides there in about 0.2 s. Loudness is evened out over decay at
// the way in, so that what rings already does not jump. Call set() before the
// first run() after prepare() or clear(), which leave decay 2 s, tone 0.5. As
// long as nothing has sounded a setting holds at once. ringing() false: nothing
// above -120 dBFS can still come. The caller may then stop calling run(), and
// must clear() before going on. If it goes on calling, silence gives exact
// zeros for next to nothing. What is not finite would stay in the loops until
// clear(): keep it out. 1.8 MB: never put one on the stack.
#pragma once
#include <cstdint>

#include "Chain.hpp"
struct Room {
  static constexpr int
      NL = 1 << 15,
      NA = 1 << 14, ND = 1 << 12,
      D = 28;  // frames of the rings: the longest line is 154 ms, its allpass
               // 74, a diffuser 20, at 192 kHz; above that the room shrinks,
               // but not its decay. D: delays in all, 8 lines, 8 allpasses, 6
               // diffusers left, 6 right
  static constexpr float MS[D] = {
      81.83f, 108.32f, 139.99f, 126.52f, 88.46f, 154.17f, 101.15f,
      75.71f, 33.43f,  63.16f,  72.01f,  38.98f, 51.63f,  74.17f,
      28.01f, 46.16f,  3.15f,   4.52f,   8.11f,  9.86f,   15.66f,
      20.11f, 4.07f,   4.69f,   7.29f,   8.59f,  16.92f,  19.9f};
  static constexpr float
      PRE = 14,
      GA = 0.53f, GD = 0.7f, EARLY = 0.47f,
      THR =
          5e-7f;  // ms; gain of the allpasses and of the diffusers; how much of
                  // the diffusers is heard directly; what counts as silence
  enum {
    LO = 0,
    HI = D,
    POLE = 2 * D,
    IN = 3 * D,
    LP,
    NC = 3 * D + 4
  };  // coefficients: gain below and above the shelf, its pole; gain and
      // low-pass at the way in
  float line[NL][8], pass[NA][8], diff[ND][12], pre[ND][2];
  uint64_t t, until;
  int n[D], p,
      hold;  // t: frames since clear(), and the index of the next; until:
             // silent from there on; hold: the longest way through
  float c[NC], to[NC], dc[NC], s[D], lp[2], want[2], mid[2], now[2], fs, kq;
  bool moving;
  Chain::Svf hp;  // settings: log2 of decay, tone; they glide in two stages, so
                  // that they start and stop without a corner
  static int prime(float x) {
    for (int q = std::max(2, (int)std::lround(x));; q++) {
      int k = 2;
      while (k * k <= q && q % k) k++;
      if (k * k > q) return q;
    }
  }
  void prepare(float f) {
    std::memset(line, 0, sizeof line);
    std::memset(pass, 0, sizeof pass);
    std::memset(diff, 0, sizeof diff);
    std::memset(
        pre, 0,
        sizeof pre); /* claims the pages here rather than on the audio thread */
    fs = f;
    const float r = std::min(f, 192000.f) * 0.001f;
    for (int i = 0; i < D; i++) n[i] = prime(MS[i] * r);
    p = (int)std::lround(PRE * r);
    hold = 0;
    for (int i = 0; i < 8; i++) hold = std::max(hold, n[i] + n[8 + i]);
    hold += before();
    kq = 1 - std::exp(-16 / (0.03f * fs));
    hp = Chain::Svf();
    hp.set(std::tan((float)M_PI * 120 / fs));
    hp.m0 = 1;
    hp.m1 = -hp.k;
    hp.m2 = -1;
    clear();
  }
  int before() const {
    int a = 0, b = 0;
    for (int i = 0; i < 6; i++) {
      a += n[16 + i];
      b += n[22 + i];
    }
    return p + std::max(a, b);
  }
  void clear() {
    want[0] = 1;
    want[1] = 0.5f;
    rest();
  }
  void rest() {
    t = until = 0;
    hp.clear();
    std::memset(s, 0, sizeof s);
    lp[0] = lp[1] = 0;
    for (int i = 0; i < 2; i++) mid[i] = now[i] = want[i];
    shape(now, c);
    moving = false;
  }  // no need to wipe the rings: nothing older than t is read
  void set(float decay, float tone) {
    const float a = std::log2(std::clamp(decay, 0.3f, 6.f)),
                b = std::clamp(tone, 0.f, 1.f);
    if (a == want[0] && b == want[1]) return;
    want[0] = a;
    want[1] = b;
    if (t == 0)
      rest();
    else if (!moving) {
      moving = true;
      std::memcpy(to, c, sizeof c);
      std::memset(dc, 0, sizeof dc);
    }
  }
  bool ringing() const { return t < until; }
  // samples from the end of the input until what still sounds has fallen by 60
  // dB for good, at the settings asked for. Lows ring longest, so they decide.
  // Reckoned to 75 dB on average, since a single tone can stop in a dip between
  // two modes and then rise 13 dB above its mean course
  int tail() const {
    float o[NC], a = 0, b = 0;
    shape(want, o);
    for (int i = 0; i < 16; i++) {
      a += n[i];
      b -= std::log2(o[LO + i]);
    }
    return before() + (int)std::ceil(12.45723f * a / b);
  }
  void shape(const float* w, float* o) const {
    auto tn = [&](float hz) {
      return std::tan((float)M_PI * std::min(hz, 0.45f * fs) / fs);
    };
    const float
        T = std::exp2(w[0]),
        k = -9.9657843f / (T * fs), r = 6 * std::exp2(-4 * w[1]), fc = tn(7000),
        f1 = tn(1000);  // k: log2 of the gain per sample at 1 kHz; r: how many
                        // times that is lost on top of it far above 7 kHz
    for (int i = 0; i < D; i++) {
      const float a = k * n[i] * r, S = a / (1 - a * (1 / 4.5f)),
                  hi = std::exp2(S), g = fc * std::exp2(0.5f * S), x = f1 / g;
      o[LO + i] =
          std::exp2(k * n[i]) * std::sqrt((1 + x * x) / (1 + hi * hi * x * x));
      o[HI + i] = o[LO + i] * hi;
      o[POLE + i] = g / (1 + g);
    }  // S: depth of the shelf in octaves of gain, never beyond 27 dB; the root
    // puts 1 kHz where it belongs
    o[IN] = 2.45f / std::sqrt(T - 0.06f);
    const float g = tn(2800 * std::exp2(2.6f * w[1]));
    o[LP] = g / (1 + g);
    for (int i = LP + 1; i < NC; i++) o[i] = 0;
  }
  void tick() {
    std::memcpy(c, to, sizeof c);
    if (now[0] == want[0] && now[1] == want[1]) {
      moving = false;
      return;
    }
    for (int i = 0; i < 2; i++) {
      auto one = [&](float& a, float b) {
        a += kq * (b - a);
        if (std::fabs(b - a) < 1e-4f) a = b;
      };
      one(mid[i], want[i]);
      one(now[i], mid[i]);
    }
    shape(now, to);
    for (int i = 0; i < NC; i++) dc[i] = (to[i] - c[i]) * (1 / 16.f);
  }
  void run(float L, float R, float& oL, float& oR) {
    const bool loud = std::max(std::fabs(L), std::fabs(R)) > THR;
    if (!loud && t >= until) {
      if (t) rest();
      oL = oR = 0;
      return;
    }
    if (moving && (t & 15) == 0) tick();
    if (moving)
      for (int i = 0; i < NC; i++) c[i] += dc[i];
    const float in[2] = {L, R};
    float e[2], o[D], y[8], z[8];
    for (int k = 0; k < 2; k++) {
      const float x = hp.run(k, in[k] * c[IN] + 1e-20f),
                  v = (x - lp[k]) * c[LP], l = lp[k] + v;
      lp[k] = l + v;
      pre[t & (ND - 1)][k] = l;
      e[k] = t >= (uint64_t)p ? pre[(t - p) & (ND - 1)][k] : 0;
    }  // 1e-20 keeps every filter and ring above the denormal numbers
    auto old = [&](int i, const float* b, int m, int w, int j) {
      return t >= (uint64_t)n[i] ? b[((t - n[i]) & (m - 1)) * w + j] : 0.f;
    };
    for (int i = 0; i < 8; i++) o[i] = old(i, line[0], NL, 8, i);
    for (int i = 0; i < 8; i++) o[8 + i] = old(8 + i, pass[0], NA, 8, i);
    for (int i = 0; i < 12; i++) o[16 + i] = old(16 + i, diff[0], ND, 12, i);
    for (int i = 0; i < D; i++) {
      const float v = (o[i] - s[i]) * c[POLE + i], l = s[i] + v;
      s[i] = l + v;
      o[i] = c[HI + i] * o[i] + (c[LO + i] - c[HI + i]) * l;
    }
    float* w = diff[t & (ND - 1)];
    for (int i = 0; i < 6; i++)
      for (int k = 0; k < 2; k++) {
        const float d = o[16 + i + 6 * k], v = e[k] - GD * d;
        w[i + 6 * k] = v;
        e[k] = d + GD * v;
      }
    w = pass[t & (NA - 1)];
    for (int i = 0; i < 8; i++) {
      const float v = o[i] - GA * o[8 + i];
      w[i] = v;
      y[i] = o[8 + i] + GA * v;
    }
    const float q = 0.35355339f;
    oL = EARLY * e[0] +
         q * (y[0] - y[1] + y[2] + y[3] - y[4] + y[5] + y[6] - y[7]);
    oR =
        EARLY * e[1] +
        q * (y[0] + y[1] - y[2] + y[3] + y[4] + y[5] - y[6] -
             y[7]);  // the signs of one side are at right angles to the other's
    for (int r = 0; r < 3; r++) {
      for (int i = 0; i < 4; i++) {
        z[2 * i] = y[i] + y[i + 4];
        z[2 * i + 1] = y[i] - y[i + 4];
      }
      std::memcpy(y, z, sizeof y);
    }  // the matrix, times the root of 8
    w = line[t & (NL - 1)];
    float pk = 0;
    for (int i = 0; i < 8; i++) {
      w[i] = q * y[i] + (i & 2 ? -0.5f : 0.5f) * e[i & 1];
      pk = std::max(pk, std::fabs(w[i]));
    }
    t++;
    if (loud || pk > THR) until = t + hold;
  }
};
