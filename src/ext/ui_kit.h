// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What every AAFugo window shares: drawing in layout pixels (Gfx), the controls (check boxes, rows of choices,
// buttons), the bar on top with the AAFugo mark and its look menu, the footer with the update note and the dmajorsound
// mark, and a window procedure that zooms the layout to the window, finds clicks and runs the timers.
//
// A window is designed at a fixed size (W x H layout pixels) and zoomed to its real size, so it grows with the
// window and stays sharp on every screen. Each window (the terminal, the export window, the boarding pass) derives
// from Window and paints its own part in between the top bar and the footer.

#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "theme.h"

#undef min
#undef max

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

// The colors of the AAFugo icon, the same in every look.
const COLORREF kTile = RGB(0x20, 0x21, 0x25), kTileEdge = RGB(0x3A, 0x3B, 0x41), kWhite = RGB(0xFF, 0xFF, 0xFF);

// What the shared parts of a window do when clicked. A window's own ids start at 1 and stay below these.
enum CommonHit { H_NONE = 0, H_LOOK = 900, H_LOOK_PICK, H_LOOK_BG, H_UPDATE, H_LOG };

// A clickable area in device pixels, with what it does, its index and the hint shown while the mouse is over it.
struct Hit {
  RECT r;
  int id;
  int idx;
  std::string tip;
};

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

// Lets the user pick a folder, starting at `start`. Returns false when they cancel.
bool pickFolder(HWND hwnd, const char *title, const std::string &start, std::string *out);

// Shows a short message over a window.
void tell(HWND hwnd, const std::string &msg);

// Opens a folder in the Finder or the Explorer.
void openFolder(const std::string &path);

// One choice of a row of choices: its label, its hint, and whether it can be picked.
struct Seg {
  std::string label, tip;
  bool enabled = true;
};

// The base of every AAFugo window: its size, zoom, clickable areas, what the mouse is over, the look menu, the
// update note and the fonts. A window fills in paintBody and onClick, and the rest when it needs them.
class Window {
 public:
  virtual ~Window();

  // The design size in layout pixels, and the window title.
  double W = 880, H = 664;
  std::string title = "AAFugo";

  // Called with "system", "dark" or "light" when the user picks another look.
  std::function<void(const char *look)> saveLook;

  // True when the window was closed with its main button.
  bool accepted = false;

  // Shows the window over `parent` and waits until it is closed. Returns `accepted`.
  bool run(HWND parent);

  // Closes the window; `ok` is stored as `accepted`.
  void close(bool ok);

  // Repaints the window.
  void redraw();

  // The window procedure calls these; they are public for it, not for other code.
  INT_PTR handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

#ifdef AAFUGO_DIALOG_TEST
  // Test pictures: paints the window into `dc` at its design size, twice zoomed. `state` may hold "menu" (the look
  // menu open), "update" (a newer version in the footer) and "hover:<id>" (the mouse over that control). `clear`
  // empties the picture between the first paint, which finds the controls, and the second.
  void paintTest(HDC dc, const std::string &state, void (*clear)());
#endif

 protected:
  HWND hwnd = nullptr;
  double scale = 1.0;     // device pixels per layout pixel (screen DPI times the window's zoom)
  double base = 1.0;      // the screen's DPI scale on Windows, 1 on Mac and Linux
  double ox = 0, oy = 0;  // where the zoomed layout starts in the window (it is centered)
  std::vector<Hit> hits;
  int hoverId = H_NONE, hoverIdx = -1;
  std::string tip;  // the hint for what the mouse is over
  bool lookMenu = false;
  std::string updTag, updUrl;         // a newer AAFugo on GitHub
  int logErrors = 0, logSerious = 0;  // errors in AAFugo's log since REAPER started, and the serious ones
  bool blinkOn = true;
  int updPolls = 0;
  DWORD menuTick = 0;  // when the update note's menu closed (its right-click must not open it again)
  HBRUSH editBrush = nullptr;

 public:
  // The fonts: text, bold text, small, tiny, small capitals for labels, the big name, the headline, and mono for
  // numbers, file names and codes (normal, small, bold, the letters of the departures board, and big codes).
  HFONT fBody = nullptr, fBold = nullptr, fSmall = nullptr, fTiny = nullptr, fWord = nullptr, fHead = nullptr,
        fMono = nullptr, fMonoSmall = nullptr, fMonoBold = nullptr, fFlap = nullptr, fMonoBig = nullptr,
        fCaps = nullptr;

 protected:
  // What a window adds: its own painting between the top bar and the footer, and its clicks.
  virtual void paintBody(const Gfx &g) = 0;
  virtual void onClick(const Hit &h) = 0;

  // Optional: setup after the window exists, the zoom changed, the wheel turned, a control sent a command (return
  // true when handled), Return pressed, Esc pressed (default: close as Cancel).
  virtual void onInit() {}
  virtual void onLayout() {}
  virtual void onWheel(int delta, int x, int y) {
    (void)delta;
    (void)x;
    (void)y;
  }
  virtual bool onCommand(int id, int code) {
    (void)id;
    (void)code;
    return false;
  }
  virtual void onReturn() {}
  virtual void onEscape() { close(false); }

  // Called after the user picked another look (a window with real controls repaints them here).
  virtual void onLookChanged() {}

  // The text on the right of the top bar, and the quiet line after the AAFugo name.
  virtual std::string topRight() { return ""; }
  virtual std::string topCaption() { return ""; }

  // Shared helpers for the windows.
  void addHit(const Gfx &g, double l, double t, double r, double b, int id, int idx, const std::string &tip);
  bool hovered(int id, int idx = 0) const { return hoverId == id && hoverIdx == idx; }
  void checkBox(const Gfx &g, double x, double y, bool on, bool enabled);
  double segments(const Gfx &g, double x, double t, double b, const std::vector<Seg> &segs, int chosen, int id);
  void button(const Gfx &g, double l, double t, double r, double b, const std::string &label, int id,
              const std::string &tip, bool primary, bool enabled = true);
  void label(const Gfx &g, const std::string &text, double x, double t, double r);
  void paintIcon(const Gfx &g, double x, double y, double size);
  double footerTop() const { return H - 32; }
  const Hit *hitAt(int x, int y) const;
  Gfx gfx(HDC dc) const { return Gfx{dc, scale, ox, oy}; }
  void layoutZoom();
  HWND makeEdit(int id);

 private:
  void makeFonts();
  void freeFonts();
  void paint(HDC dc);
  void paintTop(const Gfx &g);
  void paintFooter(const Gfx &g);
  void paintLookMenu(const Gfx &g);
  std::string updateText(std::string *tip);
  void click(int x, int y);
  void hover(int x, int y);
  void updateClick();
  void updateMenu(POINT screen);
  void logMenu(POINT screen);
};

}  // namespace ui
}  // namespace aafugo
