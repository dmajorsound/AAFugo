// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Volume and pan envelopes: their value at a time, and their points for an AAF.
#pragma once

#include <utility>
#include <vector>

namespace aafugo {

struct EnvPoint {
  double time = 0, value = 0;
  int shape = 0;  // 0 linear, 1 square, others: curves (treated as linear)
};

// The points of an envelope, in the order of their times (that is how REAPER saves them).
typedef std::vector<EnvPoint> Envelope;

// An automation curve inside a clip or a track: the fraction of its length (0..1) and the value there.
typedef std::vector<std::pair<double, double>> Curve;

// True when the envelope has points and never moves; *value gets its value.
bool isFlat(const Envelope &env, double *value);

// The value at a time: straight lines, square points as steps. At a step it is the new value.
// The envelope must have points.
double valueAt(const Envelope &env, double time);

// The part of an envelope between two times, every value multiplied by `gain`: a point at the start, one at the end and
// all envelope points in between.
Curve curveBetween(const Envelope &env, double from, double to, double gain);

// A whole envelope from project time 0 to `total`, square points as steps.
Curve curveOf(Envelope env, double total);

}  // namespace aafugo
