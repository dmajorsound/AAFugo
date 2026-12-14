// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export window: what the session is exported for (Pro Tools or Nuendo / Cubase, as AAF or DAWproject), which
// tracks go along, embedded or linked audio, what happens to items with take FX, pitch or playrate, the guide mix,
// the video copy, and where the export goes under which name. It is drawn by hand in the OLAAF look (Mulish and Red
// Hat Mono, rounded boxes, the blue #4C93DC) in three looks: System, Dark and Light.
//
// The window knows nothing about REAPER: the caller fills in the session's facts and the defaults, and keeps the
// choices for next time.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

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

// What the export is for. The numbers are kept in REAPER's settings, so they must not change.
// kTargetNuendo is the general AAF ("Others": Nuendo, Cubase, Logic and more). DaVinci Resolve gets an AAF of its own,
// with the track level written into the clips, because Fairlight ignores track levels in an AAF.
enum ExportTarget { kTargetProTools = 0, kTargetNuendo = 1, kTargetDawProject = 2, kTargetResolve = 3 };
const int kTargetCount = 4;

// One line of the track list.
struct ExportTrack {
  std::string name;
  uint32_t color = 0;     // 0xRRGGBB; 0 = the track has no color of its own
  int items = 0;          // its audio items
  int depth = 0;          // how deep it sits in folders (0 = top level)
  bool isFolder = false;  // a folder track (its children follow it in the list)
  bool include = true;    // the user's choice: export this track
};

struct ExportChoice {
  // Filled in by the caller, shown in the window.
  std::string sessionLine;          // "SpottingDemo.RPP · 48 kHz · 30 fps · 00:00:00:00"
  std::string nonAudioLine;         // "1 video item stays in REAPER." or empty
  bool hasVideo = false;            // the session has a video item
  std::string videoInfo;            // its file name and size, shown under the video choice
  int renderItems = 0;              // items with take FX, pitch, playrate or stretch markers
  std::string folderLevels;         // folders whose level is not 0 dB: "DX Stem -24 dB" (see folderLevelsText)
  std::string names[kTargetCount];  // the file name for each target (the last one used, else the default)

  // The choices: filled in with the defaults (or the last choices), changed by the user.
  int target = kTargetProTools;
  std::vector<ExportTrack> tracks;
  std::string folder;  // the export folder
  std::string name;    // the file name without extension (set from names[target] when the window closes)
  bool linked = false;
  bool render = true;  // render the items with take FX, pitch or playrate first
  bool copyVideo = false;
  bool guide = true;
  bool foldFolders = false;  // AAF: folder levels are added into the tracks below them

  // Called when the user picks another look with a click on the AAFUGO mark ("system", "dark" or "light").
  std::function<void(const char *look)> saveLook;

  // The derived facts of the chosen target.
  bool isAaf() const { return target != kTargetDawProject; }
  const char *extension() const { return isAaf() ? ".aaf" : ".dawproject"; }
};

// Shows the export window over `parent` and waits until it is closed. Returns true when the user clicks Export; the
// choices in `c` are then checked (a folder, a valid file name and at least one track are set).
bool runExportDialog(HWND parent, ExportChoice &c);

// Stores the extension's module handle, which Windows needs to create the window; called once when the extension
// loads.
void exportDialogSetInstance(HINSTANCE module);

#ifdef AAFUGO_DIALOG_TEST
// Test builds only (tests/render_export_window.cpp): paints the window into any HDC (at its design size), for
// checking the layout without REAPER. `state` picks extras: "menu" opens the look menu, "update" shows a newer
// version in the footer, "hover:<id>" puts the mouse over a control. `clear` empties the picture: the window is
// painted once to learn where everything is, then again with the mouse over the control.
void exportDialogPaintTest(ExportChoice &c, HDC dc, const char *state, void (*clear)());
#endif

}  // namespace aafugo
