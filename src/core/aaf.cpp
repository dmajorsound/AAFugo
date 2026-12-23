// AAF writer: a compound file (CFB v3) holding the AAF object tree.
// Layout and byte formats follow pyaaf2's output, which Nuendo 13 and OLAAF read (see aaf.h).
//
// How it is checked without Pro Tools or Nuendo: aafugo-cli writes the AAF, pyaaf2 and OLAAF's olaaf-cli read it
// back. Neither of them checks the file header's class id, so the real test stays an import at Bernd's (see the
// header in Cfb::write: that is what they missed before 0.2.2).

#include "aaf.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>

namespace aafugo {

namespace {

#include "aaf_template.inc"

typedef std::string Bytes;

// ------------------------------------------------------------------ little helpers

// Opens a file by its UTF-8 path. On Windows, fopen would read the path in the old ANSI code
// page, so folder or file names with umlauts would not be found; the wide-character version
// takes the path as it is. Mac and Linux take UTF-8 paths directly.
FILE *openFile(const std::string &path, const char *mode) {
#ifdef _WIN32
  std::wstring w = std::filesystem::u8path(path).wstring();
  std::wstring m(mode, mode + strlen(mode));
  return _wfopen(w.c_str(), m.c_str());
#else
  return fopen(path.c_str(), mode);
#endif
}

void put8(Bytes &b, unsigned v) {
  b.push_back((char)(v & 255));
}

// Little-endian writers: AAF and the compound file store every number low byte first.
void put16(Bytes &b, unsigned v) {
  put8(b, v);
  put8(b, v >> 8);
}

void put32(Bytes &b, uint32_t v) {
  put16(b, v & 0xFFFF);
  put16(b, v >> 16);
}

void put64(Bytes &b, uint64_t v) {
  put32(b, (uint32_t)v);
  put32(b, (uint32_t)(v >> 32));
}

// The same as values of their own, for property data.
Bytes u32(uint32_t v) {
  Bytes b;
  put32(b, v);
  return b;
}

Bytes i64(long long v) {
  Bytes b;
  put64(b, (uint64_t)v);
  return b;
}

Bytes u16(unsigned v) {
  Bytes b;
  put16(b, v);
  return b;
}

// Bytes from a hex string ("060e2b34..."): how the fixed AAF identifiers are written in this file.
Bytes hex(const char *h) {
  Bytes b;
  for (size_t i = 0; h[i] && h[i + 1]; i += 2) {
    unsigned v = 0;
    sscanf(h + i, "%2x", &v);
    b.push_back((char)v);
  }
  return b;
}

// UTF-8 -> UTF-16LE, without the terminator
Bytes utf16(const std::string &s) {
  Bytes b;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i];
    uint32_t cp;
    int n;
    if (c < 0x80)
      cp = c, n = 1;
    else if ((c >> 5) == 6)
      cp = c & 0x1F, n = 2;
    else if ((c >> 4) == 14)
      cp = c & 0x0F, n = 3;
    else
      cp = c & 0x07, n = 4;
    for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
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

// A UTF-16LE string with its two-byte terminator, as AAF stores names and text.
Bytes utf16z(const std::string &s) {
  return utf16(s) + std::string(2, '\0');
}

// a class id / AUID string "0d010101-0101-3500-060e-2b3402060101" as stored (GUID, little-endian fields)
Bytes auid(const char *s) {
  unsigned d1, d2, d3, a, b, c, d, e, f, g, h;
  sscanf(s, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", &d1, &d2, &d3, &a, &b, &c, &d, &e, &f, &g, &h);
  Bytes r;
  put32(r, d1);
  put16(r, d2);
  put16(r, d3);
  for (unsigned v : {a, b, c, d, e, f, g, h}) put8(r, v);
  return r;
}

Bytes cls(const char *code) {  // "3500" -> AAF class id 0d010101-0101-3500-060e-2b3402060101
  char s[64];
  snprintf(s, sizeof s, "0d010101-0101-%s-060e-2b3402060101", code);
  return auid(s);
}

// AAF timestamp: year u16, month, day, hour, minute, second, 1/250 s
Bytes timestamp() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  Bytes b;
  put16(b, tm.tm_year + 1900);
  put8(b, tm.tm_mon + 1);
  put8(b, tm.tm_mday);
  put8(b, tm.tm_hour);
  put8(b, tm.tm_min);
  put8(b, tm.tm_sec);
  put8(b, 0);
  return b;
}

// An AAF Rational: numerator and denominator, both 32-bit.
Bytes rational(long num, long den) {
  return u32((uint32_t)num) + u32((uint32_t)den);
}

// a float as an AAF Rational
Bytes rationalOf(double v) {
  const long den = 1000000;
  return rational(std::lround(v * den), den);
}

// indirect values: byte order 'L', the type's AUID, the value
Bytes indirectRational(double v) {
  return Bytes("\x4c", 1) + hex("0001010300000000060e2b3401040101") + rationalOf(v);
}

Bytes indirectString(const std::string &s) {
  return Bytes("\x4c", 1) + hex("0002100100000000060e2b3401040101") + utf16z(s);
}

// weak references into the dictionary: tag (row of the "referenced properties" table), key pid 0x1b01, AUID
enum WeakTag { TAG_DATADEF = 2, TAG_PARAMDEF = 3, TAG_OPDEF = 4, TAG_INTERP = 5, TAG_CONTAINER = 6, TAG_CODEC = 7 };

// A weak reference to a dictionary definition (data, operation, parameter, interpolation,
// container or codec definition). It names the definition by its AUID; the tag says which
// dictionary list to look in (a row of the template's "referenced properties" table).
Bytes weak(WeakTag tag, const Bytes &key) {
  Bytes b;
  put16(b, tag);
  put16(b, 0x1b01);
  put8(b, 16);
  return b + key;
}

const Bytes &DD_SOUND() {
  static Bytes b = hex("0202030100020000060e2b3404010101");
  return b;
}

const Bytes &DD_TIMECODE() {
  static Bytes b = hex("0102030100010000060e2b3404010101");
  return b;
}

const Bytes &OP_DISSOLVE() {
  static Bytes b = hex("41ea3b0c05fcd2118a290050040ef7d2");
  return b;
}

const Bytes &OP_GAIN() {
  static Bytes b = hex("94a82e9d6809d3118a380050040ef7d2");
  return b;
}

const Bytes &OP_PAN() {
  static Bytes b = hex("93a82e9d6809d3118a380050040ef7d2");
  return b;
}

const Bytes &PD_AMPLITUDE() {
  static Bytes b = hex("212396e46722d3118a4c0050040ef7d2");
  return b;
}

const Bytes &PD_PAN() {
  static Bytes b = hex("222396e46722d3118a4c0050040ef7d2");
  return b;
}

const Bytes &INTERP_LINEAR() {
  static Bytes b = hex("a4856c5bde0ed31180a9006008143e6f");
  return b;
}

const Bytes &CONTAINER_AAF() {
  static Bytes b = hex("71b51343bad8d211809b006008143e6f");
  return b;
}

// The container for audio that lives in a file of its own next to the AAF (linked media).
// The AAF SDK's own linked-WAV example names this container for external files.
// Linked media came with the export window (2026-12-13, PR #2); Bernd confirmed the same day that Pro Tools and
// Nuendo open linked AAFs and find the files.
const Bytes &CONTAINER_EXTERNAL() {
  static Bytes b = hex("72b51343bad8d211809b006008143e6f");
  return b;
}

// The WAVE codec. Added in 0.2.2 (2026-12-09, commit 1d7f77b), together with its definition in the template
// (weak-reference tag 7, TAG_CODEC): the audio is described as RIFF WAVE, the way Nuendo writes it.
const Bytes &CODEC_WAVE() {
  static Bytes b = hex("b1090f829bebd211809f006008143e6f");
  return b;
}

const Bytes &USAGE_TOPLEVEL() {
  static Bytes b = hex("0201010d01010007060e2b3404010101");
  return b;
}

std::mt19937_64 &rng() {
  static std::mt19937_64 r((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count());
  return r;
}

// SMPTE UMID: fixed label + 16 random bytes (a version 4 UUID)
Bytes newMobId() {
  Bytes b = hex("060a2b340101010501010f2013000000");
  for (int i = 0; i < 16; i++) b.push_back((char)(rng()() & 255));
  b[16 + 6] = (char)((b[16 + 6] & 0x0F) | 0x40);
  b[16 + 8] = (char)((b[16 + 8] & 0x3F) | 0x80);
  return b;
}

// storage names as pyaaf2 / the AAF SDK shorten them (32 characters with the "-pid" suffix)
std::string squeeze(const std::string &name, size_t size) {
  if (name.size() <= size) return name;
  size_t half = size / 2;
  std::string r;
  for (size_t i = 0; i < size; i++) {
    if (i < half)
      r += name[i];
    else if (i == half)
      r += '-';
    else
      r += name[name.size() - (size - i)];
  }
  return r;
}

// The storage name of a property: "<name>-<pid in hex>", the name shortened to fit (see squeeze).
std::string mangle(const std::string &name, unsigned pid, size_t size) {
  char p[16];
  snprintf(p, sizeof p, "%x", pid);
  size_t maxSize = size - strlen(p) - 2;
  return squeeze(name, maxSize) + "-" + p;
}

// ------------------------------------------------------------------ compound file (CFB v3, 512-byte sectors)

const uint32_t FREESECT = 0xFFFFFFFF, ENDOFCHAIN = 0xFFFFFFFE, FATSECT = 0xFFFFFFFD, DIFSECT = 0xFFFFFFFC,
               NOSTREAM = 0xFFFFFFFF;

struct CfbNode {
  std::string name;  // ASCII
  bool dir = false;
  Bytes clsid = Bytes(16, '\0');
  Bytes data;        // in-memory stream
  Bytes prefix;      // written before the file part (e.g. a WAV header)
  std::string file;  // or a stream read from a file
  uint64_t fileOff = 0;
  uint64_t size = 0;
  std::vector<int> kids;
  uint32_t left = NOSTREAM, right = NOSTREAM, child = NOSTREAM;
  bool red = false;
  uint32_t start = ENDOFCHAIN;
  bool mini = false;
};

class Cfb {
 public:
  std::vector<CfbNode> n;
  Cfb() {
    n.emplace_back();
    n[0].name = "Root Entry";
    n[0].dir = true;
  }
  int addDir(int parent, const std::string &name, const Bytes &clsid) {
    CfbNode d;
    d.name = name;
    d.dir = true;
    d.clsid = clsid;
    n.push_back(d);
    n[parent].kids.push_back((int)n.size() - 1);
    return (int)n.size() - 1;
  }
  int addStream(int parent, const std::string &name, const Bytes &data) {
    CfbNode s;
    s.name = name;
    s.data = data;
    s.size = data.size();
    n.push_back(s);
    n[parent].kids.push_back((int)n.size() - 1);
    return (int)n.size() - 1;
  }
  int addFileStream(int parent, const std::string &name, const std::string &file, uint64_t off, uint64_t size,
                    const Bytes &prefix = Bytes()) {
    CfbNode s;
    s.name = name;
    s.file = file;
    s.fileOff = off;
    s.prefix = prefix;
    s.size = prefix.size() + size;
    n.push_back(s);
    n[parent].kids.push_back((int)n.size() - 1);
    return (int)n.size() - 1;
  }
  bool write(const std::string &path, std::string *err, long long *bytes);

 private:
  static bool less(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) return a.size() < b.size();
    for (size_t i = 0; i < a.size(); i++) {
      int x = toupper((unsigned char)a[i]), y = toupper((unsigned char)b[i]);
      if (x != y) return x < y;
    }
    return false;
  }
  // a balanced binary tree of a storage's children; the deepest level red when the tree isn't full
  uint32_t build(std::vector<int> &v, int lo, int hi, int depth, int full) {
    if (lo > hi) return NOSTREAM;
    int mid = (lo + hi + 1) / 2;
    CfbNode &m = n[v[mid]];
    m.left = build(v, lo, mid - 1, depth + 1, full);
    m.right = build(v, mid + 1, hi, depth + 1, full);
    m.red = depth == full;
    return (uint32_t)v[mid];
  }
};

// Writes the whole compound file:
//   header | directory | mini FAT | mini stream | big streams | FAT | DIFAT
// Streams under 4 KB live in the mini stream (64-byte blocks), larger ones get 512-byte sectors.
// Big streams (the audio) are copied from their files in 1 MB blocks, so memory use stays small.
bool Cfb::write(const std::string &path, std::string *err, long long *bytes) {
  const uint32_t SS = 512, MS = 64, CUTOFF = 4096;

  // 1. Directory trees. Inside every storage, the children are kept as a red-black tree sorted by
  //    name (shorter names first, then case-insensitive). We build a balanced tree, which is
  //    always a valid red-black tree when only the incomplete bottom level is colored red.
  for (auto &d : n) {
    if (!d.dir) continue;
    std::vector<int> k = d.kids;
    std::sort(k.begin(), k.end(), [&](int a, int b) { return less(n[a].name, n[b].name); });
    int cnt = (int)k.size();
    int full = 0;  // levels that are complete
    while ((1 << (full + 1)) - 1 <= cnt) full++;
    // a perfect tree (cnt == 2^full - 1) has no extra level: nothing red
    int redDepth = ((1 << full) - 1 == cnt) ? -1 : full;
    d.child = build(k, 0, cnt - 1, 0, redDepth);
  }

  // 2. The mini stream. Small streams (under 4 KB, most AAF properties) are packed one after the
  //    other into one big "mini stream" in 64-byte blocks; the mini FAT chains those blocks.
  //    This keeps the file small: without it every tiny property would take a full 512-byte sector.
  Bytes miniStream;
  std::vector<uint32_t> miniFat;
  for (size_t i = 1; i < n.size(); i++) {
    CfbNode &s = n[i];
    if (s.dir || s.size == 0) {
      s.start = s.dir ? 0 : ENDOFCHAIN;
      continue;
    }
    if (s.size < CUTOFF && s.file.empty()) {
      s.mini = true;
      uint32_t first = (uint32_t)miniFat.size();
      uint32_t cnt = (uint32_t)((s.size + MS - 1) / MS);
      for (uint32_t k = 0; k < cnt; k++) miniFat.push_back(k + 1 < cnt ? first + k + 1 : ENDOFCHAIN);
      s.start = first;
      miniStream += s.data;
      miniStream.append((size_t)(cnt * MS - s.size), '\0');
    }
  }

  // 3. Sector layout. Count the sectors of every part, then find how many FAT sectors (F) and
  //    DIFAT sectors (D) are needed to map all of them, including the FAT and DIFAT sectors
  //    themselves. One FAT sector maps 128 sectors; the header holds the first 109 FAT
  //    locations, each DIFAT sector 127 more.
  auto secs = [&](uint64_t b) { return (uint32_t)((b + SS - 1) / SS); };
  uint32_t dirSecs = secs(n.size() * 128);
  uint32_t mfSecs = secs(miniFat.size() * 4);
  uint32_t msSecs = secs(miniStream.size());
  uint64_t body = dirSecs + mfSecs + msSecs;
  for (size_t i = 1; i < n.size(); i++)
    if (!n[i].dir && !n[i].mini && n[i].size) body += secs(n[i].size);
  uint32_t F = 1, D = 0;
  while (true) {
    D = F > 109 ? (F - 109 + 126) / 127 : 0;
    if ((uint64_t)F * 128 >= body + F + D) break;
    F++;
  }

  // 4. The FAT: one entry per sector, pointing to the next sector of the same stream.
  //    Everything is laid out in file order, so each chain simply counts up.
  std::vector<uint32_t> fat((size_t)F * 128, FREESECT);
  uint32_t next = 0;
  auto chain = [&](uint32_t count) {
    uint32_t first = next;
    for (uint32_t k = 0; k < count; k++) fat[next + k] = k + 1 < count ? next + k + 1 : ENDOFCHAIN;
    next += count;
    return count ? first : ENDOFCHAIN;
  };
  uint32_t dirStart = chain(dirSecs);
  uint32_t mfStart = chain(mfSecs);
  uint32_t msStart = chain(msSecs);
  n[0].start = msSecs ? msStart : ENDOFCHAIN;
  n[0].size = miniStream.size();
  for (size_t i = 1; i < n.size(); i++)
    if (!n[i].dir && !n[i].mini && n[i].size) n[i].start = chain(secs(n[i].size));
  uint32_t fatStart = next;
  for (uint32_t k = 0; k < F; k++) fat[next++] = FATSECT;
  uint32_t difStart = D ? next : ENDOFCHAIN;
  for (uint32_t k = 0; k < D; k++) fat[next++] = DIFSECT;

  // 5. Write it all out, in the order laid out above. Every part is padded to a full sector.
  FILE *fo = openFile(path, "wb");
  if (!fo) {
    if (err) *err = "can't write " + path;
    return false;
  }
  auto pad = [&](uint64_t size) {
    static const char z[512] = {0};
    uint64_t r = size % SS;
    if (r) fwrite(z, 1, (size_t)(SS - r), fo);
  };

  // The 512-byte header: signature, file kind, version 3 (512-byte sectors), where the
  // directory, mini FAT and DIFAT start, and the first 109 FAT sector numbers.
  // The header's class id says "AAF file, 512-byte sectors" (AAFFileKind_Aaf512Binary): without it
  // the AAF SDK (Nuendo, Pro Tools) refuses the file with AAFRESULT_NOT_AAF_FILE (0x8012001D)
  // Why (2026-12-09, bug, 0.2.2 / commit 1d7f77b): until then Nuendo showed 8012001D and Pro Tools said the file
  // "does not contain data that can be imported", while pyaaf2 and OLAAF read it fine, because they don't check it.
  Bytes h = hex("d0cf11e0a1b11ae1") + auid("42464141-000d-4d4f-060e-2b34010101ff");
  put16(h, 0x3E);
  put16(h, 3);
  put16(h, 0xFFFE);
  put16(h, 9);
  put16(h, 6);
  h += Bytes(6, '\0');
  put32(h, 0);  // directory sectors (v3: 0)
  put32(h, F);
  put32(h, dirStart);
  put32(h, 0);
  put32(h, CUTOFF);
  put32(h, mfSecs ? mfStart : ENDOFCHAIN);
  put32(h, mfSecs);
  put32(h, difStart);
  put32(h, D);
  for (uint32_t k = 0; k < 109; k++) put32(h, k < F ? fatStart + k : FREESECT);
  fwrite(h.data(), 1, h.size(), fo);

  // The directory: one 128-byte entry per storage or stream (name in UTF-16, type, tree
  // links, class id, first sector and size). Empty entries fill up the last sector.
  Bytes dirb;
  for (size_t i = 0; i < n.size(); i++) {
    CfbNode &e = n[i];
    Bytes nm = utf16(e.name);
    if (nm.size() > 62) nm.resize(62);
    Bytes ent = nm + Bytes(64 - nm.size(), '\0');
    put16(ent, (unsigned)(nm.size() + 2));
    put8(ent, i == 0 ? 5 : (e.dir ? 1 : 2));
    put8(ent, e.red ? 0 : 1);
    put32(ent, i == 0 ? NOSTREAM : e.left);
    put32(ent, i == 0 ? NOSTREAM : e.right);
    put32(ent, e.dir || i == 0 ? e.child : NOSTREAM);
    ent += e.clsid;
    put32(ent, 0);
    put64(ent, 0);
    put64(ent, 0);
    put32(ent, e.dir && i != 0 ? 0 : e.start);
    put64(ent, e.dir && i != 0 ? 0 : e.size);
    dirb += ent;
  }
  while (dirb.size() < (size_t)dirSecs * SS) {
    Bytes ent(64, '\0');
    put16(ent, 0);
    put8(ent, 0);
    put8(ent, 1);
    put32(ent, NOSTREAM);
    put32(ent, NOSTREAM);
    put32(ent, NOSTREAM);
    ent += Bytes(16 + 4 + 16, '\0');
    put32(ent, 0);
    put64(ent, 0);
    dirb += ent;
  }
  fwrite(dirb.data(), 1, dirb.size(), fo);

  // Mini FAT and mini stream.
  Bytes mf;
  for (uint32_t v : miniFat) put32(mf, v);
  while (mf.size() < (size_t)mfSecs * SS) put32(mf, FREESECT);
  fwrite(mf.data(), 1, mf.size(), fo);
  fwrite(miniStream.data(), 1, miniStream.size(), fo);
  pad(miniStream.size());

  // The big streams. Audio is copied straight from its source file (behind a small prefix such
  // as the WAV header); if a file turns out shorter than expected, the rest is filled with
  // silence so the layout stays intact.
  std::vector<char> buf(1 << 20);
  for (size_t i = 1; i < n.size(); i++) {
    CfbNode &s = n[i];
    if (s.dir || s.mini || !s.size) continue;
    if (s.file.empty()) {
      fwrite(s.data.data(), 1, s.data.size(), fo);
    } else {
      FILE *fi = openFile(s.file, "rb");
      if (!fi) {
        fclose(fo);
        if (err) *err = "can't read " + s.file;
        return false;
      }
#ifdef _WIN32
      _fseeki64(fi, (long long)s.fileOff, SEEK_SET);
#else
      fseeko(fi, (off_t)s.fileOff, SEEK_SET);
#endif
      fwrite(s.prefix.data(), 1, s.prefix.size(), fo);
      uint64_t left = s.size - s.prefix.size();
      while (left) {
        size_t want = (size_t)std::min<uint64_t>(left, buf.size());
        size_t got = fread(buf.data(), 1, want, fi);
        if (got < want) std::memset(buf.data() + got, 0, want - got);  // a short file: zeros
        fwrite(buf.data(), 1, want, fo);
        left -= want;
        if (!got) {
          while (left) {
            size_t w = (size_t)std::min<uint64_t>(left, buf.size());
            std::memset(buf.data(), 0, w);
            fwrite(buf.data(), 1, w, fo);
            left -= w;
          }
        }
      }
      fclose(fi);
    }
    pad(s.size);
  }

  // Finally the FAT and, for very large files, the DIFAT sectors.
  Bytes fb;
  for (uint32_t v : fat) put32(fb, v);
  fwrite(fb.data(), 1, fb.size(), fo);
  for (uint32_t k = 0; k < D; k++) {
    Bytes db;
    for (uint32_t j = 0; j < 127; j++) {
      uint32_t idx = 109 + k * 127 + j;
      put32(db, idx < F ? fatStart + idx : FREESECT);
    }
    put32(db, k + 1 < D ? difStart + k + 1 : ENDOFCHAIN);
    fwrite(db.data(), 1, db.size(), fo);
  }
  bool ok = !ferror(fo);
  long long total = 0;
#ifdef _WIN32
  total = _ftelli64(fo);
#else
  total = (long long)ftello(fo);
#endif
  fclose(fo);
  if (bytes) *bytes = total;
  if (!ok && err) *err = "write error (disk full?)";
  return ok;
}

// ------------------------------------------------------------------ AAF objects

struct Obj;
struct Prop {
  unsigned pid = 0, fmt = 0x82;
  std::string name;  // property name, for storage names
  int kind = 0;      // 0 data, 1 strong ref, 2 strong vector, 3 strong set, 4 data stream
  Bytes data;
  std::vector<Obj *> objs;
  unsigned keyPid = 0, keySize = 0;
  std::vector<Bytes> keys;
  std::string file;
  uint64_t off = 0, size = 0;
  Bytes prefix;
};

struct Obj {
  Bytes clsid;
  std::vector<Prop> props;
  Obj &set(unsigned pid, const Bytes &v, unsigned fmt = 0x82) {
    Prop p;
    p.pid = pid;
    p.fmt = fmt;
    p.data = v;
    props.push_back(p);
    return *this;
  }
  Obj &ref(unsigned pid, const char *name, Obj *o) {
    Prop p;
    p.pid = pid;
    p.fmt = 0x22;
    p.name = name;
    p.kind = 1;
    p.objs.push_back(o);
    props.push_back(p);
    return *this;
  }
  Prop &vec(unsigned pid, const char *name) {
    for (auto &p : props)
      if (p.pid == pid) return p;
    Prop p;
    p.pid = pid;
    p.fmt = 0x32;
    p.name = name;
    p.kind = 2;
    props.push_back(p);
    return props.back();
  }
  Prop &setOf(unsigned pid, const char *name, unsigned keyPid, unsigned keySize) {
    for (auto &p : props)
      if (p.pid == pid) return p;
    Prop p;
    p.pid = pid;
    p.fmt = 0x3A;
    p.name = name;
    p.kind = 3;
    p.keyPid = keyPid;
    p.keySize = keySize;
    props.push_back(p);
    return props.back();
  }
  Obj &stream(unsigned pid, const char *name, const std::string &file, uint64_t off, uint64_t size,
              const Bytes &prefix = Bytes()) {
    Prop p;
    p.prefix = prefix;
    p.pid = pid;
    p.fmt = 0x42;
    p.name = name;
    p.kind = 4;
    p.file = file;
    p.off = off;
    p.size = size;
    props.push_back(p);
    return *this;
  }
};

class Pool {
 public:
  Obj *make(const char *code) {
    v.emplace_back(new Obj);
    v.back()->clsid = cls(code);
    return v.back().get();
  }

 private:
  std::vector<std::unique_ptr<Obj>> v;
};

// Turns one AAF object into compound-file entries: a "properties" stream with every property
// (pid, stored form, length, value), plus one storage per strong reference, per element of a
// strong-reference vector or set (with its "index" stream), and one stream per data stream.
// The layout and names follow the AAF SDK / pyaaf2 exactly; readers depend on them.
void serialize(Cfb &cfb, int dir, Obj *o) {
  // The "properties" stream starts with a 4-byte header: byte order mark 0x4C ('L', little
  // endian), format version 32 and the number of properties. Then one 6-byte entry per
  // property (pid, stored form, length), and after all entries the values, in the same order.
  Bytes head, body;
  put8(head, 0x4C);
  put8(head, 32);
  put16(head, (unsigned)o->props.size());
  for (auto &p : o->props) {
    if (p.kind == 1) {
      // Strong reference to a single object: the object gets its own storage; the property
      // value is just that storage's name.
      std::string nm = mangle(p.name, p.pid, 32);
      p.data = utf16z(nm);
      int d = cfb.addDir(dir, nm, p.objs[0]->clsid);
      serialize(cfb, d, p.objs[0]);
    } else if (p.kind == 2 || p.kind == 3) {
      // Strong-reference vector (2) or set (3): one storage per element, named "<base>{n}",
      // plus an "<base> index" stream listing the elements. Sets also store each element's
      // key (for definitions that is their AUID), so weak references can find them.
      std::string base = mangle(p.name, p.pid, 22);
      p.data = utf16z(base);
      Bytes idx;
      put32(idx, (uint32_t)p.objs.size());
      put32(idx, (uint32_t)p.objs.size());
      put32(idx, 0xFFFFFFFF);
      if (p.kind == 3) {
        put16(idx, p.keyPid);
        put8(idx, p.keySize);
      }
      for (size_t k = 0; k < p.objs.size(); k++) {
        put32(idx, (uint32_t)k);
        if (p.kind == 3) {
          put32(idx, 1);
          idx += p.keys[k];
        }
        char nm[64];
        snprintf(nm, sizeof nm, "%s{%x}", base.c_str(), (unsigned)k);
        int d = cfb.addDir(dir, nm, p.objs[k]->clsid);
        serialize(cfb, d, p.objs[k]);
      }
      cfb.addStream(dir, base + " index", idx);
    } else if (p.kind == 4) {
      // Data stream (the embedded audio): a stream of its own, filled straight from the file.
      std::string nm = mangle(p.name, p.pid, 32);
      p.data = Bytes("\x55", 1) + utf16z(nm);
      cfb.addFileStream(dir, nm, p.file, p.off, p.size, p.prefix);
    }

    // The entry for this property in the header part, its value in the body part.
    put16(head, p.pid);
    put16(head, p.fmt);
    put16(head, (unsigned)p.data.size());
    body += p.data;
  }
  cfb.addStream(dir, "properties", head + body);
}

// ------------------------------------------------------------------ media

struct WavData {
  uint64_t off = 0, size = 0;
  int channels = 0, bits = 0, rate = 0;
};

// Finds the format and the PCM data of a WAV file. Only the "fmt " and "data" chunks matter;
// everything else (bext, iXML, LIST ...) is skipped. Returns false for anything that isn't PCM WAV.
bool wavData(const std::string &path, WavData *w) {
  FILE *f = openFile(path, "rb");
  if (!f) return false;
  unsigned char h[12];
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
    fclose(f);
    return false;
  }
  uint64_t pos = 12;
  bool fmt = false;
  while (true) {
    unsigned char c[8];
    if (fread(c, 1, 8, f) != 8) break;
    uint32_t size = c[4] | (c[5] << 8) | (c[6] << 16) | ((uint32_t)c[7] << 24);
    pos += 8;
    if (!memcmp(c, "fmt ", 4)) {
      unsigned char d[16];
      if (fread(d, 1, 16, f) != 16) break;
      w->channels = d[2] | (d[3] << 8);
      w->rate = d[4] | (d[5] << 8) | (d[6] << 16) | (d[7] << 24);
      w->bits = d[14] | (d[15] << 8);
      fmt = true;
#ifdef _WIN32
      _fseeki64(f, (long long)(pos + size + (size & 1)), SEEK_SET);
#else
      fseeko(f, (off_t)(pos + size + (size & 1)), SEEK_SET);
#endif
    } else if (!memcmp(c, "data", 4)) {
      w->off = pos;
      w->size = size;
      fclose(f);
      return fmt;
    } else {
#ifdef _WIN32
      _fseeki64(f, (long long)(pos + size + (size & 1)), SEEK_SET);
#else
      fseeko(f, (off_t)(pos + size + (size & 1)), SEEK_SET);
#endif
    }
    pos += size + (size & 1);
  }
  fclose(f);
  return false;
}

// Writes one channel (or the average of all channels, ch = -1) of an interleaved PCM file as mono
// PCM into `out`. `header` is written first: empty for raw PCM (embedded audio, where the AAF
// adds the header itself), or a full WAV header when the result is a WAV file of its own.
bool extractChannel(const std::string &src, const WavData &w, int ch, const std::string &out,
                    const Bytes &header = Bytes()) {
  FILE *fi = openFile(src, "rb");
  if (!fi) return false;
  FILE *fo = openFile(out, "wb");
  if (!fo) {
    fclose(fi);
    return false;
  }
#ifdef _WIN32
  _fseeki64(fi, (long long)w.off, SEEK_SET);
#else
  fseeko(fi, (off_t)w.off, SEEK_SET);
#endif
  if (!header.empty()) fwrite(header.data(), 1, header.size(), fo);
  int nb = w.bits / 8, n = w.channels, frame = nb * n;
  uint64_t frames = w.size / frame;
  std::vector<unsigned char> in((size_t)frame * 65536), outb((size_t)nb * 65536);
  while (frames) {
    size_t cnt = (size_t)std::min<uint64_t>(frames, 65536);
    size_t got = fread(in.data(), frame, cnt, fi);
    if (!got) break;
    for (size_t i = 0; i < got; i++) {
      const unsigned char *fr = &in[i * frame];
      unsigned char *o = &outb[i * nb];
      if (ch >= 0) {
        memcpy(o, fr + ch * nb, nb);
      } else {
        long long sum = 0;
        for (int k = 0; k < n; k++) {
          long long v = 0;
          for (int b = 0; b < nb; b++) v |= (long long)fr[k * nb + b] << (8 * b);
          if (nb > 1 && (v & (1LL << (8 * nb - 1)))) v -= 1LL << (8 * nb);
          if (nb == 1) v -= 128;  // 8-bit WAV is unsigned
          sum += v;
        }
        long long m = sum / n;
        if (nb == 1) m += 128;
        for (int b = 0; b < nb; b++) o[b] = (unsigned char)((m >> (8 * b)) & 255);
      }
    }
    fwrite(outb.data(), nb, got, fo);
    frames -= got;
  }
  bool ok = !ferror(fo);
  fclose(fi);
  fclose(fo);
  return ok;
}

// The header of a mono PCM WAV file: RIFF, "fmt " and "data" chunk heads, 44 bytes. With
// `bext`, a Broadcast WAV "bext" chunk goes between "fmt " and "data": it carries the time
// reference (samples since midnight), so Pro Tools and Nuendo can spot a linked file to its
// original time stamp, and AAFugo as the originator. (The bext part came with linked media, 2026-12-13, PR #2.)
Bytes monoWavHeader(int rate, int bits, uint64_t frames, bool bext = false, uint64_t timeRef = 0,
                    const std::string &description = "") {
  int nb = bits / 8;
  uint64_t dataBytes = frames * (uint64_t)nb;
  const uint32_t bextSize = 602;  // the fixed part of a version 1 bext chunk
  uint64_t riff = 36 + dataBytes + (bext ? 8 + bextSize : 0);
  Bytes h;
  h += "RIFF";
  put32(h, (uint32_t)std::min<uint64_t>(0xFFFFFFFFu, riff));
  h += "WAVEfmt ";
  put32(h, 16);
  put16(h, 1);  // PCM
  put16(h, 1);  // one channel
  put32(h, (uint32_t)rate);
  put32(h, (uint32_t)(rate * nb));
  put16(h, (unsigned)nb);
  put16(h, (unsigned)bits);
  if (bext) {
    // The bext chunk: description (256), originator (32), originator reference (32),
    // date "yyyy-mm-dd" (10), time "hh:mm:ss" (8), time reference (2 x 32 bit), version (2),
    // UMID (64), loudness fields (10), reserved (180). Unused text stays zero.
    Bytes b(bextSize, '\0');
    auto text = [&](size_t at, size_t len, const std::string &v) {
      for (size_t i = 0; i < len && i < v.size(); i++) b[at + i] = v[i];
    };
    text(0, 256, description);
    text(256, 32, "AAFugo");
    std::time_t t = std::time(nullptr);
    char date[16], clock[16];
    std::strftime(date, sizeof date, "%Y-%m-%d", std::localtime(&t));
    std::strftime(clock, sizeof clock, "%H:%M:%S", std::localtime(&t));
    text(320, 10, date);
    text(330, 8, clock);
    for (int i = 0; i < 8; i++) b[338 + i] = (char)((timeRef >> (8 * i)) & 255);
    b[346] = 1;  // version 1
    h += "bext";
    put32(h, bextSize);
    h += b;
  }
  h += "data";
  put32(h, (uint32_t)std::min<uint64_t>(0xFFFFFFFFu, dataBytes));
  return h;
}

// A file path as a "file://" URL, the way AAF locators name linked media: forward slashes,
// a leading slash before a Windows drive letter, and every byte outside the plain URL
// characters written as %XX (so spaces and umlauts survive).
std::string fileUrl(const std::string &absPath) {
  std::string p = absPath;
  std::replace(p.begin(), p.end(), '\\', '/');
  if (p.empty() || p[0] != '/') p = "/" + p;
  std::string u = "file://";
  const char *hexd = "0123456789ABCDEF";
  for (unsigned char c : p) {
    if (isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') {
      u += (char)c;
    } else {
      u += '%';
      u += hexd[c >> 4];
      u += hexd[c & 15];
    }
  }
  return u;
}

// Path helpers: file name, file name without extension, folder.
std::string baseName(const std::string &p) {
  size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? p : p.substr(s + 1);
}

std::string stem(const std::string &p) {
  std::string b = baseName(p);
  size_t d = b.find_last_of('.');
  return d == std::string::npos ? b : b.substr(0, d);
}

std::string dirName(const std::string &p) {
  size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? "." : p.substr(0, s);
}

// ------------------------------------------------------------------ envelopes

// REAPER envelope points -> (fraction 0..1 of the track, value), square points as steps
std::vector<std::pair<double, double>> envPoints(std::vector<EnvPoint> pts, double total) {
  std::sort(pts.begin(), pts.end(), [](const EnvPoint &a, const EnvPoint &b) { return a.time < b.time; });
  auto at = [&](double t) {
    if (t <= pts[0].time) return pts[0].value;
    for (size_t i = 0; i + 1 < pts.size(); i++)
      if (pts[i].time <= t && t <= pts[i + 1].time) {
        if (pts[i].shape == 1 || pts[i + 1].time <= pts[i].time) return pts[i].value;
        return pts[i].value + (pts[i + 1].value - pts[i].value) * (t - pts[i].time) / (pts[i + 1].time - pts[i].time);
      }
    return pts.back().value;
  };
  std::vector<std::pair<double, double>> out{{0.0, at(0.0)}};
  for (size_t i = 0; i < pts.size(); i++) {
    double t = pts[i].time;
    if (t > 0 && t < total) {
      if (i && pts[i - 1].shape == 1) out.push_back({(t - 1e-6) / total, pts[i - 1].value});
      out.push_back({t / total, pts[i].value});
    }
  }
  out.push_back({1.0, at(total)});
  std::vector<std::pair<double, double>> d;
  for (auto &x : out) {
    if (!d.empty() && std::fabs(d.back().first - x.first) < 1e-12)
      d.back() = x;
    else
      d.push_back(x);
  }
  return d;
}

}  // namespace

// ------------------------------------------------------------------ the writer

AafSummary writeAaf(const Session &sessionIn, const std::string &path, const AafOptions &opt) {
  AafSummary sum;

  // ---- the guide mix goes on top, as a track of its own ------------------------------------
  // It is added to a copy of the session as an ordinary first track with one clip, so it runs
  // through exactly the same code as every other track.
  // Bernd's request (0.2.3, 2026-12-10, commit c17db22): the stereo master mix as the top track "Guide", at the
  // video's position. Since 2026-12-13 (PR #3) it is exactly as long as the video.
  Session withGuide;
  const Session *sp = &sessionIn;
  if (!opt.guidePath.empty()) {
    auto src = std::make_shared<Source>();
    src->path = opt.guidePath;
    src->exists = true;
    src->isWav = true;
    probeWav(*src);
    if (src->frames > 0) {
      withGuide = sessionIn;
      Track g;
      g.name = opt.guideName;
      g.channels = src->channels;
      Clip c;
      c.name = opt.guideName;
      c.position = opt.guidePos;
      c.length = src->duration();
      c.source = src;
      g.clips.push_back(c);
      withGuide.tracks.insert(withGuide.tracks.begin(), g);
      sp = &withGuide;
      sum.guide = true;
    }
  }
  const Session &s = *sp;

  // ---- basics -------------------------------------------------------------------------------
  // Audio slots run at the sample rate, timecode slots at the frame rate (rounded: 29.97 -> 30).
  const int sr = s.sampleRate > 0 ? s.sampleRate : 48000;
  const int fps = std::max(1, (int)std::lround(s.fps));
  std::string tmp = opt.tmpDir.empty() ? dirName(path) : opt.tmpDir;
  std::vector<std::string> tmpFiles;

  // Linked media: the audio goes into WAV files of its own in the media folder (created here),
  // and the AAF only points at them. The folder's absolute path goes into the locators.
  std::string mediaDir;
  std::set<std::string> mediaNames;  // file names given out so far, kept unique
  if (opt.linked) {
    mediaDir = opt.mediaDir.empty() ? dirName(path) + "/" + stem(path) + " Audio Files" : opt.mediaDir;
    std::error_code ec;
    std::filesystem::path md = std::filesystem::u8path(mediaDir);
    std::filesystem::create_directories(md, ec);
    if (!std::filesystem::is_directory(md, ec)) {
      sum.error = "can't create the media folder " + mediaDir;
      return sum;
    }
    mediaDir = std::filesystem::absolute(md, ec).u8string();
    sum.mediaDir = mediaDir;
  }
  Pool pool;
  Bytes now = timestamp();

  // ---- object builders ------------------------------------------------------------------------
  // Property ids (pid) and class codes are those of the AAF object specification. The ones used
  // here:
  //   classes   1800 ContentStorage, 3500 CompositionMob, 3600 MasterMob, 3700 SourceMob,
  //             3b00 TimelineMobSlot, 0f00 Sequence, 1100 SourceClip, 0900 Filler,
  //             1700 Transition, 0a00 OperationGroup, 3d00 ConstantValue, 3e00 VaryingValue,
  //             1900 ControlPoint, 1400 Timecode, 2e00 TapeDescriptor, 2c00 WAVEDescriptor,
  //             2300 EssenceData, 3f00 TaggedValue (comments)
  //   mob       4401 MobID, 4402 Name, 4403 Slots, 4404 CreationTime, 4405 LastModified,
  //             4406 UserComments, 4408 UsageCode, 4701 EssenceDescription
  //   slot      4801 SlotID, 4802 SlotName, 4803 Segment, 4804 PhysicalTrackNumber,
  //             4b01 EditRate, 4b02 Origin
  //   component 0201 DataDefinition, 0202 Length
  //   clip      1101 SourceID (the mob it plays), 1102 SourceMobSlotID, 1201 StartTime
  // The ContentStorage holds every mob and every piece of embedded audio (EssenceData).
  Obj *content = pool.make("1800");
  Prop *mobs = &content->setOf(0x1901, "Mobs", 0x4401, 32);

  // A mob goes into the Mobs set, keyed by its MobID (the pointer is fetched again each time,
  // because adding a property can move the property list).
  auto addMob = [&](Obj *m, const Bytes &id) {
    mobs = &content->setOf(0x1901, "Mobs", 0x4401, 32);
    mobs->objs.push_back(m);
    mobs->keys.push_back(id);
  };
  // Embedded audio goes into the EssenceData set, keyed by the id of the SourceMob that owns it.
  auto addEssence = [&](Obj *e, const Bytes &id) {
    Prop &es = content->setOf(0x1902, "EssenceData", 0x2701, 32);
    es.objs.push_back(e);
    es.keys.push_back(id);
  };
  // Name, id and dates every mob carries.
  auto mobProps = [&](Obj *m, const std::string &name, const Bytes &id) {
    m->set(0x4402, utf16z(name)).set(0x4401, id).set(0x4405, now).set(0x4404, now);
  };
  // A timeline slot (a track) on a mob: id, name, edit rate, what it plays, its track number.
  // Every slot carries a PhysicalTrackNumber: without it Nuendo refused the file with 801200CF
  // (AAFRESULT_PROP_NOT_PRESENT), one of the fixes that made the AAF open by 0.2.2 (2026-12-09).
  auto slot = [&](Obj *m, unsigned slotId, const std::string &name, long rate, Obj *seg, unsigned phys) {
    Obj *sl = pool.make("3b00");
    sl->set(0x4801, u32(slotId)).set(0x4802, utf16z(name)).set(0x4b02, i64(0)).set(0x4b01, rational(rate, 1));
    sl->ref(0x4803, "Segment", seg);
    sl->set(0x4804, u32(phys));
    m->vec(0x4403, "Slots").objs.push_back(sl);
    return sl;
  };
  // A clip that plays `length` units of slot `slotId` of mob `mobId`, starting at `start`.
  // An all-zero mob id means "the original source ends here" (used on tape mobs).
  auto sourceClip = [&](long long length, const Bytes &mobId, unsigned slotId, long long start) {
    Obj *c = pool.make("1100");
    c->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02).set(0x202, i64(length));
    c->set(0x1201, i64(start)).set(0x1101, mobId).set(0x1102, u32(slotId));
    return c;
  };
  // A timecode segment (12 hours long, non-drop) that starts at `start` frames.
  auto timecode = [&](long long start) {
    Obj *t = pool.make("1400");
    t->set(0x201, weak(TAG_DATADEF, DD_TIMECODE()), 0x02).set(0x202, i64((long long)fps * 3600 * 12));
    t->set(0x1501, i64(start)).set(0x1502, u16((unsigned)fps)).set(0x1503, Bytes(1, '\0'));
    return t;
  };

  // ---- media -------------------------------------------------------------------------------
  // For every source file and channel a clip plays, AAF wants a chain of three mobs:
  //   MasterMob  (what the editor sees as the clip's media, e.g. "Rain.L")
  //     -> SourceMob with the WAVEDescriptor and the embedded audio (EssenceData)
  //       -> tape SourceMob with the file's BWF timecode (one per file, shared by its channels)
  // masterFor() builds that chain once per (file, channel) and returns the MasterMob's id.
  struct Tape {
    Bytes id;
  };
  std::map<std::string, Tape> tapes;
  std::map<std::pair<std::string, int>, Bytes> masters;  // (file, channel or -1) -> master mob id
  auto masterFor = [&](const Source &src, int ch) -> Bytes {
    auto key = std::make_pair(src.path, ch);
    auto it = masters.find(key);
    if (it != masters.end()) return it->second;

    // the file's format; formats a mixer's DAW can't take stay out (the clip becomes a gap)
    WavData w;
    if (!wavData(src.path, &w) || (w.bits != 16 && w.bits != 24 && w.bits != 32 && w.bits != 8)) return Bytes();
    long long frames = (long long)(w.size / (uint64_t)((w.bits / 8) * w.channels));
    std::string base = baseName(src.path);

    // the tape mob, once per file: slot 1 audio, slot 2 timecode
    Tape &tp = tapes[src.path];
    if (tp.id.empty()) {
      tp.id = newMobId();
      Obj *tape = pool.make("3700");
      mobProps(tape, stem(src.path), tp.id);
      Obj *empty = sourceClip((long long)src.timeRef + frames + (long long)sr * 3600, Bytes(32, '\0'), 0, 0);
      slot(tape, 1, "", sr, empty, 1);
      slot(tape, 2, "", fps, timecode(0), 2);
      tape->ref(0x4701, "EssenceDescription", pool.make("2e00"));
      addMob(tape, tp.id);
    }

    // the media name the mixer sees: "Rain.L" / "Rain.R" for stereo, "Rain.3" for more channels
    // Why mono per channel (0.2.0, 2026-11-28, commit b57c9d1): Nuendo 13 always reads embedded audio as mono (an
    // interleaved stereo essence came out as noise), ignores the Audio Channel Combiner and writes stereo itself as
    // mono pairs. Pro Tools, Avid and OLAAF join .L / .R into a stereo clip again. Rejected: interleaved stereo
    // essence.
    std::string name = base;
    if (ch < 0)
      name = stem(src.path) + ".mono";
    else if (w.channels == 2)
      name = stem(src.path) + (ch == 0 ? ".L" : ".R");
    else if (w.channels > 2)
      name = stem(src.path) + "." + std::to_string(ch + 1);

    // The channel's audio. Embedded: the file itself when mono, else one channel (or the
    // downmix) staged as raw PCM in a temporary file next to the export (deleted when the AAF
    // is written). Linked: always a mono Broadcast WAV of its own in the media folder, named
    // after the media ("Rain.L.wav"), with the original time stamp in its bext chunk.
    std::string file = src.path, mediaFile;
    uint64_t off = w.off, size = (uint64_t)frames * (w.bits / 8) * w.channels;
    if (opt.linked) {
      // a mono file keeps its own name, without a second ".wav"
      const std::string mediaName = name == base ? stem(src.path) : name;
      std::string fn = mediaName, low;
      for (int k = 2;; k++) {  // two different source folders can hold files of the same name
        low = fn;
        std::transform(low.begin(), low.end(), low.begin(), ::tolower);
        if (mediaNames.insert(low).second) break;
        fn = mediaName + " " + std::to_string(k);
      }
      mediaFile = mediaDir + "/" + fn + ".wav";
      Bytes header = monoWavHeader(w.rate, w.bits, (uint64_t)frames, true, src.timeRef, name);
      if (!extractChannel(src.path, w, ch < 0 ? -1 : (w.channels > 1 ? ch : 0), mediaFile, header)) return Bytes();
      sum.mediaFiles++;
    } else if (w.channels > 1 || ch < 0) {
      char nm[64];
      snprintf(nm, sizeof nm, ".aafugo_%zu_%d.pcm", tmpFiles.size(), ch);
      file = tmp + "/" + nm;
      if (!extractChannel(src.path, w, ch, file)) return Bytes();
      tmpFiles.push_back(file);
      off = 0;
      size = (uint64_t)frames * (w.bits / 8);
    }

    // the SourceMob that owns the audio
    Bytes srcId = newMobId(), mmId = newMobId();
    Obj *sm = pool.make("3700");
    mobProps(sm, name + ".PHYS", srcId);
    slot(sm, 1, "", sr, sourceClip(frames, tp.id, 1, (long long)src.timeRef), 1);
    // RIFF WAVE, the way Nuendo writes it (and Pro Tools reads it): a WAVEDescriptor whose
    // Summary is the mono file's 44-byte header. Embedded, the essence is the whole mono WAV
    // inside the AAF; linked, the descriptor carries a locator with the file's URL instead.
    // Why (0.2.2, 2026-12-09, commit 1d7f77b): rejected the PCMDescriptor used before; Nuendo opened it, Pro Tools did
    // not reliably.
    Bytes wav = monoWavHeader(w.rate, w.bits, (uint64_t)frames);
    Obj *desc = pool.make("2c00");
    desc->set(0x3801, wav).set(0x3001, rational(w.rate, 1)).set(0x3002, i64(frames));
    desc->set(0x3004, weak(TAG_CONTAINER, opt.linked ? CONTAINER_EXTERNAL() : CONTAINER_AAF()), 0x02);
    desc->set(0x3005, weak(TAG_CODEC, CODEC_WAVE()), 0x02);
    if (opt.linked) {
      Obj *loc = pool.make("3200");  // NetworkLocator
      loc->set(0x4001, utf16z(fileUrl(mediaFile)));
      desc->vec(0x2f01, "Locator").objs.push_back(loc);
    }
    sm->ref(0x4701, "EssenceDescription", desc);
    addMob(sm, srcId);

    // the MasterMob the composition's clips point at
    Obj *mm = pool.make("3600");
    mobProps(mm, name, mmId);
    slot(mm, 1, "", sr, sourceClip(frames, srcId, 1, 0), 1);
    addMob(mm, mmId);

    // the audio itself (embedded only): header + PCM, streamed from the file when the AAF is written
    if (!opt.linked) {
      Obj *ed = pool.make("2300");
      ed->set(0x2701, srcId);
      ed->stream(0x2702, "Data", file, off, size, wav);
      addEssence(ed, srcId);
    }
    masters[key] = mmId;
    return mmId;
  };

  // ---- the composition ---------------------------------------------------------------------
  // The CompositionMob is the session: a timecode track (TC1) and one track per channel and lane.
  // Its comments carry the export details and the plugin lists, which AAF can't carry as plugins.
  Bytes compId = newMobId();
  Obj *comp = pool.make("3500");
  mobProps(comp, s.name, compId);
  comp->set(0x4408, USAGE_TOPLEVEL());
  if (opt.comments) {
    auto comment = [&](const std::string &k, const std::string &v) {
      Obj *t = pool.make("3f00");
      t->set(0x5001, utf16z(k.substr(0, 64))).set(0x5003, indirectString(v));
      comp->vec(0x4406, "UserComments").objs.push_back(t);
    };
    char b[160];
    snprintf(b, sizeof b, "Exported from REAPER with AAFugo. Start %s, %d Hz, %g fps.", s.tc(0).c_str(), sr, s.fps);
    comment("AAFugo", b);
    auto list = [](const std::vector<Plugin> &fx) {
      std::string r;
      for (auto &p : fx) r += (r.empty() ? "" : "; ") + p.name + (p.bypassed ? " (bypassed)" : "");
      return r;
    };
    for (auto &t : s.tracks)
      if (!t.fx.empty()) comment((t.isFolder ? "Folder " : "Track ") + t.name, list(t.fx));
    if (!s.masterFx.empty()) comment("Master", list(s.masterFx));
  }
  slot(comp, 1, "TC1", fps, timecode(std::llround(s.offset * fps)), 1);
  addMob(comp, compId);

  // ---- unique track names ------------------------------------------------------------------
  // Pro Tools renames duplicates on import, Nuendo shows them twice: the second gets " (2)".
  // The number is kept apart from the name, so that shortening a long name never cuts it off
  // (2026-12-12, bug, PR #1: the 31-character cut used to swallow the " (2)").
  std::map<std::string, int> seen;
  std::vector<std::string> dupTail;
  for (auto &t : s.tracks) {
    int k = ++seen[t.name];
    dupTail.push_back(k == 1 ? "" : " (" + std::to_string(k) + ")");
    if (k > 1) sum.renamed++;
  }

  // ---- timeline builders -------------------------------------------------------------------
  // A fade or crossfade: a Transition with a "Mono Audio Dissolve". In a sequence a transition
  // overlaps the components on both sides of it by its length; `cut` is where the edit point is
  // (0 = start: fade-in, len = end: fade-out, len/2 = centered crossfade).
  // An AAF crossfade is always symmetric, so an uneven REAPER crossfade is evened out; the Pre-Flight says where.
  auto transition = [&](long long len, long long cut) {
    Obj *t = pool.make("1700");
    t->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02).set(0x202, i64(len)).set(0x1802, i64(cut));
    Obj *og = pool.make("0a00");
    og->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02)
        .set(0x202, i64(len))
        .set(0xb01, weak(TAG_OPDEF, OP_DISSOLVE()), 0x02);
    t->ref(0x1801, "OperationGroup", og);
    return t;
  };
  // Silence between clips (and the room fades need on the silent side).
  auto filler = [&](long long len) {
    Obj *f = pool.make("0900");
    f->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02).set(0x202, i64(len));
    return f;
  };
  // An effect (gain or pan) wrapped around one input segment.
  auto opGroup = [&](const Bytes &op, long long len, Obj *input) {
    Obj *og = pool.make("0a00");
    og->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02).set(0x202, i64(len)).set(0xb01, weak(TAG_OPDEF, op), 0x02);
    og->vec(0xb02, "InputSegments").objs.push_back(input);
    return og;
  };
  // A fixed effect parameter (clip gain, track level, pan).
  auto constant = [&](Obj *og, const Bytes &param, double v) {
    Obj *c = pool.make("3d00");
    c->set(0x4c01, param).set(0x4d01, indirectRational(v));
    Prop &ps = og->setOf(0xb03, "Parameters", 0x1b01, 16);
    ps.objs.push_back(c);
    ps.keys.push_back(param);
  };
  // An automated effect parameter: control points at fractions (0..1) of the segment's length,
  // straight lines between them (REAPER's square points arrive here as steps, see envPoints).
  auto varying = [&](Obj *og, const Bytes &param, const std::vector<std::pair<double, double>> &pts) {
    Obj *v = pool.make("3e00");
    v->set(0x4c01, param).set(0x4e01, weak(TAG_INTERP, INTERP_LINEAR()), 0x02);
    for (auto &p : pts) {
      Obj *cp = pool.make("1900");
      cp->set(0x1a03, rationalOf(p.first)).set(0x1a02, indirectRational(p.second)).set(0x1a04, Bytes(1, '\x01'));
      v->vec(0x4e02, "PointList").objs.push_back(cp);
    }
    Prop &ps = og->setOf(0xb03, "Parameters", 0x1b01, 16);
    ps.objs.push_back(v);
    ps.keys.push_back(param);
  };

  // ---- the tracks ----------------------------------------------------------------------------
  // Every REAPER track becomes one AAF track per channel (mono pairs .L / .R for stereo) and per
  // lane (stacked clips go to "Name 2", "Name 3" ...). Folders without clips leave no track.
  unsigned slotId = 1, phys = 1;
  for (size_t ti = 0; ti < s.tracks.size(); ti++) {
    const Track &tr = s.tracks[ti];
    auto tl = lanes(tr, sr);
    if (!tl.empty()) sum.tracks++;
    for (size_t li = 0; li < tl.size(); li++) {
      auto &clips = tl[li];

      // the lane is as wide as its widest clip (after the item channel modes)
      int nch = 1;
      for (auto *c : clips) nch = std::max(nch, c->channels());
      for (int ch = 0; ch < nch; ch++) {
        // The track name: "Name", duplicates "Name (2)", lanes "Name 2", channels "Name.L" / "Name.R".
        // For Pro Tools only the name itself is shortened to fit 31 characters; the number, lane
        // and channel endings always stay whole, and umlauts are never cut in half.
        std::string suffix = nch == 1 ? "" : (nch == 2 ? (ch ? ".R" : ".L") : "." + std::to_string(ch + 1));
        std::string tail = dupTail[ti] + (li == 0 ? "" : " " + std::to_string(li + 1)) + suffix;
        std::string trackName = fitName(tr.name, tail, opt.nameLimit > 0 ? opt.nameLimit : 0);

        // The track's level at a project time in seconds: its volume envelope (straight lines, square
        // points as steps) or its fader, times the folder level when folders are folded in. Used when the
        // level rides on the clips (Resolve).
        const double folderLevel = opt.foldFolders ? tr.folderGain : 1.0;
        auto trackLevel = [&](double t) {
          const auto &ev = tr.volEnv;
          if (ev.empty()) return tr.volume * folderLevel;
          double v = ev.back().value;
          if (t <= ev.front().time)
            v = ev.front().value;
          else
            for (size_t i = 0; i + 1 < ev.size(); i++)
              if (ev[i].time <= t && t < ev[i + 1].time) {
                double span = ev[i + 1].time - ev[i].time;
                v = (ev[i].shape == 1 || span <= 0)
                        ? ev[i].value
                        : ev[i].value + (ev[i + 1].value - ev[i].value) * (t - ev[i].time) / span;
                break;
              }
          return std::max(0.0, v) * folderLevel;
        };

        // The sequence: fillers, clips and transitions in order. `cur` is where the timeline
        // stands, `total` the sequence's length (a transition overlaps its neighbours, so it
        // counts negative).
        Obj *seq = pool.make("0f00");
        seq->set(0x201, weak(TAG_DATADEF, DD_SOUND()), 0x02);
        Prop *comps = &seq->vec(0x1001, "Components");
        long long cur = 0, total = 0;
        const LaneEdit *prev = nullptr;
        auto push = [&](Obj *o, long long len, bool isTransition) {
          comps = &seq->vec(0x1001, "Components");
          comps->objs.push_back(o);
          total += isTransition ? -len : len;
        };

        // Positions, crossfades and fades in samples, already fitted so that no two
        // transitions lie over each other (Pro Tools turns those into hard cuts; 2026-12-13, PR #5).
        auto plan = planLane(clips, sr, opt.fades);
        for (size_t k = 0; k < clips.size(); k++) {
          const Clip *c = clips[k];
          const LaneEdit &e = plan[k];
          long long p = e.pos, L = e.len;
          if (e.xfadeIn > 0) {
            // a crossfade: the overlap becomes a centered transition between the two clips
            push(transition(e.xfadeIn, e.xfadeIn / 2), e.xfadeIn, true);
            sum.crossfades++;
          } else {
            // a gap: the previous clip's fade-out, silence, this clip's fade-in. The filler is
            // as long as the gap plus both fades, because the fade transitions overlap it.
            long long fo = prev ? prev->fadeOut : 0;
            long long fi = e.fadeIn;
            long long gap = p - cur;
            if (fo > 0) {
              push(transition(fo, fo), fo, true);
              sum.fades++;
            }
            if (gap + fo + fi > 0) push(filler(gap + fo + fi), gap + fo + fi, false);
            if (fi > 0) {
              push(transition(fi, 0), fi, true);
              sum.fades++;
            }
          }

          // the clip: which source channel this track plays (after the item's channel mode),
          // its media, its start inside the file and its gain
          auto cmap = c->chanmap();
          int srcch = cmap[std::min<size_t>(ch, cmap.size() - 1)];
          Bytes mm = masterFor(*c->source, srcch);
          long long start = std::llround(c->offset * sr) + e.head;
          Obj *seg;
          if (mm.empty()) {
            seg = filler(L);  // unreadable media: keep the timing
          } else if (opt.trackLevelOnClips) {
            // Resolve: the track level rides on the clip. Points at the clip's start and end and at every
            // envelope point in between, each times the clip's own gain; a level that never moves inside the
            // clip becomes a fixed clip gain, and 0 dB adds nothing.
            // Why (2026-12-14, Bernd's tests in Resolve, commits 80e628d and 221c715, PR #8): Fairlight reads clip
            // gain, also as a curve (VaryingValue), but drops track volume and its automation without a word.
            // Rejected: one general AAF for Nuendo, Resolve and Logic alike (commit a7d878f, the same day); Resolve
            // lost every track level with it, so it got a target of its own.
            seg = sourceClip(L, mm, 1, start);
            double cg = opt.gains ? c->gain : 1.0;
            double t0 = double(p) / sr, t1 = double(p + L) / sr;
            std::vector<std::pair<double, double>> pts{{0.0, trackLevel(t0) * cg}};
            for (auto &ep : tr.volEnv)
              if (ep.time > t0 && ep.time < t1) {
                // a square point holds the old value up to the point, then jumps
                double before = trackLevel(ep.time - 1e-6) * cg, after = trackLevel(ep.time) * cg;
                if (std::fabs(before - after) > 1e-9) pts.push_back({(ep.time - 1e-6 - t0) / (t1 - t0), before});
                pts.push_back({(ep.time - t0) / (t1 - t0), after});
              }
            pts.push_back({1.0, trackLevel(t1) * cg});
            // two envelope points at the same time leave one control point (the later one wins)
            std::vector<std::pair<double, double>> d;
            for (auto &x : pts)
              if (!d.empty() && std::fabs(d.back().first - x.first) < 1e-9)
                d.back() = x;
              else
                d.push_back(x);
            pts.swap(d);
            bool moves = false;
            for (auto &x : pts) moves = moves || std::fabs(x.second - pts[0].second) > 1e-6;
            if (moves) {
              Obj *og = opGroup(OP_GAIN(), L, seg);
              varying(og, PD_AMPLITUDE(), pts);
              seg = og;
              sum.gains++;
            } else if (std::fabs(pts[0].second - 1.0) > 1e-6) {
              Obj *og = opGroup(OP_GAIN(), L, seg);
              constant(og, PD_AMPLITUDE(), pts[0].second);
              seg = og;
              sum.gains++;
            }
            sum.clips++;
          } else {
            seg = sourceClip(L, mm, 1, start);
            if (opt.gains && std::fabs(c->gain - 1.0) > 1e-6) {
              Obj *og = opGroup(OP_GAIN(), L, seg);
              constant(og, PD_AMPLITUDE(), c->gain);
              seg = og;
              sum.gains++;
            }
            sum.clips++;
          }
          push(seg, L, false);
          cur = p + L;
          prev = &e;
        }

        // the last clip's fade-out needs a filler to fade into
        if (prev && prev->fadeOut > 0) {
          long long fo = prev->fadeOut;
          push(transition(fo, fo), fo, true);
          push(filler(fo), fo, false);
          sum.fades++;
        }
        // The sequence's length must not be 0: a missing length was another cause of Nuendo's 801200CF (by 0.2.2).
        seq->set(0x202, i64(total));

        // Track pan (inside) and level (outside), as OperationGroups around the sequence, the
        // way Avid writes them. AAF pan: 0 left, 0.5 center, 1 right. A stereo pair is panned
        // hard left / right; folder faders above the track are multiplied into its level when the
        // user switches on "Add folder levels to the tracks" (2026-12-14, PR #8; 0.2 always did).
        // Not carried (Pre-Flight says so): pan on stereo tracks, folder pan and folder automation,
        // curve shapes other than linear and square (they become straight lines).
        Obj *node = seq;
        double totalS = double(total) / sr;
        if (nch == 2 || (nch == 1 && (!tr.panEnv.empty() || std::fabs(tr.pan) > 1e-6))) {
          Obj *og = opGroup(OP_PAN(), total, node);
          if (nch == 1 && !tr.panEnv.empty() && totalS > 0) {
            auto pts = envPoints(tr.panEnv, totalS);
            for (auto &x : pts) x.second = (std::max(-1.0, std::min(1.0, x.second)) + 1.0) / 2.0;
            varying(og, PD_PAN(), pts);
            sum.panAutomation++;
          } else {
            double pan = nch == 2 ? double(ch) : (std::max(-1.0, std::min(1.0, tr.pan)) + 1.0) / 2.0;
            constant(og, PD_PAN(), pan);
            sum.pans++;
          }
          node = og;
        }
        double fg = opt.foldFolders ? tr.folderGain : 1.0;
        if (opt.trackLevelOnClips) {
          // the level already rides on the clips (see above): the track stays at 0 dB
        } else if (!tr.volEnv.empty() && totalS > 0) {
          Obj *og = opGroup(OP_GAIN(), total, node);
          auto pts = envPoints(tr.volEnv, totalS);
          for (auto &x : pts) x.second = std::max(0.0, x.second) * fg;
          varying(og, PD_AMPLITUDE(), pts);
          sum.volumeAutomation++;
          node = og;
        } else if (std::fabs(tr.volume * fg - 1.0) > 1e-6) {
          Obj *og = opGroup(OP_GAIN(), total, node);
          constant(og, PD_AMPLITUDE(), tr.volume * fg);
          sum.trackGains++;
          node = og;
        }

        slot(comp, ++slotId, trackName, sr, node, phys++);
      }
    }
  }

  // ---- the file -------------------------------------------------------------------------------
  // The template brings the object model (MetaDictionary), the dictionary, the header and the
  // weak-reference table, exactly as pyaaf2 wrote them. Only the header's LastModified date is
  // set to now. Our ContentStorage goes under the header as "Content-3b03".
  // The template exists since 0.2.0 (2026-11-28, commit b57c9d1) and is made with tools/make_aaf_template.py from a
  // pyaaf2 file; only the content (mobs and audio) is written here.
  Cfb cfb;
  std::map<std::string, int> dirs{{"/", 0}};
  for (auto &e : kAafTemplate) {
    std::string p = e.path;
    Bytes clsid((const char *)kAafTemplateBlob + e.clsid, 16);
    if (p == "/") {
      cfb.n[0].clsid = clsid;
      continue;
    }
    size_t sl = p.find_last_of('/');
    std::string parent = sl == 0 ? "/" : p.substr(0, sl), name = p.substr(sl + 1);
    int pd = dirs.count(parent) ? dirs[parent] : 0;
    if (e.dir) {
      dirs[p] = cfb.addDir(pd, name, clsid);
    } else {
      Bytes data((const char *)kAafTemplateBlob + e.off, e.len);
      if (p == "/Header-2/properties") {
        // LastModified (0x3b02) = now
        unsigned cnt = (unsigned char)data[2] | ((unsigned char)data[3] << 8);
        size_t off = 4 + 6 * cnt;
        for (unsigned i = 0; i < cnt; i++) {
          const unsigned char *en = (const unsigned char *)data.data() + 4 + 6 * i;
          unsigned pid = en[0] | (en[1] << 8), len = en[4] | (en[5] << 8);
          if (pid == 0x3b02 && len == 8) data.replace(off, 8, now);
          off += len;
        }
      }
      cfb.addStream(pd, name, data);
    }
  }
  int hdr = dirs.count("/Header-2") ? dirs["/Header-2"] : 0;
  int cs = cfb.addDir(hdr, "Content-3b03", content->clsid);
  serialize(cfb, cs, content);

  std::string err;
  sum.ok = cfb.write(path, &err, &sum.bytes);
  if (!sum.ok) sum.error = err;
  for (auto &f : tmpFiles) std::remove(f.c_str());
  return sum;
}

}  // namespace aafugo
