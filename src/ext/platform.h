// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The window functions of the system: the Windows API, or SWELL, the Windows-like layer REAPER provides on macOS and
// Linux.

#pragma once

// Without this, windows.h and swell.h define min and max as macros, which breaks the standard library's own.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include "swell.h"
#endif
