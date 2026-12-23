// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// AAFugo's actions: what REAPER lists in its action list and AAFugo shows in its menu.

#pragma once

namespace aafugo {

enum Command {
  kExportProTools,
  kExportResolve,
  kExportOthers,
  kExportDawProject,
  kSortItems,
  kReadManual,
  kUpdateNext,
  kUpdateDownloadOnly,
  kUpdateInstall,
  kUpdateReveal,
  kUpdateFolder,
  kUpdateNews,
  kCommandCount
};

// Registers the actions with REAPER, and takes them out again.
void registerActions();
void unregisterActions();

// The number REAPER gave a command (0: it could not be registered), and its text for the menu.
int commandId(Command command);
const char *commandText(Command command);

}  // namespace aafugo
