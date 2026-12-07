#ifndef UI_h
#define UI_h

// UI reads the 160 panel buttons. It also sets the 160 RGB LEDs.
// The panel has 10 fins. Each fin has 16 buttons, 16 RGB LEDs, two 74HC165 and one MAX7219.
// A panel index is row x 16 + column. Column 0 is at the left. Row 0 is slot 1.
// Status: this module compiles. No person has tested it on hardware.
//
// UI is an object. The sketch makes one instance and gives it to each machine.
// A machine then receives the button events that it needs. See UiListener below.

#include <Arduino.h>

// ---- button roles -----------------------------------------------------------------------
// The UI diagram shows this type as BUTTON. This file calls it ButtonType.
enum class ButtonType : uint8_t {
  ChannelSelectButton = 0,
  ChannelEditButton   = 1,
  StepButton          = 2,
};

// One entry in the list of held buttons.
struct PressedButton {
  uint8_t    realIndex;   // Panel index, 0 to 159
  ButtonType type;
  uint8_t    index;       // Role index. 0 to 15 for select and edit. 0 to 127 for step
};

// The panel stores a maximum of ten held buttons. A person has ten fingers.
static const uint8_t UI_MAX_PRESSED = 10;

// This class shows the buttons that the operator holds down.
// UI removes the released button before it calls the listener.
// Therefore the listener sees only the other buttons.
class PressedButtons {
public:
  PressedButtons(const PressedButton *list, uint8_t count) : _list(list), _count(count) {}

  // Returns true if the operator holds down one or more other buttons.
  bool any() const { return _count > 0; }

  // Returns the held button if the operator holds exactly one. If not, returns nullptr.
  const PressedButton *single() const { return _count == 1 ? &_list[0] : nullptr; }

  // The UI diagram gives only any() and single(). The two functions below are additions.
  // They read the same list. Gestures that use three fingers need them.
  uint8_t count() const { return _count; }
  const PressedButton *at(uint8_t i) const { return i < _count ? &_list[i] : nullptr; }

private:
  const PressedButton *_list;
  uint8_t              _count;
};

// ---- colours ----------------------------------------------------------------------------
// Three-bit codes in the order 0bBGR. Both bring-up test sketches use the same code.
// An LED gives seven colours. It cannot give orange.
// One digit-register bit for each SEG line.
// The MAX7219 no-decode order is D7=DP, D6=A, D5=B, and continues to D0=G.
static const uint8_t SEG_BIT[8] = { 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01, 0x80 };

enum Colour : uint8_t {
  COL_OFF = 0, COL_RED = 1, COL_GREEN = 2, COL_YELLOW = 3,
  COL_BLUE = 4, COL_MAGENTA = 5, COL_CYAN = 6, COL_WHITE = 7,
};

// ---- the listener interface --------------------------------------------------------------
// A machine inherits this class and overrides the handlers that it needs.
// Each handler runs when the operator RELEASES the button.
// The held buttons give a gesture its meaning, and that list is complete only when the
// operator lifts the last finger.
//
// WARNING: a UI holds ONE listener. The panel has 16 channels and each channel has its own
// machine, so 16 machines cannot each hold the events at the same time.
// The shell must call SetListener() again when the selected channel changes.
// The machines doc gives the shell this duty. See docs/16-channel-sequencer-machines.md,
// section Input ownership.
class UiListener {
public:
  virtual ~UiListener() {}

  // channelIndex is 0 to 15. pressed holds the other buttons that the operator still holds.
  virtual void OnChannelSelectorButtonPressed(uint8_t channelIndex,
                                              const PressedButtons &pressed) {
    (void)channelIndex; (void)pressed;
  }

  // UI calls this handler only for the edit button of the selected channel.
  virtual void OnChannelEditButtonPressed(uint8_t channelIndex,
                                          const PressedButtons &pressed) {
    (void)channelIndex; (void)pressed;
  }

  // channelIndex is the selected channel. It is -1 until the operator releases a channel
  // select button one time. stepIndex is 0 to 127.
  virtual void OnStepButtonPressed(int8_t channelIndex, uint8_t stepIndex,
                                   const PressedButtons &pressed) {
    (void)channelIndex; (void)stepIndex; (void)pressed;
  }

  // ---- long press, as an event ------------------------------------------------------------
  // UI calls one of these handlers one time, at LONG_PRESS_MS, while the button is still
  // down. The button then emits NO press on its release.
  // An example from the user manual: a long press of the yellow button of channel 1 selects
  // the channel and puts it in programming mode. A second long press leaves that mode.
  // Source: docs/16-channel-sequencer-machines.md, section The generic layer.

  virtual void OnChannelSelectorButtonLongPressed(uint8_t channelIndex,
                                                  const PressedButtons &pressed) {
    (void)channelIndex; (void)pressed;
  }

  virtual void OnChannelEditButtonLongPressed(uint8_t channelIndex,
                                              const PressedButtons &pressed) {
    (void)channelIndex; (void)pressed;
  }

  virtual void OnStepButtonLongPressed(int8_t channelIndex, uint8_t stepIndex,
                                       const PressedButtons &pressed) {
    (void)channelIndex; (void)stepIndex; (void)pressed;
  }
};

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

  // The hold time that makes a press a long press. The machines doc fixes this value.
  // Source: docs/16-channel-sequencer-machines.md, section The generic layer.
  static constexpr uint32_t LONG_PRESS_MS = 3000;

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
    _pressedCount = 0;
    _selectedChannelIndex = -1;
    _lastPoll = millis();

    InitMaxChain();

    // Read the panel into the debounced state. A button that a person holds at boot then
    // gives no false release later. No button must be pressed at power-on.
    // Therefore a set bit here is a fault.
    ReadButtonsRaw(_stable);
  }

  // Update() reads the chain. It then calls OnButtonPress() or OnButtonRelease().
  // Call Update() from loop() each time. It reads the chain one time each POLL_MS.
  void Update() {
    const uint32_t now = millis();
    if (now - _lastPoll < POLL_MS) return;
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

  // =======================================================================================
  // The listener
  // =======================================================================================

  // Gives the button events to one object. Pass nullptr to stop the events.
  void SetListener(UiListener *listener) { _listener = listener; }
  UiListener *Listener() const           { return _listener; }

  // =======================================================================================
  // State
  // =======================================================================================

  uint8_t PressedCount() const         { return _pressedCount; }
  int8_t  SelectedChannelIndex() const { return _selectedChannelIndex; }
  PressedButtons HeldButtons() const   { return PressedButtons(_pressed, _pressedCount); }
  uint16_t RowState(uint8_t row) const  { return row < ROWS ? _stable[row] : 0; }

  bool IsDown(uint8_t index) const {
    if (index >= BUTTONS) return false;
    return (_stable[rowOf(index)] >> columnToBtn(columnOf(index))) & 1;
  }

  // ---- long press as a held modifier ----------------------------------------------------
  // The machines doc asks for the held state as a continuous bitmap, and not as a pair of
  // enter and exit events. These two functions are that bitmap. Read them each pass.
  // Use them for a momentary layer, such as the ALT layer of a step.
  // Use the OnLongPressed handlers for a gesture that acts one time, such as the yellow
  // button that enters programming mode.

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
      if (_ledFb[row][dig[i]] != before) MaxFlushDigit(dig[i]);   // Send only what changes
    }
  }

  void FlushAllLeds() {
    for (uint8_t d = 0; d < 6; d++) MaxFlushDigit(d);
  }

  void ClearAllLeds() {
    memset(_ledFb, 0, sizeof(_ledFb));
    FlushAllLeds();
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
    // SCANLIMIT is 0x05, which is six digits. The UI plan gave 0x07, which is eight.
    // Only DIG_0 to DIG_5 are wired. Eight digits waste 25% of the duty cycle.
    // The row_board_button_test sketch also sets 0x05. The bench validated that sketch.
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
  // The Song Manager firmware and the Drum Sequencer firmware both do the same.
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

  // =======================================================================================
  // Press and release
  // =======================================================================================

  void AddToPressedButtons(uint8_t index) {
    if (_pressedCount >= UI_MAX_PRESSED) return;  // Store a maximum of ten held buttons

    ButtonType type;
    uint8_t    buttonIndex = index;
    if (index < IDX_CHANNEL_EDIT) {
      type = ButtonType::ChannelSelectButton;
    } else if (index < IDX_STEP) {
      type = ButtonType::ChannelEditButton;
      buttonIndex = (uint8_t)(index - IDX_CHANNEL_EDIT);
    } else {
      type = ButtonType::StepButton;
      buttonIndex = (uint8_t)(index - IDX_STEP);
    }

    _pressed[_pressedCount].realIndex = index;
    _pressed[_pressedCount].type      = type;
    _pressed[_pressedCount].index     = buttonIndex;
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

  void OnButtonPress(uint8_t index) {
    _downAt[index] = millis();
    AddToPressedButtons(index);
  }

  void OnButtonRelease(uint8_t index) {
    const uint8_t  row = rowOf(index);
    const uint8_t  bit = columnToBtn(columnOf(index));
    const uint16_t bitMask = (uint16_t)1 << bit;
    const bool     wasLongPress = (_longPressed[row] & bitMask) != 0;
    _longPressed[row] &= (uint16_t)~bitMask;

    RemoveFromPressedButtons(index);

    // A button that reaches long-press emits NO press on its release.
    // The long-press event already consumed it.
    // Source: docs/16-channel-sequencer-machines.md, section The generic layer.
    if (wasLongPress) return;

    // _pressed now holds only the other buttons. The listener gets this list.
    const PressedButtons pressed(_pressed, _pressedCount);

    if (index < IDX_CHANNEL_EDIT) {
      if (_listener) _listener->OnChannelSelectorButtonPressed(index, pressed);
      _selectedChannelIndex = (int8_t)index;
    } else if (index < IDX_STEP) {
      // Call the listener only for the edit button of the selected channel.
      if ((int8_t)(index - IDX_CHANNEL_EDIT) == _selectedChannelIndex) {
        if (_listener)
          _listener->OnChannelEditButtonPressed((uint8_t)_selectedChannelIndex, pressed);
      }
    } else {
      if (_listener)
        _listener->OnStepButtonPressed(_selectedChannelIndex,
                                       (uint8_t)(index - IDX_STEP), pressed);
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

  void MaxFlushDigit(uint8_t dig) {
    uint8_t regs[ROWS], vals[ROWS];
    for (uint8_t c = 0; c < ROWS; c++) {
      regs[c] = (uint8_t)(REG_DIGIT0 + dig);   // DIG_0 is register 0x01
      vals[c] = _ledFb[c][dig];
    }
    SendToMaxChainPerChip(regs, vals);
  }

  UiListener *_listener = nullptr;

  // The frame buffer. Index it as [fin][DIG 0 to 5]. Each value is a SEG bitmask.
  uint8_t _ledFb[ROWS][6] = {};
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

  // Copies the held buttons into out, but leaves out one button.
  // The long-press event then gives `pressed` the same meaning as a release handler: the
  // OTHER buttons. Returns the count.
  uint8_t CopyHeldExcept(uint8_t index, PressedButton *out) const {
    uint8_t n = 0;
    for (uint8_t i = 0; i < _pressedCount; i++) {
      if (_pressed[i].realIndex == index) continue;
      out[n++] = _pressed[i];
    }
    return n;
  }

  // Calls the long-press handler of one button. UI calls this function one time for each
  // press, at LONG_PRESS_MS. The button is still down.
  void FireLongPress(uint8_t index) {
    PressedButton scratch[UI_MAX_PRESSED];
    const uint8_t n = CopyHeldExcept(index, scratch);
    const PressedButtons pressed(scratch, n);

    if (index < IDX_CHANNEL_EDIT) {
      if (_listener) _listener->OnChannelSelectorButtonLongPressed(index, pressed);
      // The manual states that a long press of the yellow button selects the channel.
      // UI sets the selection after the handler runs, which is what the release path
      // does also. Therefore a handler always sees the previous selection.
      _selectedChannelIndex = (int8_t)index;
    } else if (index < IDX_STEP) {
      // UI calls the handler only for the edit button of the selected channel. This is
      // the same rule that the release path uses. No document gives a rule for a long
      // press of the green button.
      if ((int8_t)(index - IDX_CHANNEL_EDIT) == _selectedChannelIndex) {
        if (_listener)
          _listener->OnChannelEditButtonLongPressed((uint8_t)_selectedChannelIndex,
                                                    pressed);
      }
    } else {
      if (_listener)
        _listener->OnStepButtonLongPressed(_selectedChannelIndex,
                                           (uint8_t)(index - IDX_STEP), pressed);
    }
  }

  // Finds each held button that reaches LONG_PRESS_MS and fires its event one time.
  void ScanLongPress(uint32_t now) {
    for (uint8_t row = 0; row < ROWS; row++) {
      if (_stable[row] == 0) continue;
      for (uint8_t btn = 0; btn < COLS; btn++) {
        if (((_stable[row]     >> btn) & 1) == 0) continue;   // Not down
        if (((_longPressed[row] >> btn) & 1) != 0) continue;  // Already fired
        const uint8_t index = indexOf(row, btnToColumn(btn));
        if (now - _downAt[index] < LONG_PRESS_MS) continue;
        _longPressed[row] |= ((uint16_t)1 << btn);
        FireLongPress(index);
      }
    }
  }
};


static_assert(UI::IDX_STEP + UI::STEPS == UI::BUTTONS,
              "the panel index range must be 0 to 159");

#endif
