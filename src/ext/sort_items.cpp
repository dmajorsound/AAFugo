// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Sorting the non-audio items of the open project (see sort_items.h). The test tool aafugo-cli does the same in the
// text of a project (src/core/nonaudio.cpp).

#include "sort_items.h"

#include <map>
#include <string>
#include <vector>

#include "messages.h"
#include "reaper_api.h"

namespace aafugo {
namespace {

// The kind of a non-audio item, as its track is called; "" for audio.
std::string kindOf(MediaItem *item) {
  static const std::map<std::string, const char *> kinds = {{"WAVE", ""},
                                                            {"FLAC", ""},
                                                            {"MP3", ""},
                                                            {"VORBIS", ""},
                                                            {"OPUS", ""},
                                                            {"WAVPACK", ""},
                                                            {"SECTION", ""},
                                                            {"MIDI", "MIDI"},
                                                            {"MIDIPOOL", "MIDI"},
                                                            {"VIDEO", "VIDEO"},
                                                            {"RPP_PROJECT", "SUBPROJECTS"},
                                                            {"CLICK", "GENERATORS"},
                                                            {"EMPTY", "NOTES"},
                                                            {"", "NOTES"}};
  MediaItem_Take *take = GetActiveTake(item);
  PCM_source *source = take ? GetMediaItemTake_Source(take) : nullptr;
  char type[64] = "";  // stays empty for an empty item
  if (source) GetMediaSourceType(source, type, sizeof type);
  auto kind = kinds.find(type);
  return kind == kinds.end() ? "OTHER" : kind->second;
}

std::string trackName(MediaTrack *track) {
  char name[4096] = "";
  GetSetMediaTrackInfo_String(track, "P_NAME", name, false);
  return name;
}

// The track with this name, or a new one at the end.
MediaTrack *findOrAddTrack(std::string name) {
  const int count = CountTracks(nullptr);
  for (int i = 0; i < count; i++) {
    MediaTrack *track = GetTrack(nullptr, i);
    if (trackName(track) == name) return track;
  }
  InsertTrackAtIndex(count, false);
  MediaTrack *track = GetTrack(nullptr, count);
  GetSetMediaTrackInfo_String(track, "P_NAME", &name[0], true);
  return track;
}

// The non-audio items of the project by kind, without those on the "NON-AUDIO" tracks: they are sorted already.
std::map<std::string, std::vector<MediaItem *>> findNonAudio() {
  std::map<std::string, std::vector<MediaItem *>> found;
  for (int i = 0; i < CountTracks(nullptr); i++) {
    MediaTrack *track = GetTrack(nullptr, i);
    if (trackName(track).compare(0, 9, "NON-AUDIO") == 0) continue;
    for (int j = 0; j < CountTrackMediaItems(track); j++) {
      MediaItem *item = GetTrackMediaItem(track, j);
      const std::string kind = kindOf(item);
      if (!kind.empty()) found[kind].push_back(item);
    }
  }
  return found;
}

}  // namespace

void sortNonAudioItems() {
  const auto found = findNonAudio();
  if (found.empty()) return showMessage("No non-audio items on the tracks.");
  Undo_BeginBlock2(nullptr);
  PreventUIRefresh(1);
  std::string summary;
  for (const char *kind : {"VIDEO", "MIDI", "NOTES", "SUBPROJECTS", "GENERATORS", "OTHER"}) {
    auto items = found.find(kind);
    if (items == found.end()) continue;
    MediaTrack *track = findOrAddTrack(std::string("NON-AUDIO \xE2\x80\x93 ") + kind);
    for (MediaItem *item : items->second) MoveMediaItemToTrack(item, track);
    summary += std::to_string(items->second.size()) + " " + kind + "\n";
  }
  PreventUIRefresh(-1);
  TrackList_AdjustWindows(false);
  UpdateArrange();
  Undo_EndBlock2(nullptr, "AAFugo: sort non-audio items", -1);
  showMessage("Moved onto NON-AUDIO tracks:\n\n" + summary + "\nUndo brings them back.");
}

}  // namespace aafugo
