// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export window (see export_dialog.h). It is an AAFugo window (see ui_kit.h): the top bar, the footer, the look
// menu and the update note come from there, and this file paints what lies in between: the target, the track list,
// the options, the folder and file name, and the buttons. Only the file name is a real text field of the system.

#include "export_dialog.h"

#include <algorithm>
#include <cmath>

#include "fonts.h"
#include "ui_kit.h"

#undef min
#undef max

namespace aafugo {

// Stores the extension's module handle for every AAFugo window (see ui_kit.cpp).
extern HINSTANCE g_uiModule;
void exportDialogSetInstance(HINSTANCE module) {
  g_uiModule = module;
}

namespace {

using namespace ui;

// Short names for the current look's colors.
#define kFace (theme().face)
#define kPanel (theme().panel)
#define kSoft (theme().soft)
#define kLine (theme().line)
#define kEdge (theme().edge)
#define kInk (theme().ink)
#define kMute (theme().mute)
#define kBlue (theme().blue)
#define kBlueLine (theme().blueLine)

// ---------------------------------------------------------------- layout

// Every position below is in layout pixels of the 880 x 664 design.
const double kW = 880;
const double kL = 24, kR = kW - 24;  // the left and right margin
const double kColL = 460;            // where the right column starts
const double kListT = 202, kRowH = 26;
const int kListRows = 11;                              // track rows the list shows at once
const double kListB = kListT + kListRows * kRowH + 2;  // the list's bottom edge
const double kSaveT = 540, kSaveB = 572;               // the row with the folder and the file name
const double kActT = 590, kActB = 618;                 // the row with Cancel and Export
// Why (2026-12-21, Bernd on 0.3.0: "textfelder zu klein"): the name box was the narrowest box of the row although
// the name is the one thing typed here. The folder box gave it room (a long folder is shortened in its middle).
const double kNameL = 548, kNameR = kR;  // the file name box

// The id of the file name field.
const int IDC_NAMEEDIT = 1001;

// What a clickable area of this window does (the shared ones are in ui_kit.h).
enum HitId {
  H_TARGET = 1,  // idx 0 Pro Tools, 1 DaVinci Resolve, 2 Others: Nuendo/Cubase, Audition, Logic etc. (and DAWproject)
  H_FORMAT,      // idx 0 AAF, 1 DAWproject
  H_MEDIA,       // idx 0 embedded, 1 linked
  H_RENDER,      // idx 0 render first, 1 as they are
  H_GUIDE,       // the guide mix on or off
  H_VIDEO,       // the video copy on or off
  H_FOLD,        // folder levels into the tracks, on or off
  H_TRACK,       // idx: the track's index in the list
  H_ALL,         // every track
  H_NOTRACKS,    // no track
  H_FOLDER,      // the folder box and Choose...
  H_NAME,        // the file name box (puts the cursor into the field)
  H_CANCEL,      //
  H_EXPORT,      //
};

// Removes spaces at both ends (a name pasted from elsewhere often brings some along).
std::string trim(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
  size_t a = 0;
  while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) a++;
  return s.substr(a);
}

// Counts the tracks that are switched on.
int tracksOn(const ExportChoice &c) {
  int n = 0;
  for (auto &t : c.tracks) n += t.include ? 1 : 0;
  return n;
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

// The export window: the choices it shows and changes, the first track row shown and the file name field.
class ExportWindow : public Window {
 public:
  explicit ExportWindow(ExportChoice &choice) : c(choice) {
    title = "AAFugo \xe2\x80\x93 Session Export for REAPER";
    saveLook = c.saveLook;
  }

 private:
  ExportChoice &c;
  int scroll = 0;
  HWND nameEdit = nullptr;

  std::string topCaption() override { return "Session Export for REAPER"; }
  std::string topRight() override { return c.sessionLine; }

  void paintBody(const Gfx &g) override {
    paintTarget(g);
    paintTracks(g);
    paintOptions(g);
    paintSave(g);
    paintActions(g);
  }

  void paintTarget(const Gfx &g);
  void paintTracks(const Gfx &g);
  void paintOptions(const Gfx &g);
  void paintSave(const Gfx &g);
  void paintActions(const Gfx &g);
  void option(const Gfx &g, double x, double y, double r, const std::string &label, const std::string &hint, bool on,
              bool enabled, int id, const std::string &tip, bool monoHint = false);
  std::string summary();
  void setTarget(int target);
  double extW = 0;  // the width of the extension next to the name field, as measured at the last paint
  bool readBack();

  // Closes the window, as Export (after the checks) or as Cancel.
  void finish(bool ok) {
    if (ok && !readBack()) return;
    close(ok);
  }

  // Creates the file name field with the name for the chosen target, selected, so typing replaces it.
  void onInit() override {
#ifndef AAFUGO_DIALOG_TEST
    nameEdit = makeEdit(IDC_NAMEEDIT);
    if (nameEdit) {
      uiSetText(nameEdit, c.names[c.target].c_str());
      SetFocus(nameEdit);
      SendMessage(nameEdit, EM_SETSEL, 0, -1);
    }
#endif
  }

  // Gives the field the zoomed mono font and places it over its box, inset so the box's rounded border shows.
  void onLayout() override {
    if (!nameEdit) return;
    SendMessage(nameEdit, WM_SETFONT, (WPARAM)fMono, 0);
    Gfx g{nullptr, scale, ox, oy};
    // The field fills its box up to the extension (".aaf"), and is tall enough for the font with the system's own
    // inner margin, so the letters are not cut at the bottom.
    double fh = 22;
    double t = (kSaveT + kSaveB - fh) / 2;
    // The extension's width as last measured while painting; before the first paint, an estimate from the mono
    // font's fixed advance (there is no drawing context here to measure it).
    double ew = extW > 0 ? extW : 7.3 * (double)strlen(c.extension());
    RECT r = g.R(kNameL + 8, t, kNameR - 16 - ew, t + fh);
    SetWindowPos(nameEdit, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
  }

  // The field takes the new look's colors.
  void onLookChanged() override {
    if (nameEdit) InvalidateRect(nameEdit, NULL, TRUE);
  }

  // The wheel scrolls the track list, three rows at a time (the bottom end is kept when painting).
  void onWheel(int delta, int, int) override {
    scroll += delta > 0 ? -3 : 3;
    if (scroll < 0) scroll = 0;
  }

  // The summary names the file: it follows what is typed.
  bool onCommand(int id, int code) override {
    if (id != IDC_NAMEEDIT) return false;
    if (code == EN_CHANGE) redraw();
    return true;
  }

  void onReturn() override { finish(true); }
  void onEscape() override { finish(false); }

  // A click on one of this window's controls.
  void onClick(const Hit &h) override {
    switch (h.id) {
      case H_TARGET:
        // idx 0 Pro Tools, 1 DaVinci Resolve, 2 Others (keeps DAWproject when that is the format)
        setTarget(h.idx == 0   ? kTargetProTools
                  : h.idx == 1 ? kTargetResolve
                               : (c.target == kTargetDawProject ? kTargetDawProject : kTargetNuendo));
        break;
      case H_FORMAT:
        // DAWproject exists only for Others; AAF keeps the target, or goes back from DAWproject to the general AAF
        setTarget(h.idx == 1 ? kTargetDawProject : c.target == kTargetDawProject ? kTargetNuendo : c.target);
        break;
      case H_MEDIA:
        c.linked = h.idx == 1;
        break;
      case H_RENDER:
        c.render = h.idx == 0;
        break;
      case H_GUIDE:
        c.guide = !c.guide;
        break;
      case H_VIDEO:
        c.copyVideo = !c.copyVideo;
        break;
      case H_FOLD:
        c.foldFolders = !c.foldFolders;
        break;
      case H_TRACK:
        toggleTrack(c, h.idx);
        break;
      case H_ALL:
      case H_NOTRACKS:
        for (auto &t : c.tracks) t.include = h.id == H_ALL;
        break;
      case H_FOLDER: {
        std::string picked;
        if (pickFolder(hwnd, "Export folder", c.folder, &picked)) c.folder = picked;
        break;
      }
      case H_NAME:
        if (nameEdit) SetFocus(nameEdit);
        break;
      case H_CANCEL:
        finish(false);
        break;
      case H_EXPORT:
        finish(true);
        break;
    }
  }
};

// ---------------------------------------------------------------- the parts of the window

// Draws a check box with its label in bold and a quiet hint underneath, all of it clickable.
void ExportWindow::option(const Gfx &g, double x, double y, double r, const std::string &label, const std::string &hint,
                          bool on, bool enabled, int id, const std::string &tip, bool monoHint) {
  checkBox(g, x, y + 1, on, enabled);
  g.text(fBold, enabled ? kInk : kMute, label, x + 26, y, r, y + 18, DT_LEFT);
  g.text(monoHint ? fMono : fSmall, kMute, hint, x + 26, y + 20, r, y + 38, DT_LEFT);
  if (enabled) addHit(g, x - 4, y - 4, x + 26 + g.width(fBold, label) + 8, y + 22, id, 0, tip);
}

// Draws the two rows at the top: what the export is for, and its format with a word about it.
void ExportWindow::paintTarget(const Gfx &g) {
  label(g, "Export for", kL, 83, 128);
  segments(g, 128, 76, 108,
           {{"Pro Tools", "An AAF that Pro Tools opens: track names up to 31 characters."},
            {"DaVinci Resolve", "An AAF for Fairlight: the track level rides on the clips as clip gain."},
            {"Others (Nuendo/Cubase, Audition, Logic etc.)",
             "The general AAF for Nuendo, Cubase, Adobe Audition, Logic Pro and others, or a DAWproject."}},
           c.target == kTargetProTools  ? 0
           : c.target == kTargetResolve ? 1
                                        : 2,
           H_TARGET);

  label(g, "Format", kL, 123, 128);
  std::vector<Seg> formats = {{"AAF", "The AAF format: Pro Tools, Nuendo, Cubase, Resolve and more read it."}};
  if (c.target == kTargetNuendo || c.target == kTargetDawProject)
    formats.push_back(
        {"DAWproject", "The open DAWproject format: Nuendo and Cubase 14 and later, Studio One, Bitwig."});
  double r = segments(g, 128, 116, 148, formats, c.target == kTargetDawProject ? 1 : 0, H_FORMAT);
  const char *hint = c.target == kTargetProTools ? "Clip gain, fades, crossfades, volume and pan. Our reference format."
                     : c.target == kTargetResolve
                         ? "Track volume and automation go onto the clips. Pan the tracks and Guide.L / .R by hand."
                     : c.target == kTargetNuendo ? "Clip gain, fades, crossfades, volume and pan."
                                                 : "For Nuendo and Cubase 14 or later. Also Studio One and Bitwig.";
  g.text(fSmall, kMute, hint, r + 16, 116, kR, 148, DT_LEFT);
  g.fill(0, 160, kW, 161, kLine);
}

// Draws the track list on the left: one row per track with its check box, color, name and number of items, and the
// line about the non-audio items under it. More tracks than fit scroll with the mouse wheel.
void ExportWindow::paintTracks(const Gfx &g) {
  const double l = kL, r = kColL - 30;
  label(g, "Tracks", l, 176, l + 80);

  // "21 of 22" with All and None on the right.
  double x = r;
  auto link = [&](const char *text, int id, const char *tip) {
    double w = g.width(fSmall, text);
    g.text(fSmall, hovered(id) ? kInk : kBlue, text, x - w, 176, x, 194, DT_LEFT);
    addHit(g, x - w - 4, 174, x + 4, 196, id, 0, tip);
    x -= w + 12;
  };
  link("None", H_NOTRACKS, "Switches every track off, so you can pick a few.");
  link("All", H_ALL, "Switches every track on.");
  std::string count = fmt("%d of %d", tracksOn(c), (int)c.tracks.size());
  g.text(fSmall, kMute, count, l + 80, 176, x - 4, 194, DT_RIGHT);

  // The box with the rows.
  g.rbox(l, kListT, r, kListB, 10, kEdge, kPanel);
  int n = (int)c.tracks.size();
  scroll = std::max(0, std::min(scroll, n - kListRows));
  bool scrolls = n > kListRows;
  double rowR = scrolls ? r - 12 : r;
  for (int i = 0; i < kListRows && scroll + i < n; i++) {
    int ti = scroll + i;
    const ExportTrack &t = c.tracks[(size_t)ti];
    double y = kListT + 1 + i * kRowH;
    if (i > 0) g.fill(l + 10, y, rowR - 10, y + 1, kLine);
    if (hovered(H_TRACK, ti)) g.fill(l + 1, y + 1, rowR - 1, y + kRowH, kSoft);
    double ix = l + 12 + std::min(t.depth, 6) * 14;
    checkBox(g, ix, y + 5, t.include, true);
    COLORREF dot = t.color ? rgbToRef(t.color) : kEdge;
    g.disc(ix + 30, y + kRowH / 2, 5, dot);
    // "1 item " keeps a space where "items" has its s: in the mono font the numbers then stand in one column
    // (Bernd, 2026-12-21: "1 item" stood one letter further right than "0 items").
    std::string items = t.isFolder && t.items == 0 ? "folder " : fmt("%d item%s", t.items, t.items == 1 ? " " : "s");
    double iw = g.width(fMonoSmall, items);
    g.text(fMonoSmall, kMute, items, rowR - 12 - iw, y, rowR - 12, y + kRowH, DT_RIGHT);
    g.text(t.isFolder ? fBold : fBody, t.include ? kInk : kMute, t.name, ix + 42, y, rowR - 20 - iw, y + kRowH,
           DT_LEFT);
    addHit(g, l + 1, y, rowR, y + kRowH, H_TRACK, ti,
           t.isFolder ? "A folder: the click switches it and every track in it." : "Switches this track on or off.");
  }

  // The scroll bar: a thin thumb that shows where the rows are.
  if (scrolls) {
    double track = kListB - kListT - 12, th = std::max(24.0, track * kListRows / n);
    double ty = kListT + 6 + (track - th) * scroll / std::max(1, n - kListRows);
    g.rfill(r - 9, ty, r - 5, ty + th, 2, mixColor(kPanel, kInk, 0.25));
  }

  // The non-audio items stay in REAPER.
  if (!c.nonAudioLine.empty()) g.text(fSmall, kMute, c.nonAudioLine, l + 2, kListB + 8, r, kListB + 26, DT_LEFT);
}

// Draws the options on the right: embedded or linked audio, the items that need rendering, the guide mix, the
// video copy and the folder levels. Choices that don't apply to the format are shown quiet, with the reason.
void ExportWindow::paintOptions(const Gfx &g) {
  const double l = kColL, r = kR;
  bool aaf = c.isAaf();

  // Embedded or linked audio.
  label(g, "Audio", l, 176, r);
  segments(g, l, 200, 230,
           {{"Embedded", "All audio inside the AAF: one file to send.", aaf},
            {"Linked BWF", "One mono BWF per channel in a folder next to the AAF.", aaf}},
           aaf && c.linked ? 1 : 0, H_MEDIA);
  std::string mediaHint = !aaf       ? "DAWproject always carries its audio inside."
                          : c.linked ? "One mono BWF per channel, in a folder next to the AAF."
                                     : "All audio inside the AAF: one file to send.";
  g.text(fSmall, kMute, mediaHint, l, 234, r, 252, DT_LEFT);

  // Items with take FX, pitch or playrate.
  label(g, "Items with take FX, pitch or playrate", l, 268, r);
  bool any = c.renderItems > 0;
  segments(g, l, 292, 322,
           {{"Render", "REAPER renders them first, so they sound as in your session. The session stays as it is.", any},
            {"As they are", "They go out as their original files, without take FX, pitch or playrate.", any}},
           c.render ? 0 : 1, H_RENDER);
  std::string items = fmt("%d item%s", c.renderItems, c.renderItems == 1 ? "" : "s");
  std::string renderHint = !any       ? "No item has take FX, pitch, playrate or stretch markers."
                           : c.render ? items + " will be rendered first, so they sound exactly as in REAPER."
                                      : items + " go out as their original files, without their effects.";
  g.text(fSmall, kMute, renderHint, l, 326, r, 344, DT_LEFT);

  // The guide mix (AAF only) and the video copy.
  std::string guideHint = !aaf         ? "AAF only: the top track of the AAF."
                          : c.hasVideo ? "Stereo master mix on top, exactly as long as the video."
                                       : "Stereo master mix on top, over the whole project (no video).";
  option(g, l, 368, r, "Guide mix", guideHint, aaf && c.guide, aaf, H_GUIDE,
         "A stereo mix of your master, as the top track of the AAF and as a WAV next to it.");
  option(g, l, 420, r, "Copy the video along", c.hasVideo ? c.videoInfo : "There is no video in this session.",
         c.hasVideo && c.copyVideo, c.hasVideo, H_VIDEO, "Copies the video file into the export folder.", c.hasVideo);

  // Folder levels: an AAF has no folders, so a folder's fader (or an envelope that never moves) can be added into
  // the tracks below it, so they sound as in REAPER. Off, the tracks go out at their own level.
  // Added 2026-12-14 (commits f9e17d4 and 406184a, PR #8). It first started on; Bernd chose off as the default, with
  // the full explanation on mouse-over below. Note: off also means folder faders are no longer folded in (0.2 always
  // did that).
  // Why (2026-12-21, Bernd on 0.3.0: "add folder checkbox funktioniert nicht"): the box was grey whenever no folder
  // had a level of its own, which looked broken. For an AAF it can now always be clicked and is remembered; the line
  // under it says whether it changes anything in this session.
  bool folders = !c.folderLevels.empty(), anyFolder = false;
  for (auto &t : c.tracks) anyFolder = anyFolder || t.isFolder;
  std::string foldHint = !aaf        ? "AAF only: DAWproject keeps the folders."
                         : folders   ? c.folderLevels
                         : anyFolder ? "Every folder sits at 0 dB: nothing changes in this session."
                                     : "No folder tracks in this session: nothing changes.";
  option(g, l, 472, r, "Add folder levels to the tracks", foldHint, aaf && c.foldFolders, aaf, H_FOLD,
         "On: folder levels go into the tracks, like a VCA. Off: the tracks keep their own level.", folders);

  // While the mouse is over this option, a box above it explains exactly what happens, on and off. The hint row at
  // the bottom has room for two lines only, and this choice changes the levels of the mix, so it says more.
  if (hovered(H_FOLD)) {
    static const char *const kExplain[] = {
        "An AAF has no folders: every track arrives on its own, without the folders it sat in.",
        "On: AAFugo works like a VCA. The level of each folder (its fader, or a volume envelope that never moves) is "
        "added to the level of every track inside it, in dB. Folders inside folders add up. The tracks then sound as "
        "in REAPER.",
        "Off: every track goes out at its own level. The folder levels are lost, the mix starts from the raw tracks.",
        "Either way, folder pan and folder automation that moves stay out (Pre-Flight lists them).",
        "Grey for DAWproject, which keeps real folders.",
    };
    const double bt = 176, bb = 462, pad = 16;
    g.rbox(l - 8, bt, r, bb, 10, kBlueLine, kPanel);
    g.text(fBold, kInk, "Add folder levels to the tracks", l + pad - 8, bt + 10, r - pad, bt + 34, DT_LEFT);
    double y = bt + 40;
    for (const char *para : kExplain) {
      for (auto &ln : fitLines(g, fSmall, para, r - l - 2 * pad + 8, 6)) {
        g.text(fSmall, kInk, ln, l + pad - 8, y, r - pad, y + 18, DT_LEFT);
        y += 18;
      }
      y += 7;
    }
  }
}

// Draws the row with the folder (a click chooses another) and the file name (a real text field over its box).
void ExportWindow::paintSave(const Gfx &g) {
  g.fill(0, kSaveT - 12, kW, kSaveT - 11, kLine);
  label(g, "Save to", kL, kSaveT + 7, 88);
  const double pl = 88, pr = 400;
  g.rbox(pl, kSaveT, pr, kSaveB, 8, hovered(H_FOLDER) ? kBlueLine : kEdge, kPanel);
  g.text(fMono, kInk, fitPath(g, fMono, c.folder, pr - pl - 20), pl + 10, kSaveT, pr - 10, kSaveB, DT_LEFT);
  addHit(g, pl, kSaveT, pr, kSaveB, H_FOLDER, 0, "The folder the export goes into. Click to choose another.");
  button(g, 408, kSaveT, 490, kSaveB, "Choose\xe2\x80\xa6", H_FOLDER, "Choose the folder for the export.", false);

  label(g, "Name", 504, kSaveT + 7, kNameL);
  g.rbox(kNameL, kSaveT, kNameR, kSaveB, 8, kBlue, kPanel);
  double ew = g.width(fMono, c.extension());
  g.text(fMono, kMute, c.extension(), kNameR - 10 - ew, kSaveT, kNameR - 10, kSaveB, DT_RIGHT);
  // Why (2026-12-21, Bernd on 0.3.1: ".dawproject" was cut to "oject"): the text field kept the width it had for
  // ".aaf" after switching to DAWproject and covered the longer extension. When the extension's width changes, the
  // field is placed again.
  if (std::fabs(ew - extW) > 0.5) {
    extW = ew;
    onLayout();
  }
  addHit(g, kNameL, kSaveT, kNameR, kSaveB, H_NAME, 0, "The file name. The extension is added.");
#ifdef AAFUGO_DIALOG_TEST
  // The test picture has no text field: the name is drawn where the field sits.
  g.text(fMono, kInk, c.names[c.target], kNameL + 10, kSaveT, kNameR - 14 - ew, kSaveB, DT_LEFT);
#endif
}

// The line that says what will be written: the file, the audio folder, the guide mix and the video.
std::string ExportWindow::summary() {
  std::string name = trim(nameEdit ? uiGetText(nameEdit) : c.names[c.target]);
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
void ExportWindow::paintActions(const Gfx &g) {
  std::string main = c.isAaf() ? "Export AAF" : "Export DAWproject";
  double pw = std::max(104.0, g.width(fBold, main) + 36);
  int on = tracksOn(c);
  button(g, kR - pw, kActT, kR, kActB, main, H_EXPORT,
         on ? "Saves the project, checks it (Pre-Flight) and writes the export (Return)." : "Switch on a track first.",
         true, on > 0);
  double cw = g.width(fBody, "Cancel") + 30;
  button(g, kR - pw - 10 - cw, kActT, kR - pw - 10, kActB, "Cancel", H_CANCEL, "Closes the window (Esc).", false);

  // The hint for what the mouse is over, else the summary (one or two lines).
  double hr = kR - pw - 26 - cw;
  bool hint = !tip.empty();
  std::vector<std::string> lines = fitLines(g, fSmall, hint ? tip : summary(), hr - kL, 2);
  double y = (kActT + kActB) / 2 - lines.size() * 8.5;
  for (auto &ln : lines) {
    g.text(fSmall, hint ? kInk : kMute, ln, kL, y, hr, y + 17, DT_LEFT);
    y += 17;
  }
}

// Switches to another target. The file name typed for the old one is kept for it, and the new one's comes back.
void ExportWindow::setTarget(int target) {
  if (target == c.target) return;
  if (nameEdit) c.names[c.target] = uiGetText(nameEdit);
  c.target = target;
  if (nameEdit) uiSetText(nameEdit, c.names[c.target].c_str());
}

// Reads the file name back and checks the choices. Returns false (after telling the user why) when the folder is
// empty, the file name can't be used as one or no track is switched on.
bool ExportWindow::readBack() {
  std::string name = trim(nameEdit ? uiGetText(nameEdit) : c.names[c.target]);

  // A name typed with its extension is fine: the extension is taken off again.
  std::string ext = c.extension();
  if (name.size() > ext.size() && name.compare(name.size() - ext.size(), ext.size(), ext) == 0)
    name.erase(name.size() - ext.size());

  if (trim(c.folder).empty()) {
    tell(hwnd, "Choose a folder for the export.");
    return false;
  }
  if (name.empty()) {
    tell(hwnd, "Type a file name for the export.");
    return false;
  }
  // These characters are not allowed in file names on Windows, and "/" and ":" not on the Mac.
  if (name.find_first_of("/\\:*?\"<>|") != std::string::npos || name[0] == '.') {
    tell(hwnd, "The file name can't contain / \\ : * ? \" < > | or start with a dot.");
    return false;
  }
  if (!tracksOn(c)) {
    tell(hwnd, "Switch on at least one track.");
    return false;
  }
  c.folder = trim(c.folder);
  c.names[c.target] = c.name = name;
  return true;
}

}  // namespace

// Shows the export window and waits until it is closed (see export_dialog.h).
bool runExportDialog(HWND parent, ExportChoice &c) {
  ExportWindow w(c);
  bool ok = w.run(parent);
  if (!ok) c.name = c.names[c.target];
  return ok;
}

#ifdef AAFUGO_DIALOG_TEST
// Paints the window into `dc` for the test picture (see export_dialog.h).
void exportDialogPaintTest(ExportChoice &c, HDC dc, const char *state, void (*clear)()) {
  ExportWindow w(c);
  w.paintTest(dc, state ? state : "", clear);
}
#endif

}  // namespace aafugo
