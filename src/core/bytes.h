// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Numbers and text as the bytes of a file. WAV, AAF and zip store every number low byte first (little endian).
#pragma once

#include <cstdint>
#include <string>

namespace aafugo {

typedef std::string Bytes;

// Append a number of 8, 16, 32 or 64 bits.
void put8(Bytes &b, unsigned v);
void put16(Bytes &b, unsigned v);
void put32(Bytes &b, uint32_t v);
void put64(Bytes &b, uint64_t v);

// Read a number of 16, 32 or 64 bits from raw bytes.
unsigned get16(const void *from);
uint32_t get32(const void *from);
uint64_t get64(const void *from);

}  // namespace aafugo
