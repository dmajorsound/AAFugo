// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The remembered choices. Embedded/linked, rendering, the video copy, the guide mix and the look
// are remembered for every project (REAPER's extension settings). The folder and the file names
// belong to one project, so they are stored in the project itself, and only when they differ
// from the defaults: a project that is renamed or moved then still gets fresh defaults.
// (Introduced with the export window, 2026-12-13, PR #2.)

#pragma once

#include <string>

namespace aafugo {

// REAPER's settings, the same for every project. A flag that was never set has the value `standard`.
std::string setting(const char *key);
void setSetting(const char *key, const std::string &value);
bool flagSetting(const char *key, bool standard);
void setFlagSetting(const char *key, bool on);

// The settings kept in the open project ("" when there is none; setting "" removes it).
std::string projectSetting(const char *key);
void setProjectSetting(const char *key, const std::string &value);

// Gives the windows their colors: System (REAPER's theme colors), Dark or Light, as chosen last time with a click on
// the AAFugo mark. Called before each window, because REAPER's theme may have changed.
void applyLook();

}  // namespace aafugo
