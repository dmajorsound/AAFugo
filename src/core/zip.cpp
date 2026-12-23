// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The zip writer (see zip.h).

#include "zip.h"

#include <array>

#include "bytes.h"

namespace aafugo {

namespace {

const uint64_t kMaxSize = 0xFFFFFFFF;  // the largest number a zip can hold without its 64-bit extension

// The zip CRC-32 (polynomial 0xEDB88320), continued from `crc` (0 at the start).
// Eight tables, so that eight bytes go through at once ("slicing by 8", 2026-12-23, performance): every byte of audio
// has to pass here, and one byte at a time took longer than reading and writing the file.
uint32_t crc32(uint32_t crc, const char *data, size_t n) {
  typedef std::array<std::array<uint32_t, 256>, 8> Tables;
  static const Tables t = [] {
    Tables t;
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[0][i] = c;
    }
    for (size_t k = 1; k < 8; k++)
      for (uint32_t i = 0; i < 256; i++) t[k][i] = t[0][t[k - 1][i] & 255] ^ (t[k - 1][i] >> 8);
    return t;
  }();
  crc = ~crc;
  for (; n >= 8; n -= 8, data += 8) {
    const uint32_t a = get32(data) ^ crc, b = get32(data + 4);
    crc = t[7][a & 255] ^ t[6][(a >> 8) & 255] ^ t[5][(a >> 16) & 255] ^ t[4][a >> 24] ^  //
          t[3][b & 255] ^ t[2][(b >> 8) & 255] ^ t[1][(b >> 16) & 255] ^ t[0][b >> 24];
  }
  for (; n; n--, data++) crc = t[0][(crc ^ (unsigned char)*data) & 255] ^ (crc >> 8);
  return ~crc;
}

void write(FILE *out, const Bytes &b) {
  fwrite(b.data(), 1, b.size(), out);
}

// The fields a local header and the central directory have in common.
void putEntry(Bytes *b, uint32_t crc, uint32_t size, size_t nameLength) {
  put16(*b, 20);      // version needed
  put16(*b, 0x0800);  // UTF-8 names
  put16(*b, 0);       // stored, not compressed
  put16(*b, 0);       // time 00:00
  put16(*b, 0x21);    // date 1980-01-01
  put32(*b, crc);
  put32(*b, size);  // compressed size ...
  put32(*b, size);  // ... and real size
  put16(*b, (unsigned)nameLength);
  put16(*b, 0);  // no extra field
}

}  // namespace

ZipWriter::ZipWriter(const std::string &path) : out_(openFile(path, "wb")) {
  if (!out_) error_ = "can't write " + path;
}

// Where the archive stands now. An archive over 4 GB is an error.
uint32_t ZipWriter::position() {
  const uint64_t pos = (uint64_t)tellPos(out_.get());
  if (pos > kMaxSize) error_ = "archive larger than 4 GB";
  return (uint32_t)pos;
}

void ZipWriter::writeLocalHeader(const Entry &e) {
  Bytes h;
  put32(h, 0x04034b50);
  putEntry(&h, e.crc, e.size, e.name.size());
  write(out_.get(), h + e.name);
}

void ZipWriter::addData(const std::string &name, const std::string &data) {
  if (!ok()) return;
  const Entry e{name, crc32(0, data.data(), data.size()), (uint32_t)data.size(), position()};
  if (!ok()) return;
  writeLocalHeader(e);
  write(out_.get(), data);
  entries_.push_back(e);
}

// Copied in blocks. The header stands before the audio but needs its size and checksum, so it is
// written once empty and again when the audio is through.
// Why (2026-12-23, performance): until 0.3.1 every audio file was read twice, once for the checksum and once to copy
// it.
void ZipWriter::addFile(const std::string &name, const std::string &path) {
  if (!ok()) return;
  FilePtr in = openFile(path, "rb");
  if (!in) {
    error_ = "can't read " + path;
    return;
  }
  Entry e{name, 0, 0, position()};
  if (!ok()) return;
  writeLocalHeader(e);
  std::vector<char> buf(1 << 20);
  uint64_t size = 0;
  while (size_t got = fread(buf.data(), 1, buf.size(), in.get())) {
    e.crc = crc32(e.crc, buf.data(), got);
    fwrite(buf.data(), 1, got, out_.get());
    size += got;
    if (size > kMaxSize) {
      error_ = path + " is larger than 4 GB";
      return;
    }
  }
  e.size = (uint32_t)size;
  const uint64_t end = (uint64_t)tellPos(out_.get());
  seekTo(out_.get(), e.offset);
  writeLocalHeader(e);
  seekTo(out_.get(), end);
  entries_.push_back(e);
}

bool ZipWriter::close() {
  if (!ok()) return false;
  const uint32_t start = position();
  if (!ok()) return false;
  Bytes dir;
  for (auto &e : entries_) {
    put32(dir, 0x02014b50);
    put16(dir, 20);  // version made by
    putEntry(&dir, e.crc, e.size, e.name.size());
    put16(dir, 0);  // comment length
    put16(dir, 0);  // disk
    put16(dir, 0);  // attributes
    put32(dir, 0);
    put32(dir, e.offset);
    dir += e.name;
  }
  const uint32_t size = (uint32_t)dir.size();
  put32(dir, 0x06054b50);
  put16(dir, 0);  // this disk ...
  put16(dir, 0);  // ... and the one the directory starts on
  put16(dir, (unsigned)entries_.size());
  put16(dir, (unsigned)entries_.size());
  put32(dir, size);
  put32(dir, start);
  put16(dir, 0);  // no comment
  write(out_.get(), dir);
  if (fflush(out_.get()) || ferror(out_.get())) error_ = "write failed";
  out_.reset();
  return ok();
}

}  // namespace aafugo
