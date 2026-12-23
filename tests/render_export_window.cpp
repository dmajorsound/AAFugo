// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Renders the export window to SVG without REAPER, to check the layout (the same way OLAAF checks its windows).
// SWELL's drawing functions are replaced by stand-ins that write SVG elements, and the text is measured with
// Mulish's real advance widths, so the picture lines up like the real window.
//   render_export_window <session.rpp> <output.svg> [light|dark] [state] [export|terminal|pass]
// `state` is passed on to the window's paint test: "menu", "update", "hover:<id>", "pt" (Pro Tools), "dp"
// (DAWproject), "linked", "asis". The last argument picks the window: the export window (the default), the terminal
// or the boarding pass. Build it on Linux with tools/render_export_window.sh.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../src/core/session.h"
#include "../src/ext/boarding_pass.h"
#include "../src/ext/export_dialog.h"
#include "../src/ext/terminal.h"
#include "../src/ext/theme.h"

#undef min
#undef max

using namespace aafugo;

// A font, pen or brush as the stand-ins hand them out: what kind it is, its color and, for fonts, the size.
struct Font {
  int h;
  bool bold;
  bool mono = false;
};
struct Obj {
  int kind;
  int col;
  Font f;
};

// The SVG being written, and the text color, font, pen and brush currently selected.
static std::string svg;
static int curText = 0;
static Font curFont{13, false};
static int curPen = 0;
static int curBrush = 0;
static int clipN = 0;

// An SVG color, and text escaped for SVG.
static std::string hex(int c) {
  char b[8];
  snprintf(b, 8, "#%06x", c & 0xffffff);
  return b;
}
static std::string esc(const char *s) {
  std::string o;
  for (; *s; s++) {
    if (*s == '&')
      o += "&amp;";
    else if (*s == '<')
      o += "&lt;";
    else if (*s == '>')
      o += "&gt;";
    else
      o += *s;
  }
  return o;
}

// Stand-ins for SWELL's drawing functions: they create objects, select them and write shapes and text as SVG.
static HBRUSH mBrush(int c) {
  Obj *o = new Obj{1, c, {}};
  return (HBRUSH)o;
}
static int penW = 1, curPenW = 1;
static HPEN mPen(int, int w, int c) {
  Obj *o = new Obj{2, c, {w, false}};
  return (HPEN)o;
}
static HFONT mFont(int h, int, int, int, int w, char, char, char, char, char, char, char, char, const char *face) {
  Obj *o = new Obj{
      3,
      0,
      {h < 0 ? -h : h, w >= 700, face && (strstr(face, "Mono") || strstr(face, "Menlo") || strstr(face, "Consolas"))}};
  return (HFONT)o;
}
// The font families the SVG names; AAFUGO_FONT and AAFUGO_MONO override them.
static std::string famSans() {
  const char *e = getenv("AAFUGO_FONT");
  return e ? e : "Mulish OLAAF, sans-serif";
}
static std::string famMono() {
  const char *e = getenv("AAFUGO_MONO");
  return e ? e : "Red Hat Mono OLAAF, monospace";
}
static HGDIOBJ mSelect(HDC, HGDIOBJ g) {
  Obj *o = (Obj *)g;
  if (o && o->kind == 3) curFont = o->f;
  if (o && o->kind == 2) {
    curPen = o->col;
    curPenW = o->f.h;
  }
  if (o && o->kind == 1) curBrush = o->col;
  return g;
}
static void mDelete(HGDIOBJ) {}
static void mFill(HDC, const RECT *r, HBRUSH b) {
  Obj *o = (Obj *)b;
  char t[256];
  snprintf(t, 256, "<rect x='%d' y='%d' width='%d' height='%d' fill='%s'/>\n", r->left, r->top, r->right - r->left,
           r->bottom - r->top, hex(o->col).c_str());
  svg += t;
}
static int mx, my;
static void mMove(HDC, int x, int y, POINT *) {
  mx = x;
  my = y;
}
static void mLine(HDC, int x, int y) {
  char t[256];
  snprintf(t, 256, "<line x1='%d' y1='%d' x2='%d' y2='%d' stroke='%s' stroke-width='%d' stroke-linecap='square'/>\n",
           mx, my, x, y, hex(curPen).c_str(), curPenW);
  svg += t;
  mx = x;
  my = y;
}
static void mTextColor(HDC, int c) {
  curText = c;
}
static void mBk(HDC, int) {}

// Mulish advance widths (1/1000 em) for ASCII, regular and bold, so the stand-in measures like the real fonts.
static const short kSansR[95] = {261, 228, 392, 600, 600, 937, 670, 221,  318, 318, 454, 600, 228, 428, 228, 286,
                                 600, 600, 600, 600, 600, 600, 600, 600,  600, 600, 228, 228, 600, 600, 600, 447,
                                 969, 735, 680, 684, 747, 588, 562, 731,  766, 259, 329, 633, 545, 858, 747, 772,
                                 651, 772, 692, 623, 604, 730, 698, 1112, 652, 607, 596, 317, 286, 317, 600, 505,
                                 500, 600, 600, 495, 600, 544, 338, 603,  585, 238, 238, 515, 238, 878, 585, 571,
                                 600, 600, 363, 496, 350, 577, 531, 869,  534, 531, 518, 355, 264, 355, 600};
static const short kSansB[95] = {267, 237, 417, 600, 600, 943, 678, 231,  335, 335, 456, 600, 237, 433, 237, 299,
                                 600, 600, 600, 600, 600, 600, 600, 600,  600, 600, 237, 237, 600, 600, 600, 455,
                                 967, 742, 685, 684, 754, 591, 567, 735,  770, 270, 344, 648, 552, 864, 750, 779,
                                 658, 779, 697, 633, 611, 735, 708, 1116, 661, 617, 601, 334, 299, 334, 600, 505,
                                 500, 609, 609, 499, 609, 546, 351, 612,  593, 249, 248, 531, 248, 888, 593, 581,
                                 609, 609, 376, 498, 363, 586, 537, 875,  541, 536, 522, 371, 272, 371, 600};
// Returns the width of a UTF-8 text in the selected font. Characters outside ASCII and the mono font count 0.6 em.
static int textWidth(const char *buf) {
  double w = 0;
  for (const unsigned char *p = (const unsigned char *)buf; *p; p++) {
    if ((*p & 0xC0) == 0x80) continue;  // UTF-8 continuation
    int c = *p;
    double a = curFont.mono ? 600 : (c >= 32 && c < 127 ? (curFont.bold ? kSansB : kSansR)[c - 32] : 600);
    w += a * curFont.h / 1000.0;
  }
  return (int)std::ceil(w);
}

// DrawText: measures with DT_CALCRECT, otherwise writes the text clipped to its rectangle.
static int mDraw(HDC, const char *buf, int, RECT *r, int align) {
  if (align & DT_CALCRECT) {
    r->right = r->left + textWidth(buf);
    r->bottom = r->top + curFont.h;
    return curFont.h;
  }
  char t[1024];
  const char *anchor = (align & DT_CENTER) ? "middle" : (align & DT_RIGHT) ? "end" : "start";
  int x = (align & DT_CENTER) ? (r->left + r->right) / 2 : (align & DT_RIGHT) ? r->right : r->left;
  clipN++;
  snprintf(
      t, 1024,
      "<clipPath id='c%d'><rect x='%d' y='%d' width='%d' height='%d'/></clipPath><text clip-path='url(#c%d)' x='%d' "
      "y='%d' font-family='%s' font-size='%d' font-weight='%s' fill='%s' text-anchor='%s' dominant-baseline='%s'>",
      clipN, r->left, r->top, r->right - r->left, r->bottom - r->top, clipN, x,
      (align & DT_VCENTER) ? (int)std::lround((r->top + r->bottom) / 2.0 + curFont.h * 0.36)
                           : r->top + (int)(curFont.h * 0.95),
      (curFont.mono ? famMono() : famSans()).c_str(), curFont.h, curFont.bold ? "bold" : "normal", hex(curText).c_str(),
      anchor, "alphabetic");
  svg += t;
  svg += esc(buf);
  svg += "</text>\n";
  return 0;
}
static void mPoly(HDC, POINT *p, int n) {
  svg += "<polygon points='";
  char t[32];
  for (int i = 0; i < n; i++) {
    snprintf(t, 32, "%d,%d ", p[i].x, p[i].y);
    svg += t;
  }
  svg += "' fill='" + hex(curBrush) + "'/>\n";
}
static BOOL mTm(HDC, TEXTMETRIC *tm) {
  tm->tmHeight = (int)(curFont.h * 1.2);
  tm->tmInternalLeading = tm->tmHeight - curFont.h;
  tm->tmAscent = (int)(curFont.h * 0.95);
  tm->tmDescent = tm->tmHeight - tm->tmAscent;
  return 1;
}
// The window's size: the design size, twice over, so the shapes come out smooth.
static const int kZoom = 2;
static void mClient(HWND, RECT *r) {
  r->left = r->top = 0;
  r->right = 880 * kZoom;
  r->bottom = 664 * kZoom;
}
static BOOL mPt(const RECT *r, POINT p) {
  return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}

// Empties the picture (the window is painted twice when the mouse is over a control).
static void clearSvg() {
  svg.clear();
  clipN = 0;
}

// Reads the session, fills the window's choices the way the extension does, paints it and writes the SVG.
int main(int argc, char **argv) {
  if (argc < 3) {
    printf("usage: render_export_window <session.rpp> <output.svg> [light|dark] [state]\n");
    return 1;
  }
  CreateSolidBrush = mBrush;
  CreatePen = mPen;
  CreateFont = mFont;
  SelectObject = mSelect;
  DeleteObject = mDelete;
  SWELL_FillRect = mFill;
  MoveToEx = mMove;
  SWELL_LineTo = mLine;
  SetTextColor = mTextColor;
  SetBkMode = mBk;
  SWELL_DrawText = mDraw;
  GetClientRect = mClient;
  SWELL_PtInRect = mPt;
  SWELL_Polygon = mPoly;
  GetTextMetrics = mTm;

  // The session and the choices, as main.cpp fills them in.
  Session s = loadRpp(argv[1]);
  std::string state = argc > 4 ? argv[4] : "";
  ExportChoice c;
  c.target = state.find("pt") != std::string::npos   ? kTargetProTools
             : state.find("dp") != std::string::npos ? kTargetDawProject
             : state.find("dv") != std::string::npos ? kTargetResolve
                                                     : kTargetNuendo;
  // The names come from the session file, so a long session name can be tried out in the pictures.
  std::string file = std::filesystem::u8path(argv[1]).filename().u8string();
  std::string stem = std::filesystem::u8path(argv[1]).stem().u8string();
  c.sessionLine = file + " \xc2\xb7 48 kHz \xc2\xb7 30 fps \xc2\xb7 " + s.tc(0);
  c.nonAudioLine = s.nonaudio.empty() ? "" : "1 video item stays in REAPER, not exported.";
  c.names[0] = stem + "_ProTools";
  c.names[1] = c.names[2] = stem + "_Nuendo-Cubase";
  c.names[3] = stem + "_Resolve";
  c.folder = "/Users/bernd/Documents/REAPER/03 - SpottingDemo/AAFugo export";
  c.hasVideo = true;
  c.videoInfo = "SpottingDemo_Picture.mp4 \xc2\xb7 18 MB";
  c.linked = state.find("linked") != std::string::npos;
  c.render = state.find("asis") == std::string::npos;
  for (auto &t : s.tracks) {
    ExportTrack et;
    et.name = t.name;
    if (t.color.size() == 7) et.color = (uint32_t)std::stoul(t.color.substr(1), nullptr, 16);
    et.items = (int)t.clips.size();
    et.depth = t.depth;
    et.isFolder = t.isFolder;
    c.tracks.push_back(et);
    for (auto &cl : t.clips)
      if (!cl.needsRender.empty() && !cl.muted) c.renderItems++;
  }
  if (c.tracks.size() > 3) c.tracks[3].include = false;
  c.folderLevels = folderLevelsText(s);
  setThemeMode(argc > 3 && !strcmp(argv[3], "dark") ? 1 : 2);

  svg.clear();
  std::string which = argc > 5 ? argv[5] : "export";
  if (which == "terminal") {
    // The terminal, filled in the way main.cpp does.
    TerminalInfo t;
    t.target = c.target;
    t.sessionLine = c.sessionLine;
    t.passenger = stem;
    t.gate = s.tc(0);
    t.seat = "48 kHz \xc2\xb7 30 fps";
    int items = 0;
    for (auto &tr : s.tracks) items += (int)tr.clips.size();
    t.luggage = std::to_string(s.tracks.size()) + " tracks \xc2\xb7 " + std::to_string(items) + " items";
    t.length = "4:03";
    t.carryOn = c.videoInfo;
    for (auto &f : s.findings) t.notes.push_back({f.level, f.title, f.detail});
    terminalPaintTest(t, (HDC)1, state.c_str(), clearSvg);
  } else if (which == "pass") {
    // The boarding pass after a linked Pro Tools export of the session (the numbers aafugo-cli gives for it).
    BoardingInfo b;
    b.target = c.target;
    b.sessionLine = c.sessionLine;
    b.passenger = c.names[c.target] + (c.target == kTargetDawProject ? ".dawproject" : ".aaf");
    b.gate = s.tc(0);
    b.seat = "48 kHz \xc2\xb7 30 fps";
    b.travelClass = c.target == kTargetDawProject ? "DAWproject" : c.linked ? "Linked BWF" : "Embedded";
    b.flight = flightNumber(c.target);
    b.folder = c.folder;
    b.onBoard = {{22, "tracks"}, {89, "clips"}, {99, "fades"}, {8, "crossfades"}, {56, "clip gains"}};
    b.baggage = {{b.passenger, c.linked ? "AAF \xc2\xb7 1.2 MB" : "AAF \xc2\xb7 412 MB"}};
    if (c.linked) b.baggage.push_back({c.names[c.target] + " Audio Files/", "118 BWF \xc2\xb7 404 MB"});
    b.baggage.push_back({c.names[c.target] + "_Guide.wav", "Guide mix \xc2\xb7 4:03"});
    b.baggage.push_back({"SpottingDemo_Picture.mp4", "Reference video \xc2\xb7 18 MB"});
    b.notes = {"Stereo guide mix on top, as long as the video.", "Pan on 12 tracks, automated on 2.",
               "Volume automation on 3 tracks.", "Video copied along, it starts at 00:00:00:00."};
    boardingPassPaintTest(b, (HDC)1, state.c_str(), clearSvg);
  } else
    exportDialogPaintTest(c, (HDC)1, state.c_str(), clearSvg);
  std::string out = "<svg xmlns='http://www.w3.org/2000/svg' width='" + std::to_string(880 * kZoom) + "' height='" +
                    std::to_string(664 * kZoom) + "' viewBox='0 0 " + std::to_string(880 * kZoom) + " " +
                    std::to_string(664 * kZoom) + "'>\n" + svg + "</svg>\n";
  FILE *f = fopen(argv[2], "wb");
  if (!f) return 1;
  fwrite(out.data(), 1, out.size(), f);
  fclose(f);
  return 0;
}

// The update check lives in update.cpp, which talks to the network: stand-ins for the test picture.
namespace aafugo {
int updateCheckState(std::string *, std::string *) {
  return 2;
}
void openWebPage(const std::string &) {}
std::string updateAssetUrl() {
  return "https://github.com/dmajorsound/AAFugo/releases/download/v0.3.1/AAFUGO-0.3.1-mac.dmg";
}
std::string updateFolder() {
  return "/Users/bernd/Downloads";
}
void setUpdateFolder(const std::string &, bool) {}
void updateDownloadStart(bool) {}
int updateDownloadState(double *progress, std::string *path, std::string *error) {
  if (progress) *progress = 0;
  if (path) *path = "";
  if (error) *error = "";
  return 0;
}
void openInstaller(const std::string &) {}
void revealInFileBrowser(const std::string &) {}
}  // namespace aafugo
