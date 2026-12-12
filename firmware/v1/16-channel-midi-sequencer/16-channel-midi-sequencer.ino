// Kosmo 16-channel MIDI sequencer. Teensy 4.1.
//
// UI owns the panel, the selection, the mode, the mute state and the 16 machines.
// This sketch owns the 16 channels and it wires one machine to each one.
// Clock is a STUB clock source. It makes the 24 PPQN pulses in software.
//
// Serial commands at 115200 baud:
//   p  Start or stop the transport
//   u  Pause the transport, keeping the step counters
//   x  Return every track to step 1
//   [  Tempo down 5 BPM            ]  Tempo up 5 BPM
//   k  MIDI clock out on or off
//   t  Change the machine of the selected channel between sequencer and drone
//   9  Bench pattern on the selected channel, and enable its output
//   7  Bench drone on the selected channel, and enable its output
//   m  Raw MIDI IN monitor on or off, which prints every byte on DIN IN
//   i  Print the state of the panel, the clock and each channel
//   s  Print the raw button state of each row
//   d  Print the selected channel: lastStep, mode, playhead, and each active step
//   c  Set every LED to off
//   l  Start or stop the button event log
//   e  Change the mode of the selected channel between Play and Edit
//   +  Increase the LED intensity      -  Decrease the LED intensity

#include "src/UI.h"
#include "src/Clock.h"
#include "src/MidiController.h"
#include "src/ChannelHelper.h"
#include "src/models/Channel.h"
#include "src/machines/SequencerMachine.h"
#include "src/machines/DroneMachine.h"

static UI    ui;
static Clock clock_;

// The 16 channels hold the sequence data. A channel outlives its machine.
static Models::Channel channels[Models::CHANNEL_COUNT];

// One machine for each channel. UI holds a pointer to each one.
// Each machine type has its own array of 16 objects. A channel uses one object of the
// array of its machine type. This follows the restructure of 2026-12-08, which gives each
// channel its own machine object.
// ⚠️ The docs ratify 5 stateless singletons instead of 80 objects. The code does not do
// that, and this change does not change it.
// ⚠️ Three machines are NOT implemented: chord, arpeggio and drum.
static Machines::SequencerMachine sequencerMachines[Models::CHANNEL_COUNT];
static Machines::DroneMachine     droneMachines[Models::CHANNEL_COUNT];

// The machine type of each channel. One of the Models::MachineType codes.
static uint8_t machineType[Models::CHANNEL_COUNT] = {};

// Gives one machine type to one channel. It creates the machine and it gives it to UI.
// The machine keeps the mode of the channel, so a swap does not end an edit session.
// ⚠️ The panel gesture for this is green held plus a press on yellow, which cycles the
// five machines. UI does NOT implement that gesture. The serial command 't' is a bench
// fixture that stands in for it. See docs/16-channel-sequencer.md -> Selecting a
// Channel's Machine.
static void setMachine(uint8_t channelIndex, uint8_t type) {
  if (channelIndex >= Models::CHANNEL_COUNT) return;

  Machines::Machine *old = ui.MachineAt(channelIndex);
  Machines::MachineMode mode = Machines::MachineMode::Play;
  if (old != nullptr) {
    mode = old->Mode;
    old->FlushNotes();      // A swap must not leave a note sounding
  }

  Machines::Machine *next = nullptr;
  if (type == Models::MACHINE_DRONE) {
    droneMachines[channelIndex].Create(channels[channelIndex],
                                       Midi::MidiController::Instance(), ui);
    next = &droneMachines[channelIndex];
  } else {
    type = Models::MACHINE_SEQUENCER;
    sequencerMachines[channelIndex].Create(channels[channelIndex],
                                           Midi::MidiController::Instance(), ui);
    next = &sequencerMachines[channelIndex];
  }

  machineType[channelIndex] = type;
  next->Mode = mode;
  ui.AttachMachine(channelIndex, *next);
  ui.RepaintAll();
}

static const char *machineName(uint8_t type) {
  switch (type) {
    case Models::MACHINE_DRONE: return "drone";
    default:                    return "sequencer";
  }
}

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


// Prints one step field. A value of 255 means that the field is empty.
static void printNote(uint8_t value) {
  if (value == Models::STEP_VALUE_NONE) Serial.print(F("--"));
  else                                  Serial.print(value);
}
static const char *typeName(ButtonType t) {
  switch (t) {
    case ButtonType::ChannelSelectButton: return "select";
    case ButtonType::ChannelEditButton:   return "edit";
    default:                              return "step";
  }
}

// ---- the button event log ----------------------------------------------------------------
// Hold the green button, then press a step button. The log must then show one step event
// with one held edit button. If it does not, you cannot build the gesture layer on it.
class EventLog : public UiMonitor {
public:
  void OnButtonEvent(ButtonType type, uint8_t index, int8_t channelIndex,
                     bool longPress, const PressedButtons &pressed) override {
    Serial.print(longPress ? F("LONG  ") : F("PRESS "));
    Serial.print(typeName(type));
    Serial.print(' ');
    Serial.print(index + 1);

    if (type == ButtonType::StepButton) {
      Serial.print(F(" (row "));
      Serial.print(UI::stepRowOf(index) + 1);
      Serial.print(F(" col "));
      Serial.print(UI::stepColumnOf(index) + 1);
      Serial.print(')');
    }

    Serial.print(F("  channel "));
    if (channelIndex < 0) Serial.print(F("none"));
    else                  Serial.print(channelIndex + 1);

    if (!pressed.any()) {
      Serial.print(F("  held: none"));
    } else {
      Serial.print(F("  held: "));
      for (uint8_t i = 0; i < pressed.count(); i++) {
        const PressedButton *p = pressed.at(i);
        if (i) Serial.print(F(", "));
        Serial.print(typeName(p->type));
        Serial.print(' ');
        Serial.print(p->index + 1);
      }
      if (pressed.single()) Serial.print(F("   (single)"));
    }
    Serial.println();
  }
};

static EventLog eventLog;
static bool     logOn = false;

// ---- serial ------------------------------------------------------------------------------

static void info() {
  Serial.println(F("--- clock ---"));
  Serial.print(F("  state="));
  Serial.print(clock_.IsRunning() ? F("running")
                                  : (Midi::MidiController::Instance().IsPaused()
                                         ? F("paused") : F("stopped")));
  Serial.print(F("  bpm="));          Serial.print(clock_.Bpm());
  Serial.print(F("  pulse period=")); Serial.print(clock_.PulsePeriodMicros());
  Serial.println(F(" us"));
  Serial.print(F("  24 PPQN, one step = 6 x divider pulses. A 16th note at "));
  Serial.print(clock_.Bpm());
  Serial.print(F(" BPM is "));
  Serial.print((clock_.PulsePeriodMicros() * 6UL) / 1000UL);
  Serial.println(F(" ms"));
  Serial.print(F("  pulses sent="));  Serial.print(clock_.PulseCount());
  Serial.print(F("  ppqn="));         Serial.print(clock_.PpqnCounter());
  Serial.print(F("  midi clock out=")); Serial.println(clock_.SendsMidiClock() ? F("on")
                                                                              : F("off"));

  Serial.println(F("--- midi in (DIN) ---"));
  Serial.print(F("  baud="));
  Serial.println(Midi::MIDI_BAUD);
  Serial.print(F("  raw bytes read="));
  Serial.print(Midi::MidiController::Instance().RawInBytes());
  Serial.print(F("  note-on messages read="));
  Serial.print(Midi::MidiController::Instance().NoteInTotal());
  Serial.print(F("  dropped="));
  Serial.println(Midi::MidiController::Instance().NoteInOverflows());
  Serial.println(F("  To write notes: hold a step button on a channel in Edit mode, then"));
  Serial.println(F("  strike up to four keys. A fifth note drops the first."));

  Serial.println(F("--- panel ---"));
  Serial.print(F("  rows="));        Serial.print(UI::ROWS);
  Serial.print(F("  buttons="));     Serial.print(UI::BUTTONS);
  Serial.print(F("  steps="));       Serial.println(UI::STEPS);
  Serial.print(F("  selected channel="));
  if (ui.SelectedChannelIndex() < 0) Serial.println(F("none"));
  else                               Serial.println(ui.SelectedChannelIndex() + 1);
  Serial.print(F("  held="));        Serial.print(ui.PressedCount());
  Serial.print(F("  intensity=0x")); Serial.print(ui.Intensity(), HEX);
  Serial.print(F("  event log="));   Serial.println(logOn ? F("on") : F("off"));

  Serial.println(F("--- channels ---"));
  for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
    Machines::Machine *m = ui.MachineAt(i);
    if (m == nullptr) continue;
    const bool edit    = (m->Mode == Machines::MachineMode::Edit);
    const bool enabled = !channels[i].Mute;
    if (!edit && !enabled && ui.SelectedChannelIndex() != (int8_t)i) continue;
    Serial.print(F("  channel "));
    Serial.print(i + 1);
    Serial.print(F("  mode="));
    Serial.print(edit ? F("Edit") : F("Play"));
    Serial.print(F("  output="));
    Serial.print(enabled ? F("on") : F("off"));
    Serial.print(F("  machine="));
    Serial.print(machineName(machineType[i]));
    Serial.print(F("  colour="));
    Serial.print(colourName(m->Colour()));
    Serial.print(F("  lastStep="));
    Serial.print(channels[i].LastStep);
    Serial.print(F("  divider="));
    Serial.print(channels[i].Divider);
    Serial.print(F("  midi out ch="));
    Serial.print(channels[i].MidiOutChannel);
    Serial.print(F("  playhead="));
    if (m->PlayingStep() < 0) Serial.print(F("stopped"));
    else                      Serial.print(m->PlayingStep() + 1);
    if (ui.SelectedChannelIndex() == (int8_t)i) Serial.print(F("   <-- selected"));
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
    else if (r == UI::ROW_CHANNEL_EDIT)   Serial.print(F("  channel state"));
    else { Serial.print(F("  step row ")); Serial.print(r - UI::ROW_FIRST_STEP + 1); }
    if (r == 3 || r == 6) Serial.print(F("   <-- one dead button on this row."));
    Serial.println();
  }
}

// Prints what the drone machine of one channel holds.
// The drone has no steps. It shows the cluster, the gate and the three modulators.
static void dumpDrone(uint8_t channelIndex) {
  Models::Channel      &c = channels[channelIndex];
  Machines::DroneMachine &m = droneMachines[channelIndex];

  Serial.print(F("channel "));
  Serial.print(channelIndex + 1);
  Serial.print(F("  machine=drone  divider="));
  Serial.print(c.Divider);
  Serial.print(F("  volume="));
  Serial.print(c.Volume);
  Serial.print(F("  mode="));
  Serial.print(m.Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
  Serial.print(F("  output="));
  Serial.print(c.Mute ? F("off") : F("on"));
  Serial.print(F("  midi out ch="));
  Serial.println(c.MidiOutChannel);

  Serial.print(F("  cluster notes: "));
  for (uint8_t i = 0; i < Machines::DroneMachine::CLUSTER_NOTES; i++) {
    if (i) Serial.print(' ');
    printNote(m.ClusterNote(i));
  }
  Serial.print(F("   sounding="));
  Serial.println(m.IsSounding() ? F("yes") : F("no"));

  Serial.print(F("  gate row 1 (fin row3): "));
  for (uint8_t s = 0; s < Machines::DroneMachine::GATE_COLUMNS; s++) {
    Serial.print(c.Steps[s].State ? '1' : '.');
  }
  Serial.print(F("   column="));
  if (m.PlayingStep() < 0) Serial.print(F("stopped"));
  else                     Serial.print(m.PlayingStep() + 1);
  Serial.print(F("  one bar = 96 x divider pulses = "));
  Serial.print(96UL * (c.Divider == 0 ? 1 : c.Divider));
  Serial.println(F(" pulses"));

  for (uint8_t i = 0; i < Machines::DroneMachine::MODULATORS; i++) {
    Serial.print(F("  CC"));
    Serial.print(i + 1);
    Serial.print(F(" row "));
    Serial.print(i + 6);
    Serial.print(F(" (fin row"));
    Serial.print(i + 8);
    Serial.print(F("): "));
    for (uint8_t col = 0; col < Machines::DroneMachine::GATE_COLUMNS; col++) {
      Serial.print((col < m.ModulatorSpeed(i)) ? (char)0x31 : (char)0x2E);
    }
    Serial.print(F("  speed="));
    Serial.print(m.ModulatorSpeed(i));
    Serial.print(F(" cycles per bar  cc number="));
    printNote(m.ModulatorCcNumber(i));
    Serial.print(F("  top="));
    Serial.print(m.ModulatorCcTop(i));
    if (m.ModulatorSpeed(i) == 0) Serial.print(F("   (off, no CC is sent)"));
    else if (m.ModulatorCcNumber(i) == Models::STEP_VALUE_NONE)
      Serial.print(F("   (no CC number, nothing is sent)"));
    Serial.println();
  }
}

// Prints what the machine of the selected channel holds.
static void dumpChannel() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected.")); return; }

  if (machineType[focus] == Models::MACHINE_DRONE) { dumpDrone((uint8_t)focus); return; }

  Models::Channel &c = channels[focus];
  Machines::SequencerMachine &m = sequencerMachines[focus];

  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.print(F("  lastStep="));
  Serial.print(c.LastStep);
  Serial.print(F("  divider="));
  Serial.print(c.Divider);
  Serial.print(F("  volume="));
  Serial.print(c.Volume);
  Serial.print(F("  mode="));
  Serial.print(m.Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
  Serial.print(F("  output="));
  Serial.print(c.Mute ? F("off") : F("on"));
  Serial.print(F("  playhead="));
  if (m.PlayingStep() < 0) Serial.print(F("stopped"));
  else                     Serial.print(m.PlayingStep() + 1);
  Serial.print(F("  selected step="));
  if (m.SelectedStepIndex() < 0) Serial.print(F("none"));
  else                           Serial.print(m.SelectedStepIndex() + 1);
  Serial.println();

  uint8_t active = 0;
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
    if (!c.Steps[s].State) continue;
    active++;
    Serial.print(F("  step "));
    Serial.print(s + 1);
    Serial.print(F("  notes="));
    printNote(c.Steps[s].Note1);
    Serial.print(' ');
    printNote(c.Steps[s].Note2);
    Serial.print(' ');
    printNote(c.Steps[s].Note3);
    Serial.print(' ');
    printNote(c.Steps[s].Note4);
    Serial.print(F("  velocity="));
    printNote(c.Steps[s].Volume);
    Serial.print(F("  length="));
    if (c.Steps[s].Length == Models::STEP_VALUE_NONE) Serial.print(F("default"));
    else { Serial.print(c.Steps[s].Length / 10); Serial.print('.');
           Serial.print(c.Steps[s].Length % 10); }
    Serial.println();
  }
  if (active == 0) Serial.println(F("  no active step"));
}

// A bench pattern. It makes every 4th step active on the selected channel and it enables
// the output of that channel. Use it to read the MIDI stream with no panel work.
// ⚠️ This is a test fixture. No document specifies it.
static void benchPattern() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  if (machineType[focus] == Models::MACHINE_DRONE) {
    Serial.println(F("That channel runs the drone machine. Send '7' instead, or 't' to"));
    Serial.println(F("return the channel to the sequencer machine."));
    return;
  }

  Models::Channel &c = channels[focus];
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
    ChannelHelper::ResetStep(c.Steps[s]);
  }
  c.LastStep = 16;
  c.Mute     = false;
  c.Steps[0].State = true;
  c.Steps[0].Note1 = 45;
  c.Steps[0].Length = 49;
  c.Steps[5].State = true;
  c.Steps[5].Note1 = 48;
  c.Steps[5].Length = 39;
  c.Steps[9].State = true;
  c.Steps[9].Note1 = 41;
  c.Steps[9].Length = 39;  
  c.Steps[13].State = true;
  c.Steps[13].Note1 = 43;
  c.Steps[13].Length = 29;  
  sequencerMachines[focus].Repaint();

  // ⚠️ Keep these numbers the same as the four steps above. A stale message here cost one
  // bench session: it named the notes of an older pattern, and the loopback test then read
  // as corrupt data when the bytes on the wire were correct.
  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.print(F(": steps 1, 6, 10 and 14 are active, notes 45, 48, 41, 43, velocity "));
  Serial.print(c.Volume);
  Serial.print(F(", on MIDI channel "));
  Serial.print(c.MidiOutChannel);
  Serial.println(F(". The output is on. Press 'p' to play."));
}

static void benchChordPattern() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  if (machineType[focus] == Models::MACHINE_DRONE) {
    Serial.println(F("That channel runs the drone machine. Send '7' instead, or 't' to"));
    Serial.println(F("return the channel to the sequencer machine."));
    return;
  }

  Models::Channel &c = channels[focus]; 
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) {
    ChannelHelper::ResetStep(c.Steps[s]);
  }  
  c.LastStep = 16;
  c.Mute = false;
  // Index 0: Am7 (A3, C4, E4, G4)
  c.Steps[0].State = true;
  c.Steps[0].Note1 = 57;
  c.Steps[0].Note2 = 60;
  c.Steps[0].Note3 = 64;
  c.Steps[0].Note4 = 67;
  c.Steps[0].Length = 49;
  
  // Index 5: Cmaj7 (C4, E4, G4, B4)
  c.Steps[5].State = true;
  c.Steps[5].Note1 = 60;
  c.Steps[5].Note2 = 64;
  c.Steps[5].Note3 = 67;
  c.Steps[5].Note4 = 71;

  // Index 9: Fmaj7 (F3, A3, C4, E4)
  c.Steps[9].State = true;
  c.Steps[9].Note1 = 53;
  c.Steps[9].Note2 = 57;
  c.Steps[9].Note3 = 60;
  c.Steps[9].Note4 = 64;
  c.Steps[9].Length = 39;

  // Index 13: G7 (G3, B3, D4, F4)
  c.Steps[13].State = true;
  c.Steps[13].Note1 = 55;
  c.Steps[13].Note2 = 59;
  c.Steps[13].Note3 = 62;
  c.Steps[13].Note4 = 65;


  sequencerMachines[focus].Repaint();
}

// A bench fixture for the drone machine. It puts the drone machine on the selected
// channel, it sets a four-note cluster, it leaves the gate on all 16 columns and it sets
// one modulator. It also enables the output of that channel.
// The result is one sustained chord plus a slow CC1 sweep.
// ⚠️ This is a test fixture. No document specifies it.
static void benchDrone() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  setMachine((uint8_t)focus, Models::MACHINE_DRONE);

  Models::Channel &c = channels[focus];

  // Am7, which is A3, C4, E4 and G4. The four notes sound together.
  c.Steps[0].Note1 = 57;
  c.Steps[0].Note2 = 60;
  c.Steps[0].Note3 = 64;
  c.Steps[0].Note4 = 67;

  // CC1 is the modulation wheel, number 1. The sweep runs from 0 up to 127.
  c.Steps[0].CC1Parameter = 1;
  c.Steps[0].CC1Value     = 127;

  // Row 6, column 1 only. That is one cycle for each bar, which is the slowest sweep.
  for (uint8_t i = 0; i < 16; i++) {
    c.Steps[Machines::DroneMachine::ROW_CC1 * 16 + i].State = (i == 0);
  }

  c.Divider = 4;        // One bar is 96 x 4 = 384 pulses, which is four quarter notes
  c.Mute    = false;

  droneMachines[focus].Repaint();

  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.println(F(" runs the drone machine."));
  Serial.println(F("  cluster notes 57, 60, 64, 67. The gate is on for all 16 columns."));
  Serial.println(F("  CC1 number 1 sweeps 0 to 127, one cycle for each bar."));
  Serial.println(F("  divider=4, so one bar is 384 pulses, which is 4 quarter notes."));
  Serial.println(F("  The output is on. Press 'p' to play. The notes start on the first"));
  Serial.println(F("  pulse, and they hold until you press the green button."));
}

static void handleChar(char ch) {
  switch (ch) {
    case 'p':
      if (clock_.IsRunning()) {
        clock_.Stop();
        Serial.println(F("Transport stopped. Every track is back at step 1."));
      } else {
        clock_.Start();
        Serial.print(F("Transport running at "));
        Serial.print(clock_.Bpm());
        Serial.println(F(" BPM."));
      }
      break;
    case 'u':
      clock_.Pause();
      Serial.println(F("Transport paused. The step counters stay."));
      break;
    case 'x':
      ui.ResetSequences();
      Serial.println(F("Every track is back at step 1."));
      break;
    case '[':
      clock_.SetBpm((uint16_t)(clock_.Bpm() > 25 ? clock_.Bpm() - 5 : 20));
      Serial.print(F("bpm=")); Serial.println(clock_.Bpm());
      break;
    case ']':
      clock_.SetBpm((uint16_t)(clock_.Bpm() + 5));
      Serial.print(F("bpm=")); Serial.println(clock_.Bpm());
      break;
    case 'k':
      clock_.SetSendMidiClock(!clock_.SendsMidiClock());
      Serial.print(F("MIDI clock out is "));
      Serial.println(clock_.SendsMidiClock() ? F("on.") : F("off. Notes only."));
      break;
    case 'm': {
      Midi::MidiController &midi = Midi::MidiController::Instance();
      midi.SetRawMonitor(!midi.RawMonitor());
      Serial.print(F("The raw MIDI IN monitor is "));
      Serial.println(midi.RawMonitor() ? F("on.") : F("off."));
      if (midi.RawMonitor()) {
        Serial.println(F("  Every byte on DIN IN now prints as hex."));
        Serial.println(F("  Play a key. Many keyboards also send FE every 300 ms with no"));
        Serial.println(F("  key pressed, which alone proves the input chain works."));
      }
      break;
    }
    case '7': benchDrone(); break;
    case 't': {
      // Changes the machine of the selected channel. The panel gesture for this is green
      // held plus a press on yellow, and UI does not implement it yet.
      // ⚠️ Only two of the five machines exist, so this command moves between those two.
      // The documented cycle is sequencer, chord, drone, arpeggio, drum.
      const int8_t focus = ui.SelectedChannelIndex();
      if (focus < 0) { Serial.println(F("No channel is selected.")); break; }
      const uint8_t next = (machineType[focus] == Models::MACHINE_SEQUENCER)
                               ? Models::MACHINE_DRONE : Models::MACHINE_SEQUENCER;
      setMachine((uint8_t)focus, next);
      Serial.print(F("channel "));
      Serial.print(focus + 1);
      Serial.print(F(" machine="));
      Serial.println(machineName(machineType[focus]));
      // ⚠️ The select LED cannot show which machine is on a channel. Slot 1 has no red,
      // so the sequencer yellow and the drone green both read as green on that row.
      Serial.println(F("  WARNING: the select LED cannot tell you the machine. Slot 1 has"));
      Serial.println(F("  no red, so sequencer yellow and drone green both read as green."));
      Serial.println(F("  Send 'i' to read the machine of every channel."));
      if (next == Models::MACHINE_DRONE) {
        Serial.println(F("  The drone takes the step bytes, so the step pattern is gone."));
        Serial.println(F("  Row 1 is the gate. Rows 6, 7 and 8 are the CC speeds."));
      }
      break;
    }
    case '9': benchPattern(); break;
    case '8': benchChordPattern(); break;
    case 'i': info(); break;
    case 's': dumpState(); break;
    case 'd': dumpChannel(); break;
    case 'c':
      ui.ClearAllLeds();
      ui.RepaintAll();
      Serial.println(F("Every LED is off."));
      break;
    case 'l':
      logOn = !logOn;
      ui.SetMonitor(logOn ? &eventLog : nullptr);
      Serial.print(F("The button event log is "));
      Serial.println(logOn ? F("on.") : F("off."));
      break;
    case 'e': {
      const int8_t focus = ui.SelectedChannelIndex();
      if (focus < 0) { Serial.println(F("No channel is selected.")); break; }
      ui.ToggleMode((uint8_t)focus);
      Serial.print(F("channel "));
      Serial.print(focus + 1);
      Serial.print(F(" mode="));
      Serial.println(ui.MachineAt((uint8_t)focus)->Mode == Machines::MachineMode::Edit
                         ? F("Edit") : F("Play"));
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

  ChannelHelper::ResetAll(channels);

  ui.Begin();
  Midi::MidiController::Instance().Begin();

  for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) {
    setMachine(i, Models::MACHINE_SEQUENCER);
  }

  clock_.Begin(ui, Midi::MidiController::Instance());
  clock_.SetBpm(80);

  Serial.println();
  Serial.println(F("Kosmo 16-channel MIDI sequencer. 16 channels, 16 machines."));
  Serial.println(F("  p=play/stop  u=pause  x=reset  [ ]=tempo  k=midi clock out"));
  Serial.println(F("  9=bench pattern  8=bench chords  7=bench drone  t=machine type"));
  Serial.println(F("  m=raw midi in  i=info  s=raw state"));
  Serial.println(F("  d=channel  c=clear LEDs"));
  Serial.println(F("  l=button event log  e=change the mode  +/-=intensity"));
  Serial.println();
  Serial.println(F("To hear the sequencer on MIDI OUT 1:"));
  Serial.println(F("  1. Press the yellow button of channel 1, to select it."));
  Serial.println(F("  2. Send '9', which programs four steps and enables the output."));
  Serial.println(F("  3. Send 'p' to play. The playhead walks the first 16 step LEDs."));
  Serial.println(F("  Or program it by hand: long press yellow for 2000 ms to enter"));
  Serial.println(F("  programming mode, press green to enable, then press step buttons."));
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
  clock_.Update();     // Sends the due pulses. Each one reaches all 16 machines
  ui.Update();         // Buttons, note scheduler, the two control rows, the step grid
  Midi::MidiController::Instance().Update();
}
