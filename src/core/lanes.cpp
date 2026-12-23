// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Lanes and their plan (see lanes.h).

#include "lanes.h"

#include <algorithm>
#include <cmath>

namespace aafugo {

// Splits a track's playing clips into lanes that one AAF/DAWproject sequence can hold:
// overlapping clips that crossfade stay in the same lane, clips stacked on top of each other
// go to the next lane, clips shorter than one sample are left out.
// Why (2026-11-28, 0.2.0 / commit b57c9d1): one AAF sequence plays one clip at a time, but REAPER lets items lie on
// top of each other without a crossfade. The stacked one goes to a track of its own ("Name 2"), and the Pre-Flight
// names the tracks this affects.
std::vector<Lane> lanes(const Track &t, int sr) {
  std::vector<Lane> out;
  for (auto &c : t.clips) {
    if (!c.plays()) continue;
    if (std::llround(c.length * sr) < 1) continue;
    // The first lane with room takes the clip; when none has room, it opens a new one.
    auto fits = [&](const Lane &lane) {
      const Clip *last = lane.back();
      if (c.position >= last->end() - 1e-9) return true;
      bool crossfades = c.end() > last->end() && (last->fadeOut > 0 || c.fadeIn > 0);
      return crossfades && (lane.size() < 2 || c.position >= lane[lane.size() - 2]->end());
    };
    auto lane = std::find_if(out.begin(), out.end(), fits);
    if (lane != out.end())
      lane->push_back(&c);
    else
      out.push_back({&c});
  }
  return out;
}

// Plans one lane for an AAF sequence (see LaneEdit in lanes.h). Three steps: place the clips
// and find the crossfades, make sure two crossfades never cover more than their clip, then fit
// the fades into what is left of each clip.
// Why (2026-12-13, bug reported by Bernd, PR #5, released in 0.2.5): Pro Tools said "fx A 1 - no rendering for
// transition effect: improperly constructed audio dissolve; substituting a cut" on the SpottingDemo session. The
// item at 00:00:03:04 is 5,728 samples long, starts with a 1,765-sample crossfade and fades out over its whole length.
// REAPER allows that, but in an AAF every fade is a transition of its own, and two must never overlap. The fade-out
// now becomes 3,963 samples. (The "01:26:26:07" in Pro Tools' note is sample 155,587 printed as frames, not a
// timecode error of the AAF.)
// Decision: the crossfades keep their length and the plain fades give way, because the crossfades hold the clips in
// place; shortening a crossfade would move where the next clip is heard. Before this, the fades were worked out
// inline in the AAF writer; they moved here so that the writer and the Pre-Flight note use the same plan.
std::vector<LaneEdit> planLane(const Lane &clips, int sr) {
  std::vector<LaneEdit> e(clips.size());

  // Step 1: positions and lengths in samples. A clip that starts before the previous one ends
  // crossfades with it over the overlap.
  long long cur = 0;
  for (size_t k = 0; k < clips.size(); k++) {
    e[k].pos = std::llround(clips[k]->position * sr);
    e[k].len = std::llround(clips[k]->length * sr);
    long long ov = k ? cur - e[k].pos : 0;
    if (ov > 0) e[k].xfadeIn = std::min(std::min(ov, e[k].len), e[k - 1].len);
    cur = e[k].pos + e[k].len;
  }

  // Step 2: the crossfades at both ends of a clip must fit into it. lanes() already makes sure
  // of that in seconds; rounding to samples can still add one sample. Then the later crossfade
  // is made shorter, and the next clip starts that much later inside its file, so that its sound
  // stays exactly where it was.
  for (size_t k = 0; k + 1 < clips.size(); k++) {
    long long over = e[k].xfadeIn + e[k + 1].xfadeIn - e[k].len;
    if (over > 0 && e[k + 1].xfadeIn > 0) {
      long long d = std::min(over, e[k + 1].xfadeIn);
      e[k + 1].xfadeIn -= d;
      e[k + 1].pos += d;
      e[k + 1].len -= d;
      e[k + 1].head += d;
    }
  }

  // Step 3: the fades. A clip has a fade-in only where it does not crossfade at its start, and
  // a fade-out only where it does not crossfade at its end. If they do not fit next to the
  // crossfade, or next to each other, they are made shorter: next to a crossfade the fade gets
  // the rest of the clip, two fades share the clip in the ratio of their lengths.
  for (size_t k = 0; k < clips.size(); k++) {
    long long len = e[k].len;
    long long xOut = k + 1 < clips.size() ? e[k + 1].xfadeIn : 0;
    long long fi = e[k].xfadeIn ? 0 : std::min(std::llround(clips[k]->fadeIn * sr), len);
    long long fo = xOut ? 0 : std::min(std::llround(clips[k]->fadeOut * sr), len);
    fi = std::max(0LL, fi);
    fo = std::max(0LL, fo);
    long long room = std::max(0LL, len - e[k].xfadeIn - xOut);
    if (fi + fo > room) {
      if (fi > 0 && fo > 0) {
        long long nfi = std::llround(double(fi) * double(room) / double(fi + fo));
        fo = room - nfi;
        fi = nfi;
      } else {
        fi = std::min(fi, room);
        fo = std::min(fo, room);
      }
      e[k].fadeShortened = true;
    }
    e[k].fadeIn = fi;
    e[k].fadeOut = fo;
  }
  return e;
}

}  // namespace aafugo
