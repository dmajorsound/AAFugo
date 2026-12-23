// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The Pre-Flight checks (see preflight.h), one method per subject. They run in the order in which the list shows them.

#include "preflight.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "lanes.h"
#include "text.h"

namespace aafugo {

namespace {

// "3 muted items": a number with its noun, plural when needed. `after` follows the noun.
std::string count(size_t n, const std::string &noun, const std::string &after = "") {
  return std::to_string(n) + " " + noun + plural(n) + after;
}

// True when a pan knob or envelope moves a track out of the middle.
bool isPanned(const Track &t) {
  return std::fabs(t.pan) > 1e-6 || !t.panEnv.empty();
}

// Names for a detail line: the first `limit` of them, and how many there are in all.
class NameList {
 public:
  explicit NameList(size_t limit) : limit_(limit) {}
  void add(const std::string &name) {
    if (count_++ < limit_) appendTo(&text_, name);
  }
  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  bool cut() const { return count_ > limit_; }
  const std::string &text() const { return text_; }

 private:
  size_t limit_, count_ = 0;
  std::string text_;
};

class PreFlight {
 public:
  explicit PreFlight(const Session &s) : s_(s) {}

  std::vector<Finding> run() {
    checkItems();
    checkNameLengths();
    checkCrossfades();
    checkLanes();
    checkPlugins();
    checkRendering();
    checkNonAudio();
    checkDuplicateNames();
    checkPans();
    checkFolders();
    checkChannelModes();
    checkFloatAudio();
    checkSampleRates();
    return std::move(findings_);
  }

 private:
  void add(const char *level, const std::string &title, const std::string &detail) {
    findings_.push_back({level, title, detail});
  }

  // Short location text for a finding: "Track 01:00:12:05".
  std::string where(const Track &t, const Clip &c) const { return t.name + " " + s_.tc(c.position); }

  void checkItems();
  void checkNameLengths();
  void checkCrossfades();
  void checkLanes();
  void checkPlugins();
  void checkRendering();
  void checkNonAudio();
  void checkDuplicateNames();
  void checkPans();
  void checkFolders();
  void checkChannelModes();
  void checkFloatAudio();
  void checkSampleRates();

  static constexpr size_t kPlaces = 3;  // how many places a detail line names
  static constexpr size_t kTracks = 4;  // how many tracks a detail line names

  const Session &s_;
  std::vector<Finding> findings_;
};

// Item-level findings: offline media, extra takes, muted and empty items.
void PreFlight::checkItems() {
  NameList offline(kPlaces), muted(kPlaces), tiny(kPlaces);
  size_t multi = 0;
  for (auto &t : s_.tracks)
    for (auto &c : t.clips) {
      if (!c.source || !c.source->exists) offline.add(where(t, c));
      if (c.takes > 1) multi++;
      if (c.muted) muted.add(where(t, c));
      if (std::llround(c.length * s_.sampleRate) < 1) tiny.add(where(t, c));
    }
  if (!offline.empty()) add("problem", count(offline.size(), "item", " with offline media"), offline.text());
  if (multi) add("warning", count(multi, "item", " with more than one take"), "Only the active take flies");
  if (!muted.empty()) add("warning", count(muted.size(), "muted item"), muted.text() + " - stays home");
  if (!tiny.empty())
    add("warning", count(tiny.size(), "empty item", " (shorter than a sample)"), tiny.text() + " - stays home");
}

// Pro Tools cuts track names after 31 characters (characters, not bytes: an umlaut counts once).
// Why characters (2026-12-12, bug, PR #1): counted in bytes, names with umlauts were warned about too early.
void PreFlight::checkNameLengths() {
  for (auto &t : s_.tracks)
    if (utf8Length(t.name) > 31) add("warning", "Track name too long", "\"" + t.name + "\" will be shortened");
}

// Overlapping items become crossfades in the AAF. AAF crossfades are always symmetric,
// so an uneven REAPER crossfade (fade-out and fade-in of different length) is evened out.
void PreFlight::checkCrossfades() {
  for (auto &t : s_.tracks) {
    const Clip *prev = nullptr;
    for (auto &c : t.clips) {
      if (c.muted) continue;
      if (prev && c.position < prev->end() - 1e-9) {
        const double overlap = prev->end() - c.position;
        if (std::fabs(prev->fadeOut - overlap) > 0.002 || std::fabs(c.fadeIn - overlap) > 0.002) {
          char seconds[32];
          std::snprintf(seconds, sizeof seconds, ": %.3f s", overlap);
          add("note", "Crossfade made symmetric", where(t, c) + seconds);
        }
      }
      prev = &c;
    }
  }
}

void PreFlight::checkLanes() {
  NameList shortened(kPlaces), stacked(kTracks);
  for (auto &t : s_.tracks) {
    const auto trackLanes = lanes(t, s_.sampleRate);
    if (trackLanes.size() > 1) stacked.add(t.name);
    for (auto &lane : trackLanes) {
      const auto plan = planLane(lane, s_.sampleRate);
      for (size_t k = 0; k < plan.size(); k++)
        if (plan[k].fadeShortened) shortened.add(where(t, *lane[k]));
    }
  }

  // Fades that would lie over a crossfade or over each other are shortened (see planLane):
  // AAF does not allow it, and Pro Tools would turn such a fade into a hard cut.
  // Why a note (2026-12-13, PR #5): the export changes the fade length on its own, so the mixer should know where.
  if (!shortened.empty())
    add("note", count(shortened.size(), "fade", " shortened to fit"),
        shortened.text() + " - a fade can't overlap a crossfade in an AAF");

  // Items that overlap without a crossfade cannot share one AAF track. They are spread
  // over extra tracks ("lanes"); tell the user which tracks this affects.
  if (!stacked.empty()) add("note", "Stacked items go on extra tracks", stacked.text());
}

// Plugins never travel in an AAF; they are listed in the flight report instead.
void PreFlight::checkPlugins() {
  size_t n = s_.masterFx.size();
  for (auto &t : s_.tracks) n += t.fx.size();
  if (n)
    add("note", std::to_string(n) + " plugins on tracks, folders and master",
        "They don't travel in an AAF - listed with settings in the flight report");
}

// Items that will be rendered before the export, and why (take FX, playrate ...).
void PreFlight::checkRendering() {
  size_t n = 0;
  std::set<std::string> reasons;
  for (auto &t : s_.tracks)
    for (auto &c : t.clips) {
      if (c.needsRender.empty() || c.muted) continue;
      n++;
      reasons.insert(c.needsRender.begin(), c.needsRender.end());
    }
  if (!n) return;
  std::string why;
  for (auto &r : reasons) appendTo(&why, r);
  add("note", count(n, "item", " will be rendered"), why);
}

// MIDI, video, notes and other items that are not audio stay out of the AAF.
void PreFlight::checkNonAudio() {
  if (s_.nonAudio.empty()) return;
  std::string kinds;
  for (auto &k : s_.nonAudio) appendTo(&kinds, std::to_string(k.second) + " " + k.first);
  add("note", count((size_t)s_.nonAudioItems(), "non-audio item", " sorted out"), kinds);
}

// Duplicate track names are numbered in the AAF.
void PreFlight::checkDuplicateNames() {
  std::map<std::string, int> seen;
  std::string twice;
  for (auto &t : s_.tracks)
    if (++seen[t.name] == 2) appendTo(&twice, t.name);
  if (!twice.empty()) add("note", "Duplicate track names get a number", twice + " - the second one gets (2)");
}

void PreFlight::checkPans() {
  NameList stereo(kTracks), mono(kTracks);
  for (auto &t : s_.tracks)
    if (!t.isFolder && isPanned(t)) (t.channels == 2 ? stereo : mono).add(t.name);

  // An AAF can't carry the pan of a stereo track.
  if (!stereo.empty()) add("warning", "Pan on stereo tracks stays out", stereo.text());

  // DaVinci Resolve reads the AAF but not its pan ("Mono Audio Pan is not supported"): the clips
  // arrive in the middle, and the guide mix comes in as two mono tracks (Guide.L, Guide.R) that
  // both sit in the middle too. Pro Tools, Nuendo and Cubase read the pan, so this is only a note.
  // Why (2026-12-14, Bernd's test in Resolve, commits a7d878f and 9cde4b3, PR #8): Resolve's import log warned
  // five times "Effect type 'Mono Audio Pan' is not supported in this release", once for each panned track and for
  // Guide.L / .R. So the mixer is told which tracks to pan by hand.
  if (!mono.empty())
    add("note", "Resolve leaves the pan of " + count(mono.size(), "track", " out"),
        mono.text() + (mono.cut() ? " ..." : "") +
            " - set it by hand in Fairlight, and pan Guide.L / .R hard left and right");
}

// Since the folder option of 2026-12-14 (PR #8) only folder faders and flat folder envelopes can travel, and only
// when the user switches the option on; folder pan and moving folder automation never do.
void PreFlight::checkFolders() {
  NameList names(kTracks);
  for (auto &t : s_.tracks)
    if (!t.isFolder && (t.folderAutomation || t.folderPan)) names.add(t.name);
  if (!names.empty())
    add("warning", "Folder pan or automation stays out",
        names.text() + " - folder faders only with \"Add folder levels to the tracks\"");
}

void PreFlight::checkChannelModes() {
  size_t n = 0;
  for (auto &t : s_.tracks)
    for (auto &c : t.clips)
      if (c.chanmode) n++;
  if (n)
    add("note", count(n, "item", " with a channel mode (mono, left, right, reverse)"),
        "AAF follows them; DAWproject exports the full file for now");
}

// Float files become 24-bit in an AAF (see ChannelReader in wav.h).
// Why a note (2026-12-23, together with the float fix): peaks over 0 dBFS come back as clip gain that is not in the
// REAPER session, so the user should know where it comes from.
void PreFlight::checkFloatAudio() {
  std::set<std::string> files;
  for (auto &t : s_.tracks)
    for (auto &c : t.clips)
      if (c.plays() && c.source->isFloat) files.insert(c.source->path);
  if (!files.empty())
    add("note", count(files.size(), "file", " with 32-bit float audio"),
        "An AAF gets them as 24-bit; peaks over 0 dBFS are kept with clip gain");
}

// Last check: every media file must share the project sample rate. If it does,
// finish with a green line that sums up sample rate, frame rate and start timecode.
void PreFlight::checkSampleRates() {
  std::set<int> others;
  for (auto &t : s_.tracks)
    for (auto &c : t.clips)
      if (c.source && c.source->sampleRate && c.source->sampleRate != s_.sampleRate)
        others.insert(c.source->sampleRate);
  if (!others.empty()) {
    std::string rates;
    for (int r : others) appendTo(&rates, std::to_string(r) + " Hz");
    add("problem", "Media at another sample rate", rates);
    return;
  }
  char b[96];
  std::snprintf(b, sizeof b, "%d Hz - %g fps - starts ", s_.sampleRate, s_.fps);
  add("ok", "Sample rate, frame rate and start TC", b + s_.tc(0));
}

}  // namespace

std::vector<Finding> preFlight(const Session &s) {
  return PreFlight(s).run();
}

}  // namespace aafugo
