// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Loading over HTTPS (see http.h). Each system has one version of httpGet.
//
// Why one function for both uses (2026-12-23, code cleanup asked for by Bernd): the update check and the download had
// their own copy of the connection code, each for Windows and for libcurl, four in all.

#include "http.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>

#include <cstdlib>
#include <memory>
#include <type_traits>
#include <vector>

#include "../core/text.h"
#elif defined(AAFUGO_HAVE_CURL)
#include <curl/curl.h>
#endif

#include "update.h"

namespace aafugo {

#ifdef _WIN32

// Closes a WinHTTP handle when it goes out of scope.
struct HandleCloser {
  void operator()(HINTERNET h) const { WinHttpCloseHandle(h); }
};
typedef std::unique_ptr<std::remove_pointer<HINTERNET>::type, HandleCloser> Handle;

bool httpGet(const HttpRequest &request, std::string *error) {
  // The address in its two parts: WinHTTP connects to the host first and then asks it for the path.
  const std::string scheme = "https://";
  size_t slash = request.url.find('/', scheme.size());
  if (request.url.compare(0, scheme.size(), scheme) != 0 || slash == std::string::npos) {
    *error = "bad address";
    return false;
  }
  const std::wstring host = wide(request.url.substr(scheme.size(), slash - scheme.size()));
  const std::wstring path = wide(request.url.substr(slash));

  Handle session(WinHttpOpen(L"AAFugo/" AAFUGO_VERSION_STRING, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                             WINHTTP_NO_PROXY_BYPASS, 0));
  *error = "no connection";
  if (!session) return false;
  if (request.patience == Patience::kQuick)
    WinHttpSetTimeouts(session.get(), 4000, 4000, 4000, 6000);
  else
    WinHttpSetTimeouts(session.get(), 10000, 10000, 15000, 30000);

  // Send the request. WinHTTP follows github.com's redirect to its download servers on its own.
  *error = "no connection to GitHub";
  Handle connection(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
  if (!connection) return false;
  Handle call(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
  if (!call) return false;
  if (!request.accept.empty())
    WinHttpAddRequestHeaders(call.get(), wide("Accept: " + request.accept + "\r\n").c_str(), (DWORD)-1L,
                             WINHTTP_ADDREQ_FLAG_ADD);
  if (!WinHttpSendRequest(call.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(call.get(), NULL))
    return false;

  DWORD code = 0, size = sizeof(code);
  WinHttpQueryHeaders(call.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                      &code, &size, WINHTTP_NO_HEADER_INDEX);
  if (code != 200) {
    *error = "GitHub answered " + std::to_string(code);
    return false;
  }
  wchar_t length[32];
  size = sizeof(length);
  if (request.onSize && WinHttpQueryHeaders(call.get(), WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                            length, &size, WINHTTP_NO_HEADER_INDEX))
    request.onSize(_wtoi64(length));

  // Pass the body on in blocks of up to 64 KB.
  std::vector<char> block(1 << 16);
  for (;;) {
    DWORD got = 0;
    if (!WinHttpReadData(call.get(), block.data(), (DWORD)block.size(), &got)) {
      *error = "the connection broke off";
      return false;
    }
    if (!got) break;
    if (!request.onData(block.data(), got)) {
      *error = "could not write the file";
      return false;
    }
  }
  error->clear();
  return true;
}

#elif defined(AAFUGO_HAVE_CURL)

// libcurl calls this with each piece of the file. Returning less than it handed over stops the transfer.
static size_t receive(char *data, size_t itemSize, size_t items, void *request) {
  size_t bytes = itemSize * items;
  return ((const HttpRequest *)request)->onData(data, bytes) ? bytes : 0;
}

// libcurl calls this now and then with how much there is to load.
static int progress(void *request, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
  const HttpRequest *r = (const HttpRequest *)request;
  if (total > 0 && r->onSize) r->onSize((long long)total);
  return 0;
}

bool httpGet(const HttpRequest &request, std::string *error) {
  CURL *c = curl_easy_init();
  if (!c) {
    *error = "no connection";
    return false;
  }
  curl_slist *headers = nullptr;
  if (!request.accept.empty()) headers = curl_slist_append(nullptr, ("Accept: " + request.accept).c_str());
  curl_easy_setopt(c, CURLOPT_URL, request.url.c_str());
  if (headers) curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(c, CURLOPT_USERAGENT, "AAFugo/" AAFUGO_VERSION_STRING);
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);  // github.com sends files from its download servers
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  if (request.patience == Patience::kQuick) {
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 8L);
  } else {
    // A transfer that stalls below 512 bytes per second for 30 seconds is given up.
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 512L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
  }
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, (void *)&request);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, (void *)&request);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  CURLcode result = curl_easy_perform(c);
  long code = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
  curl_slist_free_all(headers);
  curl_easy_cleanup(c);
  error->clear();
  if (result == CURLE_WRITE_ERROR)
    *error = "could not write the file";
  else if (result != CURLE_OK)
    *error = curl_easy_strerror(result);
  else if (code != 200)
    *error = "GitHub answered " + std::to_string(code);
  return error->empty();
}

#else

bool httpGet(const HttpRequest &, std::string *error) {
  *error = "downloads are not available here";
  return false;
}

#endif

}  // namespace aafugo
