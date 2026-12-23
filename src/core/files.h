// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Small helpers for files and paths. All paths in AAFugo are UTF-8.
//
// Why a file of its own (2026-12-23, code cleanup asked for by Bernd): the session reader, the AAF writer and the
// DAWproject writer each had their own copy of these helpers, and only the AAF writer's copy opened paths with umlauts
// correctly on Windows. Now there is one copy, and every reader and writer gets the correct one.
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace aafugo {

// Closes a file when its handle goes out of scope, so no early return can leave a file open.
struct FileCloser {
  void operator()(FILE *f) const { fclose(f); }
};
typedef std::unique_ptr<FILE, FileCloser> FilePtr;

// Opens a file by its UTF-8 path (mode as for fopen). Empty when it can't be opened.
FilePtr openFile(const std::string &path, const char *mode);

// Reads a whole file. Returns false when it can't be opened.
bool readFile(const std::string &path, std::string *content);

// Moves to a position in a file, or by a distance from where it stands, and tells the position. Unlike fseek and
// ftell they also work past 2 GB on Windows.
void seekTo(FILE *f, uint64_t pos);
void skipBytes(FILE *f, uint64_t count);
long long tellPos(FILE *f);

// True when the file exists and can be opened for reading.
bool fileExists(const std::string &path);

// The parts of a path: file name, file name without extension, folder ("." when the path has none).
std::string baseName(const std::string &path);
std::string stem(const std::string &path);
std::string dirName(const std::string &path);

// True for a path from the root of a disk ("/Users/...", "C:\...").
bool isAbsolute(const std::string &path);

}  // namespace aafugo
