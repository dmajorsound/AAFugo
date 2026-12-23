// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Writing a compound file (see compound_file.h). The parts of the file, in this order:
//   header | directory | mini FAT | mini stream | large streams | FAT | DIFAT
// Streams under 4 KB live in the mini stream (64-byte blocks), larger ones get 512-byte sectors.
// Large streams (the audio) are written block by block from their files, so memory use stays small.

#include "compound_file.h"

#include <algorithm>
#include <cctype>

#include "files.h"

namespace aafugo {

namespace {

const uint32_t kSector = 512, kMiniBlock = 64, kMiniLimit = 4096;
const uint32_t kDirEntry = 128;                                                      // bytes per directory entry
const unsigned kEmptyEntry = 0, kFolderEntry = 1, kStreamEntry = 2, kRootEntry = 5;  // kinds of directory entries
const uint32_t kFreeSector = 0xFFFFFFFF, kFatSector = 0xFFFFFFFD, kDifatSector = 0xFFFFFFFC;  // marks in the FAT
const uint32_t kFatInHeader = 109;  // the header names the first 109 FAT sectors ...
const uint32_t kFatPerDifat = 127;  // ... and every DIFAT sector 127 more

uint32_t sectorsFor(uint64_t bytes) {
  return (uint32_t)((bytes + kSector - 1) / kSector);
}

// Fills up with zeros to a full sector.
void padToSector(Bytes *b) {
  b->resize((size_t)sectorsFor(b->size()) * kSector, '\0');
}

void writeZeros(FILE *out, uint64_t count) {
  static const char zeros[1 << 16] = {0};
  while (count) {
    const size_t n = (size_t)std::min<uint64_t>(count, sizeof zeros);
    fwrite(zeros, 1, n, out);
    count -= n;
  }
}

void write(FILE *out, const Bytes &b) {
  fwrite(b.data(), 1, b.size(), out);
}

// The order of names in a folder: shorter names first, then by letters, big or small alike.
bool nameLess(const std::string &a, const std::string &b) {
  if (a.size() != b.size()) return a.size() < b.size();
  for (size_t i = 0; i < a.size(); i++) {
    const int x = toupper((unsigned char)a[i]), y = toupper((unsigned char)b[i]);
    if (x != y) return x < y;
  }
  return false;
}

}  // namespace

Bytes utf16(const std::string &s) {
  Bytes b;
  b.reserve(2 * s.size());
  for (size_t i = 0; i < s.size();) {
    // The first byte of a UTF-8 character says how many bytes it has (n).
    const unsigned char c = (unsigned char)s[i];
    uint32_t cp;
    size_t n;
    if (c < 0x80)
      cp = c, n = 1;
    else if ((c >> 5) == 6)
      cp = c & 0x1F, n = 2;
    else if ((c >> 4) == 14)
      cp = c & 0x0F, n = 3;
    else
      cp = c & 0x07, n = 4;
    for (size_t k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
    i += n;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      put16(b, 0xD800 | (cp >> 10));
      put16(b, 0xDC00 | (cp & 0x3FF));
    } else {
      put16(b, cp);
    }
  }
  return b;
}

// ------------------------------------------------------------------ building

CompoundFile::CompoundFile() {
  Node root;
  root.name = "Root Entry";
  root.folder = true;
  nodes_.push_back(std::move(root));
}

int CompoundFile::add(int parent, Node node) {
  const int id = (int)nodes_.size();
  nodes_.push_back(std::move(node));
  nodes_[parent].children.push_back(id);
  return id;
}

int CompoundFile::addFolder(int parent, const std::string &name, const Bytes &classId) {
  Node n;
  n.name = name;
  n.folder = true;
  n.classId = classId;
  return add(parent, std::move(n));
}

void CompoundFile::addStream(int parent, const std::string &name, Bytes data) {
  Node n;
  n.name = name;
  n.size = data.size();
  n.data = std::move(data);
  add(parent, std::move(n));
}

void CompoundFile::addLargeStream(int parent, const std::string &name, uint64_t size, StreamWriter writer) {
  Node n;
  n.name = name;
  n.size = size;
  n.writer = std::move(writer);
  add(parent, std::move(n));
}

// ------------------------------------------------------------------ writing

long long CompoundFile::write(const std::string &path, std::string *error) {
  buildTrees();
  fillMiniStream();
  const Layout l = layOut();

  FilePtr file = openFile(path, "wb");
  if (!file) {
    *error = "can't write " + path;
    return -1;
  }
  FILE *out = file.get();
  aafugo::write(out, header(l));
  aafugo::write(out, directory());

  Bytes miniFat;
  for (uint32_t v : miniFat_) put32(miniFat, v);
  miniFat.resize((size_t)l.miniFatSectors * kSector, '\xFF');  // free entries
  aafugo::write(out, miniFat);
  padToSector(&miniStream_);
  aafugo::write(out, miniStream_);

  for (const Node &n : nodes_)
    if (!n.folder && !n.mini && n.size && !writeLargeStream(n, out, error)) return -1;

  // Finally the FAT and, for very large files, the DIFAT sectors.
  Bytes fat;
  fat.reserve(fat_.size() * 4);
  for (uint32_t v : fat_) put32(fat, v);
  aafugo::write(out, fat);
  Bytes difat;
  for (uint32_t k = 0; k < l.difatSectors; k++) {
    for (uint32_t j = 0; j < kFatPerDifat; j++) {
      const uint32_t i = kFatInHeader + k * kFatPerDifat + j;
      put32(difat, i < l.fatSectors ? l.fatStart + i : kFreeSector);
    }
    put32(difat, k + 1 < l.difatSectors ? l.difatStart + k + 1 : kEndOfChain);
  }
  aafugo::write(out, difat);

  const long long size = tellPos(out);
  if (fflush(out) || ferror(out)) {
    *error = "write error (disk full?)";
    return -1;
  }
  return size;
}

// Inside every folder, the children are kept as a red-black tree sorted by
// name (shorter names first, then case-insensitive). We build a balanced tree, which is
// always a valid red-black tree when only the incomplete bottom level is colored red.
void CompoundFile::buildTrees() {
  for (size_t i = 0; i < nodes_.size(); i++) {
    if (!nodes_[i].folder) continue;
    std::vector<int> sorted = nodes_[i].children;
    std::sort(sorted.begin(), sorted.end(), [&](int a, int b) { return nameLess(nodes_[a].name, nodes_[b].name); });
    const int count = (int)sorted.size();
    int full = 0;  // levels that are complete
    while ((1 << (full + 1)) - 1 <= count) full++;
    // a perfect tree (count == 2^full - 1) has no extra level: nothing red
    const int redDepth = (1 << full) - 1 == count ? -1 : full;
    nodes_[i].child = buildTree(sorted, 0, count - 1, 0, redDepth);
  }
}

// The middle of the range is the top of its tree, the two halves become the trees to its left and right.
uint32_t CompoundFile::buildTree(const std::vector<int> &sorted, int lo, int hi, int depth, int redDepth) {
  if (lo > hi) return kNone;
  const int mid = (lo + hi + 1) / 2;
  Node &n = nodes_[sorted[mid]];
  n.left = buildTree(sorted, lo, mid - 1, depth + 1, redDepth);
  n.right = buildTree(sorted, mid + 1, hi, depth + 1, redDepth);
  n.red = depth == redDepth;
  return (uint32_t)sorted[mid];
}

// Small streams (under 4 KB, most AAF properties) are packed one after the
// other into one big "mini stream" in 64-byte blocks; the mini FAT chains those blocks.
// This keeps the file small: without it every tiny property would take a full 512-byte sector.
void CompoundFile::fillMiniStream() {
  for (Node &n : nodes_) {
    if (n.folder || n.writer || n.size == 0 || n.size >= kMiniLimit) continue;
    n.mini = true;
    n.start = (uint32_t)miniFat_.size();
    const uint32_t blocks = (uint32_t)((n.size + kMiniBlock - 1) / kMiniBlock);
    for (uint32_t k = 1; k < blocks; k++) miniFat_.push_back(n.start + k);
    miniFat_.push_back(kEndOfChain);
    miniStream_ += n.data;
    miniStream_.resize(miniFat_.size() * kMiniBlock, '\0');
  }
}

// Gives every part its sectors and fills the FAT: one entry per sector, pointing to the next sector of the same
// stream. Everything is laid out in file order, so each chain simply counts up.
CompoundFile::Layout CompoundFile::layOut() {
  Layout l;
  const uint32_t dirSectors = sectorsFor((uint64_t)nodes_.size() * kDirEntry);
  const uint32_t miniSectors = sectorsFor(miniStream_.size());
  l.miniFatSectors = sectorsFor(miniFat_.size() * 4);
  uint64_t body = (uint64_t)dirSectors + l.miniFatSectors + miniSectors;
  for (const Node &n : nodes_)
    if (!n.folder && !n.mini) body += sectorsFor(n.size);

  // Find how many FAT and DIFAT sectors are needed to map all sectors, including the FAT and DIFAT sectors
  // themselves. One FAT sector maps 128 sectors.
  l.fatSectors = 0;
  do {
    l.fatSectors++;
    l.difatSectors = l.fatSectors > kFatInHeader ? (l.fatSectors - kFatInHeader + kFatPerDifat - 1) / kFatPerDifat : 0;
  } while ((uint64_t)l.fatSectors * 128 < body + l.fatSectors + l.difatSectors);

  fat_.assign((size_t)l.fatSectors * 128, kFreeSector);
  uint32_t next = 0;
  auto chain = [&](uint32_t count) -> uint32_t {
    if (!count) return kEndOfChain;
    const uint32_t first = next;
    for (; next < first + count; next++) fat_[next] = next + 1;
    fat_[next - 1] = kEndOfChain;
    return first;
  };
  l.dirStart = chain(dirSectors);
  l.miniFatStart = chain(l.miniFatSectors);
  nodes_[kRoot].start = chain(miniSectors);  // the root's own content is the mini stream
  nodes_[kRoot].size = miniStream_.size();
  for (Node &n : nodes_)
    if (!n.folder && !n.mini && n.size) n.start = chain(sectorsFor(n.size));
  l.fatStart = next;
  for (uint32_t k = 0; k < l.fatSectors; k++) fat_[next++] = kFatSector;
  l.difatStart = l.difatSectors ? next : kEndOfChain;
  for (uint32_t k = 0; k < l.difatSectors; k++) fat_[next++] = kDifatSector;
  return l;
}

// The 512-byte header: signature, file kind, version 3 (512-byte sectors), where the
// directory, mini FAT and DIFAT start, and the first 109 FAT sector numbers.
// The header's class id says "AAF file, 512-byte sectors" (AAFFileKind_Aaf512Binary, 42464141-000d-4d4f-060e-
// 2b34010101ff): without it the AAF SDK (Nuendo, Pro Tools) refuses the file with AAFRESULT_NOT_AAF_FILE (0x8012001D)
// Why (2026-12-09, bug, 0.2.2 / commit 1d7f77b): until then Nuendo showed 8012001D and Pro Tools said the file
// "does not contain data that can be imported", while pyaaf2 and OLAAF read it fine, because they don't check it.
Bytes CompoundFile::header(const Layout &l) const {
  Bytes h("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8);
  h += Bytes("AAFB\x0d\x00OM\x06\x0e\x2b\x34\x01\x01\x01\xff", 16);
  put16(h, 0x3E);
  put16(h, 3);       // version 3
  put16(h, 0xFFFE);  // low byte first
  put16(h, 9);       // sector size 2^9
  put16(h, 6);       // mini block size 2^6
  h += Bytes(6, '\0');
  put32(h, 0);  // directory sectors (v3: 0)
  put32(h, l.fatSectors);
  put32(h, l.dirStart);
  put32(h, 0);
  put32(h, kMiniLimit);
  put32(h, l.miniFatStart);
  put32(h, l.miniFatSectors);
  put32(h, l.difatStart);
  put32(h, l.difatSectors);
  for (uint32_t k = 0; k < kFatInHeader; k++) put32(h, k < l.fatSectors ? l.fatStart + k : kFreeSector);
  return h;
}

// The directory: one 128-byte entry per folder or stream (name in UTF-16, type, tree
// links, class id, first sector and size). Empty entries fill up the last sector.
Bytes CompoundFile::directory() const {
  Bytes dir;
  dir.reserve((nodes_.size() + 3) * kDirEntry);
  auto entry = [&](const Node &n, unsigned type, size_t nameBytes) {
    Bytes name = utf16(n.name);
    name.resize(64, '\0');
    dir += name;
    put16(dir, (unsigned)nameBytes);
    put8(dir, type);
    put8(dir, n.red ? 0 : 1);
    put32(dir, n.left);
    put32(dir, n.right);
    put32(dir, n.child);
    dir += n.classId;
    put32(dir, 0);  // state bits
    put64(dir, 0);  // created
    put64(dir, 0);  // modified
    put32(dir, type == kStreamEntry || type == kRootEntry ? n.start : 0);
    put64(dir, n.size);
  };
  for (size_t i = 0; i < nodes_.size(); i++) {
    const Node &n = nodes_[i];
    const size_t nameBytes = std::min<size_t>(2 * n.name.size(), 62) + 2;
    entry(n, i == kRoot ? kRootEntry : n.folder ? kFolderEntry : kStreamEntry, nameBytes);
  }
  while (dir.size() % kSector) entry(Node(), kEmptyEntry, 0);
  return dir;
}

// Writes a large stream and pads it to full sectors. If its source turns out shorter than expected, the rest is filled
// with zeros (silence), so the layout stays intact.
bool CompoundFile::writeLargeStream(const Node &n, FILE *out, std::string *error) const {
  const long long start = tellPos(out);
  if (!n.writer)
    aafugo::write(out, n.data);
  else if (!n.writer(out, error))
    return false;
  const uint64_t written = (uint64_t)(tellPos(out) - start), room = (uint64_t)sectorsFor(n.size) * kSector;
  if (written < room) writeZeros(out, room - written);
  return true;
}

}  // namespace aafugo
