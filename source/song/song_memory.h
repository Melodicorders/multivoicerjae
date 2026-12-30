#pragma once
// Song memory. Every setting is a function of song time: a base value, then
// changes, each holding from its time until the next. Contract: INTERFACES.md,
// S. A pass is what lies between begin() and end(), or the next begin(), which
// ends it at the last place that run() or turn() named: before a jump or a
// punch, call run(t) or end(t) with the place where the old pass stops. While a
// recording runs, a setting that was turned hides its old changes from there
// on. Nobody knows yet how far the pass will go, so they are only parked: end()
// drops those it overran and brings back the rest. turn() outside a recording
// needs no begin(). Time never makes a change by itself, so run() may come as
// seldom as one likes. The audio thread only ever try-locks m. The main thread
// holds it for copyTo(), a memcpy, and packs the copy. 1 MB: never put one on
// the stack.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
template <int N, int MAXC = 65536>
struct SongTrack {
  static constexpr int most = MAXC;
  static constexpr int MAXR = 1024;
  static constexpr double NEVER = 1e12, EDGE = 1e7, RIDE = .25, MERGE = .005;
  struct C {
    double t;
    float x;
  };
  struct R {
    double a, b;
  };
  std::mutex m;
  C e[MAXC];
  int off[N + 1] = {};
  float b[N] = {};
  bool own[N] = {};  // e: setting k's changes lie at off[k]..off[k+1], in order
                     // of time. b: base values. own: left to the host
  R r[MAXR];
  int nr = 0;  // what was recorded, [a, b): the end of a take is not part of
               // it. Never touching
  bool rec = false;
  double a = 0,
         head = 0;  // the pass: recording, its start, and how far it has come
  double t0[N];
  int hid[N] = {};
  float was[N] = {};
  bool full[N] = {};  // of the pass: when k was first turned; how many of its
                      // changes, the last ones, are parked; if there was no
                      // room, the value that was overwritten instead
  mutable double n0 = 1, n1 = 0;
  mutable int mv =
      -1;  // what next() said last: n1, and it holds for any t from n0 on; what
           // moves() said. Asked every block, and a song has few changes
  SongTrack() {
    std::memset((void*)e, 0, sizeof e);
    std::memset(
        (void*)r, 0,
        sizeof r); /* claims the pages here rather than on the audio thread */
    std::fill(t0, t0 + N, NEVER);
  }
  void clear() {
    rec = false;
    nr = 0;
    std::fill(off, off + N + 1, 0);
    std::fill(own, own + N, false);
    forget();
  }  // the pass is forgotten with the rest; the base stays until base()
  void base(const float* v) {
    if (!nr && !rec) std::memcpy(b, v, sizeof b);
  }
  bool active() const { return nr > 0; }
  int changes(int k) const { return off[k + 1] - hid[k] - off[k]; }
  int changes() const {
    int n = 0;
    for (int k = 0; k < N; k++) n += changes(k);
    return n;
  }
  int moves() const {
    if (mv < 0) {
      mv = 0;
      for (int k = 0; k < N; k++)
        for (int i = off[k]; i < off[k + 1] - hid[k]; i++)
          mv += i == off[k] || !near(i);
    }
    return mv;
  }  // a ride counts as one
  void host(int k, bool on) { own[k] = on; }
  bool host(int k) const { return own[k]; }
  float at(double t, int k) const {
    const int i = past(k, t);
    return i > off[k] ? e[i - 1].x : b[k];
  }
  void at(double t, float* x) const {
    for (int k = 0; k < N; k++) x[k] = at(t, k);
  }
  double next(double t) const {
    if (t >= n0 && t < n1) return n1;
    double q = NEVER;
    for (int k = 0; k < N; k++) {
      const int i = past(k, t);
      if (i < off[k + 1] - hid[k]) q = std::min(q, e[i].t);
    }
    n0 = t;
    n1 = q;
    return q;
  }
  // ---- the pass
  void begin(double t, bool recording) {
    end(head);
    a = head = when(t);
    rec = recording;
  }
  void run(double t) {
    if (rec) head = std::max(head, when(t));
  }
  void turn(double t, int k, float x) {
    if (odd(t) || odd(x)) return;
    n1 = -NEVER;
    mv = -1;
    t = when(t);
    if (!rec) {
      if (nr) replace(t, k, x);
      return;
    }
    t = std::max(t, a);
    head = std::max(head, t);
    int v = off[k + 1] - hid[k];
    if (t0[k] == NEVER) {
      v = int(std::lower_bound(e + off[k], e + v, t,
                               [](const C& c, double t) { return c.t < t; }) -
              e);
      float& last = v > off[k] ? e[v - 1].x : b[k];
      t0[k] = t;
      hid[k] = off[k + 1] - v;
      if (off[N] + 2 > MAXC) {
        full[k] = true;
        was[k] = last;
        last = x;
        return;
      }
      const float old = last;
      fit(k, v, 0, 2);
      e[v] = {t, x};
      e[v + 1] = {-NEVER, old};
      hid[k]++;
      return;
    }  // the second is parked: the value to go back to, and the room for it
    C* l = v > off[k] ? &e[v - 1] : nullptr;
    if (l && t - l->t < MERGE) {
      l->x = x;
      return;
    }
    if (hid[k] > 1 && e[v + 1].t <= t) {
      e[v] = {t, x};
      hid[k]--;
      return;
    }  // overran a parked one: the pass can no longer end before it
    if (off[N] < MAXC && !full[k]) {
      fit(k, v, 0, 1);
      e[v] = {t, x};
      return;
    }
    (l ? l->x : b[k]) = x;
  }
  void end(double t) {
    if (!rec) return;
    rec = false;
    const double z = std::max(head, when(t));
    int i = 0;
    while (i < nr && r[i].b <= z) i++;
    const double c =
        z <= a ? z
        : i < nr
            ? std::max(z, r[i].a)
            : NEVER; /* a pass of no length: all goes on as it was, at once */
    int s = 0, w = 0;
    auto keep = [&](int p, int q) {
      if (p != w) std::memmove((void*)(e + w), e + p, (q - p) * sizeof(C));
      w += q - p;
    };
    for (int k = 0; k < N; k++) {
      const int f = off[k + 1];
      int v = f - hid[k];
      off[k] = w;
      bool turned = t0[k] != NEVER;
      if (full[k]) {
        int j = v;
        while (j > s && e[j - 1].t >= t0[k]) j--;
        if (j < v || c < NEVER) (j > s ? e[j - 1].x : b[k]) = was[k];
        turned = j < v || c == NEVER;
      }  // nothing of it was stored and the song goes on at c: then all stays
      // as it was
      if (turned) {
        int o = v;
        while (o < f && e[o].t <= c) o++;
        while (v > s && e[v - 1].t >= c) v--;
        keep(s, v);
        if (c < NEVER) {
          const C q = e[o - 1];
          if (q.t == c || q.x != (w > off[k] ? e[w - 1].x : b[k]))
            e[w++] = {c, q.x};
          keep(o, f);
        }
      } else
        keep(s, f);
      s = f;
    }
    off[N] = w;
    forget();
    if (z > a) join(a, z);
  }
  // ---- the project file
  void copyTo(SongTrack& o) const {
    o.forget();
    std::memcpy((void*)o.e, e, off[N] * sizeof(C));
    std::memcpy(o.off, off, sizeof off);
    std::memcpy(o.b, b, sizeof b);
    std::memcpy(o.own, own, sizeof own);
    std::memcpy((void*)o.r, r, nr * sizeof(R));
    o.nr = nr;
    o.rec = rec;
    o.a = a;
    o.head = head;
    std::memcpy(o.t0, t0, sizeof t0);
    std::memcpy(o.hid, hid, sizeof hid);
    std::memcpy(o.was, was, sizeof was);
    std::memcpy(o.full, full, sizeof full);
  }
  // "MVS1", settings, stretches, changes; per setting its base, how many
  // changes, left to the host; the stretches; the changes. A recording under
  // way is written as if it ended here
  std::vector<uint8_t> pack() const {
    if (rec) {
      auto c = std::make_unique<SongTrack>();
      copyTo(*c);
      c->end(head);
      return c->pack();
    }
    std::vector<uint8_t> o;
    o.reserve(16 + 9 * N + 16 * nr + 12 * off[N]);
    auto put = [&](const void* p, size_t z) {
      const uint8_t* q = (const uint8_t*)p;
      o.insert(o.end(), q, q + z);
    };
    const int32_t h[3] = {N, nr, off[N]};
    put("MVS1", 4);
    put(h, 12);
    for (int k = 0; k < N; k++) {
      const int32_t n = changes(k);
      put(&b[k], 4);
      put(&n, 4);
      o.push_back(own[k]);
    }
    put(r, 16 * nr);
    for (int i = 0; i < off[N]; i++) {
      put(&e[i].t, 8);
      put(&e[i].x, 4);
    }
    return o;
  }
  // A project file is outside data: every size, time and value is checked, and
  // anything odd leaves the track empty and the base as it was. A value out of
  // range is clamped, so that a range that changes one day does not cost a
  // song. Settings the file does not know yet keep the base
  bool unpack(const uint8_t* p, size_t z, const float* lo, const float* hi) {
    clear();
    int32_t h[3];
    if (z < 16 || std::memcmp(p, "MVS1", 4)) return false;
    std::memcpy(h, p + 4, 12);
    if (h[0] < 1 || h[0] > N || h[1] < 0 || h[1] > MAXR || h[2] < 0 ||
        h[2] > MAXC || (h[2] && !h[1]) ||
        z != 16 + 9 * (size_t)h[0] + 16 * (size_t)h[1] + 12 * (size_t)h[2])
      return false;
    p += 16;
    float nb[N];
    int n = 0;
    auto fail = [&] {
      clear();
      return false;
    };
    auto sit = [&](int k, float x) { return std::clamp(x, lo[k], hi[k]); };
    for (int k = 0; k < h[0]; k++, p += 9) {
      int32_t c;
      std::memcpy(&nb[k], p, 4);
      std::memcpy(&c, p + 4, 4);
      if (odd(nb[k]) || c < 0 || c > h[2] - n || p[8] > 1) return fail();
      nb[k] = sit(k, nb[k]);
      own[k] = p[8];
      n += c;
      off[k + 1] = n;
    }
    if (n != h[2]) return fail();
    for (int k = h[0]; k < N; k++) off[k + 1] = n;
    for (int i = 0; i < h[1]; i++, p += 16) {
      std::memcpy((void*)&r[i], p, 16);
      if (odd(r[i].a) || odd(r[i].b) || r[i].a < -EDGE || r[i].b > EDGE ||
          r[i].a >= r[i].b || (i && r[i].a <= r[i - 1].b))
        return fail();
    }
    for (int k = 0; k < h[0]; k++)
      for (int i = off[k]; i < off[k + 1]; i++, p += 12) {
        C c;
        std::memcpy(&c.t, p, 8);
        std::memcpy(&c.x, p + 8, 4);
        if (odd(c.t) || odd(c.x) || c.t < (i > off[k] ? e[i - 1].t : -EDGE) ||
            c.t > EDGE)
          return fail();
        c.x = sit(k, c.x);
        e[i] = c;
      }
    std::memcpy(b, nb, 4 * h[0]);
    nr = h[1];
    return true;
  }
  // ---- inside
  static bool odd(double x) {
    uint64_t u;
    std::memcpy(&u, &x, 8);
    return (u & 0x7FF0000000000000ull) == 0x7FF0000000000000ull;
  }  // by its bits: -ffast-math believes there is no such thing
  double when(double t) const {
    return odd(t) ? head : std::clamp(t, -EDGE, EDGE);
  }
  bool near(int i) const {
    return e[i].t - e[i - 1].t < RIDE;
  }  // change i and the one before it belong to one ride
  void forget() {
    n1 = -NEVER;
    mv = -1;
    std::fill(t0, t0 + N, NEVER);
    std::fill(hid, hid + N, 0);
    std::fill(full, full + N, false);
  }
  int past(int k, double t) const {
    return int(std::upper_bound(e + off[k], e + off[k + 1] - hid[k], t,
                                [](double t, const C& c) { return t < c.t; }) -
               e);
  }  // the first change after t
  void fit(int k, int i, int have, int need) {
    if (have == need) return;
    std::memmove((void*)(e + i + need), e + i + have,
                 (off[N] - i - have) * sizeof(C));
    for (int j = k + 1; j <= N; j++) off[j] += need - have;
  }
  // turned while playing: x holds from the last change to the next. e[p..q) is
  // that change, or the whole ride if t lies between its first and its last;
  // later than its last, the ride stays. Where nothing was recorded, only as
  // far as nothing was
  void replace(double t, int k, float x) {
    const int s = off[k], f = off[k + 1], i = past(k, t);
    int p = i, q = i;
    if (i > s) {
      p--;
      if ((q < f && near(q)) || e[p].t == t) {
        while (p > s && near(p)) p--;
        while (q < f && near(q)) q++;
      }
    }
    double from = i > s ? e[p].t : -NEVER;
    int j = 0;
    while (j < nr && r[j].b <= t) j++;
    const bool in = j < nr && r[j].a <= t;
    const double g = in || !j ? -NEVER : r[j - 1].b,
                 c = in || j == nr ? NEVER : r[j].a;
    if (from < g) {
      from = g;
      while (p < q && e[p].t < g) p++;
    }
    while (q > p && e[q - 1].t >= c) q--;
    const float old = q > s ? e[q - 1].x : b[k];
    const bool back = c < NEVER && (q == f || e[q].t > c) && old != x;
    const int need = (from > -NEVER) + back;
    if (off[N] - (q - p) + need > MAXC) {
      (i > s ? e[i - 1].x : b[k]) = x;
      return;
    }
    fit(k, p, q - p, need);
    if (from > -NEVER)
      e[p++] = {from, x};
    else
      b[k] = x;
    if (back) e[p] = {c, old};
  }
  void join(double a, double b) {
    int i = 0, j;
    while (i < nr && r[i].b < a) i++;
    for (j = i; j < nr && r[j].a <= b; j++) {
      a = std::min(a, r[j].a);
      b = std::max(b, r[j].b);
    }
    if (i == j && nr == MAXR) {
      int g = 1;
      for (int q = 2; q < nr; q++)
        if (r[q].a - r[q - 1].b < r[g].a - r[g - 1].b) g = q;
      r[g - 1].b = r[g].b;
      std::memmove((void*)(r + g), r + g + 1, (nr - g - 1) * sizeof(R));
      nr--;
      return join(a, b);
    }  // no room: the two closest count as one
    std::memmove((void*)(r + i + 1), r + j, (nr - j) * sizeof(R));
    nr += 1 + i - j;
    r[i] = {a, b};
  }
};
