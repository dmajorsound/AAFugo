// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The terminal (see terminal.h). It is an AAFugo window (see ui_kit.h): the top bar, the footer, the look menu and the
// update note come from there. This file paints the departures board, the session's facts and the announcements.
//
// The board is dark in every look, like a real one: white letters on flaps for the destination, blue for the time and
// the gate, green for the flight that is boarding.
// Why blue (Bernd, 2026-12-14, commit 5bb2721): the first board had amber letters; Bernd wanted no orange text and
// blue instead.
//
// The terminal is Bernd's request (2026-12-14, commit ebc8734): a start window for every export, with the Pre-Flight
// notes as its announcements. It replaced the Pre-Flight message box of 0.2.

#include "terminal.h"

#include <algorithm>
#include <ctime>

#include "ui_kit.h"

#undef min
#undef max

namespace aafugo {
namespace {

using namespace ui;

// Short names for the current look's colors.
#define kPanel (theme().panel)
#define kSoft (theme().soft)
#define kLine (theme().line)
#define kEdge (theme().edge)
#define kInk (theme().ink)
#define kMute (theme().mute)
#define kBlue (theme().blue)
#define kRed (theme().red)
#define kAmber (theme().amber)
#define kGreen (theme().green)

// The board's own colors, the same in every look.
const COLORREF kBoard = RGB(0x16, 0x17, 0x1A), kBoardEdge = RGB(0x2C, 0x2E, 0x34), kBoardRow = RGB(0x22, 0x25, 0x2B),
               kBoardHover = RGB(0x1C, 0x1E, 0x22), kFlap = RGB(0x2A, 0x2D, 0x33), kFlapCut = RGB(0x12, 0x13, 0x15),
               kBoardText = RGB(0xF2, 0xF3, 0xF5), kBoardMute = RGB(0x8A, 0x8D, 0x96),
               kBoardBlue = RGB(0x6F, 0xAE, 0xEC), kBoardGreen = RGB(0x6F, 0xD0, 0x8C);

// Every position below is in layout pixels of the 880 x 664 design.
const double kL = 24, kR = 856;
const double kBoardT = 118, kBoardB = 338;  // the departures board
const double kRowT = 186, kRowH = 37;       // its flights (four rows)
const double kInfoT = 356, kInfoB = 566;    // the facts and the announcements under it
const double kNotesL = 460, kNoteH = 29;    // the announcements on the right
const double kActT = 590, kActB = 618;      // the row with Cancel and Check in
const int kNotesShown = 6;                  // announcements the box shows at once (the wheel scrolls)

// The board's columns.
const double cTime = 44, cFlight = 112, cDest = 214, cFormat = 498, cGate = 606, cStatus = 730;

// What a clickable area of this window does (the shared ones are in ui_kit.h).
enum HitId {
  H_FLIGHT = 1,  // idx: the target of that row
  H_NOTE,        // idx: the announcement (only for its hint)
  H_CANCEL,      //
  H_CHECKIN,     //
};

// One flight on the board: the target, its flight number, where it goes and as what.
// The names on the board: "OTHERS" is Bernd's wording for the general AAF (2026-12-14, commit 60e928e; it was
// "NUENDO / CUBASE" and then "UNIVERSAL"), and DaVinci Resolve got a flight of its own the same day (commit 221c715,
// PR #8), because its AAF carries the track level on the clips.
struct Flight {
  int target;
  const char *number, *dest, *format, *tip;
};
const Flight kFlights[kTargetCount] = {
    {kTargetProTools, "AFG 031", "PRO TOOLS", "AAF",
     "An AAF for Pro Tools: clip gain, fades, crossfades, volume and pan. Track names up to 31 characters."},
    {kTargetResolve, "AFG 022", "DAVINCI RESOLVE", "AAF",
     "An AAF for DaVinci Resolve (Fairlight): track volume and its automation ride on the clips, because Fairlight "
     "ignores track levels. Pan is set by hand there."},
    {kTargetNuendo, "AFG 048", "OTHERS", "AAF",
     "The general AAF for others (Nuendo/Cubase, Audition, Logic etc.): clip gain, fades, crossfades, volume and pan. "
     "Stereo travels as .L / .R."},
    {kTargetDawProject, "AFG 014", "NUENDO / CUBASE", "DAWPROJECT",
     "A DAWproject for Nuendo and Cubase 14 or later (also Studio One and Bitwig): tracks, plug-ins, automation."},
};

// The local time as "08:42": every flight on this board leaves now.
std::string clockText() {
  std::time_t now = std::time(nullptr);
  std::tm *t = std::localtime(&now);
  return t ? fmt("%02d:%02d", t->tm_hour, t->tm_min) : "--:--";
}

// The color of a Pre-Flight level.
COLORREF levelColor(const std::string &level) {
  return level == "problem" ? kRed : level == "warning" ? kAmber : level == "ok" ? kGreen : kBlue;
}

// Where a Pre-Flight level goes in the list: problems first, then warnings, notes and what is fine.
int rank(const std::string &level) {
  return level == "problem" ? 0 : level == "warning" ? 1 : level == "ok" ? 3 : 2;
}

// The terminal window.
class TerminalWindow : public Window {
 public:
  explicit TerminalWindow(TerminalInfo &info) : t(info) {
    title = "AAFugo \xe2\x80\x93 Terminal";
    saveLook = t.saveLook;
  }

 private:
  TerminalInfo &t;
  int notesScroll = 0;  // the first announcement shown

  std::string topCaption() override { return "Terminal"; }
  std::string topRight() override { return t.sessionLine; }

  void paintBody(const Gfx &g) override {
    g.text(fHead, kInk, "Where does this session fly?", kL, 76, kR - 200, 106, DT_LEFT);
    g.text(fSmall, kMute, "Pick a destination on the board.", kL, 76, kR, 106, DT_RIGHT);
    paintBoard(g);
    paintFacts(g);
    paintNotes(g);
    paintActions(g);
  }

  // Draws the letters of `text` on flaps, one per character, from x.
  void flaps(const Gfx &g, const std::string &text, double x, double mid) {
    const double w = 17, h = 30;
    for (size_t i = 0; i < text.size(); i++) {
      double l = x + i * (w + 1), tp = mid - h / 2;
      g.rfill(l, tp, l + w, tp + h, 3, kFlap);
      g.fill(l, mid - 0.5, l + w, mid + 0.5, kFlapCut);  // where the flap folds
      if (text[i] != ' ') g.text(fFlap, kBoardText, std::string(1, text[i]), l, tp, l + w, tp + h, DT_CENTER);
    }
  }

  // Draws the departures board: its title and clock, the column names and one row per destination.
  void paintBoard(const Gfx &g) {
    g.rbox(kL, kBoardT, kR, kBoardB, 12, kBoardEdge, kBoard);

    // The title: a paper plane, DEPARTURES, and the clock.
    auto P = [&](double px, double py) { return std::make_pair(cTime + px * 0.9, kBoardT + 8 + py * 0.9); };
    g.poly({P(22, 3), P(2, 11), P(9, 13.5)}, kBoardText);
    g.poly({P(22, 3), P(9, 13.5), P(12, 21)}, kBoardMute);
    g.text(fFlap, kBoardText, "DEPARTURES", cTime + 32, kBoardT, cTime + 260, kBoardT + 38, DT_LEFT);
    g.text(fMonoSmall, kBoardMute, "AAFUGO TERMINAL \xc2\xb7 GATE = START TC", cGate - 140, kBoardT, kR - 90,
           kBoardT + 38, DT_RIGHT);
    g.text(fFlap, kBoardBlue, clockText(), kR - 80, kBoardT, kR - 20, kBoardT + 38, DT_RIGHT);
    g.fill(kL + 1, kBoardT + 38, kR - 1, kBoardT + 39, kBoardEdge);

    // The column names.
    const double ht = kBoardT + 44, hb = kBoardT + 62;
    const std::pair<double, const char *> cols[] = {{cTime, "TIME"},     {cFlight, "FLIGHT"}, {cDest, "DESTINATION"},
                                                    {cFormat, "FORMAT"}, {cGate, "GATE"},     {cStatus, "STATUS"}};
    for (auto &c : cols) g.text(fCaps, kBoardMute, c.second, c.first, ht, c.first + 120, hb, DT_LEFT);

    // The flights. The one picked is boarding.
    std::string now = clockText();
    for (int i = 0; i < kTargetCount; i++) {
      const Flight &f = kFlights[i];
      double tp = kRowT + i * kRowH, bt = tp + kRowH - 2, mid = (tp + bt) / 2;
      bool on = t.target == f.target;
      if (on) {
        g.rfill(kL + 8, tp, kR - 8, bt, 8, kBoardRow);
        g.rfill(kL + 8, tp + 8, kL + 11, bt - 8, 1.5, kBlue);
      } else if (hovered(H_FLIGHT, f.target))
        g.rfill(kL + 8, tp, kR - 8, bt, 8, kBoardHover);
      g.text(fFlap, kBoardBlue, now, cTime, tp, cFlight - 8, bt, DT_LEFT);
      g.text(fMonoBold, kBoardText, f.number, cFlight, tp, cDest - 8, bt, DT_LEFT);
      flaps(g, f.dest, cDest, mid);
      g.text(fMonoBold, kBoardText, f.format, cFormat, tp, cGate - 8, bt, DT_LEFT);
      g.text(fMonoBold, kBoardBlue, t.gate, cGate, tp, cStatus - 8, bt, DT_LEFT);
      if (on) {
        g.disc(cStatus + 4, mid, 4, kBoardGreen);
        g.text(fMonoBold, kBoardGreen, "BOARDING", cStatus + 14, tp, kR - 16, bt, DT_LEFT);
      } else
        g.text(fMonoBold, kBoardMute, "OPEN", cStatus + 14, tp, kR - 16, bt, DT_LEFT);
      addHit(g, kL + 8, tp, kR - 8, bt, H_FLIGHT, f.target, f.tip);
    }
  }

  // One fact: its name in small capitals and its value in mono under it. A value too long for its column is
  // shortened in the middle, and the mouse over it shows it whole.
  void fact(const Gfx &g, const char *name, const std::string &value, double x, double y, double r) {
    g.text(fCaps, kMute, name, x, y, r, y + 14, DT_LEFT);
    std::string v = value.empty() ? "\xe2\x80\x93" : value;
    std::string shown = fitText(g, fMono, v, r - x, true);
    g.text(fMono, kInk, shown, x, y + 16, r + 4, y + 34, DT_LEFT);
    if (shown != v) addHit(g, x, y + 14, r, y + 34, H_NONE, 0, v);
  }

  // Draws the session's facts on the left, the way a boarding pass names them.
  void paintFacts(const Gfx &g) {
    label(g, "Your flight", kL, kInfoT, kNotesL - 40);
    // The first column is the wider one: the passenger (the session name) is usually the longest value there.
    const double c1 = kL, c2 = kL + 236, r = kNotesL - 20;
    fact(g, "PASSENGER", t.passenger, c1, kInfoT + 34, c2 - 12);
    fact(g, "GATE \xc2\xb7 START TC", t.gate, c2, kInfoT + 34, r);
    fact(g, "SEAT", t.seat, c1, kInfoT + 88, c2 - 12);
    fact(g, "LENGTH", t.length, c2, kInfoT + 88, r);
    fact(g, "LUGGAGE", t.luggage, c1, kInfoT + 142, c2 - 12);
    fact(g, "CARRY-ON \xc2\xb7 VIDEO", t.carryOn, c2, kInfoT + 142, r);
  }

  // Draws the announcements on the right: the Pre-Flight notes, the most serious first, each with its colored dot.
  void paintNotes(const Gfx &g) {
    label(g, "Announcements", kNotesL, kInfoT, kR);

    // "1 problem · 2 warnings" next to it.
    int count[4] = {0, 0, 0, 0};
    for (auto &n : t.notes) count[rank(n.level)]++;
    std::string tally;
    const char *names[3] = {"problem", "warning", "note"};
    for (int k = 0; k < 3; k++)
      if (count[k])
        tally += (tally.empty() ? "" : " \xc2\xb7 ") + fmt("%d %s%s", count[k], names[k], count[k] == 1 ? "" : "s");
    if (tally.empty()) tally = "All clear";
    g.text(fSmall, kMute, tally, kNotesL + 140, kInfoT, kR, kInfoT + 18, DT_RIGHT);

    // The box with the notes: problems first, then warnings, notes and what is fine.
    const double bt = kInfoT + 28;
    g.rbox(kNotesL, bt, kR, kInfoB, 10, kEdge, kPanel);
    std::vector<const TerminalNote *> order;
    for (auto &n : t.notes) order.push_back(&n);
    std::stable_sort(order.begin(), order.end(),
                     [](const TerminalNote *a, const TerminalNote *b) { return rank(a->level) < rank(b->level); });
    int n = (int)order.size();
    notesScroll = std::max(0, std::min(notesScroll, n - kNotesShown));
    for (int i = 0; i < kNotesShown && notesScroll + i < n; i++) {
      const TerminalNote &note = *order[(size_t)(notesScroll + i)];
      double y = bt + 6 + i * kNoteH;
      if (i > 0) g.fill(kNotesL + 12, y, kR - 12, y + 1, kLine);
      g.disc(kNotesL + 18, y + kNoteH / 2, 4, levelColor(note.level));
      // The title and its detail share one line; whatever does not fit ends in "…" (the mouse shows it all).
      std::string title = fitText(g, fBody, note.title, kR - kNotesL - 60);
      double tw = g.width(fBody, title);
      g.text(fBody, kInk, title, kNotesL + 32, y, kNotesL + 32 + tw + 4, y + kNoteH, DT_LEFT);
      double dl = kNotesL + 40 + tw, dr = kR - 18;
      if (dr - dl > 24)
        g.text(fSmall, kMute, fitText(g, fSmall, note.detail, dr - dl), dl, y, dr + 4, y + kNoteH, DT_LEFT);
      addHit(g, kNotesL + 1, y, kR - 1, y + kNoteH, H_NOTE, i,
             note.title + (note.detail.empty() ? "" : ": " + note.detail));
    }

    // More notes than fit scroll with the mouse wheel; a thin thumb shows where.
    if (n > kNotesShown) {
      double track = kInfoB - bt - 12, th = std::max(24.0, track * kNotesShown / n);
      double ty = bt + 6 + (track - th) * notesScroll / std::max(1, n - kNotesShown);
      g.rfill(kR - 9, ty, kR - 5, ty + th, 2, mixColor(kPanel, kInk, 0.25));
    }
    if (order.empty()) g.text(fSmall, kMute, "Nothing to announce.", kNotesL + 16, bt, kR - 14, bt + 40, DT_LEFT);
  }

  // Draws the row with the hint, Cancel and Check in.
  void paintActions(const Gfx &g) {
    g.fill(0, kActT - 14, W, kActT - 13, kLine);
    const double pw = std::max(104.0, g.width(fBold, "Check in") + 36);
    button(g, kR - pw, kActT, kR, kActB, "Check in", H_CHECKIN,
           "Goes on to the export window: tracks, audio, guide mix and where the export goes (Return).", true);
    double cw = g.width(fBody, "Cancel") + 30;
    button(g, kR - pw - 10 - cw, kActT, kR - pw - 10, kActB, "Cancel", H_CANCEL, "Closes the terminal (Esc).", false);
    double hr = kR - pw - 26 - cw;
    bool hint = !tip.empty();
    std::string dest = t.target == kTargetProTools  ? "Pro Tools (AAF)"
                       : t.target == kTargetResolve ? "DaVinci Resolve (AAF)"
                       : t.target == kTargetNuendo  ? "Others: Nuendo/Cubase, Audition, Logic etc. (AAF)"
                                                    : "Nuendo / Cubase (DAWproject)";
    std::vector<std::string> lines =
        fitLines(g, fSmall, hint ? tip : "Boarding for " + dest + ". Check in to choose the tracks and the options.",
                 hr - kL, 2);
    double y = (kActT + kActB) / 2 - lines.size() * 8.5;
    for (auto &ln : lines) {
      g.text(fSmall, hint ? kInk : kMute, ln, kL, y, hr, y + 17, DT_LEFT);
      y += 17;
    }
  }

  // The wheel scrolls the announcements, two at a time (the bottom end is kept when painting).
  void onWheel(int delta, int, int) override {
    notesScroll += delta > 0 ? -2 : 2;
    if (notesScroll < 0) notesScroll = 0;
  }

  void onReturn() override { close(true); }

  void onClick(const Hit &h) override {
    if (h.id == H_FLIGHT)
      t.target = h.idx;
    else if (h.id == H_CANCEL)
      close(false);
    else if (h.id == H_CHECKIN)
      close(true);
  }
};

}  // namespace

// The flight number of a destination (see terminal.h).
const char *flightNumber(int target) {
  for (auto &f : kFlights)
    if (f.target == target) return f.number;
  return kFlights[0].number;
}

// Shows the terminal and waits until it is closed (see terminal.h).
bool runTerminal(HWND parent, TerminalInfo &t) {
  TerminalWindow w(t);
  return w.run(parent);
}

#ifdef AAFUGO_DIALOG_TEST
// Paints the terminal into `dc` for the test picture (see terminal.h).
void terminalPaintTest(TerminalInfo &t, HDC dc, const char *state, void (*clear)()) {
  TerminalWindow w(t);
  w.paintTest(dc, state ? state : "", clear);
}
#endif

}  // namespace aafugo
