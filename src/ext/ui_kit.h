// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What every AAFugo window shares: the controls (check boxes, rows of choices, buttons), the bar on top with the AAFugo
// mark and its look menu, the footer with the update note and the dmajorsound mark, and a window procedure that zooms
// the layout to the window, finds clicks and runs the timers.
//
// A window is designed at a fixed size (W x H layout pixels) and zoomed to its real size, so it grows with the
// window and stays sharp on every screen. Each window (the terminal, the export window, the boarding pass) derives
// from Window and paints its own part in between the top bar and the footer.

#pragma once

#include <string>
#include <vector>

#include "gfx.h"
#include "update.h"

namespace aafugo {
namespace ui {

// What the shared parts of a window do when clicked. A window's own ids start at 1 and stay below these.
enum CommonHit { H_NONE = 0, H_LOOK = 900, H_LOOK_PICK, H_LOOK_BG, H_UPDATE, H_LOG };

// A clickable area in device pixels, with what it does, its index and the hint shown while the mouse is over it.
struct Hit {
  RECT r;
  int id;
  int idx;
  std::string tip;
};

// Lets the user pick a folder, starting at `start`. Returns false when they cancel.
bool pickFolder(HWND hwnd, const char *title, const std::string &start, std::string *out);

// The same for the folder updates are downloaded to, which is then kept.
void chooseUpdateFolder(HWND hwnd);

// Shows a short message over a window.
void tell(HWND hwnd, const std::string &msg);

// Stores the extension's module handle, which Windows needs to create the windows; called once when the extension
// loads.
void setWindowModule(HINSTANCE module);

// The left and right margin of every window, and the row with the buttons at its bottom, in layout pixels.
const double kL = 24, kR = 856;
const double kActT = 590, kActB = 618;

// One choice of a row of choices: its label, its hint, and whether it can be picked.
struct Seg {
  std::string label, tip;
  bool enabled = true;
};

// A button in the row at the bottom: its label, what it does, its hint and the least it is wide.
struct Action {
  std::string label;
  int id;
  std::string tip;
  double minWidth = 0;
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
  NewRelease release;                 // a newer AAFugo on GitHub
  int logErrors = 0, logSerious = 0;  // errors in AAFugo's log since REAPER started, and the serious ones
  bool blinkOn = true;
  int updatePolls = 0;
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
  void fact(const Gfx &g, const char *name, const std::string &value, double x, double y, double r);
  void scrollThumb(const Gfx &g, double r, double t, double b, int first, int shown, int total);
  double actionButtons(const Gfx &g, const Action &main, const Action &other);
  void actionText(const Gfx &g, const std::string &text, double r);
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
  void paintLogNote(const Gfx &g, double x);
  void paintUpdateNote(const Gfx &g, double right);
  void paintDot(const Gfx &g, double x, double mid, bool full);
  void paintLookMenu(const Gfx &g);
  std::string updateText(const Download &d, std::string *hint);

  // One function for each kind of message.
  void onOpen();
  void onTimer(int timer);
  void onPaint();
  void onRightClick(POINT p, bool onScreen);
  void onHoverMove(int x, int y);
  void onLeftClick(int x, int y);
  void onCancelKey();
  void watchDownload();
  void updateMenu(POINT screen);
  void logMenu(POINT screen);
};

}  // namespace ui
}  // namespace aafugo
