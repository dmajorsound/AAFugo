// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// AAF objects (see aaf_objects.h). The layout and names follow the AAF SDK / pyaaf2 exactly; readers depend on them.

#include "aaf_objects.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <random>

namespace aafugo {
namespace aaf {

namespace {

// Bytes from a hex string ("060e2b34..."): how the fixed AAF identifiers are written in this file.
Bytes hex(const char *digits) {
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  Bytes b;
  for (; digits[0] && digits[1]; digits += 2) b.push_back((char)(value(digits[0]) << 4 | value(digits[1])));
  return b;
}

// Names of folders and streams have at most 32 characters. pyaaf2 and the AAF SDK shorten longer ones like this:
// the first half, a dash, the end.
std::string squeeze(const std::string &name, size_t size) {
  if (name.size() <= size) return name;
  const size_t half = size / 2;
  return name.substr(0, half) + "-" + name.substr(name.size() - (size - half - 1));
}

// The storage name of a property: "<name>-<pid in hex>", the name shortened to fit (see squeeze).
std::string storageName(const Property &p, size_t size) {
  char pid[16];
  std::snprintf(pid, sizeof pid, "-%x", (unsigned)p.pid);
  const std::string ending = pid;
  return squeeze(p.name, size - ending.size() - 1) + ending;
}

// Stores one object in a folder of its own.
void storeObject(CompoundFile &file, int parent, const std::string &name, const Object &o) {
  o.store(file, file.addFolder(parent, name, o.classId()));
}

// Stores a list or set: one folder per element, named "<base>{n}",
// plus an "<base> index" stream listing the elements. Sets also store each element's
// key (for definitions that is their AUID), so weak references can find them.
void storeCollection(CompoundFile &file, int folder, const std::string &base, const Property &p) {
  const bool isSet = p.form == Form::ReferenceSet;
  Bytes index;
  put32(index, (uint32_t)p.objects.size());
  put32(index, (uint32_t)p.objects.size());
  put32(index, 0xFFFFFFFF);
  if (isSet) {
    put16(index, (unsigned)p.keyPid);
    put8(index, (unsigned)p.keys[0].size());
  }
  for (size_t k = 0; k < p.objects.size(); k++) {
    put32(index, (uint32_t)k);
    if (isSet) {
      put32(index, 1);
      index += p.keys[k];
    }
    char number[16];
    std::snprintf(number, sizeof number, "{%x}", (unsigned)k);
    storeObject(file, folder, base + number, *p.objects[k]);
  }
  file.addStream(folder, base + " index", std::move(index));
}

}  // namespace

// ------------------------------------------------------------------ objects

// The class id is 0d010101-0101-<code>-060e-2b3402060101, stored as a GUID.
Object::Object(ClassId id) : classId_(hex("0101010d0101") + uint16((unsigned)id) + hex("060e2b3402060101")) {}

Object &Object::set(Pid pid, Bytes value) {
  properties_.push_back({pid, Form::Data, "", std::move(value)});
  return *this;
}

Object &Object::setWeak(Pid pid, Bytes reference) {
  properties_.push_back({pid, Form::WeakReference, "", std::move(reference)});
  return *this;
}

Object &Object::setObject(Pid pid, const char *name, Object *o) {
  properties_.push_back({pid, Form::Reference, name, "", {o}});
  return *this;
}

// The list or set with this id; it is made when the first object goes in.
Property &Object::collection(Pid pid, Form form, const char *name) {
  for (auto &p : properties_)
    if (p.pid == pid) return p;
  properties_.push_back({pid, form, name});
  return properties_.back();
}

void Object::append(Pid pid, const char *name, Object *o) {
  collection(pid, Form::ReferenceList, name).objects.push_back(o);
}

void Object::insert(Pid pid, const char *name, Pid keyPid, const Bytes &key, Object *o) {
  Property &p = collection(pid, Form::ReferenceSet, name);
  p.keyPid = keyPid;
  p.objects.push_back(o);
  p.keys.push_back(key);
}

void Object::setStream(Pid pid, const char *name, uint64_t size, CompoundFile::StreamWriter writer) {
  Property p{pid, Form::Stream, name};
  p.streamSize = size;
  p.streamWriter = std::move(writer);
  properties_.push_back(std::move(p));
}

// Turns the object into compound-file entries: a "properties" stream with every property
// (pid, stored form, length, value), plus one folder per object it refers to and one stream per data stream.
void Object::store(CompoundFile &file, int folder) const {
  // The "properties" stream starts with a 4-byte header: byte order mark 0x4C ('L', little
  // endian), format version 32 and the number of properties. Then one 6-byte entry per
  // property (pid, stored form, length), and after all entries the values, in the same order.
  Bytes head, body;
  put8(head, 0x4C);
  put8(head, 32);
  put16(head, (unsigned)properties_.size());
  for (auto &p : properties_) {
    // The value of a reference or a stream is the name of the folder or stream it is stored in.
    Bytes value;
    switch (p.form) {
      case Form::Data:
      case Form::WeakReference:
        value = p.data;
        break;
      case Form::Reference: {
        const std::string name = storageName(p, 32);
        value = text(name);
        storeObject(file, folder, name, *p.objects[0]);
        break;
      }
      case Form::ReferenceList:
      case Form::ReferenceSet: {
        const std::string base = storageName(p, 22);
        value = text(base);
        storeCollection(file, folder, base, p);
        break;
      }
      case Form::Stream: {
        const std::string name = storageName(p, 32);
        value = "\x55" + text(name);
        file.addLargeStream(folder, name, p.streamSize, p.streamWriter);
        break;
      }
    }
    put16(head, (unsigned)p.pid);
    put16(head, (unsigned)p.form);
    put16(head, (unsigned)value.size());
    body += value;
  }
  file.addStream(folder, "properties", head + body);
}

// ------------------------------------------------------------------ values

Bytes uint16(unsigned v) {
  Bytes b;
  put16(b, v);
  return b;
}

Bytes uint32(uint32_t v) {
  Bytes b;
  put32(b, v);
  return b;
}

Bytes int64(long long v) {
  Bytes b;
  put64(b, (uint64_t)v);
  return b;
}

Bytes text(const std::string &s) {
  return utf16(s) + Bytes(2, '\0');
}

Bytes rational(long whole) {
  return uint32((uint32_t)whole) + uint32(1);
}

Bytes rationalOf(double v) {
  const long millionths = 1000000;
  return uint32((uint32_t)std::lround(v * millionths)) + uint32((uint32_t)millionths);
}

Bytes indirectRational(double v) {
  static const Bytes kType = "\x4c" + hex("0001010300000000060e2b3401040101");
  return kType + rationalOf(v);
}

Bytes indirectText(const std::string &s) {
  static const Bytes kType = "\x4c" + hex("0002100100000000060e2b3401040101");
  return kType + text(s);
}

Bytes timestampNow() {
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

// SMPTE UMID: fixed label + 16 random bytes (a version 4 UUID)
Bytes newMobId() {
  static std::mt19937_64 random((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count());
  Bytes b = hex("060a2b340101010501010f2013000000");
  for (int i = 0; i < 16; i++) b.push_back((char)(random() & 255));
  b[16 + 6] = (char)((b[16 + 6] & 0x0F) | 0x40);
  b[16 + 8] = (char)((b[16 + 8] & 0x3F) | 0x80);
  return b;
}

// ------------------------------------------------------------------ the dictionary

namespace {

// Which list of the dictionary a definition is in: a row of the template's "referenced properties" table.
enum DictionaryList {
  kDataDefinitions = 2,
  kParameterDefinitions = 3,
  kOperationDefinitions = 4,
  kInterpolations = 5,
  kContainers = 6,
  kCodecs = 7
};

struct DefinitionEntry {
  DictionaryList list;
  Bytes id;
};

const DefinitionEntry &entry(Definition d) {
  // In the order of the Definition enum.
  static const DefinitionEntry kEntries[] = {
      {kDataDefinitions, hex("0202030100020000060e2b3404010101")},       // Sound
      {kDataDefinitions, hex("0102030100010000060e2b3404010101")},       // Timecode
      {kOperationDefinitions, hex("41ea3b0c05fcd2118a290050040ef7d2")},  // Dissolve
      {kOperationDefinitions, hex("94a82e9d6809d3118a380050040ef7d2")},  // Gain
      {kOperationDefinitions, hex("93a82e9d6809d3118a380050040ef7d2")},  // Pan
      {kParameterDefinitions, hex("212396e46722d3118a4c0050040ef7d2")},  // Amplitude
      {kParameterDefinitions, hex("222396e46722d3118a4c0050040ef7d2")},  // PanPosition
      {kInterpolations, hex("a4856c5bde0ed31180a9006008143e6f")},        // Linear
      {kContainers, hex("71b51343bad8d211809b006008143e6f")},            // EmbeddedContainer

      // ExternalContainer, for audio that lives in a file of its own next to the AAF (linked media).
      // The AAF SDK's own linked-WAV example names this container for external files.
      // Linked media came with the export window (2026-12-13, PR #2); Bernd confirmed the same day that Pro Tools and
      // Nuendo open linked AAFs and find the files.
      {kContainers, hex("72b51343bad8d211809b006008143e6f")},

      // WaveCodec. Added in 0.2.2 (2026-12-09, commit 1d7f77b), together with its definition in the template
      // (the list kCodecs): the audio is described as RIFF WAVE, the way Nuendo writes it.
      {kCodecs, hex("b1090f829bebd211809f006008143e6f")},
  };
  return kEntries[(size_t)d];
}

}  // namespace

const Bytes &definitionId(Definition d) {
  return entry(d).id;
}

// The list of the dictionary, the property that is the key there, the key's length and the key.
Bytes weakRef(Definition d) {
  Bytes b;
  put16(b, entry(d).list);
  put16(b, (unsigned)Pid::DefinitionId);
  put8(b, 16);
  return b + entry(d).id;
}

Bytes topLevelUsage() {
  return hex("0201010d01010007060e2b3404010101");
}

}  // namespace aaf
}  // namespace aafugo
