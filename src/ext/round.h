// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Rounded shapes, smooth on every system (GDI+ on Windows, Core Graphics through SWELL on macOS).
// Coordinates are device pixels.

#pragma once
#include "theme.h"

namespace aafugo {

// Fills a rounded rectangle.
void uiRoundFill(HDC dc, double l, double t, double r, double b, double rad, COLORREF c);

// Paints the corners outside a rounded rectangle in bg and draws its 1 px border in line (for a panel whose
// content was drawn square).
void uiRoundCorners(HDC dc, double l, double t, double r, double b, double rad, COLORREF bg, COLORREF line);

// Fills a smooth polygon; xy holds n points as x, y pairs in device pixels.
void uiPolyFill(HDC dc, const double *xy, int n, COLORREF c);

// Draws a smooth line through n points with the given width.
void uiPolyline(HDC dc, const double *xy, int n, COLORREF c, double width);

}  // namespace aafugo
