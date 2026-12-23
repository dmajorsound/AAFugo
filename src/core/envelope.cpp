// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Envelopes (see envelope.h).
//
// Points are found with a binary search (2026-12-23, performance): written automation has thousands of points per
// track, and looking through all of them for every point of every clip made the work grow with the square of their
// number.

#include "envelope.h"

#include <algorithm>
#include <cmath>

namespace aafugo {

namespace {

bool earlier(const EnvPoint &a, const EnvPoint &b) {
  return a.time < b.time;
}

// The value between a point and the next one.
double between(const EnvPoint &a, const EnvPoint &b, double time) {
  if (a.shape == 1 || b.time <= a.time) return a.value;
  return a.value + (b.value - a.value) * (time - a.time) / (b.time - a.time);
}

// Like valueAt, but at a step it is still the old value.
double valueBefore(const Envelope &env, double time) {
  auto next = std::lower_bound(env.begin(), env.end(), EnvPoint{time, 0, 0}, earlier);
  if (next == env.begin()) return env.front().value;
  if (next == env.end()) return env.back().value;
  return between(*(next - 1), *next, time);
}

// Adds a point to a curve. Two points at the same place leave one, the later one wins.
void addPoint(Curve *c, double at, double value, double tolerance) {
  if (!c->empty() && std::fabs(c->back().first - at) < tolerance)
    c->back() = {at, value};
  else
    c->push_back({at, value});
}

// How long before a step its old value is written, in seconds.
const double kStep = 1e-6;

}  // namespace

bool isFlat(const Envelope &env, double *value) {
  if (env.empty()) return false;
  for (auto &p : env)
    if (std::fabs(p.value - env[0].value) > 1e-9) return false;
  *value = env[0].value;
  return true;
}

double valueAt(const Envelope &env, double time) {
  if (time <= env.front().time) return env.front().value;
  auto next = std::upper_bound(env.begin(), env.end(), EnvPoint{time, 0, 0}, earlier);
  if (next == env.end()) return env.back().value;
  return between(*(next - 1), *next, time);
}

Curve curveBetween(const Envelope &env, double from, double to, double gain) {
  // An envelope below zero makes no sense for a level; it counts as silence.
  auto level = [&](double t) { return std::max(0.0, valueAt(env, t)) * gain; };
  const double length = to - from;
  Curve c{{0.0, level(from)}};
  auto p = std::upper_bound(env.begin(), env.end(), EnvPoint{from, 0, 0}, earlier);
  for (; p != env.end() && p->time < to; ++p) {
    // a square point holds the old value up to the point, then jumps
    const double before = level(p->time - kStep), after = level(p->time);
    if (std::fabs(before - after) > 1e-9) addPoint(&c, (p->time - kStep - from) / length, before, 1e-9);
    addPoint(&c, (p->time - from) / length, after, 1e-9);
  }
  addPoint(&c, 1.0, level(to), 1e-9);
  return c;
}

Curve curveOf(Envelope env, double total) {
  // A stable sort: two points at the same time are a step, and their order says which way it goes.
  std::stable_sort(env.begin(), env.end(), earlier);
  Curve c{{0.0, valueBefore(env, 0.0)}};
  for (size_t i = 0; i < env.size(); i++) {
    const double t = env[i].time;
    if (t <= 0 || t >= total) continue;
    if (i && env[i - 1].shape == 1) addPoint(&c, (t - kStep) / total, env[i - 1].value, 1e-12);
    addPoint(&c, t / total, env[i].value, 1e-12);
  }
  addPoint(&c, 1.0, valueBefore(env, total), 1e-12);
  return c;
}

}  // namespace aafugo
