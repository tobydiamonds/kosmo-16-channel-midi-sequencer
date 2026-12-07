// Kosmo 16-channel MIDI sequencer. Teensy 4.1.
//
// This sketch makes one UI object, one Shell and 16 sequencer machines. The shell owns the
// 16 channels, the focus, the mode and the two control rows. It sends each step event to the
// machine of the focused channel.
//
// This sketch runs steps 2 to 6 of "Your first sequence" in the user manual:
//   2. Hold the yellow button of channel 1 for 3 seconds. The channel select LED then
//      blinks between yellow and red.
//   3. Press the green button of channel 1. The channel state LED then shows green.
//   4. The first 16 step LEDs show white. The sequence length is 16 steps.
//   5. Press a step button. That step LED changes from white to yellow.
//   6. Hold the yellow button of channel 1 again. The channel select LED then shows solid
//      yellow.
// ⚠️ Step 1 and the clock are NOT in this sketch. The human put them out of scope.
//
// ✅ VALIDATED ON HARDWARE 2026-12-07 by the human. Steps 2 to 6 work on the panel.
//
// ✅ All 160 buttons load. The human repaired net /165_SH-LD on 2026-12-07 with patch wires
// from the main board to the 74HC165 chips of slots 5 to 8.
// ⚠️ Two single buttons stay dead: row4 STEP 6 and row7 STEP 9. The other 158 work.
// Source: the human at the bench, 2026-12-07.
//
// Serial commands at 115200 baud:
//   i  Print the state of the UI and the shell
//   s  Print the raw button state of each row
//   d  Print the focused channel: lastStep, mode, and each active step
//   c  Set every LED to off
//   +  Increase the LED intensity
//   -  Decrease the LED intensity
//   u  Give the button events to the raw button harness
//   h  Give the button events back to the shell
//   e  Change the mode of the focused channel between Play and Edit

#include "src/UI.h"
#include "src/MidiController.h"
#include "src/models/Channel.h"
#include "src/machines/SequencerMachine.h"
#include "src/Shell.h"

static UI    ui;
static Shell shell;

// One machine for each channel. The shell holds a pointer to each one.
static Machines::SequencerMachine machines[Models::CHANNEL_COUNT];

// true when the shell owns the button events and the LEDs.
static bool shellOwns = true;

static const char *colourName(uint8_t c) {
  switch (c) {
    case COL_OFF:     return "off";
    case COL_RED:     return "red";
    case COL_GREEN:   return "green";
    case COL_YELLOW:  return "yellow";
    case COL_BLUE:    return "blue";
    case COL_MAGENTA: return "magenta";
    case COL_CYAN:    return "cyan";
    default:          return "white";
  }
}

static const char *typeName(ButtonType t) {
  switch (t) {
    case ButtonType::ChannelSelectButton: return "select";
    case ButtonType::ChannelEditButton:   return "edit";
    default:                              return "step";
  }
}

// Prints the buttons that the operator still holds.
// Hold the green button, then press a step button. The log must then show one step gesture
// with one held edit button. If it does not, you cannot build the gesture layer on it.
static void printHeld(const PressedButtons &pressed) {
  if (!pressed.any()) { Serial.print(F("  held: none")); return; }

  Serial.print(F("  held: "));
  for (uint8_t i = 0; i < pressed.count(); i++) {
    const PressedButton *p = pressed.at(i);
    if (i) Serial.print(F(", "));
    Serial.print(typeName(p->type));
    Serial.print(' ');
    Serial.print(p->index);
  }
  if (pressed.single()) Serial.print(F("   (single)"));
}

// ---- the raw button harness ---------------------------------------------------------------
// This listener tests the button-to-LED map, and nothing else. Press `u` to use it.
// A handler runs when the operator releases a button. No LED can change during a hold.
// Therefore each release moves its own LED to the next colour. The LED keeps that colour.
// You can then release the panel and read a full row.

static uint8_t latch[UI::BUTTONS];

static void advanceLatch(uint8_t index) {
  latch[index] = (uint8_t)((latch[index] + 1) & 7);
  ui.SetLed(index, latch[index]);
  Serial.print(F("  -> "));
  Serial.print(colourName(latch[index]));
}

class HarnessListener : public UiListener {
public:
  void OnChannelSelectorButtonPressed(uint8_t channelIndex,
                                      const PressedButtons &pressed) override {
    Serial.print(F("SELECT  channel "));
    Serial.print(channelIndex + 1);
    printHeld(pressed);
    advanceLatch(UI::indexOf(UI::ROW_CHANNEL_SELECT, channelIndex));
    Serial.println();
  }

  void OnChannelEditButtonPressed(uint8_t channelIndex,
                                  const PressedButtons &pressed) override {
    Serial.print(F("EDIT    channel "));
    Serial.print(channelIndex + 1);
    printHeld(pressed);
    advanceLatch(UI::indexOf(UI::ROW_CHANNEL_EDIT, channelIndex));
    Serial.println();
  }

  void OnStepButtonPressed(int8_t channelIndex, uint8_t stepIndex,
                           const PressedButtons &pressed) override {
    Serial.print(F("STEP    "));
    Serial.print(stepIndex + 1);           // 1 to 128. The user manual uses these numbers
    Serial.print(F(" (row "));
    Serial.print(UI::stepRowOf(stepIndex) + 1);
    Serial.print(F(" col "));
    Serial.print(UI::stepColumnOf(stepIndex) + 1);
    Serial.print(F(")  channel "));
    // The channel index is -1 until the operator releases a channel select button one
    // time. The UI plan specifies this. It is not a defect.
    if (channelIndex < 0) Serial.print(F("none"));
    else                  Serial.print(channelIndex + 1);
    printHeld(pressed);
    advanceLatch((uint8_t)(UI::IDX_STEP + stepIndex));
    Serial.println();
  }

  // UI calls one of these handlers at UI::LONG_PRESS_MS, while the button is still down.
  // That button then gives no release event.

  void OnChannelSelectorButtonLongPressed(uint8_t channelIndex,
                                          const PressedButtons &pressed) override {
    Serial.print(F("LONG SELECT  channel "));
    Serial.print(channelIndex + 1);
    printHeld(pressed);
    Serial.println(F("   (the shell would change the mode)"));
  }

  void OnChannelEditButtonLongPressed(uint8_t channelIndex,
                                      const PressedButtons &pressed) override {
    Serial.print(F("LONG EDIT    channel "));
    Serial.print(channelIndex + 1);
    printHeld(pressed);
    Serial.println();
  }

  void OnStepButtonLongPressed(int8_t channelIndex, uint8_t stepIndex,
                               const PressedButtons &pressed) override {
    (void)channelIndex;
    Serial.print(F("LONG STEP    "));
    Serial.print(stepIndex + 1);
    printHeld(pressed);
    Serial.println(F("   (the machine would open the ALT layer)"));
  }
};

static HarnessListener harness;

// ---- serial ------------------------------------------------------------------------------

static void info() {
  Serial.println(F("--- UI ---"));
  Serial.print(F("  rows="));        Serial.print(UI::ROWS);
  Serial.print(F("  buttons="));     Serial.print(UI::BUTTONS);
  Serial.print(F("  steps="));       Serial.println(UI::STEPS);
  Serial.print(F("  selected channel="));
  if (ui.SelectedChannelIndex() < 0) Serial.println(F("none"));
  else                               Serial.println(ui.SelectedChannelIndex() + 1);
  Serial.print(F("  held="));        Serial.print(ui.PressedCount());
  Serial.print(F("  intensity=0x")); Serial.println(ui.Intensity(), HEX);
  Serial.print(F("  events="));
  Serial.println(shellOwns ? F("shell") : F("raw button harness"));

  Serial.println(F("--- shell ---"));
  for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
    Machines::Machine *m = shell.MachineAt(i);
    if (m == nullptr) continue;
    const bool edit    = (m->Mode == Machines::MachineMode::Edit);
    const bool enabled = (shell.ChannelAt(i).Mute == Models::OnOff::Off);
    if (!edit && !enabled && ui.SelectedChannelIndex() != (int8_t)i) continue;
    Serial.print(F("  channel "));
    Serial.print(i + 1);
    Serial.print(F("  mode="));
    Serial.print(edit ? F("Edit") : F("Play"));
    Serial.print(F("  output="));
    Serial.print(enabled ? F("on") : F("off"));
    Serial.print(F("  lastStep="));
    Serial.print(shell.ChannelAt(i).LastStep);
    if (ui.SelectedChannelIndex() == (int8_t)i) Serial.print(F("   <-- focused"));
    Serial.println();
  }
}

// Press a button, hold it, then send 's'. A held button shows in this static dump.
// There is no capture window to miss. Hold a known good button and a suspect button
// together. Both then show in one reading. A negative result needs that control press.
static void dumpState() {
  Serial.println(F("raw row state. Bit n is /BTN_n. A value of 1 is pressed."));
  for (uint8_t r = 0; r < UI::ROWS; r++) {
    Serial.print(F("  row"));
    Serial.print(r + 1);
    if (r + 1 < 10) Serial.print(' ');
    Serial.print(F("  0x"));
    const uint16_t v = ui.RowState(r);
    for (int8_t s = 12; s >= 0; s -= 4) Serial.print((v >> s) & 0xF, HEX);
    Serial.print(F("   steps, left to right: "));
    for (uint8_t c = 0; c < UI::COLS; c++)
      Serial.print(((v >> UI::columnToBtn(c)) & 1) ? '1' : '.');
    if      (r == UI::ROW_CHANNEL_SELECT) Serial.print(F("  channel select"));
    else if (r == UI::ROW_CHANNEL_EDIT)   Serial.print(F("  channel edit"));
    else { Serial.print(F("  step row ")); Serial.print(r - UI::ROW_FIRST_STEP + 1); }
    if (r == 3 || r == 6) Serial.print(F("   <-- one dead button on this row."));
    Serial.println();
  }
}

// Prints what the machine of the focused channel wrote into its channel.
static void dumpChannel() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected.")); return; }

  Models::Channel &c = shell.ChannelAt((uint8_t)focus);
  Machines::SequencerMachine &m = machines[focus];

  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.print(F("  lastStep="));
  Serial.print(c.LastStep);
  Serial.print(F("  mode="));
  Serial.print(m.Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
  Serial.print(F("  output="));
  Serial.print(c.Mute == Models::OnOff::Off ? F("on") : F("off"));
  Serial.print(F("  selected step="));
  if (m.SelectedStepIndex() < 0) Serial.print(F("none"));
  else                           Serial.print(m.SelectedStepIndex() + 1);
  Serial.println();

  uint8_t active = 0;
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
    if (c.Steps[s].State != Models::OnOff::On) continue;
    active++;
    Serial.print(F("  step "));
    Serial.print(s + 1);
    Serial.print(F("  note1="));
    Serial.print(c.Steps[s].Note1);
    Serial.println();
  }
  if (active == 0) Serial.println(F("  no active step"));
}

static void handleChar(char ch) {
  switch (ch) {
    case 'i': info(); break;
    case 's': dumpState(); break;
    case 'd': dumpChannel(); break;
    case 'c':
      memset(latch, 0, sizeof(latch));
      ui.ClearAllLeds();
      shell.RepaintAll();
      Serial.println(F("Every LED is off."));
      break;
    case 'u':
      shellOwns = false;
      ui.SetListener(&harness);
      Serial.println(F("The raw button harness has the button events and the LEDs."));
      break;
    case 'h':
      shellOwns = true;
      shell.TakeListener();
      shell.RepaintAll();
      Serial.println(F("The shell has the button events and the LEDs."));
      break;
    case 'e': {
      const int8_t focus = ui.SelectedChannelIndex();
      if (focus < 0) { Serial.println(F("No channel is selected.")); break; }
      Machines::Machine *m = shell.MachineAt((uint8_t)focus);
      m->Mode = (m->Mode == Machines::MachineMode::Edit) ? Machines::MachineMode::Play
                                                         : Machines::MachineMode::Edit;
      Serial.print(F("channel "));
      Serial.print(focus + 1);
      Serial.print(F(" mode="));
      Serial.println(m->Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
      break;
    }
    case '+':
      ui.SetIntensity((uint8_t)(ui.Intensity() < 0x0F ? ui.Intensity() + 1 : 0x0F));
      Serial.print(F("intensity=0x")); Serial.println(ui.Intensity(), HEX);
      break;
    case '-':
      // The minimum is 0x01. A value of 0x00 gives a duty cycle of 1/192. The panel then
      // looks dead.
      ui.SetIntensity((uint8_t)(ui.Intensity() > 0x01 ? ui.Intensity() - 1 : 0x01));
      Serial.print(F("intensity=0x")); Serial.println(ui.Intensity(), HEX);
      break;
    default: break;
  }
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) { /* Wait 2 seconds for the host */ }

  memset(latch, 0, sizeof(latch));

  ui.Begin();
  Midi::MidiController::Instance().Begin();
  shell.Begin(ui, Midi::MidiController::Instance());
  for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) shell.AttachMachine(i, machines[i]);

  Serial.println();
  Serial.println(F("Kosmo 16-channel MIDI sequencer. Shell, 16 channels, 16 machines."));
  Serial.println(F("  i=info  s=raw state  d=channel  c=clear the LEDs  +/-=intensity"));
  Serial.println(F("  u=raw button harness  h=shell  e=change the mode"));
  Serial.print(F("  Hold the yellow button of channel 1 for "));
  Serial.print(UI::LONG_PRESS_MS);
  Serial.println(F(" ms to enter programming mode."));
  Serial.println(F("  The channel select LED then blinks between yellow and red."));
  info();

  // No button must be pressed at power-on. Therefore a set bit here is a fault.
  // Name the fault before the operator starts to press buttons.
  bool any = false;
  for (uint8_t r = 0; r < UI::ROWS; r++) if (ui.RowState(r)) any = true;
  if (!any) {
    Serial.println(F("The boot state is clean. No button reads pressed. Press a button."));
  } else {
    Serial.println(F("FAULT: one or more buttons read pressed at boot:"));
    dumpState();
    Serial.println(F("   A row that reads 0xFFFF is a wiring fault, not a switch fault."));
    Serial.println(F("   Check these three items on that fin:"));
    Serial.println(F("   1. J15 pad 12 must have +3.3 V."));
    Serial.println(F("   2. The 74HC165 cascade into that fin must be continuous."));
    Serial.println(F("   3. DATA, CLK and SH/LD must go to Teensy pins 3, 4 and 5."));
  }
}

void loop() {
  while (Serial.available()) handleChar((char)Serial.read());
  ui.Update();
  if (shellOwns) shell.Run(millis());
  Midi::MidiController::Instance().Update();
}
