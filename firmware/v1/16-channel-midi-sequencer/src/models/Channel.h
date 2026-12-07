#ifndef Channel_h
#define Channel_h

// Channel holds the state of one of the 16 sequencer channels.
// A part holds 16 channels. A song holds 16 parts.
//
// This file follows the UI class diagram of 2026-12-07. That diagram and
// docs/16-channel-sequencer.md, section Data Model, do not agree on four points.
// This file does not decide the four points. Read the four WARNING notes below.
// The human must settle them, because each one changes the save-file format.

#include <Arduino.h>
#include "Step.h"

// Machine is the abstract base class in src/machines/Machine.h. This file declares the
// name only, because Machine.h includes this file.
namespace Machines { class Machine; }


namespace Models {

// The docs give 128 steps for each channel. UI::STEPS is also 128.
static const uint8_t CHANNEL_STEPS = 128;
static const uint8_t CHANNEL_COUNT = 16;

// Machine type codes. Source: docs Data Model.
enum MachineType : uint8_t {
  MACHINE_SEQUENCER = 0,
  MACHINE_CHORD     = 1,
  MACHINE_DRONE     = 2,
  MACHINE_ARPEGGIO  = 3,
  MACHINE_DRUM      = 4,
};

struct Channel {
  // WARNING 1. The diagram gives a machine object. The docs give a machineType byte.
  // A pointer is 4 bytes and it needs 4-byte alignment, so it breaks the byte-exact
  // layout that the docs guard. A pointer is also a RAM address. You cannot write it to
  // the SD card and read it back. The docs need the byte for the save file.
  // This file follows the diagram. The machineType byte has no home here.
  Machines::Machine *Machine;

  Step Steps[CHANNEL_STEPS];

  // ✅ 1-indexed. The range is 1 to 128. LastStep is a COUNT, like the length of an array.
  // Therefore code that iterates the steps must subtract 1. Decided 2026-12-07.
  uint8_t LastStep;

  // One of 1, 2, 4, 8, 16, 32, 64. Source: docs Data Model.
  uint8_t Divider;

  // WARNING 2. The docs state that lastStep is the panel LENGTH control, and that both
  // names mean one field. The diagram gives LastStep and Length as two fields.
  // This file follows the diagram and keeps both. One of them has no use.
  uint8_t Length;

  uint8_t Volume;           // Channel level. The panel label is VOLUME
  uint8_t Scale;            // Scale index. A value of 0 is Chromatic

  // WARNING 3. The docs give an enabled byte. A disabled channel advances its step
  // counter and sends no MIDI. The diagram gives a Mute byte. The two names have the
  // opposite sense. This file follows the diagram, so Mute = On means no MIDI output.
  OnOff   Mute;

  // WARNING 4. The docs give one midiChannel byte. It defaults to the number of the
  // channel. The diagram gives a separate input channel and output channel.
  // This file follows the diagram. Range 1 to 16 for both.
  uint8_t MidiInChannel;
  uint8_t MidiOutChannel;
};

// ---- Size ---------------------------------------------------------------------------
// The docs fix a Channel at 2,055 saved bytes: 128 x 16 step bytes, and 7 channel bytes.
// The diagram gives 8 channel bytes, not 7. It drops machineType. It adds Length. It also
// makes two MIDI channel fields from one. Therefore a Channel is now 2,056 saved bytes.
// If the machineType byte comes back, a Channel becomes 2,057 saved bytes.
//
// WARNING: the machine pointer adds 4 bytes, and it sets the alignment of the struct to
// 4 bytes. Therefore sizeof(Channel) is larger than the count of saved bytes.
// These numbers change the save-file format and the RAM budget:
//   Channel  2,056 saved bytes   (the docs say 2,055)
//   Part     16 x 2,056 = 32,896 bytes   (the docs say 32,880)
//   Song     16 x 32,896 = 526,336 bytes   (the docs say 526,080)
static const uint16_t CHANNEL_SAVED_BYTES = (uint16_t)(CHANNEL_STEPS * sizeof(Step)) + 8;

static_assert(CHANNEL_SAVED_BYTES == 2056,
              "A Channel must have 2056 saved bytes. See docs/16-channel-sequencer.md");
static_assert(sizeof(Channel) == CHANNEL_SAVED_BYTES + 4,
              "sizeof(Channel) must be the saved bytes plus the 4-byte machine pointer");

}  // models namespace

#endif
