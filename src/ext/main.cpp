// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The REAPER extension: menu, actions and the export flow. The file formats themselves are
// written by the core library (src/core), which knows nothing about REAPER.
//
// Everything lives under Extensions > dmajorsound > AAFugo:
//
//   * Export AAF for Pro Tools...         AAF with embedded audio, track names cut at 31 characters
//   * Export AAF for DaVinci Resolve...  the AAF with the track level on the clips (Fairlight ignores track levels)
//   * Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)...
//                                         the same AAF without the name limit: the general AAF for
//                                         Nuendo, Cubase, Adobe Audition, Logic Pro and others
//   * Export DAWproject...                DAWproject 1.0 (Nuendo/Cubase 14+, Studio One, Bitwig)
//
//     All three save the project and open the terminal: a departures board with the three
//     destinations (the target can still be changed there) and the Pre-Flight notes. "Check in"
//     opens the export window (tracks, embedded or linked audio, rendering of items with take FX,
//     pitch or playrate, guide mix, video copy, folder and file name; the last choices are
//     remembered), then the export is written and a boarding pass shows what went out. By default it goes into
//     "<project folder>/AAFugo export", as before. The AAF exports can also render a stereo
//     guide mix over the length of the video and put it on top.
//
//   * Sort non-audio items...   moves MIDI, video, notes and other non-audio items onto their
//                               own "NON-AUDIO - ..." tracks (one undo step)
//   * Read manual               opens the online manual in the default browser
//   * Update entry              shows up as the last item when a new version is on GitHub

#include <algorithm>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../core/dawproject.h"
#include "../core/aaf.h"
#include "../core/session.h"
#include "boarding_pass.h"
#include "export_dialog.h"
#include "log.h"
#include "terminal.h"
#include "theme.h"
#include "update.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char **environ;
#endif

#define REAPERAPI_IMPLEMENT
#define REAPERAPI_MINIMAL
#define REAPERAPI_WANT_plugin_register
#define REAPERAPI_WANT_AddExtensionsMainMenu
#define REAPERAPI_WANT_EnumProjects
#define REAPERAPI_WANT_Main_OnCommand
#define REAPERAPI_WANT_ShowMessageBox
#define REAPERAPI_WANT_CountTracks
#define REAPERAPI_WANT_GetTrack
#define REAPERAPI_WANT_CountTrackMediaItems
#define REAPERAPI_WANT_GetTrackMediaItem
#define REAPERAPI_WANT_GetActiveTake
#define REAPERAPI_WANT_GetMediaItemTake_Source
#define REAPERAPI_WANT_GetMediaSourceType
#define REAPERAPI_WANT_GetMediaSourceParent
#define REAPERAPI_WANT_InsertTrackAtIndex
#define REAPERAPI_WANT_GetSetMediaTrackInfo_String
#define REAPERAPI_WANT_MoveMediaItemToTrack
#define REAPERAPI_WANT_Undo_BeginBlock2
#define REAPERAPI_WANT_Undo_EndBlock2
#define REAPERAPI_WANT_UpdateArrange
#define REAPERAPI_WANT_PreventUIRefresh
#define REAPERAPI_WANT_TrackList_AdjustWindows
#define REAPERAPI_WANT_GetExtState
#define REAPERAPI_WANT_SetExtState
#define REAPERAPI_WANT_GetMainHwnd
#define REAPERAPI_WANT_CountMediaItems
#define REAPERAPI_WANT_GetMediaItem
#define REAPERAPI_WANT_IsMediaItemSelected
#define REAPERAPI_WANT_SetMediaItemSelected
#define REAPERAPI_WANT_GetMediaItemTakeInfo_Value
#define REAPERAPI_WANT_TakeFX_GetCount
#define REAPERAPI_WANT_GetTakeNumStretchMarkers
#define REAPERAPI_WANT_Main_SaveProjectEx
#define REAPERAPI_WANT_Undo_DoUndo2
#define REAPERAPI_WANT_GetSetProjectInfo
#define REAPERAPI_WANT_GetSetProjectInfo_String
#define REAPERAPI_WANT_GetMediaItemInfo_Value
#define REAPERAPI_WANT_GetProjectLength
#define REAPERAPI_WANT_GetProjExtState
#define REAPERAPI_WANT_SetProjExtState
#define REAPERAPI_WANT_GetMediaSourceFileName
#define REAPERAPI_WANT_GetThemeColor
#define REAPERAPI_WANT_GetResourcePath
#include "../../third_party/reaper-sdk/sdk/reaper_plugin.h"
#include "../../third_party/reaper-sdk/sdk/reaper_plugin_functions.h"

namespace fs = std::filesystem;

static int g_cmdExport = 0, g_cmdExportPT = 0, g_cmdExportDP = 0, g_cmdExportDV = 0, g_cmdSort = 0, g_cmdManual = 0;
// Commands of the update entry: one entry (with a submenu) at the end of the AAFugo menu, taken over from OLAAF 0.8.7
// in 0.2.0 (2026-11-28, commit b57c9d1) while AAFugo had no window of its own. Since 0.3 (2026-12-13, commit 0bb2d61)
// the footer of every AAFugo window shows the update note as well; the menu entry was kept.
static int g_cmdUpd = 0, g_cmdUpdOnly = 0, g_cmdUpdInstall = 0, g_cmdUpdReveal = 0, g_cmdUpdFolder = 0,
           g_cmdUpdNews = 0;
static const char *kTitle = "AAFugo";
static const char *kManualUrl = "https://dmajorsound.com/software/aafugo/manual.html";
// The extension's own module (Windows needs it to create the export window).
static HINSTANCE g_hInst = nullptr;

// ---------------------------------------------------------------- manual

// Opens a fixed https URL in the default browser (no shell involved).
static void openManualPage(const char *url) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, url, -1, NULL, 0);
  std::vector<wchar_t> w((size_t)n);
  MultiByteToWideChar(CP_UTF8, 0, url, -1, w.data(), n);
  ShellExecuteW(NULL, L"open", w.data(), NULL, NULL, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
  const char *tool = "/usr/bin/open";
#else
  const char *tool = "xdg-open";
#endif
  pid_t pid;
  char *argv[] = {(char *)tool, (char *)url, NULL};
  if (posix_spawnp(&pid, tool, NULL, NULL, argv, environ) == 0) {
    std::thread([pid]() {
      int st;
      waitpid(pid, &st, 0);
    }).detach();
  }
#endif
}

// ---------------------------------------------------------------- export

// Tells the user that something went wrong and writes it to AAFugo's log, so the footer of the
// next AAFugo window shows it and it can be sent to support.
// `serious` marks what should not happen at all; it makes the note blink.
// The log is Bernd's request (2026-12-14, commit 34979f7); blinking only for serious problems is his choice too
// (commit f88cf7a): ordinary errors stay a quiet grey note so they don't distract while working.
static void fail(const std::string &msg, bool serious = false) {
  aafugo::logError(msg, serious);
  ShowMessageBox(msg.c_str(), kTitle, 0);
}

// items REAPER has to render before they travel: take FX, playrate, pitch, stretch markers
static bool needsRender(MediaItem *it) {
  MediaItem_Take *tk = GetActiveTake(it);
  if (!tk) return false;
  if (TakeFX_GetCount(tk) > 0) return true;
  if (std::fabs(GetMediaItemTakeInfo_Value(tk, "D_PLAYRATE") - 1.0) > 1e-9) return true;
  if (std::fabs(GetMediaItemTakeInfo_Value(tk, "D_PITCH")) > 1e-9) return true;
  return GetTakeNumStretchMarkers(tk) > 0;
}

// Renders the items with FX / pitch / playrate to new takes, saves a copy of the project with them,
// then undoes the render: the session stays as it was, the copy points at the rendered files.
// Why this way (0.2.0, 2026-11-28, commit b57c9d1; confirmed working by Bernd): the export must never change the
// user's session, but REAPER's own render action is what makes the items sound exactly as they play.
static bool renderedCopy(const std::string &projFile, std::string *copy, int *count) {
  // Remember the user's item selection (we have to change it to render) and find the
  // items that need rendering.
  int n = CountMediaItems(nullptr);
  std::vector<MediaItem *> wasSel, todo;
  for (int i = 0; i < n; i++) {
    MediaItem *it = GetMediaItem(nullptr, i);
    if (IsMediaItemSelected(it)) wasSel.push_back(it);
    if (needsRender(it)) todo.push_back(it);
  }
  *count = (int)todo.size();
  if (todo.empty()) return false;

  // Everything from here to the undo is one undo block, so a single undo takes the whole
  // render back out of the project. The screen is frozen meanwhile so nothing flickers.
  PreventUIRefresh(1);
  Undo_BeginBlock2(nullptr);
  for (int i = 0; i < n; i++) SetMediaItemSelected(GetMediaItem(nullptr, i), false);
  for (auto *it : todo) SetMediaItemSelected(it, true);
  Main_OnCommand(40601, 0);  // Item: Render items to new take
  *copy = (fs::path(projFile).parent_path() / ".aafugo_rendered.rpp").string();
  Main_SaveProjectEx(nullptr, copy->c_str(), 0);  // a copy; the project keeps its file name
  Undo_EndBlock2(nullptr, "AAFugo: render items for export", -1);
  Undo_DoUndo2(nullptr);  // back to the session as it was (the rendered files stay on disk)

  // Restore the user's selection.
  for (int i = 0; i < CountMediaItems(nullptr); i++) SetMediaItemSelected(GetMediaItem(nullptr, i), false);
  for (auto *it : wasSel) SetMediaItemSelected(it, true);
  PreventUIRefresh(-1);
  UpdateArrange();
  return true;
}

// The video's place on the timeline: the first unmuted video item. false: no video in the session.
static bool videoRange(double *start, double *end) {
  for (int i = 0; i < CountMediaItems(nullptr); i++) {
    MediaItem *it = GetMediaItem(nullptr, i);
    MediaItem_Take *tk = GetActiveTake(it);
    if (!tk || GetMediaItemInfo_Value(it, "B_MUTE") != 0) continue;
    PCM_source *src = GetMediaItemTake_Source(tk);
    char type[64] = "";
    if (src) GetMediaSourceType(src, type, sizeof type);
    if (!strcmp(type, "VIDEO")) {
      *start = GetMediaItemInfo_Value(it, "D_POSITION");
      *end = *start + GetMediaItemInfo_Value(it, "D_LENGTH");
      return *end > *start;
    }
  }
  return false;
}

// Renders the master mix (stereo WAV, project sample rate) of start..end into dir/name.wav with
// REAPER's renderer, then puts the user's render settings back as they were.
// Bernd's request (0.2.3, 2026-12-10, commit c17db22): a stereo guide mix over the length of the first video item
// (no video: the whole project). Bernd checked the result: 24-bit PCM, 48 kHz, sound and bit depth fine.
static bool renderGuide(const fs::path &dir, const std::string &name, double start, double end, int sr,
                        std::string *out) {
  const char *nums[] = {"RENDER_SETTINGS", "RENDER_BOUNDSFLAG", "RENDER_CHANNELS",  "RENDER_SRATE", "RENDER_STARTPOS",
                        "RENDER_ENDPOS",   "RENDER_TAILFLAG",   "RENDER_ADDTOPROJ", "RENDER_DITHER"};
  const char *strs[] = {"RENDER_FILE", "RENDER_PATTERN", "RENDER_FORMAT"};

  // Save the user's render settings first; they are put back once the guide is rendered.
  double saved[9];
  std::string savedS[3];
  for (int i = 0; i < 9; i++) saved[i] = GetSetProjectInfo(nullptr, nums[i], 0, false);
  for (int i = 0; i < 3; i++) {
    std::vector<char> b(65536, 0);
    GetSetProjectInfo_String(nullptr, strs[i], b.data(), false);
    savedS[i] = b.data();
  }

  // REAPER cuts the render range down to whole milliseconds: Bernd's guide for the 5.066667 s
  // video came out 5.066 s long, 32 samples short. So the range is widened here, the start down
  // to the millisecond before it and the end by a few frames, and the file is cut to the exact
  // video length below. The tiny extra amounts keep a whole millisecond from turning into the
  // one before through rounding. (2026-12-13, bug, PR #3; Bernd confirmed the guide now ends flush with the video.)
  double renderStart = std::max(0.0, std::floor(start * 1000.0 + 1e-6) / 1000.0);
  double renderEnd = end + 0.1;

  // Our settings: master mix, stereo, project sample rate, the widened range, no tail,
  // not added back to the project.
  GetSetProjectInfo(nullptr, "RENDER_SETTINGS", 0, true);    // master mix
  GetSetProjectInfo(nullptr, "RENDER_BOUNDSFLAG", 0, true);  // custom time range
  GetSetProjectInfo(nullptr, "RENDER_STARTPOS", renderStart + 1e-7, true);
  GetSetProjectInfo(nullptr, "RENDER_ENDPOS", renderEnd, true);
  GetSetProjectInfo(nullptr, "RENDER_CHANNELS", 2, true);
  GetSetProjectInfo(nullptr, "RENDER_SRATE", sr, true);
  GetSetProjectInfo(nullptr, "RENDER_TAILFLAG", 0, true);
  GetSetProjectInfo(nullptr, "RENDER_ADDTOPROJ", 0, true);
  std::string d = dir.u8string(), n = name,
              fmt = "evaw";  // REAPER takes UTF-8 paths  // WAV, REAPER's default WAV settings
  GetSetProjectInfo_String(nullptr, "RENDER_FILE", (char *)d.c_str(), true);
  GetSetProjectInfo_String(nullptr, "RENDER_PATTERN", (char *)n.c_str(), true);
  GetSetProjectInfo_String(nullptr, "RENDER_FORMAT", (char *)fmt.c_str(), true);

  // Remove an old guide first, so the check below only finds a file if this render worked.
  fs::path target = dir / (name + ".wav");
  std::error_code ec;
  fs::remove(target, ec);
  Main_OnCommand(42230, 0);  // File: Render project, using the most recent render settings, auto-close render dialog
  for (int i = 0; i < 9; i++) GetSetProjectInfo(nullptr, nums[i], saved[i], true);
  for (int i = 0; i < 3; i++) GetSetProjectInfo_String(nullptr, strs[i], (char *)savedS[i].c_str(), true);
  if (!fs::exists(target, ec)) return false;

  // Cut the widened render to the video: drop the samples before the video's start and keep
  // exactly the video's length, rounded to whole samples.
  long long skip = std::llround((start - renderStart) * sr);
  aafugo::fitWavLength(target.u8string(), skip, std::llround((end - start) * sr));
  *out = target.u8string();
  return true;
}

// The session's video files: every video item's file, each file once, in timeline order of their
// first item. `firstPos` gets the position of the first one.
// Why (2026-12-21, bug report by Bernd on 0.3.0): a session with a video item showed "There is no
// video in this session". Muted video items and video items cut as a section (reversed, looped or
// with a changed start) were skipped. A muted item is still the film's picture, and a section
// wraps the real file in a parent source, so both count now.
static std::vector<std::string> videoFiles(double *firstPos) {
  std::vector<std::pair<double, std::string>> found;
  for (int i = 0; i < CountMediaItems(nullptr); i++) {
    MediaItem *it = GetMediaItem(nullptr, i);
    MediaItem_Take *tk = GetActiveTake(it);
    if (!tk) continue;
    PCM_source *src = GetMediaItemTake_Source(tk);
    char type[64] = "";
    if (src) GetMediaSourceType(src, type, sizeof type);
    // A section source holds the real file one level up (there can be more than one level).
    for (int up = 0; src && !strcmp(type, "SECTION") && up < 4; up++) {
      src = GetMediaSourceParent(src);
      type[0] = 0;
      if (src) GetMediaSourceType(src, type, sizeof type);
    }
    if (!src || strcmp(type, "VIDEO")) continue;
    char file[4096] = "";
    GetMediaSourceFileName(src, file, sizeof file);
    if (!file[0]) continue;
    double pos = GetMediaItemInfo_Value(it, "D_POSITION");
    bool known = false;
    for (auto &f : found)
      if (f.second == file) {
        f.first = std::min(f.first, pos);
        known = true;
      }
    if (!known) found.push_back({pos, file});
  }
  std::sort(found.begin(), found.end());
  if (firstPos) *firstPos = found.empty() ? 0 : found[0].first;
  std::vector<std::string> out;
  for (auto &f : found) out.push_back(f.second);
  return out;
}

// A file size the way people say it: "830 MB", "1.4 GB".
static std::string sizeText(unsigned long long bytes) {
  char b[32];
  if (bytes >= 1000ull * 1000 * 1000)
    snprintf(b, sizeof b, "%.1f GB", bytes / 1e9);
  else if (bytes >= 1000ull * 1000)
    snprintf(b, sizeof b, "%.0f MB", bytes / 1e6);
  else
    snprintf(b, sizeof b, "%.0f KB", bytes / 1e3);
  return b;
}

// The remembered choices. Embedded/linked, rendering, the video copy, the guide mix and the look
// are remembered for every project (REAPER's extension settings). The folder and the file names
// belong to one project, so they are stored in the project itself, and only when they differ
// from the defaults: a project that is renamed or moved then still gets fresh defaults.
// (Introduced with the export window, 2026-12-13, PR #2.)
// The settings section stays "AAFUGO" in capitals, as before the app was called AAFugo, so the
// choices made with an older version are kept (Bernd's renaming to AAFugo, 2026-12-14, commit e17631b).
static std::string projState(const char *key) {
  std::vector<char> b(4096, 0);
  GetProjExtState(nullptr, "AAFUGO", key, b.data(), (int)b.size());
  return b.data();
}

static bool globalFlag(const char *key, bool dflt) {
  const char *v = GetExtState("AAFUGO", key);
  return (v && *v) ? v[0] == '1' : dflt;
}

// The project keys of the file names, one per target (Pro Tools, Others, DAWproject, DaVinci Resolve).
static const char *const kNameKeys[aafugo::kTargetCount] = {"name_protools", "name_nuendo", "name_dawproject",
                                                            "name_resolve"};

// The default file name for a target: "<project>_ProTools", "<project>_Resolve", or "<project>_Nuendo-Cubase" for
// the general AAF and the DAWproject.
// The general AAF kept "_Nuendo-Cubase" when it became "Others" (2026-12-14, PR #8); a new name was asked about
// that day but not decided.
static std::string defaultName(const std::string &projName, int target) {
  return projName + (target == aafugo::kTargetProTools  ? "_ProTools"
                     : target == aafugo::kTargetResolve ? "_Resolve"
                                                        : "_Nuendo-Cubase");
}

// Picks the look of the AAFugo windows: System (REAPER's theme colors), Dark or Light, as chosen
// last time with a click on the AAFugo mark.
static void applyLook() {
  const char *v = GetExtState("AAFUGO", "look");
  std::string look = v ? v : "";
  aafugo::setThemeFromReaper([](const char *key) { return GetThemeColor(key, 0); });
  aafugo::setThemeMode(look == "dark" ? 1 : look == "light" ? 2 : 0);
}

// A short line about the non-audio items, which stay in REAPER: "1 video item and 2 empty items
// stay in REAPER." Empty when there are none.
static std::string nonAudioLine(const aafugo::Session &s) {
  std::map<std::string, int> kinds;
  for (auto &n : s.nonaudio) kinds[n.kind]++;
  std::vector<std::string> parts;
  for (auto &k : kinds) {
    std::string what = k.first == "MIDI"         ? "MIDI item"
                       : k.first == "VIDEO"      ? "video item"
                       : k.first == "NOTES"      ? "empty item"
                       : k.first == "SUBPROJECT" ? "subproject"
                       : k.first == "GENERATOR"  ? "generator item"
                                                 : "other item";
    parts.push_back(std::to_string(k.second) + " " + what + (k.second == 1 ? "" : "s"));
  }
  if (parts.empty()) return "";
  std::string t;
  for (size_t i = 0; i < parts.size(); i++) t += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
  return t + (s.nonaudio.size() == 1 ? " stays" : " stay") + " in REAPER, not exported.";
}

// The video line: the file's name and size, or how many files there are. Empty without video.
static std::string videoInfoText() {
  std::vector<std::string> videos = videoFiles(nullptr);
  if (videos.empty()) return "";
  std::error_code ec;
  unsigned long long total = 0;
  for (auto &v : videos) {
    auto sz = fs::file_size(fs::u8path(v), ec);
    if (!ec) total += sz;
  }
  std::string info =
      videos.size() == 1 ? fs::u8path(videos[0]).filename().u8string() : std::to_string(videos.size()) + " video files";
  return info + " \xc2\xb7 " + sizeText(total);
}

// The session's sample rate and frame rate: "48 kHz · 30 fps".
static std::string seatText(const aafugo::Session &s) {
  char b[64];
  snprintf(b, sizeof b, "%g kHz \xc2\xb7 %g fps", s.sampleRate / 1000.0, std::round(s.fps * 1000) / 1000);
  return b;
}

// The line on the right of every window's top bar: "SpottingDemo.RPP · 48 kHz · 30 fps · 00:00:00:00".
static std::string sessionLine(const std::string &projFile, const aafugo::Session &s) {
  return fs::u8path(projFile).filename().u8string() + " \xc2\xb7 " + seatText(s) + " \xc2\xb7 " + s.tc(0);
}

// A length as people read it: "4:03", or "1:12:30" from an hour on.
static std::string lengthText(double seconds) {
  long long t = std::llround(std::max(0.0, seconds));
  char b[32];
  if (t >= 3600)
    snprintf(b, sizeof b, "%lld:%02lld:%02lld", t / 3600, t / 60 % 60, t % 60);
  else
    snprintf(b, sizeof b, "%lld:%02lld", t / 60, t % 60);
  return b;
}

// Shows the terminal: the departures board with the destinations, the session's facts and the
// Pre-Flight notes. Returns false when the user cancels; `target` gets the destination picked.
// Bernd's request (2026-12-14, "a start window with a terminal and a boarding pass at the end", commit ebc8734): the
// terminal replaced the Pre-Flight message box, the boarding pass the "Cheers" message at the end.
static bool askDestination(aafugo::ExportTarget *target, const std::string &projFile, const aafugo::Session &s) {
  aafugo::TerminalInfo t;
  t.target = *target;
  t.sessionLine = sessionLine(projFile, s);
  t.passenger = fs::u8path(projFile).stem().u8string();
  t.gate = s.tc(0);
  t.seat = seatText(s);
  int items = 0;
  for (auto &tr : s.tracks) items += (int)tr.clips.size();
  t.luggage = std::to_string(s.tracks.size()) + (s.tracks.size() == 1 ? " track" : " tracks") + " \xc2\xb7 " +
              std::to_string(items) + (items == 1 ? " item" : " items");
  t.length = lengthText(GetProjectLength(nullptr));
  std::string video = videoInfoText();
  t.carryOn = video.empty() ? "No video" : video;
  for (auto &f : s.findings) t.notes.push_back({f.level, f.title, f.detail});
  t.saveLook = [](const char *look) { SetExtState("AAFUGO", "look", look, true); };
  applyLook();
  if (!aafugo::runTerminal(GetMainHwnd(), t)) return false;
  *target = (aafugo::ExportTarget)t.target;
  return true;
}

// Asks for the export choices in the export window, starting from the remembered ones and the
// session just read. Returns false when the user cancels. `projFile` is the saved project's file.
static bool askChoices(aafugo::ExportTarget target, const std::string &projFile, const aafugo::Session &s,
                       aafugo::ExportChoice *c) {
  fs::path proj = fs::u8path(projFile);
  std::string projName = proj.stem().u8string();

  // The defaults are what AAFugo 0.2 did without asking: "<project folder>/AAFugo export",
  // "<project>_ProTools" (or _Nuendo-Cubase), audio embedded, no video copy, guide mix on, and
  // the items with take FX, pitch or playrate rendered. (PR #2, 2026-12-13: someone who just clicks
  // through gets exactly the export of 0.2.3.) Folder levels start off, Bernd's choice (2026-12-14, PR #8).
  std::string defFolder = (proj.parent_path() / "AAFugo export").u8string();
  std::string f = projState("folder");
  c->folder = f.empty() ? defFolder : f;
  for (int t = 0; t < aafugo::kTargetCount; t++) {
    std::string n = projState(kNameKeys[t]);
    c->names[t] = n.empty() ? defaultName(projName, t) : n;
  }
  c->target = target;
  c->linked = globalFlag("linked", false);
  c->render = globalFlag("render", true);
  c->copyVideo = globalFlag("copyVideo", false);
  c->guide = globalFlag("guide", true);
  c->foldFolders = globalFlag("foldFolders", false);
  c->saveLook = [](const char *look) { SetExtState("AAFUGO", "look", look, true); };

  // The session's facts: its file, sample rate, frame rate and start, and its tracks.
  c->sessionLine = sessionLine(projFile, s);
  c->nonAudioLine = nonAudioLine(s);
  c->renderItems = 0;
  c->tracks.clear();
  for (auto &t : s.tracks) {
    aafugo::ExportTrack et;
    et.name = t.name.empty() ? "Track " + std::to_string(t.index + 1) : t.name;
    if (t.color.size() == 7 && t.color[0] == '#') et.color = (uint32_t)std::stoul(t.color.substr(1), nullptr, 16);
    et.items = (int)t.clips.size();
    et.depth = t.depth;
    et.isFolder = t.isFolder;
    c->tracks.push_back(et);
    for (auto &cl : t.clips)
      if (!cl.needsRender.empty() && !cl.muted) c->renderItems++;
  }

  // The video line: the file's name and size, or how many files there are.
  c->videoInfo = videoInfoText();
  c->hasVideo = !c->videoInfo.empty();
  c->folderLevels = aafugo::folderLevelsText(s);

  applyLook();
  if (!aafugo::runExportDialog(GetMainHwnd(), *c)) return false;

  // Remember the choices for next time.
  SetExtState("AAFUGO", "linked", c->linked ? "1" : "0", true);
  if (c->renderItems) SetExtState("AAFUGO", "render", c->render ? "1" : "0", true);
  if (c->hasVideo) SetExtState("AAFUGO", "copyVideo", c->copyVideo ? "1" : "0", true);
  if (c->isAaf()) SetExtState("AAFUGO", "guide", c->guide ? "1" : "0", true);
  if (c->isAaf()) SetExtState("AAFUGO", "foldFolders", c->foldFolders ? "1" : "0", true);
  SetProjExtState(nullptr, "AAFUGO", "folder", c->folder == defFolder ? "" : c->folder.c_str());
  for (int t = 0; t < aafugo::kTargetCount; t++)
    SetProjExtState(nullptr, "AAFUGO", kNameKeys[t],
                    c->names[t] == defaultName(projName, t) ? "" : c->names[t].c_str());
  return true;
}

// Takes the tracks the user switched off out of the session, by their place in the list (the
// window lists the session's tracks in the same order).
static void keepChosenTracks(aafugo::Session &s, const aafugo::ExportChoice &c) {
  std::vector<aafugo::Track> kept;
  for (size_t i = 0; i < s.tracks.size(); i++)
    if (i >= c.tracks.size() || c.tracks[i].include) kept.push_back(s.tracks[i]);
  s.tracks.swap(kept);
}

// Copies the session's video files into the export folder. Each copied file goes into the
// boarding pass's baggage, and a note says where the video starts or what could not be copied.
// Why a copy and not inside the AAF (Bernd, 2026-12-09; the copy came with PR #2, 2026-12-13): Pro Tools takes
// picture from an AAF only as Avid MXF (DNxHD), so an MP4 travels as a file of its own next to the AAF.
static void copyVideos(const fs::path &dir, const aafugo::Session &s, aafugo::BoardingInfo *pass) {
  double first = 0;
  std::vector<std::string> videos = videoFiles(&first);
  int copied = 0;
  std::string failed;
  for (auto &v : videos) {
    std::error_code ec;
    fs::path from = fs::u8path(v), to = dir / from.filename();
    bool there = fs::exists(to, ec) && fs::equivalent(from, to, ec);  // the video is in that folder already
    if (!there) fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (!there && ec) {
      failed += (failed.empty() ? "" : ", ") + from.filename().u8string();
      continue;
    }
    copied++;
    auto size = fs::file_size(to, ec);
    pass->baggage.push_back({from.filename().u8string(), "Reference video \xc2\xb7 " + sizeText(ec ? 0 : size)});
  }
  if (copied)
    pass->notes.push_back(std::string(copied == 1 ? "Video copied along" : "Videos copied along") + ", it starts at " +
                          s.tc(first) + ".");
  if (!failed.empty()) pass->notes.push_back("Could not copy the video: " + failed + ".");
}

// The size of a file, or of all files in a folder, as people say it.
static std::string sizeOf(const fs::path &p) {
  std::error_code ec;
  unsigned long long total = 0;
  if (fs::is_directory(p, ec)) {
    for (auto &e : fs::directory_iterator(p, ec))
      if (e.is_regular_file(ec)) total += e.file_size(ec);
  } else
    total = fs::file_size(p, ec);
  return sizeText(ec ? 0 : total);
}

// The export, from the menu:
//   1. save the project and read it, then ask where the export goes and how (the export window)
//   2. show the terminal (destination and Pre-Flight notes), then the export window
//   3. render the items with take FX, pitch or playrate into a copy of the project (when chosen;
//      the session itself stays as it was)
//   4. for AAF: render the stereo guide mix over the video's range (when chosen)
//   5. copy the video along (when chosen), write the file and show what went out on the boarding pass
static void exportSteps(aafugo::ExportTarget target) {
  // Step 1: the project must have a file. We save it, so the .rpp on disk matches what the user
  // sees, and read it with the core parser. The export window shows what was read. The project
  // is saved again afterwards, so the remembered folder and names are kept in it.
  char fn[4096] = "";
  EnumProjects(-1, fn, sizeof fn);
  if (!fn[0]) {
    ShowMessageBox("Save the project first. AAFugo exports a saved REAPER project.", kTitle, 0);
    return;
  }
  Main_OnCommand(40026, 0);  // File: Save project
  aafugo::Session s;
  try {
    s = aafugo::loadRpp(fn);
  } catch (std::exception &e) {
    fail(std::string("Could not read the project: ") + e.what());
    return;
  }
  if (!askDestination(&target, fn, s)) return;
  aafugo::ExportChoice choice;
  if (!askChoices(target, fn, s, &choice)) return;
  Main_OnCommand(40026, 0);  // File: Save project (with the remembered choices)
  target = (aafugo::ExportTarget)choice.target;
  keepChosenTracks(s, choice);

  // The export's folder and file. An existing file is only replaced when the user says so.
  fs::path dir = fs::u8path(choice.folder);
  fs::path out = dir / fs::u8path(choice.name + choice.extension());
  std::error_code ec;
  if (fs::exists(out, ec)) {
    std::string q = out.filename().u8string() + " is already in that folder.\nReplace it?";
    if (ShowMessageBox(q.c_str(), kTitle, 4) != 6) return;  // 4: Yes / No, 6: Yes
  }

  // Step 3: render into a project copy, read the copy instead of the session, and delete the
  // copy again. The session itself is never changed.
  if (choice.render && choice.renderItems) {
    std::string copy;
    int n = 0;
    if (renderedCopy(fn, &copy, &n)) {
      try {
        aafugo::Session r2 = aafugo::loadRpp(copy);
        r2.name = s.name;
        keepChosenTracks(r2, choice);
        s = r2;
      } catch (std::exception &e) {
        fail(std::string("Rendering failed, nothing exported: ") + e.what());
        std::remove(copy.c_str());
        return;
      }
      std::remove(copy.c_str());
    }
  }

  // Step 4: the export folder.
  fs::create_directories(dir, ec);
  if (!fs::is_directory(dir, ec)) {
    fail("Can't create the folder " + choice.folder + ". Nothing exported.");
    return;
  }

  // The boarding pass, filled in as the export goes: the flight, the files and the notes.
  aafugo::BoardingInfo pass;
  pass.target = target;
  pass.sessionLine = choice.sessionLine;
  pass.passenger = out.filename().u8string();
  pass.gate = s.tc(0);
  pass.seat = seatText(s);
  pass.travelClass = target == aafugo::kTargetDawProject ? "DAWproject" : choice.linked ? "Linked BWF" : "Embedded";
  pass.flight = aafugo::flightNumber(target);
  pass.folder = dir.u8string();
  pass.saveLook = choice.saveLook;

  // Step 5: write the file.
  if (target == aafugo::kTargetDawProject) {
    aafugo::ExportSummary r = aafugo::writeDawProject(s, out.u8string());
    if (!r.error.empty()) {
      fail("Export failed: " + r.error, true);
      return;
    }
    pass.onBoard = {
        {r.tracks, "tracks"}, {r.clips, "clips"}, {r.fades, "fades"}, {r.gains, "clip gains"}, {r.plugins, "plug-ins"}};
    pass.baggage.push_back({pass.passenger, "DAWproject \xc2\xb7 " + sizeOf(out)});
    if (r.folders)
      pass.notes.push_back(std::to_string(r.folders) + (r.folders == 1 ? " folder" : " folders") +
                           " became group tracks.");
    if (r.pluginsSkipped)
      pass.notes.push_back(std::to_string(r.pluginsSkipped) +
                           (r.pluginsSkipped == 1 ? " plug-in was" : " plug-ins were") + " left out.");
  } else {
    aafugo::AafOptions o;
    // Pro Tools cuts track names after 31 characters, so AAFugo does it itself and keeps the endings (PR #1).
    if (target == aafugo::kTargetProTools) o.nameLimit = 31;
    o.trackLevelOnClips = target == aafugo::kTargetResolve;  // Fairlight ignores track levels in an AAF
    o.tmpDir = dir.u8string();
    o.linked = choice.linked;
    o.foldFolders = choice.foldFolders;
    if (choice.linked) o.mediaDir = (dir / fs::u8path(choice.name + " Audio Files")).u8string();

    // the stereo guide mix, exactly as long as the video (no video: the whole project)
    double gs = 0, ge = 0;
    bool video = videoRange(&gs, &ge);
    if (!video) {
      gs = 0;
      ge = GetProjectLength(nullptr);
    }
    std::string guide;
    if (choice.guide && ge > gs && renderGuide(dir, choice.name + "_Guide", gs, ge, s.sampleRate, &guide)) {
      o.guidePath = guide;
      o.guidePos = gs;
    }

    // Write the AAF, then note what went out.
    aafugo::AafSummary r = aafugo::writeAaf(s, out.u8string(), o);
    if (!r.ok) {
      fail("Export failed: " + r.error, true);
      return;
    }
    pass.onBoard = {{r.tracks, "tracks"},
                    {r.clips, "clips"},
                    {r.fades, "fades"},
                    {r.crossfades, "crossfades"},
                    {r.gains, "clip gains"}};
    pass.baggage.push_back({pass.passenger, "AAF \xc2\xb7 " + sizeOf(out)});
    if (choice.linked) {
      fs::path media = fs::u8path(o.mediaDir);
      pass.baggage.push_back(
          {media.filename().u8string() + "/", std::to_string(r.mediaFiles) + " BWF \xc2\xb7 " + sizeOf(media)});
      pass.notes.push_back("Audio linked: send the folder \"" + media.filename().u8string() + "\" along with the AAF.");
    }
    if (choice.guide && r.guide) {
      pass.baggage.push_back({fs::u8path(guide).filename().u8string(), "Guide mix \xc2\xb7 " + lengthText(ge - gs)});
      pass.notes.push_back(video ? "Stereo guide mix on top, as long as the video."
                                 : "Stereo guide mix on top (no video found: the whole project).");
    } else if (choice.guide) {
      pass.notes.push_back("The guide mix could not be rendered.");
      aafugo::logError("The guide mix could not be rendered.");
    }
    // Pan and automation in plain words, leaving out what is zero ("Pan on 2 tracks." rather than "Pan on 2 tracks,
    // automated on 0. Volume automation on 0 tracks."), and saying "1 track", not "1 tracks".
    auto tracks = [](int n) { return std::to_string(n) + (n == 1 ? " track" : " tracks"); };
    std::string mix;
    if (r.pans)
      mix = "Pan on " + tracks(r.pans) + (r.panAutomation ? ", automated on " + std::to_string(r.panAutomation) : "") +
            ".";
    if (r.volumeAutomation)
      mix += (mix.empty() ? "" : " ") + std::string("Volume automation on ") + tracks(r.volumeAutomation) + ".";
    if (!mix.empty()) pass.notes.push_back(mix);
    if (r.renamed) pass.notes.push_back("Duplicate track names got a number.");
  }

  // The video copy (when chosen), then the boarding pass. The log notes what went out.
  if (choice.copyVideo) copyVideos(dir, s, &pass);
  std::string written = "Exported " + pass.passenger + " (" + pass.travelClass + "):";
  for (auto &n : pass.onBoard) written += " " + std::to_string(n.first) + " " + n.second + ",";
  written.back() = '.';
  aafugo::logInfo(written);
  applyLook();
  aafugo::runBoardingPass(GetMainHwnd(), pass);
}

// The export from the menu, guarded: an unexpected error anywhere in it is caught, shown and
// written to the log instead of taking REAPER down. (With the error log, 2026-12-14, commit 34979f7.)
static void exportSession(aafugo::ExportTarget target) {
  try {
    exportSteps(target);
  } catch (std::exception &e) {
    fail(std::string("AAFugo ran into an unexpected error: ") + e.what(), true);
  } catch (...) {
    fail("AAFugo ran into an unexpected error.", true);
  }
}

// ---------------------------------------------------------------- non-audio sorting

static std::string kindOf(MediaItem *it) {
  MediaItem_Take *tk = GetActiveTake(it);
  if (!tk) return "NOTES";  // empty item
  PCM_source *src = GetMediaItemTake_Source(tk);
  if (!src) return "NOTES";
  char t[64] = "";
  GetMediaSourceType(src, t, sizeof t);
  std::string k = t;
  if (k == "WAVE" || k == "FLAC" || k == "MP3" || k == "VORBIS" || k == "OPUS" || k == "WAVPACK" || k == "SECTION")
    return "";
  if (k == "MIDI" || k == "MIDIPOOL") return "MIDI";
  if (k == "VIDEO") return "VIDEO";
  if (k == "RPP_PROJECT") return "SUBPROJECTS";
  if (k == "CLICK") return "GENERATORS";
  if (k == "EMPTY" || k.empty()) return "NOTES";
  return "OTHER";
}

// Moves non-audio items (MIDI, video, notes ...) onto their own "NON-AUDIO - ..." tracks in the open
// project, in one undo step.
static void sortNonAudio() {
  std::map<std::string, std::vector<MediaItem *>> found;
  int nt = CountTracks(nullptr);
  for (int i = 0; i < nt; i++) {
    MediaTrack *tr = GetTrack(nullptr, i);
    char name[256] = "";
    GetSetMediaTrackInfo_String(tr, "P_NAME", name, false);
    if (!strncmp(name, "NON-AUDIO", 9)) continue;  // sorted already
    for (int j = 0; j < CountTrackMediaItems(tr); j++) {
      MediaItem *it = GetTrackMediaItem(tr, j);
      std::string k = kindOf(it);
      if (!k.empty()) found[k].push_back(it);
    }
  }
  if (found.empty()) {
    ShowMessageBox("No non-audio items on the tracks.", kTitle, 0);
    return;
  }
  Undo_BeginBlock2(nullptr);
  PreventUIRefresh(1);
  std::string summary;
  for (const char *k : {"VIDEO", "MIDI", "NOTES", "SUBPROJECTS", "GENERATORS", "OTHER"}) {
    auto f = found.find(k);
    if (f == found.end()) continue;
    std::string tn = std::string("NON-AUDIO \xE2\x80\x93 ") + k;
    MediaTrack *dest = nullptr;
    for (int i = 0; i < CountTracks(nullptr) && !dest; i++) {
      char name[256] = "";
      GetSetMediaTrackInfo_String(GetTrack(nullptr, i), "P_NAME", name, false);
      if (tn == name) dest = GetTrack(nullptr, i);
    }
    if (!dest) {
      int at = CountTracks(nullptr);
      InsertTrackAtIndex(at, false);
      dest = GetTrack(nullptr, at);
      GetSetMediaTrackInfo_String(dest, "P_NAME", (char *)tn.c_str(), true);
    }
    for (MediaItem *it : f->second) MoveMediaItemToTrack(it, dest);
    summary += std::to_string(f->second.size()) + " " + k + "\n";
  }
  PreventUIRefresh(-1);
  TrackList_AdjustWindows(false);
  UpdateArrange();
  Undo_EndBlock2(nullptr, "AAFugo: sort non-audio items", -1);
  ShowMessageBox(("Moved onto NON-AUDIO tracks:\n\n" + summary + "\nUndo brings them back.").c_str(), kTitle, 0);
}

// ---------------------------------------------------------------- update from GitHub

// native folder chooser (macOS / Linux through SWELL, Windows through the shell)
static bool pickFolder(const char *title, const std::string &start, std::string *out) {
#ifdef _WIN32
  (void)start;
  wchar_t wtitle[256];
  MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
  BROWSEINFOW bi;
  memset(&bi, 0, sizeof(bi));
  bi.hwndOwner = GetMainHwnd();
  bi.lpszTitle = wtitle;
  bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
  if (!pidl) return false;
  wchar_t wpath[MAX_PATH * 4];
  bool ok = SHGetPathFromIDListW(pidl, wpath) != 0;
  CoTaskMemFree(pidl);
  if (!ok) return false;
  char buf[MAX_PATH * 8];
  WideCharToMultiByte(CP_UTF8, 0, wpath, -1, buf, sizeof(buf), NULL, NULL);
  *out = buf;
  return true;
#else
  char buf[4096] = {0};
  if (!BrowseForDirectory(title, start.empty() ? NULL : start.c_str(), buf, sizeof(buf)) || !buf[0]) return false;
  *out = buf;
  return true;
#endif
}

// The newer version's number ("0.3"), or "" when there is none.
static std::string updTag() {
  std::string tag, url;
  if (aafugo::updateCheckState(&tag, &url) != 1) return "";
  if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) tag.erase(0, 1);
  return tag;
}

// The newer version's release page on GitHub.
static std::string updPage() {
  std::string tag, url;
  aafugo::updateCheckState(&tag, &url);
  return url;
}

// the main entry: download and install, install what is there, or try again; without an installer for
// this system the release page
static void updateClick() {
  if (updTag().empty()) return;
  std::string path;
  int dl = aafugo::updateDownloadState(nullptr, &path, nullptr);
  if (aafugo::updateAssetUrl().empty())
    aafugo::openWebPage(updPage());
  else if (dl == 2)
    aafugo::openInstaller(path);
  else if (dl != 1)
    aafugo::updateDownloadStart(true);
}

// Lets the user pick the folder updates are downloaded to (kept across REAPER sessions).
static void updateChooseFolder() {
  std::string p;
  if (pickFolder("AAFugo: choose where updates are downloaded to", aafugo::updateFolder(), &p))
    aafugo::setUpdateFolder(p, true);
}

// ---------------------------------------------------------------- actions and menu

// REAPER calls this for every action that runs (menu, shortcut, action list).
// We answer true for our own command ids and false for everything else, so REAPER
// passes those on. An id of 0 means the action could not be registered.
static bool onAction(KbdSectionInfo *, int command, int, int, int, HWND) {
  if (command && command == g_cmdExportPT) {
    exportSession(aafugo::kTargetProTools);
    return true;
  }
  if (command && command == g_cmdExportDV) {
    exportSession(aafugo::kTargetResolve);
    return true;
  }
  if (command && command == g_cmdExportDP) {
    exportSession(aafugo::kTargetDawProject);
    return true;
  }
  if (command == g_cmdExport && g_cmdExport) {
    exportSession(aafugo::kTargetNuendo);
    return true;
  }
  if (command == g_cmdSort && g_cmdSort) {
    sortNonAudio();
    return true;
  }
  if (command && command == g_cmdUpd) {
    updateClick();
    return true;
  }

  // The update submenu. Download and folder choices are ignored while a download runs.
  if (command && command == g_cmdUpdOnly) {
    if (aafugo::updateDownloadState(nullptr, nullptr, nullptr) != 1) aafugo::updateDownloadStart(false);
    return true;
  }
  if (command && (command == g_cmdUpdInstall || command == g_cmdUpdReveal)) {
    std::string path;
    if (aafugo::updateDownloadState(nullptr, &path, nullptr) == 2) {
      if (command == g_cmdUpdInstall)
        aafugo::openInstaller(path);
      else
        aafugo::revealInFileBrowser(path);
    }
    return true;
  }
  if (command && command == g_cmdUpdFolder) {
    if (aafugo::updateDownloadState(nullptr, nullptr, nullptr) != 1) updateChooseFolder();
    return true;
  }
  if (command && command == g_cmdUpdNews) {
    std::string u = updPage();
    if (!u.empty()) aafugo::openWebPage(u);
    return true;
  }
  if (command == g_cmdManual && g_cmdManual) {
    openManualPage(kManualUrl);
    return true;
  }
  return false;
}

// Menu helpers: a command, a separator, a greyed-out line of text.
static void addItem(HMENU menu, int id, const char *text) {
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE | MIIM_ID;
  mi.fType = MFT_STRING;
  mi.wID = (UINT)id;
  mi.dwTypeData = (char *)text;
  InsertMenuItem(menu, GetMenuItemCount(menu), TRUE, &mi);
}

static void addSep(HMENU menu) {
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE;
  mi.fType = MFT_SEPARATOR;
  InsertMenuItem(menu, GetMenuItemCount(menu), TRUE, &mi);
}

static void addGrey(HMENU menu, const std::string &text) {
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE | MIIM_STATE | MIIM_ID;
  mi.fType = MFT_STRING;
  mi.fState = MFS_GRAYED;
  mi.wID = 0;
  mi.dwTypeData = (char *)text.c_str();
  InsertMenuItem(menu, GetMenuItemCount(menu), TRUE, &mi);
}

static HMENU g_updSub = nullptr;  // the update entry's submenu, rebuilt each time the menu opens
static int g_updPos = -1;         // its position in the Extensions menu (-1: not there)

// the update entry, like the footer note in OLAAF:
//   "● 0.3 is out"  ·  "Downloading 0.3 … 42%"  ·  "● 0.3 downloaded"  ·  "● Download failed"  (last item of the AAFugo
//   menu)
// with the right-click choices of the footer as its submenu
static void updateMenuEntry(HMENU menu) {
  // find our entry by its submenu (other extensions may have added items around it)
  if (g_updSub)
    for (int i = GetMenuItemCount(menu) - 1; i >= 0; i--)
      if (GetSubMenu(menu, i) == g_updSub) {
        DeleteMenu(menu, i, MF_BYPOSITION);  // destroys the submenu too
        break;
      }
  g_updPos = -1;
  g_updSub = nullptr;

  // No newer version on GitHub: no entry at all.
  std::string tag = updTag();
  if (tag.empty()) return;
  double prog = 0;
  std::string path, err;
  int dl = aafugo::updateDownloadState(&prog, &path, &err);
  bool direct = !aafugo::updateAssetUrl().empty();
  std::string dir = aafugo::updateFolder(), shortDir = dir.substr(dir.find_last_of("/\\") + 1);

  // The entry's text follows the download state: 0 nothing yet, 1 running, 2 done, 3 failed.
  std::string label;
  if (dl == 1)
    label = prog >= 0 ? "Downloading " + tag + " \xe2\x80\xa6 " + std::to_string((int)(prog * 100)) + "%"
                      : "Downloading " + tag + " \xe2\x80\xa6";
  else if (dl == 2)
    label = "\xe2\x97\x8f " + tag + " downloaded";
  else if (dl == 3)
    label = "\xe2\x97\x8f Download failed";
  else
    label = "\xe2\x97\x8f " + tag + " is out";

  // The submenu offers what makes sense in this state. Without an installer for this
  // system on the release ("direct" is false), the only way is the release page.
  HMENU sub = CreatePopupMenu();
  if (dl == 2) {
    addItem(sub, g_cmdUpdInstall, "Install now");
#ifdef _WIN32
    addItem(sub, g_cmdUpdReveal, "Show in Explorer");
#else
    addItem(sub, g_cmdUpdReveal, "Show in Finder");
#endif
    addGrey(sub, "Quit REAPER before you click Install");
  } else if (dl == 1) {
    addGrey(sub, label);
  } else {
    if (dl == 3) {
      addItem(sub, g_cmdUpd, "Try again");
      if (!err.empty()) addGrey(sub, "(" + err + ")");
    } else if (direct) {
      addItem(sub, g_cmdUpd, "Download and install");
    }
    if (direct)
      addItem(sub, g_cmdUpdOnly, "Download only (install later)");
    else
      addItem(sub, g_cmdUpd, "Get it from the release page");
  }
  addSep(sub);
  if (dl != 1)
    addItem(sub, g_cmdUpdFolder, ("Download to: " + (shortDir.empty() ? dir : shortDir) + " \xe2\x80\xa6").c_str());
  addItem(sub, g_cmdUpdNews, "What's new (release page)");

  // Append the entry with its submenu at the end of the AAFugo menu and remember where it is.
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE | MIIM_SUBMENU;
  mi.fType = MFT_STRING;
  mi.hSubMenu = sub;
  mi.dwTypeData = (char *)label.c_str();
  g_updPos = GetMenuItemCount(menu);
  InsertMenuItem(menu, g_updPos, TRUE, &mi);
  g_updSub = sub;
}

// Extensions > dmajorsound > AAFugo > ... . The "dmajorsound" submenu is shared with OLAAF and the
// other dmajorsound extensions: each finds it by its exact name and only creates it when it's missing.
// (Since 0.2.1, 2026-12-09, commit c7b6aed; the same rule as OLAAF's findOrAddSubmenu.)
static std::string menuText(HMENU menu, int pos, HMENU *sub) {
  char buf[256] = {0};
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE | MIIM_SUBMENU;
  mi.dwTypeData = buf;
  mi.cch = sizeof(buf) - 1;
  if (!GetMenuItemInfo(menu, pos, TRUE, &mi)) return "";
  if (sub) *sub = mi.hSubMenu;
  return (mi.fType & MFT_SEPARATOR) ? "" : std::string(buf);
}

// Changes the text of a menu item (used for the update dot on "AAFugo").
static void setMenuText(HMENU menu, int pos, const std::string &text) {
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE;
  mi.fType = MFT_STRING;
  mi.dwTypeData = (char *)text.c_str();
  SetMenuItemInfo(menu, pos, TRUE, &mi);
}

// same rule as OLAAF's findOrAddSubmenu: found by its exact name, else made on top
static HMENU findOrAddSubmenu(HMENU parent, const char *name) {
  for (int i = 0; i < GetMenuItemCount(parent); i++) {
    HMENU sub = nullptr;
    if (menuText(parent, i, &sub) == name && sub) return sub;
  }
  HMENU sub = CreatePopupMenu();
  MENUITEMINFO mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  mi.fMask = MIIM_TYPE | MIIM_SUBMENU;
  mi.fType = MFT_STRING;
  mi.hSubMenu = sub;
  mi.dwTypeData = (char *)name;
  InsertMenuItem(parent, 0, TRUE, &mi);  // on top: the extensions' own entries come before third-party submenus
  return sub;
}

static HMENU g_dmMenu = nullptr, g_aafMenu = nullptr;

// a dot on "AAFugo" while a new version is out ("dmajorsound" keeps its exact name: the other
// dmajorsound extensions find the shared submenu by it). Rejected: the dot on "dmajorsound" itself, because
// a changed name there would make OLAAF and the others create a second "dmajorsound" menu.
static void markUpdate() {
  if (updTag().empty() || !g_dmMenu || !g_aafMenu) return;
  for (int i = 0; i < GetMenuItemCount(g_dmMenu); i++) {
    HMENU sub = nullptr;
    menuText(g_dmMenu, i, &sub);
    if (sub == g_aafMenu) setMenuText(g_dmMenu, i, "AAFugo  \xe2\x97\x8f");
  }
}

// REAPER calls this when it builds the Extensions menu (flag 0) and each time before it opens
// (flag 1). On 0 the AAFugo submenu is built, on 1 the update entry is brought up to date.
static void menuHook(const char *menuId, void *menu, int flag) {
  if (!menu || strcmp(menuId, "Main extensions")) return;
  HMENU ext = (HMENU)menu;
  if (flag == 0) {
    g_dmMenu = findOrAddSubmenu(ext, "dmajorsound");
    g_aafMenu = findOrAddSubmenu(g_dmMenu, "AAFugo");
    if (g_cmdExportPT) addItem(g_aafMenu, g_cmdExportPT, "Export AAF for Pro Tools...");
    if (g_cmdExportDV) addItem(g_aafMenu, g_cmdExportDV, "Export AAF for DaVinci Resolve...");
    if (g_cmdExport) addItem(g_aafMenu, g_cmdExport, "Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)...");
    if (g_cmdExportDP) addItem(g_aafMenu, g_cmdExportDP, "Export DAWproject...");
    addSep(g_aafMenu);
    if (g_cmdSort) addItem(g_aafMenu, g_cmdSort, "Sort non-audio items onto their own tracks");
    addSep(g_aafMenu);
    if (g_cmdManual) addItem(g_aafMenu, g_cmdManual, "Read manual");
    g_updPos = -1;
    g_updSub = nullptr;  // a new menu: nothing of ours in it yet
  }
  if (g_aafMenu) {
    updateMenuEntry(g_aafMenu);  // the menu is about to open: the update state as it is now
    markUpdate();
  }
}

// Entry point: REAPER loads the extension (rec != null) or unloads it (rec == null).
// Loading registers the actions, the menu hook and starts the update check.
extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(REAPER_PLUGIN_HINSTANCE hInstance,
                                                                 reaper_plugin_info_t *rec) {
  g_hInst = hInstance;
  aafugo::exportDialogSetInstance(hInstance);
  // Unload: take our hooks out again.
  if (!rec) {
    aafugo::logShutdown();  // a normal quit: no crash to report next time
    plugin_register("-hookcommand2", (void *)onAction);
    plugin_register("-hookcustommenu", (void *)menuHook);
    return 0;
  }

  // Load: check that this REAPER speaks our SDK version and fetch the API functions.
  if (rec->caller_version != REAPER_PLUGIN_VERSION || !rec->GetFunc) return 0;
  if (REAPERAPI_LoadAPI(rec->GetFunc) != 0) return 0;

  // The log lives in REAPER's resource folder, in "AAFUGO" (see log.h). The folder keeps its old
  // capital name, so the log of an older version is found and continued.
  aafugo::logInit((std::filesystem::u8path(GetResourcePath()) / "AAFUGO").u8string());
  // The 0.1 id stays (it keeps shortcuts): it is now the general AAF for Nuendo, Cubase, Logic and others
  // (renamed "Others" by Bernd on 2026-12-14, commits a7d878f and 60e928e; it was "Export AAF for Nuendo / Cubase").

  // Register the actions. The string ids are what REAPER stores for shortcuts and toolbars,
  // so they must never change; the second text is the name in the action list.
  static custom_action_register_t exp = {0, "DMAJORSOUND_AAFUGO_EXPORT",
                                         "AAFugo: Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)...",
                                         nullptr};
  static custom_action_register_t expPT = {0, "DMAJORSOUND_AAFUGO_EXPORT_PROTOOLS",
                                           "AAFugo: Export AAF for Pro Tools...", nullptr};
  static custom_action_register_t expDP = {0, "DMAJORSOUND_AAFUGO_EXPORT_DAWPROJECT", "AAFugo: Export DAWproject...",
                                           nullptr};
  g_cmdExportPT = plugin_register("custom_action", &expPT);
  g_cmdExportDP = plugin_register("custom_action", &expDP);
  // DaVinci Resolve got its own action when it got its own AAF (2026-12-14, commit 221c715, PR #8).
  static custom_action_register_t expDV = {0, "DMAJORSOUND_AAFUGO_EXPORT_RESOLVE",
                                           "AAFugo: Export AAF for DaVinci Resolve...", nullptr};
  g_cmdExportDV = plugin_register("custom_action", &expDV);
  static custom_action_register_t srt = {0, "DMAJORSOUND_AAFUGO_SORT",
                                         "AAFugo: Sort non-audio items onto their own tracks", nullptr};
  g_cmdExport = plugin_register("custom_action", &exp);
  g_cmdSort = plugin_register("custom_action", &srt);
  static custom_action_register_t man = {0, "DMAJORSOUND_AAFUGO_MANUAL", "AAFugo: Read manual", nullptr};
  g_cmdManual = plugin_register("custom_action", &man);
  // the update choices: actions too, so they work from the menu (no shortcuts expected)
  static custom_action_register_t u1 = {0, "DMAJORSOUND_AAFUGO_UPDATE", "AAFugo: Update (download and install)",
                                        nullptr};
  static custom_action_register_t u2 = {0, "DMAJORSOUND_AAFUGO_UPDATE_ONLY", "AAFugo: Update (download only)", nullptr};
  static custom_action_register_t u3 = {0, "DMAJORSOUND_AAFUGO_UPDATE_INSTALL", "AAFugo: Update (install downloaded)",
                                        nullptr};
  static custom_action_register_t u4 = {0, "DMAJORSOUND_AAFUGO_UPDATE_REVEAL",
                                        "AAFugo: Update (show downloaded installer)", nullptr};
  static custom_action_register_t u5 = {0, "DMAJORSOUND_AAFUGO_UPDATE_FOLDER",
                                        "AAFugo: Update (choose download folder)", nullptr};
  static custom_action_register_t u6 = {0, "DMAJORSOUND_AAFUGO_UPDATE_NEWS", "AAFugo: Update (what's new)", nullptr};
  g_cmdUpd = plugin_register("custom_action", &u1);
  g_cmdUpdOnly = plugin_register("custom_action", &u2);
  g_cmdUpdInstall = plugin_register("custom_action", &u3);
  g_cmdUpdReveal = plugin_register("custom_action", &u4);
  g_cmdUpdFolder = plugin_register("custom_action", &u5);
  g_cmdUpdNews = plugin_register("custom_action", &u6);
  // the download folder chosen once is kept across REAPER sessions
  if (const char *d = GetExtState("AAFUGO", "updateDir"))
    if (*d) aafugo::setUpdateFolder(d);
  aafugo::setUpdateFolderSaver([](const std::string &dir) { SetExtState("AAFUGO", "updateDir", dir.c_str(), true); });
  aafugo::updateCheckStart();  // once per REAPER session, in the background
  plugin_register("hookcommand2", (void *)onAction);
  AddExtensionsMainMenu();
  plugin_register("hookcustommenu", (void *)menuHook);
  return 1;
}
