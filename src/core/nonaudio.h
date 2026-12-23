// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Sorts the items that are not audio out of a project text. Only the test tool aafugo-cli uses this; in REAPER the
// extension moves the items in the open project itself (see src/ext/sort_items.cpp).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace aafugo {

// Sort non-audio items onto their own "NON-AUDIO - ..." tracks at the end of the project text.
// Returns the new text; `moved` gets "KIND count" pairs.
std::string sortNonAudio(const std::string &rppText, std::vector<std::pair<std::string, int>> *moved);

}  // namespace aafugo
