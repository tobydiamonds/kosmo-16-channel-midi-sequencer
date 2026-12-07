#ifndef Machine_h
#define Machine_h

// Machine is the abstract base of every machine. Each channel has one machine.
// A machine owns the grid geometry, the meaning of each encoder and the display format.
// Source: docs/16-channel-sequencer.md, section Modes, and
// docs/16-channel-sequencer-machines.md.
//
// A machine inherits UiListener. The SHELL is the one listener of the UI, and the shell
// calls these handlers on the machine of the focused channel. See src/Shell.h.

#include <Arduino.h>
#include "../UI.h"
#include "../MidiController.h"
#include "../models/Channel.h"

namespace Machines {

// Mode is per channel. The operator selects it with the yellow channel select button.
// The main doc gives two modes.
//   Play — normal playback. The grid shows the sequence of the selected channel.
//   Edit — programming and recording. The channel select LED blinks against red.
// ⚠️ The SHELL owns the mode. A machine reads it and renders by it.
// WARNING: the sequencer machine example writes "step-edit". This file reads that as Edit.
// Source: docs/16-channel-sequencer.md, section Modes.
enum class MachineMode : uint8_t {
  Play = 0,
  Edit = 1,
};

class Machine : public UiListener {
public:
  // One of the Models::MachineType codes.
  uint8_t Type = Models::MACHINE_SEQUENCER;

  MachineMode Mode = MachineMode::Play;

  virtual ~Machine() {}

  // Create() prepares a machine for one channel. The caller keeps the owner of each
  // object. Create() stores a reference to each one.
  //
  // ✅ DECIDED 2026-12-07 by the human. The "read only" note on the diagram was about
  // memory, and a reference already gives that saving. A machine keeps a 4-byte pointer.
  // A copy of a channel would be 2,060 bytes, and 16 copies would be about 33 KB.
  // The const keyword costs no RAM, so it is not part of that saving. The sequencer
  // gestures write to the channel. Therefore this reference is not const.
  virtual void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) = 0;

  // Pulse() advances the track. The clock gives 24 pulses for each quarter note.
  // Pulse() sends the MIDI messages and it updates the LED state.
  // ⚠️ The clock is NOT implemented. Nothing calls Pulse() today.
  // When the clock arrives, the shell must call Pulse() on EVERY machine, because a
  // machine must advance and send MIDI even when it is not the focused machine.
  virtual void Pulse() = 0;

  // Run() reads the input and paints the step rows. The shell calls Run() only on the
  // FOCUSED machine, because only the focused channel owns the grid and the encoders.
  // now is the value of millis().
  virtual void Run(unsigned long now) = 0;

  // The colour of this machine, for the channel select LED. The shell composes it with
  // the mode and the selection. The five colours are sequencer yellow, chord cyan, drone
  // green, arpeggio magenta and drum blue.
  // ⚠️ This method is not on the Machine diagram. The machines doc output table states
  // that the machine supplies the colour, so it belongs here and not in a shell table.
  // Source: docs/16-channel-sequencer.md, section Modes.
  virtual uint8_t Colour() const = 0;


  // Repaint() asks a machine to paint every step LED on its next Run(), and not only the
  // LEDs that changed. The shell calls it when the focus moves to this machine.
  // ⚠️ This method is not on the Machine diagram. A machine cannot see the focus, so it
  // cannot know that its LEDs now belong to another channel.
  void Repaint() { _repaintAll = true; }

protected:
  Models::Channel      *_channel = nullptr;
  Midi::MidiController *_midi    = nullptr;
  UI                   *_ui      = nullptr;
  bool                  _repaintAll = true;
};

}  // machines namespace

#endif
