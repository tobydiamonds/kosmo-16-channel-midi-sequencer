#ifndef UI_h
#define UI_h

// UI drives the front panel and it holds the panel logic.
// The panel has 10 fins. Each fin has 16 buttons, 16 RGB LEDs, two 74HC165 and one MAX7219.
// A panel index is row x 16 + column. Column 0 is at the left. Row 0 is slot 1.
//
// UI owns:
//   - the 160 buttons, the debounce and the long press
//   - the 160 RGB LEDs
//   - the selected channel
//   - the mode of each channel, Play or Edit
//   - the mute state of each channel
//   - the channel select LED row and the channel state LED row
//   - the 16 machines, and the call into the machine of the selected channel
//
// UI sends the step buttons to the machine of the selected channel. It sends them only
// when a channel is selected. UI handles the channel select row and the channel state row
// itself, so those two rows work with no channel selected.

#include <Arduino.h>
#include "PanelTypes.h"
#include "models/Channel.h"
#include "machines/Machine.h"

class UI {
public:
  // ---- pins -----------------------------------------------------------------------------
  static constexpr uint8_t PIN_MAX_DATA = 11;  // MOSI. To slot 1, J15 pad 5, net /MAX_DIN
  static constexpr uint8_t PIN_MAX_CLK  = 13;  // SCK. J15 pad 7. Shared. On-board LED
  static constexpr uint8_t PIN_MAX_LOAD = 10;  // CS. J15 pad 8. Shared
  static constexpr uint8_t PIN_BTN_DATA = 3;   // Input. From slot 1, J15 pad 14, /165_QH
  static constexpr uint8_t PIN_BTN_CLK  = 4;   // Output. J15 pad 15. Shared
  static constexpr uint8_t PIN_BTN_SHLD = 5;   // Output. J15 pad 16. Shared

  // ---- geometry -------------------------------------------------------------------------
  // ROWS is the number of fins. Each fin has one MAX7219 and two 74HC165.
  static constexpr uint8_t ROWS      = 10;
  static constexpr uint8_t COLS      = 16;
  static constexpr uint8_t BUTTONS   = ROWS * COLS;        // 160
  static constexpr uint8_t CHANNELS  = 16;
  static constexpr uint8_t STEP_ROWS = 8;
  static constexpr uint8_t STEPS     = STEP_ROWS * COLS;   // 128

  // Fin 0 is slot 1. Slot 1 is panel row 1.
  static constexpr uint8_t ROW_CHANNEL_SELECT = 0;
  static constexpr uint8_t ROW_CHANNEL_EDIT   = 1;
  static constexpr uint8_t ROW_FIRST_STEP     = 2;

  static constexpr uint8_t IDX_CHANNEL_EDIT = CHANNELS;       // 16
  static constexpr uint8_t IDX_STEP         = CHANNELS * 2;   // 32

  // The main board makes this constant false. Its copper gives slot 1 to read position 0.
  // Set it true only for a bench rig that reads the bottom fin first.
  static constexpr bool BUTTON_CHAIN_REVERSED = false;

  // The reference designators increase from the right to the left of the panel.
  // No net name shows this. The PCB geometry is the only source.
  static constexpr bool PANEL_LEFT_IS_HIGH_REF = true;

  // The hold time that makes a press a long press.
  static constexpr uint32_t LONG_PRESS_MS = 2000;

  // The blink period of the channel select LED of a channel in Edit mode.
  static constexpr uint32_t BLINK_MS = 250;

  // How long the channel select LED shows the flash of a note-on. 60 ms is shorter than a
  // 16th note at 120 BPM, which is 125 ms, so two steps give two separate flashes.
  // ❓ No document gives this value.
  static constexpr uint32_t NOTE_FLASH_MICROS = 60000;

  // =======================================================================================
  // Index arithmetic. These functions are static, so a caller needs no instance.
  // =======================================================================================

  static ButtonType buttonTypeOf(uint8_t index) {
    if (index < IDX_CHANNEL_EDIT) return ButtonType::ChannelSelectButton;
    if (index < IDX_STEP)         return ButtonType::ChannelEditButton;
    return ButtonType::StepButton;
  }

  // Converts a panel index to a role index.
  static uint8_t localIndexOf(uint8_t index) {
    if (index < IDX_CHANNEL_EDIT) return index;
    if (index < IDX_STEP)         return (uint8_t)(index - IDX_CHANNEL_EDIT);
    return (uint8_t)(index - IDX_STEP);
  }

  static uint8_t stepRowOf(uint8_t stepIndex)    { return (uint8_t)(stepIndex / COLS); }
  static uint8_t stepColumnOf(uint8_t stepIndex) { return (uint8_t)(stepIndex % COLS); }

  // These functions convert between a panel index, a fin row and a panel column.
  // Column 0 is at the left of the panel.
  static uint8_t rowOf(uint8_t index)    { return (uint8_t)(index / COLS); }
  static uint8_t columnOf(uint8_t index) { return (uint8_t)(index % COLS); }
  static uint8_t indexOf(uint8_t row, uint8_t column) {
    return (uint8_t)(row * COLS + column);
  }

  // These functions convert a panel column to a /BTN_<n> bit, and to an LED designator.
  static uint8_t columnToBtn(uint8_t column) {
    return PANEL_LEFT_IS_HIGH_REF ? (uint8_t)(15 - column) : column;
  }
  static uint8_t btnToColumn(uint8_t btn) {
    return PANEL_LEFT_IS_HIGH_REF ? (uint8_t)(15 - btn) : btn;
  }
  static uint8_t columnToLed(uint8_t column) {   // Returns 1 to 16 for D1 to D16
    return (uint8_t)(columnToBtn(column) + 1);
  }

  // Converts a read position to a fin index.
  // Read position 0 is the fin that connects its J15 pad 14 to Teensy pin 3.
  static uint8_t readOrderToRow(uint8_t r) {
    return BUTTON_CHAIN_REVERSED ? (uint8_t)(ROWS - 1 - r) : r;
  }

  // =======================================================================================
  // Lifecycle
  // =======================================================================================

  void Begin() {
    pinMode(PIN_BTN_DATA, INPUT);
    pinMode(PIN_BTN_CLK,  OUTPUT);
    pinMode(PIN_BTN_SHLD, OUTPUT);
    digitalWrite(PIN_BTN_CLK,  HIGH);   // Park CLK HIGH. See ReadButtonsRaw()
    digitalWrite(PIN_BTN_SHLD, HIGH);

    memset(_stable, 0, sizeof(_stable));
    memset(_settle, 0, sizeof(_settle));
    memset(_downAt, 0, sizeof(_downAt));
    memset(_longPressed, 0, sizeof(_longPressed));
    memset(_consumed, 0, sizeof(_consumed));
    _pressedCount = 0;
    _selectedChannelIndex = -1;
    _lastPoll = millis();

    for (uint8_t i = 0; i < CHANNELS; i++) {
      _machines[i]      = nullptr;
      _selectPainted[i] = 0xFF;   // 0xFF forces the first paint
      _statePainted[i]  = 0xFF;
    }

    InitMaxChain();

    // Read the panel into the debounced state. A button that a person holds at boot then
    // gives no false release later. No button must be pressed at power-on.
    // Therefore a set bit here is a fault.
    ReadButtonsRaw(_stable);
  }

  // Gives one machine to one channel. The caller owns the machine object and the caller
  // calls Create() on it before this function.
  void AttachMachine(uint8_t channelIndex, Machines::Machine &machine) {
    if (channelIndex >= CHANNELS) return;
    _machines[channelIndex] = &machine;
  }

  // Gives every button event to one monitor. The monitor reads the events and it does not
  // change them. Pass nullptr to stop. The monitor sees the selection before the event
  // changes it.
  void SetMonitor(UiMonitor *monitor) { _monitor = monitor; }

  // Gives UI the cycler that changes the machine of a channel. The gesture is: hold a
  // green button, then press a yellow button. Pass nullptr to turn the gesture off.
  void SetMachineCycler(MachineCycler *cycler) { _machineCycler = cycler; }

  // =======================================================================================
  // The clock
  // =======================================================================================
  // The clock source calls Pulse() 24 times for each quarter note. UI gives the pulse to
  // ALL 16 machines, because a channel sends MIDI also when it is not the selected channel.

  void Pulse() {
    const uint32_t nowMicros = micros();
    if (_lastPulseMicros != 0) {
      const uint32_t gap = nowMicros - _lastPulseMicros;
      // Keep a plausible reading only. The range 2,000 to 200,000 us covers 12 BPM to
      // 1250 BPM, so a first pulse, a long block or a resume from pause cannot set it.
      if (gap > 2000 && gap < 200000) _pulseIntervalMicros = gap;
    }
    _lastPulseMicros = nowMicros;

    for (uint8_t i = 0; i < CHANNELS; i++) {
      if (_machines[i] != nullptr) _machines[i]->Pulse();
    }
  }

  // The measured time between two clock pulses. A machine needs it for the gate length,
  // because LENGTH is a fraction of a step interval and not a count of pulses.
  // The value is 20,833 us until the first two pulses arrive, which is 120 BPM.
  uint32_t PulseIntervalMicros() const { return _pulseIntervalMicros; }

  // ---- note entry ------------------------------------------------------------------------
  // The gesture is: hold a step button and strike a key on the MIDI IN port. The channel
  // must be in Edit mode. The note goes to the machine of the selected channel.
  //
  // UI marks the held step button as USED, so its release does not toggle the step. Without
  // that, releasing the button would switch off the step that the notes just switched on.
  //
  // ⚠️ UI accepts a note on ANY MIDI channel. The operator has already named the target by
  // holding a step button, so the MidiInChannel field of the channel is not tested.
  // ❓ No document gives a rule for this. Live recording, which has no held button, will
  // need that field.
  // The raw MIDI IN monitor, which the serial command `m` turns on, also prints the reason
  // that a note reached no step. The gesture needs three conditions at one time, so a
  // silent failure gives the operator no way to tell which one it was.
  void PollNoteEntry() {
    Midi::MidiController &midi = Midi::MidiController::Instance();
    const bool trace = midi.RawMonitor();

    Midi::MidiController::NoteIn in;
    while (midi.ReadNoteOn(in)) {
      if (_selectedChannelIndex < 0) {
        if (trace) Serial.println(F("   note entry: NO CHANNEL IS SELECTED"));
        continue;
      }

      Machines::Machine *m = _machines[_selectedChannelIndex];
      if (m == nullptr) {
        if (trace) Serial.println(F("   note entry: the channel has no machine"));
        continue;
      }
      if (m->Mode != Machines::MachineMode::Edit) {
        if (trace) {
          Serial.print(F("   note entry: channel "));
          Serial.print(_selectedChannelIndex + 1);
          Serial.println(F(" is in PLAY mode. Hold its yellow select button for 2 s."));
        }
        continue;
      }

      const int16_t step = HeldStepIndex();
      if (step < 0) {
        if (trace) {
          Serial.print(F("   note entry: NO STEP BUTTON IS HELD. held buttons="));
          Serial.println(_pressedCount);
        }
        continue;
      }

      // firstOfHold is true for the first note of one hold of that button. UI marks the
      // button as used after a successful write, so the used bit IS that signal.
      const uint8_t panelIndex  = (uint8_t)(IDX_STEP + step);
      const bool    firstOfHold = !IsConsumedIndex(panelIndex);

      if (!m->OnNoteEntry((uint8_t)step, in.note, in.velocity, firstOfHold)) {
        // The machine refused the note. The button keeps its plain release behaviour.
        // A machine that refuses prints its own reason.
        continue;
      }
      MarkConsumedIndex(panelIndex);

      if (trace) {
        Serial.print(F("   note entry: note "));
        Serial.print(in.note);
        Serial.print(F(" vel "));
        Serial.print(in.velocity);
        Serial.print(F(" -> channel "));
        Serial.print(_selectedChannelIndex + 1);
        Serial.print(F(" step "));
        Serial.print(step + 1);
        Serial.println(firstOfHold ? F("  (first of this hold)") : F(""));
      }
    }
  }

  // Returns true if the operator holds one or more green channel state buttons.
  // The green button is the modifier of three gestures. This one changes the machine.
  static bool HoldsEditButton(const PressedButtons &pressed) {
    for (uint8_t i = 0; i < pressed.count(); i++) {
      const PressedButton *b = pressed.at(i);
      if (b != nullptr && b->type == ButtonType::ChannelEditButton) return true;
    }
    return false;
  }

  // The step button that the operator pressed last and still holds. Returns -1 for none.
  int16_t HeldStepIndex() const {
    for (int8_t i = (int8_t)_pressedCount - 1; i >= 0; i--) {
      if (_pressed[i].type == ButtonType::StepButton) return (int16_t)_pressed[i].index;
    }
    return -1;
  }

  // Returns every track to step 1 and sends a note-off for each sounding note.
  // A transport stop and the RESET jack both need this.
  void ResetSequences() {
    for (uint8_t i = 0; i < CHANNELS; i++) {
      if (_machines[i] != nullptr) _machines[i]->Reset();
    }
    _lastPulseMicros = 0;
  }

  // Sends a note-off for each sounding note on every channel. The step counters stay.
  void FlushAllNotes() {
    for (uint8_t i = 0; i < CHANNELS; i++) {
      if (_machines[i] != nullptr) _machines[i]->FlushNotes();
    }
  }

  // Update() reads the buttons, paints the two control rows and runs the machine of the
  // selected channel. Call it from loop() each time. It reads the buttons one time each
  // POLL_MS.
  void Update() {
    const uint32_t now = millis();

    if (now - _lastPoll >= POLL_MS) {
      _lastPoll = now;

      uint16_t raw[ROWS];
      ReadButtonsRaw(raw);

      for (uint8_t row = 0; row < ROWS; row++) {
        for (uint8_t btn = 0; btn < COLS; btn++) {
          const bool live = (raw[row]     >> btn) & 1;
          const bool acc  = (_stable[row] >> btn) & 1;
          if (live == acc) { _settle[row][btn] = 0; continue; }
          if (++_settle[row][btn] < DEBOUNCE_SAMPLES) continue;
          _settle[row][btn] = 0;

          _stable[row] ^= ((uint16_t)1 << btn);

          const uint8_t index = indexOf(row, btnToColumn(btn));
          if (live) OnButtonPress(index);
          else      OnButtonRelease(index);
        }
      }
      ScanLongPress(now);
    }

    // Note entry. The operator holds a step button and strikes a key on MIDI IN.
    PollNoteEntry();

    // Every machine services its own note scheduler, because a note-off falls due
    // whether or not its channel is selected.
    const uint32_t nowMicros = micros();
    for (uint8_t i = 0; i < CHANNELS; i++) {
      if (_machines[i] != nullptr) _machines[i]->Tick(nowMicros);
    }

    ApplySelectionChange();
    PaintControlRows(now, nowMicros);

    if (_selectedChannelIndex >= 0 && _machines[_selectedChannelIndex] != nullptr) {
      _machines[_selectedChannelIndex]->Run(now);
    }

    // One flush for the whole pass. Six frames at most, however many LEDs moved.
    FlushDirtyDigits();
  }

  // =======================================================================================
  // State
  // =======================================================================================

  uint8_t PressedCount() const         { return _pressedCount; }
  int8_t  SelectedChannelIndex() const { return _selectedChannelIndex; }
  PressedButtons HeldButtons() const   { return PressedButtons(_pressed, _pressedCount); }
  uint16_t RowState(uint8_t row) const { return row < ROWS ? _stable[row] : 0; }

  Machines::Machine *MachineAt(uint8_t channelIndex) const {
    return channelIndex < CHANNELS ? _machines[channelIndex] : nullptr;
  }

  // The machine of the selected channel, or nullptr when no channel is selected.
  Machines::Machine *SelectedMachine() const {
    return _selectedChannelIndex < 0 ? nullptr : _machines[_selectedChannelIndex];
  }

  bool IsDown(uint8_t index) const {
    if (index >= BUTTONS) return false;
    return (_stable[rowOf(index)] >> columnToBtn(columnOf(index))) & 1;
  }

  // ---- long press as a held modifier ----------------------------------------------------
  // These two functions give the held state as a continuous bitmap. Read them each pass.
  // Use them for a momentary layer, such as the ALT layer of a step.

  // Returns true while the operator holds this button past LONG_PRESS_MS.
  bool IsLongPressed(uint8_t index) const {
    if (index >= BUTTONS) return false;
    return (_longPressed[rowOf(index)] >> columnToBtn(columnOf(index))) & 1;
  }

  // Returns the long-press bitmap of one fin. Bit n is /BTN_n, as RowState() uses.
  uint16_t LongPressedRow(uint8_t row) const {
    return row < ROWS ? _longPressed[row] : 0;
  }

  // =======================================================================================
  // Selection and mode
  // =======================================================================================

  // Makes one channel the selected channel. A different channel in Edit mode returns to
  // Play mode and it loses its edit session.
  void SelectChannel(uint8_t channelIndex) {
    if (channelIndex >= CHANNELS) return;


    if (_selectedChannelIndex != (int8_t)channelIndex) {
      for (uint8_t i = 0; i < CHANNELS; i++) {
        if (i == channelIndex || _machines[i] == nullptr) continue;
        _machines[i]->Mode = Machines::MachineMode::Play;
      }
    }
    _selectedChannelIndex = (int8_t)channelIndex;
  }

  // Changes one channel between Play mode and Edit mode.
  void ToggleMode(uint8_t channelIndex) {
    if (channelIndex >= CHANNELS || _machines[channelIndex] == nullptr) return;
    Machines::Machine *m = _machines[channelIndex];
    m->Mode = (m->Mode == Machines::MachineMode::Edit) ? Machines::MachineMode::Play
                                                       : Machines::MachineMode::Edit;
  }

  // Enables or disables the MIDI output of one channel. Any channel accepts this, and not
  // only the selected channel.
  void ToggleMute(uint8_t channelIndex) {
    if (channelIndex >= CHANNELS || _machines[channelIndex] == nullptr) return;
    Models::Channel *c = _machines[channelIndex]->ChannelData();
    if (c == nullptr) return;
    c->Mute = !c->Mute;
    // A channel that the operator disables must not leave a note sounding.
    if (c->Mute) _machines[channelIndex]->FlushNotes();
  }

  // =======================================================================================
  // LED functions that take a panel index
  // =======================================================================================
  // Each function below sends a maximum of three chain frames. It sends one frame for each
  // colour plane that changes. This is correct for touch feedback.
  // WARNING: a repaint of all 160 LEDs needs a maximum of 480 frames.
  // The playhead animation needs a frame compositor. This module does not have one.

  void SetLed(uint8_t index, uint8_t colour) {
    if (index >= BUTTONS) return;
    SetLedRGB(rowOf(index), columnToLed(columnOf(index)),
              colour & 0x01, colour & 0x02, colour & 0x04);
  }

  void SetLedAt(uint8_t row, uint8_t column, uint8_t colour) {
    if (row >= ROWS || column >= COLS) return;
    SetLed(indexOf(row, column), colour);
  }

  void SetChannelSelectLed(uint8_t channelIndex, uint8_t colour) {
    if (channelIndex >= CHANNELS) return;
    SetLedAt(ROW_CHANNEL_SELECT, channelIndex, colour);
  }

  void SetChannelEditLed(uint8_t channelIndex, uint8_t colour) {
    if (channelIndex >= CHANNELS) return;
    SetLedAt(ROW_CHANNEL_EDIT, channelIndex, colour);
  }

  void SetStepLed(uint8_t stepIndex, uint8_t colour) {
    if (stepIndex >= STEPS) return;
    SetLedAt((uint8_t)(ROW_FIRST_STEP + stepRowOf(stepIndex)), stepColumnOf(stepIndex),
             colour);
  }

  // Sets one LED. The row is 0 to 9. The led is 1 to 16, for D1 to D16.
  // All three colours give white. No colour gives off.
  // This function needs SCANLIMIT 0x05 and no decode. InitMaxChain() sets both.
  void SetLedRGB(uint8_t row, uint8_t led, bool r, bool g, bool b) {
    if (row >= ROWS || led < 1 || led > 16) return;

    const uint8_t mask = SEG_BIT[(led - 1) >> 1];  // The SEG line that this LED pair shares
    const bool    odd  = (led & 1);
    const uint8_t dig[3]  = { (uint8_t)(odd ? 2 : 5),    // R
                              (uint8_t)(odd ? 1 : 4),    // G
                              (uint8_t)(odd ? 0 : 3) };  // B
    const bool    want[3] = { r, g, b };

    for (uint8_t i = 0; i < 3; i++) {
      const uint8_t before = _ledFb[row][dig[i]];
      if (want[i]) _ledFb[row][dig[i]] |=  mask;
      else         _ledFb[row][dig[i]] &= (uint8_t)~mask;
      // 🔑 Mark the digit and send it ONCE at the end of Update(), not here.
      // One MaxFlushDigit() is a whole 20-byte frame to all ten fins, sent by shiftOut with
      // noInterrupts() held. Flushing inside this function cost up to THREE frames for each
      // LED that changed. The drum machine moves 8 playheads on one step, which is 16 LEDs,
      // so a step cost up to 48 frames and a full repaint of 128 LEDs cost up to 384.
      // Six frames carry every change of one pass, because there are only six digit
      // registers. See FlushDirtyDigits().
      if (_ledFb[row][dig[i]] != before) _dirtyDigits |= (uint8_t)(1 << dig[i]);
    }
  }


  // Sends one frame for each digit register that changed in this pass, and nothing for a
  // register that did not change.
  // 🔑 There are only SIX digit registers, so six frames carry every LED change of one
  // pass, however many LEDs moved. Update() calls this once, after the machine has painted.
  // ⚠️ Any code that paints OUTSIDE Update() must call this itself, or the frame buffer and
  // the panel disagree until the next pass.
  void FlushDirtyDigits() {
    if (_dirtyDigits == 0) return;
    for (uint8_t d = 0; d < 6; d++) {
      if ((_dirtyDigits >> d) & 1) MaxFlushDigit(d);
    }
    _dirtyDigits = 0;
  }
  void FlushAllLeds() {
    for (uint8_t d = 0; d < 6; d++) MaxFlushDigit(d);
    _dirtyDigits = 0;       // Every register has just gone out
  }

  void ClearAllLeds() {
    memset(_ledFb, 0, sizeof(_ledFb));
    FlushAllLeds();
  }

  // Forgets what each LED shows. The next Update() paints every LED again.
  void RepaintAll() {
    for (uint8_t i = 0; i < CHANNELS; i++) {
      _selectPainted[i] = 0xFF;
      _statePainted[i]  = 0xFF;
    }
    _paintedSelection = -2;   // -2 forces the selection paint
  }

  void SetIntensity(uint8_t value) {
    _intensity = (uint8_t)(value & 0x0F);
    SendToMaxChain(REG_INTENSITY, _intensity);
  }
  uint8_t Intensity() const { return _intensity; }

  // =======================================================================================
  // MAX7219 LED chain
  // =======================================================================================

  // Writes the same address and data to every chip. Use it for the configuration registers.
  // One LOAD pulse latches all ROWS pairs.
  void SendToMaxChain(uint8_t addr, uint8_t data) {
    noInterrupts();
    digitalWrite(PIN_MAX_DATA, LOW);
    digitalWrite(PIN_MAX_CLK, LOW);
    digitalWrite(PIN_MAX_LOAD, LOW);
    delayMicroseconds(5);
    for (int d = 0; d < ROWS; d++) {
      shiftOut(PIN_MAX_DATA, PIN_MAX_CLK, MSBFIRST, addr);
      shiftOut(PIN_MAX_DATA, PIN_MAX_CLK, MSBFIRST, data);
    }
    digitalWrite(PIN_MAX_LOAD, HIGH);
    interrupts();
    delayMicroseconds(1);
  }

  // Writes a different address and data pair to each chip. The digit registers need this,
  // because each fin holds its own value. One LOAD pulse latches all ROWS pairs.
  // WARNING: the first bits move to the far end of the chain.
  // Therefore this function sends index ROWS-1 first and index 0 last.
  void SendToMaxChainPerChip(const uint8_t *addrs, const uint8_t *datas) {
    noInterrupts();
    digitalWrite(PIN_MAX_CLK, LOW);
    digitalWrite(PIN_MAX_LOAD, LOW);
    delayMicroseconds(5);
    for (int8_t c = ROWS - 1; c >= 0; c--) {
      shiftOut(PIN_MAX_DATA, PIN_MAX_CLK, MSBFIRST, addrs[c]);
      shiftOut(PIN_MAX_DATA, PIN_MAX_CLK, MSBFIRST, datas[c]);
    }
    digitalWrite(PIN_MAX_LOAD, HIGH);
    interrupts();
    // Keep LOAD HIGH between frames. If LOAD stays LOW, the chip can lose the next frame.
    delayMicroseconds(1);
  }

  void InitMaxChain() {
    pinMode(PIN_MAX_DATA, OUTPUT);
    pinMode(PIN_MAX_CLK, OUTPUT);
    pinMode(PIN_MAX_LOAD, OUTPUT);
    digitalWrite(PIN_MAX_LOAD, HIGH);
    delay(500);
    SendToMaxChain(REG_SHUTDOWN,  0x00);  // Shut down the display during configuration
    SendToMaxChain(REG_DISPTEST,  0x00);  // Set display test to off
    SendToMaxChain(REG_DISPTEST,  0x00);  // Send it a second time for HGSEMI clones
    SendToMaxChain(REG_DECODE,    0x00);  // Set no decode
    SendToMaxChain(REG_INTENSITY, _intensity);
    // SCANLIMIT is 0x05, which is six digits. Only DIG_0 to DIG_5 are wired.
    SendToMaxChain(REG_SCANLIMIT, 0x05);
    memset(_ledFb, 0, sizeof(_ledFb));
    for (uint8_t d = 0; d < 6; d++) SendToMaxChain((uint8_t)(REG_DIGIT0 + d), 0x00);
    SendToMaxChain(REG_SHUTDOWN,  0x01);  // Set normal operation
  }

  // =======================================================================================
  // 74HC165 button chain
  // =======================================================================================
  //
  // ReadButtonsRaw() reads all 160 buttons.
  // One SH/LD pulse loads every chip. Then 16 x ROWS clock pulses move the data out.
  // In out[row], bit n is /BTN_n, which is SW(n+1) on that fin. A value of 1 is pressed.
  // Resistor R(n+1), 4K7, pulls each input to GND. Therefore the buttons are active high.
  // readOrderToRow() corrects the chain direction. A caller does not need to correct it.
  //
  // This function keeps CLK HIGH between reads. The 74HC165 loads its inputs when SH/LD is
  // LOW. It shifts the data on the rising edge of CP. A pulse from HIGH to LOW to HIGH is
  // correct. The datasheet asks for a parked clock during the load.
  //
  // The chain sends one fin at a time. For each fin, U3 comes first, from /BTN_7 to /BTN_0.
  // Then U4 comes, from /BTN_15 to /BTN_8. Then the next fin starts.
  void ReadButtonsRaw(uint16_t *out) {
    digitalWrite(PIN_BTN_SHLD, LOW);        // Load the inputs in parallel
    delayMicroseconds(5);
    digitalWrite(PIN_BTN_SHLD, HIGH);
    delayMicroseconds(5);

    for (uint8_t r = 0; r < ROWS; r++) out[r] = 0;

    for (uint16_t i = 0; i < (uint16_t)16 * ROWS; i++) {
      const uint8_t row = readOrderToRow((uint8_t)(i >> 4));
      const uint8_t k   = (uint8_t)(i & 15);        // Bit position in the fin
      const uint8_t btn = (k < 8) ? (uint8_t)(7 - k) : (uint8_t)(23 - k);
      if (digitalRead(PIN_BTN_DATA)) out[row] |= ((uint16_t)1 << btn);
      digitalWrite(PIN_BTN_CLK, LOW);
      delayMicroseconds(2);
      digitalWrite(PIN_BTN_CLK, HIGH);              // The rising edge shifts the data
      delayMicroseconds(2);
    }
  }

private:
  // MAX7219 registers.
  static constexpr uint8_t REG_DIGIT0    = 0x01;
  static constexpr uint8_t REG_DECODE    = 0x09;
  static constexpr uint8_t REG_INTENSITY = 0x0A;
  static constexpr uint8_t REG_SCANLIMIT = 0x0B;
  static constexpr uint8_t REG_SHUTDOWN  = 0x0C;
  static constexpr uint8_t REG_DISPTEST  = 0x0F;

  // The debounce integrates each bit on its own. A bit must disagree with the accepted
  // state for DEBOUNCE_SAMPLES polls before Update() accepts the change.
  // WARNING: do not debounce the whole word. One noisy input then blocks every button, and
  // it blocks the releases also.
  static constexpr uint8_t  DEBOUNCE_SAMPLES = 4;
  static constexpr uint32_t POLL_MS          = 3;

  // =======================================================================================
  // The held button list
  // =======================================================================================

  void AddToPressedButtons(uint8_t index) {
    if (_pressedCount >= UI_MAX_PRESSED) return;  // Store a maximum of ten held buttons

    _pressed[_pressedCount].realIndex = index;
    _pressed[_pressedCount].type      = buttonTypeOf(index);
    _pressed[_pressedCount].index     = localIndexOf(index);
    _pressedCount++;
  }

  void RemoveFromPressedButtons(uint8_t index) {
    if (_pressedCount == 0) return;

    for (uint8_t i = 0; i < _pressedCount; i++) {
      if (_pressed[i].realIndex == index) {     // Move the remaining entries down by one
        for (uint8_t j = i; j < (uint8_t)(_pressedCount - 1); j++) {
          _pressed[j] = _pressed[j + 1];
        }
        _pressedCount--;
        return;
      }
    }
  }

  // Copies the held buttons into out, but leaves out one button. Returns the count.
  uint8_t CopyHeldExcept(uint8_t index, PressedButton *out) const {
    uint8_t n = 0;
    for (uint8_t i = 0; i < _pressedCount; i++) {
      if (_pressed[i].realIndex == index) continue;
      out[n++] = _pressed[i];
    }
    return n;
  }

  // Returns true if one button is already marked as used, by its panel index.
  bool IsConsumedIndex(uint8_t index) const {
    if (index >= BUTTONS) return false;
    return (_consumed[rowOf(index)] >> columnToBtn(columnOf(index))) & 1;
  }

  // Marks one button as used, by its panel index.
  void MarkConsumedIndex(uint8_t index) {
    if (index >= BUTTONS) return;
    _consumed[rowOf(index)] |= ((uint16_t)1 << columnToBtn(columnOf(index)));
  }

  // Marks each held button of a gesture as used. A used button gives no event on its
  // release, because the gesture already read it. The green button of a length gesture is
  // one example: it must not change the mute state when the operator lifts it.
  void MarkConsumed(const PressedButtons &pressed) {
    for (uint8_t k = 0; k < pressed.count(); k++) {
      const PressedButton *b = pressed.at(k);
      if (b != nullptr) MarkConsumedIndex(b->realIndex);
    }
  }

  // =======================================================================================
  // Press, release and long press
  // =======================================================================================

  void OnButtonPress(uint8_t index) {
    _downAt[index] = millis();
    AddToPressedButtons(index);
  }

  void OnButtonRelease(uint8_t index) {
    const uint8_t  row     = rowOf(index);
    const uint16_t bitMask = (uint16_t)1 << columnToBtn(columnOf(index));

    const bool wasLongPress = (_longPressed[row] & bitMask) != 0;
    const bool wasConsumed  = (_consumed[row]    & bitMask) != 0;
    _longPressed[row] &= (uint16_t)~bitMask;
    _consumed[row]    &= (uint16_t)~bitMask;

    RemoveFromPressedButtons(index);

    // A button that reached long press, and a button that a gesture used, both give no
    // event on their release.
    if (wasLongPress || wasConsumed) return;

    // _pressed now holds only the other buttons.
    const PressedButtons pressed(_pressed, _pressedCount);
    Dispatch(index, false, pressed);
  }

  // Finds each held button that reaches LONG_PRESS_MS and fires its event one time.
  void ScanLongPress(uint32_t now) {
    for (uint8_t row = 0; row < ROWS; row++) {
      if (_stable[row] == 0) continue;
      for (uint8_t btn = 0; btn < COLS; btn++) {
        if (((_stable[row]      >> btn) & 1) == 0) continue;   // Not down
        if (((_longPressed[row] >> btn) & 1) != 0) continue;   // Already fired
        // A button that a gesture already used gives no long press either. Note entry is
        // the case that needs this: the operator holds a step button and plays a chord,
        // which takes longer than LONG_PRESS_MS. Without this line that hold would also
        // fire the long press and act a second time on the same button.
        if (((_consumed[row]    >> btn) & 1) != 0) continue;   // Used by a gesture
        const uint8_t index = indexOf(row, btnToColumn(btn));
        if (now - _downAt[index] < LONG_PRESS_MS) continue;
        _longPressed[row] |= ((uint16_t)1 << btn);

        // The long press runs while the button is still down, so the held list must leave
        // that button out. A handler then sees only the other buttons.
        PressedButton scratch[UI_MAX_PRESSED];
        const uint8_t n = CopyHeldExcept(index, scratch);
        const PressedButtons pressed(scratch, n);
        Dispatch(index, true, pressed);
      }
    }
  }

  // Acts on one button event.
  //   Channel select row — a press selects the channel. A long press changes the mode of
  //     that channel and it selects the channel.
  //   Channel state row — a press enables or disables the output of that channel. This
  //     works on any channel. A long press does nothing.
  //   Step rows — UI sends the event to the machine of the selected channel. With no
  //     channel selected, UI sends nothing.
  void Dispatch(uint8_t index, bool longPress, const PressedButtons &pressed) {
    const ButtonType type  = buttonTypeOf(index);
    const uint8_t    local = localIndexOf(index);

    if (_monitor != nullptr) {
      _monitor->OnButtonEvent(type, local, _selectedChannelIndex, longPress, pressed);
    }
    MarkConsumed(pressed);

    switch (type) {
      case ButtonType::ChannelSelectButton:
        // Hold a green button, then press a yellow button. Each press puts the NEXT
        // machine type on the channel of that yellow button, and it selects the channel.
        // The grid then shows the new machine at once.
        // ⚠️ The press COMMITS the machine. The docs ask for a preview that the release of
        // the green button commits. The human asked for a commit on each press, 2026-12-12.
        // ⚠️ A long press cycles one time too, and it does NOT change the mode. Without
        // that rule a press held past LONG_PRESS_MS would change the mode instead.
        // ❓ No document says which channel acts when the two buttons are in different
        // columns. This code takes the channel of the YELLOW button.
        if (HoldsEditButton(pressed) && _machineCycler != nullptr) {
          _machineCycler->CycleMachine(local);
          SelectChannel(local);
          return;
        }
        if (longPress) ToggleMode(local);
        SelectChannel(local);
        return;

      case ButtonType::ChannelEditButton:
        if (!longPress) ToggleMute(local);
        return;

      case ButtonType::StepButton: {
        Machines::Machine *m = SelectedMachine();
        if (m == nullptr) return;
        if (longPress) m->OnStepButtonLongPressed(local, pressed);
        else           m->OnStepButtonPressed(local, pressed);
        return;
      }
    }
  }

  // =======================================================================================
  // Painting
  // =======================================================================================

  // Gives the step rows to the machine of the selected channel. With no channel selected,
  // the step rows go dark.
  void ApplySelectionChange() {
    if (_selectedChannelIndex == _paintedSelection) return;
    if (_selectedChannelIndex < 0) {
      for (uint8_t s = 0; s < STEPS; s++) SetStepLed(s, COL_OFF);
    } else if (_machines[_selectedChannelIndex] != nullptr) {
      // The new machine paints all 128 step LEDs. A clear is not necessary.
      _machines[_selectedChannelIndex]->Repaint();
    }
    _paintedSelection = _selectedChannelIndex;
  }
  // Row 2 is the green channel state LED. It is green when the output is enabled.
  // Row 1 is the yellow channel select LED. It shows four states.
  //   Edit mode — it blinks between the machine colour and red.
  //   The selected channel in Play mode — it is solid in the machine colour.
  //   A channel that sends a NOTE-ON while another channel is selected — it flashes in
  //   the machine colour for NOTE_FLASH_MICROS. This is the MIDI activity indicator.
  //   Any other channel — it is dark.
  // Row 2 is the green channel state LED. It is green when the output is enabled.
  void PaintControlRows(uint32_t now, uint32_t nowMicros) {
    const bool blinkPhase = ((now / BLINK_MS) & 1UL) != 0UL;

    for (uint8_t i = 0; i < CHANNELS; i++) {
      uint8_t select = COL_OFF;
      uint8_t state  = COL_OFF;

      Machines::Machine *m = _machines[i];
      if (m != nullptr) {
        const Models::Channel *c = m->ChannelData();
        const bool enabled = (c != nullptr && !c->Mute);
        if (enabled) state = COL_GREEN;

        if (m->Mode == Machines::MachineMode::Edit) {
          select = blinkPhase ? (uint8_t)COL_RED : m->Colour();
        } else if (_selectedChannelIndex == (int8_t)i) {
          select = m->Colour();
        } else if (m->NoteFlashActive(nowMicros, NOTE_FLASH_MICROS)) {
          // This channel just sent a note-on, and the operator looks at another channel.
          select = m->Colour();
        }
      }

      if (select != _selectPainted[i]) {
        _selectPainted[i] = select;
        SetChannelSelectLed(i, select);
      }
      if (state != _statePainted[i]) {
        _statePainted[i] = state;
        SetChannelEditLed(i, state);
      }
    }
  }

  void MaxFlushDigit(uint8_t dig) {
    uint8_t regs[ROWS], vals[ROWS];
    for (uint8_t c = 0; c < ROWS; c++) {
      regs[c] = (uint8_t)(REG_DIGIT0 + dig);   // DIG_0 is register 0x01
      vals[c] = _ledFb[c][dig];
    }
    SendToMaxChainPerChip(regs, vals);
  }

  // =======================================================================================
  // Fields
  // =======================================================================================

  UiMonitor         *_monitor       = nullptr;
  MachineCycler     *_machineCycler = nullptr;
  // The clock. _pulseIntervalMicros starts at the 120 BPM value, 60e6 / (120 x 24).
  uint32_t _pulseIntervalMicros = 20833;
  uint32_t _lastPulseMicros     = 0;
  Machines::Machine *_machines[CHANNELS] = {};

  // The frame buffer. Index it as [fin][DIG 0 to 5]. Each value is a SEG bitmask.
  uint8_t _ledFb[ROWS][6] = {};

  // One bit for each digit register that changed since the last flush. Bit d is DIG_d.
  uint8_t _dirtyDigits = 0;
  uint8_t _intensity = 0x04;

  int8_t        _selectedChannelIndex = -1;  // -1 means that no channel is selected
  uint8_t       _pressedCount = 0;
  PressedButton _pressed[UI_MAX_PRESSED] = {};

  uint16_t _stable[ROWS] = {};                // Debounced state. Bit n is /BTN_n
  uint8_t  _settle[ROWS][COLS] = {};
  uint32_t _lastPoll = 0;

  // The time that UI accepted each button as pressed. Indexed by the panel index.
  uint32_t _downAt[BUTTONS] = {};

  // One bit for each button that is held past LONG_PRESS_MS. Bit n is /BTN_n, so this
  // bitmap uses the same bit order as _stable.
  uint16_t _longPressed[ROWS] = {};

  // One bit for each held button that a gesture used. The same bit order again.
  uint16_t _consumed[ROWS] = {};

  // The colour that each control-row LED shows. 0xFF forces a paint.
  uint8_t _selectPainted[CHANNELS] = {};
  uint8_t _statePainted[CHANNELS]  = {};
  int8_t  _paintedSelection = -2;   // -2 forces the first selection paint
};


static_assert(UI::IDX_STEP + UI::STEPS == UI::BUTTONS,
              "the panel index range must be 0 to 159");

#endif
