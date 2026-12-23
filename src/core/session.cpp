// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Reading a REAPER project into the session model (see session.h). ProjectReader goes through the project from the
// outside in: project settings, tracks, items. The Pre-Flight list is made in preflight.cpp.

#include "session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>
#include <stdexcept>

#include "files.h"
#include "preflight.h"
#include "rpp_tree.h"
#include "text.h"
#include "wav.h"

namespace aafugo {

using rpp::Line;
using rpp::Node;
using rpp::numAt;
using rpp::Take;
using rpp::textAt;

namespace {

// REAPER custom color: native | 0x1000000. The .rpp keeps 0xBBGGRR on every platform
// (checked with a macOS session: "voice FX" PEAKCOL 16799752 is orange).
// Noted with the AAF writer in C++ (2026-11-28, 0.2.0 / commit b57c9d1), so that clip colors are read the same way
// on every platform.
std::string nativeColor(const std::string &v) {
  long long c = (long long)rpp::num(v);
  if (!(c & 0x1000000)) return "";
  c &= 0xFFFFFF;
  char b[8];
  std::snprintf(b, sizeof b, "#%02X%02X%02X", int(c & 255), int((c >> 8) & 255), int((c >> 16) & 255));
  return b;
}

// Reads an <FXCHAIN> block: name, type, bypass state and the stored plugin state.
std::vector<Plugin> readPlugins(const Node *chain) {
  static const std::set<std::string> kPluginTags = {"VST", "VST3", "AU", "JS", "CLAP", "DX", "LV2", "VIDEO_EFFECT"};
  std::vector<Plugin> out;
  if (!chain) return out;
  bool bypassed = false;  // the BYPASS line stands before the plugin it belongs to
  for (auto &e : chain->entries) {
    if (!e.child) {
      if (textAt(&e.tok, 0) == "BYPASS") bypassed = textAt(&e.tok, 1) == "1";
      continue;
    }
    const Node &n = *e.child;
    if (!kPluginTags.count(n.tag)) continue;
    Plugin p;
    p.type = n.tag;
    p.name = n.args.empty() ? n.tag : n.args[0];
    if (n.tag == "JS") p.name = "JS: " + p.name;
    p.bypassed = bypassed;
    for (auto &l : n.entries)
      if (!l.child && !l.tok.empty()) p.state.push_back(l.tok[0]);
    out.push_back(std::move(p));
    bypassed = false;
  }
  return out;
}

// Reads one envelope of a track. Empty when the track has none or it is switched off.
Envelope readEnvelope(const Node &track, const char *tag) {
  Envelope env;
  const Node *block = track.child(tag);
  if (!block || textAt(block->first("ACT"), 1) == "0") return env;
  for (auto &e : block->entries)
    if (!e.child && e.tok.size() > 2 && e.tok[0] == "PT")
      env.push_back({numAt(&e.tok, 1), numAt(&e.tok, 2), int(numAt(&e.tok, 3))});
  return env;
}

// The length of a FADEIN or FADEOUT line ("FADEIN shape length autolength ..."):
// an auto-crossfade length (> 0) wins over the manual one.
double fadeLength(const Line *fade) {
  const double automatic = numAt(fade, 3);
  return automatic > 0 ? automatic : numAt(fade, 2);
}

// Anything REAPER does to the audio that AAF cannot describe. The export offers to render those items to new files
// first. Why (2026-11-28, 0.2.0 / commit b57c9d1): without it a pitched or sped-up item would arrive at the mixer as
// its plain original file. Since 0.3 (2026-12-13, commit 0bb2d61) the choice sits in the export window
// ("Render" / "As they are") instead of a Yes / No / Cancel message box.
std::vector<std::string> renderReasons(const Take &take) {
  std::vector<std::string> reasons;
  const Line *rate = take.get("PLAYRATE");
  if (std::fabs(numAt(rate, 1, 1.0) - 1.0) > 1e-9) reasons.push_back("playrate");
  if (std::fabs(numAt(rate, 3)) > 1e-9) reasons.push_back("pitch");
  if (take.child("TAKEFX")) reasons.push_back("take FX");
  if (take.get("SM")) reasons.push_back("stretch markers");
  return reasons;
}

// Reads a whole session from the tree of a .rpp file: project settings (sample rate, frame rate, start
// offset), tracks with folders, fader, pan and envelopes, items with their active take, fades,
// gain, channel mode and source file, plugins on tracks, folders and the master.
class ProjectReader {
 public:
  // The session name is the file name without its extension; relative media paths are
  // resolved against the folder the .rpp lives in.
  explicit ProjectReader(const std::string &path) : folder_(dirName(path)) { session_.name = stem(path); }

  Session read(const Node &file) {
    for (auto &e : file.entries)
      if (e.child) {
        readProject(*e.child);
        break;
      }
    return std::move(session_);
  }

 private:
  // An open folder track: what it does to the tracks inside it.
  struct Folder {
    double volume;
    bool panned, automated;
  };

  void readProject(const Node &project);
  void readSettings(const Node &project);
  void readTrack(const Node &node);
  static void readMix(const Node &node, Track *track);
  void applyFolders(Track *track) const;
  void openOrCloseFolders(const Line *bus, Track *track);
  void readItem(const Node &item, Track *track);
  std::shared_ptr<Source> sourceOf(const std::string &file);
  std::string locate(const std::string &file) const;

  Session session_;
  std::string folder_;               // where the .rpp is
  std::vector<Folder> openFolders_;  // the folders around the track being read, the innermost last
  std::map<std::string, std::shared_ptr<Source>> sources_;  // by the file name in the project
};

void ProjectReader::readProject(const Node &project) {
  readSettings(project);
  session_.masterFx = readPlugins(project.child("MASTERFXLIST"));
  for (auto &e : project.entries)
    if (e.child && e.child->tag == "TRACK") readTrack(*e.child);
}

// Project-wide settings: sample rate, project start offset and the frame rate.
// The frame rate comes from TIMEMODE if it is set there, otherwise from SMPTESYNC.
void ProjectReader::readSettings(const Node &project) {
  if (int rate = int(numAt(project.first("SAMPLERATE"), 1))) session_.sampleRate = rate;
  session_.offset = numAt(project.first("PROJOFFS"), 1);
  const double timeMode = numAt(project.first("TIMEMODE"), 4), smpteSync = numAt(project.first("SMPTESYNC"), 2);
  if (timeMode > 0)
    session_.fps = timeMode;
  else if (smpteSync > 0)
    session_.fps = smpteSync;
}

void ProjectReader::readTrack(const Node &node) {
  Track track;
  track.index = int(session_.tracks.size());
  track.name = textAt(node.first("NAME"), 1, "Track " + std::to_string(track.index + 1));
  track.color = nativeColor(textAt(node.first("PEAKCOL"), 1));
  track.fx = readPlugins(node.child("FXCHAIN"));
  track.depth = int(openFolders_.size());
  readMix(node, &track);
  applyFolders(&track);
  openOrCloseFolders(node.first("ISBUS"), &track);
  for (auto &e : node.entries)
    if (e.child && e.child->tag == "ITEM") readItem(*e.child, &track);

  // Clips are kept in timeline order; the AAF writer relies on this for fades and gaps.
  std::stable_sort(track.clips.begin(), track.clips.end(),
                   [](const Clip &a, const Clip &b) { return a.position < b.position; });
  session_.tracks.push_back(std::move(track));
}

// The track's level and pan: fader and knob, and the active envelopes (post-FX envelopes, as shown in the track's
// envelope lanes).
void ProjectReader::readMix(const Node &node, Track *track) {
  // Static fader level (linear gain) and pan knob (-1 = left, +1 = right).
  const Line *mix = node.first("VOLPAN");
  track->volume = numAt(mix, 1, 1.0);
  track->pan = numAt(mix, 2, 0.0);

  // REAPER stores pan envelopes inverted, +1 = hard left
  // (found while writing the AAF pan in 0.2.0, 2026-11-28; the direction was checked by Bernd in Nuendo).
  track->volEnv = readEnvelope(node, "VOLENV2");
  track->panEnv = readEnvelope(node, "PANENV2");
  for (auto &p : track->panEnv) p.value = -p.value;

  // An envelope that never moves (one point, or all points at the same value) is no automation:
  // it sets the level or the pan for the whole track, so it takes the fader's or the knob's place.
  // This way a folder with a flat envelope (say -24 dB on a dialog stem) is folded into its tracks
  // like a fader, and a flat pan envelope at the center adds nothing to the AAF.
  // Why (2026-12-14, bug found in Bernd's DxEdit session, commit 7f08ccd, PR #8): the folder "DX Stem" had a
  // single-point volume envelope at -24 dB. It counted as folder automation and was left out, so the dialog came out
  // 24 dB too loud, and the single-point envelopes of other tracks went out as automation that never moves.
  if (isFlat(track->volEnv, &track->volume)) track->volEnv.clear();
  if (isFlat(track->panEnv, &track->pan)) track->panEnv.clear();
}

// Folder tracks have no audio of their own in the AAF, so their fader levels are collected
// here for the child track. Folder pans and automation cannot be folded in cleanly; they are
// recorded here so the Pre-Flight can warn about them.
// Change (2026-12-14, Bernd's choice, commit 406184a, PR #8): until 0.2.5 the folder faders were always multiplied
// into the tracks. Now the writers do that only with the export window's option "Add folder levels to the tracks",
// which starts off; folderGain is still collected here for it.
void ProjectReader::applyFolders(Track *track) const {
  for (auto &f : openFolders_) {
    track->folderGain *= f.volume;
    track->folderAutomation |= f.automated;
    track->folderPan |= f.panned;
  }
}

// REAPER does not nest folder tracks in the file. Instead every track carries an ISBUS
// value that opens a folder (1) or closes one or more levels (2, -n) for the tracks that follow. We keep a stack of
// open folders so each track knows its depth and the mix of the folders above it.
void ProjectReader::openOrCloseFolders(const Line *bus, Track *track) {
  const int what = int(numAt(bus, 1)), levels = int(numAt(bus, 2, -1));
  if (what == 1) {
    track->isFolder = true;
    openFolders_.push_back(
        {track->volume, std::fabs(track->pan) > 1e-6, !track->volEnv.empty() || !track->panEnv.empty()});
  } else if (what == 2) {
    for (int k = 0; k < -levels && !openFolders_.empty(); k++) openFolders_.pop_back();
  }
}

// Reads one item. Only the active take is exported; position, length
// and fades always belong to the item itself (the first take block).
void ProjectReader::readItem(const Node &item, Track *track) {
  int selected = 0;
  const std::vector<Take> takes = rpp::splitTakes(item, &selected);
  const Take &own = takes[0];
  const Take &take = takes[selected];

  // The source type tells us what the item is: WAVE, MP3, FLAC ... are audio,
  // VIDEO, MIDI, EMPTY (notes) and so on are not. Non-audio items do not go into the AAF; they are
  // counted so the user can see what is left out.
  // Bernd's decision (2026-12-09): no video inside the AAF. Pro Tools takes picture from an AAF only as Avid MXF
  // (DNxHD), and an MP4 is imported separately anyway; the export window can copy the video along instead.
  const Node *media = rpp::mediaSource(take);
  const std::string type = rpp::sourceType(media);
  if (!rpp::isAudioType(type)) {
    session_.nonAudio[rpp::nonAudioKind(type)]++;
    return;
  }

  // Name and channel mode come from the take, or from the item when the take has none.
  auto takeOrItem = [&](const char *key) {
    const Line *line = take.get(key);
    return line ? line : own.get(key);
  };
  Clip c;
  c.name = textAt(takeOrItem("NAME"), 1);
  if (c.name.empty()) c.name = "clip";
  c.position = numAt(own.get("POSITION"), 1);
  c.length = numAt(own.get("LENGTH"), 1);
  c.offset = numAt(take.get("SOFFS"), 1);
  c.fadeIn = fadeLength(own.get("FADEIN"));
  c.fadeOut = fadeLength(own.get("FADEOUT"));
  c.gain = numAt(take.get("VOLPAN"), 1, 1.0);
  c.chanmode = int(numAt(takeOrItem("CHANMODE"), 1));
  c.muted = numAt(own.get("MUTE"), 1) == 1;
  c.needsRender = renderReasons(take);
  c.takes = int(takes.size());

  // Item color, falling back to the track color.
  c.color = nativeColor(textAt(own.get("COLOR"), 1));
  if (c.color.empty()) c.color = track->color;

  c.source = sourceOf(textAt(media->first("FILE"), 1));
  if (c.source->channels) track->channels = std::max(track->channels, c.channels());
  track->clips.push_back(std::move(c));
}

// The media file of an item. Items that use the same file share one Source, so every file is looked for and its header
// read only once (channel count, sample rate, length), however many items it has. On a network drive that is what takes
// the time when a project is read.
std::shared_ptr<Source> ProjectReader::sourceOf(const std::string &file) {
  auto &source = sources_[file];
  if (!source) source = openSource(locate(file));
  return source;
}

// Finds a media file on disk. Relative paths are relative to the project folder.
std::string ProjectReader::locate(const std::string &file) const {
  const std::string full = isAbsolute(file) ? file : folder_ + "/" + file;
  if (fileExists(full)) return full;

  // moved project: look next to the .rpp and in its media folders, like REAPER does
  for (const char *sub : {"", "media/", "Media/", "Audio/", "audio/"}) {
    const std::string candidate = folder_ + "/" + sub + baseName(file);
    if (fileExists(candidate)) return candidate;
  }
  return full;
}

}  // namespace

// ------------------------------------------------------------------ the session

// The timecode counts whole frames; 29.97 fps counts as 30 (non-drop).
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
  char b[96];
  std::snprintf(b, sizeof b, "%02lld:%02lld:%02lld:%02lld", h, m, s, fr);
  return b;
}

int Session::nonAudioItems() const {
  int n = 0;
  for (auto &kind : nonAudio) n += kind.second;
  return n;
}

std::shared_ptr<Source> openSource(const std::string &path) {
  auto s = std::make_shared<Source>();
  s->path = path;
  s->exists = fileExists(path);
  const std::string name = lowerCase(path);
  const std::string ending = name.size() > 4 ? name.substr(name.size() - 4) : "";
  WavInfo w;
  if ((ending == ".wav" || ending == ".bwf") && readWavInfo(path, &w)) {
    s->sampleRate = w.sampleRate;
    s->channels = w.channels;
    s->isFloat = w.isFloat && w.bits == 32;
    s->frames = (long long)w.frames();
    s->timeRef = w.timeRef;
  }
  return s;
}

Session parseRpp(const std::string &text, const std::string &path) {
  Session s = ProjectReader(path).read(*rpp::parseTree(text));
  s.findings = preFlight(s);
  return s;
}

Session loadRpp(const std::string &path) {
  std::string text;
  if (!readFile(path, &text)) throw std::runtime_error("can't read " + path);
  return parseRpp(text, path);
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
    appendTo(&out, t.name + db);
  }
  if (n > 3) out += " and " + std::to_string(n - 3) + " more";
  return out;
}

}  // namespace aafugo
