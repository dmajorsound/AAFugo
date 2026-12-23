// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The .rpp file as a tree (see rpp_tree.h).
//
// The text is read through string views, without copying every line first (2026-12-23, code cleanup): a session with
// many plugins holds megabytes of plugin states, and the project is read again before every export.

#include "rpp_tree.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <set>

namespace aafugo {
namespace rpp {

namespace {

// True when the line starts with this keyword.
bool hasKey(const Line &line, const char *key) {
  return !line.empty() && line[0] == key;
}

}  // namespace

const Line *Node::first(const char *key) const {
  for (auto &e : entries)
    if (!e.child && hasKey(e.tok, key)) return &e.tok;
  return nullptr;
}

const Node *Node::child(const char *tag) const {
  for (auto &e : entries)
    if (e.child && e.child->tag == tag) return e.child.get();
  return nullptr;
}

const Line *Take::get(const char *key) const {
  for (const Line *l : lines)
    if (hasKey(*l, key)) return l;
  return nullptr;
}

const Node *Take::child(const char *tag) const {
  for (const Node *n : children)
    if (n->tag == tag) return n;
  return nullptr;
}

Line tokenize(std::string_view s) {
  Line out;
  size_t i = 0;
  const size_t n = s.size();
  while (i < n) {
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i >= n) break;
    const char q = s[i];
    if (q == '"' || q == '\'' || q == '`') {
      size_t end = std::min(s.find(q, i + 1), n);
      out.emplace_back(s.substr(i + 1, end - i - 1));
      i = end + 1;
    } else {
      size_t end = std::min(s.find_first_of(" \t", i), n);
      out.emplace_back(s.substr(i, end - i));
      i = end;
    }
  }
  return out;
}

std::string_view trim(std::string_view s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string_view::npos) return {};
  return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

bool nextLine(std::string_view *text, std::string_view *line) {
  if (text->empty()) return false;
  size_t end = text->find('\n');
  *line = text->substr(0, end);
  text->remove_prefix(end == std::string_view::npos ? text->size() : end + 1);
  return true;
}

// Builds the tree of <BLOCK ... > nodes of a .rpp file: each node keeps its lines (as tokens)
// and its child blocks in order.
std::unique_ptr<Node> parseTree(std::string_view text) {
  auto root = std::make_unique<Node>();
  root->tag = "ROOT";
  std::vector<Node *> open{root.get()};  // the blocks that are open at this line, the innermost last
  std::string_view raw;
  while (nextLine(&text, &raw)) {
    std::string_view s = trim(raw);
    if (s.empty()) continue;
    if (s == ">") {
      if (open.size() > 1) open.pop_back();
      continue;
    }
    Entry e;
    if (s[0] == '<') {
      e.child = std::make_unique<Node>();
      Line t = tokenize(s.substr(1));
      if (!t.empty()) {
        e.child->tag = std::move(t[0]);
        e.child->args.assign(std::make_move_iterator(t.begin() + 1), std::make_move_iterator(t.end()));
      }
    } else {
      e.tok = tokenize(s);
    }
    Node *opened = e.child.get();
    open.back()->entries.push_back(std::move(e));
    if (opened) open.push_back(opened);
  }
  return root;
}

double num(const std::string &v, double def) {
  char *e = nullptr;
  double d = std::strtod(v.c_str(), &e);
  return e != v.c_str() ? d : def;
}

double numAt(const Line *t, size_t i, double def) {
  return (t && t->size() > i) ? num((*t)[i], def) : def;
}

std::string textAt(const Line *t, size_t i, const std::string &def) {
  return (t && t->size() > i) ? (*t)[i] : def;
}

std::vector<Take> splitTakes(const Node &item, int *selected) {
  std::vector<Take> takes(1);
  *selected = 0;
  for (auto &e : item.entries) {
    if (e.child) {
      takes.back().children.push_back(e.child.get());
    } else if (hasKey(e.tok, "TAKE")) {
      takes.emplace_back();
      if (textAt(&e.tok, 1) == "SEL") *selected = int(takes.size()) - 1;
    } else {
      takes.back().lines.push_back(&e.tok);
    }
  }
  return takes;
}

const Node *mediaSource(const Take &take) {
  const Node *source = take.child("SOURCE");
  if (sourceType(source) == "SECTION")
    if (const Node *inner = source->child("SOURCE")) return inner;
  return source;
}

std::string sourceType(const Node *source) {
  return source && !source->args.empty() ? source->args[0] : "";
}

bool isAudioType(const std::string &type) {
  static const std::set<std::string> audio = {"WAVE", "FLAC", "MP3", "VORBIS", "OPUS", "WAVPACK"};
  return audio.count(type) > 0;
}

std::string nonAudioKind(const std::string &type) {
  if (type == "MIDI" || type == "VIDEO") return type;
  if (type == "RPP_PROJECT") return "SUBPROJECT";
  if (type == "CLICK") return "GENERATOR";
  if (type == "EMPTY" || type.empty()) return "NOTES";
  return "OTHER";
}

}  // namespace rpp
}  // namespace aafugo
