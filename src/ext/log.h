// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// AAFugo's log: a small text file in REAPER's resource folder ("AAFUGO/aafugo.log", the folder keeps its old capital
// name) that notes each export and every error. When errors were written since REAPER started, the AAFugo windows show
// a note in the footer; a click saves the log as a file or opens a mail to support@dmajorsound.com.
//
// There are two kinds of errors. A serious one (REAPER crashed last time, an unexpected error inside AAFugo, an
// export that could not be written) makes the note red and blinking. An ordinary one (a guide mix that could not be
// rendered, a folder that could not be created, a project that could not be read) only shows a quiet grey note, so
// it does not distract while working.
//
// A crash of REAPER can't be written down while it happens. Instead AAFugo leaves a marker file while REAPER runs and
// removes it when REAPER quits normally; a marker found at the next start means the last session ended in a crash,
// and that is logged as an error.
//
// Nothing is sent anywhere by itself: the mail opens in the user's own mail program and they send it.
//
// The log is Bernd's request (2026-12-14, commit 34979f7, part of PR #7). The two kinds of errors are his choice of the
// same day (commit f88cf7a): at first every error made the note blink.

#pragma once

#include <string>

namespace aafugo {

// Starts the log in `folder` (created if needed): trims a long log, notes the start and checks for the crash marker.
void logInit(const std::string &folder);

// Removes the crash marker; called when REAPER unloads the extension (a normal quit).
void logShutdown();

// Writes a line to the log. An error also counts for the footer note; a serious one makes it blink.
void logInfo(const std::string &text);
void logError(const std::string &text, bool serious = false);

// The errors written since REAPER started (the crash of the last session included), how many of them are serious,
// and the log file's path.
int logErrorCount();
int logSeriousCount();
std::string logPath();

// Called once the user saved or sent the log: the footer note goes away until the next error.
void logAcknowledge();

// Copies the log into `folder` as "AAFugo log <date>.txt". Returns the new file's path, or "" when it failed.
std::string logSaveCopy(const std::string &folder);

// Opens a new mail to support@dmajorsound.com in the user's mail program, with a subject and a note to attach the
// log file at `attachPath` (a mail link can't attach files itself).
void logOpenSupportMail(const std::string &attachPath);

}  // namespace aafugo
