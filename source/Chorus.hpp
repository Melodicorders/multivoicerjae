// An ensemble chorus, stereo, for the end of a strip: out = x - (1-d) h + g
// (three echoes of h), where h is x above 120 Hz. What lies below stays as it
// is, in the middle.
//   Movement  each echo swings 1.8 ms either way around 8.85, 12.85 or 17.45
//             ms, 0.2 times a second: 4 cents at the fastest. The three are a
//             third of a turn apart, so their detunings add up to nothing at
//             every moment and no two ever meet. The right side runs opposite
//             to the left. A knob that moves changes levels only, never a
//             delay, which would bend the pitch
//   Levels    the echoes together are 0.41 a of the whole, a = amount, and d^2
//             + (0.41 a)^2 = 1 keeps the loudness. The three g sum to less than
//             d, so nothing cancels, and a tone at any frequency bends by at
//             most 2 g 4 / (d - 3 g) = 9.4 cents in the mix. The spacing and
//             the minus sign of g were searched for: with them no held note
//             between 80 and 1000 Hz becomes 1 dB louder or softer
//   Reading   between samples through four points (Lagrange): 5 kHz within 0.05
//             dB at 44.1 kHz. Six points would cost twice as much, more than a
//             strip is allowed
// At rest, amount 0, it costs one addition and keeps no past. Turned up, it
// first fills for 20 ms and then fades in, so the past is there before it is
// heard. The movement is a function of the samples since clear() or jump(),
// whether they were heard or not. 128 KB: do not put one on the stack. clear()
// cuts dead. jump(), for a jump in the song, begins anew as well, but what the
// chorus did to the sound goes on for 5 ms, its gain falling in a straight line
// from 1 to 0. Its echoes, 7 ms long or more, hear nothing in that time that
// was written after the jump; and none begins to sound again until 20 ms after
// one. So a second jump within the 5 ms finds nothing new to let go, and leaves
// the first to its end
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
struct Chorus {
  static constexpr int N = 1 << 14, B = 32;
  static constexpr double SWING = 0.0018, RATE = 0.2045;
  static constexpr float WET =
      0.41f;  // N frames: 50 ms at any rate up to 192 kHz, 43 ms at 384. B:
              // samples from one point of a glide or a movement to the next,
              // straight lines between
  uint32_t t = 0, m = 0, inc = 0, born = 0, base = 0;
  int full = 0;
  float fs = 48000, want = 0, s1 = 0, s = 0, kq = 0, g = 0, dg = 0, e = 0,
        de = 0, gT = 0, eT = 0;
  bool on = false,
       live = false;  // t: samples since clear() or jump(), and with base,
                      // which counts those before, the place in the ring; born:
                      // when it began to fill; e: 1-d; ..T: where a glide
                      // stands at the next point
  double c[3] = {}, p[6] = {}, dp[6] = {}, pT[6] = {};
  float a1 = 0, a2 = 0, a3 = 0, k1 = 0, z[2][2] = {};
  float b[2]
         [N + 3];  // p: the echoes, in samples, three left and three right; b:
  // the rings, the first three samples of each again at its end
  struct {
    double p[6], dp[6];
    float g, e, z[2][2], L, R;
  } o;
  int left = 0,
      five = 1;  // what a jump leaves to its end, and the samples it has left
  void prepare(float f) {
    fs = f;
    five = std::max(1, (int)std::lround(0.005f * fs));
    int n = 64;
    while (n < 0.05f * fs && n < N) n *= 2;
    m = n - 1;
    full = (int)std::ceil(0.02f * fs) + 4;
    inc = (uint32_t)std::llround(RATE / fs * 4294967296.);
    kq = 1 - std::exp(-B / (0.012f * fs));
    static const double at[3] = {0.00885, 0.01285, 0.01745};
    for (int i = 0; i < 3; i++) c[i] = at[i] * fs;
    const float w = std::tan((float)M_PI * 120 / fs), k = 1.41421356f;
    a1 = 1 / (1 + w * (w + k));
    a2 = w * a1;
    a3 = w * a2;
    k1 = k;
    for (auto& x : b)
      for (float& y : x) y = 0;
    clear();
  }
  void clear() {
    t = base = 0;
    left = 0;
    want = 0;
    on = false;
  }  // the ring needs no wiping: nothing is read that was not written since it
  // began to fill
  void set(float amount) { want = std::clamp(amount, 0.f, 1.f); }
  void jump() {
    if (on && live) {
      for (int i = 0; i < 6; i++) {
        o.p[i] = p[i];
        o.dp[i] = dp[i];
      }
      o.g = g;
      o.e = e;
      for (int i = 0; i < 4; i++) o.z[i / 2][i % 2] = z[i / 2][i % 2];
      left = five;
    }
    base += t;
    t = 0;
    want = 0;
    on = false;
  }
  void skip() {
    on = false;
    left = 0;
    t++;
  }  // a sample that is not heard, since the strip is off
  void place(uint32_t at, double* q) const {
    const double a = at * inc * (2 * M_PI / 4294967296.),
                 u = SWING * fs * std::sin(a),
                 v = SWING * fs * 0.8660254037844386 * std::cos(a),
                 w[3] = {u, v - u * 0.5, -v - u * 0.5};
    for (int i = 0; i < 3; i++) {
      q[i] = c[i] + w[i];
      q[i + 3] = c[i] - w[i];
    }
  }
  void step() {
    if (!live) {
      live = true;
      place(t, pT);
    }
    s1 += kq * (want - s1);
    s += kq * (s1 - s);
    if (std::fabs(want - s1) < 1e-4f && std::fabs(want - s) < 1e-4f)
      s1 = s = want;
    g = gT;
    e = eT;
    const float w = WET * s;
    gT = w * -0.57735027f;
    eT = 1 - std::sqrt(1 - w * w);
    dg = (gT - g) / B;
    de = (eT - e) / B;
    for (int i = 0; i < 6; i++) p[i] = pT[i];
    place(t + B, pT);
    for (int i = 0; i < 6; i++) dp[i] = (pT[i] - p[i]) / B;
    if (want == 0 && s == 0 && g == 0) on = false;
  }
  void run(float& L, float& R) {
    const bool old = left;
    if (old) fall(L, R);
    now(L, R);
    if (old) {
      L += o.L;
      R += o.R;
    }
  }
  void now(float& L, float& R) {
    if (!on) {
      if (want == 0) {
        t++;
        return;
      }
      on = true;
      live = false;
      born = t;
      s1 = s = gT = eT = 0;
      for (auto& q : z) q[0] = q[1] = 0;
    }
    const uint32_t i = (t + base) & m;
    const float h[2] = {high(0, L), high(1, R)};
    for (int c = 0; c < 2; c++) {
      b[c][i] = h[c];
      if (i < 3) b[c][i + m + 1] = h[c];
    }
    if ((t & (B - 1)) == 0 && (live || (int)(t - born) >= full)) step();
    if (live) {
      float y[2] = {0, 0};
      for (int i = 0; i < 6; i++) {
        y[i / 3] += tap(p[i], i / 3);
        p[i] += dp[i];
      }
      L += g * y[0] - e * h[0];
      R += g * y[1] - e * h[1];
      g += dg;
      e += de;
    }
    t++;
  }
  // apart, and given the sound by value: handed out by reference, it would no
  // longer be summed in the baseline's order under -ffast-math, jump or none
  [[gnu::noinline]] void fall(float L, float R) {
    const float w = (float)left-- / five;
    float y[2] = {0, 0};
    for (int i = 0; i < 6; i++) {
      y[i / 3] += tap(o.p[i], i / 3);
      o.p[i] += o.dp[i];
    }
    o.L = w * (o.g * y[0] - o.e * high(o.z[0], L));
    o.R = w * (o.g * y[1] - o.e * high(o.z[1], R));
  }
  float high(int i, float x) { return high(z[i], x); }
  float high(float* q, float x) {
    const float v3 = x - q[1], v1 = a1 * q[0] + a2 * v3,
                v2 = q[1] + a2 * q[0] + a3 * v3;
    q[0] = 2 * v1 - q[0];
    q[1] = 2 * v2 - q[1];
    return x - k1 * v1 - v2;
  }
  // the sound d samples ago
  float tap(double d, int c) const {
    const int n = (int)d;
    const float x = (float)(1 - (d - n)), *y = b[c] + ((t + base - n - 2) & m);
    return y[1] +
           x * (y[2] - (1 / 3.f) * y[0] - 0.5f * y[1] - (1 / 6.f) * y[3] +
                x * (0.5f * (y[0] + y[2]) - y[1] +
                     x * ((1 / 6.f) * (y[3] - y[0]) + 0.5f * (y[1] - y[2]))));
  }
};
