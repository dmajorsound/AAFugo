// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// A .rpp project file as a tree: every <BLOCK ...> is a node with its lines (split into tokens) and its child blocks,
// in the order REAPER wrote them. This part only knows the file's form; what the lines mean is up to session.cpp.
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace aafugo {
namespace rpp {

// One line of the file, split into tokens; the first token is the keyword.
typedef std::vector<std::string> Line;

struct Node;
struct Entry {
  Line tok;                     // a "KEY values" line
  std::unique_ptr<Node> child;  // or a <CHILD> block
};

struct Node {
  std::string tag;
  Line args;  // the tokens behind the tag
  std::vector<Entry> entries;

  // The first line with this keyword, and the first child block with this tag (nullptr when there is none).
  const Line *first(const char *key) const;
  const Node *child(const char *tag) const;
};

// A take of an item: its lines and child blocks.
struct Take {
  std::vector<const Line *> lines;
  std::vector<const Node *> children;
  const Line *get(const char *key) const;
  const Node *child(const char *tag) const;
};

// Splits one line into tokens. REAPER quotes with ", ' or ` when a value contains spaces, and has no escapes.
Line tokenize(std::string_view s);

// The line without leading and trailing white space.
std::string_view trim(std::string_view s);

// Takes the next line off the front of `text` (without its line feed). Returns false when nothing is left.
bool nextLine(std::string_view *text, std::string_view *line);

// Builds the tree of a project text. The result is a root node whose children are the file's top blocks.
std::unique_ptr<Node> parseTree(std::string_view text);

// A number from a token (`def` when it isn't one).
double num(const std::string &v, double def = 0.0);

// The number at position i of a line (0 is the keyword itself), or `def`; the same for text.
double numAt(const Line *t, size_t i, double def = 0.0);
std::string textAt(const Line *t, size_t i, const std::string &def = "");

// Splits an <ITEM> block into its takes (a new take starts at each TAKE line).
// *selected gets the index of the active take (TAKE SEL).
std::vector<Take> splitTakes(const Node &item, int *selected);

// The block of a take's media source, or nullptr for an empty item. A SECTION source (reversed or
// looped section) wraps the real file in a nested SOURCE block; then this is the inner one.
const Node *mediaSource(const Take &take);

// The type of a source block: "WAVE", "MIDI" ... ("" without one), and whether that type is audio.
std::string sourceType(const Node *source);
bool isAudioType(const std::string &type);

// The kind of a non-audio source type ("MIDI", "VIDEO", "NOTES" ...).
std::string nonAudioKind(const std::string &type);

}  // namespace rpp
}  // namespace aafugo
