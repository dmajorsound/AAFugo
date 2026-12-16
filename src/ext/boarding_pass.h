// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The boarding pass: the last AAFugo window of an export. It shows what went out, the way a boarding pass names a
// flight: from REAPER to the destination, the file name as the passenger, the start timecode as the gate, sample
// rate and frame rate as the seat, embedded or linked audio as the class. Under it are the numbers of what is on
// board (tracks, clips, fades, ...), the notes about the export, and on the stub the files written (the baggage).
//
// The stamp says the export was written. AAFugo does not read the file back yet, so it does not claim more.
// The boarding pass is Bernd's request (2026-12-14, commit ebc8734): it replaced the "Cheers" message box of 0.2.

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "export_dialog.h"

namespace aafugo {

// A file the export wrote: its name and what it is ("AAF", "Guide mix", "214 BWF · 3.8 GB").
struct PassFile {
  std::string name, what;
};

struct BoardingInfo {
  int target = kTargetProTools;
  std::string sessionLine;  // on the right of the top bar
  std::string passenger;    // the file name, with extension
  std::string gate;         // the start timecode
  std::string seat;         // "48 kHz · 30 fps"
  std::string travelClass;  // "Embedded", "Linked BWF" or "DAWproject"
  std::string flight;       // "AFG 031"
  std::string folder;       // the export folder, opened by "Show in Finder"

  // What is on board: a number and its name ("tracks", "clips", ...), at most five.
  std::vector<std::pair<int, std::string>> onBoard;

  // The files written, and the notes about the export (one line each).
  std::vector<PassFile> baggage;
  std::vector<std::string> notes;

  // Called when the user picks another look ("system", "dark" or "light").
  std::function<void(const char *look)> saveLook;
};

// Shows the boarding pass over `parent` and waits until it is closed.
void runBoardingPass(HWND parent, BoardingInfo &b);

#ifdef AAFUGO_DIALOG_TEST
// Test builds only: paints the boarding pass into any HDC for a picture without REAPER (see exportDialogPaintTest).
void boardingPassPaintTest(BoardingInfo &b, HDC dc, const char *state, void (*clear)());
#endif

}  // namespace aafugo
