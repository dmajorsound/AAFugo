// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The objects of an AAF: every object has a class and a list of properties, and a property holds a value, a reference
// to other objects or a stream of audio. This part knows how they are named, numbered and stored; what the session
// looks like as AAF objects is up to aaf_builder and aaf.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "bytes.h"
#include "compound_file.h"

namespace aafugo {
namespace aaf {

// The classes and properties used here, with their codes from the AAF object specification.
enum class ClassId : unsigned {
  SourceClip = 0x1100,
  Filler = 0x0900,
  OperationGroup = 0x0a00,
  Sequence = 0x0f00,
  Timecode = 0x1400,
  Transition = 0x1700,
  ContentStorage = 0x1800,
  ControlPoint = 0x1900,
  EssenceData = 0x2300,
  WaveDescriptor = 0x2c00,
  TapeDescriptor = 0x2e00,
  NetworkLocator = 0x3200,
  CompositionMob = 0x3500,
  MasterMob = 0x3600,
  SourceMob = 0x3700,
  TimelineMobSlot = 0x3b00,
  ConstantValue = 0x3d00,
  VaryingValue = 0x3e00,
  TaggedValue = 0x3f00,  // a comment
};

enum class Pid : unsigned {
  // components: everything that has a length on a timeline
  DataDefinition = 0x0201,
  Length = 0x0202,
  SequenceComponents = 0x1001,
  SourceId = 0x1101,         // the mob a source clip plays ...
  SourceMobSlotId = 0x1102,  // ... which of its slots ...
  StartTime = 0x1201,        // ... and from where
  TimecodeStart = 0x1501,
  TimecodeFps = 0x1502,
  TimecodeDrop = 0x1503,
  TransitionOperation = 0x1801,
  TransitionCutPoint = 0x1802,
  // effects
  Operation = 0x0b01,
  InputSegments = 0x0b02,
  Parameters = 0x0b03,
  ControlPointValue = 0x1a02,
  ControlPointTime = 0x1a03,
  ControlPointEditHint = 0x1a04,
  DefinitionId = 0x1b01,  // the key of dictionary definitions
  ParameterDefinition = 0x4c01,
  ParameterValue = 0x4d01,
  Interpolation = 0x4e01,
  PointList = 0x4e02,
  // content storage and audio
  Mobs = 0x1901,
  EssenceDataObjects = 0x1902,
  EssenceMobId = 0x2701,
  EssenceStream = 0x2702,
  // descriptors
  Locators = 0x2f01,
  SampleRate = 0x3001,
  FileLength = 0x3002,
  ContainerFormat = 0x3004,
  CodecDefinition = 0x3005,
  WaveSummary = 0x3801,
  LocatorUrl = 0x4001,
  // mobs
  MobId = 0x4401,
  MobName = 0x4402,
  MobSlots = 0x4403,
  LastModified = 0x4404,
  CreationTime = 0x4405,
  UserComments = 0x4406,
  UsageCode = 0x4408,
  EssenceDescription = 0x4701,
  // slots
  SlotId = 0x4801,
  SlotName = 0x4802,
  SlotSegment = 0x4803,
  PhysicalTrackNumber = 0x4804,
  EditRate = 0x4b01,
  Origin = 0x4b02,
  // comments
  TagName = 0x5001,
  TagValue = 0x5003,
};

// How a property is stored: the "stored form" number of the AAF format.
enum class Form : unsigned {
  Reference = 0x22,      // one object
  ReferenceList = 0x32,  // several objects in order
  ReferenceSet = 0x3A,   // several objects, found by a key
  Stream = 0x42,         // a stream of its own
  Data = 0x82,           // a value
  WeakReference = 0x02,  // the key of a definition in the dictionary
};

class Object;

struct Property {
  Pid pid;
  Form form;
  std::string name = "";               // for the names of folders and streams; values have none
  Bytes data = Bytes();                // the value
  std::vector<Object *> objects = {};  // what a reference points to
  std::vector<Bytes> keys = {};        // the key of each object of a set ...
  Pid keyPid = Pid::DefinitionId;      // ... and which of its properties it is
  uint64_t streamSize = 0;             // the size of a stream and what writes it
  CompoundFile::StreamWriter streamWriter = nullptr;
};

class Object {
 public:
  explicit Object(ClassId id);
  const Bytes &classId() const { return classId_; }

  // A value.
  Object &set(Pid pid, Bytes value);
  // A definition of the AAF dictionary, named by its reference (see weakRef).
  Object &setWeak(Pid pid, Bytes reference);
  // One object that belongs to this one.
  Object &setObject(Pid pid, const char *name, Object *o);
  // One more object in a list, or in a set under its key.
  void append(Pid pid, const char *name, Object *o);
  void insert(Pid pid, const char *name, Pid keyPid, const Bytes &key, Object *o);
  // A stream that is written when the file is written.
  void setStream(Pid pid, const char *name, uint64_t size, CompoundFile::StreamWriter writer);

  // Writes the object with everything that belongs to it into a folder of the compound file.
  void store(CompoundFile &file, int folder) const;

 private:
  Property &collection(Pid pid, Form form, const char *name);

  Bytes classId_;
  std::vector<Property> properties_;
};

// Makes the objects of one AAF and keeps them until it is written.
class ObjectPool {
 public:
  Object *make(ClassId id) {
    objects_.push_back(std::make_unique<Object>(id));
    return objects_.back().get();
  }

 private:
  std::vector<std::unique_ptr<Object>> objects_;
};

// ------------------------------------------------------------------ values

Bytes uint16(unsigned v);
Bytes uint32(uint32_t v);
Bytes int64(long long v);

// A UTF-16LE string with its two-byte terminator, as AAF stores names and text.
Bytes text(const std::string &s);

// An AAF Rational (numerator and denominator, both 32-bit): of a whole number, and of any number in millionths.
Bytes rational(long whole);
Bytes rationalOf(double v);

// "Indirect" values say of which type they are: byte order 'L', the type's id, the value.
Bytes indirectRational(double v);
Bytes indirectText(const std::string &s);

// The current time: year u16, month, day, hour, minute, second, 1/250 s.
Bytes timestampNow();

// A new, unique id for a mob.
Bytes newMobId();

// ------------------------------------------------------------------ the dictionary

// The definitions this writer uses. They are in the AAF's dictionary, which comes with the template.
enum class Definition {
  Sound,
  Timecode,
  Dissolve,  // the operation of a fade or crossfade
  Gain,      // the operations of level and pan ...
  Pan,
  Amplitude,  // ... and their parameters
  PanPosition,
  Linear,             // straight lines between control points
  EmbeddedContainer,  // the audio is inside the AAF
  ExternalContainer,  // the audio is in a file of its own next to the AAF (linked media)
  WaveCodec,
};

// The id of a definition.
const Bytes &definitionId(Definition d);

// A weak reference to a definition: the property names it by its id, the definition itself is in the dictionary.
Bytes weakRef(Definition d);

// The usage code that marks the composition as the session itself.
Bytes topLevelUsage();

}  // namespace aaf
}  // namespace aafugo
