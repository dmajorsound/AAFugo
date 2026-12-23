// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The table of the destinations (see targets.h).

#include "targets.h"

namespace aafugo {

// The names on the board: "OTHERS" is Bernd's wording for the general AAF (2026-12-14, commit 60e928e; it was
// "NUENDO / CUBASE" and then "UNIVERSAL"), and DaVinci Resolve got a flight of its own the same day (commit 221c715,
// PR #8), because its AAF carries the track level on the clips.
// The general AAF kept the file ending "_Nuendo-Cubase" when it became "Others" (2026-12-14, PR #8); a new name was
// asked about that day but not decided.
const Destination kDestinations[kTargetCount] = {
    {kTargetProTools, "AFG 031", "PRO TOOLS", "AAF",
     "An AAF for Pro Tools: clip gain, fades, crossfades, volume and pan. Track names up to 31 characters.",
     "Pro Tools (AAF)", "PTX", "Pro Tools", "Clip gain, fades, crossfades, volume and pan. Our reference format.",
     "_ProTools", "name_protools"},
    {kTargetResolve, "AFG 022", "DAVINCI RESOLVE", "AAF",
     "An AAF for DaVinci Resolve (Fairlight): track volume and its automation ride on the clips, because Fairlight "
     "ignores track levels. Pan is set by hand there.",
     "DaVinci Resolve (AAF)", "DVR", "DaVinci Resolve",
     "Track volume and automation go onto the clips. Pan the tracks and Guide.L / .R by hand.", "_Resolve",
     "name_resolve"},
    {kTargetNuendo, "AFG 048", "OTHERS", "AAF",
     "The general AAF for others (Nuendo/Cubase, Audition, Logic etc.): clip gain, fades, crossfades, volume and pan. "
     "Stereo travels as .L / .R.",
     "Others: Nuendo/Cubase, Audition, Logic etc. (AAF)", "OTH", "Others (Nuendo, Audition, Logic)",
     "Clip gain, fades, crossfades, volume and pan.", "_Nuendo-Cubase", "name_nuendo"},
    {kTargetDawProject, "AFG 014", "NUENDO / CUBASE", "DAWPROJECT",
     "A DAWproject for Nuendo and Cubase 14 or later (also Studio One and Bitwig): tracks, plug-ins, automation.",
     "Nuendo / Cubase (DAWproject)", "DAW", "DAWproject",
     "For Nuendo and Cubase 14 or later. Also Studio One and Bitwig.", "_Nuendo-Cubase", "name_dawproject"},
};

const Destination &destination(ExportTarget target) {
  for (const Destination &d : kDestinations)
    if (d.target == target) return d;
  return kDestinations[0];
}

}  // namespace aafugo
