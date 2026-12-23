// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The REAPER extension's entry point. Everything lives under Extensions > dmajorsound > AAFugo:
//
//   * Export AAF for Pro Tools...         AAF with embedded audio, track names cut at 31 characters
//   * Export AAF for DaVinci Resolve...  the AAF with the track level on the clips (Fairlight ignores track levels)
//   * Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)...
//                                         the same AAF without the name limit: the general AAF for
//                                         Nuendo, Cubase, Adobe Audition, Logic Pro and others
//   * Export DAWproject...                DAWproject 1.0 (Nuendo/Cubase 14+, Studio One, Bitwig)
//
//     All of them save the project and open the terminal: a departures board with the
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
//
// Where it is in the code: actions.cpp lists the actions, extension_menu.cpp builds the menu, export_flow.cpp is the
// export step by step, terminal.cpp, export_dialog.cpp and boarding_pass.cpp are its windows.

#include <filesystem>

#include "actions.h"
#include "extension_menu.h"
#include "log.h"
#include "settings.h"
#include "theme.h"
#include "ui_kit.h"
#include "update.h"

#define REAPERAPI_IMPLEMENT
#include "reaper_api.h"

using namespace aafugo;

// REAPER loads the extension (rec != null) or unloads it (rec == null). Loading registers the actions and the menu and
// starts the update check.
extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(REAPER_PLUGIN_HINSTANCE module,
                                                                 reaper_plugin_info_t *rec) {
  // Unload: take our hooks out again.
  if (!rec) {
    logShutdown();  // a normal quit: no crash to report next time
    unregisterActions();
    unregisterMenu();
    return 0;
  }

  // Load: check that this REAPER speaks our SDK version and fetch the API functions.
  if (rec->caller_version != REAPER_PLUGIN_VERSION || !rec->GetFunc) return 0;
  if (REAPERAPI_LoadAPI(rec->GetFunc) != 0) return 0;

  // The log lives in REAPER's resource folder, in "AAFUGO" (see log.h). The folder keeps its old
  // capital name, so the log of an older version is found and continued.
  logInit((std::filesystem::u8path(GetResourcePath()) / "AAFUGO").u8string());

  // What the windows and the update need from REAPER: the module to open windows with, and its settings to keep the
  // look and the download folder chosen once.
  ui::setWindowModule(module);
  setThemeSaver([](const char *name) { setSetting("look", name); });
  setUpdateFolder(setting("updateDir"));
  setUpdateFolderSaver([](const std::string &dir) { setSetting("updateDir", dir); });

  registerActions();
  registerMenu();
  updateCheckStart();  // once per REAPER session, in the background
  return 1;
}
