// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The action "Sort non-audio items onto their own tracks".

#pragma once

namespace aafugo {

// Moves non-audio items (MIDI, video, notes ...) onto their own "NON-AUDIO - ..." tracks in the open
// project, in one undo step.
void sortNonAudioItems();

}  // namespace aafugo
