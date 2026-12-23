// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The destinations of an export, with everything the windows, the menu and the settings call them.
//
// Why one table (2026-12-23, code cleanup asked for by Bernd): the names of a destination were spread over four files,
// each with its own list, so a new destination had to be added in each of them in the right order.

#pragma once

namespace aafugo {

// What the export is for. The numbers are the order of the lists kept per target.
// kTargetNuendo is the general AAF ("Others": Nuendo, Cubase, Logic and more). DaVinci Resolve gets an AAF of its own,
// with the track level written into the clips, because Fairlight ignores track levels in an AAF.
enum ExportTarget { kTargetProTools = 0, kTargetNuendo = 1, kTargetDawProject = 2, kTargetResolve = 3 };
const int kTargetCount = 4;

struct Destination {
  ExportTarget target;
  const char *flight;      // the flight number on the board and the boarding pass: "AFG 031"
  const char *board;       // the name on the departures board
  const char *format;      // the format on the board
  const char *tip;         // what the export carries, shown while the mouse is over the flight
  const char *longName;    // the name in the terminal's last line
  const char *code;        // the three-letter code on the boarding pass
  const char *passName;    // the name on the boarding pass
  const char *hint;        // what the export window says next to the format
  const char *fileEnding;  // the end of the default file name: "<project>_ProTools"
  const char *nameKey;     // where the project keeps the file name; must never change, so old projects keep theirs
};

// All destinations, in the order of the departures board.
extern const Destination kDestinations[kTargetCount];

// The entry of one destination.
const Destination &destination(ExportTarget target);

}  // namespace aafugo
