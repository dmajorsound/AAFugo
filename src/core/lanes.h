// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// How a track's clips are laid out for a sequence that plays one clip at a time (AAF).
#pragma once

#include <vector>

#include "session.h"

namespace aafugo {

// The playing clips of one sequence, in timeline order.
typedef std::vector<const Clip *> Lane;

// Split a track's playing clips into lanes one sequence can hold: crossfades stay in the lane,
// stacked clips go to the next lane, clips shorter than one sample are left out.
std::vector<Lane> lanes(const Track &t, int sampleRate);

// How one clip sits in an AAF sequence, in samples. In AAF a fade or crossfade is a transition
// that lies over the clip, and two transitions must never lie over each other: the fade-in or
// crossfade at the start of a clip plus the fade-out or crossfade at its end must fit into the
// clip. REAPER allows them to overlap (a short item with a crossfade and a long fade-out), Pro
// Tools then rejects the dissolve ("improperly constructed audio dissolve") and makes a cut.
// Added 2026-12-13 for Bernd's SpottingDemo import (PR #5, released in 0.2.5).
struct LaneEdit {
  long long pos = 0, len = 0;  // where the clip starts on the timeline and how long it is
  long long head = 0;          // samples cut off the clip's start (added to its offset in the file)
  long long xfadeIn = 0;       // crossfade with the clip before (0 = none)
  long long fadeIn = 0;        // fade-in when there is no crossfade at the start
  long long fadeOut = 0;       // fade-out when there is no crossfade at the end
  bool fadeShortened = false;  // a fade was made shorter so that it fits next to the others
};

// Plans a lane for one AAF sequence: positions, crossfades and fades in samples, with the fades
// shortened where they would overlap a crossfade or each other. Crossfades keep their length,
// because they hold the clips in place.
std::vector<LaneEdit> planLane(const Lane &clips, int sampleRate);

}  // namespace aafugo
