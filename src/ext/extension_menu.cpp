// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Extensions > dmajorsound > AAFugo > ... (see extension_menu.h). The "dmajorsound" submenu is shared with OLAAF and
// the other dmajorsound extensions: each finds it by its exact name and only creates it when it's missing. (Since
// 0.2.1, 2026-12-09, commit c7b6aed; the same rule as OLAAF's findOrAddSubmenu.)

#include "extension_menu.h"

#include <cstring>
#include <string>

#include "../core/files.h"
#include "actions.h"
#include "menu.h"
#include "reaper_api.h"
#include "system.h"
#include "update.h"

namespace aafugo {
namespace {

const std::string kDot = "\xe2\x97\x8f";    // "●"
const std::string kDots = " \xe2\x80\xa6";  // " …"

HMENU g_dmajorsound = nullptr, g_aafugo = nullptr;  // the shared menu and AAFugo's own in it
HMENU g_update = nullptr;                           // the update entry's submenu, rebuilt each time the menu opens

void addCommand(HMENU menu, Command command) {
  if (commandId(command)) addMenuItem(menu, commandId(command), commandText(command));
}

void buildMenu(HMENU extensions) {
  g_dmajorsound = findOrAddSubmenu(extensions, "dmajorsound");
  g_aafugo = findOrAddSubmenu(g_dmajorsound, "AAFugo");
  for (Command c : {kExportProTools, kExportResolve, kExportOthers, kExportDawProject}) addCommand(g_aafugo, c);
  addMenuSeparator(g_aafugo);
  addCommand(g_aafugo, kSortItems);
  addMenuSeparator(g_aafugo);
  addCommand(g_aafugo, kReadManual);
  g_update = nullptr;  // a new menu: nothing of ours in it yet
}

// The update entry's text, like the footer note: "● 0.3 is out", "Downloading 0.3 … 42%", "● 0.3 downloaded" or
// "● Download failed".
std::string updateLabel(const NewRelease &release, const Download &d) {
  switch (d.state) {
    case DownloadState::kRunning:
      return "Downloading " + release.version + kDots +
             (d.progress >= 0 ? " " + std::to_string((int)(d.progress * 100)) + "%" : "");
    case DownloadState::kDone:
      return kDot + " " + release.version + " downloaded";
    case DownloadState::kFailed:
      return kDot + " Download failed";
    case DownloadState::kNotStarted:
      break;
  }
  return kDot + " " + release.version + " is out";
}

// Fills the update entry's submenu with what makes sense in this state. Without an installer for this system on the
// release, the only way is the release page.
void fillUpdateMenu(HMENU menu, const NewRelease &release, const Download &d) {
  const bool direct = !release.installer.empty();
  auto add = [&](Command command, const std::string &text) { addMenuItem(menu, commandId(command), text); };
  auto addGrey = [&](const std::string &text) { addMenuItem(menu, 0, text, false); };
  switch (d.state) {
    case DownloadState::kDone:
      add(kUpdateInstall, "Install now");
      add(kUpdateReveal, "Show in " AAFUGO_FILE_BROWSER);
      addGrey("Quit REAPER before you click Install");
      break;
    case DownloadState::kRunning:
      addGrey(updateLabel(release, d));
      break;
    case DownloadState::kFailed:
      add(kUpdateNext, "Try again");
      if (!d.error.empty()) addGrey("(" + d.error + ")");
      break;
    case DownloadState::kNotStarted:
      if (direct) add(kUpdateNext, "Download and install");
      break;
  }
  if (d.state == DownloadState::kFailed || d.state == DownloadState::kNotStarted) {
    if (direct)
      add(kUpdateDownloadOnly, "Download only (install later)");
    else
      add(kUpdateNext, "Get it from the release page");
  }
  addMenuSeparator(menu);
  if (d.state != DownloadState::kRunning) {
    const std::string dir = updateFolder(), name = baseName(dir);
    add(kUpdateFolder, "Download to: " + (name.empty() ? dir : name) + kDots);
  }
  add(kUpdateNews, "What's new (release page)");
}

// Brings the update entry, the last item of the AAFugo menu, up to date. Without a newer version there is no entry at
// all.
void refreshUpdateEntry() {
  // Find our old entry by its submenu (other extensions may have added items around it).
  const int old = findSubmenu(g_aafugo, g_update);
  if (old >= 0) DeleteMenu(g_aafugo, old, MF_BYPOSITION);  // destroys the submenu too
  g_update = nullptr;
  const NewRelease release = newRelease();
  if (release.version.empty()) return;

  const Download d = updateDownload();
  g_update = CreatePopupMenu();
  fillUpdateMenu(g_update, release, d);
  addSubmenu(g_aafugo, updateLabel(release, d), g_update);

  // A dot on "AAFugo" while a new version is out ("dmajorsound" keeps its exact name: the other
  // dmajorsound extensions find the shared submenu by it). Rejected: the dot on "dmajorsound" itself, because
  // a changed name there would make OLAAF and the others create a second "dmajorsound" menu.
  const int own = findSubmenu(g_dmajorsound, g_aafugo);
  if (own >= 0) setMenuText(g_dmajorsound, own, "AAFugo  " + kDot);
}

// REAPER calls this when it builds the Extensions menu (flag 0) and each time before it opens
// (flag 1). On 0 the AAFugo submenu is built, on 1 the update entry is brought up to date.
void menuHook(const char *menuId, void *menu, int flag) {
  if (!menu || strcmp(menuId, "Main extensions") != 0) return;
  if (flag == 0) buildMenu((HMENU)menu);
  if (g_aafugo) refreshUpdateEntry();
}

}  // namespace

void registerMenu() {
  AddExtensionsMainMenu();
  plugin_register("hookcustommenu", (void *)menuHook);
}

void unregisterMenu() {
  plugin_register("-hookcustommenu", (void *)menuHook);
}

}  // namespace aafugo
