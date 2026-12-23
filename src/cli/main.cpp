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
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../core/aaf.h"
#include "../core/dawproject.h"
#include "../core/session.h"

// Reads the session, prints the Pre-Flight list, writes the sorted copy (non-audio on its own
// tracks) and the requested export into <out dir>. Returns 0 on success, 1 on any error.
int main(int argc, char **argv) {
  // "--linked" and "--fold-folders" may stand anywhere; they are taken out, so the other arguments keep their places.
  bool linked = false, fold = false, onClips = false;
  std::vector<char *> args;
  for (int i = 0; i < argc; i++) {
    if (!std::strcmp(argv[i], "--linked"))
      linked = true;
    else if (!std::strcmp(argv[i], "--fold-folders"))
      fold = true;
    else if (!std::strcmp(argv[i], "--level-on-clips"))
      onClips = true;
    else
      args.push_back(argv[i]);
  }
  argc = (int)args.size();
  argv = args.data();
  if (argc < 3) {
    std::fprintf(stderr,
                 "usage: aafugo-cli [--linked] [--fold-folders] [--level-on-clips] <session.rpp> <out dir> "
                 "[dawproject|aaf|aaf-pt|aaf-resolve] "
                 "[guide.wav pos [length]]\n");
    return 2;
  }
  std::string rpp = argv[1], out = argv[2];
  std::string target = argc > 3 ? argv[3] : "dawproject";
  try {
    aafugo::Session s = aafugo::loadRpp(rpp);
    std::printf("PRE-FLIGHT  %s  (%s)\n", s.name.c_str(), target.c_str());
    for (auto &f : s.findings)
      std::printf("   [%s] %s%s%s\n", f.level.c_str(), f.title.c_str(), f.detail.empty() ? "" : " - ",
                  f.detail.c_str());
    std::ifstream in(rpp, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::vector<std::pair<std::string, int>> moved;
    std::string sorted = aafugo::sortNonAudio(ss.str(), &moved);
    std::string sp = out + "/" + s.name + "_sorted.rpp";
    std::ofstream(sp, std::ios::binary) << sorted;
    std::printf("non-audio sorted:");
    for (auto &m : moved) std::printf(" %s %d", m.first.c_str(), m.second);
    std::printf(" -> %s\n", sp.c_str());
    if (target == "dawproject") {
      std::string p = out + "/" + s.name + "_Nuendo-Cubase.dawproject";
      auto r = aafugo::writeDawProject(s, p);
      if (!r.error.empty()) {
        std::fprintf(stderr, "error: %s\n", r.error.c_str());
        return 1;
      }
      std::printf("wrote %s  clips %d, fades %d, gains %d, tracks %d, folders %d, plugins %d (skipped %d)\n", p.c_str(),
                  r.clips, r.fades, r.gains, r.tracks, r.folders, r.plugins, r.pluginsSkipped);
    } else if (target == "aaf" || target == "aaf-pt" || target == "aaf-resolve") {
      bool pt = target == "aaf-pt", dv = target == "aaf-resolve";
      std::string p = out + "/" + s.name + (pt ? "_ProTools.aaf" : dv ? "_Resolve.aaf" : "_Nuendo-Cubase.aaf");
      aafugo::AafOptions o;
      if (pt) o.nameLimit = 31;
      o.linked = linked;
      o.foldFolders = fold;
      o.trackLevelOnClips = onClips || dv;  // DaVinci Resolve: the track level rides on the clips
      if (argc > 4) o.guidePath = argv[4];  // test: a stereo WAV as the guide, at argv[5] seconds
      if (argc > 5) o.guidePos = std::atof(argv[5]);
      if (argc > 6) {
        // test: make the guide exactly argv[6] seconds long, as the extension does after rendering
        long long want = std::llround(std::atof(argv[6]) * s.sampleRate);
        long long had = aafugo::fitWavLength(o.guidePath, 0, want);
        std::printf("guide: %lld -> %lld samples\n", had, want);
      }
      auto r = aafugo::writeAaf(s, p, o);
      if (!r.ok) {
        std::fprintf(stderr, "error: %s\n", r.error.c_str());
        return 1;
      }
      std::printf(
          "wrote %s (%lld bytes)  tracks %d, clips %d, fades %d, crossfades %d, gains %d, pans %d, track gains %d, "
          "pan automation %d, volume automation %d, renamed %d\n",
          p.c_str(), r.bytes, r.tracks, r.clips, r.fades, r.crossfades, r.gains, r.pans, r.trackGains, r.panAutomation,
          r.volumeAutomation, r.renamed);
      if (linked) std::printf("linked media: %d WAV files in %s\n", r.mediaFiles, r.mediaDir.c_str());
    } else {
      std::fprintf(stderr, "unknown target %s\n", target.c_str());
      return 2;
    }
  } catch (std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
