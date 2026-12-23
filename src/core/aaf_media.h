// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The media of an AAF: the audio files the clips play, inside the AAF (embedded) or as files next to it (linked).
#pragma once

#include <map>
#include <set>
#include <string>

#include "aaf_builder.h"
#include "session.h"
#include "wav.h"

namespace aafugo {
namespace aaf {

// For every source file and channel a clip plays, AAF wants a chain of three mobs:
//   MasterMob  (what the editor sees as the clip's media, e.g. "Rain.L")
//     -> SourceMob with the WAVEDescriptor and the embedded audio (EssenceData)
//       -> tape SourceMob with the file's BWF timecode (one per file, shared by its channels)
// masterMob() builds that chain once per file and channel.
class Media {
 public:
  Media(Builder &builder, int sampleRate) : builder_(builder), sampleRate_(sampleRate) {}

  // Linked media: the audio goes into WAV files of its own in `folder` (created here),
  // and the AAF only points at them. Returns false when the folder can't be made.
  bool linkInto(const std::string &folder);
  const std::string &linkFolder() const { return linkFolder_; }  // absolute path; empty = embedded
  int filesWritten() const { return filesWritten_; }

  // The id of the MasterMob for one channel of a file (or ChannelReader::kDownmix). Empty when the file can't be used;
  // the clip then becomes a gap.
  const Bytes &masterMob(const Source &source, int channel);

  // The gain a clip of this file needs to sound as loud as the file: more than 1 only for float audio with peaks over
  // 0 dBFS, which goes into the AAF turned down.
  double clipGain(const Source &source) { return open(source).clipGain; }

 private:
  // A source file with what is known about it.
  struct File {
    const Source *source;
    WavInfo wav;
    bool usable = false;
    double clipGain = 1.0;  // see Media::clipGain
    Bytes tapeMob;
    std::map<int, Bytes> masterMobs;  // by channel
  };

  File &open(const Source &source);
  static std::string mediaName(const File &f, int channel);
  std::string uniqueLinkName(const std::string &name);
  bool writeLinkedFile(const File &f, int channel, const std::string &name, const std::string &path) const;
  Bytes addMobs(File &f, int channel);

  Builder &builder_;
  int sampleRate_;
  std::map<std::string, File> files_;  // by path
  std::string linkFolder_;
  std::set<std::string> linkNames_;  // names given out so far, in small letters
  int filesWritten_ = 0;
};

}  // namespace aaf
}  // namespace aafugo
