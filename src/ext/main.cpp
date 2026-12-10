// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The REAPER extension: menu, actions and the export flow. The file formats themselves are
// written by the core library (src/core), which knows nothing about REAPER.
//
// Everything lives under Extensions > dmajorsound > AAFUGO:
//
//   * Export AAF for Pro Tools...         AAF with embedded audio, track names cut at 31 characters
//   * Export AAF for Nuendo / Cubase...   the same AAF without the name limit
//   * Export DAWproject...                DAWproject 1.0 (Nuendo/Cubase 14+, Studio One, Bitwig)
//
//     All three save the project, show the Pre-Flight list, offer to render items with take FX,
//     pitch or playrate first, and write into "<project folder>/AAFUGO export". The AAF exports
//     also render a stereo guide mix over the length of the video and put it on top.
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
#include "../../third_party/reaper-sdk/sdk/reaper_plugin.h"
#include "../../third_party/reaper-sdk/sdk/reaper_plugin_functions.h"

namespace fs = std::filesystem;

static int g_cmdExport = 0, g_cmdExportPT = 0, g_cmdExportDP = 0, g_cmdSort = 0, g_cmdManual = 0;
// Commands of the update entry. Until the 0.3 dialog brings a footer note like OLAAF has,
// the update lives as one entry (with a submenu) at the end of the AAFUGO menu.
static int g_cmdUpd = 0, g_cmdUpdOnly = 0, g_cmdUpdInstall = 0, g_cmdUpdReveal = 0, g_cmdUpdFolder = 0,
           g_cmdUpdNews = 0;
static const char *kTitle = "AAFUGO";
static const char *kManualUrl = "https://dmajorsound.com/software/aafugo/manual.html";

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

static std::string preflightText(const aafugo::Session &s) {
  std::string t = "PRE-FLIGHT  " + s.name + "\n\n";
  for (auto &f : s.findings) {
    const char *mark = f.level == "problem"   ? "[!] "
                       : f.level == "warning" ? "[?] "
                       : f.level == "ok"      ? "[ok] "
                                              : "[i] ";
    t += mark + f.title + (f.detail.empty() ? "" : "\n      " + f.detail) + "\n";
  }
  return t;
}

enum Target { NUENDO_AAF, PROTOOLS_AAF, DAWPROJECT };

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
  Undo_EndBlock2(nullptr, "AAFUGO: render items for export", -1);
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

  // Our settings: master mix, stereo, project sample rate, exactly start..end, no tail,
  // not added back to the project.
  GetSetProjectInfo(nullptr, "RENDER_SETTINGS", 0, true);    // master mix
  GetSetProjectInfo(nullptr, "RENDER_BOUNDSFLAG", 0, true);  // custom time range
  GetSetProjectInfo(nullptr, "RENDER_STARTPOS", start, true);
  GetSetProjectInfo(nullptr, "RENDER_ENDPOS", end, true);
  GetSetProjectInfo(nullptr, "RENDER_CHANNELS", 2, true);
  GetSetProjectInfo(nullptr, "RENDER_SRATE", sr, true);
  GetSetProjectInfo(nullptr, "RENDER_TAILFLAG", 0, true);
  GetSetProjectInfo(nullptr, "RENDER_ADDTOPROJ", 0, true);
  std::string d = dir.string(), n = name, fmt = "evaw";  // WAV, REAPER's default WAV settings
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
  *out = target.string();
  return true;
}

// The export, from the menu:
//   1. save the project and read it
//   2. show the Pre-Flight list (and ask about rendering when items need it)
//   3. render those items into a copy of the project (the session itself stays as it was)
//   4. for AAF: render the stereo guide mix over the video's range
//   5. write the file into "<project folder>/AAFUGO export" and show what went out
static void exportSession(Target target) {
  // Step 1: the project must have a file. We save it, so the .rpp on disk matches what the
  // user sees, and read it with the core parser.
  char fn[4096] = "";
  EnumProjects(-1, fn, sizeof fn);
  if (!fn[0]) {
    ShowMessageBox("Save the project first. AAFUGO exports a saved REAPER project.", kTitle, 0);
    return;
  }
  Main_OnCommand(40026, 0);  // File: Save project
  aafugo::Session s;
  try {
    s = aafugo::loadRpp(fn);
  } catch (std::exception &e) {
    ShowMessageBox(e.what(), kTitle, 0);
    return;
  }

  // Step 2: the Pre-Flight list. If items need rendering, the question becomes
  // Yes (render first) / No (export unrendered) / Cancel.
  const char *what = target == PROTOOLS_AAF ? "AAF for Pro Tools"
                     : target == NUENDO_AAF ? "AAF for Nuendo / Cubase"
                                            : "DAWproject (Nuendo/Cubase 14+, Studio One, Bitwig)";
  int render = 0;
  for (auto &t : s.tracks)
    for (auto &c : t.clips)
      if (!c.needsRender.empty() && !c.muted) render++;
  std::string msg = preflightText(s) + "\nExport " + what + "?";
  if (render) {
    msg += "\n\n" + std::to_string(render) + " item" + (render == 1 ? " has" : "s have") +
           " take FX, pitch or playrate.\nYes: render them first (your session stays as it is).\nNo: export them "
           "unrendered.";
    int r = ShowMessageBox(msg.c_str(), kTitle, 3);  // 6 yes, 7 no, 2 cancel
    if (r != 6 && r != 7) return;
    if (r == 6) {
      // Step 3: render into a project copy, read the copy instead of the session,
      // and delete the copy again. The session itself is never changed.
      std::string copy;
      int n = 0;
      if (renderedCopy(fn, &copy, &n)) {
        try {
          aafugo::Session r2 = aafugo::loadRpp(copy);
          r2.name = s.name;
          s = r2;
        } catch (std::exception &e) {
          ShowMessageBox((std::string("Rendering failed, nothing exported: ") + e.what()).c_str(), kTitle, 0);
          std::remove(copy.c_str());
          return;
        }
        std::remove(copy.c_str());
      }
    }
  } else if (ShowMessageBox(msg.c_str(), kTitle, 1) != 1) {
    return;
  }

  // Step 4: write the export into "<project folder>/AAFUGO export".
  fs::path dir = fs::path(fn).parent_path() / "AAFUGO export";
  std::error_code ec;
  fs::create_directories(dir, ec);
  char b[600];
  fs::path out;
  if (target == DAWPROJECT) {
    out = dir / (s.name + "_Nuendo-Cubase.dawproject");
    aafugo::ExportSummary r = aafugo::writeDawProject(s, out.string());
    if (!r.error.empty()) {
      ShowMessageBox(("Export failed: " + r.error).c_str(), kTitle, 0);
      return;
    }
    snprintf(b, sizeof b, "%d clips, %d fades, %d clip gains, %d tracks, %d folders, %d plugins (%d left out).",
             r.clips, r.fades, r.gains, r.tracks, r.folders, r.plugins, r.pluginsSkipped);
  } else {
    out = dir / (s.name + (target == PROTOOLS_AAF ? "_ProTools.aaf" : "_Nuendo-Cubase.aaf"));
    aafugo::AafOptions o;
    if (target == PROTOOLS_AAF) o.nameLimit = 31;
    o.tmpDir = dir.string();
    // the stereo guide mix, exactly as long as the video (no video: the whole project)
    double gs = 0, ge = 0;
    bool video = videoRange(&gs, &ge);
    if (!video) {
      gs = 0;
      ge = GetProjectLength(nullptr);
    }
    std::string guide;
    if (ge > gs && renderGuide(dir, s.name + "_Guide", gs, ge, s.sampleRate, &guide)) {
      o.guidePath = guide;
      o.guidePos = gs;
    }

    // Write the AAF, then tell the user what went out.
    aafugo::AafSummary r = aafugo::writeAaf(s, out.string(), o);
    if (!r.ok) {
      ShowMessageBox(("Export failed: " + r.error).c_str(), kTitle, 0);
      return;
    }
    snprintf(b, sizeof b,
             "%d tracks, %d clips, %d fades, %d crossfades, %d clip gains.\nPan: %d tracks, automated on %d. Volume "
             "automation on %d tracks.%s",
             r.tracks, r.clips, r.fades, r.crossfades, r.gains, r.pans, r.panAutomation, r.volumeAutomation,
             r.renamed ? "\nDuplicate track names got a number." : "");
    std::string g = r.guide ? (video ? "\nStereo guide mix on top, as long as the video."
                                     : "\nStereo guide mix on top (no video found: the whole project).")
                            : "\nThe guide mix could not be rendered.";
    strncat(b, g.c_str(), sizeof b - strlen(b) - 1);
  }
  ShowMessageBox(("Cheers. Your session is on its way.\n\n" + out.string() + "\n\n" + b).c_str(), kTitle, 0);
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
  Undo_EndBlock2(nullptr, "AAFUGO: sort non-audio items", -1);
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
  if (pickFolder("AAFUGO: choose where updates are downloaded to", aafugo::updateFolder(), &p))
    aafugo::setUpdateFolder(p, true);
}

// ---------------------------------------------------------------- actions and menu

// REAPER calls this for every action that runs (menu, shortcut, action list).
// We answer true for our own command ids and false for everything else, so REAPER
// passes those on. An id of 0 means the action could not be registered.
static bool onAction(KbdSectionInfo *, int command, int, int, int, HWND) {
  if (command && command == g_cmdExportPT) {
    exportSession(PROTOOLS_AAF);
    return true;
  }
  if (command && command == g_cmdExportDP) {
    exportSession(DAWPROJECT);
    return true;
  }
  if (command == g_cmdExport && g_cmdExport) {
    exportSession(NUENDO_AAF);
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
//   "● 0.3 is out"  ·  "Downloading 0.3 … 42%"  ·  "● 0.3 downloaded"  ·  "● Download failed"  (last item of the AAFUGO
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

  // Append the entry with its submenu at the end of the AAFUGO menu and remember where it is.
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

// Extensions > dmajorsound > AAFUGO > ... . The "dmajorsound" submenu is shared with OLAAF and the
// other dmajorsound extensions: each finds it by its exact name and only creates it when it's missing.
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

// Changes the text of a menu item (used for the update dot on "AAFUGO").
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

// a dot on "AAFUGO" while a new version is out ("dmajorsound" keeps its exact name: the other
// dmajorsound extensions find the shared submenu by it)
static void markUpdate() {
  if (updTag().empty() || !g_dmMenu || !g_aafMenu) return;
  for (int i = 0; i < GetMenuItemCount(g_dmMenu); i++) {
    HMENU sub = nullptr;
    menuText(g_dmMenu, i, &sub);
    if (sub == g_aafMenu) setMenuText(g_dmMenu, i, "AAFUGO  \xe2\x97\x8f");
  }
}

// REAPER calls this when it builds the Extensions menu (flag 0) and each time before it opens
// (flag 1). On 0 the AAFUGO submenu is built, on 1 the update entry is brought up to date.
static void menuHook(const char *menuId, void *menu, int flag) {
  if (!menu || strcmp(menuId, "Main extensions")) return;
  HMENU ext = (HMENU)menu;
  if (flag == 0) {
    g_dmMenu = findOrAddSubmenu(ext, "dmajorsound");
    g_aafMenu = findOrAddSubmenu(g_dmMenu, "AAFUGO");
    if (g_cmdExportPT) addItem(g_aafMenu, g_cmdExportPT, "Export AAF for Pro Tools...");
    if (g_cmdExport) addItem(g_aafMenu, g_cmdExport, "Export AAF for Nuendo / Cubase...");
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
extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(REAPER_PLUGIN_HINSTANCE, reaper_plugin_info_t *rec) {
  // Unload: take our hooks out again.
  if (!rec) {
    plugin_register("-hookcommand2", (void *)onAction);
    plugin_register("-hookcustommenu", (void *)menuHook);
    return 0;
  }

  // Load: check that this REAPER speaks our SDK version and fetch the API functions.
  if (rec->caller_version != REAPER_PLUGIN_VERSION || !rec->GetFunc) return 0;
  if (REAPERAPI_LoadAPI(rec->GetFunc) != 0) return 0;
  // the 0.1 id stays (keeps shortcuts): it is now the Nuendo / Cubase AAF

  // Register the actions. The string ids are what REAPER stores for shortcuts and toolbars,
  // so they must never change; the second text is the name in the action list.
  static custom_action_register_t exp = {0, "DMAJORSOUND_AAFUGO_EXPORT", "AAFUGO: Export AAF for Nuendo / Cubase...",
                                         nullptr};
  static custom_action_register_t expPT = {0, "DMAJORSOUND_AAFUGO_EXPORT_PROTOOLS",
                                           "AAFUGO: Export AAF for Pro Tools...", nullptr};
  static custom_action_register_t expDP = {0, "DMAJORSOUND_AAFUGO_EXPORT_DAWPROJECT", "AAFUGO: Export DAWproject...",
                                           nullptr};
  g_cmdExportPT = plugin_register("custom_action", &expPT);
  g_cmdExportDP = plugin_register("custom_action", &expDP);
  static custom_action_register_t srt = {0, "DMAJORSOUND_AAFUGO_SORT",
                                         "AAFUGO: Sort non-audio items onto their own tracks", nullptr};
  g_cmdExport = plugin_register("custom_action", &exp);
  g_cmdSort = plugin_register("custom_action", &srt);
  static custom_action_register_t man = {0, "DMAJORSOUND_AAFUGO_MANUAL", "AAFUGO: Read manual", nullptr};
  g_cmdManual = plugin_register("custom_action", &man);
  // the update choices: actions too, so they work from the menu (no shortcuts expected)
  static custom_action_register_t u1 = {0, "DMAJORSOUND_AAFUGO_UPDATE", "AAFUGO: Update (download and install)",
                                        nullptr};
  static custom_action_register_t u2 = {0, "DMAJORSOUND_AAFUGO_UPDATE_ONLY", "AAFUGO: Update (download only)", nullptr};
  static custom_action_register_t u3 = {0, "DMAJORSOUND_AAFUGO_UPDATE_INSTALL", "AAFUGO: Update (install downloaded)",
                                        nullptr};
  static custom_action_register_t u4 = {0, "DMAJORSOUND_AAFUGO_UPDATE_REVEAL",
                                        "AAFUGO: Update (show downloaded installer)", nullptr};
  static custom_action_register_t u5 = {0, "DMAJORSOUND_AAFUGO_UPDATE_FOLDER",
                                        "AAFUGO: Update (choose download folder)", nullptr};
  static custom_action_register_t u6 = {0, "DMAJORSOUND_AAFUGO_UPDATE_NEWS", "AAFUGO: Update (what's new)", nullptr};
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
