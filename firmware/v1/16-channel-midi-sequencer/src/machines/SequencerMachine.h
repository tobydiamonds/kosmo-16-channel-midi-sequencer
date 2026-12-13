#ifndef SequencerMachine_h
#define SequencerMachine_h

// SequencerMachine is the default machine of a channel.
// The grid is one line of 128 steps, 8 rows of 16. Every step is visible. There are no
// pages. The machine colour is yellow. It uses four track fields: divider, lastStep,
// volume and midiChannel.

#include "Machine.h"
#include "../UI.h"

namespace Machines {

// An active step gets NOTE 1 = A3, which is MIDI note 57.
static const uint8_t STEP_DEFAULT_NOTE_1 = 57;

class SequencerMachine : public Machine {
public:
  // The machine colour. The MAX7219 cannot make orange.
  static const uint8_t MACHINE_COLOUR = COL_YELLOW;

  uint8_t Colour() const override { return MACHINE_COLOUR; }

  // The step grid colours.
  //   A step inside the loop, and not active, is WHITE.
  //   An active step is YELLOW.
  //   A step after LastStep is not lit, so the lit part shows the loop length.
  //   The playhead is RED. It paints over the colour of the step that it is on.
  static const uint8_t COL_STEP_INACTIVE = COL_WHITE;
  static const uint8_t COL_STEP_ACTIVE   = COL_YELLOW;

  // The playhead colour. An LED gives seven colours, and brightness follows the count of
  // lit dies: white is three, yellow is two, red is one.
  // RED is two dies away from the white of an unused step, so the two separate well.
  // YELLOW is only one die away from white, which is why it is hard to find.
  // WARNING: the MAX7219 intensity register covers one whole fin of 16 steps, so there is
  // no way to dim one LED on its own. The colour is the only control.
  static const uint8_t COL_STEP_PLAYHEAD = COL_RED;

  // The clock gives 24 pulses for each quarter note. A divider of 1 is a 16th note,
  // which is 6 pulses. Pulses for each step are 6 x Divider.
  static const uint8_t PULSES_PER_SIXTEENTH = 6;

  // The gate length of a step that holds no LENGTH value. The unit is tenths of one step
  // interval, so 5 is half of a step.
  // ⚠️ No document gives this default.
  static const uint8_t DEFAULT_LENGTH_TENTHS = 5;

  // The maximum count of notes that sound at one time on one channel. A step holds four
  // notes. A gate longer than one step lets the next step add more.
  static const uint8_t MAX_SOUNDING = 8;

  void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) override {
    _channel = &channel;
    _midi    = &midi;
    _ui      = &ui;

    Type = Models::MACHINE_SEQUENCER;
    Mode = MachineMode::Play;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) _sounding[i].active = false;
    _stepIndex   = 0;
    _pulseInStep = 0;
    _playStep    = -1;
    Repaint();
  }

  // ---- the clock -------------------------------------------------------------------------

  // Pulse() takes one clock pulse. It fires a step on the first pulse of that step, and it
  // moves to the next step after 6 x Divider pulses.
  void Pulse() override {
    if (_channel == nullptr) return;

    const uint16_t pulsesPerStep = PulsesPerStep();

    if (_pulseInStep == 0) FireStep();

    _pulseInStep++;
    if (_pulseInStep >= pulsesPerStep) {
      _pulseInStep = 0;
      const uint8_t last = LastStepCount();
      _stepIndex = (uint8_t)((_stepIndex + 1) % last);
    }
  }

  // Tick() sends each note-off that is now due. The gate length is a fraction of a step
  // interval, so this test is on time and not on a count of pulses.
  void Tick(uint32_t nowMicros) override {
    if (_midi == nullptr) return;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (!_sounding[i].active) continue;
      if ((int32_t)(nowMicros - _sounding[i].offAtMicros) < 0) continue;
      _midi->SendNoteOff(_sounding[i].channel, _sounding[i].note);
      _sounding[i].active = false;
    }
  }

  // Reset() returns the track to step 1 and it stops the playhead.
  void Reset() override {
    FlushNotes();
    _stepIndex   = 0;
    _pulseInStep = 0;
    _playStep    = -1;
    Repaint();
  }

  // FlushNotes() sends a note-off for every sounding note. The step counter does not move.
  void FlushNotes() override {
    if (_midi == nullptr) return;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (!_sounding[i].active) continue;
      _midi->SendNoteOff(_sounding[i].channel, _sounding[i].note);
      _sounding[i].active = false;
    }
  }

  int16_t PlayingStep() const override { return _playStep; }

  // ---- the grid --------------------------------------------------------------------------

  // Run() paints the step rows. UI calls it each pass, and only on the machine of the
  // selected channel. It writes only the LEDs that change, because each write sends up to
  // three frames down the chain.
  void Run(unsigned long now) override {
    (void)now;
    if (_channel == nullptr || _ui == nullptr) return;

    const uint8_t last = LastStepCount();

    for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
      uint8_t colour = COL_OFF;
      if (s < last) {
        colour = _channel->Steps[s].State ? COL_STEP_ACTIVE : COL_STEP_INACTIVE;
        if ((int16_t)s == _playStep) colour = COL_STEP_PLAYHEAD;
      }
      if (!_repaintAll && colour == _painted[s]) continue;
      _painted[s] = colour;
      _ui->SetStepLed(s, colour);
    }
    _repaintAll = false;
  }

  // The operator released a step button. stepIndex is 0 to 127.
  // pressed holds the other buttons that the operator still holds.
  void OnStepButtonPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;
    if (Mode != MachineMode::Edit) return;

    // Set a step. An active step gets NOTE 1. The press also selects the step for the
    // encoders.
    if (!pressed.any()) {
      Models::Step &step = _channel->Steps[stepIndex];
      const bool wasOn = step.State;
      step.State = !wasOn;
      if (!wasOn) step.Note1 = STEP_DEFAULT_NOTE_1;
      _selectedStepIndex = (int8_t)stepIndex;
      return;
    }

    const PressedButton *otherButtonPressed = pressed.single();
    if (otherButtonPressed == nullptr) return;

    // Set the loop length. The operator holds the green button and presses a step.
    // LastStep is a count, so this line writes stepIndex + 1.
    if (otherButtonPressed->type == ButtonType::ChannelEditButton) {
      _channel->LastStep = (uint8_t)(stepIndex + 1);
      if (_stepIndex >= _channel->LastStep) _stepIndex = 0;
      Repaint();
      return;
    }

    // Copy a step. The operator holds the source step and presses the target step.
    // One assignment copies all 16 bytes, because a Step is a plain struct.
    if (otherButtonPressed->type == ButtonType::StepButton) {
      if (otherButtonPressed->index < Models::CHANNEL_STEPS) {
        _channel->Steps[stepIndex] = _channel->Steps[otherButtonPressed->index];
      }
      return;
    }
  }


  // The operator holds this step button and strikes a key on the MIDI IN port.
  // The step takes the note and the velocity, and the step becomes active.
  // A step holds four notes. A fifth note drops the first one and the list shifts down,
  // so the newest note is always last.
  // ⚠️ The docs also give LENGTH to this gesture. This function does not capture it,
  // because a length needs the time that the key stays down. ❓ Not implemented.
  // ⚠️ firstOfHold has no effect on this machine. A note always merges with the notes that
  // the step already holds, which is the rule the documents give for this machine.
  bool OnNoteEntry(uint8_t stepIndex, uint8_t note, uint8_t velocity,
                   bool firstOfHold) override {
    (void)firstOfHold;
    if (_channel == nullptr || stepIndex >= Models::CHANNEL_STEPS) return false;
    if (note > 127) return false;

    Models::Step &step = _channel->Steps[stepIndex];
    const uint8_t none = Models::STEP_VALUE_NONE;

    if      (step.Note1 == none) step.Note1 = note;
    else if (step.Note2 == none) step.Note2 = note;
    else if (step.Note3 == none) step.Note3 = note;
    else if (step.Note4 == none) step.Note4 = note;
    else {
      step.Note1 = step.Note2;
      step.Note2 = step.Note3;
      step.Note3 = step.Note4;
      step.Note4 = note;
    }

    if (velocity > 0) step.Volume = velocity;
    step.State         = true;
    _selectedStepIndex = (int8_t)stepIndex;
    return true;
  }
  // The step that the encoders edit. A value of -1 means that no step is selected.
  int8_t SelectedStepIndex() const { return _selectedStepIndex; }

private:
  // One note that sounds now, and the time that its note-off falls due.
  struct SoundingNote {
    uint32_t offAtMicros;
    uint8_t  note;
    uint8_t  channel;
    bool     active;
  };

  // LastStep is a count, 1 to 128. This function keeps it inside that range.
  uint8_t LastStepCount() const {
    const uint8_t last = _channel->LastStep;
    if (last == 0) return 1;
    if (last > Models::CHANNEL_STEPS) return Models::CHANNEL_STEPS;
    return last;
  }

  uint16_t PulsesPerStep() const {
    const uint8_t divider = (_channel->Divider == 0) ? 1 : _channel->Divider;
    return (uint16_t)PULSES_PER_SIXTEENTH * divider;
  }

  // FireStep() plays the step that the playhead is on.
  // The message order is program change, then the CC messages, then the note-on messages.
  // A disabled channel advances its playhead and sends no MIDI.
  void FireStep() {
    _playStep = (int16_t)_stepIndex;
    if (_midi == nullptr || _channel->Mute) return;

    Models::Step &step = _channel->Steps[_stepIndex];
    const uint8_t outChannel = _channel->MidiOutChannel;

    if (step.Program != Models::STEP_VALUE_NONE) {
      _midi->SendPC(outChannel, step.Program);
    }

    if (step.CC1Parameter != Models::STEP_VALUE_NONE) {
      _midi->SendCC(outChannel, step.CC1Parameter, CcValue(step.CC1Value));
    }
    if (step.CC2Parameter != Models::STEP_VALUE_NONE) {
      _midi->SendCC(outChannel, step.CC2Parameter, CcValue(step.CC2Value));
    }
    if (step.CC3Parameter != Models::STEP_VALUE_NONE) {
      _midi->SendCC(outChannel, step.CC3Parameter, CcValue(step.CC3Value));
    }

    if (!step.State) return;

    // A gate that runs over this step swallows the note-ons of this step. The program
    // change and the CC messages above are still sent.
    if (AnyNoteSounding()) return;

    const uint8_t velocity = (step.Volume != Models::STEP_VALUE_NONE) ? step.Volume
                                                                      : _channel->Volume;
    const uint32_t gate = GateMicros(step);

    StartNote(step.Note1, outChannel, velocity, gate);
    StartNote(step.Note2, outChannel, velocity, gate);
    StartNote(step.Note3, outChannel, velocity, gate);
    StartNote(step.Note4, outChannel, velocity, gate);
  }

  static uint8_t CcValue(uint8_t value) {
    return (value == Models::STEP_VALUE_NONE) ? 0 : value;
  }

  bool AnyNoteSounding() const {
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) if (_sounding[i].active) return true;
    return false;
  }

  // The gate time of one step. LENGTH is in tenths of one step interval, so a value of 10
  // is one whole step and a value of 5 is half of a step.
  uint32_t GateMicros(const Models::Step &step) const {
    const uint8_t tenths = (step.Length == Models::STEP_VALUE_NONE) ? DEFAULT_LENGTH_TENTHS
                                                                   : step.Length;
    const uint32_t stepMicros = (uint32_t)PulsesPerStep() * _ui->PulseIntervalMicros();
    uint32_t gate = (stepMicros / 10) * tenths;
    if (gate == 0) gate = 1000;        // Never send a note-on with no gate at all
    return gate;
  }

  // Sends one note-on and books its note-off.
  void StartNote(uint8_t note, uint8_t channel, uint8_t velocity, uint32_t gateMicros) {
    if (note == Models::STEP_VALUE_NONE || note > 127) return;

    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (_sounding[i].active) continue;
      _sounding[i].note        = note;
      _sounding[i].channel     = channel;
      _sounding[i].offAtMicros = micros() + gateMicros;
      _sounding[i].active      = true;
      _midi->SendNoteOn(channel, note, velocity);
      MarkNoteOn();
      return;
    }
    // Every slot is busy. The note is dropped, because a note-on with no booked note-off
    // becomes a hanging note.
  }

  int8_t   _selectedStepIndex = -1;
  uint8_t  _stepIndex   = 0;        // The step that the playhead is on, 0 to 127
  uint16_t _pulseInStep = 0;        // Pulses taken inside the current step
  int16_t  _playStep    = -1;       // The painted playhead. -1 means stopped

  SoundingNote _sounding[MAX_SOUNDING] = {};
  uint8_t      _painted[Models::CHANNEL_STEPS] = {};   // The colour each step LED shows
};

}  // machines namespace

#endif
