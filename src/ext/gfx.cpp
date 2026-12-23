// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Drawing in layout pixels and texts shortened to fit (see gfx.h).

#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "../core/text.h"
#include "round.h"

namespace aafugo {
namespace ui {

int Gfx::S(double v) const {
  return (int)std::lround(v * s);
}
int Gfx::X(double v) const {
  return (int)std::lround(v * s + ox);
}
int Gfx::Y(double v) const {
  return (int)std::lround(v * s + oy);
}
RECT Gfx::R(double l, double t, double r, double b) const {
  return {(LONG)X(l), (LONG)Y(t), (LONG)X(r), (LONG)Y(b)};
}

// Fills a rectangle.
void Gfx::fill(double l, double t, double r, double b, COLORREF c) const {
  RECT rc = R(l, t, r, b);
  HBRUSH br = CreateSolidBrush(c);
  FillRect(dc, &rc, br);
  DeleteObject(br);
}

// Fills a rounded rectangle.
void Gfx::rfill(double l, double t, double r, double b, double rad, COLORREF c) const {
  uiRoundFill(dc, l * s + ox, t * s + oy, r * s + ox, b * s + oy, rad * s, c);
}

// A rounded rectangle with a border one device pixel wide: the border color first, the inside over it.
void Gfx::rbox(double l, double t, double r, double b, double rad, COLORREF line, COLORREF in) const {
  rfill(l, t, r, b, rad, line);
  double i = 1.0 / s;
  rfill(l + i, t + i, r - i, b - i, std::max(0.0, rad - i), in);
}

// A filled circle.
void Gfx::disc(double cx, double cy, double r, COLORREF c) const {
  rfill(cx - r, cy - r, cx + r, cy + r, r, c);
}

// A circle line of the given width, drawn as a smooth line through 48 points.
void Gfx::ring(double cx, double cy, double r, double width, COLORREF c) const {
  std::vector<double> xy;
  xy.reserve(2 * 49);
  for (int i = 0; i <= 48; i++) {
    double a = i * 3.14159265358979323846 / 24;
    xy.push_back((cx + r * std::cos(a)) * s + ox);
    xy.push_back((cy + r * std::sin(a)) * s + oy);
  }
  uiPolyline(dc, xy.data(), (int)xy.size() / 2, c, width * s);
}

// The points of a shape in device pixels, as x, y pairs.
static std::vector<double> devicePoints(const Gfx &g, std::initializer_list<std::pair<double, double>> pts) {
  std::vector<double> xy;
  xy.reserve(2 * pts.size());
  for (auto &p : pts) {
    xy.push_back(p.first * g.s + g.ox);
    xy.push_back(p.second * g.s + g.oy);
  }
  return xy;
}

// A smooth filled polygon.
void Gfx::poly(std::initializer_list<std::pair<double, double>> pts, COLORREF c) const {
  uiPolyFill(dc, devicePoints(*this, pts).data(), (int)pts.size(), c);
}

// A smooth line through points.
void Gfx::line(std::initializer_list<std::pair<double, double>> pts, COLORREF c, double width) const {
  uiPolyline(dc, devicePoints(*this, pts).data(), (int)pts.size(), c, width * s);
}

// A dashed straight line: short pieces of `dash` with `gap` between them.
void Gfx::dashes(double x1, double y1, double x2, double y2, double dash, double gap, COLORREF c, double width) const {
  double len = std::hypot(x2 - x1, y2 - y1);
  if (len <= 0) return;
  double ux = (x2 - x1) / len, uy = (y2 - y1) / len;
  for (double p = 0; p < len; p += dash + gap) {
    double q = std::min(len, p + dash);
    line({{x1 + ux * p, y1 + uy * p}, {x1 + ux * q, y1 + uy * q}}, c, width);
  }
}

// One line of text, vertically centered in the rectangle and shortened with "…" when it does not fit.
void Gfx::text(HFONT f, COLORREF c, const std::string &str, double l, double t, double r, double b, int align) const {
  HGDIOBJ old = SelectObject(dc, f);
  SetTextColor(dc, c);
  SetBkMode(dc, TRANSPARENT);
  RECT rc = R(l, t, r, b);
  uiDrawText(dc, str.c_str(), &rc, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

// Returns the width of a text in layout pixels.
double Gfx::width(HFONT f, const std::string &str) const {
  HGDIOBJ old = SelectObject(dc, f);
  RECT rc = {0, 0, 4000, 100};
  uiDrawText(dc, str.c_str(), &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dc, old);
  return (rc.right - rc.left) / s;
}

// The check mark of a 16 x 16 box at x, y: two strokes drawn as smooth polygons, so it sits in the middle on every
// system.
void Gfx::check(double x, double y, COLORREF c) const {
  const double cx = x + 8, cy = y + 8, w = 1.05;  // half the stroke width
  auto stroke = [&](double ax, double ay, double bx, double by) {
    double dx = bx - ax, dy = by - ay, l = std::sqrt(dx * dx + dy * dy);
    double nx = -dy / l * w, ny = dx / l * w, ex = dx / l * w * 0.5, ey = dy / l * w * 0.5;
    poly({{cx + ax + nx - ex, cy + ay + ny - ey},
          {cx + bx + nx + ex, cy + by + ny + ey},
          {cx + bx - nx + ex, cy + by - ny + ey},
          {cx + ax - nx - ex, cy + ay - ny - ey}},
         c);
  };
  stroke(-4.0, 0.2, -1.2, 3.0);  // the short stroke
  stroke(-1.2, 3.0, 4.2, -3.4);  // the long one
}

void paperPlane(const Gfx &g, double x, double y, double zoom, COLORREF light, COLORREF shade) {
  auto P = [&](double px, double py) { return std::make_pair(x + px * zoom, y + py * zoom); };
  g.poly({P(22, 3), P(2, 11), P(9, 13.5)}, light);
  g.poly({P(22, 3), P(9, 13.5), P(12, 21)}, shade);
}

static const std::string kDots = "\xe2\x80\xa6";  // the ellipsis, "…"

// The next place after `pos`, and the one before it, where a UTF-8 text can be cut without splitting a character.
static size_t nextCut(const std::string &text, size_t pos) {
  do pos++;
  while (pos < text.size() && continuesCharacter(text[pos]));
  return pos;
}
static size_t previousCut(const std::string &text, size_t pos) {
  do pos--;
  while (pos > 0 && continuesCharacter(text[pos]));
  return pos;
}

// The longest part of `text` that still fits: the last place after `from` where the text can be cut between two
// characters and `fits` says yes. `from` itself when nothing does.
// Why by halving (2026-12-23, performance): measuring text is the slowest part of painting. Taking one character away
// at a time measured a long name up to a hundred times for every repaint; halving needs about seven measurements.
static size_t longestCut(const std::string &text, size_t from, const std::function<bool(size_t cut)> &fits) {
  size_t good = from, end = text.size();
  while (good < end) {
    size_t middle = nextCut(text, good + (end - good - 1) / 2);
    if (fits(middle))
      good = middle;
    else
      end = previousCut(text, middle);
  }
  return good;
}

// Splits a text into lines that fit (see gfx.h).
std::vector<std::string> fitLines(const Gfx &g, HFONT f, const std::string &text, double width, int maxLines) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start < text.size() && (int)lines.size() < maxLines) {
    const bool last = (int)lines.size() + 1 == maxLines;
    size_t end =
        longestCut(text, start, [&](size_t cut) { return g.width(f, text.substr(start, cut - start)) <= width; });

    // The last line and text is left over: shorten it with an ellipsis.
    if (last && end < text.size()) {
      end = longestCut(text, start,
                       [&](size_t cut) { return g.width(f, text.substr(start, cut - start) + kDots) <= width; });
      lines.push_back(text.substr(start, end - start) + kDots);
      break;
    }

    // At least one whole character, so a very narrow place can't stop the loop.
    if (end == start) end = nextCut(text, start);

    // Text is left for another line: break after the last space that fits.
    if (end < text.size()) {
      size_t space = text.rfind(' ', end - 1);
      if (space != std::string::npos && space >= start + 3) end = space + 1;
    }
    lines.push_back(text.substr(start, end - start));
    start = std::min(text.find_first_not_of(' ', end), text.size());
  }
  return lines;
}

// Shortens a path in the middle, so its start and its last folder stay readable.
std::string fitPath(const Gfx &g, HFONT f, const std::string &path, double width) {
  if (g.width(f, path) <= width) return path;
  size_t slash = path.find_last_of("/\\");
  const std::string head = slash == std::string::npos ? "" : path.substr(0, slash);
  const std::string tail = kDots + path.substr(head.size());
  return head.substr(0,
                     longestCut(head, 0, [&](size_t cut) { return g.width(f, head.substr(0, cut) + tail) <= width; })) +
         tail;
}

// Shortens a one-line text in its middle. Characters go from the longer half first, so both ends stay about the same
// size.
static std::string fitMiddle(const Gfx &g, HFONT f, const std::string &text, double width) {
  // Every way to shorten it, from the full text to nothing: where the first part ends and where the second one starts.
  size_t head = text.size() / 2, tail = head;
  if (continuesCharacter(text[head])) head = tail = nextCut(text, head);
  std::vector<std::pair<size_t, size_t>> cuts = {{head, tail}};
  while (head > 0 || tail < text.size()) {
    if (head >= text.size() - tail)
      head = previousCut(text, head);
    else
      tail = nextCut(text, tail);
    cuts.push_back({head, tail});
  }

  // The first one that fits, found by halving (see longestCut).
  auto shortened = [&](const std::pair<size_t, size_t> &cut) {
    return text.substr(0, cut.first) + kDots + text.substr(cut.second);
  };
  auto tooWide = [&](const std::pair<size_t, size_t> &cut) { return g.width(f, shortened(cut)) > width; };
  auto found = std::partition_point(cuts.begin(), cuts.end() - 1, tooWide);
  return shortened(*found);
}

// Shortens a one-line text with an ellipsis (see gfx.h).
std::string fitText(const Gfx &g, HFONT f, const std::string &text, double width, bool middle) {
  if (g.width(f, text) <= width) return text;
  if (middle) return fitMiddle(g, f, text, width);
  return text.substr(
             0, longestCut(text, 0, [&](size_t cut) { return g.width(f, text.substr(0, cut) + kDots) <= width; })) +
         kDots;
}

}  // namespace ui
}  // namespace aafugo
