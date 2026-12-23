// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The pieces every AAFugo window shares (see ui_kit.h): drawing, controls, the top bar, the footer, the look menu,
// the update note and the window procedure.
//
// On Mac and Linux, SWELL (the Windows-like layer REAPER provides there) builds the empty window from the resource
// below; on Windows an empty dialog template in memory does the same. Everything in it is drawn by hand. All text
// going in and out is UTF-8.

#include "ui_kit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/text.h"
#include "fonts.h"
#include "log.h"
#include "logo.h"
#include "menu.h"
#include "system.h"

#ifdef _WIN32
#include <shobjidl.h>
#else
#include "swell-dlggen.h"

#ifndef SWELL_DLG_WS_DEFAULT_SCALING
#define SWELL_DLG_WS_DEFAULT_SCALING 0
#endif
#define IDD_AAFUGO_WINDOW 4801
// SWELL's resource macros are not C++ statements, so clang-format leaves this block as it is.
// clang-format off
SWELL_DEFINE_DIALOG_RESOURCE_BEGIN(IDD_AAFUGO_WINDOW, SWELL_DLG_WS_FLIPPED | SWELL_DLG_WS_NOAUTOSIZE | SWELL_DLG_WS_OPAQUE | SWELL_DLG_WS_RESIZABLE,
                                   "AAFugo", 880, 664, 1.0)
BEGIN
END
SWELL_DEFINE_DIALOG_RESOURCE_END(IDD_AAFUGO_WINDOW)
// clang-format on

// SWELL keeps a window's user data under the older names; they hold a full pointer there.
#define GetWindowLongPtr GetWindowLong
#define SetWindowLongPtr SetWindowLong
#define GWLP_USERDATA GWL_USERDATA
#endif

namespace aafugo {

namespace ui {

// The extension's module handle, needed to create the windows.
static HINSTANCE g_module = nullptr;

void setWindowModule(HINSTANCE module) {
  g_module = module;
}

// The windows' timers: the update check, the blinking update dot and the download progress.
const int kUpdateTimer = 10, kBlinkTimer = 11, kDownloadTimer = 12;

// The red of the dots in the footer: a newer version, or a serious error.
const COLORREF kDot = RGB(0xF0, 0x6E, 0x6E);

// ---------------------------------------------------------------- system dialogs

// Lets the user pick a folder (the system's own picker).
bool pickFolder(HWND hwnd, const char *title, const std::string &start, std::string *out) {
#ifdef _WIN32
  // The modern Windows folder picker (the file dialog in folder mode).
  IFileOpenDialog *fd = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fd)))) return false;
  DWORD opts = 0;
  fd->GetOptions(&opts);
  fd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
  fd->SetTitle(wide(title).c_str());
  IShellItem *startItem = nullptr;
  if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(wide(start).c_str(), NULL, IID_PPV_ARGS(&startItem)))) {
    fd->SetFolder(startItem);
    startItem->Release();
  }
  bool ok = false;
  if (SUCCEEDED(fd->Show(hwnd))) {
    IShellItem *item = nullptr;
    if (SUCCEEDED(fd->GetResult(&item))) {
      PWSTR p = nullptr;
      if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
        *out = narrow(p);
        CoTaskMemFree(p);
        ok = true;
      }
      item->Release();
    }
  }
  fd->Release();
  return ok;
#else
    // SWELL's folder picker: the system's own on the Mac, a GTK one on Linux.
    std::vector<char> b(4096, 0);
    if (!BrowseForDirectory(title, start.c_str(), b.data(), (int)b.size())) return false;
    *out = b.data();
    return !out->empty();
#endif
}

// Lets the user pick the folder updates are downloaded to (kept across REAPER sessions).
void chooseUpdateFolder(HWND hwnd) {
  std::string dir;
  if (pickFolder(hwnd, "AAFugo: choose where updates are downloaded to", updateFolder(), &dir))
    setUpdateFolder(dir, true);
}

// Shows a short message over a window.
void tell(HWND hwnd, const std::string &msg) {
#ifdef _WIN32
  MessageBoxW(hwnd, wide(msg).c_str(), L"AAFugo", MB_OK);
#else
    MessageBox(hwnd, msg.c_str(), "AAFugo", MB_OK);
#endif
}

// ---------------------------------------------------------------- fonts

// Creates a UI font (Mulish, or Red Hat Mono with `mono`; both embedded) at a layout size, zoomed for the window.
static HFONT makeFont(double px, bool bold, double scale, bool mono = false) {
  return CreateFont(-(int)std::lround(px * scale), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, uiFontFace(mono));
}

// Creates all the window's fonts for the current zoom.
void Window::makeFonts() {
  double s = scale;
  fBody = makeFont(13, false, s);
  fBold = makeFont(13, true, s);
  fSmall = makeFont(12, false, s);
  fTiny = makeFont(11, false, s);
  fCaps = makeFont(10.5, true, s);
  fWord = makeFont(24, true, s);
  fHead = makeFont(22, true, s);
  fMono = makeFont(12, false, s, true);
  fMonoSmall = makeFont(11, false, s, true);
  fMonoBold = makeFont(13, true, s, true);
  fFlap = makeFont(17, true, s, true);
  fMonoBig = makeFont(34, true, s, true);
}

// Deletes the window's fonts.
void Window::freeFonts() {
  HFONT *fs[] = {&fBody, &fBold, &fSmall,     &fTiny,     &fCaps, &fWord,
                 &fHead, &fMono, &fMonoSmall, &fMonoBold, &fFlap, &fMonoBig};
  for (HFONT *f : fs) {
    if (*f) DeleteObject(*f);
    *f = nullptr;
  }
}

Window::~Window() {
  freeFonts();
  if (editBrush) DeleteObject(editBrush);
}

// ---------------------------------------------------------------- controls

// Registers a clickable area (in layout pixels) with what it does, its index and its hint.
void Window::addHit(const Gfx &g, double l, double t, double r, double b, int id, int idx, const std::string &t2) {
  hits.push_back({g.R(l, t, r, b), id, idx, t2});
}

// Draws a 16 x 16 check box at x, y, ticked when `on`, quiet when not `enabled`.
void Window::checkBox(const Gfx &g, double x, double y, bool on, bool enabled) {
  if (on) {
    g.rfill(x, y, x + 16, y + 16, 4, enabled ? kBlue : kEdge);
    g.check(x, y, enabled ? kOnBlue : kPanel);
  } else
    g.rbox(x, y, x + 16, y + 16, 4, enabled ? mixColor(kEdge, kInk, 0.25) : kEdge, kPanel);
}

// Draws a row of choices (a pill-shaped groove with one pill per choice, the chosen one blue) from x at height t..b,
// registers each choice under `id` with its index, and returns the row's right edge.
double Window::segments(const Gfx &g, double x, double t, double b, const std::vector<Seg> &segs, int chosen, int id) {
  const double pad = 4, gap = 2;
  double w = 2 * pad - gap;
  std::vector<double> ws;
  for (auto &s : segs) {
    ws.push_back(g.width(chosen == (int)ws.size() ? fBold : fBody, s.label) + 30);
    w += ws.back() + gap;
  }
  g.rfill(x, t, x + w, b, (b - t) / 2, kSoft);
  double px = x + pad;
  for (size_t i = 0; i < segs.size(); i++) {
    double pl = px, pr = px + ws[i], pt = t + pad, pb = b - pad;
    bool on = (int)i == chosen;
    if (on)
      g.rfill(pl, pt, pr, pb, (pb - pt) / 2, segs[i].enabled ? kBlue : kEdge);
    else if (segs[i].enabled && hovered(id, (int)i))
      g.rfill(pl, pt, pr, pb, (pb - pt) / 2, mixColor(kSoft, kInk, 0.07));
    COLORREF ink = on ? (segs[i].enabled ? kOnBlue : kMute) : segs[i].enabled ? kInk : kMute;
    g.text(on ? fBold : fBody, ink, segs[i].label, pl, pt, pr, pb, DT_CENTER);
    if (segs[i].enabled) addHit(g, pl, pt, pr, pb, id, (int)i, segs[i].tip);
    px = pr + gap;
  }
  return x + w;
}

// Draws a pill-shaped button: the blue one when `primary`, else a quiet one with a border.
// Why (2026-12-21, Bernd on 0.3.0: "buttons zu groß"): the windows now make their buttons 28 px high and only as
// wide as their label needs, instead of 32 px and a fixed 150 px.
void Window::button(const Gfx &g, double l, double t, double r, double b, const std::string &text, int id,
                    const std::string &hint, bool primary, bool enabled) {
  bool hov = enabled && hovered(id);
  double rad = (b - t) / 2;
  if (primary) {
    COLORREF c = enabled ? kBlue : kEdge;
    g.rfill(l, t, r, b, rad, hov ? mixColor(c, kInk, darkTheme() ? 0.10 : 0.14) : c);
    g.text(fBold, enabled ? kOnBlue : kMute, text, l, t, r, b, DT_CENTER);
  } else {
    g.rbox(l, t, r, b, rad, kEdge, hov ? kSoft : kPanel);
    g.text(fBody, enabled ? kInk : kMute, text, l, t, r, b, DT_CENTER);
  }
  if (enabled) addHit(g, l, t, r, b, id, 0, hint);
}

// A section's name, in bold.
void Window::label(const Gfx &g, const std::string &text, double x, double t, double r) {
  g.text(fBold, kInk, text, x, t, r, t + 18, DT_LEFT);
}

// One fact, the way a boarding pass names it: its name in small capitals and its value in mono under it. A value too
// long for its place is shortened in the middle (the end of a file name stays readable), and the mouse over it shows it
// whole.
void Window::fact(const Gfx &g, const char *name, const std::string &value, double x, double y, double r) {
  g.text(fCaps, kMute, name, x, y, r, y + 14, DT_LEFT);
  std::string full = value.empty() ? "\xe2\x80\x93" : value;
  std::string shown = fitText(g, fMono, full, r - x, true);
  g.text(fMono, kInk, shown, x, y + 16, r + 4, y + 34, DT_LEFT);
  if (shown != full) addHit(g, x, y + 14, r, y + 34, H_NONE, 0, full);
}

// The scroll bar of a list from t to b with its right edge at r: a thin thumb that shows which of its rows are seen.
// Nothing when all of them fit.
void Window::scrollThumb(const Gfx &g, double r, double t, double b, int first, int shown, int total) {
  if (total <= shown) return;
  const double track = b - t - 12, height = std::max(24.0, track * shown / total);
  const double top = t + 6 + (track - height) * first / (total - shown);
  g.rfill(r - 9, top, r - 5, top + height, 2, mixColor(kPanel, kInk, 0.25));
}

// Draws the two buttons at the bottom right: the main one at the edge and the other one to its left, each as wide as
// its label needs. Returns where the room for the text on their left ends.
double Window::actionButtons(const Gfx &g, const Action &main, const Action &other) {
  const double mainL = kR - std::max(main.minWidth, g.width(fBold, main.label) + 36);
  button(g, mainL, kActT, kR, kActB, main.label, main.id, main.tip, true, main.enabled);
  const double otherL = mainL - 10 - std::max(other.minWidth, g.width(fBody, other.label) + 30);
  button(g, otherL, kActT, mainL - 10, kActB, other.label, other.id, other.tip, false, other.enabled);
  return otherL - 16;
}

// The text left of the buttons, on one or two lines up to r: the hint for what the mouse is over, else `text`.
void Window::actionText(const Gfx &g, const std::string &text, double r) {
  const std::vector<std::string> lines = fitLines(g, fSmall, tip.empty() ? text : tip, r - kL, 2);
  double y = (kActT + kActB) / 2 - lines.size() * 8.5;
  for (const std::string &line : lines) {
    g.text(fSmall, tip.empty() ? kMute : kInk, line, kL, y, r, y + 17, DT_LEFT);
    y += 17;
  }
}

// Draws the AAFugo icon as a tile of `size` at x, y: a paper plane with sound circles at its nose taking off over two
// clips, on graphite. Drawn from the icon's 120 x 120 artwork.
void Window::paintIcon(const Gfx &g, double x, double y, double size) {
  const double k = size / 120;
  auto P = [&](double px, double py) { return std::make_pair(x + px * k, y + py * k); };
  g.rbox(x, y, x + size, y + size, 28 * k, kTileEdge, kTile);
  g.poly({P(88, 24), P(40.81, 49.55), P(55.07, 32.68)}, kWhite);                // the wing in the light
  g.poly({P(88, 24), P(55.07, 32.68), P(42.2, 24.89)}, RGB(0xC9, 0xCC, 0xD3));  // the wing in the shade
  g.poly({P(46, 68), P(58, 52), P(86, 52), P(98, 68)}, kWhite);                 // the upper clip
  g.poly({P(22, 90), P(22, 74), P(52, 74), P(62, 90)}, kWhite);                 // the lower clip
  const double cx = x + 88 * k, cy = y + 24 * k;
  g.disc(cx, cy, 4.5 * k, kTile);
  g.ring(cx, cy, 5.625 * k, 2.25 * k, RGB(0x63, 0x8F, 0xBE));
  g.ring(cx, cy, 9.125 * k, 2.25 * k, mixColor(kTile, RGB(0x63, 0x8F, 0xBE), 0.55));
  g.disc(cx, cy, 2.75 * k, RGB(0x9D, 0xEB, 0xC0));  // the mint dot
}

// Returns the clickable area under device x, y (the last one painted wins, so menus come first), or nullptr.
const Hit *Window::hitAt(int x, int y) const {
  for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
    POINT p = {x, y};
    if (PtInRect(&it->r, p)) return &*it;
  }
  return nullptr;
}

// Creates a real one-line text field of the system, for typing a name; the window places it with SetWindowPos.
HWND Window::makeEdit(int id) {
#ifdef _WIN32
  return CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd,
                         (HMENU)(INT_PTR)id, NULL, NULL);
#else
    SWELL_MakeSetCurParms(1.0f, 1.0f, 0, 0, hwnd, false, false);
    HWND e = SWELL_MakeEditField(id, 0, 0, 10, 10, ES_AUTOHSCROLL);
    SWELL_MakeSetCurParms(1.0f, 1.0f, 0, 0, NULL, false, false);
    if (e) ShowWindow(e, SW_SHOW);
    return e;
#endif
}

// ---------------------------------------------------------------- the shared parts

// Draws the bar on top: the icon and the name (a click opens the look menu), the window's caption, and its facts on
// the right.
void Window::paintTop(const Gfx &g) {
  const double L = kL, mid = 32;
  double nx = L + 44, wordR = nx + g.width(fWord, "AAFugo");
  if (lookMenu || hovered(H_LOOK))
    g.rbox(L - 6, mid - 22, wordR + 8, mid + 22, 8, lookMenu ? kBlueLine : kEdge, lookMenu ? kBlueSoft : kSoft);
  addHit(g, L - 6, mid - 22, wordR + 8, mid + 22, H_LOOK, 0,
         "The look of AAFugo: System (your REAPER theme), Dark or Light.");
  paintIcon(g, L, mid - 16, 32);

  // "AAF" in blue, "ugo" in the text color, and the version under it. The boxes of the name reach a little below
  // the version's top, so the tail of the "g" is not cut off; the "g" stands to the right of the short version.
  // The name is written "AAFugo" since Bernd's decision of 2026-12-14 (commit e17631b); the tail of the "g" was
  // cut off at first and got its room the same day (commit 22a14d1).
  double aw = g.width(fWord, "AAF");
  g.text(fWord, kBlue, "AAF", nx, mid - 21, nx + aw + 2, mid + 12, DT_LEFT);
  g.text(fWord, kInk, "ugo", nx + aw, mid - 21, wordR + 4, mid + 12, DT_LEFT);
  g.text(fTiny, kMute, "V " AAFUGO_VERSION_STRING, nx + 1, mid + 7, wordR + 40, mid + 21, DT_LEFT);

  std::string caption = topCaption();
  double capR = wordR + 22 + g.width(fBody, caption);
  g.text(fBody, kMute, caption, wordR + 22, mid - 10, capR + 4, mid + 10, DT_LEFT);

  // The facts on the right ("Name.RPP · 48 kHz · 24 fps · 00:00:00:00") use the room up to the caption. When they
  // are too long, the session name in front is shortened in its middle; the numbers after it always stay whole.
  std::string facts = topRight();
  double room = (W - 24) - (capR + 24);
  if (g.width(fMono, facts) > room) {
    size_t cut = facts.find(" \xc2\xb7 ");
    std::string name = cut == std::string::npos ? facts : facts.substr(0, cut);
    std::string rest = cut == std::string::npos ? "" : facts.substr(cut);
    facts = fitText(g, fMono, name, std::max(40.0, room - g.width(fMono, rest)), true) + rest;
  }
  g.text(fMono, kMute, facts, capR + 24, mid - 10, W - 24, mid + 10, DT_RIGHT);
  g.fill(0, 63, W, 64, kLine);
}

// The update note's text: "0.3 is out", or the state of its download; *hint gets what a click does.
std::string Window::updateText(const Download &d, std::string *hint) {
  const std::string name = "AAFugo " + release.version;
  switch (d.state) {
    case DownloadState::kRunning:
      *hint = name + " is coming from GitHub into " + updateFolder() + ".";
      return "Downloading " + release.version + " \xe2\x80\xa6" +
             (d.progress >= 0 ? fmt(" %d%%", (int)(d.progress * 100 + 0.5)) : "");
    case DownloadState::kDone:
      *hint = name + " is in " + updateFolder() + ". Click to install it (quit REAPER first). Right-click for more.";
      return release.version + " downloaded";
    case DownloadState::kFailed:
      *hint = name + " could not be downloaded (" + d.error + "). Click to try again.";
      return "Download failed";
    case DownloadState::kNotStarted:
      break;
  }
  *hint = name + (release.installer.empty() ? " is out. Click to open the download page."
                                            : " is out. Click to download and install it. Right-click: download only, "
                                              "the download folder, what's new.");
  return release.version + " is out";
}

// A small dot of a footer note, or just its ring.
void Window::paintDot(const Gfx &g, double x, double mid, bool full) {
  if (full)
    g.disc(x + 3.5, mid, 3.5, kDot);
  else
    g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, kDot, kFace);
}

// Draws the footer: the version on the left with the note about errors, and on the right the note about a newer
// AAFugo, dmajorsound.com and the dmajorsound mark.
void Window::paintFooter(const Gfx &g) {
  const double t = footerTop(), mid = (t + H) / 2;
  g.fill(0, t, W, t + 1, kLine);
  const std::string version = "V " AAFUGO_VERSION_STRING " \xc2\xb7 developed with AI assistance";
  g.text(fTiny, kMute, version, kL, t, W / 2, H, DT_LEFT);
  if (logErrors > 0) paintLogNote(g, kL + g.width(fTiny, version) + 18);
  int left = drawDmajorLogo(g.dc, g.X(W - kL), g.Y(mid), g.S(13), kMute, kMute, fTiny);
  if (!release.version.empty()) paintUpdateNote(g, (left - g.ox) / g.s - 14);
}

// Errors in AAFugo's log, next to the version: red with a blinking dot when one is serious, else quiet grey text
// that does not distract. A click saves or sends the log.
// Bernd's choice (2026-12-14, commit f88cf7a): at first every error blinked; now only a crash, an export that was
// not written or an unexpected error does.
void Window::paintLogNote(const Gfx &g, double x) {
  const double t = footerTop();
  const std::string note = fmt("%d error%s \xc2\xb7 Log", logErrors, plural((size_t)logErrors));
  if (logSerious) paintDot(g, x, (t + H) / 2, blinkOn);
  const double l = logSerious ? x + 13 : x, w = g.width(fTiny, note);
  g.text(fTiny, logSerious ? kRed : kMute, note, l, t, l + w + 4, H, DT_LEFT);
  addHit(g, l - 17, t + 4, l + 4 + w, H - 4, H_LOG, 0,
         logSerious ? "AAFugo ran into a serious problem. Click to save the log as a file or to send it to "
                      "support@dmajorsound.com."
                    : "Something did not work (see the log). Click to save the log or to send it to "
                      "support@dmajorsound.com.");
}

// The note about a newer AAFugo, up to `right`: a light red dot that blinks until the download starts. While it runs
// the dot is a ring that fills up; when the installer is there it stays full.
void Window::paintUpdateNote(const Gfx &g, double right) {
  const Download d = updateDownload();
  std::string hint;
  const std::string note = updateText(d, &hint);
  const double t = footerTop(), x = right - g.width(fTiny, note) - 13;
  const bool full = d.state == DownloadState::kDone      ? true
                    : d.state == DownloadState::kRunning ? d.progress >= 0.5
                                                         : blinkOn;
  paintDot(g, x, (t + H) / 2, full);
  g.text(fTiny, kRed, note, x + 13, t, right + 6, H, DT_LEFT);
  addHit(g, x - 4, t + 4, right + 4, H - 4, H_UPDATE, 0, hint);
}

// Draws the look menu under the AAFugo mark: System, Dark and Light, each with a word about it.
void Window::paintLookMenu(const Gfx &g) {
  static const char *const names[kThemeCount] = {"System", "Dark", "Light"};
  static const char *const tips[kThemeCount] = {"Follows the colors of your REAPER theme.", "AAFugo's own dark look.",
                                                "A white interface."};
  const double l = 18, r = l + 300, t = 56, rh = 44, b = t + 12 + kThemeCount * rh;
  g.rfill(l, t + 3, r + 2, b + 5, 12, mixColor(kFace, RGB(0, 0, 0), darkTheme() ? 0.40 : 0.08));  // a soft shadow
  g.rbox(l, t, r, b, 12, kEdge, kFace);
  addHit(g, l, t, r, b, H_LOOK_BG, 0, "");
  for (int i = 0; i < kThemeCount; i++) {
    double y = t + 6 + i * rh;
    bool cur = themeMode() == i;
    if (cur || hovered(H_LOOK_PICK, i)) g.rfill(l + 6, y, r - 6, y + rh, 10, cur ? kBlueSoft : kSoft);
    g.text(fBold, kInk, names[i], l + 16, y + 5, r - 10, y + 23, DT_LEFT);
    g.text(fSmall, kMute, tips[i], l + 16, y + 22, r - 10, y + 40, DT_LEFT);
    addHit(g, l + 6, y, r - 6, y + rh, H_LOOK_PICK, i, tips[i]);
  }
}

// Paints the whole window: the background, the top bar, the window's own part, the footer and, over everything, an
// open look menu.
void Window::paint(HDC dc) {
  Gfx g = gfx(dc);
  hits.clear();
  RECT cr;
  GetClientRect(hwnd, &cr);
  HBRUSH br = CreateSolidBrush(kFace);
  FillRect(dc, &cr, br);
  DeleteObject(br);
  paintTop(g);
  paintBody(g);
  paintFooter(g);
  if (lookMenu) paintLookMenu(g);
}

// ---------------------------------------------------------------- zoom and input

#ifdef _WIN32
// Returns the DPI of the monitor the window is on (Windows 10 1607 and later), else the system DPI.
static UINT windowDpi(HWND h) {
  typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
  static GetDpiForWindowFn fn = (GetDpiForWindowFn)GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow");
  UINT d = fn ? fn(h) : 0;
  if (!d) {
    HDC dc = GetDC(h);
    d = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(h, dc);
  }
  return d ? d : 96;
}
#endif

// Works out the zoom and the centered origin for the window's size, and makes new fonts when the zoom changed.
void Window::layoutZoom() {
  RECT cr;
  GetClientRect(hwnd, &cr);
  double zoom = std::max(0.5, std::min(cr.right / (W * base), cr.bottom / (H * base)));
  double s = base * zoom;
  ox = std::max(0.0, std::floor((cr.right - W * s) / 2));
  oy = std::max(0.0, std::floor((cr.bottom - H * s) / 2));
  if (std::fabs(s - scale) > 1e-6 || !fBody) {
    scale = s;
    freeFonts();
    makeFonts();
  }
  onLayout();
}

// Repaints the window.
void Window::redraw() {
  if (hwnd) InvalidateRect(hwnd, NULL, FALSE);
}

// Closes the window.
void Window::close(bool ok) {
  accepted = ok;
  EndDialog(hwnd, ok ? 1 : 0);
}

// Follows a running download, so the footer shows its progress.
void Window::watchDownload() {
  if (updateDownload().state == DownloadState::kRunning) SetTimer(hwnd, kDownloadTimer, 300, NULL);
}

// A click on the log note: save the log as a file, send it to support, or show where it is. Saving or sending
// takes the note away until the next error.
void Window::logMenu(POINT screen) {
  enum { kSave = 1, kSend, kShow };
  HMENU menu = CreatePopupMenu();
  addMenuItem(menu, kSave, "Save log\xe2\x80\xa6");
  addMenuItem(menu, kSend, "Send to support\xe2\x80\xa6");
  addMenuItem(menu, kShow, "Show log in " AAFUGO_FILE_BROWSER);
  const int choice = chooseFromMenu(menu, screen, hwnd);
  if (choice == kSave) {
    std::string dir;
    if (!pickFolder(hwnd, "AAFugo: choose where the log is saved", updateFolder(), &dir)) return;
    std::string copy = logSaveCopy(dir);
    if (copy.empty()) {
      tell(hwnd, "The log could not be saved in " + dir + ".");
      return;
    }
    revealInFileBrowser(copy);
  } else if (choice == kSend) {
    // A copy goes into the download folder and is shown next to the new mail, so it can be dragged in.
    std::string copy = logSaveCopy(updateFolder());
    if (copy.empty()) copy = logPath();
    revealInFileBrowser(copy);
    logOpenSupportMail(copy);
  } else {
    if (choice == kShow) revealInFileBrowser(logPath());
    return;
  }
  logAcknowledge();
  logErrors = logSerious = 0;
}

// A right-click on the update note: download and install, download only, the download folder and the release page.
void Window::updateMenu(POINT screen) {
  enum { kInstall = 1, kDownloadOnly, kShow, kFolder, kNews };
  const Download d = updateDownload();
  const bool idle = d.state != DownloadState::kRunning, canLoad = idle && !release.installer.empty();
  HMENU menu = CreatePopupMenu();
  if (d.state == DownloadState::kDone) {
    addMenuItem(menu, kInstall, "Install now");
    addMenuItem(menu, kShow, "Show in " AAFUGO_FILE_BROWSER);
  } else {
    addMenuItem(menu, kInstall, "Download and install", canLoad);
    addMenuItem(menu, kDownloadOnly, "Download only (install later)", canLoad);
  }
  addMenuItem(menu, kFolder, "Download to\xe2\x80\xa6", idle);
  addMenuItem(menu, kNews, "What's new (release page)");
  const int choice = chooseFromMenu(menu, screen, hwnd);
  menuTick = GetTickCount();
  if (choice == kInstall)
    updateNext();
  else if (choice == kDownloadOnly)
    updateDownloadStart(false);
  else if (choice == kShow)
    revealInFileBrowser(d.path);
  else if (choice == kFolder)
    chooseUpdateFolder(hwnd);
  else if (choice == kNews)
    openReleasePage();
  watchDownload();
}

// A click: the look menu and the notes in the footer are handled here, everything else by the window.
void Window::onLeftClick(int x, int y) {
  const Hit *h = hitAt(x, y);

  // An open look menu closes first, unless the click picks a look.
  if (lookMenu && (!h || (h->id != H_LOOK && h->id != H_LOOK_PICK && h->id != H_LOOK_BG))) {
    lookMenu = false;
    redraw();
    return;
  }
  if (!h) return;
  const Hit hit = *h;  // the window may repaint (and refill the list) while it handles the click
  switch (hit.id) {
    case H_LOOK:
      lookMenu = !lookMenu;
      break;
    case H_LOOK_PICK:
      chooseTheme((ThemeMode)hit.idx);
      lookMenu = false;
      InvalidateRect(hwnd, NULL, TRUE);
      onLookChanged();
      break;
    case H_LOOK_BG:
      break;
    case H_UPDATE:
      updateNext();
      watchDownload();
      break;
    case H_LOG: {
      POINT p = {hit.r.left, hit.r.top};
      ClientToScreen(hwnd, &p);
      logMenu(p);
      break;
    }
    default:
      onClick(hit);
  }
  redraw();
}

// A right-click opens the menu of the update note.
void Window::onRightClick(POINT p, bool onScreen) {
  if (GetTickCount() - menuTick < 600) return;
  if (onScreen) ScreenToClient(hwnd, &p);
  const Hit *hit = hitAt(p.x, p.y);
  if (!hit || hit->id != H_UPDATE) return;
  ClientToScreen(hwnd, &p);
  updateMenu(p);
  redraw();
}

// The mouse moved: remember what it is over (for the hover tints and the hint) and repaint when that changed.
void Window::onHoverMove(int x, int y) {
  const Hit *h = hitAt(x, y);
  const int id = h ? h->id : H_NONE, idx = h ? h->idx : -1;
  const std::string t = h ? h->tip : "";
  if (id == hoverId && idx == hoverIdx && t == tip) return;
  hoverId = id;
  hoverIdx = idx;
  tip = t;
  redraw();
}

// Esc closes the look menu first, then the window.
void Window::onCancelKey() {
  if (!lookMenu) return onEscape();
  lookMenu = false;
  redraw();
}

// The window exists: gives it its size and title and starts what runs in the background.
void Window::onOpen() {
#ifdef _WIN32
  // Windows: size the window for the screen's DPI and center it over REAPER.
  base = scale = windowDpi(hwnd) / 96.0;
  RECT want = {0, 0, (LONG)std::lround(W * base), (LONG)std::lround(H * base)};
  AdjustWindowRectEx(&want, (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE), FALSE,
                     (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE));
  int w = want.right - want.left, h = want.bottom - want.top;
  RECT pr;
  HWND parent = GetParent(hwnd);
  if (parent && GetWindowRect(parent, &pr))
    SetWindowPos(hwnd, NULL, std::max((int)pr.left, (int)(pr.left + pr.right - w) / 2),
                 std::max((int)pr.top, (int)(pr.top + pr.bottom - h) / 2), w, h, SWP_NOZORDER);
#else
    // Mac and Linux: the window opens at its layout size in points (880 x 664), the size the windows are drawn for.
    // Why (2026-12-21, Bernd on 0.3.0: "buttons zu groß ... kompaktere Fenster"): on his Mac the window came up
    // about a third larger than that, and everything in it, buttons too, was zoomed up with it. It can still be
    // made bigger by hand; it then zooms as before.
    SetWindowPos(hwnd, NULL, 0, 0, (int)W, (int)H, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
  uiSetText(hwnd, title.c_str());
  onInit();
  layoutZoom();
  SetTimer(hwnd, kUpdateTimer, 1000, NULL);  // is there a newer AAFugo?
  logErrors = logErrorCount();               // errors in the log show in the footer,
  logSerious = logSeriousCount();            // and blink only when one is serious
  if (logSerious) SetTimer(hwnd, kBlinkTimer, 700, NULL);
}

void Window::onTimer(int timer) {
  if (timer == kUpdateTimer) {
    // The check runs in the background; after 20 seconds without an answer the window stops asking.
    const bool done = updateCheckDone();
    if (done || ++updatePolls > 20) KillTimer(hwnd, kUpdateTimer);
    if (!done) return;
    release = newRelease();
    if (release.version.empty()) return;
    SetTimer(hwnd, kBlinkTimer, 700, NULL);
  } else if (timer == kBlinkTimer) {
    blinkOn = !blinkOn;
  } else if (timer == kDownloadTimer && updateDownload().state != DownloadState::kRunning) {
    // There, or failed: no more polling or blinking. A serious log note keeps blinking.
    KillTimer(hwnd, kDownloadTimer);
    if (!logSerious) KillTimer(hwnd, kBlinkTimer);
    blinkOn = true;
  }
  redraw();
}

void Window::onPaint() {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(hwnd, &ps);
#ifdef _WIN32
  // Windows: paint into a bitmap first, so nothing flickers.
  RECT cr;
  GetClientRect(hwnd, &cr);
  HDC mem = CreateCompatibleDC(dc);
  HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
  HGDIOBJ old = SelectObject(mem, bmp);
  paint(mem);
  BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
#else
    paint(dc);
#endif
  EndPaint(hwnd, &ps);
}

// The window's message handler: hands each kind of message to its function.
INT_PTR Window::handle(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  const int x = (short)LOWORD(lp), y = (short)HIWORD(lp);  // where the mouse is, for the mouse messages
  switch (msg) {
    case WM_INITDIALOG:
      hwnd = h;
      onOpen();
      return 0;  // the focus is set by the window

    case WM_TIMER:
      onTimer((int)wp);
      return 0;

    case WM_ERASEBKGND:
      return 1;

    case WM_SIZE:
      layoutZoom();
      redraw();
      return 0;

    case WM_GETMINMAXINFO: {
      MINMAXINFO *mm = (MINMAXINFO *)lp;
      mm->ptMinTrackSize.x = (LONG)(W * base * 0.7);
      mm->ptMinTrackSize.y = (LONG)(H * base * 0.7);
      return 0;
    }

    case WM_PAINT:
      onPaint();
      return 0;

    case WM_MOUSEMOVE:
      onHoverMove(x, y);
      return 0;

    case WM_LBUTTONDOWN:
      onLeftClick(x, y);
      return 0;

    case WM_MOUSEWHEEL: {
      POINT p = {x, y};
      ScreenToClient(hwnd, &p);
      onWheel((short)HIWORD(wp), p.x, p.y);
      redraw();
      return 0;
    }

    case WM_RBUTTONUP:
      onRightClick({x, y}, false);
      return 0;

    case WM_CONTEXTMENU:  // its place is on the screen, or -1, -1 when the key was used
      if (x != -1 || y != -1) onRightClick({x, y}, true);
      return 0;

    case WM_COMMAND:
      if (onCommand(LOWORD(wp), HIWORD(wp))) return 0;
      if (LOWORD(wp) == IDOK) onReturn();
      if (LOWORD(wp) == IDCANCEL) onCancelKey();
      return 0;

#ifdef _WIN32
    case WM_CTLCOLOREDIT: {
      // Text fields in the window's colors.
      if (editBrush) DeleteObject(editBrush);
      editBrush = CreateSolidBrush(kPanel);
      SetTextColor((HDC)wp, kInk);
      SetBkColor((HDC)wp, kPanel);
      return (INT_PTR)editBrush;
    }
#endif

    case WM_CLOSE:
      close(false);
      return 0;

    case WM_DESTROY:
      KillTimer(hwnd, kUpdateTimer);
      KillTimer(hwnd, kBlinkTimer);
      KillTimer(hwnd, kDownloadTimer);
      return 0;
  }
  return 0;
}

// The procedure Windows and SWELL call: it finds the window object in the user data and hands the message on.
static INT_PTR CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_INITDIALOG) SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)lp);
  Window *w = (Window *)GetWindowLongPtr(hwnd, GWLP_USERDATA);
  return w ? w->handle(hwnd, msg, wp, lp) : 0;
}

#ifdef _WIN32
// Windows: an empty dialog template in memory, so no resource file is needed.
struct DlgTemplate {
  DLGTEMPLATE t;
  WORD menu, cls;
  WCHAR title[8];
};
#endif

// Shows the window and waits until it is closed.
bool Window::run(HWND parent) {
#ifdef _WIN32
  DlgTemplate dt;
  memset(&dt, 0, sizeof(dt));
  dt.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | DS_MODALFRAME;
  dt.t.cx = (short)(W / 2);
  dt.t.cy = (short)(H / 2);
  wcscpy(dt.title, L"AAFugo");
  DialogBoxIndirectParamW(g_module, &dt.t, parent, (DLGPROC)windowProc, (LPARAM)this);
#else
    DialogBoxParam(g_module, MAKEINTRESOURCE(IDD_AAFUGO_WINDOW), parent, windowProc, (LPARAM)this);
#endif
  return accepted;
}

#ifdef AAFUGO_DIALOG_TEST
// Paints the window for a test picture (see ui_kit.h).
void Window::paintTest(HDC dc, const std::string &state, void (*clear)()) {
  hwnd = (HWND)1;
  onInit();
  layoutZoom();
  if (state.find("menu") != std::string::npos) lookMenu = true;
  if (state.find("update") != std::string::npos) release.version = "0.3.1", release.installer = newRelease().installer;
  if (state.find("log") != std::string::npos) logErrors = 2;
  if (state.find("serious") != std::string::npos) logSerious = 1;
  paint(dc);  // once to know where everything is
  size_t hp = state.find("hover:");
  if (hp != std::string::npos) {
    int id = atoi(state.c_str() + hp + 6);
    for (auto &hit : hits)
      if (hit.id == id) {
        hoverId = hit.id;
        hoverIdx = hit.idx;
        tip = hit.tip;
        break;
      }
  }
  clear();
  paint(dc);
}
#endif

}  // namespace ui
}  // namespace aafugo
