// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The Pre-Flight list: everything the mixer should know before the session leaves REAPER
// (offline media, muted items, takes, items to render, names, sample rates ...).
#pragma once

#include <vector>

#include "session.h"

namespace aafugo {

// Checks a session. Each finding has a level (problem, warning, note, ok), a title and a detail line.
std::vector<Finding> preFlight(const Session &s);

}  // namespace aafugo
