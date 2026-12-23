// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// AAFugo's actions (see actions.h).

#include "actions.h"

#include <cstring>

#include "export_flow.h"
#include "reaper_api.h"
#include "sort_items.h"
#include "system.h"
#include "ui_kit.h"
#include "update.h"

namespace aafugo {
namespace {

const char *const kManualUrl = "https://dmajorsound.com/software/aafugo/manual.html";

// The steps of an update that only make sense when the installer is there.
void installDownloaded() {
  const Download d = updateDownload();
  if (d.state == DownloadState::kDone) openInstaller(d.path);
}
void revealDownloaded() {
  const Download d = updateDownload();
  if (d.state == DownloadState::kDone) revealInFileBrowser(d.path);
}

// The folder can't change while a download runs into it.
void changeUpdateFolder() {
  if (updateDownload().state != DownloadState::kRunning) ui::chooseUpdateFolder(GetMainHwnd());
}

struct Action {
  const char *id;     // what REAPER stores for shortcuts and toolbars, so it must never change
  const char *title;  // the name in the action list: "AAFugo: " and the text in the menu
  void (*run)();
};
const char *const kPrefix = "AAFugo: ";

// All actions, in the order of Command.
// Why a table (2026-12-23, code cleanup asked for by Bernd): each action had its own variable, its own registration and
// its own branch in the function REAPER calls, so a new one had to be added in four places.
const Action kActions[kCommandCount] = {
    {"DMAJORSOUND_AAFUGO_EXPORT_PROTOOLS", "AAFugo: Export AAF for Pro Tools...",
     [] { exportSession(kTargetProTools); }},
    // DaVinci Resolve got its own action when it got its own AAF (2026-12-14, commit 221c715, PR #8).
    {"DMAJORSOUND_AAFUGO_EXPORT_RESOLVE", "AAFugo: Export AAF for DaVinci Resolve...",
     [] { exportSession(kTargetResolve); }},
    // The 0.1 id stays (it keeps shortcuts): it is now the general AAF for Nuendo, Cubase, Logic and others
    // (renamed "Others" by Bernd on 2026-12-14, commits a7d878f and 60e928e; it was "Export AAF for Nuendo / Cubase").
    {"DMAJORSOUND_AAFUGO_EXPORT", "AAFugo: Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)...",
     [] { exportSession(kTargetNuendo); }},
    {"DMAJORSOUND_AAFUGO_EXPORT_DAWPROJECT", "AAFugo: Export DAWproject...", [] { exportSession(kTargetDawProject); }},
    {"DMAJORSOUND_AAFUGO_SORT", "AAFugo: Sort non-audio items onto their own tracks", sortNonAudioItems},
    {"DMAJORSOUND_AAFUGO_MANUAL", "AAFugo: Read manual", [] { openWithSystem(kManualUrl); }},
    // The update choices are actions too, so they work from the menu (no shortcuts expected). They came with one entry
    // at the end of the AAFugo menu, taken over from OLAAF 0.8.7 in 0.2.0 (2026-11-28, commit b57c9d1) while AAFugo
    // had no window of its own. Since 0.3 (2026-12-13, commit 0bb2d61) the footer of every AAFugo window shows the
    // update note as well; the menu entry was kept.
    {"DMAJORSOUND_AAFUGO_UPDATE", "AAFugo: Update (download and install)",
     [] {
       if (!newRelease().version.empty()) updateNext();
     }},
    {"DMAJORSOUND_AAFUGO_UPDATE_ONLY", "AAFugo: Update (download only)", [] { updateDownloadStart(false); }},
    {"DMAJORSOUND_AAFUGO_UPDATE_INSTALL", "AAFugo: Update (install downloaded)", installDownloaded},
    {"DMAJORSOUND_AAFUGO_UPDATE_REVEAL", "AAFugo: Update (show downloaded installer)", revealDownloaded},
    {"DMAJORSOUND_AAFUGO_UPDATE_FOLDER", "AAFugo: Update (choose download folder)", changeUpdateFolder},
    {"DMAJORSOUND_AAFUGO_UPDATE_NEWS", "AAFugo: Update (what's new)", openReleasePage},
};

int g_ids[kCommandCount];  // the numbers REAPER gave them

// REAPER calls this for every action that runs (menu, shortcut, action list).
// We answer true for our own numbers and false for everything else, so REAPER passes those on.
bool onAction(KbdSectionInfo *, int command, int, int, int, HWND) {
  if (!command) return false;  // 0 is what an action that could not be registered has
  for (int i = 0; i < kCommandCount; i++)
    if (command == g_ids[i]) {
      kActions[i].run();
      return true;
    }
  return false;
}

}  // namespace

void registerActions() {
  static custom_action_register_t entries[kCommandCount];  // REAPER keeps the pointers
  for (int i = 0; i < kCommandCount; i++) {
    entries[i] = {0, kActions[i].id, kActions[i].title, nullptr};
    g_ids[i] = plugin_register("custom_action", &entries[i]);
  }
  plugin_register("hookcommand2", (void *)onAction);
}

void unregisterActions() {
  plugin_register("-hookcommand2", (void *)onAction);
}

int commandId(Command command) {
  return g_ids[command];
}

const char *commandText(Command command) {
  return kActions[command].title + strlen(kPrefix);
}

}  // namespace aafugo
