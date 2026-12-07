#ifndef Step_h
#define Step_h

// Step holds the state of one step of one channel.
// A machine reads these 16 bytes. The same 16 bytes mean different things on a drum
// channel and on a sequencer channel.
//
// WARNING: Step must stay 16 bytes. Every field is a uint8_t, so the compiler adds no
// padding. If one field becomes a uint16_t, the compiler adds padding. The RAM budget and
// the save-file format then both change. The static_assert at the end of this file is the
// guard. Source: docs/16-channel-sequencer.md, section Data Model.

#include <Arduino.h>

namespace Models {

// Use this type for a field that the UI diagram shows as ON/OFF.
enum class OnOff : uint8_t { Off = 0, On = 1 };

// A value of NONE means that the field is empty. Source: docs Data Model.
static const uint8_t STEP_VALUE_NONE = 0xFF;

// Envelope codes. Source: docs Data Model.
enum StepEnvelope : uint8_t {
  ENV_GAT = 0,   // Gat
  ENV_SAV = 1,   // SaV
  ENV_RA2 = 2,   // Ra2
  ENV_RA3 = 3,   // Ra3
  ENV_RA4 = 4,   // Ra4
};

struct Step {
  // The docs call this field flags. The UI diagram calls it State.
  // The docs reserve the other bits of the byte. This module does not use them.
  OnOff   State;

  uint8_t Note1;            // MIDI note, 0 to 127. STEP_VALUE_NONE is empty
  uint8_t Note2;
  uint8_t Note3;
  uint8_t Note4;

  // Tenths of one step interval. A value of 1 is 0.1. A value of 255 is 25.5.
  // WARNING: this field is not a count of steps. Source: docs, section Length.
  uint8_t Length;

  // The docs call this field velocity. The panel label is VOLUME. Range 0 to 127.
  uint8_t Volume;

  uint8_t CC1Parameter;     // CC number, 0 to 127. STEP_VALUE_NONE is empty
  uint8_t CC1Value;         // CC value, 0 to 127
  uint8_t CC2Parameter;
  uint8_t CC2Value;
  uint8_t CC3Parameter;
  uint8_t CC3Value;

  uint8_t Envelope;         // One of the StepEnvelope codes
  uint8_t Program;          // Program number, 0 to 127. STEP_VALUE_NONE is empty
  uint8_t Trigger;          // Trigger condition code. Source: docs, section Trigger
};

// The docs fix this size at 16 bytes. Do not change it.
static_assert(sizeof(Step) == 16, "Step must be 16 bytes. See docs/16-channel-sequencer.md");

}  // models namespace

#endif
