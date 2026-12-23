// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What REAPER renders for an export (see render.h).

#include "render.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

#include "../core/wav.h"
#include "reaper_api.h"

namespace fs = std::filesystem;

namespace aafugo {
namespace {

// The numbers of the REAPER actions used here.
const int kRenderItemsToNewTake = 40601;  // Item: Render items to new take
const int kRenderProject =
    42230;  // File: Render project, using the most recent render settings, auto-close render dialog

// Items REAPER has to render before they travel: take FX, playrate, pitch, stretch markers.
bool needsRender(MediaItem *item) {
  MediaItem_Take *take = GetActiveTake(item);
  if (!take) return false;
  return TakeFX_GetCount(take) > 0 || std::fabs(GetMediaItemTakeInfo_Value(take, "D_PLAYRATE") - 1.0) > 1e-9 ||
         std::fabs(GetMediaItemTakeInfo_Value(take, "D_PITCH")) > 1e-9 || GetTakeNumStretchMarkers(take) > 0;
}

// Selects exactly these items.
void selectOnly(const std::vector<MediaItem *> &items) {
  for (int i = 0; i < CountMediaItems(nullptr); i++) SetMediaItemSelected(GetMediaItem(nullptr, i), false);
  for (MediaItem *item : items) SetMediaItemSelected(item, true);
}

// The user's render settings: remembered at the start and put back as they were when this goes out of scope. All of
// them are read before the first one is changed, because one can depend on another (the range on the bounds).
class RenderSettings {
 public:
  RenderSettings() {
    for (size_t i = 0; i < std::size(kNumbers); i++) numbers[i] = GetSetProjectInfo(nullptr, kNumbers[i], 0, false);
    for (size_t i = 0; i < std::size(kTexts); i++) {
      std::vector<char> text(65536, 0);
      GetSetProjectInfo_String(nullptr, kTexts[i], text.data(), false);
      texts[i] = text.data();
    }
  }
  RenderSettings(const RenderSettings &) = delete;
  RenderSettings &operator=(const RenderSettings &) = delete;

  ~RenderSettings() {
    for (size_t i = 0; i < std::size(kNumbers); i++) set(kNumbers[i], numbers[i]);
    for (size_t i = 0; i < std::size(kTexts); i++) set(kTexts[i], texts[i]);
  }

  void set(const char *name, double value) { GetSetProjectInfo(nullptr, name, value, true); }
  void set(const char *name, std::string value) { GetSetProjectInfo_String(nullptr, name, &value[0], true); }

 private:
  static constexpr const char *kNumbers[] = {"RENDER_SETTINGS", "RENDER_BOUNDSFLAG", "RENDER_CHANNELS",
                                             "RENDER_SRATE",    "RENDER_STARTPOS",   "RENDER_ENDPOS",
                                             "RENDER_TAILFLAG", "RENDER_ADDTOPROJ"};
  static constexpr const char *kTexts[] = {"RENDER_FILE", "RENDER_PATTERN", "RENDER_FORMAT"};
  double numbers[std::size(kNumbers)];
  std::string texts[std::size(kTexts)];
};

}  // namespace

// Why this way (0.2.0, 2026-11-28, commit b57c9d1; confirmed working by Bernd): the export must never change the
// user's session, but REAPER's own render action is what makes the items sound exactly as they play.
std::string saveRenderedCopy(const std::string &projectFile) {
  // Remember the user's item selection (we have to change it to render) and find the
  // items that need rendering.
  std::vector<MediaItem *> selected, toRender;
  for (int i = 0; i < CountMediaItems(nullptr); i++) {
    MediaItem *item = GetMediaItem(nullptr, i);
    if (IsMediaItemSelected(item)) selected.push_back(item);
    if (needsRender(item)) toRender.push_back(item);
  }
  if (toRender.empty()) return "";
  const std::string copy = (fs::u8path(projectFile).parent_path() / ".aafugo_rendered.rpp").u8string();

  // Everything from here to the undo is one undo block, so a single undo takes the whole
  // render back out of the project. The screen is frozen meanwhile so nothing flickers.
  PreventUIRefresh(1);
  Undo_BeginBlock2(nullptr);
  selectOnly(toRender);
  Main_OnCommand(kRenderItemsToNewTake, 0);
  Main_SaveProjectEx(nullptr, copy.c_str(), 0);  // a copy; the project keeps its file name
  Undo_EndBlock2(nullptr, "AAFugo: render items for export", -1);
  Undo_DoUndo2(nullptr);  // back to the session as it was (the rendered files stay on disk)
  selectOnly(selected);
  PreventUIRefresh(-1);
  UpdateArrange();
  return copy;
}

// Bernd's request (0.2.3, 2026-12-10, commit c17db22): a stereo guide mix over the length of the first video item
// (no video: the whole project). Bernd checked the result: 24-bit PCM, 48 kHz, sound and bit depth fine.
std::string renderGuide(const fs::path &dir, const std::string &name, double start, double end, int sampleRate) {
  // REAPER cuts the render range down to whole milliseconds: Bernd's guide for the 5.066667 s
  // video came out 5.066 s long, 32 samples short. So the range is widened here, the start down
  // to the millisecond before it and the end by a few frames, and the file is cut to the exact
  // video length below. The tiny extra amounts keep a whole millisecond from turning into the
  // one before through rounding. (2026-12-13, bug, PR #3; Bernd confirmed the guide now ends flush with the video.)
  const double renderStart = std::max(0.0, std::floor(start * 1000.0 + 1e-6) / 1000.0);
  const double renderEnd = end + 0.1;

  // Remove an old guide first, so the check below only finds a file if this render worked.
  const fs::path file = dir / fs::u8path(name + ".wav");
  std::error_code ec;
  fs::remove(file, ec);
  {
    // Our settings: master mix, stereo, project sample rate, the widened range, no tail,
    // not added back to the project.
    RenderSettings settings;
    settings.set("RENDER_SETTINGS", 0);    // master mix
    settings.set("RENDER_BOUNDSFLAG", 0);  // custom time range
    settings.set("RENDER_STARTPOS", renderStart + 1e-7);
    settings.set("RENDER_ENDPOS", renderEnd);
    settings.set("RENDER_CHANNELS", 2);
    settings.set("RENDER_SRATE", sampleRate);
    settings.set("RENDER_TAILFLAG", 0);
    settings.set("RENDER_ADDTOPROJ", 0);
    settings.set("RENDER_FILE", dir.u8string());  // REAPER takes UTF-8 paths
    settings.set("RENDER_PATTERN", name);
    settings.set("RENDER_FORMAT", "evaw");  // WAV, REAPER's default WAV settings
    Main_OnCommand(kRenderProject, 0);
  }
  if (!fs::exists(file, ec)) return "";

  // Cut the widened render to the video: drop the samples before the video's start and keep
  // exactly the video's length, rounded to whole samples.
  fitWavLength(file.u8string(), std::llround((start - renderStart) * sampleRate),
               std::llround((end - start) * sampleRate));
  return file.u8string();
}

}  // namespace aafugo
