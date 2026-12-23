// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Numbers as bytes (see bytes.h).

#include "bytes.h"

namespace aafugo {

void put8(Bytes &b, unsigned v) {
  b.push_back((char)(v & 255));
}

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

unsigned get16(const void *from) {
  auto *b = (const unsigned char *)from;
  return b[0] | (b[1] << 8);
}

uint32_t get32(const void *from) {
  return get16(from) | ((uint32_t)get16((const char *)from + 2) << 16);
}

uint64_t get64(const void *from) {
  return get32(from) | ((uint64_t)get32((const char *)from + 4) << 32);
}

}  // namespace aafugo
