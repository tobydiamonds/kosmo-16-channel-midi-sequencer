#ifndef Shell_h
#define Shell_h

// Shell is the single UiListener. It owns the 16 channels, the focus, the mode, the enable
// state, the channel select LED and the channel state LED. It sends the step events to the
// machine of the focused channel. Source: docs/16-channel-sequencer-machines.md.
// Status: this module compiles. No person has tested it on hardware.
//
// WARNING: no user diagram specifies a Shell. This class holds only the duties that the
// machines doc gives to a shell. The clock is not in this module. See Pulse() below.

#include <Arduino.h>
#include "UI.h"
#include "MidiController.h"
#include "models/Channel.h"
#include "machines/Machine.h"

class Shell {
public:
  // The blink period of the channel select LED in programming mode.
  // ❓ No document gives a rate. 250 ms is a placeholder. The human must decide the value.
  static const uint16_t BLINK_MS = 250;

  // Stores the UI and the MIDI controller. Sets every channel to its default values.
  void Begin(UI &ui, Midi::MidiController &midi) {
    _ui   = &ui;
    _midi = &midi;
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
      ResetChannel(i);
      _machines[i]      = nullptr;
      _selectPainted[i] = 0xFF;   // 0xFF forces the first paint
      _statePainted[i]  = 0xFF;
      _editUsed[i]      = false;
    }
    ui.SetListener(this_as_listener());
  }

  // Gives one machine to one channel. The caller owns the machine object.
  void AttachMachine(uint8_t channelIndex, Machines::Machine &machine) {
    if (channelIndex >= Models::CHANNEL_COUNT) return;
    _machines[channelIndex] = &machine;
    _channels[channelIndex].Machine = &machine;
    machine.Create(_channels[channelIndex], *_midi, *_ui);
  }

  // Paints the two control rows. Then runs the machine of the focused channel.
  // now is the value of millis().
  void Run(unsigned long now) {
    if (_ui == nullptr) return;
    const int8_t focus = _ui->SelectedChannelIndex();

    if (focus != _lastFocus) {
      if (focus < 0) {
        for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) _ui->SetStepLed(s, COL_OFF);
      } else if (_machines[focus] != nullptr) {
        // The new machine paints all 128 step LEDs. A clear is not necessary.
        _machines[focus]->Repaint();
      }
      _lastFocus = focus;
    }

    PaintSelectLeds(focus, now);
    // A used flag lives only while the green button is down. UI reports a release only for
    // the edit button of the selected channel, so a flag on another channel must expire
    // here. The handler runs in ui.Update(), which the loop calls before Run().
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
      if (!_editUsed[i]) continue;
      if (!_ui->IsDown(UI::indexOf(UI::ROW_CHANNEL_EDIT, i))) _editUsed[i] = false;
    }

    PaintStateLeds();

    if (focus >= 0 && _machines[focus] != nullptr) _machines[focus]->Run(now);
  }

  // The clock is NOT in this module. The shell must call Pulse() on EVERY machine when the
  // clock arrives, because a channel sends MIDI also when it is not the focused channel.
  // The human put the clock out of scope on 2026-12-07.

  Models::Channel   &ChannelAt(uint8_t i) { return _channels[i]; }
  Machines::Machine *MachineAt(uint8_t i) { return _machines[i]; }
  int8_t             FocusedChannel() const { return _lastFocus; }

  // Gives the UI events back to the shell. Use it after another module takes them.
  void TakeListener() {
    if (_ui != nullptr) _ui->SetListener(this_as_listener());
  }

  // Forgets what each LED shows. The next Run() paints every LED again.
  // Use it after another module writes to the LEDs.
  void RepaintAll() {
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
      _selectPainted[i] = 0xFF;
      _statePainted[i]  = 0xFF;
    }
    _lastFocus = -2;
  }

  // ---- the UiListener handlers ----------------------------------------------------------
  // Shell inherits UiListener through the private class below. The handlers are here.

  // A short press selects the channel only. UI sets the selection after this handler runs.
  void HandleSelectorPressed(uint8_t channelIndex, const PressedButtons &pressed) {
    (void)channelIndex;
    MarkEditUsed(pressed);
  }

  // A long press of the yellow button changes the mode of that channel. UI also makes the
  // channel the selected channel. Source: user manual, Your first sequence, steps 2 and 6.
  void HandleSelectorLongPressed(uint8_t channelIndex, const PressedButtons &pressed) {
    MarkEditUsed(pressed);
    if (channelIndex >= Models::CHANNEL_COUNT) return;
    Machines::Machine *m = _machines[channelIndex];
    if (m == nullptr) return;
    m->Mode = (m->Mode == Machines::MachineMode::Edit) ? Machines::MachineMode::Play
                                                       : Machines::MachineMode::Edit;
  }

  // A single click of the green button enables or disables the output of the channel.
  // Source: user manual, Your first sequence, step 3.
  //
  // ⚠️ The machines doc says "single click" but gives no rule to separate a click from the
  // release of a held modifier. This class marks the green button as used when a step
  // gesture reads it. A used green button does not change the enable state on its release.
  // This rule is my decision and it is an open question for the human.
  void HandleEditPressed(uint8_t channelIndex, const PressedButtons &pressed) {
    if (channelIndex >= Models::CHANNEL_COUNT) return;
    const bool used = _editUsed[channelIndex];
    _editUsed[channelIndex] = false;
    if (used || pressed.any()) return;
    Models::Channel &c = _channels[channelIndex];
    c.Mute = (c.Mute == Models::OnOff::On) ? Models::OnOff::Off : Models::OnOff::On;
  }

  void HandleEditLongPressed(uint8_t channelIndex, const PressedButtons &pressed) {
    // ❓ No document gives a rule for a long press of the green button.
    (void)channelIndex; (void)pressed;
  }

  // The machine owns every step button. The shell only sends the event.
  void HandleStepPressed(int8_t channelIndex, uint8_t stepIndex,
                         const PressedButtons &pressed) {
    MarkEditUsed(pressed);
    if (channelIndex < 0 || channelIndex >= (int8_t)Models::CHANNEL_COUNT) return;
    if (_machines[channelIndex] == nullptr) return;
    _machines[channelIndex]->OnStepButtonPressed(channelIndex, stepIndex, pressed);
  }

  void HandleStepLongPressed(int8_t channelIndex, uint8_t stepIndex,
                             const PressedButtons &pressed) {
    MarkEditUsed(pressed);
    if (channelIndex < 0 || channelIndex >= (int8_t)Models::CHANNEL_COUNT) return;
    if (_machines[channelIndex] == nullptr) return;
    _machines[channelIndex]->OnStepButtonLongPressed(channelIndex, stepIndex, pressed);
  }

private:
  // ---- the listener adapter --------------------------------------------------------------
  // Shell is not a UiListener itself. A machine is also a UiListener, and a Shell that
  // inherits the same interface makes the two roles easy to confuse. This small object
  // holds the interface and sends each event to the Shell.
  class Adapter : public UiListener {
  public:
    Shell *owner = nullptr;
    void OnChannelSelectorButtonPressed(uint8_t ch, const PressedButtons &p) override {
      if (owner) owner->HandleSelectorPressed(ch, p);
    }
    void OnChannelSelectorButtonLongPressed(uint8_t ch, const PressedButtons &p) override {
      if (owner) owner->HandleSelectorLongPressed(ch, p);
    }
    void OnChannelEditButtonPressed(uint8_t ch, const PressedButtons &p) override {
      if (owner) owner->HandleEditPressed(ch, p);
    }
    void OnChannelEditButtonLongPressed(uint8_t ch, const PressedButtons &p) override {
      if (owner) owner->HandleEditLongPressed(ch, p);
    }
    void OnStepButtonPressed(int8_t ch, uint8_t s, const PressedButtons &p) override {
      if (owner) owner->HandleStepPressed(ch, s, p);
    }
    void OnStepButtonLongPressed(int8_t ch, uint8_t s, const PressedButtons &p) override {
      if (owner) owner->HandleStepLongPressed(ch, s, p);
    }
  };

  UiListener *this_as_listener() {
    _adapter.owner = this;
    return &_adapter;
  }

  // Sets one channel to its default values.
  // ⚠️ Volume and Scale have no specified default. Both start at 0.
  void ResetChannel(uint8_t i) {
    Models::Channel &c = _channels[i];
    for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
      c.Steps[s].State = Models::OnOff::Off;
      c.Steps[s].Note1 = Models::STEP_VALUE_NONE;
      c.Steps[s].Note2 = Models::STEP_VALUE_NONE;
      c.Steps[s].Note3 = Models::STEP_VALUE_NONE;
      c.Steps[s].Note4 = Models::STEP_VALUE_NONE;
      c.Steps[s].Length = Models::STEP_VALUE_NONE;
      c.Steps[s].Volume = Models::STEP_VALUE_NONE;
      c.Steps[s].CC1Parameter = Models::STEP_VALUE_NONE;
      c.Steps[s].CC1Value     = Models::STEP_VALUE_NONE;
      c.Steps[s].CC2Parameter = Models::STEP_VALUE_NONE;
      c.Steps[s].CC2Value     = Models::STEP_VALUE_NONE;
      c.Steps[s].CC3Parameter = Models::STEP_VALUE_NONE;
      c.Steps[s].CC3Value     = Models::STEP_VALUE_NONE;
      c.Steps[s].Envelope     = Models::ENV_GAT;
      c.Steps[s].Program      = Models::STEP_VALUE_NONE;
      c.Steps[s].Trigger      = Models::STEP_VALUE_NONE;
    }
    c.LastStep = 16;            // The manual states that a new sequence has 16 steps
    c.Divider  = 1;
    c.Length   = 16;
    c.Volume   = 0;
    c.Scale    = 0;
    c.Mute     = Models::OnOff::On;   // Step 3 of the manual ENABLES the output
    c.MidiInChannel  = (uint8_t)(i + 1);
    c.MidiOutChannel = (uint8_t)(i + 1);
  }

  // Marks the green button as a used modifier when a step gesture reads it.
  void MarkEditUsed(const PressedButtons &pressed) {
    for (uint8_t k = 0; k < pressed.count(); k++) {
      const PressedButton *b = pressed.at(k);
      if (b != nullptr && b->type == ButtonType::ChannelEditButton &&
          b->index < Models::CHANNEL_COUNT) {
        _editUsed[b->index] = true;
      }
    }
  }

  // Row 1, the yellow button. In play mode the selected channel is solid and the other
  // channels show MIDI activity. There is no clock, so the other channels stay dark.
  // In programming mode the LED blinks between the machine colour and red.
  void PaintSelectLeds(int8_t focus, unsigned long now) {
    const bool redPhase = ((now / BLINK_MS) & 1UL) != 0UL;
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
      uint8_t colour = COL_OFF;
      Machines::Machine *m = _machines[i];
      if (m != nullptr) {
        if (m->Mode == Machines::MachineMode::Edit) {
          colour = redPhase ? (uint8_t)COL_RED : m->Colour();
        } else if (focus == (int8_t)i) {
          colour = m->Colour();
        }
      }
      if (colour == _selectPainted[i]) continue;
      _selectPainted[i] = colour;
      _ui->SetChannelSelectLed(i, colour);
    }
  }

  // Row 2, the green button. The LED is green when the output of the channel is enabled.
  void PaintStateLeds() {
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
      const uint8_t colour =
          (_channels[i].Mute == Models::OnOff::Off) ? (uint8_t)COL_GREEN : (uint8_t)COL_OFF;
      if (colour == _statePainted[i]) continue;
      _statePainted[i] = colour;
      _ui->SetChannelEditLed(i, colour);
    }
  }

  UI                    *_ui   = nullptr;
  Midi::MidiController  *_midi = nullptr;
  Adapter                _adapter;
  Models::Channel        _channels[Models::CHANNEL_COUNT];
  Machines::Machine     *_machines[Models::CHANNEL_COUNT];
  uint8_t                _selectPainted[Models::CHANNEL_COUNT];
  uint8_t                _statePainted[Models::CHANNEL_COUNT];
  bool                   _editUsed[Models::CHANNEL_COUNT];
  int8_t                 _lastFocus = -2;   // -2 forces the first focus change
};

#endif
