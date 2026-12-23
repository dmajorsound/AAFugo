// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The remembered choices (see settings.h).

#include "settings.h"

#include <vector>

#include "reaper_api.h"
#include "theme.h"

namespace aafugo {

// The settings section stays "AAFUGO" in capitals, as before the app was called AAFugo, so the
// choices made with an older version are kept (Bernd's renaming to AAFugo, 2026-12-14, commit e17631b).
static const char *const kSection = "AAFUGO";

std::string setting(const char *key) {
  const char *value = GetExtState(kSection, key);
  return value ? value : "";
}

void setSetting(const char *key, const std::string &value) {
  SetExtState(kSection, key, value.c_str(), true);
}

bool flagSetting(const char *key, bool standard) {
  const std::string value = setting(key);
  return value.empty() ? standard : value[0] == '1';
}

void setFlagSetting(const char *key, bool on) {
  setSetting(key, on ? "1" : "0");
}

std::string projectSetting(const char *key) {
  std::vector<char> value(4096, 0);
  GetProjExtState(nullptr, kSection, key, value.data(), (int)value.size());
  return value.data();
}

void setProjectSetting(const char *key, const std::string &value) {
  SetProjExtState(nullptr, kSection, key, value.c_str());
}

void applyLook() {
  setThemeFromReaper([](const char *key) { return GetThemeColor(key, 0); });
  setThemeMode(setting("look"));
}

}  // namespace aafugo
