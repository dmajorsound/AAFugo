// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export window (see export_dialog.h). Everything in it is drawn by hand, the same way OLAAF draws its windows:
// the layout is designed at a fixed size (kW x kH layout pixels) and zoomed to the window, so it grows with the window
// and stays sharp on every screen. Only the file name is a real text field of the system. Clicks are found through
// the list of clickable areas each paint registers.
//
// On Mac and Linux, SWELL (the Windows-like layer REAPER provides there) builds the empty window from the resource
// below; on Windows an empty dialog template in memory does the same. All text going in and out is UTF-8.

#include "export_dialog.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "fonts.h"
#include "logo.h"
#include "round.h"
#include "theme.h"
#include "update.h"

#ifdef _WIN32
#include <shobjidl.h>
#else
#include "swell-dlggen.h"

#ifndef SWELL_DLG_WS_DEFAULT_SCALING
#define SWELL_DLG_WS_DEFAULT_SCALING 0
#endif
#define IDD_AAFUGO_EXPORT 4801
// SWELL's resource macros are not C++ statements, so clang-format leaves this block as it is.
// clang-format off
SWELL_DEFINE_DIALOG_RESOURCE_BEGIN(IDD_AAFUGO_EXPORT, SWELL_DLG_WS_FLIPPED | SWELL_DLG_WS_NOAUTOSIZE | SWELL_DLG_WS_OPAQUE | SWELL_DLG_WS_RESIZABLE,
                                   "AAFUGO", 880, 664, 1.0)
BEGIN
END
SWELL_DEFINE_DIALOG_RESOURCE_END(IDD_AAFUGO_EXPORT)
// clang-format on

// SWELL keeps a window's user data under the older names; they hold a full pointer there.
#define GetWindowLongPtr GetWindowLong
#define SetWindowLongPtr SetWindowLong
#define GWLP_USERDATA GWL_USERDATA
#endif

#undef min
#undef max

namespace aafugo {

// The extension's module handle (see exportDialogSetInstance).
static HINSTANCE g_module = nullptr;
void exportDialogSetInstance(HINSTANCE module) {
  g_module = module;
}

namespace {

// ---------------------------------------------------------------- layout

// The layout is designed at kW x kH layout pixels; every position below is in layout pixels.
const double kW = 880, kH = 664;
const double kL = 24, kR = kW - 24;  // the left and right margin
const double kTopH = 64;             // the bar with the AAFUGO mark
const double kColL = 460;            // where the right column starts
const double kListT = 202, kRowH = 26;
const int kListRows = 11;                              // track rows the list shows at once
const double kListB = kListT + kListRows * kRowH + 2;  // the list's bottom edge
const double kSaveT = 540, kSaveB = 572;               // the row with the folder and the file name
const double kActT = 586, kActB = 618;                 // the row with Cancel and Export
const double kFootT = 632;                             // the footer
const double kNameL = 624, kNameR = kR;                // the file name box

// The window's timers: the update check, the blinking update dot and the download progress.
const int kUpdTimer = 10, kBlinkTimer = 11, kDlTimer = 12;

// The id of the file name field.
const int IDC_NAMEEDIT = 1001;

// What a clickable area does.
enum HitId {
  H_NONE,
  H_TARGET,     // idx 0 Pro Tools, 1 Nuendo / Cubase
  H_FORMAT,     // idx 0 AAF, 1 DAWproject
  H_MEDIA,      // idx 0 embedded, 1 linked
  H_RENDER,     // idx 0 render first, 1 as they are
  H_GUIDE,      // the guide mix on or off
  H_VIDEO,      // the video copy on or off
  H_TRACK,      // idx: the track's index in the list
  H_ALL,        // every track
  H_NOTRACKS,   // no track
  H_FOLDER,     // the folder box and Choose...
  H_NAME,       // the file name box (puts the cursor into the field)
  H_CANCEL,     //
  H_EXPORT,     //
  H_LOOK,       // the AAFUGO mark: opens the look menu
  H_LOOK_PICK,  // idx 0 System, 1 Dark, 2 Light
  H_LOOK_BG,    // the look menu's background (a click there keeps it open)
  H_UPDATE,     // the note about a newer AAFUGO
};

// A clickable area in device pixels, with what it does, its index and the hint shown while the mouse is over it.
struct Hit {
  RECT r;
  int id;
  int idx;
  std::string tip;
};

// Everything the window knows: the choices, the zoom, the clickable areas, what the mouse is over, the update note
// and the fonts.
struct State {
  ExportChoice *c = nullptr;
  HWND hwnd = nullptr;
  bool accepted = false;
  double scale = 1.0;     // device pixels per layout pixel (screen DPI times the window's zoom)
  double base = 1.0;      // the screen's DPI scale on Windows, 1 on Mac and Linux
  double ox = 0, oy = 0;  // where the zoomed layout starts in the window (it is centered)
  std::vector<Hit> hits;
  int hoverId = H_NONE, hoverIdx = -1;
  std::string tip;  // the hint for what the mouse is over
  bool lookMenu = false;
  int scroll = 0;  // the first track row shown
  HWND nameEdit = nullptr;
  HBRUSH editBrush = nullptr;
  std::string updTag, updUrl;  // a newer AAFUGO on GitHub
  bool blinkOn = true;
  int updPolls = 0;
  DWORD menuTick = 0;  // when the update note's menu closed (its right-click must not open it again)
  HFONT fBody = nullptr, fBold = nullptr, fSmall = nullptr, fTiny = nullptr, fWord = nullptr, fMono = nullptr,
        fMonoSmall = nullptr;
};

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

// The colors of the AAFUGO icon, the same in every look.
const COLORREF kTile = RGB(0x20, 0x21, 0x25), kTileEdge = RGB(0x3A, 0x3B, 0x41), kWhite = RGB(0xFF, 0xFF, 0xFF);

// A printf into a std::string.
template <typename... A>
std::string fmt(const char *f, A... a) {
  char b[512];
  snprintf(b, sizeof b, f, a...);
  return b;
}

// Converts 0xRRGGBB to a Windows COLORREF.
COLORREF rgbToRef(uint32_t c) {
  return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

// Removes spaces at both ends (a name pasted from elsewhere often brings some along).
std::string trim(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
  size_t a = 0;
  while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) a++;
  return s.substr(a);
}

// ---------------------------------------------------------------- fonts

// Creates a UI font (Mulish, or Red Hat Mono with `mono`; both embedded) at a layout size, zoomed for the window.
HFONT makeFont(double px, bool bold, double scale, bool mono = false) {
  return CreateFont(-(int)std::lround(px * scale), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, uiFontFace(mono));
}

// Deletes the window's fonts.
void freeFonts(State *st) {
  HFONT *fs[] = {&st->fBody, &st->fBold, &st->fSmall, &st->fTiny, &st->fWord, &st->fMono, &st->fMonoSmall};
  for (HFONT *f : fs) {
    if (*f) DeleteObject(*f);
    *f = nullptr;
  }
}

// Creates all the window's fonts for the current zoom.
void makeFonts(State *st) {
  double s = st->scale;
  st->fBody = makeFont(13, false, s);
  st->fBold = makeFont(13, true, s);
  st->fSmall = makeFont(12, false, s);
  st->fTiny = makeFont(11, false, s);
  st->fWord = makeFont(24, true, s);
  st->fMono = makeFont(12, false, s, true);
  st->fMonoSmall = makeFont(11, false, s, true);
}

// ---------------------------------------------------------------- drawing in layout pixels

// Drawing in layout pixels: every call zooms by `s` and shifts by the origin, so the painting code never deals with
// device pixels.
struct Gfx {
  HDC dc;
  double s, ox, oy;
  int S(double v) const { return (int)std::lround(v * s); }
  int X(double v) const { return (int)std::lround(v * s + ox); }
  int Y(double v) const { return (int)std::lround(v * s + oy); }
  RECT R(double l, double t, double r, double b) const { return {(LONG)X(l), (LONG)Y(t), (LONG)X(r), (LONG)Y(b)}; }

  // Fills a rectangle.
  void fill(double l, double t, double r, double b, COLORREF c) const {
    RECT rc = R(l, t, r, b);
    HBRUSH br = CreateSolidBrush(c);
    FillRect(dc, &rc, br);
    DeleteObject(br);
  }

  // A rounded rectangle, filled, and one with a 1 px border (smooth on Windows and Mac, see round.h).
  void rfill(double l, double t, double r, double b, double rad, COLORREF c) const {
    uiRoundFill(dc, l * s + ox, t * s + oy, r * s + ox, b * s + oy, rad * s, c);
  }
  void rbox(double l, double t, double r, double b, double rad, COLORREF line, COLORREF in) const {
    rfill(l, t, r, b, rad, line);
    double i = 1.0 / s;  // one device pixel
    rfill(l + i, t + i, r - i, b - i, std::max(0.0, rad - i), in);
  }

  // A filled circle.
  void disc(double cx, double cy, double r, COLORREF c) const { rfill(cx - r, cy - r, cx + r, cy + r, r, c); }

  // A smooth circle line of the given width.
  void ring(double cx, double cy, double r, double width, COLORREF c) const {
    std::vector<double> xy;
    for (int i = 0; i <= 48; i++) {
      double a = i * 3.14159265358979323846 / 24;
      xy.push_back((cx + r * std::cos(a)) * s + ox);
      xy.push_back((cy + r * std::sin(a)) * s + oy);
    }
    uiPolyline(dc, xy.data(), (int)xy.size() / 2, c, width * s);
  }

  // A smooth filled polygon.
  void poly(std::initializer_list<std::pair<double, double>> pts, COLORREF c) const {
    std::vector<double> xy;
    for (auto &p : pts) {
      xy.push_back(p.first * s + ox);
      xy.push_back(p.second * s + oy);
    }
    uiPolyFill(dc, xy.data(), (int)pts.size(), c);
  }

  // One line of text, vertically centered in the rectangle and shortened with "…" when it does not fit.
  void text(HFONT f, COLORREF c, const std::string &str, double l, double t, double r, double b, int align) const {
    HGDIOBJ old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    RECT rc = R(l, t, r, b);
    uiDrawText(dc, str.c_str(), &rc, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
  }

  // Returns the width of a text in layout pixels.
  double width(HFONT f, const std::string &str) const {
    HGDIOBJ old = SelectObject(dc, f);
    RECT rc = {0, 0, 4000, 100};
    uiDrawText(dc, str.c_str(), &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
    return (rc.right - rc.left) / s;
  }

  // The check mark of a 16 x 16 box at x, y: two strokes drawn as smooth polygons, so it sits in the middle on every
  // system.
  void check(double x, double y, COLORREF c) const {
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
};

// Splits a text into at most maxLines lines that fit `width`, breaking at spaces; the last line is shortened with
// "…" when the text does not fit.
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

// Shortens a path in the middle ("/Users/bernd/…/AAFUGO export") until it fits `width`, so its start and its end
// (the folder that matters) stay readable.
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

// ---------------------------------------------------------------- controls

// Registers a clickable area (in layout pixels) with what it does, its index and its hint.
void addHit(State *st, const Gfx &g, double l, double t, double r, double b, int id, int idx, const std::string &tip) {
  st->hits.push_back({g.R(l, t, r, b), id, idx, tip});
}

// True when the mouse is over the area with this id and index.
bool hovered(const State *st, int id, int idx = 0) {
  return st->hoverId == id && st->hoverIdx == idx;
}

// Draws a 16 x 16 check box at x, y, ticked when `on`, quiet when not `enabled`.
void checkBox(const Gfx &g, double x, double y, bool on, bool enabled) {
  if (on) {
    g.rfill(x, y, x + 16, y + 16, 4, enabled ? kBlue : kEdge);
    g.check(x, y, enabled ? kOnBlue : kPanel);
  } else
    g.rbox(x, y, x + 16, y + 16, 4, enabled ? mixColor(kEdge, kInk, 0.25) : kEdge, kPanel);
}

// One choice of a row of choices: its label, its hint, and whether it can be picked.
struct Seg {
  std::string label, tip;
  bool enabled = true;
};

// Draws a row of choices (a pill-shaped groove with one pill per choice, the chosen one blue) from x at height
// t..b, registers each choice under `id` with its index, and returns the row's right edge.
double segments(State *st, const Gfx &g, double x, double t, double b, const std::vector<Seg> &segs, int chosen,
                int id) {
  const double pad = 4, gap = 2;
  double w = 2 * pad - gap;
  std::vector<double> ws;
  for (auto &s : segs) {
    ws.push_back(g.width(chosen == (int)ws.size() ? st->fBold : st->fBody, s.label) + 30);
    w += ws.back() + gap;
  }
  g.rfill(x, t, x + w, b, (b - t) / 2, kSoft);
  double px = x + pad;
  for (size_t i = 0; i < segs.size(); i++) {
    double pl = px, pr = px + ws[i], pt = t + pad, pb = b - pad;
    bool on = (int)i == chosen;
    if (on)
      g.rfill(pl, pt, pr, pb, (pb - pt) / 2, segs[i].enabled ? kBlue : kEdge);
    else if (segs[i].enabled && hovered(st, id, (int)i))
      g.rfill(pl, pt, pr, pb, (pb - pt) / 2, mixColor(kSoft, kInk, 0.07));
    COLORREF ink = on ? (segs[i].enabled ? kOnBlue : kMute) : segs[i].enabled ? kInk : kMute;
    g.text(on ? st->fBold : st->fBody, ink, segs[i].label, pl, pt, pr, pb, DT_CENTER);
    if (segs[i].enabled) addHit(st, g, pl, pt, pr, pb, id, (int)i, segs[i].tip);
    px = pr + gap;
  }
  return x + w;
}

// Draws a pill-shaped button: the blue one when `primary`, else a quiet one with a border.
void button(State *st, const Gfx &g, double l, double t, double r, double b, const std::string &label, int id,
            const std::string &tip, bool primary, bool enabled = true) {
  bool hov = enabled && hovered(st, id);
  double rad = (b - t) / 2;
  if (primary) {
    COLORREF c = enabled ? kBlue : kEdge;
    g.rfill(l, t, r, b, rad, hov ? mixColor(c, kInk, darkTheme() ? 0.10 : 0.14) : c);
    g.text(st->fBold, enabled ? kOnBlue : kMute, label, l, t, r, b, DT_CENTER);
  } else {
    g.rbox(l, t, r, b, rad, kEdge, hov ? kSoft : kPanel);
    g.text(st->fBody, enabled ? kInk : kMute, label, l, t, r, b, DT_CENTER);
  }
  if (enabled) addHit(st, g, l, t, r, b, id, 0, tip);
}

// Draws a check box with its label in bold and a quiet hint underneath, all of it clickable.
void option(State *st, const Gfx &g, double x, double y, double r, const std::string &label, const std::string &hint,
            bool on, bool enabled, int id, const std::string &tip, bool monoHint = false) {
  checkBox(g, x, y + 1, on, enabled);
  g.text(st->fBold, enabled ? kInk : kMute, label, x + 26, y, r, y + 18, DT_LEFT);
  g.text(monoHint ? st->fMono : st->fSmall, kMute, hint, x + 26, y + 20, r, y + 38, DT_LEFT);
  if (enabled) addHit(st, g, x - 4, y - 4, x + 26 + g.width(st->fBold, label) + 8, y + 22, id, 0, tip);
}

// A section's name, in bold.
void label(State *st, const Gfx &g, const std::string &text, double x, double t, double r) {
  g.text(st->fBold, kInk, text, x, t, r, t + 18, DT_LEFT);
}

// ---------------------------------------------------------------- the parts of the window

// Draws the AAFUGO icon as a tile of `size` at x, y: a paper plane with sound circles at its nose taking off over two
// clips, on graphite. Drawn from the icon's 120 x 120 artwork.
void paintIcon(const Gfx &g, double x, double y, double size) {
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

// Returns the right edge of the brand (icon, name and version) at the top left.
double brandRight(State *st, const Gfx &g) {
  return kL + 44 + g.width(st->fWord, "AAFUGO");
}

// Draws the bar on top: the icon and the name (a click opens the look menu), what AAFUGO does, and the session's
// facts on the right.
void paintTop(State *st, const Gfx &g) {
  const double mid = kTopH / 2;
  double wordR = brandRight(st, g);
  if (st->lookMenu || hovered(st, H_LOOK))
    g.rbox(kL - 6, mid - 22, wordR + 8, mid + 22, 8, st->lookMenu ? kBlueLine : kEdge,
           st->lookMenu ? kBlueSoft : kSoft);
  addHit(st, g, kL - 6, mid - 22, wordR + 8, mid + 22, H_LOOK, 0,
         "The look of AAFUGO: System (your REAPER theme), Dark or Light.");
  paintIcon(g, kL, mid - 16, 32);

  // "AAF" in blue, "UGO" in the text color, and the version under it.
  double nx = kL + 44, aw = g.width(st->fWord, "AAF");
  g.text(st->fWord, kBlue, "AAF", nx, mid - 19, nx + aw + 2, mid + 7, DT_LEFT);
  g.text(st->fWord, kInk, "UGO", nx + aw, mid - 19, wordR + 4, mid + 7, DT_LEFT);
  g.text(st->fTiny, kMute, "V " AAFUGO_VERSION_STRING, nx + 1, mid + 6, wordR + 40, mid + 20, DT_LEFT);

  g.text(st->fBody, kMute, "Session Export for REAPER", wordR + 22, mid - 10, kW / 2 + 60, mid + 10, DT_LEFT);
  g.text(st->fMono, kMute, st->c->sessionLine, kW / 2 + 60, mid - 10, kR, mid + 10, DT_RIGHT);
  g.fill(0, kTopH - 1, kW, kTopH, kLine);
}

// Draws the two rows at the top: what the export is for, and its format with a word about it.
void paintTarget(State *st, const Gfx &g) {
  ExportChoice &c = *st->c;
  label(st, g, "Export for", kL, 83, 128);
  segments(st, g, 128, 76, 108,
           {{"Pro Tools", "An AAF that Pro Tools opens: track names up to 31 characters."},
            {"Nuendo / Cubase", "An AAF or a DAWproject for Nuendo and Cubase."}},
           c.target == kTargetProTools ? 0 : 1, H_TARGET);

  label(st, g, "Format", kL, 123, 128);
  std::vector<Seg> formats = {{"AAF", "The AAF format: Pro Tools, Nuendo, Cubase, Resolve and more read it."}};
  if (c.target != kTargetProTools)
    formats.push_back(
        {"DAWproject", "The open DAWproject format: Nuendo and Cubase 14 and later, Studio One, Bitwig."});
  double r = segments(st, g, 128, 116, 148, formats, c.target == kTargetDawProject ? 1 : 0, H_FORMAT);
  const char *hint = c.target == kTargetProTools ? "Clip gain, fades, crossfades, volume and pan. Our reference format."
                     : c.target == kTargetNuendo ? "Full AAF: clip gain, fades, crossfades. Stereo travels as .L / .R."
                                                 : "For Nuendo and Cubase 14 or later. Also Studio One and Bitwig.";
  g.text(st->fSmall, kMute, hint, r + 16, 116, kR, 148, DT_LEFT);
  g.fill(0, 160, kW, 161, kLine);
}

// Counts the tracks that are switched on.
int tracksOn(const ExportChoice &c) {
  int n = 0;
  for (auto &t : c.tracks) n += t.include ? 1 : 0;
  return n;
}

// Draws the track list on the left: one row per track with its check box, color, name and number of items, and the
// line about the non-audio items under it. More tracks than fit scroll with the mouse wheel.
void paintTracks(State *st, const Gfx &g) {
  ExportChoice &c = *st->c;
  const double l = kL, r = kColL - 30;
  label(st, g, "Tracks", l, 176, l + 80);

  // "21 of 22" with All and None on the right.
  double x = r;
  auto link = [&](const char *text, int id, const char *tip) {
    double w = g.width(st->fSmall, text);
    g.text(st->fSmall, hovered(st, id) ? kInk : kBlue, text, x - w, 176, x, 194, DT_LEFT);
    addHit(st, g, x - w - 4, 174, x + 4, 196, id, 0, tip);
    x -= w + 12;
  };
  link("None", H_NOTRACKS, "Switches every track off, so you can pick a few.");
  link("All", H_ALL, "Switches every track on.");
  std::string count = fmt("%d of %d", tracksOn(c), (int)c.tracks.size());
  g.text(st->fSmall, kMute, count, l + 80, 176, x - 4, 194, DT_RIGHT);

  // The box with the rows.
  g.rbox(l, kListT, r, kListB, 10, kEdge, kPanel);
  int n = (int)c.tracks.size();
  st->scroll = std::max(0, std::min(st->scroll, n - kListRows));
  bool scrolls = n > kListRows;
  double rowR = scrolls ? r - 12 : r;
  for (int i = 0; i < kListRows && st->scroll + i < n; i++) {
    int ti = st->scroll + i;
    const ExportTrack &t = c.tracks[(size_t)ti];
    double y = kListT + 1 + i * kRowH;
    if (i > 0) g.fill(l + 10, y, rowR - 10, y + 1, kLine);
    if (hovered(st, H_TRACK, ti)) g.fill(l + 1, y + 1, rowR - 1, y + kRowH, kSoft);
    double ix = l + 12 + std::min(t.depth, 6) * 14;
    checkBox(g, ix, y + 5, t.include, true);
    COLORREF dot = t.color ? rgbToRef(t.color) : kEdge;
    g.disc(ix + 30, y + kRowH / 2, 5, dot);
    std::string items = t.isFolder && t.items == 0 ? "folder" : fmt("%d item%s", t.items, t.items == 1 ? "" : "s");
    double iw = g.width(st->fMonoSmall, items);
    g.text(st->fMonoSmall, kMute, items, rowR - 12 - iw, y, rowR - 12, y + kRowH, DT_RIGHT);
    g.text(t.isFolder ? st->fBold : st->fBody, t.include ? kInk : kMute, t.name, ix + 42, y, rowR - 20 - iw, y + kRowH,
           DT_LEFT);
    addHit(st, g, l + 1, y, rowR, y + kRowH, H_TRACK, ti,
           t.isFolder ? "A folder: the click switches it and every track in it." : "Switches this track on or off.");
  }

  // The scroll bar: a thin thumb that shows where the rows are.
  if (scrolls) {
    double track = kListB - kListT - 12, th = std::max(24.0, track * kListRows / n);
    double ty = kListT + 6 + (track - th) * st->scroll / std::max(1, n - kListRows);
    g.rfill(r - 9, ty, r - 5, ty + th, 2, mixColor(kPanel, kInk, 0.25));
  }

  // The non-audio items stay in REAPER.
  if (!c.nonAudioLine.empty()) g.text(st->fSmall, kMute, c.nonAudioLine, l + 2, kListB + 8, r, kListB + 26, DT_LEFT);
}

// Draws the options on the right: embedded or linked audio, the items that need rendering, the guide mix and the
// video copy. Choices that don't apply to the format are shown quiet, with the reason.
void paintOptions(State *st, const Gfx &g) {
  ExportChoice &c = *st->c;
  const double l = kColL, r = kR;
  bool aaf = c.isAaf();

  // Embedded or linked audio.
  label(st, g, "Audio", l, 176, r);
  segments(st, g, l, 200, 230,
           {{"Embedded", "All audio inside the AAF: one file to send.", aaf},
            {"Linked BWF", "One mono BWF per channel in a folder next to the AAF.", aaf}},
           aaf && c.linked ? 1 : 0, H_MEDIA);
  std::string mediaHint = !aaf       ? "DAWproject always carries its audio inside."
                          : c.linked ? "One mono BWF per channel, in a folder next to the AAF."
                                     : "All audio inside the AAF: one file to send.";
  g.text(st->fSmall, kMute, mediaHint, l, 234, r, 252, DT_LEFT);

  // Items with take FX, pitch or playrate.
  label(st, g, "Items with take FX, pitch or playrate", l, 268, r);
  bool any = c.renderItems > 0;
  segments(st, g, l, 292, 322,
           {{"Render", "REAPER renders them first, so they sound as in your session. The session stays as it is.", any},
            {"As they are", "They go out as their original files, without take FX, pitch or playrate.", any}},
           c.render ? 0 : 1, H_RENDER);
  std::string items = fmt("%d item%s", c.renderItems, c.renderItems == 1 ? "" : "s");
  std::string renderHint = !any       ? "No item has take FX, pitch, playrate or stretch markers."
                           : c.render ? items + " will be rendered first, so they sound exactly as in REAPER."
                                      : items + " go out as their original files, without their effects.";
  g.text(st->fSmall, kMute, renderHint, l, 326, r, 344, DT_LEFT);

  // The guide mix (AAF only) and the video copy.
  std::string guideHint = !aaf         ? "AAF only: the top track of the AAF."
                          : c.hasVideo ? "Stereo master mix on top, exactly as long as the video."
                                       : "Stereo master mix on top, over the whole project (no video).";
  option(st, g, l, 368, r, "Guide mix", guideHint, aaf && c.guide, aaf, H_GUIDE,
         "A stereo mix of your master, as the top track of the AAF and as a WAV next to it.");
  option(st, g, l, 420, r, "Copy the video along", c.hasVideo ? c.videoInfo : "There is no video in this session.",
         c.hasVideo && c.copyVideo, c.hasVideo, H_VIDEO, "Copies the video file into the export folder.", c.hasVideo);
}

// Draws the row with the folder (a click chooses another) and the file name (a real text field over its box).
void paintSave(State *st, const Gfx &g) {
  ExportChoice &c = *st->c;
  g.fill(0, kSaveT - 12, kW, kSaveT - 11, kLine);
  label(st, g, "Save to", kL, kSaveT + 7, 88);
  const double pl = 88, pr = 470;
  g.rbox(pl, kSaveT, pr, kSaveB, 8, hovered(st, H_FOLDER) ? kBlueLine : kEdge, kPanel);
  g.text(st->fMono, kInk, fitPath(g, st->fMono, c.folder, pr - pl - 20), pl + 10, kSaveT, pr - 10, kSaveB, DT_LEFT);
  addHit(st, g, pl, kSaveT, pr, kSaveB, H_FOLDER, 0, "The folder the export goes into. Click to choose another.");
  button(st, g, 478, kSaveT, 566, kSaveB, "Choose\xe2\x80\xa6", H_FOLDER, "Choose the folder for the export.", false);

  label(st, g, "Name", 580, kSaveT + 7, kNameL);
  g.rbox(kNameL, kSaveT, kNameR, kSaveB, 8, kBlue, kPanel);
  double ew = g.width(st->fMono, c.extension());
  g.text(st->fMono, kMute, c.extension(), kNameR - 10 - ew, kSaveT, kNameR - 10, kSaveB, DT_RIGHT);
  addHit(st, g, kNameL, kSaveT, kNameR, kSaveB, H_NAME, 0, "The file name. The extension is added.");
#ifdef AAFUGO_DIALOG_TEST
  // The test picture has no text field: the name is drawn where the field sits.
  g.text(st->fMono, kInk, c.names[c.target], kNameL + 10, kSaveT, kNameR - 14 - ew, kSaveB, DT_LEFT);
#endif
}

// The line that says what will be written: the file, the audio folder, the guide mix and the video.
std::string summary(State *st) {
  ExportChoice &c = *st->c;
  std::string name = trim(st->nameEdit ? uiGetText(st->nameEdit) : c.names[c.target]);
  if (name.empty()) name = "...";
  std::vector<std::string> parts = {name + c.extension()};
  if (c.isAaf() && c.linked) parts.push_back("the folder \"" + name + " Audio Files\"");
  if (c.isAaf() && c.guide) parts.push_back(name + "_Guide.wav");
  if (c.hasVideo && c.copyVideo) parts.push_back("a copy of the video");
  std::string t = "Writes ";
  for (size_t i = 0; i < parts.size(); i++) t += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
  return t + " into this folder.";
}

// Draws the row with the hint (or what will be written), Cancel and Export.
void paintActions(State *st, const Gfx &g) {
  ExportChoice &c = *st->c;
  std::string main = c.isAaf() ? "Export AAF" : "Export DAWproject";
  double pw = std::max(150.0, g.width(st->fBold, main) + 44);
  int on = tracksOn(c);
  button(st, g, kR - pw, kActT, kR, kActB, main, H_EXPORT,
         on ? "Saves the project, checks it (Pre-Flight) and writes the export (Return)." : "Switch on a track first.",
         true, on > 0);
  double cw = g.width(st->fBody, "Cancel") + 36;
  button(st, g, kR - pw - 10 - cw, kActT, kR - pw - 10, kActB, "Cancel", H_CANCEL, "Closes the window (Esc).", false);

  // The hint for what the mouse is over, else the summary (one or two lines).
  double hr = kR - pw - 26 - cw;
  bool tip = !st->tip.empty();
  std::vector<std::string> lines = fitLines(g, st->fSmall, tip ? st->tip : summary(st), hr - kL, 2);
  double y = (kActT + kActB) / 2 - lines.size() * 8.5;
  for (auto &ln : lines) {
    g.text(st->fSmall, tip ? kInk : kMute, ln, kL, y, hr, y + 17, DT_LEFT);
    y += 17;
  }
}

// The update note's text: "0.3 is out", or the state of its download.
std::string updateText(State *st, std::string *tip) {
  std::string v = st->updTag;
  if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
  double prog = 0;
  std::string path, err;
  int dl = updateDownloadState(&prog, &path, &err);
  bool direct = !updateAssetUrl().empty();  // an installer for this system on GitHub
  if (dl == 1) {
    *tip = "AAFUGO " + v + " is coming from GitHub into " + updateFolder() + ".";
    return prog >= 0 ? fmt("Downloading %s \xe2\x80\xa6 %d%%", v.c_str(), (int)(prog * 100 + 0.5))
                     : "Downloading " + v + " \xe2\x80\xa6";
  }
  if (dl == 2) {
    *tip =
        "AAFUGO " + v + " is in " + updateFolder() + ". Click to install it (quit REAPER first). Right-click for more.";
    return v + " downloaded";
  }
  if (dl == 3) {
    *tip = "AAFUGO " + v + " could not be downloaded (" + err + "). Click to try again.";
    return "Download failed";
  }
  *tip = direct ? "AAFUGO " + v +
                      " is out. Click to download and install it. Right-click: download only, the download folder, "
                      "what's new."
                : "AAFUGO " + v + " is out. Click to open the download page.";
  return v + " is out";
}

// Draws the footer: the version on the left, and on the right the note about a newer AAFUGO (a light red dot that
// blinks), dmajorsound.com and the dmajorsound mark.
void paintFooter(State *st, const Gfx &g) {
  g.fill(0, kFootT, kW, kFootT + 1, kLine);
  const double t = kFootT + 1, b = kH, mid = (t + b) / 2;
  g.text(st->fTiny, kMute, "V " AAFUGO_VERSION_STRING " \xc2\xb7 developed with AI assistance", kL, t, kW / 2, b,
         DT_LEFT);
  int left = drawDmajorLogo(g.dc, g.X(kR), g.Y(mid), g.S(13), kMute, kMute, st->fTiny);
  double right = (left - g.ox) / g.s - 14;
  if (st->updTag.empty()) return;
  std::string tip, note = updateText(st, &tip);
  double tw = g.width(st->fTiny, note), x = right - tw - 13;
  const COLORREF dot = RGB(0xF0, 0x6E, 0x6E);
  double prog = 0;
  int dl = updateDownloadState(&prog, nullptr, nullptr);
  if (dl == 1 || dl == 2)  // downloading: a ring that fills up; there: a full dot, no more blinking
    g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, dot, dl == 2 || prog >= 0.5 ? dot : kFace);
  else if (st->blinkOn)
    g.disc(x + 3.5, mid, 3.5, dot);
  else
    g.rbox(x, mid - 3.5, x + 7, mid + 3.5, 3.5, dot, kFace);
  g.text(st->fTiny, kRed, note, x + 13, t, right + 6, b, DT_LEFT);
  addHit(st, g, x - 4, t + 4, right + 4, b - 4, H_UPDATE, 0, tip);
}

// Draws the look menu under the AAFUGO mark: System, Dark and Light, each with a word about it.
void paintLookMenu(State *st, const Gfx &g) {
  static const char *names[3] = {"System", "Dark", "Light"};
  static const char *tips[3] = {"Follows the colors of your REAPER theme.", "AAFUGO's own dark look.",
                                "A white interface."};
  const double l = kL - 6, r = l + 300, t = kTopH - 8, rh = 44, b = t + 12 + 3 * rh;
  g.rfill(l, t + 3, r + 2, b + 5, 12, mixColor(kFace, RGB(0, 0, 0), darkTheme() ? 0.40 : 0.08));  // a soft shadow
  g.rbox(l, t, r, b, 12, kEdge, kFace);
  addHit(st, g, l, t, r, b, H_LOOK_BG, 0, "");
  for (int i = 0; i < 3; i++) {
    double y = t + 6 + i * rh;
    bool cur = themeMode() == i;
    if (cur || hovered(st, H_LOOK_PICK, i)) g.rfill(l + 6, y, r - 6, y + rh, 10, cur ? kBlueSoft : kSoft);
    g.text(st->fBold, kInk, names[i], l + 16, y + 5, r - 10, y + 23, DT_LEFT);
    g.text(st->fSmall, kMute, tips[i], l + 16, y + 22, r - 10, y + 40, DT_LEFT);
    addHit(st, g, l + 6, y, r - 6, y + rh, H_LOOK_PICK, i, tips[i]);
  }
}

// Paints the whole window.
void paint(State *st, HDC dc) {
  Gfx g{dc, st->scale, st->ox, st->oy};
  st->hits.clear();
  RECT cr;
  GetClientRect(st->hwnd, &cr);
  HBRUSH br = CreateSolidBrush(kFace);
  FillRect(dc, &cr, br);
  DeleteObject(br);
  paintTop(st, g);
  paintTarget(st, g);
  paintTracks(st, g);
  paintOptions(st, g);
  paintSave(st, g);
  paintActions(st, g);
  paintFooter(st, g);
  if (st->lookMenu) paintLookMenu(st, g);  // over everything
}

// ---------------------------------------------------------------- zoom

#ifdef _WIN32
// Returns the DPI of the monitor the window is on (Windows 10 1607 and later), else the system DPI.
UINT windowDpi(HWND h) {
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

// Places the file name field over its box, inset so the box's rounded border shows around it.
void placeNameEdit(State *st) {
  if (!st->nameEdit) return;
  Gfx g{nullptr, st->scale, st->ox, st->oy};
  double fh = 18;  // the field's height: one line of the mono font
  double t = (kSaveT + kSaveB - fh) / 2;
  RECT r = g.R(kNameL + 9, t, kNameR - 90, t + fh);
  SetWindowPos(st->nameEdit, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

// Works out the zoom and the centered origin for the window's size, and makes new fonts when the zoom changed.
void relayout(State *st) {
  RECT cr;
  GetClientRect(st->hwnd, &cr);
  double zoom = std::max(0.5, std::min(cr.right / (kW * st->base), cr.bottom / (kH * st->base)));
  double scale = st->base * zoom;
  st->ox = std::max(0.0, std::floor((cr.right - kW * scale) / 2));
  st->oy = std::max(0.0, std::floor((cr.bottom - kH * scale) / 2));
  if (std::fabs(scale - st->scale) > 1e-6 || !st->fBody) {
    st->scale = scale;
    freeFonts(st);
    makeFonts(st);
    if (st->nameEdit) SendMessage(st->nameEdit, WM_SETFONT, (WPARAM)st->fMono, 0);
  }
  placeNameEdit(st);
}

// ---------------------------------------------------------------- input

// Returns the clickable area under device x, y (the last one painted wins, so menus come first), or nullptr.
const Hit *hitAt(State *st, int x, int y) {
  for (auto it = st->hits.rbegin(); it != st->hits.rend(); ++it) {
    POINT p = {x, y};
    if (PtInRect(&it->r, p)) return &*it;
  }
  return nullptr;
}

// Shows a short message over the window.
void tell(HWND hwnd, const std::string &msg) {
#ifdef _WIN32
  MessageBoxW(hwnd, uiWide(msg.c_str()).c_str(), L"AAFUGO", MB_OK);
#else
    MessageBox(hwnd, msg.c_str(), "AAFUGO", MB_OK);
#endif
}

// Lets the user pick a folder, starting at `start`. Returns false when they cancel.
bool pickFolder(HWND hwnd, const std::string &start, std::string *out) {
#ifdef _WIN32
  // The modern Windows folder picker (the file dialog in folder mode).
  IFileOpenDialog *fd = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fd)))) return false;
  DWORD opts = 0;
  fd->GetOptions(&opts);
  fd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
  fd->SetTitle(L"Export folder");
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
    if (!BrowseForDirectory("Export folder", start.c_str(), b.data(), (int)b.size())) return false;
    *out = b.data();
    return !out->empty();
#endif
}

// Switches to another target. The file name typed for the old one is kept for it, and the new one's comes back.
void setTarget(State *st, int target) {
  ExportChoice &c = *st->c;
  if (target == c.target) return;
  if (st->nameEdit) c.names[c.target] = uiGetText(st->nameEdit);
  c.target = target;
  if (st->nameEdit) uiSetText(st->nameEdit, c.names[c.target].c_str());
}

// Switches a track on or off; a folder takes every track inside it along.
void toggleTrack(ExportChoice &c, int i) {
  if (i < 0 || i >= (int)c.tracks.size()) return;
  bool on = !c.tracks[(size_t)i].include;
  c.tracks[(size_t)i].include = on;
  if (c.tracks[(size_t)i].isFolder)
    for (size_t k = (size_t)i + 1; k < c.tracks.size() && c.tracks[k].depth > c.tracks[(size_t)i].depth; k++)
      c.tracks[k].include = on;
}

// Reads the file name back and checks the choices. Returns false (after telling the user why) when the folder is
// empty, the file name can't be used as one or no track is switched on.
bool readBack(State *st) {
  ExportChoice &c = *st->c;
  std::string name = trim(st->nameEdit ? uiGetText(st->nameEdit) : c.names[c.target]);

  // A name typed with its extension is fine: the extension is taken off again.
  std::string ext = c.extension();
  if (name.size() > ext.size() && name.compare(name.size() - ext.size(), ext.size(), ext) == 0)
    name.erase(name.size() - ext.size());

  if (trim(c.folder).empty()) {
    tell(st->hwnd, "Choose a folder for the export.");
    return false;
  }
  if (name.empty()) {
    tell(st->hwnd, "Type a file name for the export.");
    return false;
  }
  // These characters are not allowed in file names on Windows, and "/" and ":" not on the Mac.
  if (name.find_first_of("/\\:*?\"<>|") != std::string::npos || name[0] == '.') {
    tell(st->hwnd, "The file name can't contain / \\ : * ? \" < > | or start with a dot.");
    return false;
  }
  if (!tracksOn(c)) {
    tell(st->hwnd, "Switch on at least one track.");
    return false;
  }
  c.folder = trim(c.folder);
  c.names[c.target] = c.name = name;
  return true;
}

// Closes the window, as Export (after the checks) or as Cancel.
void finish(State *st, bool ok) {
  if (ok && !readBack(st)) return;
  st->accepted = ok;
  EndDialog(st->hwnd, ok ? 1 : 0);
}

// Picks another look: it changes at once and is kept for next time.
void pickLook(State *st, int m) {
  static const char *keys[3] = {"system", "dark", "light"};
  setThemeMode(m);
  if (st->c->saveLook) st->c->saveLook(keys[themeMode()]);
  st->lookMenu = false;
  if (st->nameEdit) InvalidateRect(st->nameEdit, NULL, TRUE);
}

// A click on the update note: download and install (or install what is there, or try again). Without an installer
// for this system it opens the release page.
void updateClick(State *st) {
  std::string path;
  int dl = updateDownloadState(nullptr, &path, nullptr);
  if (updateAssetUrl().empty())
    openWebPage(st->updUrl);
  else if (dl == 2)
    openInstaller(path);
  else if (dl != 1) {
    updateDownloadStart(true);
    SetTimer(st->hwnd, kDlTimer, 300, NULL);
  }
}

// A right-click on the update note: download and install, download only, the download folder and the release page.
void updateMenu(State *st, POINT screen) {
  std::string path;
  int dl = updateDownloadState(nullptr, &path, nullptr);
  bool direct = !updateAssetUrl().empty();
  HMENU m = CreatePopupMenu();
  auto add = [&](int id, const char *text, bool enabled) {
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
  };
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
  int cmd = TrackPopupMenu(m, TPM_NONOTIFY | TPM_RETURNCMD, screen.x, screen.y, 0, st->hwnd, NULL);
  DestroyMenu(m);
  st->menuTick = GetTickCount();
  if (cmd == 1 || cmd == 2) {
    updateDownloadStart(cmd == 1);
    SetTimer(st->hwnd, kDlTimer, 300, NULL);
  } else if (cmd == 3)
    openInstaller(path);
  else if (cmd == 4)
    revealInFileBrowser(path);
  else if (cmd == 5) {
    std::string p;
    if (pickFolder(st->hwnd, updateFolder(), &p)) setUpdateFolder(p, true);
  } else if (cmd == 6)
    openWebPage(st->updUrl);
}

// A click: whatever the area under the mouse does.
void click(State *st, int x, int y) {
  ExportChoice &c = *st->c;
  const Hit *h = hitAt(st, x, y);

  // An open look menu closes first, unless the click picks a look.
  if (st->lookMenu && (!h || (h->id != H_LOOK && h->id != H_LOOK_PICK && h->id != H_LOOK_BG))) {
    st->lookMenu = false;
    InvalidateRect(st->hwnd, NULL, FALSE);
    return;
  }
  if (!h) return;
  switch (h->id) {
    case H_TARGET:
      setTarget(st, h->idx == 0 ? kTargetProTools : c.target == kTargetDawProject ? kTargetDawProject : kTargetNuendo);
      break;
    case H_FORMAT:
      setTarget(st, h->idx == 1 ? kTargetDawProject : c.target == kTargetProTools ? kTargetProTools : kTargetNuendo);
      break;
    case H_MEDIA:
      c.linked = h->idx == 1;
      break;
    case H_RENDER:
      c.render = h->idx == 0;
      break;
    case H_GUIDE:
      c.guide = !c.guide;
      break;
    case H_VIDEO:
      c.copyVideo = !c.copyVideo;
      break;
    case H_TRACK:
      toggleTrack(c, h->idx);
      break;
    case H_ALL:
    case H_NOTRACKS:
      for (auto &t : c.tracks) t.include = h->id == H_ALL;
      break;
    case H_FOLDER: {
      std::string picked;
      if (pickFolder(st->hwnd, c.folder, &picked)) c.folder = picked;
      break;
    }
    case H_NAME:
      if (st->nameEdit) SetFocus(st->nameEdit);
      break;
    case H_CANCEL:
      finish(st, false);
      return;
    case H_EXPORT:
      finish(st, true);
      return;
    case H_LOOK:
      st->lookMenu = !st->lookMenu;
      break;
    case H_LOOK_PICK:
      pickLook(st, h->idx);
      break;
    case H_UPDATE:
      updateClick(st);
      break;
  }
  InvalidateRect(st->hwnd, NULL, FALSE);
}

// The mouse moved: remember what it is over (for the hover tints and the hint) and repaint when that changed.
void hover(State *st, int x, int y) {
  const Hit *h = hitAt(st, x, y);
  int id = h ? h->id : H_NONE, idx = h ? h->idx : -1;
  std::string tip = h ? h->tip : "";
  if (id == st->hoverId && idx == st->hoverIdx && tip == st->tip) return;
  st->hoverId = id;
  st->hoverIdx = idx;
  st->tip = tip;
  InvalidateRect(st->hwnd, NULL, FALSE);
}

// ---------------------------------------------------------------- the window procedure

// The window's message handler: setup, painting, the mouse, the keys and the timers. The state travels in through
// lParam at the start and is kept in the window's user data.
INT_PTR CALLBACK dialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  State *st = (State *)GetWindowLongPtr(hwnd, GWLP_USERDATA);
  if (!st && msg != WM_INITDIALOG) return 0;
  switch (msg) {
    case WM_INITDIALOG: {
      st = (State *)lp;
      SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)st);
      st->hwnd = hwnd;
#ifdef _WIN32
      // Windows: size the window for the screen's DPI and center it over REAPER.
      st->base = st->scale = windowDpi(hwnd) / 96.0;
      RECT want = {0, 0, (LONG)std::lround(kW * st->base), (LONG)std::lround(kH * st->base)};
      AdjustWindowRectEx(&want, (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE), FALSE,
                         (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE));
      int w = want.right - want.left, h = want.bottom - want.top;
      RECT pr;
      HWND par = GetParent(hwnd);
      if (par && GetWindowRect(par, &pr))
        SetWindowPos(hwnd, NULL, std::max((int)pr.left, (int)(pr.left + pr.right - w) / 2),
                     std::max((int)pr.top, (int)(pr.top + pr.bottom - h) / 2), w, h, SWP_NOZORDER);
      st->nameEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10,
                                     hwnd, (HMENU)(INT_PTR)IDC_NAMEEDIT, NULL, NULL);
#else
        SWELL_MakeSetCurParms(1.0f, 1.0f, 0, 0, hwnd, false, false);
        st->nameEdit = SWELL_MakeEditField(IDC_NAMEEDIT, 0, 0, 10, 10, ES_AUTOHSCROLL);
        SWELL_MakeSetCurParms(1.0f, 1.0f, 0, 0, NULL, false, false);
        if (st->nameEdit) ShowWindow(st->nameEdit, SW_SHOW);
#endif
      uiSetText(hwnd, "AAFUGO \xe2\x80\x93 Session Export for REAPER");
      relayout(st);
      if (st->nameEdit) {
        uiSetText(st->nameEdit, st->c->names[st->c->target].c_str());
        SetFocus(st->nameEdit);
        SendMessage(st->nameEdit, EM_SETSEL, 0, -1);
      }
      SetTimer(hwnd, kUpdTimer, 1000, NULL);  // is there a newer AAFUGO?
      return 0;                               // the focus is set by hand
    }

    case WM_TIMER:
      if (wp == kUpdTimer) {
        std::string tag, url;
        int u = updateCheckState(&tag, &url);
        if (u == 1) {
          st->updTag = tag;
          st->updUrl = url;
          SetTimer(hwnd, kBlinkTimer, 700, NULL);
          InvalidateRect(hwnd, NULL, FALSE);
        }
        if (u != 0 || ++st->updPolls > 20) KillTimer(hwnd, kUpdTimer);
      } else if (wp == kBlinkTimer) {
        st->blinkOn = !st->blinkOn;
        InvalidateRect(hwnd, NULL, FALSE);
      } else if (wp == kDlTimer) {
        if (updateDownloadState(nullptr, nullptr, nullptr) != 1) {  // there, or failed: no more polling or blinking
          KillTimer(hwnd, kDlTimer);
          KillTimer(hwnd, kBlinkTimer);
          st->blinkOn = true;
        }
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;

    case WM_ERASEBKGND:
      return 1;

    case WM_SIZE:
      relayout(st);
      InvalidateRect(hwnd, NULL, FALSE);
      return 0;

    case WM_GETMINMAXINFO: {
      MINMAXINFO *mm = (MINMAXINFO *)lp;
      mm->ptMinTrackSize.x = (LONG)(kW * st->base * 0.7);
      mm->ptMinTrackSize.y = (LONG)(kH * st->base * 0.7);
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
      paint(st, mem);
      BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old);
      DeleteObject(bmp);
      DeleteDC(mem);
#else
        paint(st, dc);
#endif
      EndPaint(hwnd, &ps);
      return 0;
    }

    case WM_MOUSEMOVE:
      hover(st, (short)LOWORD(lp), (short)HIWORD(lp));
      return 0;

    case WM_LBUTTONDOWN:
      click(st, (short)LOWORD(lp), (short)HIWORD(lp));
      return 0;

    case WM_MOUSEWHEEL: {
      // The wheel scrolls the track list, three rows at a time.
      int delta = (short)HIWORD(wp);
      st->scroll += delta > 0 ? -3 : 3;
      if (st->scroll < 0) st->scroll = 0;  // the bottom end is kept when painting
      InvalidateRect(hwnd, NULL, FALSE);
      return 0;
    }

    case WM_RBUTTONUP:
    case WM_CONTEXTMENU: {
      // A right-click on the update note opens its menu.
      if (GetTickCount() - st->menuTick < 600) return 0;
      POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
      if (msg == WM_CONTEXTMENU) {
        if (p.x == -1 && p.y == -1) return 0;
        ScreenToClient(hwnd, &p);
      }
      const Hit *h = hitAt(st, p.x, p.y);
      if (h && h->id == H_UPDATE && !st->updTag.empty()) {
        ClientToScreen(hwnd, &p);
        updateMenu(st, p);
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;
    }

    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case IDC_NAMEEDIT:
          // The summary names the file: it follows what is typed.
          if (HIWORD(wp) == EN_CHANGE) InvalidateRect(hwnd, NULL, FALSE);
          return 0;
        case IDOK:
          finish(st, true);
          return 0;     // Return
        case IDCANCEL:  // Esc closes the look menu first, then the window
          if (st->lookMenu) {
            st->lookMenu = false;
            InvalidateRect(hwnd, NULL, FALSE);
          } else
            finish(st, false);
          return 0;
      }
      return 0;

#ifdef _WIN32
    case WM_CTLCOLOREDIT: {
      // The file name field in the window's colors.
      if (st->editBrush) DeleteObject(st->editBrush);
      st->editBrush = CreateSolidBrush(kPanel);
      SetTextColor((HDC)wp, kInk);
      SetBkColor((HDC)wp, kPanel);
      return (INT_PTR)st->editBrush;
    }
#endif

    case WM_CLOSE:
      finish(st, false);
      return 0;

    case WM_DESTROY:
      KillTimer(hwnd, kUpdTimer);
      KillTimer(hwnd, kBlinkTimer);
      KillTimer(hwnd, kDlTimer);
      if (st->editBrush) DeleteObject(st->editBrush);
      st->editBrush = nullptr;
      freeFonts(st);
      return 0;
  }
  return 0;
}

#ifdef _WIN32
// Windows: an empty dialog template in memory, so no resource file is needed.
struct DlgTemplate {
  DLGTEMPLATE t;
  WORD menu, cls;
  WCHAR title[8];
};
#endif

}  // namespace

// Shows the export window and waits until it is closed (see export_dialog.h).
bool runExportDialog(HWND parent, ExportChoice &c) {
  State st;
  st.c = &c;
#ifdef _WIN32
  DlgTemplate dt;
  memset(&dt, 0, sizeof(dt));
  dt.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | DS_MODALFRAME;
  dt.t.cx = 440;
  dt.t.cy = 330;
  wcscpy(dt.title, L"AAFUGO");
  DialogBoxIndirectParamW(g_module, &dt.t, parent, (DLGPROC)dialogProc, (LPARAM)&st);
#else
    DialogBoxParam(g_module, MAKEINTRESOURCE(IDD_AAFUGO_EXPORT), parent, dialogProc, (LPARAM)&st);
#endif
  if (!st.accepted) c.name = c.names[c.target];
  return st.accepted;
}

#ifdef AAFUGO_DIALOG_TEST
// Paints the window into `dc` for the test picture (see export_dialog.h).
void exportDialogPaintTest(ExportChoice &c, HDC dc, const char *state, void (*clear)()) {
  State st;
  st.c = &c;
  st.hwnd = (HWND)1;
  relayout(&st);
  std::string s = state ? state : "";
  if (s.find("menu") != std::string::npos) st.lookMenu = true;
  if (s.find("update") != std::string::npos) st.updTag = "v0.3.1";
  paint(&st, dc);  // once to know where everything is
  size_t hp = s.find("hover:");
  if (hp != std::string::npos) {
    int id = atoi(s.c_str() + hp + 6);
    for (auto &hit : st.hits)
      if (hit.id == id) {
        st.hoverId = hit.id;
        st.hoverIdx = hit.idx;
        st.tip = hit.tip;
        break;
      }
  }
  clear();
  paint(&st, dc);
  freeFonts(&st);
}
#endif

}  // namespace aafugo
