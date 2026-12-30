// One strip of effects. The microphone passes the first (mono, all stages); the
// chord, the harmonizer and the pad each pass one of their own (stereo, no
// dynamics). A stage at its neutral setting is skipped. Order: gate, compress,
// de-ess, drive, high-pass, low-pass, low boost, high boost, chorus (stereo
// strips only). Drive follows the compressor, so that it bites evenly, and
// precedes the low-pass, which can then take its edge off.
//   Filters   Simper's trapezoidal state-variable form: exact at any setting
//             and safe to sweep
//   Compress  feed-forward, soft knee, release smoothed in dB (Giannoulis,
//             Massberg and Reiss, JAES 2012)
//   Drive     three models that no amount of drive turns into one another
//             (tanh, arctan and the like do turn into one another): Tape: odd
//             curve behind a treble shelf and in front of its inverse, so the
//             highs saturate first. Tube: a lopsided curve, hence even
//             harmonics. Clip: straight up to a corner, so clean until it is
//             not. All antiderivative anti-aliased, at twice the sample rate
//   De-ess    split band: only the band above 5.5 kHz ducks, when it outweighs
//             the rest of the voice. Independent of level
//   Gate      6 dB of hysteresis and a hold, so that a decaying note does not
//             chatter
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "Chorus.hpp"
struct FxSet {
  bool on = true;
  float gate = -80, hp = 20, deess = 0, comp = 0, ratio = 3, drive = 0,
        lowHz = 180, low = 0, highHz = 4000, high = 0, lp = 20000, trim = 1;
  int model = 0;
  float chorus = 0;
};  // model: 0 tape, 1 tube, 2 clip. chorus: 0 to 1
struct Chain {
  // polyphase half-band pair: two allpass branches of two sections each
  static constexpr float
      EMPH = 9,
      BIAS =
          0.6f;  // dB of tape emphasis above 3 kHz; the tube's operating point
  struct Half {
    float s[2][4] = {};
    static float ap(float* z, float a, float x) {
      const float y = z[0] + a * (x - z[1]);
      z[0] = x;
      z[1] = y;
      return y;
    }
    float A(float x) {
      return ap(s[1], 0.6632020224193995f, ap(s[0], 0.12073211751675449f, x));
    }
    float B(float x) {
      return ap(s[1] + 2, 0.890786832653497f,
                ap(s[0] + 2, 0.3903621872345006f, x));
    }
  };
  Half up[2], dn[2];
  struct Svf {
    float g = 0, k = 1.41421356f, a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0,
          m2 = 0, z[2][2] = {};
    void set(float gg) {
      g = gg;
      a1 = 1 / (1 + g * (g + k));
      a2 = g * a1;
      a3 = g * a2;
    }
    void clear() { std::memset(z, 0, sizeof z); }
    float run(int c, float x) {
      float* s = z[c];
      const float v3 = x - s[1], v1 = a1 * s[0] + a2 * v3,
                  v2 = s[1] + a2 * s[0] + a3 * v3;
      s[0] = 2 * v1 - s[0];
      s[1] = 2 * v2 - s[1];
      return m0 * x + m1 * v1 + m2 * v2;
    }
  };
  float fs = 48000;
  int n = 0, nc = 2;
  FxSet t, q;
  Svf hp, lp, lo, hi, de, em, dm;
  float whp = 0, wlp = 0, won = 1, wde = 0, wdr = 0, pre = 1, post = 1,
        x0[2] = {}, f0[2] = {1, 1};
  bool first = true;
  float gEnv = 0, gGain = 1, gTgt = 1;
  int hold = 0;
  float eH = 0, eF = 0, dGain = 1, dTgt = 1, pk = 0, y1 = 0, yL = 0, cGain = 1,
        cStep = 0;
  float grComp = 0, grDe = 0;
  float rel = 0, kq = 0, rH = 0, rF = 0, aA = 0, aR = 0, kg = 0, kr = 0, kd = 0;
  float dcK = 0, dcS[2] = {}, f0b = 0;
  void prepare(float f, int channels = 2) {
    new (this)
        Chain(); /* in place: the chorus makes it too big for the stack */
    fs = f;
    nc = channels;
    if (nc > 1) ch.prepare(fs);
    dcK = 1 - std::exp(-2 * (float)M_PI * 12 / fs);
    em.set(tanw(3000));
    dm = em;
    {
      const float A = std::exp2(EMPH * 0.0830482f);
      em.set(tanw(3000) * std::sqrt(A));
      em.m0 = A * A;
      em.m1 = em.k * (1 - A) * A;
      em.m2 = 1 - A * A;
      const float B = 1 / A;
      dm.set(tanw(3000) * std::sqrt(B));
      dm.m0 = B * B;
      dm.m1 = dm.k * (1 - B) * B;
      dm.m2 = 1 - B * B;
    }
    kq = 1 - std::exp(-4 / (0.012f * fs));
    rel = std::exp(-1 / (0.012f * fs));
    rH = std::exp(-1 / (0.012f * fs));
    rF = std::exp(-1 / (0.03f * fs));
    aA = std::exp(-8 / (0.006f * fs));
    aR = std::exp(-8 / (0.14f * fs));
    kg = 1 - std::exp(-1 / (0.002f * fs));
    kr = 1 - std::exp(-1 / (0.05f * fs));
    kd = 1 - std::exp(-1 / (0.0015f * fs));
  }
  float tanw(float hz) const {
    return std::tan((float)M_PI * std::min(hz, 0.45f * fs) / fs);
  }
  static float root(float x) { return x / std::sqrt(1 + x * x); }
  static float db(float x) { return std::exp2(x * 0.166096405f); }
  static float gr(float x, float thr, float ratio) {
    const float W = 8, s = 1 - 1 / ratio, d = x - thr;
    return d <= -W / 2  ? 0
           : d >= W / 2 ? d * s
                        : s * (d + W / 2) * (d + W / 2) / (2 * W);
  }  // dB of reduction at x dB, 8 dB knee
  // static make-up: half of what a full-scale peak would lose, so that turning
  // the threshold down does not turn the voice down
  static float makeup(const FxSet& f) {
    return f.comp < -0.05f ? 0.5f * gr(0, f.comp, f.ratio) : 0;
  }
  // settings glide in two stages, so that they start and stop without a corner:
  // every 4 samples while something moves, and no arithmetic at all when
  // nothing does
  FxSet u;
  float w1[5] = {0, 0, 1, 0, 0};
  bool moving = true;
  void tick() {
    const FxSet& f = t;
    ch.set(f.chorus);
    bool go = first;
    const float eps = 1e-4f;
    auto one = [&](float& a, float b) {
      if (a == b) return;
      a = first ? b : a + kq * (b - a);
      if (std::fabs(b - a) < eps * (1 + std::fabs(b))) a = b;
      go = true;
    };
    auto mv = [&](float& a, float& m, float b) {
      one(m, b);
      one(a, m);
    };
    auto log1 = [&](float& a, float b) {
      if (a == b) return;
      a = first ? b : a * std::exp2(kq * std::log2(b / a));
      if (std::fabs(b / a - 1) < eps) a = b;
      go = true;
    };
    auto lg = [&](float& a, float& m, float b) {
      log1(m, b);
      log1(a, m);
    };
    lg(q.hp, u.hp, f.hp);
    lg(q.lp, u.lp, f.lp);
    lg(q.lowHz, u.lowHz, f.lowHz);
    lg(q.highHz, u.highHz, f.highHz);
    mv(q.low, u.low, f.low);
    mv(q.high, u.high, f.high);
    mv(q.deess, u.deess, f.deess);
    mv(q.drive, u.drive, f.drive);
    mv(q.comp, u.comp, f.comp);
    mv(q.ratio, u.ratio, f.ratio);
    mv(q.trim, u.trim, f.trim);
    q.gate = f.gate;
    const bool was = wlp > 0;
    mv(whp, w1[0], f.hp > 20.5f);
    mv(wlp, w1[1], f.lp < 19500);
    mv(won, w1[2], f.on);
    mv(wde, w1[3], f.deess > 0.005f);
    mv(wdr, w1[4], f.drive > 0.005f && f.model == q.model);
    if (f.model != q.model && wdr <= 0) {
      q.model = f.model;
      go = true;
    } /* another model fades in through silence */
    moving = go;
    if (!go) return;
    if (wlp > 0 && !was)
      for (int c = 0; c < 2; c++) {
        lp.z[c][0] = 0;
        lp.z[c][1] = last[c];
      }  // the filter wakes up where the sound is, not at zero
    if (whp > 0) {
      hp.set(tanw(q.hp));
      hp.m0 = 1;
      hp.m1 = -hp.k;
      hp.m2 = -1;
    } else
      hp.clear();
    if (wlp > 0) {
      lp.set(tanw(q.lp));
      lp.m0 = 0;
      lp.m1 = 0;
      lp.m2 = 1;
    } else
      lp.clear();
    if (wde > 0) {
      de.set(tanw(5500));
      de.m0 = 1;
      de.m1 = -de.k;
      de.m2 = -1;
    } else {
      de.clear();
      dGain = dTgt = 1;
    }
    if (std::fabs(q.low) > 0.01f) {
      const float A = std::exp2(q.low * 0.0830482f);
      lo.set(tanw(q.lowHz) / std::sqrt(A));
      lo.m0 = 1;
      lo.m1 = lo.k * (A - 1);
      lo.m2 = A * A - 1;
    } else
      lo.clear();
    if (std::fabs(q.high) > 0.01f) {
      const float A = std::exp2(q.high * 0.0830482f);
      hi.set(tanw(q.highHz) * std::sqrt(A));
      hi.m0 = A * A;
      hi.m1 = hi.k * (1 - A) * A;
      hi.m2 = 1 - A * A;
    } else
      hi.clear();
    {
      static const float off[3] = {0, -10, 4},
                         even[3] = {
                             -4.5f, -0.5f,
                             -6.3f}; /* start of the range, and loudness made
                                        up, dB, both measured on a voice */
      pre = db(q.drive * 0.36f + off[q.model]);
      const float r = 0.1f, p = pre * r;
      post = q.model == 2   ? r / std::min(p, 1.f)
             : q.model == 1 ? r / (0.5f * (root(p + BIAS) - root(BIAS - p)))
                            : r * std::sqrt(1 + p * p) / p;
      post *= db(even[q.model] * q.drive * q.drive * 1e-4f);
    }
    first = false;
  }  // up to +36 dB in; a voice at -20 dBFS comes out as loud as it went in
  void dynamics() {
    if (q.comp < -0.05f) {
      const float x = 20 * std::log10(pk + 1e-7f), g = gr(x, q.comp, q.ratio);
      y1 = std::max(g, aR * y1 + (1 - aR) * g);
      yL = aA * yL + (1 - aA) * y1;
    } else
      y1 = yL = 0;
    const float want = db(makeup(q) - yL);
    cStep = (want - cGain) * 0.125f;
    grComp = yL;
    pk *= 0.5f;
    if (wde > 0) {
      const float r = eH / (eF + 1e-7f), thr = 0.62f - 0.004f * q.deess;
      dTgt = r > thr ? std::max(std::pow(thr / r, 1.2f + 0.018f * q.deess),
                                db(-3 - 0.15f * q.deess))
                     : 1;
      grDe = dGain;
    } else
      grDe = 1;
  }
  // key: the microphone, for the gate only
  void run(float& L, float& R, float key) {
    if ((n & (moving ? 3 : 15)) == 0) tick();
    if ((n & 7) == 0) dynamics();
    n++;
    if (won == 0) {
      ch.skip();
      return;
    }
    float y[2] = {L, R};
    if (q.gate > -79.5f || gGain < 0.9999f) {
      const float a = std::fabs(key);
      gEnv = a > gEnv ? a : gEnv * rel;
      const float thr = q.gate > -79.5f ? gateLin() : 0;
      if (gEnv >= thr) {
        gTgt = 1;
        hold = (int)(0.06f * fs);
      } else if (gEnv < 0.5f * thr) {
        if (hold > 0)
          hold--;
        else
          gTgt = 0;
      }
      gGain += (gTgt > gGain ? kg : kr) * (gTgt - gGain);
      y[0] *= gGain;
      y[1] *= gGain;
    }
    cGain += cStep;
    if (q.comp < -0.05f || std::fabs(cGain - 1) > 1e-3f) {
      pk = std::max(pk, std::max(std::fabs(y[0]), std::fabs(y[1])));
      y[0] *= cGain;
      y[1] *= cGain;
    } else
      cGain = 1;
    if (wde > 0) {
      const float a = de.run(0, y[0]), b = nc > 1 ? de.run(1, y[1]) : a,
                  h = std::fabs(a + b) * 0.5f,
                  f = std::fabs(y[0] + y[1]) * 0.5f;
      eH = h > eH ? h : eH * rH;
      eF = f > eF ? f : eF * rF;
      dGain += (dTgt < dGain ? kd : kr) * (dTgt - dGain);
      const float g = wde * (1 - dGain);
      y[0] -= g * a;
      y[1] -= g * b;
    }
    if (wdr > 0)
      for (int c = 0; c < nc; c++) {
        const bool tape = q.model == 0;
        const float d = (tape ? em.run(c, y[c]) : y[c]) * pre;
        float o =
            0.5f *
            (dn[c].B(shape(c, up[c].A(d))) + dn[c].A(shape(c, up[c].B(d)))) *
            post;
        if (tape)
          o = dm.run(c, o);
        else if (q.model == 1) {
          dcS[c] += dcK * (o - dcS[c]);
          o -= dcS[c];
        }
        y[c] += wdr * (o - y[c]);
      }
    else
      calm();
    if (whp > 0)
      for (int c = 0; c < nc; c++) y[c] += whp * (hp.run(c, y[c]) - y[c]);
    if (wlp > 0)
      for (int c = 0; c < nc; c++) y[c] += wlp * (lp.run(c, y[c]) - y[c]);
    else {
      last[0] = y[0];
      last[1] = y[1];
    }
    if (std::fabs(q.low) > 0.01f)
      for (int c = 0; c < nc; c++) y[c] = lo.run(c, y[c]);
    if (std::fabs(q.high) > 0.01f)
      for (int c = 0; c < nc; c++) y[c] = hi.run(c, y[c]);
    if (nc == 1)
      y[1] = y[0];
    else
      ch.run(y[0], y[1]);
    L += won * (y[0] * q.trim - L);
    R += won * (y[1] * q.trim - R);
  }
  // the curves, with first-order antiderivative anti-aliasing: the mean of the
  // curve between this sample and the one before
  float shape(int c, float x) {
    if (q.model == 2) {
      const float F = std::fabs(x) < 1 ? 0.5f * x * x : std::fabs(x) - 0.5f,
                  dx = x - x0[c],
                  o = std::fabs(dx) > 1e-3f
                          ? (F - f0[c]) / dx
                          : std::clamp(0.5f * (x + x0[c]), -1.f, 1.f);
      x0[c] = x;
      f0[c] = F;
      return o;
    }
    const float u = q.model == 1 ? x + BIAS : x, F = std::sqrt(1 + u * u),
                o = (u + x0[c]) / (F + f0[c]);
    x0[c] = u;
    f0[c] = F;
    return q.model == 1 ? o - root(BIAS) : o;
  }
  void calm() {
    const float b = q.model == 1 ? BIAS : 0;
    for (int c = 0; c < 2; c++) {
      x0[c] = b;
      f0[c] = q.model == 2 ? 0 : std::sqrt(1 + b * b);
      dcS[c] = 0;
    }
    em.clear();
    dm.clear();
  }
  float last[2] = {};
  float gl = 0, gd = -999;
  float gateLin() {
    if (q.gate != gd) {
      gd = q.gate;
      gl = db(gd);
    }
    return gl;
  }
  void jump() {
    ch.jump();
    ch.set(t.chorus);
  }  // in the song. The amount at once: when the next tick comes depends on
  // what was played before
  Chorus ch;
};
