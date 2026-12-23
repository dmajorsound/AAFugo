// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The video of the open project (see video.h).

#include "video.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include "../core/files.h"
#include "reaper_api.h"
#include "session_facts.h"

namespace fs = std::filesystem;

namespace aafugo {

// The type of a source as REAPER names it ("WAVE", "VIDEO", "SECTION" ...), "" without one.
static std::string typeOf(PCM_source *source) {
  char type[64] = "";
  if (source) GetMediaSourceType(source, type, sizeof type);
  return type;
}

// The source an item plays, or nullptr for an empty item.
static PCM_source *sourceOf(MediaItem *item) {
  MediaItem_Take *take = GetActiveTake(item);
  return take ? GetMediaItemTake_Source(take) : nullptr;
}

bool videoRange(double *start, double *end) {
  for (int i = 0; i < CountMediaItems(nullptr); i++) {
    MediaItem *item = GetMediaItem(nullptr, i);
    if (GetMediaItemInfo_Value(item, "B_MUTE") != 0 || typeOf(sourceOf(item)) != "VIDEO") continue;
    *start = GetMediaItemInfo_Value(item, "D_POSITION");
    *end = *start + GetMediaItemInfo_Value(item, "D_LENGTH");
    return *end > *start;
  }
  return false;
}

// Why (2026-12-21, bug report by Bernd on 0.3.0): a session with a video item showed "There is no
// video in this session". Muted video items and video items cut as a section (reversed, looped or
// with a changed start) were skipped. A muted item is still the film's picture, and a section
// wraps the real file in a parent source, so both count now.
std::vector<std::string> videoFiles(double *firstPos) {
  std::vector<std::pair<double, std::string>> found;  // the position of the first item with the file, and the file
  for (int i = 0; i < CountMediaItems(nullptr); i++) {
    MediaItem *item = GetMediaItem(nullptr, i);
    PCM_source *source = sourceOf(item);
    // A section source holds the real file one level up (there can be more than one level).
    for (int up = 0; up < 4 && typeOf(source) == "SECTION"; up++) source = GetMediaSourceParent(source);
    if (typeOf(source) != "VIDEO") continue;
    char file[4096] = "";
    GetMediaSourceFileName(source, file, sizeof file);
    if (!file[0]) continue;
    const double position = GetMediaItemInfo_Value(item, "D_POSITION");
    auto known = std::find_if(found.begin(), found.end(), [&](const auto &f) { return f.second == file; });
    if (known == found.end())
      found.push_back({position, file});
    else
      known->first = std::min(known->first, position);
  }
  std::sort(found.begin(), found.end());
  if (firstPos) *firstPos = found.empty() ? 0 : found[0].first;
  std::vector<std::string> files;
  for (auto &f : found) files.push_back(f.second);
  return files;
}

std::string videoInfoText() {
  const std::vector<std::string> videos = videoFiles();
  if (videos.empty()) return "";
  unsigned long long total = 0;
  for (const std::string &video : videos) {
    std::error_code ec;
    const auto size = fs::file_size(fs::u8path(video), ec);
    if (!ec) total += size;
  }
  return (videos.size() == 1 ? baseName(videos[0]) : counted(videos.size(), "video file")) + " \xc2\xb7 " +
         sizeText(total);
}

}  // namespace aafugo
