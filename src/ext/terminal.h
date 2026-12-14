// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The terminal: the first AAFUGO window of an export. A departures board lists where the session can fly (Pro
// Tools, Nuendo / Cubase as AAF, or a DAWproject), with the session's start timecode as the gate. Under it are the
// session's facts and the Pre-Flight notes, the announcements of this terminal. "Check in" goes on to the export
// window with the destination picked on the board.
//
// Like the export window, it knows nothing about REAPER: the caller fills in the facts.

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "export_dialog.h"

namespace aafugo {

// One Pre-Flight note: its level ("problem", "warning", "note" or "ok"), what it is and where.
struct TerminalNote {
  std::string level, title, detail;
};

struct TerminalInfo {
  // Filled in by the caller, shown in the window.
  std::string sessionLine;  // "SpottingDemo.RPP · 48 kHz · 30 fps · 00:00:00:00", on the right of the top bar
  std::string passenger;    // the project's name
  std::string gate;         // the start timecode
  std::string seat;         // "48 kHz · 30 fps"
  std::string luggage;      // "22 tracks · 89 items"
  std::string length;       // "4:03"
  std::string carryOn;      // the video, or "No video"
  std::vector<TerminalNote> notes;

  // The destination: the one the menu action asked for, changed on the board.
  int target = kTargetProTools;

  // Called when the user picks another look ("system", "dark" or "light").
  std::function<void(const char *look)> saveLook;
};

// The flight number of a destination on the board ("AFG 031" for Pro Tools), also printed on the boarding pass.
const char *flightNumber(int target);

// Shows the terminal over `parent` and waits until it is closed. Returns true when the user checks in; `t.target` is
// then the destination picked.
bool runTerminal(HWND parent, TerminalInfo &t);

#ifdef AAFUGO_DIALOG_TEST
// Test builds only: paints the terminal into any HDC for a picture without REAPER (see exportDialogPaintTest).
void terminalPaintTest(TerminalInfo &t, HDC dc, const char *state, void (*clear)());
#endif

}  // namespace aafugo
