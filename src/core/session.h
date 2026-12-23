// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The session model every writer works from: tracks -> clips (audio only), how many non-audio
// items stay out, folders with their plugins, and the Pre-Flight findings.
// Times are seconds of REAPER project time; `offset` is the project start offset (PROJOFFS), so
// the timecode of a position is offset + position.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "envelope.h"

namespace aafugo {

struct Source {
  std::string path;
  bool exists = false;
  int sampleRate = 0;
  int channels = 0;
  bool isFloat = false;  // 32-bit float audio
  long long frames = 0;
  unsigned long long timeRef = 0;  // BWF time reference, samples since midnight
  double duration() const { return (frames && sampleRate) ? double(frames) / sampleRate : 0.0; }
};

struct Plugin {
  std::string name;  // "VST: ReaEQ (Cockos)", "JS: loser/Saturation"
  std::string type;  // VST, VST3, AU, JS, CLAP, DX, LV2
  bool bypassed = false;
  std::vector<std::string> state;  // the plugin block's lines (base64 for VST)
};

struct Clip {
  std::string name;
  double position = 0, length = 0, offset = 0;
  double fadeIn = 0, fadeOut = 0;
  double gain = 1.0;
  std::vector<std::string> needsRender;  // "take FX", "playrate", "pitch", "stretch markers"
  int takes = 1;
  bool muted = false;
  std::string color;  // "#RRGGBB", item color else the track's
  int chanmode = 0;   // REAPER take channel mode (I_CHANMODE)
  std::shared_ptr<Source> source;
  // the source channels the take plays, in order; -1 = mono downmix of all channels.
  // REAPER: 0 normal, 1 reverse stereo, 2 mono (downmix), 3.. mono of channel n-3, 67.. stereo pair from n-67
  std::vector<int> chanmap() const;
  int channels() const { return (int)chanmap().size(); }
  double end() const { return position + length; }
  bool plays() const { return !muted && source && source->exists && source->frames > 0; }
};

struct Track {
  std::string name;
  double volume = 1.0;            // fader, linear (VOLPAN)
  double pan = 0.0;               // -1 left .. +1 right (VOLPAN)
  double folderGain = 1.0;        // product of the folder faders above (folder option)
  bool folderAutomation = false;  // a folder above has volume or pan automation (not carried)
  bool folderPan = false;         // a folder above is panned (no equivalent)
  Envelope volEnv;                // active volume envelope (amplitude)
  Envelope panEnv;                // active pan envelope, -1 left .. +1 right
  int index = 0;
  std::vector<Clip> clips;
  int channels = 1;
  std::vector<Plugin> fx;
  bool isFolder = false;
  int depth = 0;
  std::string color;
};

struct Finding {
  std::string level;  // problem | warning | note | ok
  std::string title;
  std::string detail;
};

struct Session {
  std::string name;
  int sampleRate = 48000;
  double fps = 25.0;
  double offset = 0.0;
  std::vector<Track> tracks;
  std::map<std::string, int> nonAudio;  // items that stay out: kind (MIDI, VIDEO, NOTES, SUBPROJECT ...) -> number
  std::vector<Finding> findings;
  std::vector<Plugin> masterFx;
  int nonAudioItems() const;             // all kinds together
  std::string tc(double seconds) const;  // a project time as timecode "01:00:12:05"
};

// The source for a media file, with its format from the WAV header. `exists` is false when the file is missing.
std::shared_ptr<Source> openSource(const std::string &path);

// Read a .rpp file, with the Pre-Flight list. Throws std::runtime_error when the file can't be read.
Session loadRpp(const std::string &path);
// Same from the project text (as REAPER hands it out); `path` locates relative media.
Session parseRpp(const std::string &text, const std::string &path);

// The folders whose level is not 0 dB (fader, or an envelope that never moves), for the export window:
// "DX Stem -24 dB, Music -3.5 dB". At most three are named, then "and N more". Empty when there are none.
std::string folderLevelsText(const Session &s);

}  // namespace aafugo
