// One voice's delay: out(t) = in(t - d), stereo, d in whole samples from 0 to
// 0.4 s. d = 0 leaves the sound untouched, but the input is always recorded,
// since a later d must find the past. A new d never moves the tap, which would
// bend the pitch. It opens a second tap and fades across in 20 ms; a d that
// comes meanwhile waits until that fade is over, and only the latest one
// counts. Before the first sample there is nothing to fade from, so a d set
// then holds at once. Call set() before the first run() after prepare(),
// clear() or jump(): all leave d = 0. clear() cuts dead. jump(), for a jump in
// the song, begins anew as well, but what was written before it is heard on for
// 5 ms, its gain falling in a straight line from 1 to 0, and then never again.
// What is written after it rises from 0 to its full gain in 5 ms, or a voice
// sung across the jump would begin again in the middle of a wave. To that end
// what was written between two jumps is a passage of its own, which goes on
// being read where it was read, delay, fade and all, and by nobody else. So a
// sample keeps the gain that its first jump gave it, however soon the next one
// comes. Time stands still while run() is not called. Whoever stops calling it
// must clear() before going on, or a longer d would find sound from before the
// pause. 1 MB: never put one on the stack.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
struct Echo {
  static constexpr int N =
      1 << 17;  // frames: 0.4 s at 192 kHz is 76800. Above 327 kHz the ring,
                // not the clock, sets the longest d
  float b[N][2];
  uint64_t t = 0, end = 0, from = 0;
  int d = 0, to = 0, want = 0, k = 0, n = 1,
      top = 0;  // t: frames written since clear(), and the index of the next;
                // end: one past the last that was not silent, 0 if none was;
                // from: where this passage begins; d: the tap; to: the one
                // being faded to; k: samples left of the fade
  struct Old {
    uint64_t from, to;
    int d, e, k, left;
  } old[64];
  int olds = 0, five = 1,
      rise = 0;  // the passages before it that are still heard, from the oldest
                 // on: its frames, its tap, the one it is fading to, what is
                 // left of that fade and of its 5 ms. rise: samples until what
                 // is written has its full gain. Jumps closer than 5 ms / 64
                 // cut the oldest off, which is the softest
  void prepare(float fs) {
    std::memset(
        b, 0,
        sizeof b); /* claims the pages here rather than on the audio thread */
    n = std::max(1, (int)std::lround(0.02 * fs));
    top = std::min(N - 1, (int)std::lround(0.4 * fs));
    five = std::max(1, (int)std::lround(0.005 * fs));
    clear();
  }
  void clear() {
    t = end = from = 0;
    olds = d = to = want = k = rise = 0;
  }  // no need to wipe 1 MB on the audio thread: tap() never reads what was
  // written before
  void jump() {
    if (end && t - end < (uint64_t)std::max(d, to)) {
      if (olds == 64) drop();
      old[olds++] = {from, t, d, to, k, five};
    }
    from = t;
    end = 0;
    d = to = want = k = 0;
    rise = five;
  }
  bool fresh() const { return t == from; }
  void set(int samples) {
    want = std::clamp(samples, 0, top);
    if (fresh()) d = to = want;
  }
  // can anything but silence still come out if only silence goes in from here
  // on?
  bool ringing() const {
    return olds || (end && t - end < (uint64_t)std::max(d, std::max(to, want)));
  }
  void run(float& L, float& R) {
    float* x = b[t & (N - 1)];
    x[0] = L;
    x[1] = R;
    if (rise) grow(x);
    if (L != 0 || R != 0) end = t + 1;
    if (d | want | k) late(L, R);
    if (olds) fall(L, R);
    t++;
  }
  [[gnu::noinline]] void grow(float* x) {
    const float g = (float)(five - rise--) / five;
    x[0] *= g;
    x[1] *= g;
  }
  const float* tap(int s) const {
    static const float none[2] = {0, 0};
    return (uint64_t)s <= t - from ? b[(t - s) & (N - 1)] : none;
  }
  void late(float& L, float& R) {
    if (k == 0 && want != d) {
      to = want;
      k = n;
    }
    const float* o = tap(d);
    if (k == 0) {
      L = o[0];
      R = o[1];
      return;
    }
    const float *p = tap(to), x = (float)(n - k) / n, g = x * x * (3 - 2 * x);
    L = o[0] + g * (p[0] - o[0]);
    R = o[1] + g * (p[1] - o[1]);
    if (--k == 0) d = to;
  }
  // the passages before the last jump
  [[gnu::noinline]] void fall(float& L, float& R) {
    for (int i = 0; i < olds; i++) {
      Old& o = old[i];
      auto at = [&](int s, int c) {
        const uint64_t w = t - s;
        return (uint64_t)s <= t && w >= o.from && w < o.to ? b[w & (N - 1)][c]
                                                           : 0.f;
      };
      float y[2] = {at(o.d, 0), at(o.d, 1)};
      if (o.k) {
        const float x = (float)(n - o.k) / n, g = x * x * (3 - 2 * x);
        for (int c = 0; c < 2; c++) y[c] += g * (at(o.e, c) - y[c]);
        if (--o.k == 0) o.d = o.e;
      }
      const float g = (float)o.left-- / five;
      L += g * y[0];
      R += g * y[1];
    }
    while (olds && !old[0].left) drop();
  }
  void drop() {
    olds--;
    for (int i = 0; i < olds; i++) old[i] = old[i + 1];
  }
};
