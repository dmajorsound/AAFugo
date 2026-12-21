// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The theme colors (see theme.h). Light and Dark are AAFugo's own fixed looks, the same as in the design: white, and
// graphite (#202125) like the AAFugo icon. System derives every color from four of REAPER's theme colors, so the
// windows fit any REAPER theme.

#include "theme.h"

#include <cmath>

namespace aafugo {

// Mixes two colors; t is the share of b (0 = a, 1 = b).
COLORREF mixColor(COLORREF a, COLORREF b, double t) {
  auto m = [&](int x, int y) { return (int)std::lround(x + (y - x) * t); };
  return RGB(m(GetRValue(a), GetRValue(b)), m(GetGValue(a), GetGValue(b)), m(GetBValue(a), GetBValue(b)));
}

// Returns the perceived brightness of a color (0 = black, 1 = white).
static double lum(COLORREF c) {
  return (0.299 * GetRValue(c) + 0.587 * GetGValue(c) + 0.114 * GetBValue(c)) / 255.0;
}

// The current colors and where they come from.
static Theme g_theme;
static bool g_dark = true;
static bool g_set = false;                       // a look was chosen
static int (*g_reaper)(const char *) = nullptr;  // where REAPER's colors come from
static int g_mode = 0;                           // 0 REAPER's colors (System), 1 Dark, 2 Light

// The colors that only depend on whether the background is dark: the blue, red, amber and green, and the text on the
// blue. The dark look uses a brighter blue, so it stands out from the graphite as much as #4C93DC does from white.
static void accents(Theme &t, bool dark) {
  t.blue = dark ? RGB(0x6B, 0xA4, 0xE0) : RGB(0x4C, 0x93, 0xDC);
  t.blueSoft = mixColor(t.blue, t.panel, dark ? 0.78 : 0.90);
  t.blueLine = mixColor(t.blue, t.panel, dark ? 0.45 : 0.58);
  t.red = dark ? RGB(0xFF, 0x7A, 0x6E) : RGB(0xC8, 0x42, 0x3B);
  t.amber = dark ? RGB(0xF0, 0xB2, 0x4A) : RGB(0xC7, 0x7C, 0x0E);
  t.green = dark ? RGB(0x80, 0xE2, 0xAC) : RGB(0x2E, 0x8B, 0x57);
  t.onBlue = dark ? RGB(0x12, 0x1A, 0x26) : RGB(0xFF, 0xFF, 0xFF);
}

// AAFugo's light look: white, as in all dmajorsound tools.
static void buildLight() {
  Theme &t = g_theme;
  t.face = RGB(0xFF, 0xFF, 0xFF);
  t.panel = RGB(0xFF, 0xFF, 0xFF);
  t.soft = RGB(0xF3, 0xF4, 0xF6);
  t.line = RGB(0xEC, 0xEC, 0xEF);
  t.edge = RGB(0xDA, 0xDB, 0xDF);
  t.ink = RGB(0x1C, 0x1D, 0x21);
  t.mute = RGB(0x62, 0x65, 0x6C);
  g_dark = false;
  accents(t, false);
}

// AAFugo's dark look: graphite, the color of the AAFugo icon.
static void buildDark() {
  Theme &t = g_theme;
  t.face = RGB(0x20, 0x21, 0x25);
  t.panel = RGB(0x1A, 0x1B, 0x1F);
  t.soft = RGB(0x2A, 0x2B, 0x31);
  t.line = RGB(0x2E, 0x2F, 0x35);
  t.edge = RGB(0x3A, 0x3B, 0x41);
  t.ink = RGB(0xE6, 0xE7, 0xEA);
  t.mute = RGB(0x9E, 0xA1, 0xA9);
  g_dark = true;
  accents(t, true);
}

// The System look: built from REAPER's window background, its arrange background, its text color and its timeline
// background (for the soft fills). Themes with text that hardly stands out get plain light or dark text.
static void buildFromReaper(COLORREF face, COLORREF panel, COLORREF soft, COLORREF ink) {
  Theme &t = g_theme;
  g_dark = lum(face) < 0.5;
  if (std::fabs(lum(ink) - lum(face)) < 0.35) ink = g_dark ? RGB(0xE6, 0xE7, 0xEA) : RGB(0x1C, 0x1D, 0x21);
  t.face = face;
  t.panel = panel;
  t.soft = std::fabs(lum(soft) - lum(face)) < 0.02 ? mixColor(face, ink, 0.06) : soft;
  t.ink = ink;
  t.mute = mixColor(ink, face, 0.38);
  t.line = g_dark ? mixColor(face, RGB(0, 0, 0), 0.30) : mixColor(face, RGB(0, 0, 0), 0.07);
  t.edge = mixColor(face, ink, g_dark ? 0.16 : 0.15);
  accents(t, g_dark);
}

// Builds the colors for the chosen look. In System mode they come from REAPER's theme through `get`; the function is
// kept so that a later change of the look can read REAPER's colors again.
void setThemeFromReaper(int (*get)(const char *key)) {
  g_reaper = get;
  g_set = true;
  if (g_mode == 2) return buildLight();
  buildDark();
  if (g_mode == 1 || !get) return;
  auto c = [&](const char *key, COLORREF def) {
    int v = get(key);
    return v < 0 ? def : (COLORREF)v;
  };
  buildFromReaper(c("col_main_bg2", g_theme.face), c("col_arrangebg", g_theme.panel), c("col_tl_bg", g_theme.soft),
                  c("col_main_text2", g_theme.ink));
}

// Sets the look (out-of-range values mean System) and rebuilds the colors.
void setThemeMode(int mode) {
  g_mode = mode < 0 || mode > 2 ? 0 : mode;
  setThemeFromReaper(g_reaper);
}

// Returns the look.
int themeMode() {
  return g_mode;
}

// True when the current background is dark.
bool darkTheme() {
  return g_dark;
}

// Returns the current colors, building the dark look on first use.
const Theme &theme() {
  if (!g_set) {
    buildDark();
    g_set = true;
  }
  return g_theme;
}

}  // namespace aafugo
