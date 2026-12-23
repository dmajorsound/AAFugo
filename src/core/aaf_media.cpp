// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The media of an AAF (see aaf_media.h).

#include "aaf_media.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

#include "files.h"
#include "text.h"

namespace aafugo {
namespace aaf {

namespace {

// A file path as a "file://" URL, the way AAF locators name linked media: forward slashes,
// a leading slash before a Windows drive letter, and every byte outside the plain URL
// characters written as %XX (so spaces and umlauts survive).
std::string fileUrl(std::string path) {
  std::replace(path.begin(), path.end(), '\\', '/');
  if (path.empty() || path[0] != '/') path = "/" + path;
  static const std::string kPlain = "/-_.~:";
  static const char kHex[] = "0123456789ABCDEF";
  std::string url = "file://";
  for (unsigned char c : path) {
    if (isalnum(c) || kPlain.find((char)c) != std::string::npos)
      url += (char)c;
    else
      (url += '%').append(1, kHex[c >> 4]).append(1, kHex[c & 15]);
  }
  return url;
}

// Float audio can be louder than 0 dBFS, 24-bit PCM can't. This is how much a file with such peaks has to be turned
// down, as the gain that brings it back up: whole dB, so the mixer sees a round number on the clip.
// Why (2026-12-23, together with the float fix): field recorders and REAPER write peaks over 0 dBFS into float files on
// purpose, and cutting them off would destroy audio that plays fine in REAPER. Clip gain is confirmed by Bernd's tests
// in Pro Tools, Nuendo and Resolve. The limit is the most clip gain Pro Tools has; anything louder is cut off.
double gainOverFullScale(double peak) {
  constexpr double kMostDb = 36.0;
  if (peak <= 1.0) return 1.0;
  return std::pow(10.0, std::min(kMostDb, std::ceil(20.0 * std::log10(peak))) / 20.0);
}

// Copies one channel of a WAV file to an open file, behind `header`. Float audio is turned down by `clipGain`.
bool copyChannel(const std::string &path, const WavInfo &wav, int channel, double clipGain, const Bytes &header,
                 FILE *out) {
  ChannelReader reader(path, wav, channel, 1.0 / clipGain);
  if (!reader.ok()) return false;
  fwrite(header.data(), 1, header.size(), out);
  const char *data;
  while (size_t bytes = reader.next(&data)) fwrite(data, 1, bytes, out);
  return true;
}

}  // namespace

bool Media::linkInto(const std::string &folder) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path dir = fs::u8path(folder);
  fs::create_directories(dir, ec);
  if (!fs::is_directory(dir, ec)) return false;
  linkFolder_ = fs::absolute(dir, ec).u8string();
  return true;
}

const Bytes &Media::masterMob(const Source &source, int channel) {
  File &f = open(source);
  auto known = f.masterMobs.find(channel);
  if (known != f.masterMobs.end()) return known->second;
  return f.masterMobs[channel] = f.usable ? addMobs(f, channel) : Bytes();
}

// Looks at a file once, when its first clip comes. Formats a mixer's DAW can't take stay out.
Media::File &Media::open(const Source &source) {
  auto added = files_.emplace(source.path, File());
  File &f = added.first->second;
  if (added.second) {
    f.source = &source;
    const WavInfo &w = f.wav;
    const bool isWav = readWavInfo(source.path, &f.wav) && !w.rf64;
    const bool goodBits = w.bits == 32 || (!w.isFloat && (w.bits == 8 || w.bits == 16 || w.bits == 24));
    f.usable = isWav && goodBits && w.channels > 0 && w.dataPos > 0;
    if (f.usable && w.isFloat) f.clipGain = gainOverFullScale(floatPeak(source.path, w));
  }
  return f;
}

// The media name the mixer sees: "Rain.L" / "Rain.R" for stereo, "Rain.3" for more channels, "Rain.wav" for mono.
// Why mono per channel (0.2.0, 2026-11-28, commit b57c9d1): Nuendo 13 always reads embedded audio as mono (an
// interleaved stereo essence came out as noise), ignores the Audio Channel Combiner and writes stereo itself as
// mono pairs. Pro Tools, Avid and OLAAF join .L / .R into a stereo clip again. Rejected: interleaved stereo
// essence.
std::string Media::mediaName(const File &f, int channel) {
  const std::string name = stem(f.source->path);
  if (channel == ChannelReader::kDownmix) return name + ".mono";
  if (f.wav.channels == 1) return baseName(f.source->path);
  if (f.wav.channels == 2) return name + (channel == 0 ? ".L" : ".R");
  return name + "." + std::to_string(channel + 1);
}

// Two different source folders can hold files of the same name: the second one becomes "Rain 2".
std::string Media::uniqueLinkName(const std::string &name) {
  std::string unique = name;
  for (int k = 2; !linkNames_.insert(lowerCase(unique)).second; k++) unique = name + " " + std::to_string(k);
  return unique;
}

// Linked media is always a mono Broadcast WAV of its own, with the original time stamp in its bext chunk.
bool Media::writeLinkedFile(const File &f, int channel, const std::string &name, const std::string &path) const {
  FilePtr out = openFile(path, "wb");
  if (!out) return false;
  const Bytes header = monoBwfHeader(f.wav.sampleRate, f.wav.monoBits(), f.wav.frames(), f.source->timeRef, name);
  return copyChannel(f.source->path, f.wav, channel, f.clipGain, header, out.get()) && !fflush(out.get()) &&
         !ferror(out.get());
}

// Builds the mobs for one channel of a file, from the tape to the MasterMob, and returns the MasterMob's id.
Bytes Media::addMobs(File &f, int channel) {
  const WavInfo &w = f.wav;
  const long long frames = (long long)w.frames(), timeRef = (long long)f.source->timeRef;
  const std::string name = mediaName(f, channel);

  // the tape mob, once per file: slot 1 audio, slot 2 timecode
  if (f.tapeMob.empty()) {
    f.tapeMob = newMobId();
    Object *tape = builder_.addMob(ClassId::SourceMob, stem(f.source->path), f.tapeMob);
    builder_.addAudioSlot(tape, 1, "", builder_.originalSource(timeRef + frames + (long long)sampleRate_ * 3600), 1);
    builder_.addTimecodeSlot(tape, 2, "", 0, 2);
    tape->setObject(Pid::EssenceDescription, "EssenceDescription", builder_.make(ClassId::TapeDescriptor));
  }

  // Linked: the channel's audio goes into a file named after the media ("Rain.L.wav"); a mono file keeps its own name,
  // without a second ".wav".
  std::string linkedFile;
  if (!linkFolder_.empty()) {
    const std::string wanted = name == baseName(f.source->path) ? stem(name) : name;
    linkedFile = linkFolder_ + "/" + uniqueLinkName(wanted) + ".wav";
    if (!writeLinkedFile(f, channel, name, linkedFile)) return Bytes();
    filesWritten_++;
  }

  // the SourceMob that owns the audio
  const Bytes sourceId = newMobId(), masterId = newMobId();
  Object *source = builder_.addMob(ClassId::SourceMob, name + ".PHYS", sourceId);
  builder_.addAudioSlot(source, 1, "", builder_.sourceClip(frames, f.tapeMob, timeRef), 1);

  // RIFF WAVE, the way Nuendo writes it (and Pro Tools reads it): a WAVEDescriptor whose
  // Summary is the mono file's 44-byte header. Embedded, the essence is the whole mono WAV
  // inside the AAF; linked, the descriptor carries a locator with the file's URL instead.
  // Why (0.2.2, 2026-12-09, commit 1d7f77b): rejected the PCMDescriptor used before; Nuendo opened it, Pro Tools did
  // not reliably.
  const Bytes header = monoWavHeader(w.sampleRate, w.monoBits(), w.frames());
  const bool linked = !linkedFile.empty();
  Object *descriptor = builder_.make(ClassId::WaveDescriptor);
  descriptor->set(Pid::WaveSummary, header)
      .set(Pid::SampleRate, rational(w.sampleRate))
      .set(Pid::FileLength, int64(frames))
      .setWeak(Pid::ContainerFormat, weakRef(linked ? Definition::ExternalContainer : Definition::EmbeddedContainer))
      .setWeak(Pid::CodecDefinition, weakRef(Definition::WaveCodec));
  if (linked) {
    Object *locator = builder_.make(ClassId::NetworkLocator);
    locator->set(Pid::LocatorUrl, text(fileUrl(linkedFile)));
    descriptor->append(Pid::Locators, "Locator", locator);
  }
  source->setObject(Pid::EssenceDescription, "EssenceDescription", descriptor);

  // the MasterMob the composition's clips point at
  Object *master = builder_.addMob(ClassId::MasterMob, name, masterId);
  builder_.addAudioSlot(master, 1, "", builder_.sourceClip(frames, sourceId, 0), 1);

  // the audio itself (embedded only): header + PCM, copied from the source file when the AAF is written
  if (!linked) {
    const uint64_t size = header.size() + w.frames() * (uint64_t)(w.monoBits() / 8);
    auto write = [path = f.source->path, wav = w, channel, gain = f.clipGain, header](FILE *out, std::string *error) {
      if (copyChannel(path, wav, channel, gain, header, out)) return true;
      *error = "can't read " + path;
      return false;
    };
    builder_.addEssence(sourceId)->setStream(Pid::EssenceStream, "Data", size, write);
  }
  return masterId;
}

}  // namespace aaf
}  // namespace aafugo
