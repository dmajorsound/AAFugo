// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// What REAPER renders for an export: the items that would sound different without it, and the guide mix. Both leave the
// session and the user's render settings as they were.

#pragma once

#include <filesystem>
#include <string>

namespace aafugo {

// Renders the items with take FX, pitch, playrate or stretch markers to new takes, saves a copy of the project with
// them, then undoes the render: the session stays as it was, the copy points at the rendered files. Returns the copy's
// path, or "" when no item needs it.
std::string saveRenderedCopy(const std::string &projectFile);

// Renders the master mix (stereo WAV, project sample rate) of start..end into dir/name.wav. Returns the file's path, or
// "" when it could not be rendered.
std::string renderGuide(const std::filesystem::path &dir, const std::string &name, double start, double end,
                        int sampleRate);

}  // namespace aafugo
