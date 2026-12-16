#pragma once
// AAF export (Pro Tools, and the general AAF for Nuendo/Cubase, Resolve and Logic). Port of the Python prototype's
// aaf_writer.py: embedded or linked PCM (mono per channel; stereo tracks as mono pairs NAME.L / NAME.R, as Nuendo
// writes them too), fades and crossfades as "Mono Audio Dissolve" transitions, clip gain, track level and pan (constant
// or automated), the REAPER item channel modes, BWF timecode on a tape mob, plugin lists as comments. The dictionary
// and object model come from a fixed template (aaf_template.inc).
//
// The Python prototype (prototype/) is out of date since this C++ writer came in 0.2.0 (2026-11-28, commit b57c9d1):
// the C++ code is the one that counts.

#include <string>

#include "session.h"

namespace aafugo {

struct AafOptions {
  int nameLimit = 0;     // Pro Tools: 31 characters for track names (cut by characters since PR #1, 2026-12-12)
  bool fades = true;     // fades and crossfades
  bool gains = true;     // clip gain
  bool comments = true;  // plugin lists as AAF comments
  // An AAF has no folders: when on, each folder's level (fader, or an envelope that never moves) is
  // multiplied into the tracks inside it, so they sound as in REAPER. Off: the tracks keep their own level.
  // Off by default, Bernd's choice (2026-12-14, commit 406184a, PR #8); 0.2 always folded the faders in.
  bool foldFolders = false;
  // DaVinci Resolve (Fairlight) ignores track level and its automation in an AAF, but reads clip gain. When on,
  // the track's level (fader or volume automation, times the folder level when folded) is written into every clip
  // as clip gain, following the automation point by point; the track itself then stays at 0 dB.
  // Added 2026-12-14 (commit 80e628d, PR #8) after Bernd's tests in Resolve: clip gain arrives, also as a curve,
  // but track volume and its automation are dropped without a warning.
  bool trackLevelOnClips = false;
  std::string tmpDir;  // where split channels are staged (default: next to the AAF)
  // Linked media instead of embedded: every channel becomes a mono Broadcast WAV of its own in
  // mediaDir, and the AAF only points at those files (small AAF, media travels in a folder).
  bool linked = false;
  std::string mediaDir;  // default: "<AAF name> Audio Files" next to the AAF
  // a stereo guide mix of the session, written as the top track (NAME.L / NAME.R); Bernd's request, 0.2.3
  // (2026-12-10, commit c17db22)
  std::string guidePath;  // rendered WAV; empty = no guide
  double guidePos = 0;    // project time where it starts (the video's start)
  std::string guideName = "Guide";
};

struct AafSummary {
  bool ok = false;
  std::string error;
  int tracks = 0, clips = 0, fades = 0, crossfades = 0, gains = 0;
  int pans = 0, trackGains = 0, panAutomation = 0, volumeAutomation = 0, renamed = 0;
  bool guide = false;
  long long bytes = 0;
  int mediaFiles = 0;    // linked media: WAV files written
  std::string mediaDir;  // linked media: the folder they are in
};

AafSummary writeAaf(const Session &s, const std::string &path, const AafOptions &opt = AafOptions());

}  // namespace aafugo
