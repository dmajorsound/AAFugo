// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Sorting non-audio items in a project text (see nonaudio.h).

#include "nonaudio.h"

#include <map>
#include <string_view>

#include "rpp_tree.h"

namespace aafugo {

using namespace rpp;

// Moves MIDI, video, notes and other non-audio items onto their own tracks ("NON-AUDIO - MIDI" ...)
// at the end of the project text. Returns the new text; `moved` lists how many of each kind.
std::string sortNonAudio(const std::string &text, std::vector<std::pair<std::string, int>> *moved) {
  // The kinds in the order of their tracks, and what the tracks are called.
  static const std::pair<const char *, const char *> kKinds[] = {
      {"VIDEO", "VIDEO"},          {"MIDI", "MIDI"},  {"NOTES", "NOTES"}, {"SUBPROJECT", "SUBPROJECTS"},
      {"GENERATOR", "GENERATORS"}, {"OTHER", "OTHER"}};

  // This works on the plain text, line by line, so everything we don't touch stays
  // byte-for-byte as REAPER wrote it. (Part of AAFugo since 0.1, 2026-11-26, commit acc767f.)
  std::vector<std::string_view> lines;
  std::string_view rest = text, line;
  while (nextLine(&rest, &line)) lines.push_back(line);

  // Non-audio item blocks are cut out of their tracks and collected here by kind.
  // `depth` counts the open <...> blocks: 1 = inside the project, 2 = inside a track.
  typedef std::vector<std::string_view> Lines;
  std::map<std::string, std::vector<Lines>> buckets;
  std::string out;
  auto put = [&](std::string_view l) { out.append(l).push_back('\n'); };
  int depth = 0;
  bool inTrack = false;
  for (size_t i = 0; i < lines.size(); i++) {
    std::string_view s = trim(lines[i]);
    if (!s.empty() && s[0] == '<') {
      Line t = tokenize(s.substr(1));
      std::string tag = textAt(&t, 0);
      if (depth == 1 && tag == "TRACK") inTrack = true;
      if (depth == 2 && inTrack && tag == "ITEM") {
        // Copy the complete <ITEM ...> ... > block, including nested blocks.
        Lines block;
        int d = 0;
        for (; i < lines.size(); i++) {
          block.push_back(lines[i]);
          std::string_view bs = trim(lines[i]);
          if (!bs.empty() && bs[0] == '<')
            d++;
          else if (bs == ">" && --d == 0)
            break;
        }

        // Parse just this item to find the source type of its active take.
        const char *from = block.front().data(), *to = block.back().data() + block.back().size();
        auto tree = parseTree(std::string_view(from, size_t(to - from)));
        int sel = 0;
        auto takes = splitTakes(*tree->entries[0].child, &sel);
        std::string kind = sourceType(mediaSource(takes[sel]));

        // Audio items stay where they are, everything else goes into its bucket.
        if (isAudioType(kind))
          for (auto l : block) put(l);
        else
          buckets[nonAudioKind(kind)].push_back(std::move(block));
        continue;
      }
      depth++;
    } else if (s == ">") {
      depth--;
      if (depth == 1) inTrack = false;

      // The project's closing ">" is next: just before it, append one new track per kind
      // holding all the items we collected, in a fixed order (video first).
      if (depth == 0) {
        for (auto &k : kKinds) {
          auto it = buckets.find(k.first);
          if (it == buckets.end()) continue;
          put("  <TRACK");
          put(std::string("    NAME \"NON-AUDIO \xE2\x80\x93 ") + k.second + "\"");
          for (auto &item : it->second)
            for (auto l : item) put(l);
          put("  >");
          if (moved) moved->push_back({k.first, int(it->second.size())});
        }
      }
    }
    put(lines[i]);
  }
  return out;
}

}  // namespace aafugo
