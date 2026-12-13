#ifndef DroneMachine_h
#define DroneMachine_h

// DroneMachine holds a cluster of up to four notes for as long as the channel is enabled.
// The machine colour is green. There is no step sequence.
// The machine reads the 128 step buttons as three row classes:
//
//   Row 1       the gate pattern, 16 columns. The default is all 16 on
//   Rows 2 to 5 not used. They stay dark
//   Row 6       the CC1 modulation speed, as a bar
//   Row 7       the CC2 modulation speed, as a bar
//   Row 8       the CC3 modulation speed, as a bar
//
// The machine uses four channel fields: Divider, Volume, Mute and MidiOutChannel.
// It does NOT use LastStep, because a drone has no sequence length.
//
// Source: docs/16-channel-sequencer-user-manual.md -> Drone, and
//         docs/16-channel-sequencer-machines.md -> Drone machine.
//
// Each item below is a reading that no document gives. Each one is flagged in the code.
//   1. One gate column lasts 6 x Divider pulses, so one bar of 16 columns is 96 x Divider.
//   2. The four cluster notes and the three CC numbers live in the bytes of step 1.
//   3. The machine sends a CC only when the 7-bit value changes.
//   4. A note entry gesture writes the cluster notes.
//   5. The bar rows paint lit columns green and dark columns off.
//   6. The scale lock is NOT implemented. No scale table exists in this firmware.

#include "Machine.h"
#include "../UI.h"
#include "../ChannelHelper.h"

namespace Machines {

class DroneMachine : public Machine {
public:
  // The machine colour. The green channel state LED of the next row means something else.
  static const uint8_t MACHINE_COLOUR = COL_GREEN;

  uint8_t Colour() const override { return MACHINE_COLOUR; }

  // ---- the grid colours ------------------------------------------------------------------
  // An active gate column is GREEN, which is the machine colour.
  // An inactive gate column is WHITE, as an inactive step is on the sequencer machine.
  // ✅ The human set this on 2026-12-12, after a short period of DARK on the same day.
  // The dark reading came from a bench symptom that the channel select LED mis-attributed
  // to this machine. See the firmware section of docs/16-channel-sequencer.md.
  // The playhead is RED. It paints over the colour of the column that it is on.
  // A lit bar column is GREEN. An unlit bar column is OFF, and NOT white. A white column
  // on a bar row would light the whole row and the bar could not be read.
  // ⚠️ No document gives these colours. The sequencer machine's choice sets the pattern.
  static const uint8_t COL_GATE_ACTIVE   = COL_GREEN;
  static const uint8_t COL_GATE_INACTIVE = COL_WHITE;
  static const uint8_t COL_GATE_PLAYHEAD = COL_RED;
  static const uint8_t COL_BAR_LIT       = COL_GREEN;

  // The clock gives 24 pulses for each quarter note. One gate column takes 6 x Divider
  // pulses, which is one 16th note at a divider of 1. One bar of 16 columns therefore
  // takes 96 x Divider pulses, and that bar is the period of all three modulators.
  // ⚠️ The documents say "one bar of 16 per divider period". They do not give the pulses.
  static const uint8_t PULSES_PER_SIXTEENTH = 6;

  static const uint8_t GATE_COLUMNS  = 16;
  static const uint8_t CLUSTER_NOTES = 4;
  static const uint8_t MODULATORS    = 3;

  // The row of each class, 0 to 7. Row 0 is the first step row of the panel.
  static const uint8_t ROW_GATE = 0;
  static const uint8_t ROW_CC1  = 5;
  static const uint8_t ROW_CC2  = 6;
  static const uint8_t ROW_CC3  = 7;

  // The top of a CC sweep when the operator has set no value. The panel has no encoders
  // yet, so this value is what the bench hears.
  // ⚠️ No document gives this default.
  static const uint8_t DEFAULT_CC_TOP = 127;

  void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) override {
    _channel = &channel;
    _midi    = &midi;
    _ui      = &ui;

    Type = Models::MACHINE_DRONE;
    Mode = MachineMode::Play;

    // The drone reads the step bytes as its own map, so the channel takes the drone
    // defaults. ChannelHelper holds every default value of this project.
    ChannelHelper::ApplyDroneDefaults(channel);

    _pulseInBar  = 0;
    _column      = 0;
    _playStep    = -1;
    _wasEnabled  = false;
    _soundingCount = 0;
    for (uint8_t i = 0; i < MODULATORS; i++) _lastCc[i] = Models::STEP_VALUE_NONE;
    Repaint();
  }

  // ---- the clock -------------------------------------------------------------------------

  // Pulse() takes one clock pulse. It moves the gate column, it acts on the gate and it
  // sends the three modulator CC messages.
  //
  // The gate is a LEVEL rule and not an edge rule:
  //   gate on  and no note sounds   -> note on
  //   gate on  and a note sounds    -> nothing. Successive active columns never retrigger
  //   gate off and a note sounds    -> note off
  // That rule gives the transition table of the documents. It also gives the documented
  // behaviour of an enable inside an off column: the note sounds at once, and the next
  // column boundary cuts it.
  //
  // The counter runs whether or not the channel is enabled, so a re-enable returns the
  // gate in phase with every other channel. A muted channel sends no MIDI.
  void Pulse() override {
    if (_channel == nullptr) return;

    const uint32_t columnPulses = ColumnPulses();
    const uint32_t barPulses    = columnPulses * GATE_COLUMNS;

    const bool    enabled = !_channel->Mute;
    const uint8_t column  = (uint8_t)((_pulseInBar / columnPulses) % GATE_COLUMNS);
    const bool    moved   = (_playStep < 0) || (column != _column);

    _column   = column;
    _playStep = (int16_t)column;

    if (enabled && !_wasEnabled) {
      // The operator enabled the channel. The notes sound at once, and the column that
      // the counter has reached does not hold them back.
      StartCluster();
    } else if (!enabled && _wasEnabled) {
      StopCluster();
    } else if (moved) {
      ApplyGateLevel(enabled);
    }
    _wasEnabled = enabled;

    SendModulators(enabled, barPulses);

    _pulseInBar++;
    if (_pulseInBar >= barPulses) _pulseInBar = 0;
  }

  // Reset() stops the cluster and it returns the gate to column 1.
  void Reset() override {
    StopCluster();
    _pulseInBar = 0;
    _column     = 0;
    _playStep   = -1;
    _wasEnabled = false;
    for (uint8_t i = 0; i < MODULATORS; i++) _lastCc[i] = Models::STEP_VALUE_NONE;
    Repaint();
  }

  // FlushNotes() sends a note-off for each note of the cluster. The counter does not move.
  void FlushNotes() override { StopCluster(); }

  // The gate column that the machine is on, 0 to 15. A value of -1 means stopped.
  int16_t PlayingStep() const override { return _playStep; }

  // ---- the grid --------------------------------------------------------------------------

  // Run() paints the 128 step LEDs. It writes only the LEDs that change.
  void Run(unsigned long now) override {
    (void)now;
    if (_channel == nullptr || _ui == nullptr) return;

    const uint8_t bar[MODULATORS] = { BarValue(ROW_CC1), BarValue(ROW_CC2),
                                      BarValue(ROW_CC3) };

    for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
      const uint8_t row    = (uint8_t)(s / GATE_COLUMNS);
      const uint8_t column = (uint8_t)(s % GATE_COLUMNS);
      uint8_t       colour = COL_OFF;

      if (row == ROW_GATE) {
        colour = _channel->Steps[s].State ? COL_GATE_ACTIVE : COL_GATE_INACTIVE;
        if (_playStep >= 0 && column == (uint8_t)_playStep) colour = COL_GATE_PLAYHEAD;
      } else if (row >= ROW_CC1) {
        // A bar row paints from its value, so the row always reads as one bar.
        colour = (column < bar[row - ROW_CC1]) ? COL_BAR_LIT : COL_OFF;
      }

      if (!_repaintAll && colour == _painted[s]) continue;
      _painted[s] = colour;
      _ui->SetStepLed(s, colour);
    }
    _repaintAll = false;
  }

  // The operator released a step button.
  // An edit mode is required. Nothing on this machine changes from play mode.
  // Row 1 toggles one gate column. Rows 6 to 8 set one bar. Rows 2 to 5 do nothing.
  // Green plus a step does nothing, because this machine has no last step.
  void OnStepButtonPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;
    if (Mode != MachineMode::Edit) return;

    // Every gesture with another held button does nothing on this machine. The documents
    // name green plus a step, and a step copy has no meaning with no per-step data.
    if (pressed.any()) return;
    const uint8_t row    = (uint8_t)(stepIndex / GATE_COLUMNS);
    const uint8_t column = (uint8_t)(stepIndex % GATE_COLUMNS);

    if (row == ROW_GATE) {
      _channel->Steps[stepIndex].State = !_channel->Steps[stepIndex].State;
      return;
    }
    if (row >= ROW_CC1) {
      SetBar(row, column);
      return;
    }
  }

  // 🔑 A LONG PRESS DOES THE SAME AS A PRESS on this machine.
  // This machine has no per-step settings, so it has no ALT layer, and a long press has no
  // second meaning to hold.
  // ⚠️⚠️ This is not a nicety. UI fires the long press at LONG_PRESS_MS, which is 2000 ms,
  // and the button then gives NO release event. A handler that did nothing here therefore
  // threw away every press that the operator held for two seconds, which is what an
  // operator does while watching an LED. The gate row and the three bar rows both looked
  // dead. ✅ The human found this at the bench on 2026-12-12.
  // ⚠️ The sequencer machine must NOT copy this rule. Its long press owns the ALT layer and
  // the copy gesture.
  void OnStepButtonLongPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    OnStepButtonPressed(stepIndex, pressed);
  }

  // ---- note entry: hold STEP 1 and play the keys -----------------------------------------
  // The operator holds STEP 1 and strikes up to four keys on the MIDI IN port. Those keys
  // become the cluster. The channel must be in Edit mode, which UI tests.
  //
  // 🔑 The FIRST key of one hold CLEARS the cluster and takes NOTE 1. Each later key of the
  // same hold fills NOTE 2, NOTE 3 and NOTE 4. A fifth key drops the first note and the
  // list shifts down.
  // The clear is what makes the gesture SET the notes rather than add to them. Without it
  // the A3 that a new drone channel carries can never be removed, and a four-note cluster
  // can never become a three-note cluster.
  // ✅ The human asked for this gesture on 2026-12-12.
  //
  // ⚠️ STEP 1 ONLY. The human named step 1, and the four notes are one channel value, so
  // one button owns them. A hold of any other step refuses the note and keeps its own
  // meaning, which is a gate column on row 1 and a bar on rows 6 to 8.
  // ❓ Whether the whole gate row should open note entry is NOT decided.
  //
  // ⚠️ A cluster that sounds is CUT when the notes change. The level rule in Pulse() starts
  // the new cluster at the next column boundary, so the operator hears the change within one
  // column. That is my call, and one line reverses it. No document gives a rule.
  // ⚠️ The velocity is NOT stored. Volume is a channel value on this machine.
  // ⚠️ The gesture captures no LENGTH and it does not filter on MidiInChannel.
  bool OnNoteEntry(uint8_t stepIndex, uint8_t note, uint8_t velocity,
                   bool firstOfHold) override {
    (void)velocity;
    if (_channel == nullptr || note > 127) return false;

    if (stepIndex != 0) {
      if (_midi != nullptr && _midi->RawMonitor()) {
        Serial.println(F("   note entry: the DRONE machine takes notes on STEP 1 only."));
      }
      return false;
    }

    Models::Step &first = _channel->Steps[0];
    const uint8_t none  = Models::STEP_VALUE_NONE;

    if (firstOfHold) {
      first.Note1 = note;
      first.Note2 = none;
      first.Note3 = none;
      first.Note4 = none;
    } else if (first.Note1 == none) first.Note1 = note;
    else if (first.Note2 == none)   first.Note2 = note;
    else if (first.Note3 == none)   first.Note3 = note;
    else if (first.Note4 == none)   first.Note4 = note;
    else {
      first.Note1 = first.Note2;
      first.Note2 = first.Note3;
      first.Note3 = first.Note4;
      first.Note4 = note;
    }

    // Cut a sounding cluster. Pulse() starts the new notes at the next column boundary.
    StopCluster();
    return true;
  }

  // ---- state for the serial log ----------------------------------------------------------

  // One note of the cluster, 0 to 3. A value of 255 means empty.
  uint8_t ClusterNote(uint8_t i) const {
    if (_channel == nullptr || i >= CLUSTER_NOTES) return Models::STEP_VALUE_NONE;
    const Models::Step &first = _channel->Steps[0];
    switch (i) {
      case 0:  return first.Note1;
      case 1:  return first.Note2;
      case 2:  return first.Note3;
      default: return first.Note4;
    }
  }

  // The speed of one modulator, 0 to 16. The unit is cycles for each bar.
  uint8_t ModulatorSpeed(uint8_t i) const {
    if (i >= MODULATORS) return 0;
    return BarValue((uint8_t)(ROW_CC1 + i));
  }

  // The CC number of one modulator. A value of 255 means that the machine sends no CC.
  uint8_t ModulatorCcNumber(uint8_t i) const {
    if (_channel == nullptr || i >= MODULATORS) return Models::STEP_VALUE_NONE;
    const Models::Step &first = _channel->Steps[0];
    switch (i) {
      case 0:  return first.CC1Parameter;
      case 1:  return first.CC2Parameter;
      default: return first.CC3Parameter;
    }
  }

  // The top of one CC sweep, 0 to 127.
  uint8_t ModulatorCcTop(uint8_t i) const {
    if (_channel == nullptr || i >= MODULATORS) return DEFAULT_CC_TOP;
    const Models::Step &first = _channel->Steps[0];
    uint8_t value;
    switch (i) {
      case 0:  value = first.CC1Value; break;
      case 1:  value = first.CC2Value; break;
      default: value = first.CC3Value; break;
    }
    return (value == Models::STEP_VALUE_NONE) ? DEFAULT_CC_TOP : value;
  }

  // The count of columns of the gate that are on.
  uint8_t GateColumnsOn() const {
    if (_channel == nullptr) return 0;
    uint8_t n = 0;
    for (uint8_t s = 0; s < GATE_COLUMNS; s++) if (_channel->Steps[s].State) n++;
    return n;
  }

  bool IsSounding() const { return _soundingCount > 0; }

  // The value of one bar row, 0 to 16. A bar fills from column 1, so the value is the
  // count of lit columns at the left of the row.
  uint8_t BarValue(uint8_t row) const {
    if (_channel == nullptr || row >= 8) return 0;
    const uint8_t base = (uint8_t)(row * GATE_COLUMNS);
    uint8_t       n    = 0;
    while (n < GATE_COLUMNS && _channel->Steps[base + n].State) n++;
    return n;
  }

private:
  uint32_t ColumnPulses() const {
    const uint8_t divider = (_channel->Divider == 0) ? 1 : _channel->Divider;
    return (uint32_t)PULSES_PER_SIXTEENTH * divider;
  }

  // Returns the gate of one column.
  bool GateAt(uint8_t column) const {
    if (column >= GATE_COLUMNS) return false;
    return _channel->Steps[column].State;
  }

  // Sets one bar row from one press. Pressing column n lights columns 1 to n.
  // Column 1 carries a second meaning. When it is the only lit column, a press on it
  // clears the row to 0, which is no modulation.
  void SetBar(uint8_t row, uint8_t column) {
    const uint8_t base  = (uint8_t)(row * GATE_COLUMNS);
    uint8_t       value = BarValue(row);

    if (column == 0 && value == 1) value = 0;
    else                           value = (uint8_t)(column + 1);

    for (uint8_t i = 0; i < GATE_COLUMNS; i++) {
      _channel->Steps[base + i].State = (i < value);
    }
    // The bar row paints from the value, so the next Run() shows the change.
  }

  // The level rule of the gate. See Pulse().
  void ApplyGateLevel(bool enabled) {
    if (!enabled) return;
    const bool gate = GateAt(_column);
    if (gate  && _soundingCount == 0) StartCluster();
    if (!gate && _soundingCount >  0) StopCluster();
  }

  // StartCluster() sends one note-on for each note of the cluster.
  // All four notes sound together. A cluster that already sounds is not retriggered.
  // ⚠️ The scale lock of the channel is NOT applied. This firmware holds no scale table.
  // A channel with Scale 0, which is Chromatic, needs no lock, and 0 is the default.
  void StartCluster() {
    if (_soundingCount > 0) return;
    if (_midi == nullptr || _channel == nullptr || _channel->Mute) return;

    uint8_t velocity = _channel->Volume;
    if (velocity == 0 || velocity > 127) velocity = 100;   // A velocity of 0 is a note-off

    _soundingChannel = _channel->MidiOutChannel;
    for (uint8_t i = 0; i < CLUSTER_NOTES; i++) {
      const uint8_t note = ClusterNote(i);
      if (note == Models::STEP_VALUE_NONE || note > 127) continue;
      _soundingNotes[_soundingCount++] = note;
      _midi->SendNoteOn(_soundingChannel, note, velocity);
      MarkNoteOn();
    }
  }

  // StopCluster() sends one note-off for each note that sounds. It sends the notes that
  // StartCluster() sent, so a change of the cluster cannot leave a note sounding.
  void StopCluster() {
    if (_midi == nullptr) { _soundingCount = 0; return; }
    for (uint8_t i = 0; i < _soundingCount; i++) {
      _midi->SendNoteOff(_soundingChannel, _soundingNotes[i]);
    }
    _soundingCount = 0;
  }

  // SendModulators() sends the three CC messages of this pulse.
  // Each row sets a speed in cycles for each bar. The sweep is a sine from 0 up to the
  // value of that CC. A speed of 0 sends no CC at all.
  // ⚠️ The machine sends a CC only when the 7-bit value changes. No document gives a send
  // rate. This rule caps one CC at 24 messages for each quarter note, and a slow sweep
  // sends far fewer.
  void SendModulators(bool enabled, uint32_t barPulses) {
    if (!enabled || _midi == nullptr || barPulses == 0) return;

    const float phase = (float)_pulseInBar / (float)barPulses;   // 0.0 to 1.0 for each bar

    for (uint8_t i = 0; i < MODULATORS; i++) {
      const uint8_t speed = ModulatorSpeed(i);
      if (speed == 0) { _lastCc[i] = Models::STEP_VALUE_NONE; continue; }

      const uint8_t number = ModulatorCcNumber(i);
      if (number == Models::STEP_VALUE_NONE || number > 127) continue;

      // The sweep starts at 0 and it returns to 0 at the end of each cycle.
      const float   wave  = 0.5f - 0.5f * cosf(6.2831853f * (float)speed * phase);
      const uint8_t value = (uint8_t)((float)ModulatorCcTop(i) * wave + 0.5f);

      if (value == _lastCc[i]) continue;
      _lastCc[i] = value;
      _midi->SendCC(_channel->MidiOutChannel, number, value);
    }
  }

  uint32_t _pulseInBar = 0;    // Pulses taken inside the bar of 16 columns
  uint8_t  _column     = 0;    // The gate column, 0 to 15
  int16_t  _playStep   = -1;   // The painted playhead. -1 means stopped
  bool     _wasEnabled = false;

  uint8_t _soundingNotes[CLUSTER_NOTES] = {};
  uint8_t _soundingCount   = 0;
  uint8_t _soundingChannel = 1;

  // The last CC value that the machine sent. 255 means that it sent none.
  uint8_t _lastCc[MODULATORS] = {};

  uint8_t _painted[Models::CHANNEL_STEPS] = {};   // The colour each step LED shows
};

}  // machines namespace

#endif
