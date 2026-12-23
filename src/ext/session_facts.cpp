// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What the windows say about a session (see session_facts.h).

#include "session_facts.h"

#include <algorithm>
#include <cmath>

#include "../core/files.h"
#include "../core/text.h"
#include "gfx.h"

namespace aafugo {

using ui::fmt;

std::string counted(size_t n, const char *word) {
  return std::to_string(n) + " " + word + plural(n);
}

std::string sizeText(unsigned long long bytes) {
  if (bytes >= 1000ull * 1000 * 1000) return fmt("%.1f GB", bytes / 1e9);
  if (bytes >= 1000ull * 1000) return fmt("%.0f MB", bytes / 1e6);
  return fmt("%.0f KB", bytes / 1e3);
}

std::string lengthText(double seconds) {
  const long long t = std::llround(std::max(0.0, seconds));
  return t >= 3600 ? fmt("%lld:%02lld:%02lld", t / 3600, t / 60 % 60, t % 60) : fmt("%lld:%02lld", t / 60, t % 60);
}

std::string seatText(const Session &s) {
  return fmt("%g kHz \xc2\xb7 %g fps", s.sampleRate / 1000.0, std::round(s.fps * 1000) / 1000);
}

std::string sessionLine(const std::string &projectFile, const Session &s) {
  return baseName(projectFile) + " \xc2\xb7 " + seatText(s) + " \xc2\xb7 " + s.tc(0);
}

// What an item of each non-audio kind is called.
static const char *kindName(const std::string &kind) {
  static const std::map<std::string, const char *> names = {{"MIDI", "MIDI item"},
                                                            {"VIDEO", "video item"},
                                                            {"NOTES", "empty item"},
                                                            {"SUBPROJECT", "subproject"},
                                                            {"GENERATOR", "generator item"}};
  auto found = names.find(kind);
  return found == names.end() ? "other item" : found->second;
}

std::string nonAudioLine(const Session &s) {
  if (s.nonAudio.empty()) return "";
  std::vector<std::string> parts;
  for (auto &kind : s.nonAudio) parts.push_back(counted((size_t)kind.second, kindName(kind.first)));
  return listText(parts) + (s.nonAudioItems() == 1 ? " stays" : " stay") + " in REAPER, not exported.";
}

std::vector<ExportTrack> exportTracks(const Session &s) {
  std::vector<ExportTrack> list;
  for (const Track &t : s.tracks) {
    ExportTrack e;
    e.name = t.name.empty() ? "Track " + std::to_string(t.index + 1) : t.name;
    if (t.color.size() == 7 && t.color[0] == '#') e.color = (uint32_t)std::stoul(t.color.substr(1), nullptr, 16);
    e.items = (int)t.clips.size();
    e.depth = t.depth;
    e.isFolder = t.isFolder;
    list.push_back(e);
  }
  return list;
}

int itemCount(const Session &s) {
  int n = 0;
  for (const Track &t : s.tracks) n += (int)t.clips.size();
  return n;
}

int renderItemCount(const Session &s) {
  int n = 0;
  for (const Track &t : s.tracks)
    for (const Clip &c : t.clips) n += !c.needsRender.empty() && !c.muted;
  return n;
}

}  // namespace aafugo
