// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The boarding pass (see boarding_pass.h). It is an AAFugo window (see ui_kit.h): the top bar, the footer, the look
// menu and the update note come from there. This file paints the pass: the main part with the flight, the facts, what
// is on board and the notes, and the stub with the baggage, the stamp and a bar code.

#include "boarding_pass.h"

#include <algorithm>
#include <ctime>

#include "ui_kit.h"

#undef min
#undef max

namespace aafugo {
namespace {

using namespace ui;

// Short names for the current look's colors.
#define kFace (theme().face)
#define kPanel (theme().panel)
#define kLine (theme().line)
#define kEdge (theme().edge)
#define kInk (theme().ink)
#define kMute (theme().mute)
#define kBlue (theme().blue)
#define kBlueLine (theme().blueLine)
#define kOnBlue (theme().onBlue)

// Every position below is in layout pixels of the 880 x 664 design.
const double kL = 24, kR = 856;
const double kCardT = 80, kCardB = 566;  // the pass
const double kBandH = 34;                // the blue band on top of it
const double kStubL = 616;               // where the stub is torn off
const double kML = 44, kMR = 596;        // the main part's inner margins
const double kSL = 636, kSR = 836;       // the stub's inner margins
const double kActT = 590, kActB = 618;   // the row with Show in Finder and Done
const int kMaxFiles = 4, kMaxNotes = 4;

// What a clickable area of this window does (the shared ones are in ui_kit.h).
enum HitId { H_SHOW = 1, H_DONE, H_FILE };

// The three-letter code and the name of each destination.
const char *const kCodes[kTargetCount] = {"PTX", "OTH", "DAW", "DVR"};
const char *const kNames[kTargetCount] = {"Pro Tools", "Others (Nuendo, Audition, Logic)", "DAWproject",
                                          "DaVinci Resolve"};

// Today as "14 DEC".
std::string dateText() {
  static const char *months[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  std::time_t now = std::time(nullptr);
  std::tm *t = std::localtime(&now);
  return t ? fmt("%02d %s", t->tm_mday, months[t->tm_mon % 12]) : "";
}

// The boarding pass window.
class BoardingWindow : public Window {
 public:
  explicit BoardingWindow(BoardingInfo &info) : b(info) {
    title = "AAFugo \xe2\x80\x93 Boarding pass";
    saveLook = b.saveLook;
  }

 private:
  BoardingInfo &b;

  int target() const { return std::max(0, std::min(kTargetCount - 1, b.target)); }
  std::string topCaption() override { return "Export finished"; }
  std::string topRight() override { return b.sessionLine; }

  void paintBody(const Gfx &g) override {
    paintCard(g);
    paintMain(g);
    paintStub(g);
    paintActions(g);
  }

  // A fact: its name in small capitals and its value in mono under it.
  void fact(const Gfx &g, const char *name, const std::string &value, double x, double y, double r, HFONT f) {
    g.text(fCaps, kMute, name, x, y, r, y + 14, DT_LEFT);
    // A value too long for its place is shortened in the middle (the end of a file name stays readable).
    std::string v = value.empty() ? "\xe2\x80\x93" : value;
    std::string shown = fitText(g, f, v, r - x, true);
    g.text(f, kInk, shown, x, y + 16, r + 4, y + 34, DT_LEFT);
    if (shown != v) addHit(g, x, y + 14, r, y + 34, H_NONE, 0, v);
  }

  // Draws the pass itself: the card, the blue band, the tear line with its two notches.
  void paintCard(const Gfx &g) {
    g.rbox(kL, kCardT, kR, kCardB, 14, kEdge, kPanel);
    g.rfill(kL, kCardT, kR, kCardT + kBandH, 14, kBlue);
    g.fill(kL, kCardT + kBandH / 2, kR, kCardT + kBandH, kBlue);
    g.dashes(kStubL, kCardT + kBandH + 10, kStubL, kCardB - 12, 5, 4, kEdge, 1.5);

    // The notches: half circles cut out of the card where it is torn.
    for (double y : {kCardT, kCardB}) {
      g.disc(kStubL, y, 11, kEdge);
      g.disc(kStubL, y, 10, kFace);
      if (y == kCardT)
        g.fill(kStubL - 12, y - 12, kStubL + 12, y, kFace);
      else
        g.fill(kStubL - 12, y + 1, kStubL + 12, y + 13, kFace);
    }
  }

  // Draws the main part: the band's words, from REAPER to the destination, the facts, what is on board and the notes.
  void paintMain(const Gfx &g) {
    const double bt = kCardT, bb = kCardT + kBandH;
    g.text(fCaps, kOnBlue, "BOARDING PASS", kML, bt, kML + 200, bb, DT_LEFT);
    g.text(fMono, kOnBlue, "FLIGHT " + b.flight + " \xc2\xb7 " + dateText(), kML + 200, bt, kMR, bb, DT_RIGHT);

    // From RPR to the destination, with a dashed route and a paper plane in the middle.
    const double ft = bb + 14;
    g.text(fCaps, kMute, "FROM", kML, ft, kML + 100, ft + 14, DT_LEFT);
    g.text(fMonoBig, kInk, "RPR", kML, ft + 14, kML + 120, ft + 56, DT_LEFT);
    g.text(fSmall, kMute, "REAPER", kML, ft + 56, kML + 120, ft + 72, DT_LEFT);
    g.text(fCaps, kMute, "TO", kMR - 160, ft, kMR, ft + 14, DT_RIGHT);
    g.text(fMonoBig, kInk, kCodes[target()], kMR - 160, ft + 14, kMR, ft + 56, DT_RIGHT);
    g.text(fSmall, kMute, kNames[target()], kMR - 200, ft + 56, kMR, ft + 72, DT_RIGHT);
    const double ry = ft + 36, cx = (kML + kMR) / 2;
    g.dashes(kML + 110, ry, cx - 22, ry, 6, 5, kBlueLine, 2);
    g.dashes(cx + 22, ry, kMR - 110, ry, 6, 5, kBlueLine, 2);
    auto P = [&](double px, double py) { return std::make_pair(cx - 13 + px * 1.1, ry - 13 + py * 1.1); };
    g.poly({P(22, 3), P(2, 11), P(9, 13.5)}, kBlue);
    g.poly({P(22, 3), P(9, 13.5), P(12, 21)}, kBlueLine);

    // The facts, in two rows.
    const double r1 = ft + 90, r2 = r1 + 46;
    fact(g, "PASSENGER \xc2\xb7 FILE", b.passenger, kML, r1, kMR - 150, fMono);
    fact(g, "CLASS", b.travelClass, kMR - 140, r1, kMR, fMono);
    fact(g, "GATE \xc2\xb7 START TC", b.gate, kML, r2, kML + 180, fMono);
    fact(g, "SEAT", b.seat, kML + 190, r2, kMR - 150, fMono);
    fact(g, "FLIGHT", b.flight, kMR - 140, r2, kMR, fMono);
    g.fill(kL + 12, r2 + 46, kStubL - 12, r2 + 47, kLine);

    // What is on board: up to five numbers with their names.
    const double ot = r2 + 58;
    g.text(fCaps, kMute, "ON BOARD", kML, ot, kMR, ot + 14, DT_LEFT);
    double cw = (kMR - kML) / 5;
    for (size_t i = 0; i < b.onBoard.size() && i < 5; i++) {
      double x = kML + i * cw;
      g.text(fMonoBig, kInk, fmt("%d", b.onBoard[i].first), x, ot + 16, x + cw - 8, ot + 56, DT_LEFT);
      g.text(fSmall, kMute, b.onBoard[i].second, x, ot + 56, x + cw - 8, ot + 72, DT_LEFT);
    }
    g.fill(kL + 12, ot + 84, kStubL - 12, ot + 85, kLine);

    // The notes about the export, one line each.
    const double nt = ot + 96;
    g.text(fCaps, kMute, "NOTES", kML, nt, kMR, nt + 14, DT_LEFT);
    for (size_t i = 0; i < b.notes.size() && (int)i < kMaxNotes; i++) {
      double y = nt + 18 + i * 22;
      g.disc(kML + 3, y + 11, 3, kBlue);
      g.text(fSmall, kInk, b.notes[i], kML + 14, y, kMR, y + 22, DT_LEFT);
    }
    if (b.notes.empty()) g.text(fSmall, kMute, "Nothing to note.", kML, nt + 18, kMR, nt + 40, DT_LEFT);
  }

  // Draws the stub: the route, the baggage (the files written), the stamp and a bar code.
  void paintStub(const Gfx &g) {
    std::string route = std::string("RPR \xe2\x86\x92 ") + kCodes[target()];
    g.text(fMono, kOnBlue, route, kSL, kCardT, kSR, kCardT + kBandH, DT_RIGHT);

    const double bt = kCardT + kBandH + 14;
    g.text(fCaps, kMute, "BAGGAGE", kSL, bt, kSR, bt + 14, DT_LEFT);
    for (size_t i = 0; i < b.baggage.size() && (int)i < kMaxFiles; i++) {
      double y = bt + 20 + i * 38;
      // A long file name is shortened in its middle, so the end that tells the files apart ("_Guide.wav") stays.
      g.text(fMonoSmall, kInk, fitText(g, fMonoSmall, b.baggage[i].name, kSR - kSL, true), kSL, y, kSR + 4, y + 17,
             DT_LEFT);
      g.text(fTiny, kMute, b.baggage[i].what, kSL, y + 17, kSR, y + 32, DT_LEFT);
      addHit(g, kSL - 4, y, kSR, y + 32, H_FILE, (int)i, b.baggage[i].name + " \xc2\xb7 " + b.baggage[i].what);
    }
    if ((int)b.baggage.size() > kMaxFiles)
      g.text(fTiny, kMute, fmt("and %d more files", (int)b.baggage.size() - kMaxFiles), kSL, bt + 20 + kMaxFiles * 38,
             kSR, bt + 34 + kMaxFiles * 38, DT_LEFT);

    // The stamp: two rings and a check mark, with what it means under it.
    // Why "Written · on its way" (0.3, 2026-12-14, commit ebc8734): the design planned a "Verified" stamp, but
    // AAFugo does not read the export back and compare it yet, so the stamp only says what is true. "Verified" stays
    // on the list for when the read-back exists.
    const double cx = (kSL + kSR) / 2, cy = 398;
    g.ring(cx, cy, 50, 4, kBlue);
    g.ring(cx, cy, 42, 1.5, kBlue);
    g.line({{cx - 19, cy + 1}, {cx - 6, cy + 14}, {cx + 19, cy - 12}}, kBlue, 7);
    g.text(fCaps, kBlue, "WRITTEN \xc2\xb7 ON ITS WAY", kSL, cy + 56, kSR, cy + 72, DT_CENTER);

    // A bar code, just for the look.
    static const int bars[] = {3, 1, 2, 1, 1, 3, 2, 1, 3, 1, 2, 2, 1, 3, 1, 1, 2, 3, 1, 2,
                               1, 3, 2, 1, 1, 2, 3, 1, 2, 1, 3, 1, 2, 1, 1, 3, 2, 1, 2, 3};
    double x = kSL;
    for (int i = 0; i < 40 && x < kSR; i++) {
      if (i % 2 == 0) g.fill(x, kCardB - 52, x + bars[i] * 1.6, kCardB - 18, kInk);
      x += bars[i] * 1.6 + 1.6;
    }
  }

  // Draws the row with the farewell, Show in Finder and Done.
  void paintActions(const Gfx &g) {
    const double pw = std::max(96.0, g.width(fBold, "Done") + 36);
    button(g, kR - pw, kActT, kR, kActB, "Done", H_DONE, "Closes the boarding pass (Return).", true);
#ifdef _WIN32
    const char *show = "Show in Explorer";
#else
    const char *show = "Show in Finder";
#endif
    double sw = g.width(fBody, show) + 36;
    button(g, kR - pw - 10 - sw, kActT, kR - pw - 10, kActB, show, H_SHOW, "Opens the export folder.", false);
    double hr = kR - pw - 26 - sw;
    if (!tip.empty()) {
      std::vector<std::string> lines = fitLines(g, fSmall, tip, hr - kL, 2);
      double y = (kActT + kActB) / 2 - lines.size() * 8.5;
      for (auto &ln : lines) {
        g.text(fSmall, kInk, ln, kL, y, hr, y + 17, DT_LEFT);
        y += 17;
      }
      return;
    }
    g.text(fBold, kInk, "Cheers. Your session is on its way.", kL, kActT - 1, hr, kActT + 17, DT_LEFT);
    g.text(fMonoSmall, kMute, fitPath(g, fMonoSmall, b.folder, hr - kL), kL, kActT + 17, hr, kActB + 1, DT_LEFT);
  }

  void onReturn() override { close(true); }
  void onEscape() override { close(true); }

  void onClick(const Hit &h) override {
    if (h.id == H_SHOW)
      openFolder(b.folder);
    else if (h.id == H_DONE)
      close(true);
  }
};

}  // namespace

// Shows the boarding pass and waits until it is closed (see boarding_pass.h).
void runBoardingPass(HWND parent, BoardingInfo &b) {
  BoardingWindow w(b);
  w.run(parent);
}

#ifdef AAFUGO_DIALOG_TEST
// Paints the boarding pass into `dc` for the test picture (see boarding_pass.h).
void boardingPassPaintTest(BoardingInfo &b, HDC dc, const char *state, void (*clear)()) {
  BoardingWindow w(b);
  w.paintTest(dc, state ? state : "", clear);
}
#endif

}  // namespace aafugo
