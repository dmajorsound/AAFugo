// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The update check and the download of the installer (see update.h). Both run on their own thread, so REAPER never
// waits for the network.

#include "update.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif
#ifdef __APPLE__
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

#include "../core/files.h"
#include "../core/text.h"
#include "http.h"
#include "system.h"

namespace aafugo {
namespace {

// Where the newest release (betas included) comes from, in this order. All three answer in the shape of GitHub's
// API ("tag_name", "html_url", "assets"). GitHub's API allows only 60 requests an hour per internet connection (a
// whole school shares one), so it is the last resort: the first two are plain files that have no such limit.
// Why (2026-12-10, commit 38c414e): until then GitHub's API was the only source, and AAFugo is meant to be free for
// students, so a whole class behind one school connection could use up its limit.
const char *const kSources[] = {
    "https://dmajorsound.com/software/dl.php?t=aafugo&info=release",
    "https://raw.githubusercontent.com/dmajorsound/Collector/versions/releases/AAFugo.json",
    "https://api.github.com/repos/dmajorsound/AAFugo/releases?per_page=1",
};

// Only pages on GitHub are opened, and only files from our own GitHub releases are ever downloaded. (The update code
// came from OLAAF 0.8.7 in 0.2.0, 2026-11-28, commit b57c9d1.)
const std::string kPageBase = "https://github.com/";
const std::string kAssetBase = "https://github.com/dmajorsound/AAFugo/releases/download/";

// How the installer for this system ends.
#if defined(_WIN32)
const std::string kInstallerEnding = "-win64.exe";
#elif defined(__APPLE__)
const std::string kInstallerEnding = "-mac.dmg";
#else
const std::string kInstallerEnding;  // there is none
#endif

// The answer of a release source is a few KB; anything beyond this is not one.
const size_t kMaxAnswer = 2000000;

// What the background threads found, read by REAPER's menu and the windows on the main thread: numbers and flags are
// atomics, the texts are guarded by the mutex.
std::mutex g_mutex;
std::atomic<bool> g_checkStarted{false}, g_checkDone{false};
NewRelease g_release;
std::atomic<DownloadState> g_download{DownloadState::kNotStarted};
std::atomic<long long> g_received{0}, g_expected{0};  // bytes, for the percentage
std::string g_installerPath, g_downloadError, g_folder;
void (*g_saveFolder)(const std::string &) = nullptr;

bool startsWith(const std::string &text, const std::string &start) {
  return text.compare(0, start.size(), start) == 0;
}

bool endsWith(const std::string &text, const std::string &ending) {
  return text.size() > ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

// The first "key": "value" in the JSON text at or after `from`.
std::string jsonString(const std::string &js, const char *key, size_t from = 0) {
  const std::string quoted = std::string("\"") + key + "\"";
  size_t p = js.find(quoted, from);
  if (p != std::string::npos) p = js.find(':', p + quoted.size());
  if (p != std::string::npos) p = js.find('"', p);
  if (p == std::string::npos) return "";
  size_t end = js.find('"', p + 1);
  if (end == std::string::npos || end - p > 300) return "";
  return js.substr(p + 1, end - p - 1);
}

// "v0.2.10-beta" -> {0, 2, 10}: version numbers compared part by part, not as text.
std::vector<int> versionParts(const std::string &version) {
  std::vector<int> parts;
  int number = -1;
  for (char c : version) {
    if (c >= '0' && c <= '9')
      number = std::max(number, 0) * 10 + (c - '0');
    else if (number >= 0) {
      parts.push_back(number);
      number = -1;
      if (c != '.') break;  // "0.7.0-beta": stop at the suffix
    }
  }
  if (number >= 0) parts.push_back(number);
  while (parts.size() < 3) parts.push_back(0);
  return parts;
}

// The installer for this system among the release's files, or "" (the sources only list the newest release).
std::string installerIn(const std::string &js) {
  const char *key = "browser_download_url";
  if (kInstallerEnding.empty()) return "";
  for (size_t p = js.find(key); p != std::string::npos; p = js.find(key, p + 1)) {
    std::string url = jsonString(js, key, p - 1);
    if (startsWith(url, kAssetBase) && endsWith(url, kInstallerEnding) && url.find("uninstall") == std::string::npos)
      return url;
  }
  return "";
}

// Asks the sources in order until one answers with a release. No answer from any of them: stay quiet, the user sees
// nothing.
std::string fetchRelease() {
  for (const char *source : kSources) {
    std::string js, error;
    HttpRequest request;
    request.url = source;
    request.accept = "application/vnd.github+json";
    request.onData = [&js](const char *data, size_t size) {
      js.append(data, size);
      return js.size() <= kMaxAnswer;
    };
    if (httpGet(request, &error) && js.find("\"tag_name\"") != std::string::npos) return js;
  }
  return "";
}

// The background check: fills in g_release when a newer version is out.
void check() {
  const std::string js = fetchRelease();
  const std::string tag = jsonString(js, "tag_name"), page = jsonString(js, "html_url");

  // Only a version newer than the one running counts, and only with a real github.com page.
  if (!tag.empty() && versionParts(tag) > versionParts(AAFUGO_VERSION_STRING) && startsWith(page, kPageBase)) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_release.version = tag[0] == 'v' || tag[0] == 'V' ? tag.substr(1) : tag;
    g_release.page = page;
    g_release.installer = installerIn(js);
  }
  g_checkDone = true;
}

// Moves a file, over an existing one, and deletes one. The paths are UTF-8.
#ifdef _WIN32
bool moveOver(const std::string &from, const std::string &to) {
  return MoveFileExW(wide(from).c_str(), wide(to).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
void deleteFile(const std::string &path) {
  DeleteFileW(wide(path).c_str());
}
#else
bool moveOver(const std::string &from, const std::string &to) {
  return rename(from.c_str(), to.c_str()) == 0;
}
void deleteFile(const std::string &path) {
  remove(path.c_str());
}
#endif

// Loads `url` into the file `part`. Returns why it failed, or "" when all of it arrived.
std::string downloadTo(const std::string &url, const std::string &part) {
  FilePtr file = openFile(part, "wb");
  if (!file) return "could not write to " + dirName(part);
  std::string error;
  HttpRequest request;
  request.url = url;
  request.patience = Patience::kDownload;
  request.onSize = [](long long size) { g_expected = size; };
  request.onData = [&file](const char *data, size_t size) {
    g_received += (long long)size;
    return fwrite(data, 1, size, file.get()) == size;
  };
  if (!httpGet(request, &error)) return error;

  // Closed by hand: what was still buffered is written now, and that can fail too.
  if (fclose(file.release()) != 0) return "could not write the file";

  // The server told us the size: anything less is a cut-off download.
  if (g_expected > 0 && g_received != g_expected) return "the download is incomplete";
  return "";
}

// The background download. The file is written as "<name>.part" first. Only a complete file gets the real name, so a
// broken download can never be mistaken for an installer.
void download(const std::string &url, const std::string &dir, bool install) {
  std::string error, path;
  if (!startsWith(url, kAssetBase))
    error = "no installer for this system";
  else if (dir.empty())
    error = "no download folder";
  else {
    path = dir + "/" + baseName(url);
    const std::string part = path + ".part";
    error = downloadTo(url, part);
    if (error.empty() && !moveOver(part, path)) error = "could not write " + path;
    if (!error.empty()) deleteFile(part);
  }

  // Publish the result: the installer's path, or the reason it failed.
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_installerPath = error.empty() ? path : "";
    g_downloadError = error;
  }
  g_download = error.empty() ? DownloadState::kDone : DownloadState::kFailed;
  if (error.empty() && install) openInstaller(path);
}

#ifdef __APPLE__
// Runs a program and waits for it (no shell: every argument stays one argument). Returns its exit code, or -1.
int run(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (std::string &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  pid_t pid;
  if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return -1;
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Mounts the disk image out of sight and opens its installer right away. If that does not work, the disk image's
// window (with the three steps) opens the usual way.
void installFromDiskImage(const std::string &image) {
  const std::string mount = "/tmp/aafugo-update";
  run({"/usr/bin/hdiutil", "detach", "-quiet", mount});
  run({"/bin/mkdir", "-p", mount});
  if (run({"/usr/bin/hdiutil", "attach", "-nobrowse", "-noautoopen", "-quiet", "-mountpoint", mount, image}) != 0 ||
      run({"/usr/bin/open", mount + "/Install AAFugo.pkg"}) != 0)
    run({"/usr/bin/open", image});
}
#endif

}  // namespace

void updateCheckStart() {
  if (!g_checkStarted.exchange(true)) std::thread(check).detach();
}

bool updateCheckDone() {
  return g_checkDone;
}

NewRelease newRelease() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_release;
}

// For the GitHub build's check (tests/update_download.cpp): a released installer to fetch.
void updateSetAssetForTest(const std::string &url) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_release.installer = url;
}

std::string updateFolder() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_folder.empty()) return g_folder;
  }
#ifdef _WIN32
  const char *home = getenv("USERPROFILE");
#else
  const char *home = getenv("HOME");
#endif
  return home && *home ? std::string(home) + "/Downloads" : "";
}

void setUpdateFolderSaver(void (*save)(const std::string &dir)) {
  g_saveFolder = save;
}

void setUpdateFolder(const std::string &dir, bool save) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_folder = dir;
  }
  if (save && g_saveFolder) g_saveFolder(dir);
}

void updateDownloadStart(bool install) {
  // One at a time: only a download that never started or failed can start.
  DownloadState idle = DownloadState::kNotStarted, failed = DownloadState::kFailed;
  if (!g_download.compare_exchange_strong(idle, DownloadState::kRunning) &&
      !g_download.compare_exchange_strong(failed, DownloadState::kRunning))
    return;
  g_received = 0;
  g_expected = 0;
  std::thread(download, newRelease().installer, updateFolder(), install).detach();
}

Download updateDownload() {
  Download d;
  d.state = g_download;
  const long long expected = g_expected;
  if (expected > 0) d.progress = std::min(1.0, (double)g_received / (double)expected);
  std::lock_guard<std::mutex> lock(g_mutex);
  d.path = g_installerPath;
  d.error = g_downloadError;
  return d;
}

void updateNext() {
  const Download d = updateDownload();
  if (newRelease().installer.empty())
    openReleasePage();
  else if (d.state == DownloadState::kDone)
    openInstaller(d.path);
  else
    updateDownloadStart(true);
}

void openInstaller(const std::string &path) {
  if (path.empty()) return;
#if defined(_WIN32)
  openWithSystem(path);
#elif defined(__APPLE__)
  std::thread(installFromDiskImage, path).detach();
#else
  revealInFileBrowser(path);
#endif
}

void openReleasePage() {
  // The address came over the network: only a plain github.com address is passed on.
  const std::string page = newRelease().page;
  if (!startsWith(page, kPageBase)) return;
  for (char c : page)
    if (c <= ' ' || c == '"' || c == '\'' || c == '`') return;
  openWithSystem(page);
}

}  // namespace aafugo
