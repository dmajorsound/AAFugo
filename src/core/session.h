// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The session model every writer works from: tracks -> clips (audio only), the non-audio items
// that were sorted out, folders with their plugins, and the Pre-Flight findings.
// Times are seconds of REAPER project time; `offset` is the project start offset (PROJOFFS), so
// the timecode of a position is offset + position.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace aafugo {

struct Source {
  std::string path;
  bool exists = false;
  bool isWav = false;
  int sampleRate = 0;
  int channels = 0;
  int bits = 0;
  long long frames = 0;
  unsigned long long timeRef = 0;  // BWF time reference, samples since midnight
  double duration() const { return (frames && sampleRate) ? double(frames) / sampleRate : 0.0; }
};

struct Plugin {
  std::string name;  // "VST: ReaEQ (Cockos)", "JS: loser/Saturation"
  std::string type;  // VST, VST3, AU, JS, CLAP, DX, LV2
  bool bypassed = false;
  bool offline = false;
  std::string preset;
  std::vector<std::string> values;  // JS slider values
  std::vector<std::string> state;   // the plugin block's lines (base64 for VST)
};

struct Clip {
  std::string name;
  double position = 0, length = 0, offset = 0;
  double fadeIn = 0, fadeOut = 0;
  int fadeInShape = 0, fadeOutShape = 0;
  double gain = 1.0;
  double playrate = 1.0;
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

struct EnvPoint {
  double time = 0, value = 0;
  int shape = 0;  // 0 linear, 1 square, others: curves (treated as linear)
};

struct Track {
  std::string name;
  double volume = 1.0;                                     // fader, linear (VOLPAN)
  double pan = 0.0;                                        // -1 left .. +1 right (VOLPAN)
  double folderGain = 1.0;                                 // product of the folder faders above (folder option)
  bool folderAutomation = false;                           // a folder above has volume or pan automation (not carried)
  std::vector<std::pair<std::string, double>> folderPans;  // non-center folder pans (no equivalent)
  std::vector<EnvPoint> volEnv;                            // active volume envelope (amplitude)
  std::vector<EnvPoint> panEnv;                            // active pan envelope, -1 left .. +1 right
  int index = 0;
  std::vector<Clip> clips;
  int channels = 1;
  std::vector<Plugin> fx;
  bool isFolder = false;
  int depth = 0;
  std::string parent;
  std::string color;
};

struct NonAudio {
  std::string kind;  // MIDI, VIDEO, NOTES, SUBPROJECT, GENERATOR, OTHER
  std::string track;
  double position = 0, length = 0;
  std::string name;
};

struct Finding {
  std::string level;  // problem | warning | note | ok
  std::string title;
  std::string detail;
};

struct Session {
  std::string path, name;
  int sampleRate = 48000;
  double fps = 25.0;
  double offset = 0.0;
  std::vector<Track> tracks;
  std::vector<NonAudio> nonaudio;
  std::vector<Finding> findings;
  std::vector<std::pair<std::string, double>> videos;
  std::vector<Plugin> masterFx;
  std::string tc(double seconds) const;
};

// Fill a Source's format fields from its WAV header (path set, file exists).
void probeWav(Source &s);

// Cuts the WAV file at `path` to exactly `frames` sample frames, starting `skip` frames into its
// audio: the first `skip` frames are dropped, and frames missing at the end are filled with
// silence. Every other chunk stays as it was. Used for the guide mix, which REAPER renders a
// little wider than the video so it can be cut here to the exact sample (2026-12-13, PR #3: REAPER rounds a custom
// render range to whole milliseconds).
// Returns the number of frames the file had before, or -1 if it could not be read or written.
long long fitWavLength(const std::string &path, long long skip, long long frames);

// Read a .rpp file. Throws std::runtime_error when the file can't be read.
Session loadRpp(const std::string &path);
// Same from the project text (as REAPER hands it out); `path` locates relative media.
Session parseRpp(const std::string &text, const std::string &path);

// The folders whose level is not 0 dB (fader, or an envelope that never moves), for the export window:
// "DX Stem -24 dB, Music -3.5 dB". At most three are named, then "and N more". Empty when there are none.
std::string folderLevelsText(const Session &s);

// Split a track's playing clips into lanes one sequence can hold: crossfades stay in the lane,
// stacked clips go to the next lane, clips shorter than one sample are left out.
std::vector<std::vector<const Clip *>> lanes(const Track &t, int sampleRate);

// How one clip sits in an AAF sequence, in samples. In AAF a fade or crossfade is a transition
// that lies over the clip, and two transitions must never lie over each other: the fade-in or
// crossfade at the start of a clip plus the fade-out or crossfade at its end must fit into the
// clip. REAPER allows them to overlap (a short item with a crossfade and a long fade-out), Pro
// Tools then rejects the dissolve ("improperly constructed audio dissolve") and makes a cut.
// Added 2026-12-13 for Bernd's SpottingDemo import (PR #5, released in 0.2.5).
struct LaneEdit {
  long long pos = 0, len = 0;  // where the clip starts on the timeline and how long it is
  long long head = 0;          // samples cut off the clip's start (added to its offset in the file)
  long long xfadeIn = 0;       // crossfade with the clip before (0 = none)
  long long fadeIn = 0;        // fade-in when there is no crossfade at the start
  long long fadeOut = 0;       // fade-out when there is no crossfade at the end
  bool fadeShortened = false;  // a fade was made shorter so that it fits next to the others
};

// Plans a lane (from lanes()) for one AAF sequence: positions, crossfades and fades in samples,
// with the fades shortened where they would overlap a crossfade or each other. Crossfades keep
// their length, because they hold the clips in place. `fades` false leaves fades and crossfades
// out and moves overlapping clips behind the one before (the same as an export without fades).
std::vector<LaneEdit> planLane(const std::vector<const Clip *> &clips, int sampleRate, bool fades);

// Sort non-audio items onto their own "NON-AUDIO - ..." tracks at the end of the project text.
// Returns the new text; `moved` gets "KIND count" pairs.
std::string sortNonAudio(const std::string &rppText, std::vector<std::pair<std::string, int>> *moved);

// The number of characters in a UTF-8 text (not bytes: "Ä" is one character, two bytes).
size_t utf8Length(const std::string &text);

// Fits a name into `limit` characters, the way Pro Tools needs its track names: `base` is shortened
// so that base + tail fits, cut between characters (never inside an umlaut), without a trailing space.
// `tail` (" (2)", " 2", ".L") is always kept whole. A limit of 0 means no limit.
// Added 2026-12-12 (PR #1) after an umlaut cut in half swallowed the dot of ".L" in Pro Tools names.
std::string fitName(const std::string &base, const std::string &tail, size_t limit);

}  // namespace aafugo
