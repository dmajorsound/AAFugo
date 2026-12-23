// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The message boxes of the extension (see messages.h).

#include "messages.h"

#include "log.h"
#include "reaper_api.h"

namespace aafugo {

// REAPER's message box: its kinds, and the button it returns for Yes.
enum { kBoxOk = 0, kBoxYesNo = 4, kAnswerYes = 6 };

void showMessage(const std::string &text) {
  ShowMessageBox(text.c_str(), "AAFugo", kBoxOk);
}

bool askYesNo(const std::string &question) {
  return ShowMessageBox(question.c_str(), "AAFugo", kBoxYesNo) == kAnswerYes;
}

void fail(const std::string &text, bool serious) {
  logError(text, serious);
  showMessage(text);
}

}  // namespace aafugo
