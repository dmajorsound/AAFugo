// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Text helpers (see text.h).

#include "text.h"

#ifdef _WIN32
#include <windows.h>

#include <cwchar>
#endif

namespace aafugo {

// Counts the characters of a UTF-8 text: every byte that does not continue a character
// (continuation bytes look like 10xxxxxx) starts a new one.
// Why (2026-12-12, bug, PR #1): the Pro Tools name limit and its Pre-Flight warning counted bytes, so a name
// with umlauts was flagged and cut too early. Pro Tools counts characters.
size_t utf8Length(const std::string &text) {
  size_t n = 0;
  for (char c : text)
    if (!continuesCharacter(c)) n++;
  return n;
}

// Shortens `base` so that base + tail has at most `limit` characters. The cut is made in front of
// a character's first byte, so umlauts and other multi-byte characters stay whole, and spaces
// left at the end of the cut name are removed ("Regen lange " + ".L" would read "lange .L").
// Why (2026-12-12, bug, PR #1, confirmed by Bernd in Pro Tools): the old cut at 31 bytes split an umlaut in half
// ("lange Ä Version.L" became "lange îL", the dot of .L was lost) and cut off the " (2)" of duplicate names and the
// lane number, so two long duplicates got the same name. Rejected: cutting the whole name with its endings, because
// the endings are what tells the tracks apart.
std::string fitName(const std::string &base, const std::string &tail, size_t limit) {
  const size_t tailLength = utf8Length(tail);
  const size_t room = tailLength >= limit ? 0 : limit - tailLength;
  if (limit == 0 || utf8Length(base) <= room) return base + tail;

  // Walk to the first byte of character number `room`; everything before it is kept.
  size_t chars = 0, cut = 0;
  for (; cut < base.size(); cut++) {
    if (!continuesCharacter(base[cut])) {
      if (chars == room) break;
      chars++;
    }
  }
  std::string kept = base.substr(0, cut);
  while (!kept.empty() && kept.back() == ' ') kept.pop_back();
  return kept + tail;
}

void appendTo(std::string *list, const std::string &entry, const char *separator) {
  if (!list->empty()) *list += separator;
  *list += entry;
}

std::string listText(const std::vector<std::string> &parts) {
  std::string list;
  for (size_t i = 0; i < parts.size(); i++) list += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
  return list;
}

const char *plural(size_t n) {
  return n == 1 ? "" : "s";
}

std::string lowerCase(std::string text) {
  for (char &c : text)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return text;
}

#ifdef _WIN32
std::wstring wide(const std::string &text) {
  int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &w[0], n);
  return w;
}

std::string narrow(const wchar_t *text) {
  int length = (int)wcslen(text);
  int n = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, length, &s[0], n, nullptr, nullptr);
  return s;
}
#endif

}  // namespace aafugo
