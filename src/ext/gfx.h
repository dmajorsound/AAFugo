// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Drawing for the AAFugo windows, in layout pixels: shapes, text, and texts shortened to fit. A window is designed at
// a fixed size and zoomed to its real size, so the painting code never deals with device pixels.

#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "theme.h"

namespace aafugo {
namespace ui {

// A printf into a std::string.
template <typename... A>
std::string fmt(const char *f, A... a) {
  char b[1024];
  snprintf(b, sizeof b, f, a...);
  return b;
}

// Converts 0xRRGGBB to a Windows COLORREF.
inline COLORREF rgbToRef(uint32_t c) {
  return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

// Short names for the current look's colors (see Theme). They always show the look that is set at the moment.
// Why here (2026-12-23, code cleanup asked for by Bernd): each window had its own list of these names, as macros.
inline const COLORREF &kFace = theme().face, &kPanel = theme().panel, &kSoft = theme().soft, &kLine = theme().line,
                      &kEdge = theme().edge, &kInk = theme().ink, &kMute = theme().mute, &kBlue = theme().blue,
                      &kBlueSoft = theme().blueSoft, &kBlueLine = theme().blueLine, &kRed = theme().red,
                      &kAmber = theme().amber, &kGreen = theme().green, &kOnBlue = theme().onBlue;

// The colors of the AAFugo icon, the same in every look.
const COLORREF kTile = RGB(0x20, 0x21, 0x25), kTileEdge = RGB(0x3A, 0x3B, 0x41), kWhite = RGB(0xFF, 0xFF, 0xFF);

// Drawing in layout pixels: every call zooms by `s` and shifts by the origin, so the painting code never deals with
// device pixels.
struct Gfx {
  HDC dc;
  double s, ox, oy;
  int S(double v) const;
  int X(double v) const;
  int Y(double v) const;
  RECT R(double l, double t, double r, double b) const;

  // Fills a rectangle.
  void fill(double l, double t, double r, double b, COLORREF c) const;

  // A rounded rectangle, filled, and one with a 1 px border (smooth on Windows and Mac, see round.h).
  void rfill(double l, double t, double r, double b, double rad, COLORREF c) const;
  void rbox(double l, double t, double r, double b, double rad, COLORREF line, COLORREF in) const;

  // A filled circle, and a circle line of the given width.
  void disc(double cx, double cy, double r, COLORREF c) const;
  void ring(double cx, double cy, double r, double width, COLORREF c) const;

  // A smooth filled polygon, and a smooth line through points.
  void poly(std::initializer_list<std::pair<double, double>> pts, COLORREF c) const;
  void line(std::initializer_list<std::pair<double, double>> pts, COLORREF c, double width) const;

  // A dashed straight line (dash and gap in layout pixels).
  void dashes(double x1, double y1, double x2, double y2, double dash, double gap, COLORREF c, double width) const;

  // One line of text, vertically centered in the rectangle and shortened with "…" when it does not fit.
  void text(HFONT f, COLORREF c, const std::string &str, double l, double t, double r, double b, int align) const;

  // Returns the width of a text in layout pixels.
  double width(HFONT f, const std::string &str) const;

  // The check mark of a 16 x 16 box at x, y.
  void check(double x, double y, COLORREF c) const;
};

// The paper plane of the departures board and the boarding pass, about 24 x 24 times `zoom`, with its corner at x, y:
// one wing in the light, the other in the shade.
void paperPlane(const Gfx &g, double x, double y, double zoom, COLORREF light, COLORREF shade);

// Splits a text into at most maxLines lines that fit `width`, breaking at spaces; the last line is shortened with
// "…" when the text does not fit.
std::vector<std::string> fitLines(const Gfx &g, HFONT f, const std::string &text, double width, int maxLines);

// Shortens a path in the middle ("/Users/bernd/…/AAFugo export") until it fits `width`.
std::string fitPath(const Gfx &g, HFONT f, const std::string &path, double width);

// Shortens a one-line text with "…" until it fits `width`. At the end by default ("3 plugins on tracks…"), or in the
// middle with `middle`, so the start and the end of a name stay readable ("WalkAstronaut_S…Effekte.RPP").
// Why (2026-12-21, Bernd on 0.3.0): long session names and notes were cut off hard at the edge of their box, so a
// name lost its first letters or its end without a sign that something was missing.
std::string fitText(const Gfx &g, HFONT f, const std::string &text, double width, bool middle = false);

}  // namespace ui
}  // namespace aafugo
