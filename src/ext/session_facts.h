// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What the windows say about a session: its rates, its length, its tracks and what stays out. It knows nothing about
// REAPER, so the test pictures use it as well.

#pragma once

#include <string>
#include <vector>

#include "../core/session.h"
#include "export_dialog.h"

namespace aafugo {

// "3 tracks", "1 track": a number with its word.
std::string counted(size_t n, const char *word);

// A file size the way people say it: "830 MB", "1.4 GB".
std::string sizeText(unsigned long long bytes);

// A length as people read it: "4:03", or "1:12:30" from an hour on.
std::string lengthText(double seconds);

// The session's sample rate and frame rate: "48 kHz · 30 fps".
std::string seatText(const Session &s);

// The line on the right of every window's top bar: "SpottingDemo.RPP · 48 kHz · 30 fps · 00:00:00:00".
std::string sessionLine(const std::string &projectFile, const Session &s);

// A short line about the non-audio items, which stay in REAPER: "1 video item and 2 empty items
// stay in REAPER." Empty when there are none.
std::string nonAudioLine(const Session &s);

// The session's tracks for the list in the export window, all of them switched on.
std::vector<ExportTrack> exportTracks(const Session &s);

// The number of audio items, and of those that REAPER has to render before they travel.
int itemCount(const Session &s);
int renderItemCount(const Session &s);

}  // namespace aafugo
