#ifndef PanelTypes_h
#define PanelTypes_h

// The button and colour types of the front panel.
// UI and the machines both use these types. This file includes nothing from either one,
// so a machine does not need UI.h to declare its handlers.

#include <Arduino.h>

// ---- button roles -----------------------------------------------------------------------
// The panel has three rows of buttons. Row 1 selects a channel. Row 2 enables the output
// of a channel. Rows 3 to 10 are the 128 step buttons.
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

// The buttons that the operator holds down. UI removes the released button before it
// calls a handler, so a handler sees only the other buttons.
class PressedButtons {
public:
  PressedButtons(const PressedButton *list, uint8_t count) : _list(list), _count(count) {}

  // Returns true if the operator holds down one or more other buttons.
  bool any() const { return _count > 0; }

  // Returns the held button if the operator holds exactly one. If not, returns nullptr.
  const PressedButton *single() const { return _count == 1 ? &_list[0] : nullptr; }

  uint8_t count() const { return _count; }
  const PressedButton *at(uint8_t i) const { return i < _count ? &_list[i] : nullptr; }

private:
  const PressedButton *_list;
  uint8_t              _count;
};

// ---- colours ----------------------------------------------------------------------------
// Three-bit codes in the order 0bBGR. An LED gives seven colours. It cannot give orange.
// One digit-register bit for each SEG line.
// The MAX7219 no-decode order is D7=DP, D6=A, D5=B, and continues to D0=G.
static const uint8_t SEG_BIT[8] = { 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01, 0x80 };

enum Colour : uint8_t {
  COL_OFF = 0, COL_RED = 1, COL_GREEN = 2, COL_YELLOW = 3,
  COL_BLUE = 4, COL_MAGENTA = 5, COL_CYAN = 6, COL_WHITE = 7,
};

// ---- the machine cycler -----------------------------------------------------------------
// A machine cycler puts the next machine type on one channel. UI calls it for the gesture
// "hold a green button, then press a yellow button".
// UI cannot do this itself. The sketch owns the machine objects, and UI holds pointers to
// them. This interface keeps that ownership and still lets UI drive the gesture.
class MachineCycler {
public:
  virtual ~MachineCycler() {}

  // Puts the next machine type on this channel. channelIndex is 0 to 15.
  // The cycler creates the machine and gives it to UI.
  virtual void CycleMachine(uint8_t channelIndex) = 0;
};

// ---- the monitor ------------------------------------------------------------------------
// A monitor watches every button event. UI calls the monitor and then acts on the event.
// The sketch uses one to print the events on the serial port.
class UiMonitor {
public:
  virtual ~UiMonitor() {}

  // type and index give the button. channelIndex is the selected channel, or -1 for none.
  // longPress is true for a long press. pressed holds the other buttons.
  virtual void OnButtonEvent(ButtonType type, uint8_t index, int8_t channelIndex,
                             bool longPress, const PressedButtons &pressed) {
    (void)type; (void)index; (void)channelIndex; (void)longPress; (void)pressed;
  }
};

#endif
