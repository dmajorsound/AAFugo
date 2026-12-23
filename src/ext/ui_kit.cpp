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

#include "fonts.h"
#include "log.h"
#include "logo.h"
#include "round.h"
#include "update.h"

#ifdef _WIN32
#include <shellapi.h>
#include <shobjidl.h>
#else
#include <spawn.h>
#include <sys/wait.h>

#include "swell-dlggen.h"
extern char **environ;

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

#undef min
#undef max

namespace aafugo {

// The extension's module handle (see export_dialog.h), needed to create the windows.
HINSTANCE g_uiModule = nullptr;

namespace ui {

// Short names for the current look's colors.
#define kFace (theme().face)
#define kPanel (theme().panel)
#define kSoft (theme().soft)
#define kLine (theme().line)
#define kEdge (theme().edge)
#define kInk (theme().ink)
#define kMute (theme().mute)
#define kBlue (theme().blue)
#define kBlueSoft (theme().blueSoft)
#define kBlueLine (theme().blueLine)
#define kOnBlue (theme().onBlue)
#define kRed (theme().red)

// The windows' timers: the update check, the blinking update dot and the download progress.
const int kUpdTimer = 10, kBlinkTimer = 11, kDlTimer = 12;
const double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------- drawing in layout pixels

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
  for (int i = 0; i <= 48; i++) {
    double a = i * kPi / 24;
    xy.push_back((cx + r * std::cos(a)) * s + ox);
    xy.push_back((cy + r * std::sin(a)) * s + oy);
  }
  uiPolyline(dc, xy.data(), (int)xy.size() / 2, c, width * s);
}

// A smooth filled polygon.
void Gfx::poly(std::initializer_list<std::pair<double, double>> pts, COLORREF c) const {
  std::vector<double> xy;
  for (auto &p : pts) {
    xy.push_back(p.first * s + ox);
    xy.push_back(p.second * s + oy);
  }
  uiPolyFill(dc, xy.data(), (int)pts.size(), c);
}

// A smooth line through points.
void Gfx::line(std::initializer_list<std::pair<double, double>> pts, COLORREF c, double width) const {
  std::vector<double> xy;
  for (auto &p : pts) {
    xy.push_back(p.first * s + ox);
    xy.push_back(p.second * s + oy);
  }
  uiPolyline(dc, xy.data(), (int)pts.size(), c, width * s);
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

// Splits a text into lines that fit (see ui_kit.h).
std::vector<std::string> fitLines(const Gfx &g, HFONT f, const std::string &text, double width, int maxLines) {
  std::vector<std::string> lines;
  size_t i = 0;
  while (i < text.size() && (int)lines.size() < maxLines) {
    // The longest run of whole UTF-8 characters that fits.
    size_t best = i, j = i;
    while (j < text.size()) {
      size_t k = j + 1;
      while (k < text.size() && ((unsigned char)text[k] & 0xC0) == 0x80) k++;
      if (g.width(f, text.substr(i, k - i)) > width) break;
      best = j = k;
    }
    if (best == i) best = i + 1;  // at least one character

    // Not the last line: break after the last space that fits.
    if (best < text.size() && (int)lines.size() + 1 < maxLines)
      for (size_t k = best; k > i + 3; k--)
        if (text[k - 1] == ' ') {
          best = k;
          break;
        }

    // The last line and text is left over: shorten it with an ellipsis.
    if ((int)lines.size() + 1 == maxLines && best < text.size()) {
      std::string l = text.substr(i, best - i);
      while (!l.empty() && g.width(f, l + "\xe2\x80\xa6") > width) {
        l.pop_back();
        while (!l.empty() && ((unsigned char)l.back() & 0xC0) == 0x80) l.pop_back();
      }
      lines.push_back(l + "\xe2\x80\xa6");
      return lines;
    }
    lines.push_back(text.substr(i, best - i));
    i = best;
    while (i < text.size() && text[i] == ' ') i++;
  }
  return lines;
}

// Shortens a path in the middle, so its start and its last folder stay readable.
std::string fitPath(const Gfx &g, HFONT f, const std::string &path, double width) {
  if (g.width(f, path) <= width) return path;
  size_t cut = path.find_last_of("/\\");
  std::string tail = cut == std::string::npos ? path : path.substr(cut);
  std::string head = path.substr(0, path.size() - tail.size());
  while (!head.empty() && g.width(f, head + "\xe2\x80\xa6" + tail) > width) {
    head.pop_back();
    while (!head.empty() && ((unsigned char)head.back() & 0xC0) == 0x80) head.pop_back();
  }
  return head + "\xe2\x80\xa6" + tail;
}

// Shortens a one-line text with an ellipsis (see ui_kit.h).
std::string fitText(const Gfx &g, HFONT f, const std::string &text, double width, bool middle) {
  if (g.width(f, text) <= width) return text;
  const std::string dots = "\xe2\x80\xa6";
  // Steps back over one whole UTF-8 character at the end of `s`.
  auto dropLast = [](std::string &s) {
    if (s.empty()) return;
    s.pop_back();
    while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();
  };
  // Steps over one whole UTF-8 character at the start of `s`.
  auto dropFirst = [](std::string &s) {
    if (s.empty()) return;
    size_t k = 1;
    while (k < s.size() && ((unsigned char)s[k] & 0xC0) == 0x80) k++;
    s.erase(0, k);
  };
  if (!middle) {
    std::string l = text;
    while (!l.empty() && g.width(f, l + dots) > width) dropLast(l);
    return l + dots;
  }
  // In the middle: take characters away from the longer half, so both ends stay about the same size.
  size_t half = text.size() / 2;
  while (half < text.size() && ((unsigned char)text[half] & 0xC0) == 0x80) half++;
  std::string head = text.substr(0, half), tail = text.substr(half);
  while ((!head.empty() || !tail.empty()) && g.width(f, head + dots + tail) > width) {
    if (head.size() >= tail.size())
      dropLast(head);
    else
      dropFirst(tail);
  }
  return head + dots + tail;
}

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
  fd->SetTitle(uiWide(title).c_str());
  IShellItem *startItem = nullptr;
  if (!start.empty() &&
      SUCCEEDED(SHCreateItemFromParsingName(uiWide(start.c_str()).c_str(), NULL, IID_PPV_ARGS(&startItem)))) {
    fd->SetFolder(startItem);
    startItem->Release();
  }
  bool ok = false;
  if (SUCCEEDED(fd->Show(hwnd))) {
    IShellItem *item = nullptr;
    if (SUCCEEDED(fd->GetResult(&item))) {
      PWSTR p = nullptr;
      if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
        char buf[4096] = {0};
        WideCharToMultiByte(CP_UTF8, 0, p, -1, buf, sizeof buf, NULL, NULL);
        *out = buf;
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

// Shows a short message over a window.
void tell(HWND hwnd, const std::string &msg) {
#ifdef _WIN32
  MessageBoxW(hwnd, uiWide(msg.c_str()).c_str(), L"AAFugo", MB_OK);
#else
    MessageBox(hwnd, msg.c_str(), "AAFugo", MB_OK);
#endif
}

// Opens a folder in the Finder or the Explorer, without a shell in between.
void openFolder(const std::string &path) {
#ifdef _WIN32
  ShellExecuteW(NULL, L"open", uiWide(path.c_str()).c_str(), NULL, NULL, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
    const char *tool = "/usr/bin/open";
#else
    const char *tool = "xdg-open";
#endif
    char *argv[] = {(char *)tool, (char *)path.c_str(), nullptr};
    pid_t pid;
    if (posix_spawnp(&pid, tool, nullptr, nullptr, argv, environ) == 0) waitpid(pid, nullptr, 0);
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
  const double L = 24, mid = 32;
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
std::string Window::updateText(std::string *hint) {
  std::string v = updTag;
  if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
  double prog = 0;
  std::string path, err;
  int dl = updateDownloadState(&prog, &path, &err);
  bool direct = !updateAssetUrl().empty();  // an installer for this system on GitHub
  if (dl == 1) {
    *hint = "AAFugo " + v + " is coming from GitHub into " + updateFolder() + ".";
    return prog >= 0 ? fmt("Downloading %s \xe2\x80\xa6 %d%%", v.c_str(), (int)(prog * 100 + 0.5))
                     : "Downloading " + v + " \xe2\x80\xa6";
  }
  if (dl == 2) {
    *hint =
        "AAFugo " + v + " is in " + updateFolder() + ". Click to install it (quit REAPER first). Right-click for more.";
    return v + " downloaded";
  }
  if (dl == 3) {
    *hint = "AAFugo " + v + " could not be downloaded (" + err + "). Click to try again.";
    return "Download failed";
  }
  *hint = direct ? "AAFugo " + v +
                       " is out. Click to download and install it. Right-click: download only, the download folder, "
                       "what's new."
                 : "AAFugo " + v + " is out. Click to open the download page.";
  return v + " is out";
}

// Draws the footer: the version on the left, and on the right the note about a newer AAFugo (a light red dot that
// blinks), dmajorsound.com and the dmajorsound mark.
void Window::paintFooter(const Gfx &g) {
  const double t = footerTop(), b = H, mid = (t + b) / 2;
  g.fill(0, t, W, t + 1, kLine);
  const std::string ver = "V " AAFUGO_VERSION_STRING " \xc2\xb7 developed with AI assistance";
  g.text(fTiny, kMute, ver, 24, t, W / 2, b, DT_LEFT);

  // Errors in AAFugo's log, next to the version: red with a blinking dot when one is serious, else quiet grey text
  // that does not distract. A click saves or sends the log.
  // Bernd's choice (2026-12-14, commit f88cf7a): at first every error blinked; now only a crash, an export that was
  // not written or an unexpected error does.
  if (logErrors > 0) {
    double x = 24 + g.width(fTiny, ver) + 18;
    std::string note = fmt("%d error%s \xc2\xb7 Log", logErrors, logErrors == 1 ? "" : "s");
    const COLORREF dot = RGB(0xF0, 0x6E, 0x6E);
    if (!logSerious)
      x -= 13;  // no dot
    else if (blinkOn)
      g.disc(x + 3.5, mid, 3.5, dot);
    else
      g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, dot, kFace);
    g.text(fTiny, logSerious ? kRed : kMute, note, x + 13, t, x + 13 + g.width(fTiny, note) + 4, b, DT_LEFT);
    addHit(g, x - 4, t + 4, x + 17 + g.width(fTiny, note), b - 4, H_LOG, 0,
           logSerious ? "AAFugo ran into a serious problem. Click to save the log as a file or to send it to "
                        "support@dmajorsound.com."
                      : "Something did not work (see the log). Click to save the log or to send it to "
                        "support@dmajorsound.com.");
  }
  int left = drawDmajorLogo(g.dc, g.X(W - 24), g.Y(mid), g.S(13), kMute, kMute, fTiny);
  double right = (left - g.ox) / g.s - 14;
  if (updTag.empty()) return;
  std::string hint, note = updateText(&hint);
  double tw = g.width(fTiny, note), x = right - tw - 13;
  const COLORREF dot = RGB(0xF0, 0x6E, 0x6E);
  double prog = 0;
  int dl = updateDownloadState(&prog, nullptr, nullptr);
  if (dl == 1 || dl == 2)  // downloading: a ring that fills up; there: a full dot, no more blinking
    g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, dot, dl == 2 || prog >= 0.5 ? dot : kFace);
  else if (blinkOn)
    g.disc(x + 3.5, mid, 3.5, dot);
  else
    g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, dot, kFace);
  g.text(fTiny, kRed, note, x + 13, t, right + 6, b, DT_LEFT);
  addHit(g, x - 4, t + 4, right + 4, b - 4, H_UPDATE, 0, hint);
}

// Draws the look menu under the AAFugo mark: System, Dark and Light, each with a word about it.
void Window::paintLookMenu(const Gfx &g) {
  static const char *names[3] = {"System", "Dark", "Light"};
  static const char *tips[3] = {"Follows the colors of your REAPER theme.", "AAFugo's own dark look.",
                                "A white interface."};
  const double l = 18, r = l + 300, t = 56, rh = 44, b = t + 12 + 3 * rh;
  g.rfill(l, t + 3, r + 2, b + 5, 12, mixColor(kFace, RGB(0, 0, 0), darkTheme() ? 0.40 : 0.08));  // a soft shadow
  g.rbox(l, t, r, b, 12, kEdge, kFace);
  addHit(g, l, t, r, b, H_LOOK_BG, 0, "");
  for (int i = 0; i < 3; i++) {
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

// A click on the update note: download and install (or install what is there, or try again). Without an installer
// for this system it opens the release page.
void Window::updateClick() {
  std::string path;
  int dl = updateDownloadState(nullptr, &path, nullptr);
  if (updateAssetUrl().empty())
    openWebPage(updUrl);
  else if (dl == 2)
    openInstaller(path);
  else if (dl != 1) {
    updateDownloadStart(true);
    SetTimer(hwnd, kDlTimer, 300, NULL);
  }
}

// Adds an item at the end of a popup menu, greyed out when not `enabled`.
static void addMenuItem(HMENU m, int id, const char *text, bool enabled) {
#ifdef _WIN32
  AppendMenuW(m, MF_STRING | (enabled ? 0 : MF_GRAYED), id, uiWide(text).c_str());
#else
    // SWELL has no AppendMenu: the item is inserted at the end.
    MENUITEMINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    mi.fMask = MIIM_TYPE | MIIM_ID | MIIM_STATE;
    mi.fType = MFT_STRING;
    mi.fState = enabled ? MFS_ENABLED : MFS_GRAYED;
    mi.wID = (UINT)id;
    mi.dwTypeData = (char *)text;
    InsertMenuItem(m, GetMenuItemCount(m), TRUE, &mi);
#endif
}

// A click on the log note: save the log as a file, send it to support, or show where it is. Saving or sending
// takes the note away until the next error.
void Window::logMenu(POINT screen) {
  HMENU m = CreatePopupMenu();
  addMenuItem(m, 1, "Save log\xe2\x80\xa6", true);
  addMenuItem(m, 2, "Send to support\xe2\x80\xa6", true);
#ifdef _WIN32
  addMenuItem(m, 3, "Show log in Explorer", true);
#else
    addMenuItem(m, 3, "Show log in Finder", true);
#endif
  int cmd = TrackPopupMenu(m, TPM_NONOTIFY | TPM_RETURNCMD, screen.x, screen.y, 0, hwnd, NULL);
  DestroyMenu(m);
  if (cmd == 1) {
    std::string dir;
    if (!pickFolder(hwnd, "AAFugo: choose where the log is saved", updateFolder(), &dir)) return;
    std::string copy = logSaveCopy(dir);
    if (copy.empty()) {
      tell(hwnd, "The log could not be saved in " + dir + ".");
      return;
    }
    revealInFileBrowser(copy);
  } else if (cmd == 2) {
    // A copy goes into the download folder and is shown next to the new mail, so it can be dragged in.
    std::string copy = logSaveCopy(updateFolder());
    if (copy.empty()) copy = logPath();
    revealInFileBrowser(copy);
    logOpenSupportMail(copy);
  } else if (cmd == 3)
    revealInFileBrowser(logPath());
  if (cmd == 1 || cmd == 2) {
    logAcknowledge();
    logErrors = logSerious = 0;
  }
}

// A right-click on the update note: download and install, download only, the download folder and the release page.
void Window::updateMenu(POINT screen) {
  std::string path;
  int dl = updateDownloadState(nullptr, &path, nullptr);
  bool direct = !updateAssetUrl().empty();
  HMENU m = CreatePopupMenu();
  auto add = [&](int id, const char *text, bool enabled) { addMenuItem(m, id, text, enabled); };
  if (dl == 2) {
    add(3, "Install now", true);
#ifdef _WIN32
    add(4, "Show in Explorer", true);
#else
      add(4, "Show in Finder", true);
#endif
  } else {
    add(1, "Download and install", direct && dl != 1);
    add(2, "Download only (install later)", direct && dl != 1);
  }
  add(5, "Download to\xe2\x80\xa6", dl != 1);
  add(6, "What's new (release page)", true);
  int cmd = TrackPopupMenu(m, TPM_NONOTIFY | TPM_RETURNCMD, screen.x, screen.y, 0, hwnd, NULL);
  DestroyMenu(m);
  menuTick = GetTickCount();
  if (cmd == 1 || cmd == 2) {
    updateDownloadStart(cmd == 1);
    SetTimer(hwnd, kDlTimer, 300, NULL);
  } else if (cmd == 3)
    openInstaller(path);
  else if (cmd == 4)
    revealInFileBrowser(path);
  else if (cmd == 5) {
    std::string p;
    if (pickFolder(hwnd, "AAFugo: choose where updates are downloaded to", updateFolder(), &p))
      setUpdateFolder(p, true);
  } else if (cmd == 6)
    openWebPage(updUrl);
}

// A click: the look menu and the update note are handled here, everything else by the window.
void Window::click(int x, int y) {
  const Hit *h = hitAt(x, y);

  // An open look menu closes first, unless the click picks a look.
  if (lookMenu && (!h || (h->id != H_LOOK && h->id != H_LOOK_PICK && h->id != H_LOOK_BG))) {
    lookMenu = false;
    redraw();
    return;
  }
  if (!h) return;
  Hit copy = *h;  // the window may repaint (and refill the list) while it handles the click
  if (copy.id == H_LOOK)
    lookMenu = !lookMenu;
  else if (copy.id == H_LOOK_PICK) {
    static const char *keys[3] = {"system", "dark", "light"};
    setThemeMode(copy.idx);
    if (saveLook) saveLook(keys[themeMode()]);
    lookMenu = false;
    InvalidateRect(hwnd, NULL, TRUE);
    onLookChanged();
  } else if (copy.id == H_UPDATE)
    updateClick();
  else if (copy.id == H_LOG) {
    POINT p = {copy.r.left, copy.r.top};
    ClientToScreen(hwnd, &p);
    logMenu(p);
  } else if (copy.id != H_LOOK_BG)
    onClick(copy);
  redraw();
}

// The mouse moved: remember what it is over (for the hover tints and the hint) and repaint when that changed.
void Window::hover(int x, int y) {
  const Hit *h = hitAt(x, y);
  int id = h ? h->id : H_NONE, idx = h ? h->idx : -1;
  std::string t = h ? h->tip : "";
  if (id == hoverId && idx == hoverIdx && t == tip) return;
  hoverId = id;
  hoverIdx = idx;
  tip = t;
  redraw();
}

// The window's message handler: setup, painting, the mouse, the keys and the timers.
INT_PTR Window::handle(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_INITDIALOG: {
      hwnd = h;
#ifdef _WIN32
      // Windows: size the window for the screen's DPI and center it over REAPER.
      base = scale = windowDpi(hwnd) / 96.0;
      RECT want = {0, 0, (LONG)std::lround(W * base), (LONG)std::lround(H * base)};
      AdjustWindowRectEx(&want, (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE), FALSE,
                         (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE));
      int w = want.right - want.left, ht = want.bottom - want.top;
      RECT pr;
      HWND par = GetParent(hwnd);
      if (par && GetWindowRect(par, &pr))
        SetWindowPos(hwnd, NULL, std::max((int)pr.left, (int)(pr.left + pr.right - w) / 2),
                     std::max((int)pr.top, (int)(pr.top + pr.bottom - ht) / 2), w, ht, SWP_NOZORDER);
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
      SetTimer(hwnd, kUpdTimer, 1000, NULL);  // is there a newer AAFugo?
      logErrors = logErrorCount();            // errors in the log show in the footer,
      logSerious = logSeriousCount();         // and blink only when one is serious
      if (logSerious) SetTimer(hwnd, kBlinkTimer, 700, NULL);
      return 0;  // the focus is set by the window
    }

    case WM_TIMER:
      if (wp == kUpdTimer) {
        std::string tag, url;
        int u = updateCheckState(&tag, &url);
        if (u == 1) {
          updTag = tag;
          updUrl = url;
          SetTimer(hwnd, kBlinkTimer, 700, NULL);
          redraw();
        }
        if (u != 0 || ++updPolls > 20) KillTimer(hwnd, kUpdTimer);
      } else if (wp == kBlinkTimer) {
        blinkOn = !blinkOn;
        redraw();
      } else if (wp == kDlTimer) {
        if (updateDownloadState(nullptr, nullptr, nullptr) != 1) {  // there, or failed: no more polling or blinking
          KillTimer(hwnd, kDlTimer);
          if (!logSerious) KillTimer(hwnd, kBlinkTimer);  // a serious log note keeps blinking
          blinkOn = true;
        }
        redraw();
      }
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

    case WM_PAINT: {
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
      return 0;
    }

    case WM_MOUSEMOVE:
      hover((short)LOWORD(lp), (short)HIWORD(lp));
      return 0;

    case WM_LBUTTONDOWN:
      click((short)LOWORD(lp), (short)HIWORD(lp));
      return 0;

    case WM_MOUSEWHEEL: {
      POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
      ScreenToClient(hwnd, &p);
      onWheel((short)HIWORD(wp), p.x, p.y);
      redraw();
      return 0;
    }

    case WM_RBUTTONUP:
    case WM_CONTEXTMENU: {
      // A right-click on the update note opens its menu.
      if (GetTickCount() - menuTick < 600) return 0;
      POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
      if (msg == WM_CONTEXTMENU) {
        if (p.x == -1 && p.y == -1) return 0;
        ScreenToClient(hwnd, &p);
      }
      const Hit *hit = hitAt(p.x, p.y);
      if (hit && hit->id == H_UPDATE && !updTag.empty()) {
        ClientToScreen(hwnd, &p);
        updateMenu(p);
        redraw();
      }
      return 0;
    }

    case WM_COMMAND:
      if (onCommand(LOWORD(wp), HIWORD(wp))) return 0;
      if (LOWORD(wp) == IDOK) onReturn();
      if (LOWORD(wp) == IDCANCEL) {  // Esc closes the look menu first, then the window
        if (lookMenu) {
          lookMenu = false;
          redraw();
        } else
          onEscape();
      }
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
      KillTimer(hwnd, kUpdTimer);
      KillTimer(hwnd, kBlinkTimer);
      KillTimer(hwnd, kDlTimer);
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
  DialogBoxIndirectParamW(g_uiModule, &dt.t, parent, (DLGPROC)windowProc, (LPARAM)this);
#else
    DialogBoxParam(g_uiModule, MAKEINTRESOURCE(IDD_AAFUGO_WINDOW), parent, windowProc, (LPARAM)this);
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
  if (state.find("update") != std::string::npos) updTag = "v0.3.1";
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
