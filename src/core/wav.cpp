// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// WAV files (see wav.h).

#include "wav.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

namespace aafugo {

namespace {

// The format numbers in the "fmt " chunk of a WAV file.
constexpr unsigned kFormatFloat = 3;
constexpr unsigned kFormatExtensible = 0xFFFE;  // the real number stands further back in the chunk

}  // namespace

// ------------------------------------------------------------------ the header

// Goes through the chunks of the file: "fmt " has the format, "data" the audio, and "bext" (Broadcast WAV) the time
// reference at byte 338. Everything else (iXML, LIST ...) is skipped.
bool readWavInfo(const std::string &path, WavInfo *w) {
  *w = WavInfo();
  FilePtr f = openFile(path, "rb");
  if (!f) return false;
  char head[12];
  if (fread(head, 1, 12, f.get()) != 12 || std::memcmp(head + 8, "WAVE", 4)) return false;
  w->rf64 = !std::memcmp(head, "RF64", 4);
  if (!w->rf64 && std::memcmp(head, "RIFF", 4)) return false;

  uint64_t pos = 12;
  char chunk[8];
  while (fread(chunk, 1, 8, f.get()) == 8) {
    const uint64_t size = get32(chunk + 4);
    pos += 8;
    if (!std::memcmp(chunk, "fmt ", 4) && size >= 16) {
      char d[26];
      const size_t want = std::min<size_t>(size, sizeof d);
      if (fread(d, 1, want, f.get()) != want) break;
      unsigned format = get16(d);
      if (format == kFormatExtensible && want == sizeof d) format = get16(d + 24);
      w->isFloat = format == kFormatFloat;
      w->channels = (int)get16(d + 2);
      w->sampleRate = (int)get32(d + 4);
      w->bits = (int)get16(d + 14);
    } else if (!std::memcmp(chunk, "bext", 4) && size >= 346) {
      char d[346];
      if (fread(d, 1, sizeof d, f.get()) != sizeof d) break;
      w->timeRef = get64(d + 338);
    } else if (!std::memcmp(chunk, "data", 4)) {
      w->dataPos = pos;
      w->dataSize = size;
    }
    pos += size + (size & 1);  // chunks start at even positions
    seekTo(f.get(), pos);
  }
  return true;
}

// ------------------------------------------------------------------ single channels

namespace {

// Copies one channel out of interleaved audio. The sample size is a template parameter, so the compiler
// makes a loop of its own for 8, 16, 24 and 32 bit; that is several times faster than one general loop.
template <int kBytes>
void pickChannel(const char *in, int channel, int channels, size_t frames, char *out) {
  in += channel * kBytes;
  for (size_t i = 0; i < frames; i++) std::memcpy(out + i * kBytes, in + i * channels * kBytes, kBytes);
}

// One PCM sample as a number, and back. 8-bit WAV is unsigned (128 = silence), all others are signed.
template <int kBytes>
long long loadSample(const char *at) {
  uint32_t v = 0;
  for (int b = 0; b < kBytes; b++) v |= (uint32_t)(unsigned char)at[b] << (8 * b);
  if (kBytes == 1) return (long long)v - 128;
  const int unused = 32 - 8 * kBytes;
  return (int32_t)(v << unused) >> unused;
}

template <int kBytes>
void storeSample(char *at, long long v) {
  if (kBytes == 1) v += 128;
  for (int b = 0; b < kBytes; b++) at[b] = (char)((v >> (8 * b)) & 255);
}

// The average of all channels.
template <int kBytes>
void downmix(const char *in, int channels, size_t frames, char *out) {
  for (size_t i = 0; i < frames; i++) {
    long long sum = 0;
    for (int c = 0; c < channels; c++, in += kBytes) sum += loadSample<kBytes>(in);
    storeSample<kBytes>(out + i * kBytes, sum / channels);
  }
}

// One 32-bit float sample. A broken one (not a number) counts as silence.
float loadFloat(const char *at) {
  float v;
  std::memcpy(&v, at, sizeof v);
  return std::isnan(v) ? 0.0f : v;
}

// Takes one channel, or the average of all, out of a block of interleaved float audio and makes 24-bit PCM of it.
// 24-bit audio that was once saved as float comes back bit for bit.
void floatToPcm24(const char *in, int channel, int channels, size_t frames, double gain, char *out) {
  constexpr double kFullScale = 8388608.0;  // 2^23
  const bool all = channel == ChannelReader::kDownmix;
  const int first = all ? 0 : channel, last = all ? channels : channel + 1;
  const double factor = gain * kFullScale / (last - first);
  for (size_t i = 0; i < frames; i++, in += channels * sizeof(float)) {
    double sum = 0;
    for (int c = first; c < last; c++) sum += loadFloat(in + c * sizeof(float));
    const double v = std::max(-kFullScale, std::min(kFullScale - 1, sum * factor));
    storeSample<3>(out + i * 3, std::lrint(v));
  }
}

// Takes one channel, or the downmix, out of a block of interleaved audio.
template <int kBytes>
void toMono(const char *in, int channel, int channels, size_t frames, char *out) {
  if (channel == ChannelReader::kDownmix)
    downmix<kBytes>(in, channels, frames, out);
  else
    pickChannel<kBytes>(in, channel, channels, frames, out);
}

}  // namespace

double floatPeak(const std::string &path, const WavInfo &w) {
  FilePtr f = openFile(path, "rb");
  if (!f) return 0;
  seekTo(f.get(), w.dataPos);
  std::vector<char> block(ChannelReader::kBlockFrames * (size_t)w.frameBytes());
  float peak = 0;
  uint64_t left = w.frames();
  while (left > 0) {
    const size_t want = (size_t)std::min<uint64_t>(left, ChannelReader::kBlockFrames);
    const size_t got = fread(block.data(), (size_t)w.frameBytes(), want, f.get());
    for (size_t i = 0; i < got * (size_t)w.channels; i++)
      peak = std::max(peak, std::fabs(loadFloat(&block[i * sizeof(float)])));
    left = got < want ? 0 : left - got;
  }
  return peak;
}

ChannelReader::ChannelReader(const std::string &path, const WavInfo &w, int channel, double floatGain)
    : file_(openFile(path, "rb")), wav_(w), channel_(channel), floatGain_(floatGain), framesLeft_(w.frames()) {
  if (!file_) return;
  seekTo(file_.get(), w.dataPos);
  in_.resize(kBlockFrames * (size_t)w.frameBytes());
  if (w.channels > 1 || w.isFloat) out_.resize(kBlockFrames * (size_t)(w.monoBits() / 8));
}

size_t ChannelReader::next(const char **data) {
  const size_t want = (size_t)std::min<uint64_t>(framesLeft_, kBlockFrames);
  const size_t got = want ? fread(in_.data(), (size_t)wav_.frameBytes(), want, file_.get()) : 0;
  framesLeft_ = got < want ? 0 : framesLeft_ - got;
  const int sampleBytes = wav_.monoBits() / 8;

  // The only channel of a mono PCM file goes out as it is, also as a "downmix".
  *data = in_.data();
  if (wav_.isFloat) {
    floatToPcm24(in_.data(), channel_, wav_.channels, got, floatGain_, out_.data());
    *data = out_.data();
  } else if (wav_.channels > 1) {
    switch (sampleBytes) {
      case 1:
        toMono<1>(in_.data(), channel_, wav_.channels, got, out_.data());
        break;
      case 2:
        toMono<2>(in_.data(), channel_, wav_.channels, got, out_.data());
        break;
      case 3:
        toMono<3>(in_.data(), channel_, wav_.channels, got, out_.data());
        break;
      default:
        toMono<4>(in_.data(), channel_, wav_.channels, got, out_.data());
        break;
    }
    *data = out_.data();
  }
  return got * (size_t)sampleBytes;
}

// ------------------------------------------------------------------ mono headers

namespace {

// The bext chunk of a Broadcast WAV, with its chunk head: description (256), originator (32), originator reference
// (32), date "yyyy-mm-dd" (10), time "hh:mm:ss" (8), time reference (2 x 32 bit), version (2),
// UMID (64), loudness fields (10), reserved (180). Unused text stays zero.
Bytes bextChunk(uint64_t timeRef, const std::string &description) {
  const uint32_t size = 602;  // the fixed part of a version 1 bext chunk
  Bytes b(size, '\0');
  auto write = [&](size_t at, size_t room, const Bytes &v) {
    const size_t n = std::min(room, v.size());
    b.replace(at, n, v, 0, n);
  };
  std::time_t t = std::time(nullptr);
  char date[16], clock[16];
  std::strftime(date, sizeof date, "%Y-%m-%d", std::localtime(&t));
  std::strftime(clock, sizeof clock, "%H:%M:%S", std::localtime(&t));
  Bytes ref;
  put64(ref, timeRef);
  write(0, 256, description);
  write(256, 32, "AAFugo");
  write(320, 10, date);
  write(330, 8, clock);
  write(338, 8, ref);
  b[346] = 1;  // version 1

  Bytes chunk = "bext";
  put32(chunk, size);
  return chunk + b;
}

// The header with `extra` chunks between "fmt " and "data". A size over 4 GB is written as the largest number.
Bytes monoHeader(int sampleRate, int bits, uint64_t frames, const Bytes &extra) {
  const unsigned sampleBytes = (unsigned)bits / 8;
  const uint64_t dataBytes = frames * sampleBytes;
  auto put32Capped = [](Bytes &b, uint64_t v) { put32(b, (uint32_t)std::min<uint64_t>(0xFFFFFFFFu, v)); };
  Bytes h = "RIFF";
  put32Capped(h, 36 + extra.size() + dataBytes);
  h += "WAVEfmt ";
  put32(h, 16);
  put16(h, 1);  // PCM
  put16(h, 1);  // one channel
  put32(h, (uint32_t)sampleRate);
  put32(h, (uint32_t)sampleRate * sampleBytes);
  put16(h, sampleBytes);
  put16(h, (unsigned)bits);
  h += extra;
  h += "data";
  put32Capped(h, dataBytes);
  return h;
}

}  // namespace

Bytes monoWavHeader(int sampleRate, int bits, uint64_t frames) {
  return monoHeader(sampleRate, bits, frames, "");
}

Bytes monoBwfHeader(int sampleRate, int bits, uint64_t frames, uint64_t timeRef, const std::string &description) {
  return monoHeader(sampleRate, bits, frames, bextChunk(timeRef, description));
}

// ------------------------------------------------------------------ an exact length

// See wav.h. The file is read whole, its data chunk resized, and written back. A guide mix
// is a few hundred megabytes at most, so this is quick enough and keeps the code simple.
// Why (2026-12-13, bug reported by Bernd, PR #3, confirmed by Bernd the same day): REAPER cuts a custom render range
// down to whole milliseconds. The guide for the 5.066667 s SpottingDemo video (152 frames at 30 fps) came out 5.066 s,
// 243,168 instead of 243,200 samples, and ended just before the video in Pro Tools and Nuendo. Asking REAPER for the
// exact range can't work, so the guide is rendered a little wider and cut here to the sample.
long long fitWavLength(const std::string &path, long long skip, long long frames) {
  // Step 1: read the whole file; only plain RIFF WAV files (not RF64) are handled.
  Bytes b;
  if (!readFile(path, &b)) return -1;
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) return -1;

  // Step 2: find the fmt chunk (for the frame size) and the data chunk.
  size_t pos = 12, dataPos = 0, dataSize = 0;
  size_t frameBytes = 0;
  while (pos + 8 <= b.size()) {
    size_t size = get32(&b[pos + 4]);
    if (!std::memcmp(&b[pos], "fmt ", 4) && size >= 16 && pos + 8 + 16 <= b.size())
      frameBytes = get16(&b[pos + 8 + 12]);  // block align = channels * bytes per sample
    if (!std::memcmp(&b[pos], "data", 4)) {
      dataPos = pos;
      dataSize = std::min(size, b.size() - pos - 8);
      break;
    }
    pos += 8 + size + (size & 1);
  }
  if (!dataPos || !frameBytes) return -1;
  long long had = (long long)(dataSize / frameBytes);
  if (skip < 0) skip = 0;
  if (skip == 0 && had == frames) return had;

  // Step 3: change the audio in place: cut off the end or pad it with zeros (silence for PCM and
  // for float), then drop the frames to skip. Every chunk that comes after the audio stays as it is.
  const size_t audio = dataPos + 8;
  const size_t oldEnd = std::min(audio + dataSize + (dataSize & 1), b.size());
  const size_t newSize = (size_t)frames * frameBytes;
  const size_t from = std::min((size_t)skip * frameBytes, dataSize);
  const size_t keep = std::min(dataSize - from, newSize);
  b.replace(audio + from + keep, oldEnd - (audio + from + keep), newSize - keep + (newSize & 1), '\0');
  b.erase(audio, from);

  // Step 4: write the new data size and the new RIFF size into the headers.
  if (newSize > 0xFFFFFFFFull || b.size() - 8 > 0xFFFFFFFFull) return -1;
  auto setSize = [&](size_t at, size_t size) {
    Bytes v;
    put32(v, (uint32_t)size);
    b.replace(at, 4, v);
  };
  setSize(dataPos + 4, newSize);
  setSize(4, b.size() - 8);

  // Step 5: write it back over the old file.
  FilePtr out = openFile(path, "wb");
  if (!out || fwrite(b.data(), 1, b.size(), out.get()) != b.size() || fflush(out.get())) return -1;
  return had;
}

}  // namespace aafugo
