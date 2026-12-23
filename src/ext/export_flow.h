// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export from the menu: saves and reads the project, asks for the destination and the choices, renders what has to
// be rendered, writes the file and shows the boarding pass.

#pragma once

#include "targets.h"

namespace aafugo {

// Runs an export. `target` is the destination the terminal starts with. An unexpected error anywhere in it is caught,
// shown and written to the log instead of taking REAPER down.
void exportSession(ExportTarget target);

}  // namespace aafugo
