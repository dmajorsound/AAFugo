// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// AAFUGO's log (see log.h). All paths are UTF-8.

#include "log.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "update.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char **environ;
#endif

namespace fs = std::filesystem;

namespace aafugo {
namespace {

// The log file, the crash marker next to it, and the errors counted since REAPER started.
fs::path g_log, g_marker;
int g_errors = 0, g_serious = 0;

// A log longer than this is cut down to its last part at the start, so it never grows without end.
const std::uintmax_t kMaxLog = 512 * 1024, kKeepLog = 256 * 1024;

// The support address: fixed, the mail link is built only from it and plain text.
const char *kSupport = "support@dmajorsound.com";

// The system AAFUGO runs on, for the log and the mail.
const char *systemName() {
#if defined(_WIN32)
  return "Windows";
#elif defined(__APPLE__)
  return "macOS";
#else
  return "Linux";
#endif
}

// Now as "2026-12-14 08:12:03" (with `stamp`) or "2026-12-14" (without).
std::string now(bool stamp) {
  std::time_t t = std::time(nullptr);
  std::tm *tm = std::localtime(&t);
  char b[32] = "";
  if (tm) std::strftime(b, sizeof b, stamp ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d", tm);
  return b;
}

// Adds one line, with the time and its level, to the end of the log.
void write(const char *level, const std::string &text) {
  if (g_log.empty()) return;
  std::ofstream f(g_log, std::ios::app | std::ios::binary);
  if (f) f << now(true) << "  " << level << "  " << text << "\n";
}

// Cuts a long log down to its last part, starting at a whole line.
void trim() {
  std::error_code ec;
  if (!fs::exists(g_log, ec) || fs::file_size(g_log, ec) <= kMaxLog) return;
  std::ifstream in(g_log, std::ios::binary);
  std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  size_t from = all.size() - kKeepLog;
  size_t nl = all.find('\n', from);
  std::ofstream out(g_log, std::ios::binary | std::ios::trunc);
  if (out) out << all.substr(nl == std::string::npos ? from : nl + 1);
}

// Encodes text for a mail link: letters, digits and a few safe signs stay, everything else becomes %XX.
std::string urlEncode(const std::string &s) {
  std::string o;
  char b[4];
  for (unsigned char c : s) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
        c == '_' || c == '~') {
      o += (char)c;
    } else {
      snprintf(b, sizeof b, "%%%02X", c);
      o += b;
    }
  }
  return o;
}

// Hands a mailto: link to the system, which opens the user's mail program (no shell in between).
void openMailLink(const std::string &url) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, NULL, 0);
  std::vector<wchar_t> w((size_t)n);
  MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, w.data(), n);
  ShellExecuteW(NULL, L"open", w.data(), NULL, NULL, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
  const char *tool = "/usr/bin/open";
#else
  const char *tool = "xdg-open";
#endif
  pid_t pid;
  char *argv[] = {(char *)tool, (char *)url.c_str(), NULL};
  if (posix_spawnp(&pid, tool, NULL, NULL, argv, environ) == 0) {
    std::thread([pid]() {
      int st;
      waitpid(pid, &st, 0);
    }).detach();
  }
#endif
}

}  // namespace

// Starts the log (see log.h).
void logInit(const std::string &folder) {
  std::error_code ec;
  fs::path dir = fs::u8path(folder);
  fs::create_directories(dir, ec);
  g_log = dir / "aafugo.log";
  g_marker = dir / "aafugo.running";
  trim();
  write("INFO  ", std::string("AAFUGO ") + AAFUGO_VERSION_STRING + " started on " + systemName() + ".");

  // A marker left from last time: REAPER did not quit normally while AAFUGO was loaded.
  if (fs::exists(g_marker, ec))
    logError("The last REAPER session did not end normally (REAPER crashed or was force-quit).", true);
  std::ofstream(g_marker, std::ios::binary | std::ios::trunc) << now(true) << "\n";
}

// Removes the crash marker on a normal quit (see log.h).
void logShutdown() {
  std::error_code ec;
  if (!g_marker.empty()) fs::remove(g_marker, ec);
  write("INFO  ", "REAPER quit normally.");
}

void logInfo(const std::string &text) {
  write("INFO  ", text);
}

void logError(const std::string &text, bool serious) {
  g_errors++;
  if (serious) g_serious++;
  write(serious ? "SEVERE" : "ERROR ", text);
}

int logErrorCount() {
  return g_errors;
}

int logSeriousCount() {
  return g_serious;
}

std::string logPath() {
  return g_log.u8string();
}

void logAcknowledge() {
  g_errors = g_serious = 0;
}

// Copies the log into a folder of the user's choice (see log.h).
std::string logSaveCopy(const std::string &folder) {
  std::error_code ec;
  fs::path to = fs::u8path(folder) / fs::u8path("AAFUGO log " + now(false) + ".txt");
  fs::copy_file(g_log, to, fs::copy_options::overwrite_existing, ec);
  return ec ? "" : to.u8string();
}

// Opens a mail to support with the subject and a note to attach the log (see log.h).
void logOpenSupportMail(const std::string &attachPath) {
  std::string subject = std::string("AAFUGO ") + AAFUGO_VERSION_STRING + " log (" + systemName() + ")";
  std::string body =
      "Hello dmajorsound,\n\nAAFUGO ran into a problem. What I did:\n\n\n"
      "Please attach the log file before sending. It is open in a window next to this mail:\n" +
      attachPath + "\n";
  openMailLink(std::string("mailto:") + kSupport + "?subject=" + urlEncode(subject) + "&body=" + urlEncode(body));
}

}  // namespace aafugo
