// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Files and paths (see files.h).

#include "files.h"

#include <cstring>
#ifdef _WIN32
#include <filesystem>
#endif

namespace aafugo {

// Opens a file by its UTF-8 path. On Windows, fopen would read the path in the old ANSI code
// page, so folder or file names with umlauts would not be found; the wide-character version
// takes the path as it is. Mac and Linux take UTF-8 paths directly.
FilePtr openFile(const std::string &path, const char *mode) {
#ifdef _WIN32
  std::wstring w = std::filesystem::u8path(path).wstring();
  std::wstring m(mode, mode + strlen(mode));
  return FilePtr(_wfopen(w.c_str(), m.c_str()));
#else
  return FilePtr(fopen(path.c_str(), mode));
#endif
}

bool readFile(const std::string &path, std::string *content) {
  FilePtr f = openFile(path, "rb");
  if (!f) return false;
  content->clear();
  char buf[1 << 16];
  while (size_t got = fread(buf, 1, sizeof buf, f.get())) content->append(buf, got);
  return true;
}

void seekTo(FILE *f, uint64_t pos) {
#ifdef _WIN32
  _fseeki64(f, (long long)pos, SEEK_SET);
#else
  fseeko(f, (off_t)pos, SEEK_SET);
#endif
}

void skipBytes(FILE *f, uint64_t count) {
#ifdef _WIN32
  _fseeki64(f, (long long)count, SEEK_CUR);
#else
  fseeko(f, (off_t)count, SEEK_CUR);
#endif
}

long long tellPos(FILE *f) {
#ifdef _WIN32
  return _ftelli64(f);
#else
  return (long long)ftello(f);
#endif
}

bool fileExists(const std::string &path) {
  return bool(openFile(path, "rb"));
}

std::string baseName(const std::string &path) {
  size_t s = path.find_last_of("/\\");
  return s == std::string::npos ? path : path.substr(s + 1);
}

std::string stem(const std::string &path) {
  std::string b = baseName(path);
  return b.substr(0, b.find_last_of('.'));
}

std::string dirName(const std::string &path) {
  size_t s = path.find_last_of("/\\");
  return s == std::string::npos ? "." : path.substr(0, s);
}

bool isAbsolute(const std::string &path) {
  return !path.empty() && (path[0] == '/' || (path.size() > 1 && path[1] == ':'));
}

}  // namespace aafugo
