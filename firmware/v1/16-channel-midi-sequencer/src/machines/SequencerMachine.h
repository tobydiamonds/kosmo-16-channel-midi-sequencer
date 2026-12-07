#ifndef SequencerMachine_h
#define SequencerMachine_h

// SequencerMachine is the default machine of a channel.
// The grid is one line of 128 steps, 8 rows of 16. Every step is visible. There are no
// pages. The machine colour is yellow. It uses four track fields: divider, lastStep,
// volume and midiChannel.
// Source: docs/16-channel-sequencer-machines.md, section Sequencer machine.

#include "Machine.h"

namespace Machines {

// An active step gets NOTE 1 = A3.
// A3 is MIDI note 57 when middle C is note 60. A3 is note 69 under the Yamaha convention,
// where C3 is note 60. Both numbers are inside the MIDI range of 0 to 127.
// ✅ DECIDED 2026-12-07 by the human: use the normal MIDI note range. This file uses 57.
// Source: docs/16-channel-sequencer-user-manual.md, section Change notes via step settings.
static const uint8_t STEP_DEFAULT_NOTE_1 = 57;

class SequencerMachine : public Machine {
public:
  // The machine colour. The user manual sets the sequencer to YELLOW. The MAX7219 cannot
  // make the orange that an earlier revision asked for.
  // Source: docs/16-channel-sequencer.md, section Modes.
  static const uint8_t MACHINE_COLOUR = COL_YELLOW;

  uint8_t Colour() const override { return MACHINE_COLOUR; }

  // The step grid colours, from the user manual, Your first sequence, steps 4 and 5.
  //   A step inside the length, and not active, is WHITE.
  //   An active step is YELLOW.
  //   A step after LastStep is not lit, so the lit part shows the loop length.
  static const uint8_t COL_STEP_INACTIVE = COL_WHITE;
  static const uint8_t COL_STEP_ACTIVE   = COL_YELLOW;

  void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) override {
    _channel = &channel;
    _midi    = &midi;
    _ui      = &ui;

    Type = Models::MACHINE_SEQUENCER;
    Mode = MachineMode::Play;
    Repaint();
  }

  // Pulse() advances the track and sends the MIDI messages.
  // ⚠️ This function is empty. The clock is not implemented, so nothing calls it.
  // Five items are owed:
  //   1. Divide the 24 pulses per quarter note by the channel divider.
  //   2. Advance the step counter and return it to step 1 after LastStep.
  //   3. Send the messages of the step in this order: program change, then the CC
  //      messages, then the note-on messages.
  //   4. Send each note-off after the step LENGTH. LENGTH is in tenths of a step interval.
  //   5. Light the playhead LED and the channel select LED.
  // Source: docs/16-channel-sequencer.md, sections Clock and Step Advancement, MIDI Ports
  // and Routing, and Length.
  void Pulse() override {
  }

  // Run() paints the step rows of the focused channel. The shell calls it each pass, and
  // only on the focused machine. It writes only the LEDs that change, because each write
  // sends up to three frames down the chain.
  void Run(unsigned long now) override {
    (void)now;
    if (_channel == nullptr || _ui == nullptr) return;

    const uint8_t last = _channel->LastStep;

    for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
      uint8_t colour = COL_OFF;
      if (s < last) {
        colour = (_channel->Steps[s].State == Models::OnOff::On) ? COL_STEP_ACTIVE
                                                                 : COL_STEP_INACTIVE;
      }
      if (!_repaintAll && colour == _painted[s]) continue;
      _painted[s] = colour;
      _ui->SetStepLed(s, colour);
    }
    _repaintAll = false;
  }

  // The operator released a step button.
  // channelIndex is the focused channel. stepIndex is 0 to 127.
  // pressed holds the other buttons that the operator still holds.
  void OnStepButtonPressed(int8_t channelIndex, uint8_t stepIndex,
                           const PressedButtons &pressed) override {
    (void)channelIndex;
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;

    // Set a step.
    if (Mode == MachineMode::Edit && !pressed.any()) {
      Models::Step &step = _channel->Steps[stepIndex];
      const bool wasOn = (step.State == Models::OnOff::On);
      step.State = wasOn ? Models::OnOff::Off : Models::OnOff::On;

      // The manual states two more results of this press. The UI diagram gives neither.
      // An active step gets NOTE 1 = A3. The press also selects the step for the
      // encoders. Source: docs/16-channel-sequencer.md, section Step Grid.
      if (!wasOn) step.Note1 = STEP_DEFAULT_NOTE_1;
      _selectedStepIndex = (int8_t)stepIndex;
      return;
    }

    const PressedButton *otherButtonPressed = pressed.single();
    if (otherButtonPressed == nullptr) return;

    // Set the sequencer length.
    // ✅ DECIDED 2026-12-07 by the human, on two points.
    //   1. LastStep is 1-indexed and its maximum value is 128. It is a count, like the
    //      length of an array, so code that iterates the steps must subtract 1.
    //      Therefore this line writes stepIndex + 1.
    //   2. This gesture belongs to the MACHINE, not to the shell, because its result is
    //      different for each machine type. A drone machine has no last step, so green
    //      plus a step does nothing there.
    //      ⚠️ This supersedes the precedence table of the machines doc, which gives the
    //      gesture to the shell and states that the machine never sees it.
    // Source: docs/16-channel-sequencer-machines.md, section Step gestures.
    if (Mode == MachineMode::Edit &&
        otherButtonPressed->type == ButtonType::ChannelEditButton) {
      _channel->LastStep = (uint8_t)(stepIndex + 1);
      Repaint();
      return;
    }

    // Copy a step. The operator holds the source step and presses the target step.
    // One assignment copies all 16 bytes, because a Step is a plain struct. The UI
    // diagram lists each field, and the result is the same.
    // Source: docs/16-channel-sequencer-user-manual.md, section Copy a step.
    if (Mode == MachineMode::Edit &&
        otherButtonPressed->type == ButtonType::StepButton) {
      if (otherButtonPressed->index < Models::CHANNEL_STEPS) {
        _channel->Steps[stepIndex] = _channel->Steps[otherButtonPressed->index];
      }
      return;
    }
  }

  // The step that the encoders edit. A value of -1 means that no step is selected.
  // This field is run-time state. The manual needs it: a step press "selects it for
  // editing". No document names the field.
  int8_t SelectedStepIndex() const { return _selectedStepIndex; }

private:
  int8_t  _selectedStepIndex = -1;
  uint8_t _painted[Models::CHANNEL_STEPS] = {};   // The colour that each step LED shows
};

}  // machines namespace

#endif
