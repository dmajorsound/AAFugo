// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Loads a file over HTTPS: WinHTTP on Windows, the system's libcurl on macOS (and Linux, if present), nothing where
// neither exists. The call waits for the whole answer, so it belongs on a background thread.

#pragma once

#include <functional>
#include <string>

namespace aafugo {

// How long to wait for an answer: a quick check gives up within seconds, so a missing network never shows; a download
// may take as long as it needs, as long as data keeps coming.
enum class Patience { kQuick, kDownload };

struct HttpRequest {
  std::string url;     // an https:// address
  std::string accept;  // the Accept header, or "" for none of our own
  Patience patience = Patience::kQuick;
  std::function<void(long long)> onSize;             // called with the file's size once it is known (optional)
  std::function<bool(const char *, size_t)> onData;  // takes each piece as it arrives; false stops the transfer
};

// Loads the file. Redirects are followed. Returns false, with the reason in *error, unless all of it arrived with the
// answer "200 OK".
bool httpGet(const HttpRequest &request, std::string *error);

}  // namespace aafugo
