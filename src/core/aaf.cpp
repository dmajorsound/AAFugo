// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The AAF writer (see aaf.h): turns the session into AAF objects and writes them into a compound file.
//   compound_file  the outer form of the file: folders and streams
//   aaf_objects    AAF objects, their properties and how they are stored
//   aaf_builder    the building blocks: mobs, slots, clips, fades, effects
//   aaf_media      the audio files the clips play
//   aaf (here)     the session itself: tracks, clips, levels, the guide mix
// Layout and byte formats follow pyaaf2's output, which Nuendo 13 and OLAAF read (see aaf.h).
//
// How it is checked without Pro Tools or Nuendo: aafugo-cli writes the AAF, pyaaf2 and OLAAF's olaaf-cli read it
// back. Neither of them checks the file header's class id, so the real test stays an import at Bernd's (see
// CompoundFile::header: that is what they missed before 0.2.2).

#include "aaf.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "aaf_builder.h"
#include "aaf_media.h"
#include "compound_file.h"
#include "files.h"
#include "lanes.h"
#include "text.h"

namespace aafugo {

namespace {

using namespace aaf;

#include "aaf_template.inc"

// AAF pan: 0 left, 0.5 center, 1 right. REAPER pan: -1 left, 0 center, +1 right.
double aafPan(double pan) {
  return (std::max(-1.0, std::min(1.0, pan)) + 1.0) / 2.0;
}

// True when a gain changes nothing (0 dB).
bool isUnity(double gain) {
  return std::fabs(gain - 1.0) <= 1e-6;
}

// "ReaEQ; ReaComp (bypassed)": the plugins of a track for its comment.
std::string pluginList(const std::vector<Plugin> &fx) {
  std::string list;
  for (auto &p : fx) appendTo(&list, p.name + (p.bypassed ? " (bypassed)" : ""), "; ");
  return list;
}

class AafWriter {
 public:
  AafWriter(const Session &session, const AafOptions &options)
      : session_(session),
        options_(options),
        sampleRate_(session.sampleRate > 0 ? session.sampleRate : 48000),
        fps_(std::max(1, (int)std::lround(session.fps))),
        builder_(sampleRate_, fps_),
        media_(builder_, sampleRate_) {}

  AafSummary write(const std::string &path);

 private:
  // One AAF track: the clips of one lane of a REAPER track, for one channel.
  struct Voice {
    const Track &track;
    const Lane &clips;
    int channel, channels;
  };

  // A sequence that is being put together: fillers, clips and transitions in order.
  struct Sequence {
    Object *object;
    long long length = 0;
    void add(Object *component, long long samples) {
      object->append(Pid::SequenceComponents, "Components", component);
      length += samples;
    }
    // A transition overlaps its neighbours, so it counts negative.
    void addTransition(Object *component, long long samples) { add(component, -samples); }
  };

  void addGuide();
  void addComposition();
  void addComment(const std::string &name, const std::string &value);
  void addTracks();
  void addTrack(const Track &track, const std::string &numberEnding);
  Sequence makeSequence(const Voice &v);
  Object *makeClip(const Voice &v, const Clip &c, const LaneEdit &e);
  Object *withClipGain(const Track &track, const Clip &c, const LaneEdit &e, Object *clip);
  Object *withPan(const Voice &v, const Sequence &s);
  Object *withTrackLevel(const Track &track, long long length, Object *input);
  double folderLevel(const Track &track) const { return options_.foldFolders ? track.folderGain : 1.0; }
  double seconds(long long samples) const { return double(samples) / sampleRate_; }
  long long store(const std::string &path, std::string *error);

  const Session &session_;
  const AafOptions &options_;
  const int sampleRate_, fps_;  // the frame rate is rounded: 29.97 -> 30
  Builder builder_;
  Media media_;
  AafSummary summary_;
  Track guide_;
  std::vector<const Track *> tracks_;  // in the order of the AAF: the guide first
  Object *composition_ = nullptr;
  unsigned lastSlot_ = 1;  // slot 1 is the timecode track
};

AafSummary AafWriter::write(const std::string &path) {
  if (options_.linked) {
    const std::string folder =
        options_.mediaDir.empty() ? dirName(path) + "/" + stem(path) + " Audio Files" : options_.mediaDir;
    if (!media_.linkInto(folder)) {
      summary_.error = "can't create the media folder " + folder;
      return summary_;
    }
    summary_.mediaDir = media_.linkFolder();
  }
  addGuide();
  for (auto &t : session_.tracks) tracks_.push_back(&t);
  addComposition();
  addTracks();
  summary_.mediaFiles = media_.filesWritten();

  const long long size = store(path, &summary_.error);
  summary_.ok = size >= 0;
  summary_.bytes = std::max(0LL, size);
  return summary_;
}

// ------------------------------------------------------------------ the composition

// The guide mix goes on top, as a track of its own. It is an ordinary first track with one clip, so it runs
// through exactly the same code as every other track.
// Bernd's request (0.2.3, 2026-12-10, commit c17db22): the stereo master mix as the top track "Guide", at the
// video's position. Since 2026-12-13 (PR #3) it is exactly as long as the video.
void AafWriter::addGuide() {
  if (options_.guidePath.empty()) return;
  Clip c;
  c.source = openSource(options_.guidePath);
  if (c.source->frames <= 0) return;
  c.name = guide_.name = "Guide";
  c.position = options_.guidePos;
  c.length = c.source->duration();
  guide_.channels = c.source->channels;
  guide_.clips.push_back(std::move(c));
  tracks_.push_back(&guide_);
  summary_.guide = true;
}

// The CompositionMob is the session: a timecode track (TC1) and one track per channel and lane.
// Its comments carry the export details and the plugin lists, which AAF can't carry as plugins.
void AafWriter::addComposition() {
  composition_ = builder_.addMob(ClassId::CompositionMob, session_.name, newMobId());
  composition_->set(Pid::UsageCode, topLevelUsage());

  char about[160];
  snprintf(about, sizeof about, "Exported from REAPER with AAFugo. Start %s, %d Hz, %g fps.", session_.tc(0).c_str(),
           sampleRate_, session_.fps);
  addComment("AAFugo", about);
  for (const Track *t : tracks_)
    if (!t->fx.empty()) addComment((t->isFolder ? "Folder " : "Track ") + t->name, pluginList(t->fx));
  if (!session_.masterFx.empty()) addComment("Master", pluginList(session_.masterFx));

  builder_.addTimecodeSlot(composition_, 1, "TC1", std::llround(session_.offset * fps_), 1);
}

void AafWriter::addComment(const std::string &name, const std::string &value) {
  Object *comment = builder_.make(ClassId::TaggedValue);
  comment->set(Pid::TagName, text(name.substr(0, 64))).set(Pid::TagValue, indirectText(value));
  composition_->append(Pid::UserComments, "UserComments", comment);
}

// Pro Tools renames duplicates on import, Nuendo shows them twice: the second gets " (2)".
// The number is kept apart from the name, so that shortening a long name never cuts it off
// (2026-12-12, bug, PR #1: the 31-character cut used to swallow the " (2)").
void AafWriter::addTracks() {
  std::map<std::string, int> seen;
  for (const Track *t : tracks_) {
    const int k = ++seen[t->name];
    if (k > 1) summary_.renamed++;
    addTrack(*t, k > 1 ? " (" + std::to_string(k) + ")" : "");
  }
}

// Every REAPER track becomes one AAF track per channel (mono pairs .L / .R for stereo) and per
// lane (stacked clips go to "Name 2", "Name 3" ...). Folders without clips leave no track.
void AafWriter::addTrack(const Track &track, const std::string &numberEnding) {
  const std::vector<Lane> trackLanes = lanes(track, sampleRate_);
  if (!trackLanes.empty()) summary_.tracks++;
  for (size_t li = 0; li < trackLanes.size(); li++) {
    // the lane is as wide as its widest clip (after the item channel modes)
    int channels = 1;
    for (const Clip *c : trackLanes[li]) channels = std::max(channels, c->channels());
    for (int ch = 0; ch < channels; ch++) {
      // The track name: "Name", duplicates "Name (2)", lanes "Name 2", channels "Name.L" / "Name.R".
      // For Pro Tools only the name itself is shortened to fit 31 characters; the number, lane
      // and channel endings always stay whole, and umlauts are never cut in half.
      std::string ending = numberEnding;
      if (li > 0) ending += " " + std::to_string(li + 1);
      if (channels == 2) ending += ch ? ".R" : ".L";
      if (channels > 2) ending += "." + std::to_string(ch + 1);

      // Track pan (inside) and level (outside), as OperationGroups around the sequence, the way Avid writes them.
      const Voice voice{track, trackLanes[li], ch, channels};
      const Sequence sequence = makeSequence(voice);
      Object *segment = withTrackLevel(track, sequence.length, withPan(voice, sequence));
      const unsigned trackNumber = lastSlot_++;
      builder_.addAudioSlot(composition_, lastSlot_, fitName(track.name, ending, options_.nameLimit), segment,
                            trackNumber);
    }
  }
}

// ------------------------------------------------------------------ clips

// Puts the clips of a lane on the timeline. Positions, crossfades and fades come from planLane, already fitted so that
// no two transitions lie over each other (Pro Tools turns those into hard cuts; 2026-12-13, PR #5).
AafWriter::Sequence AafWriter::makeSequence(const Voice &v) {
  Sequence seq{builder_.make(ClassId::Sequence)};
  seq.object->setWeak(Pid::DataDefinition, weakRef(Definition::Sound));
  const std::vector<LaneEdit> plan = planLane(v.clips, sampleRate_);
  long long end = 0, fadeOut = 0;  // of the clip before
  for (size_t k = 0; k < plan.size(); k++) {
    const LaneEdit &e = plan[k];
    if (e.xfadeIn > 0) {
      // a crossfade: the overlap becomes a centered transition between the two clips
      seq.addTransition(builder_.transition(e.xfadeIn, e.xfadeIn / 2), e.xfadeIn);
      summary_.crossfades++;
    } else {
      // a gap: the previous clip's fade-out, silence, this clip's fade-in. The filler is
      // as long as the gap plus both fades, because the fade transitions overlap it.
      if (fadeOut > 0) {
        seq.addTransition(builder_.transition(fadeOut, fadeOut), fadeOut);
        summary_.fades++;
      }
      const long long silence = e.pos - end + fadeOut + e.fadeIn;
      if (silence > 0) seq.add(builder_.filler(silence), silence);
      if (e.fadeIn > 0) {
        seq.addTransition(builder_.transition(e.fadeIn, 0), e.fadeIn);
        summary_.fades++;
      }
    }
    seq.add(makeClip(v, *v.clips[k], e), e.len);
    end = e.pos + e.len;
    fadeOut = e.fadeOut;
  }

  // the last clip's fade-out needs a filler to fade into
  if (fadeOut > 0) {
    seq.addTransition(builder_.transition(fadeOut, fadeOut), fadeOut);
    seq.add(builder_.filler(fadeOut), fadeOut);
    summary_.fades++;
  }
  // The sequence's length must not be 0: a missing length was another cause of Nuendo's 801200CF (by 0.2.2).
  seq.object->set(Pid::Length, int64(seq.length));
  return seq;
}

// One clip: which source channel this track plays (after the item's channel mode),
// its media, its start inside the file and its gain.
Object *AafWriter::makeClip(const Voice &v, const Clip &c, const LaneEdit &e) {
  const std::vector<int> map = c.chanmap();
  const Bytes &mob = media_.masterMob(*c.source, map[std::min((size_t)v.channel, map.size() - 1)]);
  if (mob.empty()) return builder_.filler(e.len);  // unreadable media: keep the timing
  summary_.clips++;
  Object *clip = builder_.sourceClip(e.len, mob, std::llround(c.offset * sampleRate_) + e.head);
  return withClipGain(v.track, c, e, clip);
}

// Puts the clip's gain around the clip; 0 dB adds nothing. Float audio with peaks over 0 dBFS was turned down for the
// AAF, and the clip gain brings it back up (see Media::clipGain).
//
// Resolve: the track level (its volume envelope or its fader, times the folder level when folders are folded in) rides
// on the clip. Points at the clip's start and end and at every
// envelope point in between, each times the clip's own gain; a level that never moves inside the
// clip becomes a fixed clip gain.
// Why (2026-12-14, Bernd's tests in Resolve, commits 80e628d and 221c715, PR #8): Fairlight reads clip
// gain, also as a curve (VaryingValue), but drops track volume and its automation without a word.
// Rejected: one general AAF for Nuendo, Resolve and Logic alike (commit a7d878f, the same day); Resolve
// lost every track level with it, so it got a target of its own.
Object *AafWriter::withClipGain(const Track &track, const Clip &c, const LaneEdit &e, Object *clip) {
  double gain = c.gain * media_.clipGain(*c.source);
  if (options_.trackLevelOnClips) {
    gain *= folderLevel(track);
    if (track.volEnv.empty()) {
      gain *= track.volume;
    } else {
      const Curve curve = curveBetween(track.volEnv, seconds(e.pos), seconds(e.pos + e.len), gain);
      gain = curve[0].second;
      const bool moves =
          std::any_of(curve.begin(), curve.end(), [&](auto &p) { return std::fabs(p.second - gain) > 1e-6; });
      if (moves) {
        summary_.gains++;
        return builder_.effect(Definition::Gain, Definition::Amplitude, e.len, clip, curve);
      }
    }
  }
  if (isUnity(gain)) return clip;
  summary_.gains++;
  return builder_.effect(Definition::Gain, Definition::Amplitude, e.len, clip, gain);
}

// ------------------------------------------------------------------ track pan and level

// Puts the track's pan around its sequence. A stereo pair is panned hard left / right.
// Not carried (Pre-Flight says so): pan on stereo tracks, folder pan and folder automation,
// curve shapes other than linear and square (they become straight lines).
Object *AafWriter::withPan(const Voice &v, const Sequence &s) {
  const Track &t = v.track;
  const bool mono = v.channels == 1;
  if (mono && !t.panEnv.empty() && s.length > 0) {
    Curve curve = curveOf(t.panEnv, seconds(s.length));
    for (auto &p : curve) p.second = aafPan(p.second);
    summary_.panAutomation++;
    return builder_.effect(Definition::Pan, Definition::PanPosition, s.length, s.object, curve);
  }
  const bool panned = !t.panEnv.empty() || std::fabs(t.pan) > 1e-6;
  if (v.channels > 2 || (mono && !panned)) return s.object;
  summary_.pans++;
  const double position = mono ? aafPan(t.pan) : v.channel;
  return builder_.effect(Definition::Pan, Definition::PanPosition, s.length, s.object, position);
}

// Puts the track's level around `input`. Folder faders above the track are multiplied into its level when the
// user switches on "Add folder levels to the tracks" (2026-12-14, PR #8; 0.2 always did).
Object *AafWriter::withTrackLevel(const Track &track, long long length, Object *input) {
  // For Resolve the level already rides on the clips (see withClipGain): the track stays at 0 dB.
  if (options_.trackLevelOnClips) return input;
  if (!track.volEnv.empty() && length > 0) {
    Curve curve = curveOf(track.volEnv, seconds(length));
    for (auto &p : curve) p.second = std::max(0.0, p.second) * folderLevel(track);
    summary_.volumeAutomation++;
    return builder_.effect(Definition::Gain, Definition::Amplitude, length, input, curve);
  }
  const double level = track.volume * folderLevel(track);
  if (isUnity(level)) return input;
  summary_.trackGains++;
  return builder_.effect(Definition::Gain, Definition::Amplitude, length, input, level);
}

// ------------------------------------------------------------------ the file

// Sets the LastModified date (0x3b02) in the template's header properties. The stream has a 4-byte head, one 6-byte
// entry per property (id, stored form, length) and then the values (see Object::store).
void setLastModified(Bytes *properties, const Bytes &now) {
  const char *data = properties->data();
  const unsigned count = get16(data + 2);
  size_t value = 4 + 6 * count;
  for (unsigned i = 0; i < count; i++) {
    const char *entry = data + 4 + 6 * i;
    const unsigned length = get16(entry + 4);
    if (get16(entry) == 0x3b02 && length == now.size()) {
      properties->replace(value, length, now);
      return;
    }
    value += length;
  }
}

// Writes the template and the content into the file. Returns the size of the file, or -1.
// The template brings the object model (MetaDictionary), the dictionary, the header and the
// weak-reference table, exactly as pyaaf2 wrote them. Only the header's LastModified date is
// set to now. Our ContentStorage goes under the header as "Content-3b03".
// The template exists since 0.2.0 (2026-11-28, commit b57c9d1) and is made with tools/make_aaf_template.py from a
// pyaaf2 file; only the content (mobs and audio) is written here.
long long AafWriter::store(const std::string &path, std::string *error) {
  CompoundFile file;
  std::map<std::string, int> folders{{"", CompoundFile::kRoot}};
  const char *blob = (const char *)kAafTemplateBlob;
  for (auto &e : kAafTemplate) {
    const std::string full = e.path;
    const Bytes classId(blob + e.clsid, 16);
    if (full == "/") {
      file.setClass(CompoundFile::kRoot, classId);
      continue;
    }
    const size_t slash = full.find_last_of('/');
    const int parent = folders[full.substr(0, slash)];
    const std::string name = full.substr(slash + 1);
    if (e.dir) {
      folders[full] = file.addFolder(parent, name, classId);
      continue;
    }
    Bytes data(blob + e.off, e.len);
    if (full == "/Header-2/properties") setLastModified(&data, builder_.now());
    file.addStream(parent, name, std::move(data));
  }
  const Object &content = builder_.content();
  content.store(file, file.addFolder(folders["/Header-2"], "Content-3b03", content.classId()));
  return file.write(path, error);
}

}  // namespace

AafSummary writeAaf(const Session &s, const std::string &path, const AafOptions &options) {
  return AafWriter(s, options).write(path);
}

}  // namespace aafugo
