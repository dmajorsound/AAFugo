// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// A compound file (Microsoft's CFB format, version 3, 512-byte sectors): folders and streams inside one file, like a
// small disk. This is the outer form of every AAF. This part knows nothing about audio or AAF objects.
#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "bytes.h"

namespace aafugo {

// UTF-8 -> UTF-16LE, without a terminator (the text form of compound files and AAF).
Bytes utf16(const std::string &s);

class CompoundFile {
 public:
  static constexpr int kRoot = 0;  // the folder that holds everything

  // Writes the content of a large stream to the file, when its turn comes. Returns false with the reason in *error
  // when the content can't be read.
  typedef std::function<bool(FILE *out, std::string *error)> StreamWriter;

  CompoundFile();

  // `classId` says what a folder holds (16 bytes). addFolder returns the number of the new folder.
  void setClass(int folder, const Bytes &classId) { nodes_[folder].classId = classId; }
  int addFolder(int parent, const std::string &name, const Bytes &classId);
  void addStream(int parent, const std::string &name, Bytes data);

  // A stream of `size` bytes that is not kept in memory. When its writer delivers less, the rest is filled with zeros.
  void addLargeStream(int parent, const std::string &name, uint64_t size, StreamWriter writer);

  // Writes the whole file. Returns its size, or -1 with the reason in *error.
  long long write(const std::string &path, std::string *error);

 private:
  static constexpr uint32_t kNone = 0xFFFFFFFF;        // no neighbour, no child
  static constexpr uint32_t kEndOfChain = 0xFFFFFFFE;  // the last sector of a stream

  struct Node {
    std::string name;  // ASCII
    bool folder = false;
    Bytes classId = Bytes(16, '\0');
    Bytes data;           // the content of a small stream
    StreamWriter writer;  // or what writes a large one
    uint64_t size = 0;
    std::vector<int> children;
    uint32_t left = kNone, right = kNone, child = kNone;  // the tree of names (see buildTree)
    bool red = false;
    bool mini = false;             // the content is in the mini stream
    uint32_t start = kEndOfChain;  // first sector (or first mini block)
  };

  // Where the parts of the file are, in sectors.
  struct Layout {
    uint32_t dirStart, miniFatStart, miniFatSectors, fatStart, fatSectors, difatStart, difatSectors;
  };

  int add(int parent, Node node);
  void buildTrees();
  uint32_t buildTree(const std::vector<int> &sorted, int lo, int hi, int depth, int redDepth);
  void fillMiniStream();
  Layout layOut();
  Bytes header(const Layout &l) const;
  Bytes directory() const;
  bool writeLargeStream(const Node &n, FILE *out, std::string *error) const;

  std::vector<Node> nodes_;
  Bytes miniStream_;
  std::vector<uint32_t> miniFat_, fat_;
};

}  // namespace aafugo
