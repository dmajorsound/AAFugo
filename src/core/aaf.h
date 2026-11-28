#pragma once
// AAF export (Pro Tools, Nuendo/Cubase, Resolve). Port of the Python prototype's aaf_writer.py:
// embedded PCM (mono per channel; stereo tracks as mono pairs NAME.L / NAME.R, as Nuendo writes
// them too), fades and crossfades as "Mono Audio Dissolve" transitions, clip gain, track level and
// pan (constant or automated), the REAPER item channel modes, BWF timecode on a tape mob, plugin
// lists as comments. The dictionary and object model come from a fixed template (aaf_template.inc).

#include <string>

#include "session.h"

namespace aafugo {

struct AafOptions {
  int nameLimit = 0;      // Pro Tools: 31 characters for track names
  bool fades = true;      // fades and crossfades
  bool gains = true;      // clip gain
  bool comments = true;   // plugin lists as AAF comments
  std::string tmpDir;     // where split channels are staged (default: next to the AAF)
};

struct AafSummary {
  bool ok = false;
  std::string error;
  int tracks = 0, clips = 0, fades = 0, crossfades = 0, gains = 0;
  int pans = 0, trackGains = 0, panAutomation = 0, volumeAutomation = 0, renamed = 0;
  long long bytes = 0;
};

AafSummary writeAaf(const Session &s, const std::string &path, const AafOptions &opt = AafOptions());

}  // namespace aafugo
