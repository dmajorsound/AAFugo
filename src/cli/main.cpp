// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// aafugo-cli: the export without REAPER, for testing.
// Why it exists: REAPER, Pro Tools and Nuendo are only at Bernd's, so every change is checked here first with the
// SpottingDemo session (expected: tracks 22, clips 89, fades 99, crossfades 8, gains 56) and read back with pyaaf2 or
// OLAAF's olaaf-cli. The options came with the features they test: --linked with PR #2 (2026-12-13), the guide length
// with PR #3 (2026-12-13), aaf-resolve, --fold-folders and --level-on-clips with PR #8 (2026-12-14).
//   aafugo-cli [--linked] [--fold-folders] [--level-on-clips] <session.rpp> <out dir>
//   [dawproject|aaf|aaf-pt|aaf-resolve] [guide.wav guide-position]
// --linked writes the AAF's audio as WAV files into "<AAF name> Audio Files" instead of embedding it.
// --level-on-clips writes the track level into the clips as clip gain (for DaVinci Resolve).
// --fold-folders adds the folder levels into the tracks inside them (the export window's option, off by default).
// Prints the Pre-Flight list, writes <name>_sorted.rpp (non-audio sorted out) and the export.

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../core/aaf.h"
#include "../core/dawproject.h"
#include "../core/files.h"
#include "../core/nonaudio.h"
#include "../core/session.h"
#include "../core/wav.h"

namespace {

const char kUsage[] =
    "usage: aafugo-cli [--linked] [--fold-folders] [--level-on-clips] <session.rpp> <out dir> "
    "[dawproject|aaf|aaf-pt|aaf-resolve] "
    "[guide.wav pos [length]]\n";

// What the command line asks for.
struct Arguments {
  bool linked = false, foldFolders = false, levelOnClips = false;
  std::vector<std::string> values;  // everything that is not an option

  // The value at a position, or `other` when it is not given.
  std::string value(size_t i, const std::string &other = "") const { return i < values.size() ? values[i] : other; }
};

// The options may stand anywhere; they are taken out, so the other arguments keep their places.
Arguments parseArguments(int argc, char **argv) {
  Arguments a;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--linked")
      a.linked = true;
    else if (arg == "--fold-folders")
      a.foldFolders = true;
    else if (arg == "--level-on-clips")
      a.levelOnClips = true;
    else
      a.values.push_back(arg);
  }
  return a;
}

void printPreFlight(const aafugo::Session &s, const std::string &target) {
  std::printf("PRE-FLIGHT  %s  (%s)\n", s.name.c_str(), target.c_str());
  for (auto &f : s.findings)
    std::printf("   [%s] %s%s%s\n", f.level.c_str(), f.title.c_str(), f.detail.empty() ? "" : " - ", f.detail.c_str());
}

// Writes the copy of the project with the non-audio items on tracks of their own.
void writeSorted(const std::string &rppText, const std::string &path) {
  std::vector<std::pair<std::string, int>> moved;
  const std::string sorted = aafugo::sortNonAudio(rppText, &moved);
  if (aafugo::FilePtr f = aafugo::openFile(path, "wb")) fwrite(sorted.data(), 1, sorted.size(), f.get());
  std::printf("non-audio sorted:");
  for (auto &m : moved) std::printf(" %s %d", m.first.c_str(), m.second);
  std::printf(" -> %s\n", path.c_str());
}

int fail(const std::string &error) {
  std::fprintf(stderr, "error: %s\n", error.c_str());
  return 1;
}

int exportDawProject(const aafugo::Session &s, const std::string &path) {
  const aafugo::ExportSummary r = aafugo::writeDawProject(s, path);
  if (!r.error.empty()) return fail(r.error);
  std::printf("wrote %s  clips %d, fades %d, gains %d, tracks %d, folders %d, plugins %d (skipped %d)\n", path.c_str(),
              r.clips, r.fades, r.gains, r.tracks, r.folders, r.plugins, r.pluginsSkipped);
  return 0;
}

int exportAaf(const aafugo::Session &s, const std::string &path, const std::string &target, const Arguments &a) {
  aafugo::AafOptions o;
  if (target == "aaf-pt") o.nameLimit = 31;
  o.linked = a.linked;
  o.foldFolders = a.foldFolders;
  o.trackLevelOnClips = a.levelOnClips || target == "aaf-resolve";  // DaVinci Resolve: the level rides on the clips

  // test: a stereo WAV as the guide, at a position in seconds, and made exactly so many seconds
  // long, as the extension does after rendering
  o.guidePath = a.value(3);
  o.guidePos = std::atof(a.value(4).c_str());
  if (a.values.size() > 5) {
    const long long want = std::llround(std::atof(a.value(5).c_str()) * s.sampleRate);
    const long long had = aafugo::fitWavLength(o.guidePath, 0, want);
    std::printf("guide: %lld -> %lld samples\n", had, want);
  }

  const aafugo::AafSummary r = aafugo::writeAaf(s, path, o);
  if (!r.ok) return fail(r.error);
  std::printf(
      "wrote %s (%lld bytes)  tracks %d, clips %d, fades %d, crossfades %d, gains %d, pans %d, track gains %d, "
      "pan automation %d, volume automation %d, renamed %d\n",
      path.c_str(), r.bytes, r.tracks, r.clips, r.fades, r.crossfades, r.gains, r.pans, r.trackGains, r.panAutomation,
      r.volumeAutomation, r.renamed);
  if (o.linked) std::printf("linked media: %d WAV files in %s\n", r.mediaFiles, r.mediaDir.c_str());
  return 0;
}

}  // namespace

// Reads the session, prints the Pre-Flight list, writes the sorted copy (non-audio on its own
// tracks) and the requested export into <out dir>. Returns 0 on success, 1 on any error, 2 for wrong arguments.
int main(int argc, char **argv) {
  static const std::map<std::string, std::string> kEndings = {{"dawproject", "_Nuendo-Cubase.dawproject"},
                                                              {"aaf", "_Nuendo-Cubase.aaf"},
                                                              {"aaf-pt", "_ProTools.aaf"},
                                                              {"aaf-resolve", "_Resolve.aaf"}};
  const Arguments a = parseArguments(argc, argv);
  if (a.values.size() < 2) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  const std::string target = a.value(2, "dawproject");
  if (!kEndings.count(target)) {
    std::fprintf(stderr, "unknown target %s\n", target.c_str());
    return 2;
  }
  std::string text;
  if (!aafugo::readFile(a.value(0), &text)) return fail("can't read " + a.value(0));
  const aafugo::Session s = aafugo::parseRpp(text, a.value(0));
  const std::string base = a.value(1) + "/" + s.name;
  printPreFlight(s, target);
  writeSorted(text, base + "_sorted.rpp");
  const std::string path = base + kEndings.at(target);
  return target == "dawproject" ? exportDawProject(s, path) : exportAaf(s, path, target, a);
}
