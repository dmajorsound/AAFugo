// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// A minimal zip writer: stored entries (no compression - audio doesn't compress anyway), CRC32,
// central directory. Entries up to 4 GB each, archive up to 4 GB.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "files.h"

namespace aafugo {

class ZipWriter {
 public:
  explicit ZipWriter(const std::string &path);

  // Adds a file from memory, or one from disk. After an error, further calls do nothing.
  void addData(const std::string &name, const std::string &data);
  void addFile(const std::string &name, const std::string &path);

  // Writes the central directory; the zip is only valid after this. Returns false with the reason in error().
  bool close();
  const std::string &error() const { return error_; }

 private:
  struct Entry {
    std::string name;
    uint32_t crc, size, offset;
  };
  bool ok() const { return error_.empty(); }
  uint32_t position();
  void writeLocalHeader(const Entry &e);

  FilePtr out_;
  std::vector<Entry> entries_;
  std::string error_;  // empty = fine so far
};

}  // namespace aafugo
