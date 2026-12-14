// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Colors shared by the dialog and the progress window, taken from the REAPER theme, plus the UTF-8 text helpers every
// window of AAFugo uses to draw and set text.

#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include "swell.h"
#endif
#undef min
#undef max

#include <string>

namespace aafugo {

// Text in AAFugo is UTF-8. Windows needs it as UTF-16 (the plain DrawText / SetWindowText take the ANSI code page and
// turn "–", "·", "▾" into garbage); macOS / Linux (SWELL) take UTF-8 directly.
#ifdef _WIN32
// Converts UTF-8 to UTF-16 for the Windows API.
inline std::wstring uiWide(const char *s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  std::wstring w(n > 0 ? (size_t)n : 1, L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
  if (!w.empty() && w.back() == L'\0') w.pop_back();
  return w;
}

// Draws UTF-8 text with DrawText's formatting flags.
inline int uiDrawText(HDC dc, const char *s, RECT *rc, UINT fmt) {
  std::wstring w = uiWide(s);
  return DrawTextW(dc, w.c_str(), (int)w.size(), rc, fmt);
}

// Sets and reads the text of a window or edit field as UTF-8.
inline void uiSetText(HWND h, const char *s) {
  SetWindowTextW(h, uiWide(s).c_str());
}
inline std::string uiGetText(HWND h) {
  wchar_t buf[1024] = {0};
  GetWindowTextW(h, buf, 1024);
  char out[4096] = {0};
  WideCharToMultiByte(CP_UTF8, 0, buf, -1, out, sizeof(out), NULL, NULL);
  return out;
}
#else
// SWELL takes UTF-8 directly: the same helpers are thin wrappers.
inline int uiDrawText(HDC dc, const char *s, RECT *rc, UINT fmt) {
  return DrawText(dc, s, -1, rc, fmt);
}
inline void uiSetText(HWND h, const char *s) {
  SetWindowText(h, s);
}
inline std::string uiGetText(HWND h) {
  char buf[4096] = {0};
  GetWindowText(h, buf, sizeof(buf));
  return buf;
}
#endif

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

// Sets the look chosen with a click on the AAFugo mark: 0 System (REAPER's theme colors), 1 Dark, 2 Light.
void setThemeMode(int mode);

// Returns the look chosen with a click on the AAFugo mark.
int themeMode();

// True when the background is dark (text and tints follow it).
bool darkTheme();

// Mixes two colors; t is the share of b (0 = a, 1 = b).
COLORREF mixColor(COLORREF a, COLORREF b, double t);

// Returns the current colors (the dark look until one is set).
const Theme &theme();

}  // namespace aafugo
