// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Is there a newer AAFugo? Asks GitHub once per REAPER session, in the background, and gives up
// quietly when there is no connection or no answer within a few seconds. The newer version can be downloaded and
// installed from the footer of every AAFugo window and from the menu; both use the functions here.

#pragma once
#include <string>

namespace aafugo {
#define AAFUGO_VERSION_STRING "0.3.1"

// Starts the check in the background (once per REAPER session), and tells when it has its answer.
void updateCheckStart();
bool updateCheckDone();

// A newer AAFugo on GitHub.
struct NewRelease {
  std::string version;  // "0.4.0"; empty while the check runs and when nothing newer is out
  std::string page;     // its release page on GitHub
  // Its installer for this system, straight from GitHub: AAFugo-x.y.z-mac.dmg on macOS, AAFugo-x.y.z-win64.exe on
  // Windows. Empty when there is none (Linux): then the release page is the way.
  std::string installer;
};
NewRelease newRelease();

// The folder downloads go to: the one chosen once (kept by the host), else Downloads in the home folder. `save` also
// keeps it for the next REAPER session, through the saver the extension sets once.
std::string updateFolder();
void setUpdateFolder(const std::string &dir, bool save = false);
void setUpdateFolderSaver(void (*save)(const std::string &dir));

// The download of the installer.
enum class DownloadState { kNotStarted, kRunning, kDone, kFailed };
struct Download {
  DownloadState state = DownloadState::kNotStarted;
  double progress = -1;  // 0..1 while it runs, -1 while the size is unknown
  std::string path;      // the installer, once it is there
  std::string error;     // why it failed
};
Download updateDownload();

// Downloads the installer into updateFolder() in the background. With `install` it is opened when it is there. Does
// nothing while a download runs or when the installer is there already.
void updateDownloadStart(bool install);

// What a click on the update note does: downloads and installs, installs what is there, or tries again after a
// failure. Without an installer for this system it opens the release page.
void updateNext();

// Opens a downloaded installer: on macOS the installer inside the disk image, on Windows the setup.
void openInstaller(const std::string &path);

// Opens the newer version's release page in the browser (only a github.com address).
void openReleasePage();

}  // namespace aafugo
