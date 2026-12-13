#ifndef Machine_h
#define Machine_h

// Machine is the abstract base of every machine. Each channel has one machine.
// A machine owns the grid geometry, the meaning of each encoder and the display format.
//
// UI handles every button. UI sends the step buttons to the machine of the selected
// channel. A machine receives no other button.
//
// This file does not include UI.h, because UI.h includes this file. A machine holds a
// pointer to the UI and calls it from a file that includes UI.h.

#include <Arduino.h>
#include "../PanelTypes.h"
#include "../MidiController.h"
#include "../models/Channel.h"

class UI;

namespace Machines {

// Mode is per channel. The operator holds the yellow channel select button to change it.
//   Play — normal playback. The grid shows the sequence of the channel.
//   Edit — programming and recording. The channel select LED blinks against red.
// UI owns this value. A machine reads it and renders by it.
enum class MachineMode : uint8_t {
  Play = 0,
  Edit = 1,
};

class Machine {
public:
  // One of the Models::MachineType codes.
  uint8_t Type = Models::MACHINE_SEQUENCER;

  MachineMode Mode = MachineMode::Play;

  virtual ~Machine() {}

  // Create() prepares a machine for one channel. The caller keeps the owner of each
  // object. Create() stores a reference to each one. A machine holds a 4-byte pointer to
  // its channel. A copy of a channel would be 2,056 bytes.
  virtual void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) = 0;

  // Pulse() advances the track by one clock pulse. The clock gives 24 pulses for each
  // quarter note. A track advances one step every 6 x Divider pulses.
  // Pulse() sends the MIDI messages of a step and it moves the playhead.
  // Every machine pulses, and not only the machine of the selected channel.
  virtual void Pulse() = 0;

  // Tick() services the note scheduler. UI calls it on EVERY machine each pass, because a
  // note-off falls due whether or not the channel is selected.
  // nowMicros is the value of micros().
  virtual void Tick(uint32_t nowMicros) { (void)nowMicros; }

  // Reset() returns the track to step 1 and it sends a note-off for every sounding note.
  // The RESET jack and a transport stop both need this.
  virtual void Reset() {}

  // FlushNotes() sends a note-off for every sounding note and it keeps the step counter.
  // UI calls it when the operator disables the output of a channel.
  virtual void FlushNotes() {}

  // Run() paints the step rows. UI calls Run() only on the machine of the selected
  // channel, because only that channel owns the grid and the encoders.
  // now is the value of millis().
  virtual void Run(unsigned long now) = 0;

  // The colour of this machine, for the channel select LED. UI composes it with the mode
  // and the selection. The five colours are sequencer yellow, chord cyan, drone green,
  // arpeggio magenta and drum blue.
  virtual uint8_t Colour() const = 0;

  // The step that the playhead is on, 0 to 127. A value of -1 means that the track is
  // stopped. UI does not use this value. The serial log prints it.
  virtual int16_t PlayingStep() const { return -1; }

  // ---- the note-on flash -----------------------------------------------------------------
  // UI flashes the channel select LED of a channel that sends notes while the operator
  // looks at another channel. The machine records each note-on and UI composes the LED.

  // Returns true while the flash of the last note-on is still inside its window.
  bool NoteFlashActive(uint32_t nowMicros, uint32_t windowMicros) const {
    if (!_hasNoteOn) return false;
    return (uint32_t)(nowMicros - _lastNoteOnMicros) < windowMicros;
  }

  // The time of the last note-on, from micros(). It has no meaning until the machine sends
  // one note-on.
  uint32_t LastNoteOnMicros() const { return _lastNoteOnMicros; }

  // The operator released a step button. stepIndex is 0 to 127.
  // pressed holds the other buttons that the operator still holds.
  virtual void OnStepButtonPressed(uint8_t stepIndex, const PressedButtons &pressed) {
    (void)stepIndex; (void)pressed;
  }

  // The operator held a step button past the long-press time. That button then gives no
  // release event.
  virtual void OnStepButtonLongPressed(uint8_t stepIndex, const PressedButtons &pressed) {
    (void)stepIndex; (void)pressed;
  }

  // The operator holds a step button and strikes a key on the MIDI IN port.
  // UI finds the held step and it calls this function for each note-on.
  // A step holds up to four notes. A fifth note replaces the first.
  //
  // firstOfHold is true for the FIRST note of one hold of that button, and false for every
  // later note of the same hold. UI reads it from its own used-button bitmap. A machine
  // that replaces the notes of a gesture needs it, because a machine sees no press event.
  //
  // RETURNS true when the machine wrote the note. UI then marks the held step button as
  // used, so its release gives no event.
  // RETURNS false when the machine refused the note. The button then keeps its plain
  // release behaviour. A machine that refuses prints the reason when the raw MIDI monitor
  // is on.
  virtual bool OnNoteEntry(uint8_t stepIndex, uint8_t note, uint8_t velocity,
                           bool firstOfHold) {
    (void)stepIndex; (void)note; (void)velocity; (void)firstOfHold;
    return false;
  }

  // Repaint() asks a machine to paint every step LED on its next Run(), and not only the
  // LEDs that changed. UI calls it when the selection moves to this machine.
  void Repaint() { _repaintAll = true; }

  // The channel of this machine. UI reads the mute state through this pointer.
  // The value is nullptr until Create() runs.
  Models::Channel *ChannelData() const { return _channel; }

protected:
  // A machine calls this function each time it sends a note-on.
  void MarkNoteOn() {
    _lastNoteOnMicros = micros();
    _hasNoteOn        = true;
  }

  Models::Channel      *_channel = nullptr;
  Midi::MidiController *_midi    = nullptr;
  UI                   *_ui      = nullptr;
  bool                  _repaintAll       = true;
  uint32_t              _lastNoteOnMicros = 0;
  bool                  _hasNoteOn        = false;
};

}  // machines namespace

#endif
