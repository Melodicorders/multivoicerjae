#pragma once
// Voicings: the intervals and pans of a whole Auto list under one name. The
// table is built in. The user's own live in one text file on his computer,
// shared by all projects; a song never reads it. The file: "Multivoicer
// voicings 1", then one voicing a line, its name in quotes and its voices as
// interval@pan, in semitones (major or perfect, as the parameters are) and
// percent.
//   A later version may add fields to a line, word=value or word="some words",
//   and these are passed over here. A line with anything else wrong is damaged
//   and gives no voicing. Saving leaves both as they are.
// For the window's thread, on a click: it allocates, and the last three
// functions touch the disk.
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <io.h>
// declared here since windows.h does not go together with UI.cpp
extern "C" {
struct _SECURITY_ATTRIBUTES;
__declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableW(
    const wchar_t*, wchar_t*, unsigned long);
__declspec(dllimport) int __stdcall CreateDirectoryW(
    const wchar_t*, struct _SECURITY_ATTRIBUTES*);
__declspec(dllimport) int __stdcall MoveFileExW(const wchar_t*, const wchar_t*,
                                                unsigned long);
__declspec(dllimport) void* __stdcall CreateMutexW(struct _SECURITY_ATTRIBUTES*,
                                                   int, const wchar_t*);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(
    void*, unsigned long);
__declspec(dllimport) int __stdcall ReleaseMutex(void*);
__declspec(dllimport) int __stdcall CloseHandle(void*);
__declspec(dllimport) void __stdcall Sleep(unsigned long);
}
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
struct Voicing {
  static constexpr int MAXN = 6, NAME = 40;
  struct V {
    int interval, pan;
  };
  using Voices =
      std::vector<std::pair<int, float>>;  // Voices: a list as the parameters
                                           // hold it, semitones and percent
  std::string group, name;
  int n = 0;
  V v[MAXN] = {};
  static const std::vector<Voicing>& table() {
    auto two = [](const char* g, const char* s, int a, int b) {
      return Voicing{g, s, 2, {{a, -50}, {b, 50}}};
    };
    auto four = [](const char* g, const char* s, int a, int b, int c, int d) {
      return Voicing{g, s, 4, {{a, -80}, {b, -40}, {c, 40}, {d, 80}}};
    };
    static const std::vector<Voicing> t = {
        two("Triads", "Closed Triad (3-R-5)", 4, 7),
        four("Triads", "Closed Triad (1-3-R-5-1)", -12, 4, 7, 12),
        two("Triads", "Open Triad (5-R-3)", 7, 16),
        four("Triads", "Open Triad (5-5-R-3-5)", -5, 7, 16, 19),
        two("7ths", "Closed 7th Chord (3-R-7)", 4, 11),
        four("7ths", "Closed 7th Chord (7-3-R-5-7)", -2, 4, 7, 11),
        four("7ths", "Open 7th Chord (3-5-R-7-3)", -9, 7, 11, 16),
        four("Others", "Sus4 #1 (5-8-R-4-5)", -5, -12, 5, 7),
        four("Others", "Sus9 #2 (5-8-R-2-5)", -5, -12, 14, 7),
        two("Others", "Power Chord #1 (5-R-5)", -5, 7),
        four("Others", "Power Chord #2 (8-5-R-5-8)", -12, -5, 7, 12),
        two("Others", "Fourths #1 (4-R-4)", -5, 5),
        four("Others", "Fourths #2 (8-4-R-4-8)", -12, -5, 5, 12),
        two("Others", "Octaves Up #1 (8-R-8)", 12, 12),
        four("Others", "Octaves Up #2 (8-8-R-8-8)", 24, 12, 12, 24),
        four("Others", "Big Unison (8-8-R-8-8)", -12, 12, 12, -12)};
    return t;
  }
  // A list under a name, pans to the whole percent. Too long a list gives no
  // voices, which nothing matches and nobody saves
  static Voicing of(const std::string& name, const Voices& l) {
    Voicing w;
    w.name = name;
    if (l.size() <= (size_t)MAXN)
      for (auto& q : l) w.v[w.n++] = {q.first, (int)std::lround(q.second)};
    return w;
  }
  static const Voicing* match(const Voices& l,
                              const std::vector<Voicing>& in = table()) {
    auto low = [](const V& a, const V& b) {
      return a.interval != b.interval ? a.interval < b.interval : a.pan < b.pan;
    };
    auto eq = [](const V& a, const V& b) {
      return a.interval == b.interval && a.pan == b.pan;
    };
    Voicing a = of("", l);
    std::sort(a.v, a.v + a.n, low);
    if (a.n)
      for (auto& w : in)
        if (w.n == a.n) {
          Voicing b = w;
          std::sort(b.v, b.v + b.n, low);
          if (std::equal(a.v, a.v + a.n, b.v, eq)) return &w;
        }
    return nullptr;
  }
  // ---- as text
  static std::string cut(std::string s) {
    if (s.size() > (size_t)NAME) {
      size_t k = NAME;
      while (k && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
      s.resize(k);
    }
    return s;
  }
  static bool ours(const std::string& l) {
    static const std::string h = "Multivoicer voicings ";
    const size_t b =
        l.compare(0, 3, "\xEF\xBB\xBF") ? 0 : 3; /* Notepad's mark */
    return !l.compare(b, h.size(), h) && l.size() > b + h.size() &&
           l[b + h.size()] >= '0' && l[b + h.size()] <= '9';
  }
  static std::vector<std::string> lines(const std::string& t) {
    std::vector<std::string> o;
    for (size_t i = 0, e; i < t.size(); i = e) {
      e = t.find('\n', i);
      e = e == std::string::npos ? t.size() : e + 1;
      o.push_back(t.substr(i, e - i));
    }
    return o;
  }  // each with its end
  static bool read(std::string s, Voicing& o) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    o = Voicing();
    o.group = "Yours";
    size_t i = 0;
    const size_t z = s.size();
    auto at = [&](char c) { return i < z && s[i] == c; };
    auto digit = [&] { return i < z && s[i] >= '0' && s[i] <= '9'; };
    auto letter = [&] {
      return i < z && ((s[i] >= 'a' && s[i] <= 'z') ||
                       (s[i] >= 'A' && s[i] <= 'Z') || s[i] == '_');
    };
    auto blanks = [&] {
      const size_t a = i;
      while (at(' ') || at('\t')) i++;
      return i > a;
    };
    auto quoted = [&](std::string& q) {
      static const std::string code = "\"\\tnr";
      for (i++; i < z && s[i] != '"'; i++) {
        if (!s[i]) return false;
        const size_t e =
            s[i] == '\\' && i + 1 < z ? code.find(s[i + 1]) : std::string::npos;
        if (e == std::string::npos)
          q += s[i];
        else {
          q += "\"\\\t\n\r"[e];
          i++;
        }
      }
      return i++ < z;
    };
    auto number = [&](int& x, int lim) {
      const bool m = at('-');
      if (m || at('+')) i++;
      const size_t a = i;
      for (x = 0; digit() && i < a + 4; i++) x = x * 10 + s[i] - '0';
      if (m) x = -x;
      return i > a && std::abs(x) <= lim;
    };
    blanks();
    if (!at('"') || !quoted(o.name)) return false;
    o.name = cut(o.name);
    if (o.name.empty()) return false;
    while (i < z) {
      if (!blanks()) return false;
      if (i == z) break;
      if (letter()) {
        while (letter() || digit()) i++;
        if (!at('=')) return false;
        i++;
        std::string q;
        if (at('"')) {
          if (!quoted(q)) return false;
        } else
          while (i < z && s[i] != ' ' && s[i] != '\t') i++;
        continue;
      }
      V x;
      if (o.n == MAXN || !number(x.interval, 24) || !at('@')) return false;
      i++;
      if (!number(x.pan, 100)) return false;
      o.v[o.n++] = x;
    }
    return o.n > 0;
  }
  static std::string line(const Voicing& w) {
    static const std::string raw = "\"\\\t\n\r";
    std::string s = "\"";
    for (char c : cut(w.name)) {
      const size_t e = raw.find(c);
      if (e == std::string::npos)
        s += c;
      else {
        s += '\\';
        s += "\"\\tnr"[e];
      }
    }
    s += '"';
    for (int i = 0; i < std::min(w.n, (int)MAXN); i++)
      s += " " + std::to_string(w.v[i].interval) + "@" +
           std::to_string(w.v[i].pan);
    return s;
  }
  // ok: whether this is a voicings file at all
  static std::vector<Voicing> parse(const std::string& t, bool* ok = nullptr) {
    const auto l = lines(t);
    const bool good = !l.empty() && ours(l[0]);
    if (ok) *ok = good;
    std::vector<Voicing> o;
    Voicing w;
    if (good)
      for (size_t k = 1; k < l.size(); k++)
        if (read(l[k], w)) o.push_back(w);
    return o;
  }
  static std::string print(const std::vector<Voicing>& l) {
    std::string s = "Multivoicer voicings 1\n";
    for (auto& w : l) s += line(w) + "\n";
    return s;
  }
  // Puts w in the place of its namesake, or at the end; without w, takes that
  // name out. Every other line stays byte for byte, read or not. False: not a
  // voicings file
  static bool merge(std::string& t, const std::string& name, const Voicing* w) {
    const auto l = lines(t);
    if (l.empty() || !ours(l[0])) return false;
    const std::string end = l[0].find("\r\n") == std::string::npos ? "\n"
                                                                   : "\r\n",
                      key = cut(name);
    std::string o = l[0];
    Voicing q;
    auto put = [&](const std::string& s) {
      if (o.back() != '\n') o += end;
      o += s;
    };
    for (size_t k = 1; k < l.size(); k++)
      if (!read(l[k], q) || q.name != key)
        put(l[k]);
      else if (w) {
        put(line(*w) + end);
        w = nullptr;
      }
    if (w) put(line(*w) + end);
    t = o;
    return true;
  }
};
// The file, held for as long as this lives: another window, in this host or
// another, may be about to save as well. The system lets go of it if the host
// dies
struct VoicingFile {
#ifdef _WIN32
  std::wstring dir, path;
  void* turn;
  bool mine;
  VoicingFile(bool make) {
    dir.resize(32767);
    dir.resize(
        std::min(GetEnvironmentVariableW(L"APPDATA", &dir[0], 32767), 32767ul));
    if (!dir.empty()) {
      dir += L"\\Multivoicer";
      path = dir + L"\\voicings.txt";
      if (make) CreateDirectoryW(dir.c_str(), nullptr);
    }
    turn = CreateMutexW(nullptr, 0, L"Local\\Multivoicer voicings");
    const unsigned long r = turn ? WaitForSingleObject(turn, 2000) : ~0ul;
    mine = r == 0 || r == 0x80;
  }  // 0x80: whoever had it died
  ~VoicingFile() {
    if (mine) ReleaseMutex(turn);
    if (turn) CloseHandle(turn);
  }
  static FILE* open(const std::wstring& p, bool w) {
    return _wfopen(p.c_str(), w ? L"wb" : L"rb");
  }
  static bool toDisk(FILE* f) { return !_commit(_fileno(f)); }
  static void drop(const std::wstring& p) { _wremove(p.c_str()); }
  static bool move(const std::wstring& a, const std::wstring& b) {
    for (int i = 0; i < 20; i++) {
      if (MoveFileExW(a.c_str(), b.c_str(), 1 | 8)) return true;
      Sleep(10);
    }
    return false;
  }  // 1|8: over the old one, and to the disk. Again, since a virus scanner may
  // have the old one open
  std::wstring temp() const { return path + L".tmp"; }
#else
  std::string dir, path;
  int turn = -1;
  bool mine = false;
  VoicingFile(bool make) {
    const char* h = std::getenv("HOME");
    if (!h || !*h) return;
    dir = std::string(h) + "/.config";
    if (make) mkdir(dir.c_str(), 0700);
    dir += "/Multivoicer";
    if (make) mkdir(dir.c_str(), 0755);
    path = dir + "/voicings.txt";
    turn = ::open(dir.c_str(), O_RDONLY | O_CLOEXEC);
    int r = -1;
    if (turn >= 0) do
        r = flock(turn, LOCK_EX);
      while (r && errno == EINTR);
    mine = !r;
  }
  ~VoicingFile() {
    if (turn >= 0) ::close(turn);
  }
  static FILE* open(const std::string& p, bool w) {
    return std::fopen(p.c_str(), w ? "wb" : "rb");
  }
  static bool toDisk(FILE* f) { return !fsync(fileno(f)); }
  static void drop(const std::string& p) { std::remove(p.c_str()); }
  static bool move(const std::string& a, const std::string& b) {
    return !std::rename(a.c_str(), b.c_str());
  }
  std::string temp() const { return path + ".tmp"; }
#endif
  VoicingFile(const VoicingFile&) = delete;
  VoicingFile& operator=(const VoicingFile&) = delete;
  int read(std::string& t) const {
    if (path.empty()) return -1;
    FILE* f = open(path, false);
    if (!f) return errno == ENOENT ? 0 : -1;
    char b[4096];
    size_t k;
    while ((k = std::fread(b, 1, sizeof b, f)) > 0) t.append(b, k);
    const bool bad = std::ferror(f);
    std::fclose(f);
    return bad ? -1 : 1;
  }  // 1 read, 0 there is none, -1 there may be one, but it cannot be read
  bool write(const std::string& t) const {
    FILE* f = open(temp(), true);
    if (!f) return false;
    bool good = std::fwrite(t.data(), 1, t.size(), f) == t.size() &&
                !std::fflush(f) && toDisk(f);
    good = !std::fclose(f) && good && move(temp(), path);
    if (!good) drop(temp());
    return good;
  }
  static bool change(const std::string& name, const Voicing* w) {
    VoicingFile f(true);
    std::string t;
    const int r = f.read(t);
    if (r < 0 || !f.mine) return false;
    if (!r || t.empty()) {
      if (!w) return true;
      t = Voicing::print({});
    }
    return Voicing::merge(t, name, w) && f.write(t);
  }
};
// The user's own, in the order of the file. ok false: the file is there but is
// not ours or cannot be read, and saving will fail as well
static inline std::vector<Voicing> loadVoicings(bool* ok = nullptr) {
  const VoicingFile f(false);
  std::string t;
  const int r = f.read(t);
  bool good = r >= 0;
  std::vector<Voicing> o;
  if (r > 0 && !t.empty())
    o = Voicing::parse(t, &good); /* an empty file is as good as none */
  if (ok) *ok = good;
  return o;
}
// Both read the file again and change this one voicing in it, so nothing
// another window saved is lost. True: it is on the disk. False: the file is as
// it was
static inline bool saveVoicing(const Voicing& w) {
  Voicing q;
  return w.n <= Voicing::MAXN && Voicing::read(Voicing::line(w), q) &&
         VoicingFile::change(w.name, &w);
}
static inline bool removeVoicing(const std::string& name) {
  return VoicingFile::change(name, nullptr);
}
