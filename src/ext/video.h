// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The video of the open project: where it lies, which files it uses, and copying them along.

#pragma once

#include <string>
#include <vector>

namespace aafugo {

// The video's place on the timeline: the first unmuted video item. false: no video in the session.
bool videoRange(double *start, double *end);

// The session's video files: every video item's file, each file once, in timeline order of their
// first item. `firstPos` gets the position of the first one (0 without video).
std::vector<std::string> videoFiles(double *firstPos = nullptr);

// The video line: the file's name and size, or how many files there are. Empty without video.
std::string videoInfoText();

}  // namespace aafugo
