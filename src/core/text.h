// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Small helpers for text. All text in AAFugo is UTF-8.
#pragma once

#include <string>
#include <vector>

namespace aafugo {

// True for the bytes of a UTF-8 character after its first one (they look like 10xxxxxx). A text may only be cut in
// front of a byte that is not one of these.
inline bool continuesCharacter(char c) {
  return ((unsigned char)c & 0xC0) == 0x80;
}

// The number of characters in a UTF-8 text (not bytes: "Ä" is one character, two bytes).
size_t utf8Length(const std::string &text);

// Fits a name into `limit` characters, the way Pro Tools needs its track names: `base` is shortened
// so that base + tail fits, cut between characters (never inside an umlaut), without a trailing space.
// `tail` (" (2)", " 2", ".L") is always kept whole. A limit of 0 means no limit.
// Added 2026-12-12 (PR #1) after an umlaut cut in half swallowed the dot of ".L" in Pro Tools names.
std::string fitName(const std::string &base, const std::string &tail, size_t limit);

// Adds one entry to a list written as text: "a", then "a, b" (or with another separator).
void appendTo(std::string *list, const std::string &entry, const char *separator = ", ");

// A list the way people say it: "a", "a and b", "a, b and c".
std::string listText(const std::vector<std::string> &parts);

// "s" for every number but one: "1 item", "2 items".
const char *plural(size_t n);

// The text in small letters (A-Z only; the names compared this way are file endings and source types).
std::string lowerCase(std::string text);

#ifdef _WIN32
// UTF-8 to UTF-16 and back. Windows needs its text as UTF-16: the plain functions take the old ANSI code page and turn
// umlauts, "–", "·" and "▾" into garbage. macOS and Linux take UTF-8 as it is.
std::wstring wide(const std::string &text);
std::string narrow(const wchar_t *text);
#endif

}  // namespace aafugo
