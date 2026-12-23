// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The DAWproject writer (see dawproject.h): builds project.xml element by element and packs it with the audio and the
// plugin presets into a zip.

#include "dawproject.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "bytes.h"
#include "files.h"
#include "text.h"
#include "zip.h"

namespace aafugo {

namespace {

// ------------------------------------------------------------------ XML

// XML-escapes text for attributes and element content.
std::string esc(const std::string &v) {
  std::string o;
  for (char c : v) {
    switch (c) {
      case '&':
        o += "&amp;";
        break;
      case '<':
        o += "&lt;";
        break;
      case '>':
        o += "&gt;";
        break;
      case '"':
        o += "&quot;";
        break;
      default:
        o += c;
    }
  }
  return o;
}

// The attributes of an element; pairs with an empty value are left out (like None in the prototype).
typedef std::vector<std::pair<const char *, std::string>> Attributes;

// Writes XML line by line, indented by two spaces per open element, with a unique id for every element that needs one.
class Xml {
 public:
  Xml() : text_("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n") {}

  // "id1", "id2" ... in the order they are asked for.
  std::string newId() { return "id" + std::to_string(++lastId_); }

  // An element with others inside (open ... close), or without (empty).
  void open(const char *name, const Attributes &attributes = {}) {
    line(name, attributes, ">");
    open_.push_back(name);
  }
  void close() {
    const std::string name = open_.back();
    open_.pop_back();
    line(("/" + name).c_str(), {}, ">");
  }
  void empty(const char *name, const Attributes &attributes = {}) { line(name, attributes, "/>"); }
  // An element that holds text.
  void element(const char *name, const std::string &content) {
    text_ += std::string(2 * open_.size(), ' ') + "<" + name + ">" + esc(content) + "</" + name + ">\n";
  }

  const std::string &text() const { return text_; }

 private:
  void line(const char *name, const Attributes &attributes, const char *end) {
    text_.append(2 * open_.size(), ' ').append("<").append(name);
    for (auto &a : attributes)
      if (!a.second.empty()) text_.append(" ").append(a.first).append("=\"").append(esc(a.second)).append("\"");
    text_.append(end).append("\n");
  }

  std::string text_;
  std::vector<std::string> open_;
  int lastId_ = 0;
};

// A number with nine decimals: times and levels in project.xml.
std::string f9(double v) {
  char b[64];
  std::snprintf(b, sizeof b, "%.9f", v);
  return b;
}

// ------------------------------------------------------------------ plugins

// Decodes base64 (REAPER stores plugin states in base64 inside the .rpp).
std::string b64decode(const std::string &in) {
  static const std::array<int, 256> kValues = [] {
    std::array<int, 256> t;
    t.fill(-1);
    const char *letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; i++) t[(unsigned char)letters[i]] = i;
    return t;
  }();
  std::string out;
  out.reserve(in.size() * 3 / 4);
  uint32_t value = 0;
  int bits = 0;  // how many bits of `value` are not written yet
  for (unsigned char c : in) {
    if (kValues[c] < 0) continue;
    value = (value << 6) | (uint32_t)kValues[c];
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(char((value >> bits) & 0xFF));
    }
  }
  return out;
}

// Appends a number high byte first, as the .fxp file wants it (REAPER's own header is low byte first).
void putBig32(Bytes &b, uint32_t v) {
  put8(b, v >> 24);
  put8(b, v >> 16);
  put8(b, v >> 8);
  put8(b, v);
}

// "VST: ReaEQ (Cockos)" -> ("ReaEQ", "Cockos")
void vstNames(const std::string &name, std::string *plain, std::string *vendor) {
  std::string n = name;
  size_t c = n.find(": ");
  if (c != std::string::npos && c < 6) n = n.substr(c + 2);
  vendor->clear();
  if (!n.empty() && n.back() == ')') {
    size_t o = n.rfind('(');
    if (o != std::string::npos) {
      *vendor = n.substr(o + 1, n.size() - o - 2);
      n = n.substr(0, o);
      while (!n.empty() && n.back() == ' ') n.pop_back();
    }
  }
  *plain = n;
}

// Turns a VST2 plugin state from the .rpp into a standard .fxp "chunk" preset (CcnK ... FPCh),
// so a DAWproject reader can load it into the same plugin. REAPER's state is
//   [unique id][0xFEED5EEE][pin mappings][chunk size][8 flag bytes][chunk]
// Returns "" when the state isn't in that form; *uniqueId gets the plugin's VST id.
std::string vst2Fxp(const Plugin &p, unsigned *uniqueId) {
  // REAPER keeps the state as base64 lines: all but the last hold the chunk with its
  // header, the last one holds the program name.
  if (p.type != "VST" || p.state.size() < 2) return "";
  std::string joined;
  for (size_t i = 0; i + 1 < p.state.size(); i++) joined += p.state[i];
  std::string raw = b64decode(joined), tail = b64decode(p.state.back());
  if (raw.size() < 12) return "";
  uint32_t uid = get32(&raw[0]), magic = get32(&raw[4]);
  if (magic != 0xFEED5EEE && magic != 0xFEED5EEF) return "";

  // Skip the input and output pin mappings (8 bytes per pin) to reach the chunk size.
  size_t o = 8;
  int32_t nin = (int32_t)get32(&raw[o]);
  o += 4 + 8 * (size_t)std::max(0, nin);
  if (o + 4 > raw.size()) return "";
  int32_t nout = (int32_t)get32(&raw[o]);
  o += 4 + 8 * (size_t)std::max(0, nout);
  if (o + 4 > raw.size()) return "";
  uint32_t size = get32(&raw[o]);
  o += 4 + 8;  // chunk size, then 8 bytes of flags
  if (o + size > raw.size()) return "";
  std::string chunk = raw.substr(o, size);

  // Program name: at most 27 characters, padded to 28 bytes in the .fxp.
  std::string prg;
  size_t k = (!tail.empty() && tail[0] == 0) ? 1 : 0;
  for (; k < tail.size() && tail[k] && prg.size() < 27; k++) prg += tail[k];

  // Build the .fxp: "CcnK" + size, then "FPCh" (opaque chunk preset), format version,
  // plugin id, plugin version, number of programs, program name, chunk size, chunk.
  // All numbers in an .fxp are big-endian.
  std::string body = "FPCh";
  putBig32(body, 1);
  putBig32(body, uid);
  putBig32(body, 1);
  putBig32(body, 1);
  prg.resize(28, '\0');
  body += prg;
  putBig32(body, size);
  body += chunk;
  std::string out = "CcnK";
  putBig32(out, (uint32_t)body.size());
  out += body;
  *uniqueId = uid;
  return out;
}

// A plugin name as part of a file name: letters and digits, everything else becomes "_", none at the ends.
std::string fileNameOf(const std::string &plugin) {
  std::string safe;
  for (char c : plugin) safe += std::isalnum((unsigned char)c) ? c : '_';
  const size_t first = safe.find_first_not_of('_');
  return first == std::string::npos ? "" : safe.substr(first, safe.find_last_not_of('_') - first + 1);
}

// ------------------------------------------------------------------ the project

// Folders become group tracks with their own channel, clip gain becomes volume automation
// (DAWproject has no clip gain), times are written in seconds from midnight (project start offset + position).
class DawProjectWriter {
 public:
  explicit DawProjectWriter(const Session &s) : session_(s) {}
  ExportSummary write(const std::string &path);

 private:
  // An audio track in the mixer that has clips to go on the timeline.
  struct AudioTrack {
    std::string trackId, volumeId;  // clip gain is written as automation on the volume
    std::vector<const Clip *> clips;
  };

  void writeProject();
  void writeTransport();
  void writeTracks();
  void openFolder(const Track &track, const std::string &color);
  void writeAudioTrack(const Track &track, const std::string &color);
  void writeChannel(const std::string &id, int channels, const std::string &destination, const char *role,
                    const std::vector<Plugin> &fx, const std::string &volumeId = "");
  void writePlugins(const std::vector<Plugin> &fx);
  void writeTimeline();
  void writeClip(const Clip &c);
  void writeGain(const AudioTrack &t);
  void writeGainPoint(double time, const std::string &value);
  const std::string &audioName(const std::string &path);
  std::string metadata() const;

  // Times are time of day: the project start offset is part of them.
  double timeOfDay(double position) const { return session_.offset + position; }

  const Session &session_;
  Xml xml_;
  ExportSummary summary_;
  std::string masterId_;
  std::vector<std::string> openFolders_;  // the channel ids of the folders around the track being written
  std::vector<AudioTrack> audioTracks_;

  // What goes into the zip besides the XML: the plugin presets, and the audio files.
  std::vector<std::pair<std::string, std::string>> presets_;  // name in the zip, content
  std::map<std::string, std::string> audioNames_;             // path -> name in the zip
  std::set<std::string> usedNames_;
  std::vector<std::string> audioPaths_;  // in the order of the timeline
};

ExportSummary DawProjectWriter::write(const std::string &path) {
  writeProject();
  ZipWriter zip(path);
  zip.addData("project.xml", xml_.text());
  zip.addData("metadata.xml", metadata());
  for (auto &p : presets_) zip.addData(p.first, p.second);
  for (auto &p : audioPaths_) zip.addFile(audioNames_[p], p);
  if (!zip.close()) summary_.error = zip.error();
  return summary_;
}

void DawProjectWriter::writeProject() {
  xml_.open("Project", {{"version", "1.0"}});
  xml_.empty("Application", {{"name", "AAFugo"}, {"version", "0.1"}});
  writeTransport();
  masterId_ = xml_.newId();
  xml_.open("Structure");
  writeTracks();
  xml_.close();
  writeTimeline();
  xml_.empty("Scenes");
  xml_.close();
}

// Tempo and time signature are required by the
// format but do not matter for a post session, so they get neutral defaults.
void DawProjectWriter::writeTransport() {
  xml_.open("Transport");
  xml_.empty(
      "Tempo",
      {{"max", "666"}, {"min", "20"}, {"unit", "bpm"}, {"value", "120"}, {"id", xml_.newId()}, {"name", "Tempo"}});
  xml_.empty("TimeSignature", {{"denominator", "4"}, {"numerator", "4"}, {"id", xml_.newId()}});
  xml_.close();
}

// ------------------------------------------------------------------ mixer

// The track tree: folders become group tracks (contentType "tracks") with a submix channel. The master track comes
// last.
void DawProjectWriter::writeTracks() {
  static const char *const kColors[] = {"#4C93DC", "#E08A3C", "#5BAF6A", "#B06FC9",
                                        "#D9534F", "#3FB2B5", "#C9A43B", "#8A8F98"};
  auto closeFolders = [&](int depth) {
    for (; (int)openFolders_.size() > depth; openFolders_.pop_back()) xml_.close();
  };
  for (size_t i = 0; i < session_.tracks.size(); i++) {
    const Track &track = session_.tracks[i];
    const std::string color = track.color.empty() ? kColors[i % 8] : track.color;
    closeFolders(track.depth);
    if (track.isFolder)
      openFolder(track, color);
    else
      writeAudioTrack(track, color);
  }
  closeFolders(0);

  xml_.open("Track", {{"contentType", "audio"}, {"loaded", "true"}, {"id", xml_.newId()}, {"name", "Master"}});
  writeChannel(masterId_, 2, "", "master", session_.masterFx);
  xml_.close();
}

// Opens a group track; the tracks that follow are routed into its channel until the folder ends.
void DawProjectWriter::openFolder(const Track &track, const std::string &color) {
  const std::string trackId = xml_.newId(), channelId = xml_.newId();
  const std::string destination = openFolders_.empty() ? masterId_ : openFolders_.back();
  xml_.open("Track",
            {{"contentType", "tracks"}, {"loaded", "true"}, {"id", trackId}, {"name", track.name}, {"color", color}});
  writeChannel(channelId, 2, destination, "submix", track.fx);
  openFolders_.push_back(channelId);
  summary_.folders++;
}

// Only clips that actually play (not muted, not empty) are exported; tracks with neither clips nor plugins are left
// out. The channel count follows the widest clip on the track (stereo if there are no clips).
void DawProjectWriter::writeAudioTrack(const Track &track, const std::string &color) {
  AudioTrack t;
  int channels = 0;
  for (auto &c : track.clips)
    if (c.plays()) {
      t.clips.push_back(&c);
      channels = std::max(channels, c.source->channels);
    }
  if (t.clips.empty() && track.fx.empty()) return;

  t.trackId = xml_.newId();
  const std::string channelId = xml_.newId();
  t.volumeId = xml_.newId();
  const std::string destination = openFolders_.empty() ? masterId_ : openFolders_.back();
  xml_.open("Track",
            {{"contentType", "audio"}, {"loaded", "true"}, {"id", t.trackId}, {"name", track.name}, {"color", color}});
  writeChannel(channelId, channels ? channels : 2, destination, "regular", track.fx, t.volumeId);
  xml_.close();
  if (!t.clips.empty()) audioTracks_.push_back(std::move(t));
  summary_.tracks++;
}

// One mixer channel: channel count, where it is routed to (its folder or the master),
// its plugins and neutral mute, pan and volume. `volumeId` lets the caller pick the id of the
// volume parameter so clip gain automation can point at it.
void DawProjectWriter::writeChannel(const std::string &id, int channels, const std::string &destination,
                                    const char *role, const std::vector<Plugin> &fx, const std::string &volumeId) {
  xml_.open("Channel", {{"audioChannels", std::to_string(channels)},
                        {"destination", destination},
                        {"role", role},
                        {"solo", "false"},
                        {"id", id}});
  writePlugins(fx);
  xml_.empty("Mute", {{"value", "false"}, {"id", xml_.newId()}, {"name", "Mute"}});
  xml_.empty(
      "Pan",
      {{"max", "1"}, {"min", "0"}, {"unit", "normalized"}, {"value", "0.5"}, {"id", xml_.newId()}, {"name", "Pan"}});
  xml_.empty("Volume", {{"max", "2"},
                        {"min", "0"},
                        {"unit", "linear"},
                        {"value", "1"},
                        {"id", volumeId.empty() ? xml_.newId() : volumeId},
                        {"name", "Volume"}});
  xml_.close();
}

// The plugin list of one channel. Only VST2 plugins can be carried over: their state is
// written as an .fxp preset into the zip. Everything else is counted as skipped.
void DawProjectWriter::writePlugins(const std::vector<Plugin> &fx) {
  bool any = false;
  for (auto &p : fx) {
    unsigned uniqueId = 0;
    std::string preset = vst2Fxp(p, &uniqueId);
    if (preset.empty()) {
      summary_.pluginsSkipped++;
      continue;
    }
    if (!any) xml_.open("Devices");
    any = true;
    std::string name, vendor;
    vstNames(p.name, &name, &vendor);
    const std::string path = "plugins/" + fileNameOf(name) + "_" + std::to_string(presets_.size() + 1) + ".fxp";
    presets_.push_back({path, std::move(preset)});
    xml_.open("Vst2Plugin", {{"deviceID", std::to_string(uniqueId)},
                             {"deviceName", name},
                             {"deviceRole", "audioFX"},
                             {"deviceVendor", vendor},
                             {"loaded", "true"},
                             {"id", xml_.newId()},
                             {"name", name}});
    xml_.empty("Enabled", {{"value", p.bypassed ? "false" : "true"}, {"id", xml_.newId()}, {"name", "On/Off"}});
    xml_.empty("State", {{"path", path}});
    xml_.close();
    summary_.plugins++;
  }
  if (any) xml_.close();
}

// ------------------------------------------------------------------ timeline

// One lane per audio track with all its clips.
void DawProjectWriter::writeTimeline() {
  xml_.open("Arrangement", {{"id", xml_.newId()}});
  xml_.open("Lanes", {{"timeUnit", "seconds"}, {"id", xml_.newId()}});
  for (auto &t : audioTracks_) {
    xml_.open("Lanes", {{"track", t.trackId}, {"id", xml_.newId()}});
    xml_.open("Clips", {{"id", xml_.newId()}});
    for (const Clip *c : t.clips) writeClip(*c);
    xml_.close();
    writeGain(t);
    xml_.close();
  }
  xml_.close();
  xml_.close();
}

void DawProjectWriter::writeClip(const Clip &c) {
  const Source &source = *c.source;
  xml_.open("Clip", {{"time", f9(timeOfDay(c.position))},
                     {"duration", f9(c.length)},
                     {"contentTimeUnit", "seconds"},
                     {"playStart", f9(c.offset)},
                     {"fadeTimeUnit", "seconds"},
                     {"fadeInTime", f9(c.fadeIn)},
                     {"fadeOutTime", f9(c.fadeOut)},
                     {"name", c.name}});
  xml_.open("Audio", {{"channels", std::to_string(source.channels)},
                      {"sampleRate", std::to_string(source.sampleRate)},
                      {"duration", f9(source.duration())},
                      {"id", xml_.newId()}});
  xml_.empty("File", {{"path", audioName(source.path)}});
  xml_.close();
  xml_.close();
  summary_.clips++;
  summary_.fades += (c.fadeIn > 0) + (c.fadeOut > 0);
}

// The name of an audio file in the zip. Each source file goes in
// once, under audio/; files with the same name get a number (_2, _3 ...).
const std::string &DawProjectWriter::audioName(const std::string &path) {
  std::string &name = audioNames_[path];
  if (name.empty()) {
    const std::string file = baseName(path), base = stem(path);
    std::string unique = file;
    for (int n = 2; !usedNames_.insert(unique).second; n++)
      unique = base + "_" + std::to_string(n) + file.substr(base.size());
    name = "audio/" + unique;
    audioPaths_.push_back(path);
  }
  return name;
}

// DAWproject has no clip gain. We write it as volume automation on the track: a step to
// the clip's gain where the clip starts, and back to 1 (0 dB) after it if a gap follows.
void DawProjectWriter::writeGain(const AudioTrack &t) {
  const auto changed =
      std::count_if(t.clips.begin(), t.clips.end(), [](const Clip *c) { return std::fabs(c->gain - 1) > 1e-6; });
  if (!changed) return;
  summary_.gains += (int)changed;
  xml_.open("Points", {{"id", xml_.newId()}, {"unit", "linear"}});
  xml_.empty("Target", {{"parameter", t.volumeId}});
  for (size_t k = 0; k < t.clips.size(); k++) {
    const Clip &c = *t.clips[k];
    char gain[64];
    std::snprintf(gain, sizeof gain, "%.6f", c.gain);
    writeGainPoint(c.position, gain);
    if (k + 1 == t.clips.size() || t.clips[k + 1]->position > c.end() + 1e-9) writeGainPoint(c.end(), "1");
  }
  xml_.close();
}

void DawProjectWriter::writeGainPoint(double time, const std::string &value) {
  xml_.empty("RealPoint", {{"time", f9(timeOfDay(time))}, {"value", value}, {"interpolation", "hold"}});
}

// metadata.xml carries the title and a short comment with start timecode, sample rate and frame rate.
std::string DawProjectWriter::metadata() const {
  char comment[160];
  std::snprintf(comment, sizeof comment, "Exported from REAPER with AAFugo. Start %s, %d Hz, %g fps.",
                session_.tc(0).c_str(), session_.sampleRate, session_.fps);
  Xml xml;
  xml.open("MetaData");
  xml.element("Title", session_.name);
  xml.element("Comment", comment);
  xml.close();
  return xml.text();
}

}  // namespace

ExportSummary writeDawProject(const Session &s, const std::string &path) {
  return DawProjectWriter(s).write(path);
}

}  // namespace aafugo
