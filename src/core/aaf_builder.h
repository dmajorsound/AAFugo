// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The building blocks of a session as AAF objects: mobs (the composition and its media), their slots (tracks), and what
// lies in a slot: clips, silence, fades, effects. All lengths are in units of the slot's edit rate: samples for audio,
// frames for timecode.
#pragma once

#include <string>

#include "aaf_objects.h"
#include "envelope.h"

namespace aafugo {
namespace aaf {

class Builder {
 public:
  // Audio slots run at the sample rate, timecode slots at the frame rate.
  Builder(int sampleRate, int framesPerSecond);

  Object *make(ClassId id) { return pool_.make(id); }

  // The ContentStorage: it holds every mob and every piece of embedded audio (EssenceData).
  const Object &content() const { return *content_; }

  // A mob with the name, id and dates every mob carries, added to the content.
  Object *addMob(ClassId kind, const std::string &name, const Bytes &id);
  // Embedded audio of the source mob `id`.
  Object *addEssence(const Bytes &id);

  // A slot (a track) on a mob: its number, name, what it plays and its track number.
  void addAudioSlot(Object *mob, unsigned slotId, const std::string &name, Object *segment, unsigned trackNumber);
  // A timecode slot that starts at `start` frames.
  void addTimecodeSlot(Object *mob, unsigned slotId, const std::string &name, long long start, unsigned trackNumber);

  // A clip that plays `length` units of slot 1 of mob `mobId`, starting at `start`.
  Object *sourceClip(long long length, const Bytes &mobId, long long start);
  // The end of the chain: nothing is known about where this audio came from.
  Object *originalSource(long long length);
  // Silence between clips (and the room fades need on the silent side).
  Object *filler(long long length);
  // A fade or crossfade: a Transition with a "Mono Audio Dissolve". In a sequence a transition
  // overlaps the components on both sides of it by its length; `cut` is where the edit point is
  // (0 = start: fade-in, length = end: fade-out, length/2 = centered crossfade).
  Object *transition(long long length, long long cut);

  // An effect (gain or pan) around `input`, with a fixed value or an automation curve.
  Object *effect(Definition operation, Definition parameter, long long length, Object *input, double value);
  Object *effect(Definition operation, Definition parameter, long long length, Object *input, const Curve &curve);

  // The time all dates of this AAF show.
  const Bytes &now() const { return now_; }

 private:
  Object *component(ClassId id, Definition data, long long length);
  void addSlot(Object *mob, unsigned slotId, const std::string &name, long rate, Object *segment, unsigned trackNumber);
  Object *clip(long long length, const Bytes &mobId, unsigned slotId, long long start);
  Object *operation(Definition operation, long long length, Object *input);

  ObjectPool pool_;
  Bytes now_;
  int sampleRate_, fps_;
  Object *content_;
};

}  // namespace aaf
}  // namespace aafugo
