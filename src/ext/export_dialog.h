// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export window: where the export goes, what it is called, embedded or linked audio,
// whether the session's video is copied along, and the guide mix. It knows nothing about
// REAPER; the caller fills in the defaults and keeps the choices for next time.

#pragma once

#include <string>

// swell.h (and windows.h) would otherwise define min and max as macros, which breaks the
// standard library's own min and max.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include "swell.h"
#endif

namespace aafugo {

struct ExportChoice {
  // Filled in by the caller, shown in the window.
  std::string formatLabel;  // e.g. "AAF for Pro Tools"
  std::string extension;    // ".aaf" or ".dawproject"
  bool isAaf = true;        // linked media and the guide mix exist for AAF only
  bool hasVideo = false;    // the session has a video item
  std::string videoInfo;    // its file name and size, shown under the video choice

  // The choices: filled in with the defaults (or the last choices), changed by the user.
  std::string folder;  // the export folder
  std::string name;    // the file name without extension
  bool linked = false;
  bool copyVideo = false;
  bool guide = true;
};

// Shows the export window over `parent`. `module` is the extension's own module, which holds
// the window layout on Windows (unused on Mac and Linux). Returns true when the user clicks
// Export; the choices in `c` are then checked (a folder and a valid file name are set).
bool runExportDialog(HINSTANCE module, HWND parent, ExportChoice &c);

}  // namespace aafugo
