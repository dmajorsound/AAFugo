// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Hands things to the system: files, folders, web pages and mails open in the program the user has for them. No shell
// is ever involved, so a path or an address stays one argument, whatever characters it holds.
//
// Why a file of its own (2026-12-23, code cleanup asked for by Bernd): the menu, the update note, the log and the
// windows each had their own copy of this code, five in all.

#pragma once

#include <string>

namespace aafugo {

// Opens a file, a folder, a web page or a mailto: link in the program the system uses for it.
void openWithSystem(const std::string &target);

// Shows a file in the Finder (macOS), the Explorer (Windows) or the file manager (Linux), selected where the system
// can do that.
void revealInFileBrowser(const std::string &path);

// What the system's file browser is called, for "Show in Finder" and "Show in Explorer".
#ifdef _WIN32
#define AAFUGO_FILE_BROWSER "Explorer"
#else
#define AAFUGO_FILE_BROWSER "Finder"
#endif

}  // namespace aafugo
