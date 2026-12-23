// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Colors shared by the dialog and the progress window, taken from the REAPER theme, plus the UTF-8 text helpers every
// window of AAFugo uses to draw and set text.

#pragma once
#include "platform.h"
#include <string>

namespace aafugo {

// Draws UTF-8 text with DrawText's formatting flags, and sets and reads the text of a window or edit field as UTF-8.
// (Windows needs it as UTF-16, see wide() in text.h; SWELL takes UTF-8 directly.)
int uiDrawText(HDC dc, const char *s, RECT *rc, UINT fmt);
void uiSetText(HWND h, const char *s);
std::string uiGetText(HWND h);

// The colors every AAFugo window draws with:
//   face      the window's background
//   panel     boxes and fields on it (the track list, the text fields)
//   soft      the groove behind a row of choices, and quiet fills
//   line      thin separating lines; edge: the border of boxes, fields and buttons
//   ink       text; mute: quieter text (hints, units, labels)
//   blue      what is chosen; blueSoft and blueLine: a light tint of it and a border for that tint
//   red       problems; amber: warnings; green: what is fine
//   onBlue    text on the blue (white in the light look, near black on the brighter blue of the dark look)
struct Theme {
  COLORREF face, panel, soft, line, edge, ink, mute, blue, blueSoft, blueLine, red, amber, green, onBlue;
};

// The colors of the System look come from REAPER's current theme: get(key) returns REAPER's color for a theme key
// (GetThemeColor) or -1. Missing keys fall back to AAFugo's own dark look.
void setThemeFromReaper(int (*get)(const char *key));

// The looks, chosen with a click on the AAFugo mark: REAPER's theme colors, AAFugo's dark look, or its light one.
enum ThemeMode { kThemeSystem = 0, kThemeDark = 1, kThemeLight = 2 };
const int kThemeCount = 3;

// Sets the look, and returns it. The name ("system", "dark" or "light", anything else means System) is what
// REAPER's settings keep.
void setThemeMode(ThemeMode mode);
void setThemeMode(const std::string &name);
ThemeMode themeMode();

// The user picked a look in the menu under the AAFugo mark: sets it and keeps it for next time, through the function
// the extension hands in once.
void chooseTheme(ThemeMode mode);
void setThemeSaver(void (*save)(const char *name));

// True when the background is dark (text and tints follow it).
bool darkTheme();

// Mixes two colors; t is the share of b (0 = a, 1 = b).
COLORREF mixColor(COLORREF a, COLORREF b, double t);

// Returns the current colors (the dark look until one is set).
const Theme &theme();

}  // namespace aafugo
