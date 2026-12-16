// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.

#include "session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace aafugo {

// ------------------------------------------------------------------ RPP text -> tree
namespace {

struct Node;
struct Entry {
  std::vector<std::string> tok;  // a "KEY values" line
  Node *child = nullptr;         // or a <CHILD> block
};

struct Node {
  std::string tag;
  std::vector<std::string> args;
  std::vector<Entry> entries;
  std::vector<std::unique_ptr<Node>> owned;

  const std::vector<std::string> *first(const char *key) const {
    for (auto &e : entries)
      if (!e.child && !e.tok.empty() && e.tok[0] == key) return &e.tok;
    return nullptr;
  }
  const Node *child(const char *tag) const {
    for (auto &e : entries)
      if (e.child && e.child->tag == tag) return e.child;
    return nullptr;
  }
};

// Splits one .rpp line into tokens. REAPER quotes with ", ' or ` when a value contains spaces.
std::vector<std::string> tokenize(const std::string &s) {
  // REAPER quotes with " ' or ` and has no escapes
  std::vector<std::string> out;
  size_t i = 0, n = s.size();
  while (i < n) {
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i >= n) break;
    char q = s[i];
    if (q == '"' || q == '\'' || q == '`') {
      size_t j = s.find(q, i + 1);
      if (j == std::string::npos) j = n;
      out.push_back(s.substr(i + 1, j - i - 1));
      i = j + 1;
    } else {
      size_t j = i;
      while (j < n && s[j] != ' ' && s[j] != '\t') j++;
      out.push_back(s.substr(i, j - i));
      i = j;
    }
  }
  return out;
}

// The line without leading and trailing white space.
std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

// Builds the tree of <BLOCK ... > nodes of a .rpp file: each node keeps its lines (as tokens)
// and its child blocks in order.
std::unique_ptr<Node> parseTree(const std::string &text) {
  auto root = std::make_unique<Node>();
  root->tag = "ROOT";
  std::vector<Node *> stack{root.get()};
  std::istringstream in(text);
  std::string raw;
  while (std::getline(in, raw)) {
    std::string s = trim(raw);
    if (s.empty()) continue;
    if (s[0] == '<') {
      auto t = tokenize(s.substr(1));
      auto n = std::make_unique<Node>();
      if (!t.empty()) {
        n->tag = t[0];
        n->args.assign(t.begin() + 1, t.end());
      }
      Entry e;
      e.child = n.get();
      stack.back()->entries.push_back(e);
      Node *np = n.get();
      stack.back()->owned.push_back(std::move(n));
      stack.push_back(np);
    } else if (s == ">") {
      if (stack.size() > 1) stack.pop_back();
    } else {
      Entry e;
      e.tok = tokenize(s);
      stack.back()->entries.push_back(e);
    }
  }
  return root;
}

// A number from a token (0 or `def` when it isn't one).
double num(const std::string &v, double def = 0.0) {
  char *e = nullptr;
  double d = std::strtod(v.c_str(), &e);
  return (e && e != v.c_str()) ? d : def;
}

// The number at position i of a token line (0 is the keyword itself), or `def`.
double numAt(const std::vector<std::string> *t, size_t i, double def = 0.0) {
  return (t && t->size() > i) ? num((*t)[i], def) : def;
}

// a take: its lines and child blocks
struct Take {
  std::vector<const std::vector<std::string> *> lines;
  std::vector<const Node *> children;
  const std::vector<std::string> *get(const char *key) const {
    for (auto *l : lines)
      if (!l->empty() && (*l)[0] == key) return l;
    return nullptr;
  }
};

// Splits an <ITEM> block into its takes (a new take starts at each TAKE line).
// *selected gets the index of the active take (TAKE SEL).
std::vector<Take> splitTakes(const Node &item, int *selected) {
  std::vector<Take> takes(1);
  *selected = 0;
  for (auto &e : item.entries) {
    if (e.child) {
      takes.back().children.push_back(e.child);
    } else if (!e.tok.empty() && e.tok[0] == "TAKE") {
      takes.emplace_back();
      if (e.tok.size() > 1 && e.tok[1] == "SEL") *selected = int(takes.size()) - 1;
    } else {
      takes.back().lines.push_back(&e.tok);
    }
  }
  return takes;
}

const std::set<std::string> kAudioSources = {"WAVE", "FLAC", "MP3", "VORBIS", "OPUS", "WAVPACK"};
const std::set<std::string> kPluginTags = {"VST", "VST3", "AU", "JS", "CLAP", "DX", "LV2", "VIDEO_EFFECT"};

// The kind of a non-audio source ("MIDI", "VIDEO", "NOTES" ...), or "" for audio.
std::string nonAudioKind(const std::string &k) {
  if (k == "MIDI") return "MIDI";
  if (k == "VIDEO") return "VIDEO";
  if (k == "RPP_PROJECT") return "SUBPROJECT";
  if (k == "CLICK") return "GENERATOR";
  if (k == "EMPTY" || k.empty()) return "NOTES";
  return "OTHER";
}

// REAPER custom color: native | 0x1000000. The .rpp keeps 0xBBGGRR on every platform
// (checked with a macOS session: "voice FX" PEAKCOL 16799752 is orange).
// Noted with the AAF writer in C++ (2026-11-28, 0.2.0 / commit b57c9d1), so that clip colors are read the same way
// on every platform.
std::string nativeColor(const std::string &v) {
  long long c = (long long)num(v, 0);
  if (!(c & 0x1000000)) return "";
  c &= 0xFFFFFF;
  char b[8];
  std::snprintf(b, sizeof b, "#%02X%02X%02X", int(c & 255), int((c >> 8) & 255), int((c >> 16) & 255));
  return b;
}

// Reads an <FXCHAIN> block: name, type, bypass/offline state and the stored plugin state.
std::vector<Plugin> parseFx(const Node &chain) {
  std::vector<Plugin> out;
  bool byp = false, off = false;
  for (auto &e : chain.entries) {
    if (!e.child) {
      if (e.tok.empty()) continue;
      if (e.tok[0] == "BYPASS") {
        byp = e.tok.size() > 1 && e.tok[1] == "1";
        off = e.tok.size() > 2 && e.tok[2] == "1";
      } else if (e.tok[0] == "PRESETNAME" && !out.empty()) {
        std::string p;
        for (size_t i = 1; i < e.tok.size(); i++) p += (i > 1 ? " " : "") + e.tok[i];
        out.back().preset = p;
      }
      continue;
    }
    const Node &n = *e.child;
    if (!kPluginTags.count(n.tag)) continue;
    Plugin p;
    p.type = n.tag;
    p.name = n.args.empty() ? n.tag : n.args[0];
    if (n.tag == "JS") p.name = "JS: " + p.name;
    p.bypassed = byp;
    p.offline = off;
    for (auto &l : n.entries) {
      if (l.child || l.tok.empty()) continue;
      p.state.push_back(l.tok[0]);
    }
    if (n.tag == "JS" && !n.entries.empty() && !n.entries[0].child)
      for (auto &v : n.entries[0].tok)
        if (v != "-") p.values.push_back(v);
    out.push_back(p);
    byp = off = false;
  }
  return out;
}

// Small path helpers (no std::filesystem here, so the core builds everywhere).
bool fileExists(const std::string &p) {
  std::ifstream f(p, std::ios::binary);
  return bool(f);
}

std::string dirName(const std::string &p) {
  size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? "." : p.substr(0, s);
}

std::string baseName(const std::string &p) {
  size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? p : p.substr(s + 1);
}

bool isAbs(const std::string &p) {
  return !p.empty() && (p[0] == '/' || (p.size() > 1 && p[1] == ':'));
}

// Little-endian readers for WAV headers.
unsigned rd32(const unsigned char *b) {
  return b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned)b[3] << 24);
}

unsigned rd16(const unsigned char *b) {
  return b[0] | (b[1] << 8);
}

// Reads sample rate, channels, bit depth, length and the BWF time reference (bext chunk,
// byte offset 338) of a WAV file into `s`.
void readWav(Source &s) {
  std::ifstream f(s.path, std::ios::binary);
  unsigned char h[12];
  if (!f.read((char *)h, 12)) return;
  if ((std::memcmp(h, "RIFF", 4) && std::memcmp(h, "RF64", 4)) || std::memcmp(h + 8, "WAVE", 4)) return;
  long long dataSize = -1;
  for (;;) {
    unsigned char c[8];
    if (!f.read((char *)c, 8)) break;
    unsigned size = rd32(c + 4);
    if (!std::memcmp(c, "fmt ", 4)) {
      std::vector<unsigned char> d(size);
      f.read((char *)d.data(), size);
      if (size >= 16) {
        s.channels = rd16(&d[2]);
        s.sampleRate = (int)rd32(&d[4]);
        s.bits = rd16(&d[14]);
      }
      if (size & 1) f.seekg(1, std::ios::cur);
    } else if (!std::memcmp(c, "bext", 4)) {
      std::vector<unsigned char> d(size);
      f.read((char *)d.data(), size);
      if (size >= 346) s.timeRef = rd32(&d[338]) | ((unsigned long long)rd32(&d[342]) << 32);
      if (size & 1) f.seekg(1, std::ios::cur);
    } else if (!std::memcmp(c, "data", 4)) {
      dataSize = size;
      f.seekg(size + (size & 1), std::ios::cur);
    } else {
      f.seekg(size + (size & 1), std::ios::cur);
    }
  }
  if (dataSize >= 0 && s.channels && s.bits) s.frames = dataSize / (s.channels * (s.bits / 8));
}

}  // namespace

// ------------------------------------------------------------------ Session
std::string Session::tc(double seconds) const {
  double t = offset + seconds;
  int f = int(std::lround(fps));
  if (f <= 0) f = 25;
  long long fr = std::llround(t * fps);
  long long h = fr / (3600LL * f);
  fr %= 3600LL * f;
  long long m = fr / (60LL * f);
  fr %= 60LL * f;
  long long s = fr / f;
  fr %= f;
  char b[32];
  std::snprintf(b, sizeof b, "%02lld:%02lld:%02lld:%02lld", h, m, s, fr);
  return b;
}

// Counts the characters of a UTF-8 text: every byte that does not continue a character
// (continuation bytes look like 10xxxxxx) starts a new one.
// Why (2026-12-12, bug, PR #1): the Pro Tools name limit and its Pre-Flight warning counted bytes, so a name
// with umlauts was flagged and cut too early. Pro Tools counts characters.
size_t utf8Length(const std::string &text) {
  size_t n = 0;
  for (unsigned char c : text)
    if ((c & 0xC0) != 0x80) n++;
  return n;
}

// Shortens `base` so that base + tail has at most `limit` characters. The cut is made in front of
// a character's first byte, so umlauts and other multi-byte characters stay whole, and spaces
// left at the end of the cut name are removed ("Regen lange " + ".L" would read "lange .L").
// Why (2026-12-12, bug, PR #1, confirmed by Bernd in Pro Tools): the old cut at 31 bytes split an umlaut in half
// ("lange Ä Version.L" became "lange îL", the dot of .L was lost) and cut off the " (2)" of duplicate names and the
// lane number, so two long duplicates got the same name. Rejected: cutting the whole name with its endings, because
// the endings are what tells the tracks apart.
std::string fitName(const std::string &base, const std::string &tail, size_t limit) {
  size_t room = utf8Length(tail) >= limit ? 0 : limit - utf8Length(tail);
  if (limit == 0 || utf8Length(base) <= room) return base + tail;

  // Walk to the first byte of character number `room`; everything before it is kept.
  size_t chars = 0, cut = 0;
  for (; cut < base.size(); cut++) {
    if (((unsigned char)base[cut] & 0xC0) != 0x80) {
      if (chars == room) break;
      chars++;
    }
  }
  std::string kept = base.substr(0, cut);
  while (!kept.empty() && kept.back() == ' ') kept.pop_back();
  return kept + tail;
}

// Splits a track's playing clips into lanes that one AAF/DAWproject sequence can hold:
// overlapping clips that crossfade stay in the same lane, clips stacked on top of each other
// go to the next lane, clips shorter than one sample are left out.
// Why (2026-11-28, 0.2.0 / commit b57c9d1): one AAF sequence plays one clip at a time, but REAPER lets items lie on
// top of each other without a crossfade. The stacked one goes to a track of its own ("Name 2"), and the Pre-Flight
// names the tracks this affects.
std::vector<std::vector<const Clip *>> lanes(const Track &t, int sr) {
  std::vector<std::vector<const Clip *>> out;
  for (auto &c : t.clips) {
    if (!c.plays()) continue;
    if (std::llround(c.length * sr) < 1) continue;
    bool placed = false;
    for (auto &lane : out) {
      const Clip *last = lane.back();
      if (c.position >= last->end() - 1e-9) {
        lane.push_back(&c);
        placed = true;
        break;
      }
      if (c.end() > last->end() && (last->fadeOut > 0 || c.fadeIn > 0) &&
          (lane.size() < 2 || c.position >= lane[lane.size() - 2]->end())) {
        lane.push_back(&c);
        placed = true;
        break;
      }
    }
    if (!placed) out.push_back({&c});
  }
  return out;
}

// Plans one lane for an AAF sequence (see LaneEdit in session.h). Three steps: place the clips
// and find the crossfades, make sure two crossfades never cover more than their clip, then fit
// the fades into what is left of each clip.
// Why (2026-12-13, bug reported by Bernd, PR #5, released in 0.2.5): Pro Tools said "fx A 1 - no rendering for
// transition effect: improperly constructed audio dissolve; substituting a cut" on the SpottingDemo session. The
// item at 00:00:03:04 is 5,728 samples long, starts with a 1,765-sample crossfade and fades out over its whole length.
// REAPER allows that, but in an AAF every fade is a transition of its own, and two must never overlap. The fade-out
// now becomes 3,963 samples. (The "01:26:26:07" in Pro Tools' note is sample 155,587 printed as frames, not a
// timecode error of the AAF.)
// Decision: the crossfades keep their length and the plain fades give way, because the crossfades hold the clips in
// place; shortening a crossfade would move where the next clip is heard. Before this, the fades were worked out
// inline in the AAF writer; they moved here so that the writer and the Pre-Flight note use the same plan.
std::vector<LaneEdit> planLane(const std::vector<const Clip *> &clips, int sr, bool fades) {
  std::vector<LaneEdit> e(clips.size());

  // Step 1: positions and lengths in samples. A clip that starts before the previous one ends
  // crossfades with it over the overlap (or, without fades, is moved behind it).
  long long cur = 0;
  for (size_t k = 0; k < clips.size(); k++) {
    e[k].pos = std::llround(clips[k]->position * sr);
    e[k].len = std::llround(clips[k]->length * sr);
    long long ov = k ? cur - e[k].pos : 0;
    if (ov > 0 && !fades) {
      e[k].pos = cur;
      ov = 0;
    }
    if (ov > 0) e[k].xfadeIn = std::min(std::min(ov, e[k].len), e[k - 1].len);
    cur = e[k].pos + e[k].len;
  }

  // Step 2: the crossfades at both ends of a clip must fit into it. lanes() already makes sure
  // of that in seconds; rounding to samples can still add one sample. Then the later crossfade
  // is made shorter, and the next clip starts that much later inside its file, so that its sound
  // stays exactly where it was.
  for (size_t k = 0; k + 1 < clips.size(); k++) {
    long long over = e[k].xfadeIn + e[k + 1].xfadeIn - e[k].len;
    if (over > 0 && e[k + 1].xfadeIn > 0) {
      long long d = std::min(over, e[k + 1].xfadeIn);
      e[k + 1].xfadeIn -= d;
      e[k + 1].pos += d;
      e[k + 1].len -= d;
      e[k + 1].head += d;
    }
  }

  // Step 3: the fades. A clip has a fade-in only where it does not crossfade at its start, and
  // a fade-out only where it does not crossfade at its end. If they do not fit next to the
  // crossfade, or next to each other, they are made shorter: next to a crossfade the fade gets
  // the rest of the clip, two fades share the clip in the ratio of their lengths.
  if (!fades) return e;
  for (size_t k = 0; k < clips.size(); k++) {
    long long len = e[k].len;
    long long xOut = k + 1 < clips.size() ? e[k + 1].xfadeIn : 0;
    long long fi = e[k].xfadeIn ? 0 : std::min(std::llround(clips[k]->fadeIn * sr), len);
    long long fo = xOut ? 0 : std::min(std::llround(clips[k]->fadeOut * sr), len);
    fi = std::max(0LL, fi);
    fo = std::max(0LL, fo);
    long long room = std::max(0LL, len - e[k].xfadeIn - xOut);
    if (fi + fo > room) {
      if (fi > 0 && fo > 0) {
        long long nfi = std::llround(double(fi) * double(room) / double(fi + fo));
        fo = room - nfi;
        fi = nfi;
      } else {
        fi = std::min(fi, room);
        fo = std::min(fo, room);
      }
      e[k].fadeShortened = true;
    }
    e[k].fadeIn = fi;
    e[k].fadeOut = fo;
  }
  return e;
}

// The Pre-Flight list: everything the mixer should know before the session leaves REAPER
// (offline media, muted items, takes, items to render, names, sample rates ...).
// Each finding has a level (problem, warning, note, ok), a title and a detail line.
static void preflight(Session &s, size_t nameLimit = 31) {
  auto &F = s.findings;
  auto plural = [](size_t n) { return n == 1 ? "" : "s"; };
  char b[256];

  // First pass over all clips: sort them into the groups the checks below report on.
  std::vector<std::pair<const Track *, const Clip *>> offline, multi, muted, tiny, rnd;
  for (auto &t : s.tracks)
    for (auto &c : t.clips) {
      if (!c.source || !c.source->exists) offline.push_back({&t, &c});
      if (c.takes > 1) multi.push_back({&t, &c});
      if (c.muted) muted.push_back({&t, &c});
      if (std::llround(c.length * s.sampleRate) < 1) tiny.push_back({&t, &c});
      if (!c.needsRender.empty() && !c.muted) rnd.push_back({&t, &c});
    }

  // Short location text for a finding: up to three "Track 01:00:12:05" entries.
  auto where = [&](const std::vector<std::pair<const Track *, const Clip *>> &v) {
    std::string w;
    for (size_t i = 0; i < v.size() && i < 3; i++)
      w += (i ? ", " : "") + v[i].first->name + " " + s.tc(v[i].second->position);
    return w;
  };

  // Item-level findings: offline media, extra takes, muted and empty items.
  if (!offline.empty()) {
    std::snprintf(b, sizeof b, "%zu item%s with offline media", offline.size(), plural(offline.size()));
    F.push_back({"problem", b, where(offline)});
  }
  if (!multi.empty()) {
    std::snprintf(b, sizeof b, "%zu item%s with more than one take", multi.size(), plural(multi.size()));
    F.push_back({"warning", b, "Only the active take flies"});
  }
  if (!muted.empty()) {
    std::snprintf(b, sizeof b, "%zu muted item%s", muted.size(), plural(muted.size()));
    F.push_back({"warning", b, where(muted) + " - stays home"});
  }
  if (!tiny.empty()) {
    std::snprintf(b, sizeof b, "%zu empty item%s (shorter than a sample)", tiny.size(), plural(tiny.size()));
    F.push_back({"warning", b, where(tiny) + " - stays home"});
  }

  // Pro Tools cuts track names after 31 characters (characters, not bytes: an umlaut counts once).
  // Why characters (2026-12-12, bug, PR #1): counted in bytes, names with umlauts were warned about too early.
  for (auto &t : s.tracks)
    if (utf8Length(t.name) > nameLimit)
      F.push_back({"warning", "Track name too long", "\"" + t.name + "\" will be shortened"});

  // Overlapping items become crossfades in the AAF. AAF crossfades are always symmetric,
  // so an uneven REAPER crossfade (fade-out and fade-in of different length) is evened out.
  for (auto &t : s.tracks) {
    const Clip *prev = nullptr;
    for (auto &c : t.clips) {
      if (c.muted) continue;
      if (prev && c.position < prev->end() - 1e-9) {
        double ov = prev->end() - c.position;
        if (std::fabs(prev->fadeOut - ov) > 0.002 || std::fabs(c.fadeIn - ov) > 0.002) {
          std::snprintf(b, sizeof b, "%s %s: %.3f s", t.name.c_str(), s.tc(c.position).c_str(), ov);
          F.push_back({"note", "Crossfade made symmetric", b});
        }
      }
      prev = &c;
    }
  }

  // Fades that would lie over a crossfade or over each other are shortened (see planLane):
  // AAF does not allow it, and Pro Tools would turn such a fade into a hard cut.
  // Why a note (2026-12-13, PR #5): the export changes the fade length on its own, so the mixer should know where.
  {
    std::vector<std::pair<const Track *, const Clip *>> shortened;
    for (auto &t : s.tracks)
      for (auto &lane : lanes(t, s.sampleRate)) {
        auto plan = planLane(lane, s.sampleRate, true);
        for (size_t k = 0; k < plan.size(); k++)
          if (plan[k].fadeShortened) shortened.push_back({&t, lane[k]});
      }
    if (!shortened.empty()) {
      std::snprintf(b, sizeof b, "%zu fade%s shortened to fit", shortened.size(), plural(shortened.size()));
      F.push_back({"note", b, where(shortened) + " - a fade can't overlap a crossfade in an AAF"});
    }
  }

  // Items that overlap without a crossfade cannot share one AAF track. They are spread
  // over extra tracks ("lanes"); tell the user which tracks this affects.
  std::string stacked;
  int ns = 0;
  for (auto &t : s.tracks)
    if (lanes(t, s.sampleRate).size() > 1 && ns++ < 4) stacked += (stacked.empty() ? "" : ", ") + t.name;
  if (ns) F.push_back({"note", "Stacked items go on extra tracks", stacked});

  // Plugins never travel in an AAF; they are listed in the flight report instead.
  size_t nfx = s.masterFx.size();
  for (auto &t : s.tracks) nfx += t.fx.size();
  if (nfx) {
    std::snprintf(b, sizeof b, "%zu plugins on tracks, folders and master", nfx);
    F.push_back({"note", b, "They don't travel in an AAF - listed with settings in the flight report"});
  }

  // Items that will be rendered before the export, and why (take FX, playrate ...).
  if (!rnd.empty()) {
    std::set<std::string> reasons;
    for (auto &p : rnd)
      for (auto &r : p.second->needsRender) reasons.insert(r);
    std::string rs;
    for (auto &r : reasons) rs += (rs.empty() ? "" : ", ") + r;
    std::snprintf(b, sizeof b, "%zu item%s will be rendered", rnd.size(), plural(rnd.size()));
    F.push_back({"note", b, rs});
  }

  // MIDI, video, notes and other items that are not audio stay out of the AAF.
  if (!s.nonaudio.empty()) {
    std::map<std::string, int> kinds;
    for (auto &n : s.nonaudio) kinds[n.kind]++;
    std::string ks;
    for (auto &k : kinds) ks += (ks.empty() ? "" : ", ") + std::to_string(k.second) + " " + k.first;
    std::snprintf(b, sizeof b, "%zu non-audio item%s sorted out", s.nonaudio.size(), plural(s.nonaudio.size()));
    F.push_back({"note", b, ks});
  }
  {  // duplicate track names: numbered in the AAF
    std::map<std::string, int> seen;
    std::string dup;
    for (auto &t : s.tracks)
      if (++seen[t.name] == 2) dup += (dup.empty() ? "" : ", ") + t.name;
    if (!dup.empty()) F.push_back({"note", "Duplicate track names get a number", dup + " - the second one gets (2)"});
  }
  {  // what the mix part of an AAF can't carry
    std::string bal, fold;
    int nb = 0, nf = 0;
    for (auto &t : s.tracks) {
      if (t.isFolder) continue;
      if (t.channels == 2 && (std::fabs(t.pan) > 1e-6 || !t.panEnv.empty()) && nb++ < 4)
        bal += (bal.empty() ? "" : ", ") + t.name;
      if ((t.folderAutomation || !t.folderPans.empty()) && nf++ < 4) fold += (fold.empty() ? "" : ", ") + t.name;
    }
    if (nb) F.push_back({"warning", "Pan on stereo tracks stays out", bal});

    // DaVinci Resolve reads the AAF but not its pan ("Mono Audio Pan is not supported"): the clips
    // arrive in the middle, and the guide mix comes in as two mono tracks (Guide.L, Guide.R) that
    // both sit in the middle too. Pro Tools, Nuendo and Cubase read the pan, so this is only a note.
    // Why (2026-12-14, Bernd's test in Resolve, commits a7d878f and 9cde4b3, PR #8): Resolve's import log warned
    // five times "Effect type 'Mono Audio Pan' is not supported in this release", once for each panned track and for
    // Guide.L / .R. So the mixer is told which tracks to pan by hand.
    std::string mono;
    int nm = 0;
    for (auto &t : s.tracks)
      if (!t.isFolder && t.channels != 2 && (std::fabs(t.pan) > 1e-6 || !t.panEnv.empty()) && nm++ < 4)
        mono += (mono.empty() ? "" : ", ") + t.name;
    if (nm) {
      std::snprintf(b, sizeof b, "Resolve leaves the pan of %d track%s out", nm, plural(nm));
      F.push_back(
          {"note", b,
           mono + (nm > 4 ? " ..." : "") + " - set it by hand in Fairlight, and pan Guide.L / .R hard left and right"});
    }
    // Since the folder option of 2026-12-14 (PR #8) only folder faders and flat folder envelopes can travel, and only
    // when the user switches the option on; folder pan and moving folder automation never do.
    if (nf)
      F.push_back({"warning", "Folder pan or automation stays out",
                   fold + " - folder faders only with \"Add folder levels to the tracks\""});
    int cm = 0;
    for (auto &t : s.tracks)
      for (auto &c : t.clips)
        if (c.chanmode) cm++;
    if (cm) {
      std::snprintf(b, sizeof b, "%d item%s with a channel mode (mono, left, right, reverse)", cm, plural(cm));
      F.push_back({"note", b, "AAF follows them; DAWproject exports the full file for now"});
    }
  }

  // Last check: every media file must share the project sample rate. If it does,
  // finish with a green line that sums up sample rate, frame rate and start timecode.
  std::set<int> other;
  for (auto &t : s.tracks)
    for (auto &c : t.clips)
      if (c.source && c.source->sampleRate && c.source->sampleRate != s.sampleRate) other.insert(c.source->sampleRate);
  if (!other.empty()) {
    std::string rs;
    for (int r : other) rs += (rs.empty() ? "" : ", ") + std::to_string(r) + " Hz";
    F.push_back({"problem", "Media at another sample rate", rs});
  } else {
    std::snprintf(b, sizeof b, "%d Hz - %g fps - starts %s", s.sampleRate, s.fps, s.tc(0).c_str());
    F.push_back({"ok", "Sample rate, frame rate and start TC", b});
  }
}

// Reads a whole session from the .rpp text: project settings (sample rate, frame rate, start
// offset), tracks with folders, fader, pan and envelopes, items with their active take, fades,
// gain, channel mode and source file, plugins on tracks, folders and the master.
Session parseRpp(const std::string &text, const std::string &path) {
  // Step 1: turn the raw .rpp text into a tree of <TAG ...> blocks and plain token lines.
  // The session name is the file name without its extension; relative media paths are
  // resolved against the folder the .rpp lives in.
  auto tree = parseTree(text);
  Session s;
  s.path = path;
  std::string bn = baseName(path);
  s.name = bn.substr(0, bn.find_last_of('.'));
  std::string base = dirName(path);
  const Node *root = nullptr;
  for (auto &e : tree->entries)
    if (e.child) {
      root = e.child;
      break;
    }
  if (!root) return s;

  // Project-wide settings: sample rate, project start offset and the frame rate.
  // The frame rate comes from TIMEMODE if it is set there, otherwise from SMPTESYNC.
  if (auto t = root->first("SAMPLERATE")) s.sampleRate = int(numAt(t, 1, 48000)) ? int(numAt(t, 1, 48000)) : 48000;
  if (auto t = root->first("PROJOFFS")) s.offset = numAt(t, 1);
  auto tm = root->first("TIMEMODE");
  if (tm && numAt(tm, 4) > 0)
    s.fps = numAt(tm, 4);
  else if (auto ss = root->first("SMPTESYNC"); ss && numAt(ss, 2) > 0)
    s.fps = numAt(ss, 2);
  if (auto m = root->child("MASTERFXLIST")) s.masterFx = parseFx(*m);

  // Step 2: walk all tracks in order.
  // REAPER does not nest folder tracks in the file. Instead every track carries an ISBUS
  // value that opens a folder (1) or closes one or more levels (2, -n). We keep a stack of
  // open folders so each track knows its depth, its parent and the mix of the folders above it.
  // Media files are shared: two items using the same file point to one Source object.
  std::map<std::string, std::shared_ptr<Source>> sources;
  int depth = 0;
  std::vector<std::string> parents;
  struct FolderMix {
    double volume, pan;
    std::string name;
    bool automated;
  };
  std::vector<FolderMix> folders;
  int ti = 0;
  for (auto &e : root->entries) {
    if (!e.child || e.child->tag != "TRACK") continue;
    const Node &tn = *e.child;
    Track tr;
    tr.index = ti++;
    auto nm = tn.first("NAME");
    tr.name = (nm && nm->size() > 1) ? (*nm)[1] : "Track " + std::to_string(tr.index + 1);
    if (auto pc = tn.first("PEAKCOL"); pc && pc->size() > 1) tr.color = nativeColor((*pc)[1]);
    if (auto fx = tn.child("FXCHAIN")) tr.fx = parseFx(*fx);

    // Placement in the folder tree, taken from the stack of open folders.
    tr.depth = depth;
    tr.parent = parents.empty() ? "" : parents.back();
    // track envelopes (active ones): REAPER stores pan envelopes inverted, +1 = hard left
    // (found while writing the AAF pan in 0.2.0, 2026-11-28; the direction was checked by Bernd in Nuendo).
    auto env = [&](const char *tag, bool isPan) {
      std::vector<EnvPoint> pts;
      const Node *e = tn.child(tag);
      if (!e) return pts;
      if (auto act = e->first("ACT"); act && act->size() > 1 && (*act)[1] == "0") return pts;
      for (auto &en : e->entries)
        if (!en.child && en.tok.size() > 2 && en.tok[0] == "PT") {
          EnvPoint p;
          p.time = numAt(&en.tok, 1);
          p.value = numAt(&en.tok, 2);
          if (isPan) p.value = -p.value;
          p.shape = en.tok.size() > 3 ? int(numAt(&en.tok, 3)) : 0;
          pts.push_back(p);
        }
      return pts;
    };

    // Volume and pan automation (post-FX envelopes, as shown in the track's envelope lanes).
    tr.volEnv = env("VOLENV2", false);
    tr.panEnv = env("PANENV2", true);

    // Static fader level (linear gain) and pan knob (-1 = left, +1 = right).
    if (auto vp = tn.first("VOLPAN")) {
      tr.volume = numAt(vp, 1, 1.0);
      tr.pan = numAt(vp, 2, 0.0);
    }

    // An envelope that never moves (one point, or all points at the same value) is no automation:
    // it sets the level or the pan for the whole track, so it takes the fader's or the knob's place.
    // This way a folder with a flat envelope (say -24 dB on a dialog stem) is folded into its tracks
    // like a fader, and a flat pan envelope at the center adds nothing to the AAF.
    // Why (2026-12-14, bug found in Bernd's DxEdit session, commit 7f08ccd, PR #8): the folder "DX Stem" had a
    // single-point volume envelope at -24 dB. It counted as folder automation and was left out, so the dialog came out
    // 24 dB too loud, and the single-point envelopes of other tracks went out as automation that never moves.
    auto flat = [](const std::vector<EnvPoint> &pts, double *v) {
      if (pts.empty()) return false;
      for (auto &p : pts)
        if (std::fabs(p.value - pts[0].value) > 1e-9) return false;
      *v = pts[0].value;
      return true;
    };
    double fv;
    if (flat(tr.volEnv, &fv)) {
      tr.volume = fv;
      tr.volEnv.clear();
    }
    if (flat(tr.panEnv, &fv)) {
      tr.pan = fv;
      tr.panEnv.clear();
    }

    // Folder tracks have no audio of their own in the AAF, so their fader levels are collected
    // here for the child track. Folder pans and automation cannot be folded in cleanly; they are
    // recorded here so the Pre-Flight can warn about them.
    // Change (2026-12-14, Bernd's choice, commit 406184a, PR #8): until 0.2.5 the folder faders were always multiplied
    // into the tracks. Now the writers do that only with the export window's option "Add folder levels to the tracks",
    // which starts off; folderGain is still collected here for it.
    for (auto &fm : folders) {
      tr.folderGain *= fm.volume;
      tr.folderAutomation = tr.folderAutomation || fm.automated;
      if (std::fabs(fm.pan) > 1e-6) tr.folderPans.push_back({fm.name, fm.pan});
    }

    // Open or close folder levels for the tracks that follow.
    if (auto bus = tn.first("ISBUS")) {
      int a = int(numAt(bus, 1)), b = int(numAt(bus, 2, -1));
      if (a == 1) {
        tr.isFolder = true;
        depth++;
        parents.push_back(tr.name);
        folders.push_back({tr.volume, tr.pan, tr.name, !tr.volEnv.empty() || !tr.panEnv.empty()});
      } else if (a == 2) {
        for (int k = 0; k < -b && !parents.empty(); k++) {
          depth--;
          parents.pop_back();
          if (!folders.empty()) folders.pop_back();
        }
      }
    }

    // Step 3: every item on this track. Only the active take is exported; position, length
    // and fades always belong to the item itself (the first take block).
    for (auto &ie : tn.entries) {
      if (!ie.child || ie.child->tag != "ITEM") continue;
      const Node &it = *ie.child;
      int sel = 0;
      auto takes = splitTakes(it, &sel);
      const Take &t0 = takes[0];
      const Take &tk = takes[sel];
      double pos = numAt(t0.get("POSITION"), 1), len = numAt(t0.get("LENGTH"), 1);
      const Node *src = nullptr;
      for (auto *c : tk.children)
        if (c->tag == "SOURCE") {
          src = c;
          break;
        }

      // The source type tells us what the item is: WAVE, MP3, FLAC ... are audio,
      // VIDEO, MIDI, EMPTY (notes) and so on are not. A SECTION source (reversed or
      // looped section) wraps the real file in a nested SOURCE block.
      std::string kind = (src && !src->args.empty()) ? src->args[0] : "";
      if (kind == "SECTION" && src->child("SOURCE")) {
        src = src->child("SOURCE");
        kind = src->args.empty() ? "" : src->args[0];
      }
      auto tnm = tk.get("NAME");
      if (!tnm) tnm = t0.get("NAME");
      std::string iname = (tnm && tnm->size() > 1) ? (*tnm)[1] : "";

      // Non-audio items do not go into the AAF. They are listed so the user can see what is
      // left out, and video items are remembered for the guide mix (its length follows the video).
      // Bernd's decision (2026-12-09): no video inside the AAF. Pro Tools takes picture from an AAF only as Avid MXF
      // (DNxHD), and an MP4 is imported separately anyway; the export window can copy the video along instead.
      if (!kAudioSources.count(kind)) {
        bool notes = it.child("NOTES") != nullptr;
        NonAudio n{nonAudioKind(kind), tr.name, pos, len, iname};
        if (n.name.empty()) {
          std::string k = kind;
          for (auto &ch : k) ch = (char)std::tolower((unsigned char)ch);
          n.name = notes ? "notes" : k;
        }
        s.nonaudio.push_back(n);
        if (kind == "VIDEO" && src) {
          auto f = src->first("FILE");
          std::string vf = (f && f->size() > 1) ? (*f)[1] : "";
          s.videos.push_back({isAbs(vf) || vf.empty() ? vf : base + "/" + vf, pos});
        }
        continue;
      }

      // Audio item: copy timing, fades, gain, channel mode and mute state into a Clip.
      Clip c;
      c.name = iname.empty() ? "clip" : iname;
      c.position = pos;
      c.length = len;
      c.offset = numAt(tk.get("SOFFS"), 1);
      // FADEIN shape len autolen ...: an auto-crossfade length (> 0) wins over the manual one
      auto eff = [](const std::vector<std::string> *v) {
        if (!v) return 0.0;
        double a = numAt(v, 3);
        return a > 0 ? a : numAt(v, 2);
      };
      auto fi = t0.get("FADEIN"), fo = t0.get("FADEOUT");
      c.fadeInShape = int(numAt(fi, 1));
      c.fadeIn = eff(fi);
      c.fadeOutShape = int(numAt(fo, 1));
      c.fadeOut = eff(fo);
      auto vp = tk.get("VOLPAN");
      c.gain = vp ? numAt(vp, 1, 1.0) : 1.0;
      auto cm = tk.get("CHANMODE");
      if (!cm) cm = t0.get("CHANMODE");
      c.chanmode = cm ? int(numAt(cm, 1)) : 0;
      auto mu = t0.get("MUTE");
      c.muted = mu && numAt(mu, 1) == 1;

      // Anything REAPER does to the audio that AAF cannot describe is collected in
      // needsRender. The export then offers to render those items to new files first.
      // Why (2026-11-28, 0.2.0 / commit b57c9d1): without it a pitched or sped-up item would arrive at the mixer as
      // its plain original file. Since 0.3 (2026-12-13, commit 0bb2d61) the choice sits in the export window
      // ("Render" / "As they are") instead of a Yes / No / Cancel message box.
      if (auto pr = tk.get("PLAYRATE")) {
        c.playrate = numAt(pr, 1, 1.0);
        if (std::fabs(c.playrate - 1.0) > 1e-9) c.needsRender.push_back("playrate");
        if (pr->size() > 3 && std::fabs(numAt(pr, 3)) > 1e-9) c.needsRender.push_back("pitch");
      }
      for (auto *ch : tk.children)
        if (ch->tag == "TAKEFX") {
          c.needsRender.push_back("take FX");
          break;
        }
      if (tk.get("SM")) c.needsRender.push_back("stretch markers");
      c.takes = int(takes.size());

      // Item color, falling back to the track color.
      auto ic = t0.get("COLOR");
      c.color = (ic && ic->size() > 1) ? nativeColor((*ic)[1]) : "";
      if (c.color.empty()) c.color = tr.color;

      // Find the media file on disk. Relative paths are relative to the project folder.
      auto ff = src ? src->first("FILE") : nullptr;
      std::string f = (ff && ff->size() > 1) ? (*ff)[1] : "";
      std::string full = isAbs(f) ? f : base + "/" + f;
      if (!fileExists(full)) {
        // moved project: look next to the .rpp and in its media folders, like REAPER does
        std::string b2 = baseName(f);
        for (const char *d : {"", "media", "Media", "Audio", "audio"}) {
          std::string cand = base + "/" + (*d ? std::string(d) + "/" : "") + b2;
          if (fileExists(cand)) {
            full = cand;
            break;
          }
        }
      }

      // Read the file header only once per file: channel count, sample rate, bit depth, length.
      auto &sp = sources[full];
      if (!sp) {
        sp = std::make_shared<Source>();
        sp->path = full;
        sp->exists = fileExists(full);
        std::string lo = full;
        for (auto &ch : lo) ch = (char)std::tolower((unsigned char)ch);
        sp->isWav =
            lo.size() > 4 && (lo.compare(lo.size() - 4, 4, ".wav") == 0 || lo.compare(lo.size() - 4, 4, ".bwf") == 0);
        if (sp->exists && sp->isWav) readWav(*sp);
      }
      c.source = sp;
      if (sp->channels) tr.channels = std::max(tr.channels, c.channels());
      tr.clips.push_back(c);
    }

    // Clips are kept in timeline order; the AAF writer relies on this for fades and gaps.
    std::stable_sort(tr.clips.begin(), tr.clips.end(),
                     [](const Clip &a, const Clip &b) { return a.position < b.position; });
    s.tracks.push_back(std::move(tr));
  }

  // Step 4: check the finished session and collect warnings for the Pre-Flight window.
  preflight(s);
  return s;
}

// Reads a .rpp file from disk (see parseRpp).
Session loadRpp(const std::string &path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("can't read " + path);
  std::stringstream ss;
  ss << f.rdbuf();
  return parseRpp(ss.str(), path);
}

// ------------------------------------------------------------------ non-audio sorting
void probeWav(Source &s) {
  readWav(s);
}

// See session.h. The file is read whole, its data chunk resized, and written back. A guide mix
// is a few hundred megabytes at most, so this is quick enough and keeps the code simple.
// Why (2026-12-13, bug reported by Bernd, PR #3, confirmed by Bernd the same day): REAPER cuts a custom render range
// down to whole milliseconds. The guide for the 5.066667 s SpottingDemo video (152 frames at 30 fps) came out 5.066 s,
// 243,168 instead of 243,200 samples, and ended just before the video in Pro Tools and Nuendo. Asking REAPER for the
// exact range can't work, so the guide is rendered a little wider and cut here to the sample.
long long fitWavLength(const std::string &path, long long skip, long long frames) {
  // Step 1: read the whole file; only plain RIFF WAV files (not RF64) are handled.
  std::ifstream in(path, std::ios::binary);
  if (!in) return -1;
  std::vector<unsigned char> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) return -1;

  // Step 2: find the fmt chunk (for the frame size) and the data chunk.
  size_t pos = 12, dataPos = 0, dataSize = 0;
  unsigned frameBytes = 0;
  while (pos + 8 <= b.size()) {
    size_t size = rd32(&b[pos + 4]);
    if (!std::memcmp(&b[pos], "fmt ", 4) && size >= 16 && pos + 8 + 16 <= b.size())
      frameBytes = rd16(&b[pos + 8 + 12]);  // block align = channels * bytes per sample
    if (!std::memcmp(&b[pos], "data", 4)) {
      dataPos = pos;
      dataSize = std::min(size, b.size() - pos - 8);
      break;
    }
    pos += 8 + size + (size & 1);
  }
  if (!dataPos || !frameBytes) return -1;
  long long had = (long long)(dataSize / frameBytes);
  if (skip < 0) skip = 0;
  if (skip == 0 && had == frames) return had;

  // Step 3: build the new file: everything before the data, the data from `skip` on, cut or
  // padded with zeros (silence for PCM and for float), then every chunk that came after it.
  size_t oldEnd = dataPos + 8 + dataSize + (dataSize & 1);
  size_t newSize = (size_t)frames * frameBytes;
  std::vector<unsigned char> o(b.begin(), b.begin() + dataPos + 8);
  size_t from = std::min((size_t)skip * frameBytes, dataSize);
  size_t keep = std::min(dataSize - from, newSize);
  o.insert(o.end(), b.begin() + dataPos + 8 + from, b.begin() + dataPos + 8 + from + keep);
  o.resize(o.size() + (newSize - keep), 0);
  if (newSize & 1) o.push_back(0);
  if (oldEnd < b.size()) o.insert(o.end(), b.begin() + oldEnd, b.end());

  // Step 4: write the new data size and the new RIFF size into the headers.
  auto wr32 = [&](size_t at, unsigned long long v) {
    for (int i = 0; i < 4; i++) o[at + i] = (unsigned char)(v >> (8 * i));
  };
  if (newSize > 0xFFFFFFFFull || o.size() - 8 > 0xFFFFFFFFull) return -1;
  wr32(dataPos + 4, newSize);
  wr32(4, o.size() - 8);

  // Step 5: write it back over the old file.
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.write((const char *)o.data(), (std::streamsize)o.size())) return -1;
  return had;
}

// See session.h: which source channels the take plays, after REAPER's channel mode.
// Why (2026-11-28, 0.2.0 / commit b57c9d1): an item set to "left only" or "mono downmix" would otherwise travel as
// the full stereo file, and the mixer would hear something else than in REAPER.
std::vector<int> Clip::chanmap() const {
  int n = (source && source->channels) ? source->channels : 1;
  int m = chanmode;
  std::vector<int> r;
  if (n == 1 || m == 0 || m < 0) {
    for (int i = 0; i < n; i++) r.push_back(i);
  } else if (m == 1) {
    r = {1, 0};
    for (int i = 2; i < n; i++) r.push_back(i);
  } else if (m == 2) {
    r = {-1};
  } else if (m < 67) {
    r = {std::min(m - 3, n - 1)};
  } else {
    int a = std::min(m - 67, n - 1);
    r = {a, std::min(a + 1, n - 1)};
  }
  return r;
}

// Moves MIDI, video, notes and other non-audio items onto their own tracks ("NON-AUDIO - MIDI" ...)
// at the end of the project text. Returns the new text; `moved` lists how many of each kind.
std::string sortNonAudio(const std::string &text, std::vector<std::pair<std::string, int>> *moved) {
  static const char *order[] = {"VIDEO", "MIDI", "NOTES", "SUBPROJECT", "GENERATOR", "OTHER"};
  static const std::map<std::string, std::string> trackName = {{"MIDI", "NON-AUDIO \xE2\x80\x93 MIDI"},
                                                               {"VIDEO", "NON-AUDIO \xE2\x80\x93 VIDEO"},
                                                               {"NOTES", "NON-AUDIO \xE2\x80\x93 NOTES"},
                                                               {"SUBPROJECT", "NON-AUDIO \xE2\x80\x93 SUBPROJECTS"},
                                                               {"GENERATOR", "NON-AUDIO \xE2\x80\x93 GENERATORS"},
                                                               {"OTHER", "NON-AUDIO \xE2\x80\x93 OTHER"}};

  // This works on the plain text, line by line, so everything we don't touch stays
  // byte-for-byte as REAPER wrote it. (Part of AAFugo since 0.1, 2026-11-26, commit acc767f.)
  std::vector<std::string> lines;
  {
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) lines.push_back(l);
  }

  // Non-audio item blocks are cut out of their tracks and collected here by kind.
  // `depth` counts the open <...> blocks: 1 = inside the project, 2 = inside a track.
  std::map<std::string, std::vector<std::vector<std::string>>> buckets;
  std::vector<std::string> out;
  int depth = 0;
  bool inTrack = false;
  for (size_t i = 0; i < lines.size(); i++) {
    std::string s = trim(lines[i]);
    if (!s.empty() && s[0] == '<') {
      auto t = tokenize(s.substr(1));
      std::string tag = t.empty() ? "" : t[0];
      if (depth == 1 && tag == "TRACK") inTrack = true;
      if (depth == 2 && inTrack && tag == "ITEM") {
        // Copy the complete <ITEM ...> ... > block, including nested blocks.
        std::vector<std::string> block;
        int d = 0;
        for (; i < lines.size(); i++) {
          block.push_back(lines[i]);
          std::string bs = trim(lines[i]);
          if (!bs.empty() && bs[0] == '<')
            d++;
          else if (bs == ">" && --d == 0)
            break;
        }

        // Parse just this item to find the source type of its active take.
        std::string joined;
        for (auto &b : block) joined += b + "\n";
        auto tree = parseTree(joined);
        const Node *item = nullptr;
        for (auto &e : tree->entries)
          if (e.child) item = e.child;
        std::string kind;
        if (item) {
          int sel = 0;
          auto takes = splitTakes(*item, &sel);
          const Node *src = nullptr;
          for (auto *c : takes[sel].children)
            if (c->tag == "SOURCE") {
              src = c;
              break;
            }
          kind = (src && !src->args.empty()) ? src->args[0] : "";
          if (kind == "SECTION" && src->child("SOURCE") && !src->child("SOURCE")->args.empty())
            kind = src->child("SOURCE")->args[0];
        }

        // Audio items stay where they are, everything else goes into its bucket.
        if (kAudioSources.count(kind))
          out.insert(out.end(), block.begin(), block.end());
        else
          buckets[nonAudioKind(kind)].push_back(block);
        continue;
      }
      depth++;
    } else if (s == ">") {
      depth--;
      if (depth == 1) inTrack = false;

      // The project's closing ">" is next: just before it, append one new track per kind
      // holding all the items we collected, in a fixed order (video first).
      if (depth == 0) {
        for (const char *k : order) {
          auto it = buckets.find(k);
          if (it == buckets.end()) continue;
          out.push_back("  <TRACK");
          out.push_back("    NAME \"" + trackName.at(k) + "\"");
          for (auto &b : it->second) out.insert(out.end(), b.begin(), b.end());
          out.push_back("  >");
          if (moved) moved->push_back({k, int(it->second.size())});
        }
      }
    }
    out.push_back(lines[i]);
  }
  std::string r;
  for (auto &l : out) r += l + "\n";
  return r;
}

// The folders whose level is not 0 dB, named with their level (see session.h). A folder with moving
// automation is left out here: that never goes into the tracks.
// Why (2026-12-14, commit f9e17d4, PR #8): the export window names the folders next to the option "Add folder levels
// to the tracks", so the user sees what the option would change before switching it on.
std::string folderLevelsText(const Session &s) {
  std::string out;
  int n = 0;
  for (auto &t : s.tracks) {
    if (!t.isFolder || !t.volEnv.empty() || std::fabs(t.volume - 1.0) < 1e-6) continue;
    if (++n > 3) continue;
    char b[64];
    if (t.volume <= 0)
      std::snprintf(b, sizeof b, " -inf dB");
    else
      std::snprintf(b, sizeof b, " %+.1f dB", 20 * std::log10(t.volume));
    std::string db = b;
    if (db.size() > 5 && db.compare(db.size() - 5, 5, ".0 dB") == 0) db = db.substr(0, db.size() - 5) + " dB";
    out += (out.empty() ? "" : ", ") + t.name + db;
  }
  if (n > 3) out += " and " + std::to_string(n - 3) + " more";
  return out;
}

}  // namespace aafugo
