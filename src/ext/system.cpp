// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Opening things with the system (see system.h): ShellExecute on Windows, "open" on macOS, "xdg-open" on Linux.

#include "system.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>

#include <algorithm>

#include "../core/text.h"
#else
#include <spawn.h>
#include <sys/wait.h>

#include <thread>
#include <vector>

#include "../core/files.h"
extern char **environ;
#endif

namespace aafugo {

#ifdef _WIN32

void openWithSystem(const std::string &target) {
  if (target.empty()) return;
  ShellExecuteW(NULL, L"open", wide(target).c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void revealInFileBrowser(const std::string &path) {
  if (path.empty()) return;
  std::string file = path;
  std::replace(file.begin(), file.end(), '/', '\\');  // the Explorer only understands backslashes here
  ShellExecuteW(NULL, L"open", L"explorer.exe", wide("/select,\"" + file + "\"").c_str(), NULL, SW_SHOWNORMAL);
}

#else

// Starts a program with its arguments. A thread of its own waits for its end, so REAPER never stands still and no
// finished process is left behind.
static void start(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (std::string &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  pid_t pid;
  if (posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return;
  std::thread([pid]() {
    int status;
    waitpid(pid, &status, 0);
  }).detach();
}

#ifdef __APPLE__

void openWithSystem(const std::string &target) {
  if (!target.empty()) start({"/usr/bin/open", target});
}

void revealInFileBrowser(const std::string &path) {
  if (!path.empty()) start({"/usr/bin/open", "-R", path});
}

#else

void openWithSystem(const std::string &target) {
  if (!target.empty()) start({"xdg-open", target});
}

// Linux has no common way to select a file: its folder is opened.
void revealInFileBrowser(const std::string &path) {
  if (!path.empty()) start({"xdg-open", dirName(path)});
}

#endif
#endif

}  // namespace aafugo
