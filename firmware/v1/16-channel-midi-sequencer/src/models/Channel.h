#ifndef Channel_h
#define Channel_h

// Channel holds the state of one of the 16 sequencer channels.
// A part holds 16 channels. A song holds 16 parts.
// This struct is data only. ChannelHelper (src/ChannelHelper.h) sets the default values.

#include <Arduino.h>
#include "Step.h"

namespace Models {

static const uint8_t CHANNEL_STEPS = 128;
static const uint8_t CHANNEL_COUNT = 16;

// Machine type codes.
enum MachineType : uint8_t {
  MACHINE_SEQUENCER = 0,
  MACHINE_CHORD     = 1,
  MACHINE_DRONE     = 2,
  MACHINE_ARPEGGIO  = 3,
  MACHINE_DRUM      = 4,
};

struct Channel {
  Step Steps[CHANNEL_STEPS];

  // The count of steps in the loop. The range is 1 to 128. LastStep is a COUNT, like the
  // length of an array, so code that iterates the steps must subtract 1.
  uint8_t LastStep;

  uint8_t Divider;          // One of 1, 2, 4, 8, 16, 32, 64
  uint8_t Length;
  uint8_t Volume;           // Channel level. The panel label is VOLUME
  uint8_t Scale;            // Scale index. A value of 0 is Chromatic

  bool    Mute;             // true sends no MIDI output

  uint8_t MidiInChannel;    // 1 to 16
  uint8_t MidiOutChannel;   // 1 to 16
};

// A Channel holds 128 x 16 step bytes and 8 channel bytes. These numbers set the
// save-file format and the RAM budget:
//   Channel  2,056 bytes
//   Part     16 x 2,056 = 32,896 bytes
//   Song     16 x 32,896 = 526,336 bytes
static const uint16_t CHANNEL_SAVED_BYTES = (uint16_t)(CHANNEL_STEPS * sizeof(Step)) + 8;

static_assert(CHANNEL_SAVED_BYTES == 2056,
              "A Channel must have 2056 saved bytes. See docs/16-channel-sequencer.md");
static_assert(sizeof(Channel) == CHANNEL_SAVED_BYTES,
              "sizeof(Channel) must equal the count of saved bytes");

}  // models namespace

#endif
