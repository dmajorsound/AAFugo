// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The message boxes of the extension.

#pragma once

#include <string>

namespace aafugo {

// Shows a message with an OK button.
void showMessage(const std::string &text);

// Asks a question. True when the user clicks Yes.
bool askYesNo(const std::string &question);

// Tells the user that something went wrong and writes it to AAFugo's log, so the footer of the
// next AAFugo window shows it and it can be sent to support.
// `serious` marks what should not happen at all; it makes the note blink.
// The log is Bernd's request (2026-12-14, commit 34979f7); blinking only for serious problems is his choice too
// (commit f88cf7a): ordinary errors stay a quiet grey note so they don't distract while working.
void fail(const std::string &text, bool serious = false);

}  // namespace aafugo
