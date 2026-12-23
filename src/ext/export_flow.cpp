// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export from the menu (see export_flow.h). The file formats themselves are written by the core library (src/core),
// which knows nothing about REAPER.

#include "export_flow.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "../core/aaf.h"
#include "../core/dawproject.h"
#include "../core/files.h"
#include "../core/session.h"
#include "../core/text.h"
#include "boarding_pass.h"
#include "export_dialog.h"
#include "log.h"
#include "messages.h"
#include "reaper_api.h"
#include "render.h"
#include "session_facts.h"
#include "settings.h"
#include "terminal.h"
#include "video.h"

namespace fs = std::filesystem;

namespace aafugo {
namespace {

const int kSaveProject = 40026;  // the REAPER action "File: Save project"

// The size of a file, or of all files in a folder, as people say it.
std::string sizeOf(const fs::path &p) {
  std::error_code ec;
  unsigned long long total = 0;
  if (fs::is_directory(p, ec)) {
    for (auto &e : fs::directory_iterator(p, ec))
      if (e.is_regular_file(ec)) total += e.file_size(ec);
  } else
    total = fs::file_size(p, ec);
  return sizeText(ec ? 0 : total);
}

// One export, step by step. A step returns false when the export ends there: the user cancelled, or something went
// wrong and the user was told.
class Export {
 public:
  explicit Export(ExportTarget start) : target(start) {}

  void run() {
    if (!readProject() || !askDestination() || !askChoices() || !mayWrite() || !renderItems() || !makeFolder()) return;
    startPass();
    if (!(target == kTargetDawProject ? writeAsDawProject() : writeAsAaf())) return;
    if (choice.copyVideo) copyVideos();
    finish();
  }

 private:
  ExportTarget target;
  std::string projectFile;
  Session session;
  ExportChoice choice;
  fs::path dir, out;  // the export folder and the file in it
  BoardingInfo pass;  // filled in as the export goes: the flight, the files and the notes

  bool readProject();
  bool askDestination();
  bool askChoices();
  void rememberChoices(const std::string &standardFolder);
  bool mayWrite();
  void keepChosenTracks();
  bool renderItems();
  bool makeFolder();
  void startPass();
  bool writeAsDawProject();
  bool writeAsAaf();
  void noteMix(const AafSummary &r);
  void copyVideos();
  void finish();

  // The default file name for a target: "<project>_ProTools", "<project>_Resolve", or "<project>_Nuendo-Cubase" for
  // the general AAF and the DAWproject.
  std::string standardName(const Destination &d) const { return stem(projectFile) + d.fileEnding; }
};

// The project must have a file. We save it, so the .rpp on disk matches what the user sees, and read it with the core
// parser. The windows show what was read.
bool Export::readProject() {
  char file[4096] = "";
  EnumProjects(-1, file, sizeof file);
  if (!file[0]) {
    showMessage("Save the project first. AAFugo exports a saved REAPER project.");
    return false;
  }
  projectFile = file;
  Main_OnCommand(kSaveProject, 0);
  try {
    session = loadRpp(projectFile);
  } catch (std::exception &e) {
    fail(std::string("Could not read the project: ") + e.what());
    return false;
  }
  return true;
}

// Shows the terminal: the departures board with the destinations, the session's facts and the
// Pre-Flight notes.
// Bernd's request (2026-12-14, "a start window with a terminal and a boarding pass at the end", commit ebc8734): the
// terminal replaced the Pre-Flight message box, the boarding pass the "Cheers" message at the end.
bool Export::askDestination() {
  TerminalInfo t;
  t.target = target;
  t.sessionLine = sessionLine(projectFile, session);
  t.passenger = stem(projectFile);
  t.gate = session.tc(0);
  t.seat = seatText(session);
  t.luggage = counted(session.tracks.size(), "track") + " \xc2\xb7 " + counted((size_t)itemCount(session), "item");
  t.length = lengthText(GetProjectLength(nullptr));
  t.carryOn = videoInfoText();
  if (t.carryOn.empty()) t.carryOn = "No video";
  for (const Finding &f : session.findings) t.notes.push_back({f.level, f.title, f.detail});
  applyLook();
  if (!runTerminal(GetMainHwnd(), t)) return false;
  target = t.target;
  return true;
}

// Asks for the export choices in the export window, starting from the remembered ones and the
// session just read. The project is saved again afterwards, so the remembered folder and names are kept in it.
bool Export::askChoices() {
  // The defaults are what AAFugo 0.2 did without asking: "<project folder>/AAFugo export",
  // "<project>_ProTools" (or _Nuendo-Cubase), audio embedded, no video copy, guide mix on, and
  // the items with take FX, pitch or playrate rendered. (PR #2, 2026-12-13: someone who just clicks
  // through gets exactly the export of 0.2.3.) Folder levels start off, Bernd's choice (2026-12-14, PR #8).
  const std::string standardFolder = (fs::u8path(projectFile).parent_path() / "AAFugo export").u8string();
  choice.folder = projectSetting("folder");
  if (choice.folder.empty()) choice.folder = standardFolder;
  for (const Destination &d : kDestinations) {
    const std::string name = projectSetting(d.nameKey);
    choice.names[d.target] = name.empty() ? standardName(d) : name;
  }
  choice.target = target;
  choice.linked = flagSetting("linked", false);
  choice.render = flagSetting("render", true);
  choice.copyVideo = flagSetting("copyVideo", false);
  choice.guide = flagSetting("guide", true);
  choice.foldFolders = flagSetting("foldFolders", false);

  // The session's facts: its file, sample rate, frame rate and start, its tracks and its video.
  choice.sessionLine = sessionLine(projectFile, session);
  choice.nonAudioLine = nonAudioLine(session);
  choice.tracks = exportTracks(session);
  choice.renderItems = renderItemCount(session);
  choice.videoInfo = videoInfoText();
  choice.hasVideo = !choice.videoInfo.empty();
  choice.folderLevels = folderLevelsText(session);

  applyLook();
  if (!runExportDialog(GetMainHwnd(), choice)) return false;
  rememberChoices(standardFolder);
  Main_OnCommand(kSaveProject, 0);
  target = choice.target;
  dir = fs::u8path(choice.folder);
  out = dir / fs::u8path(choice.name + choice.extension());
  keepChosenTracks();
  return true;
}

// Keeps the choices for next time. What the session or the format did not offer stays as it was, and a folder or name
// that is the default is not kept.
void Export::rememberChoices(const std::string &standardFolder) {
  setFlagSetting("linked", choice.linked);
  if (choice.renderItems) setFlagSetting("render", choice.render);
  if (choice.hasVideo) setFlagSetting("copyVideo", choice.copyVideo);
  if (choice.isAaf()) {
    setFlagSetting("guide", choice.guide);
    setFlagSetting("foldFolders", choice.foldFolders);
  }
  setProjectSetting("folder", choice.folder == standardFolder ? "" : choice.folder);
  for (const Destination &d : kDestinations) {
    const std::string &name = choice.names[d.target];
    setProjectSetting(d.nameKey, name == standardName(d) ? "" : name);
  }
}

// An existing file is only replaced when the user says so.
bool Export::mayWrite() {
  std::error_code ec;
  return !fs::exists(out, ec) || askYesNo(out.filename().u8string() + " is already in that folder.\nReplace it?");
}

// Takes the tracks the user switched off out of the session, by their place in the list (the
// window lists the session's tracks in the same order).
void Export::keepChosenTracks() {
  std::vector<Track> kept;
  for (size_t i = 0; i < session.tracks.size(); i++)
    if (i >= choice.tracks.size() || choice.tracks[i].include) kept.push_back(std::move(session.tracks[i]));
  session.tracks = std::move(kept);
}

// Renders the items with take FX, pitch or playrate into a copy of the project (when chosen), reads the copy instead of
// the session and deletes it again. The session itself is never changed.
bool Export::renderItems() {
  if (!choice.render || !choice.renderItems) return true;
  const std::string copy = saveRenderedCopy(projectFile);
  if (copy.empty()) return true;
  std::string error;
  try {
    Session rendered = loadRpp(copy);
    rendered.name = session.name;
    session = std::move(rendered);
    keepChosenTracks();
  } catch (std::exception &e) {
    error = e.what();
  }
  std::error_code ec;
  fs::remove(fs::u8path(copy), ec);
  if (error.empty()) return true;
  fail("Rendering failed, nothing exported: " + error);
  return false;
}

bool Export::makeFolder() {
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (fs::is_directory(dir, ec)) return true;
  fail("Can't create the folder " + choice.folder + ". Nothing exported.");
  return false;
}

void Export::startPass() {
  pass.target = target;
  pass.sessionLine = choice.sessionLine;
  pass.passenger = out.filename().u8string();
  pass.gate = session.tc(0);
  pass.seat = seatText(session);
  pass.travelClass = target == kTargetDawProject ? "DAWproject" : choice.linked ? "Linked BWF" : "Embedded";
  pass.folder = dir.u8string();
}

bool Export::writeAsDawProject() {
  const ExportSummary r = writeDawProject(session, out.u8string());
  if (!r.error.empty()) {
    fail("Export failed: " + r.error, true);
    return false;
  }
  pass.onBoard = {
      {r.tracks, "tracks"}, {r.clips, "clips"}, {r.fades, "fades"}, {r.gains, "clip gains"}, {r.plugins, "plug-ins"}};
  pass.baggage.push_back({pass.passenger, "DAWproject \xc2\xb7 " + sizeOf(out)});
  if (r.folders) pass.notes.push_back(counted((size_t)r.folders, "folder") + " became group tracks.");
  if (r.pluginsSkipped)
    pass.notes.push_back(counted((size_t)r.pluginsSkipped, "plug-in") + (r.pluginsSkipped == 1 ? " was" : " were") +
                         " left out.");
  return true;
}

bool Export::writeAsAaf() {
  AafOptions o;
  // Pro Tools cuts track names after 31 characters, so AAFugo does it itself and keeps the endings (PR #1).
  if (target == kTargetProTools) o.nameLimit = 31;
  o.trackLevelOnClips = target == kTargetResolve;  // Fairlight ignores track levels in an AAF
  o.linked = choice.linked;
  o.foldFolders = choice.foldFolders;
  const std::string mediaName = choice.name + " Audio Files";
  if (choice.linked) o.mediaDir = (dir / fs::u8path(mediaName)).u8string();

  // The stereo guide mix, exactly as long as the video (no video: the whole project).
  double start = 0, end = 0;
  const bool video = videoRange(&start, &end);
  if (!video) {
    start = 0;
    end = GetProjectLength(nullptr);
  }
  if (choice.guide && end > start) {
    o.guidePath = renderGuide(dir, choice.name + "_Guide", start, end, session.sampleRate);
    o.guidePos = start;
  }

  // Write the AAF, then note what went out.
  const AafSummary r = writeAaf(session, out.u8string(), o);
  if (!r.ok) {
    fail("Export failed: " + r.error, true);
    return false;
  }
  pass.onBoard = {{r.tracks, "tracks"},
                  {r.clips, "clips"},
                  {r.fades, "fades"},
                  {r.crossfades, "crossfades"},
                  {r.gains, "clip gains"}};
  pass.baggage.push_back({pass.passenger, "AAF \xc2\xb7 " + sizeOf(out)});
  if (choice.linked) {
    pass.baggage.push_back(
        {mediaName + "/", std::to_string(r.mediaFiles) + " BWF \xc2\xb7 " + sizeOf(fs::u8path(o.mediaDir))});
    pass.notes.push_back("Audio linked: send the folder \"" + mediaName + "\" along with the AAF.");
  }
  if (choice.guide && r.guide) {
    pass.baggage.push_back({baseName(o.guidePath), "Guide mix \xc2\xb7 " + lengthText(end - start)});
    pass.notes.push_back(video ? "Stereo guide mix on top, as long as the video."
                               : "Stereo guide mix on top (no video found: the whole project).");
  } else if (choice.guide) {
    pass.notes.push_back("The guide mix could not be rendered.");
    logError(pass.notes.back());
  }
  noteMix(r);
  if (r.renamed) pass.notes.push_back("Duplicate track names got a number.");
  return true;
}

// Pan and automation in plain words, leaving out what is zero ("Pan on 2 tracks." rather than "Pan on 2 tracks,
// automated on 0. Volume automation on 0 tracks."), and saying "1 track", not "1 tracks".
void Export::noteMix(const AafSummary &r) {
  std::string mix;
  if (r.pans)
    mix = "Pan on " + counted((size_t)r.pans, "track") +
          (r.panAutomation ? ", automated on " + std::to_string(r.panAutomation) : "") + ".";
  if (r.volumeAutomation)
    appendTo(&mix, "Volume automation on " + counted((size_t)r.volumeAutomation, "track") + ".", " ");
  if (!mix.empty()) pass.notes.push_back(mix);
}

// Copies the session's video files into the export folder. Each copied file goes into the
// boarding pass's baggage, and a note says where the video starts or what could not be copied.
// Why a copy and not inside the AAF (Bernd, 2026-12-09; the copy came with PR #2, 2026-12-13): Pro Tools takes
// picture from an AAF only as Avid MXF (DNxHD), so an MP4 travels as a file of its own next to the AAF.
void Export::copyVideos() {
  double first = 0;
  int copied = 0;
  std::string failed;
  for (const std::string &video : videoFiles(&first)) {
    std::error_code ec;
    const fs::path from = fs::u8path(video), to = dir / from.filename();
    const std::string name = from.filename().u8string();
    const bool there = fs::exists(to, ec) && fs::equivalent(from, to, ec);  // the video is in that folder already
    if (!there && !fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec)) {
      appendTo(&failed, name);
      continue;
    }
    copied++;
    pass.baggage.push_back({name, "Reference video \xc2\xb7 " + sizeOf(to)});
  }
  if (copied)
    pass.notes.push_back(std::string(copied == 1 ? "Video" : "Videos") + " copied along, it starts at " +
                         session.tc(first) + ".");
  if (!failed.empty()) pass.notes.push_back("Could not copy the video: " + failed + ".");
}

// The log notes what went out, and the boarding pass shows it.
void Export::finish() {
  std::string counts;
  for (auto &n : pass.onBoard) appendTo(&counts, std::to_string(n.first) + " " + n.second);
  logInfo("Exported " + pass.passenger + " (" + pass.travelClass + "): " + counts + ".");
  applyLook();
  runBoardingPass(GetMainHwnd(), pass);
}

}  // namespace

// The guard around the export came with the error log (2026-12-14, commit 34979f7).
void exportSession(ExportTarget target) {
  try {
    Export(target).run();
  } catch (std::exception &e) {
    fail(std::string("AAFugo ran into an unexpected error: ") + e.what(), true);
  } catch (...) {
    fail("AAFugo ran into an unexpected error.", true);
  }
}

}  // namespace aafugo
