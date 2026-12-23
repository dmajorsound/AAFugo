// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// WAV files: reading the header, taking single channels out, writing mono headers, cutting to an exact length.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bytes.h"
#include "files.h"

namespace aafugo {

// What the header of a WAV file says.
struct WavInfo {
  int sampleRate = 0;
  int channels = 0;
  int bits = 0;
  bool isFloat = false;   // the samples are floating point numbers, not integers
  bool rf64 = false;      // the variant for files over 4 GB
  uint64_t dataPos = 0;   // where the audio starts in the file (0 = there is none)
  uint64_t dataSize = 0;  // the bytes of audio
  uint64_t timeRef = 0;   // BWF time reference, samples since midnight
  int frameBytes() const { return channels * (bits / 8); }
  // The bits per sample of the mono audio that ChannelReader hands out: float becomes 24-bit PCM.
  int monoBits() const { return isFloat ? 24 : bits; }
  uint64_t frames() const { return frameBytes() ? dataSize / (uint64_t)frameBytes() : 0; }
};

// Reads the header of a WAV or Broadcast WAV file. Returns false when it isn't one.
bool readWavInfo(const std::string &path, WavInfo *w);

// The loudest sample of a 32-bit float WAV file, over all channels; 1.0 is 0 dBFS. The file is read once from start to
// end. Returns 0 when it can't be read.
double floatPeak(const std::string &path, const WavInfo &w);

// Reads one channel of a WAV file as mono PCM audio, block by block.
// Why float becomes 24-bit PCM (2026-12-23, bug found in the code cleanup, PR #11): until 0.3.1 the format in the WAV
// header was not looked at, so 32-bit float samples went into the AAF labelled as 32-bit integers, which plays as heavy
// distortion (a sine comes out almost as a square wave). Rejected: float in the AAF with the right label. According to
// the makers of X2Pro (forum, 2023 to 2025), Pro Tools does not take an AAF with float audio. Rejected: 32-bit PCM;
// users there report trouble with it in Pro Tools and Nuendo, while 24-bit is what Bernd's tests have confirmed in Pro
// Tools, Nuendo and Resolve.
// Why a reader (2026-12-23, performance): until 0.3.1 every channel of a stereo file was written to a temporary file
// next to the export first and copied into the AAF from there, so all audio went to the disk twice and needed the space
// twice. Now the channel goes straight from the source file into its place in the AAF (or into the linked WAV file).
class ChannelReader {
 public:
  static constexpr int kDownmix = -1;  // instead of a channel: the average of all channels
  static constexpr size_t kBlockFrames = 65536;

  // `channel` counts from 0. `floatGain` is multiplied into float audio before it becomes PCM (see Media::open);
  // integer audio is always copied as it is.
  ChannelReader(const std::string &path, const WavInfo &w, int channel, double floatGain = 1.0);
  bool ok() const { return bool(file_); }

  // Reads the next block. *data points to its mono audio; the return value is its size in bytes, 0 at the end.
  size_t next(const char **data);

 private:
  FilePtr file_;
  WavInfo wav_;
  int channel_;
  double floatGain_;
  uint64_t framesLeft_;
  std::vector<char> in_, out_;
};

// The header of a mono PCM WAV file: RIFF, "fmt " and "data" chunk heads, 44 bytes.
Bytes monoWavHeader(int sampleRate, int bits, uint64_t frames);

// The same for a mono Broadcast WAV: a "bext" chunk goes between "fmt " and "data". It carries the time
// reference (samples since midnight), so Pro Tools and Nuendo can spot a linked file to its
// original time stamp, and AAFugo as the originator. (The bext part came with linked media, 2026-12-13, PR #2.)
Bytes monoBwfHeader(int sampleRate, int bits, uint64_t frames, uint64_t timeRef, const std::string &description);

// Cuts the WAV file at `path` to exactly `frames` sample frames, starting `skip` frames into its
// audio: the first `skip` frames are dropped, and frames missing at the end are filled with
// silence. Every other chunk stays as it was. Used for the guide mix, which REAPER renders a
// little wider than the video so it can be cut here to the exact sample (2026-12-13, PR #3: REAPER rounds a custom
// render range to whole milliseconds).
// Returns the number of frames the file had before, or -1 if it could not be read or written.
long long fitWavLength(const std::string &path, long long skip, long long frames);

}  // namespace aafugo
