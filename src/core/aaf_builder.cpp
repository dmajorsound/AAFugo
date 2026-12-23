// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Building blocks of an AAF (see aaf_builder.h).

#include "aaf_builder.h"

namespace aafugo {
namespace aaf {

Builder::Builder(int sampleRate, int framesPerSecond)
    : now_(timestampNow()), sampleRate_(sampleRate), fps_(framesPerSecond), content_(make(ClassId::ContentStorage)) {}

// ------------------------------------------------------------------ mobs and slots

Object *Builder::addMob(ClassId kind, const std::string &name, const Bytes &id) {
  Object *mob = make(kind);
  mob->set(Pid::MobName, text(name)).set(Pid::MobId, id).set(Pid::CreationTime, now_).set(Pid::LastModified, now_);
  content_->insert(Pid::Mobs, "Mobs", Pid::MobId, id, mob);
  return mob;
}

Object *Builder::addEssence(const Bytes &id) {
  Object *essence = make(ClassId::EssenceData);
  essence->set(Pid::EssenceMobId, id);
  content_->insert(Pid::EssenceDataObjects, "EssenceData", Pid::EssenceMobId, id, essence);
  return essence;
}

// Every slot carries a PhysicalTrackNumber: without it Nuendo refused the file with 801200CF
// (AAFRESULT_PROP_NOT_PRESENT), one of the fixes that made the AAF open by 0.2.2 (2026-12-09).
void Builder::addSlot(Object *mob, unsigned slotId, const std::string &name, long rate, Object *segment,
                      unsigned trackNumber) {
  Object *slot = make(ClassId::TimelineMobSlot);
  slot->set(Pid::SlotId, uint32(slotId))
      .set(Pid::SlotName, text(name))
      .set(Pid::Origin, int64(0))
      .set(Pid::EditRate, rational(rate))
      .setObject(Pid::SlotSegment, "Segment", segment)
      .set(Pid::PhysicalTrackNumber, uint32(trackNumber));
  mob->append(Pid::MobSlots, "Slots", slot);
}

void Builder::addAudioSlot(Object *mob, unsigned slotId, const std::string &name, Object *segment,
                           unsigned trackNumber) {
  addSlot(mob, slotId, name, sampleRate_, segment, trackNumber);
}

// The timecode is 12 hours long and non-drop.
void Builder::addTimecodeSlot(Object *mob, unsigned slotId, const std::string &name, long long start,
                              unsigned trackNumber) {
  Object *timecode = component(ClassId::Timecode, Definition::Timecode, (long long)fps_ * 3600 * 12);
  timecode->set(Pid::TimecodeStart, int64(start))
      .set(Pid::TimecodeFps, uint16((unsigned)fps_))
      .set(Pid::TimecodeDrop, Bytes(1, '\0'));
  addSlot(mob, slotId, name, fps_, timecode, trackNumber);
}

// ------------------------------------------------------------------ what lies in a slot

// Everything with a length on a timeline: what kind of data it is and how long.
Object *Builder::component(ClassId id, Definition data, long long length) {
  Object *c = make(id);
  c->setWeak(Pid::DataDefinition, weakRef(data)).set(Pid::Length, int64(length));
  return c;
}

Object *Builder::clip(long long length, const Bytes &mobId, unsigned slotId, long long start) {
  Object *c = component(ClassId::SourceClip, Definition::Sound, length);
  c->set(Pid::StartTime, int64(start)).set(Pid::SourceId, mobId).set(Pid::SourceMobSlotId, uint32(slotId));
  return c;
}

Object *Builder::sourceClip(long long length, const Bytes &mobId, long long start) {
  return clip(length, mobId, 1, start);
}

// An all-zero mob id means "the original source ends here".
Object *Builder::originalSource(long long length) {
  return clip(length, Bytes(32, '\0'), 0, 0);
}

Object *Builder::filler(long long length) {
  return component(ClassId::Filler, Definition::Sound, length);
}

// An AAF crossfade is always symmetric, so an uneven REAPER crossfade is evened out; the Pre-Flight says where.
Object *Builder::transition(long long length, long long cut) {
  Object *t = component(ClassId::Transition, Definition::Sound, length);
  t->set(Pid::TransitionCutPoint, int64(cut));
  t->setObject(Pid::TransitionOperation, "OperationGroup", operation(Definition::Dissolve, length, nullptr));
  return t;
}

// ------------------------------------------------------------------ effects

Object *Builder::operation(Definition operation, long long length, Object *input) {
  Object *group = component(ClassId::OperationGroup, Definition::Sound, length);
  group->setWeak(Pid::Operation, weakRef(operation));
  if (input) group->append(Pid::InputSegments, "InputSegments", input);
  return group;
}

Object *Builder::effect(Definition op, Definition parameter, long long length, Object *input, double value) {
  Object *group = operation(op, length, input);
  Object *fixed = make(ClassId::ConstantValue);
  fixed->set(Pid::ParameterDefinition, definitionId(parameter)).set(Pid::ParameterValue, indirectRational(value));
  group->insert(Pid::Parameters, "Parameters", Pid::DefinitionId, definitionId(parameter), fixed);
  return group;
}

// The control points stand at fractions (0..1) of the segment's length, with
// straight lines between them (REAPER's square points arrive here as steps, see envelope.h).
Object *Builder::effect(Definition op, Definition parameter, long long length, Object *input, const Curve &curve) {
  Object *group = operation(op, length, input);
  Object *varying = make(ClassId::VaryingValue);
  varying->set(Pid::ParameterDefinition, definitionId(parameter))
      .setWeak(Pid::Interpolation, weakRef(Definition::Linear));
  for (auto &p : curve) {
    Object *point = make(ClassId::ControlPoint);
    point->set(Pid::ControlPointTime, rationalOf(p.first))
        .set(Pid::ControlPointValue, indirectRational(p.second))
        .set(Pid::ControlPointEditHint, Bytes(1, '\x01'));
    varying->append(Pid::PointList, "PointList", point);
  }
  group->insert(Pid::Parameters, "Parameters", Pid::DefinitionId, definitionId(parameter), varying);
  return group;
}

}  // namespace aaf
}  // namespace aafugo
