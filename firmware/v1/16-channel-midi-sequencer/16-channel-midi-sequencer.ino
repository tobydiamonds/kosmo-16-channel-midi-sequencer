// Kosmo 16-channel MIDI sequencer. Teensy 4.1.
//
// UI owns the panel, the selection, the mode, the mute state and the 16 machines.
// This sketch owns the 16 channels and it wires one machine to each one.
// Clock takes 24 PPQN from the CLOCK IN jack, on Teensy pin 15, on the rising edge.
// Send 'j' to run the internal software clock instead, for a bench pass with no jack.
//
// Serial commands at 115200 baud:
//   p  Arm or disarm. On the external clock the transport starts on the next edge
//   u  Pause the transport, keeping the step counters
//   j  Change the clock source between the CLOCK IN jack and the internal clock
//   x  Return every track to step 1
//   [  Tempo down 5 BPM   ]  Tempo up 5 BPM   (the internal clock only)
//   k  MIDI clock out on or off
//   t  Change the machine of the selected channel: sequencer, chord, drone
//   o  Select the next channel, for a bench pass over the serial port
//   9  Bench pattern on the selected channel, and enable its output
//   a  Change the scale of the selected channel, and print the triad it builds
//   5  Bench drum beat on the selected channel, and enable its output
//   6  Bench chords on the selected channel, and enable its output
//   7  Bench drone on the selected channel, and enable its output
//   m  Raw MIDI IN monitor on or off, which prints every byte on DIN IN
//   h  USB host monitor on or off, and print each USB host slot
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
#include "src/machines/ChordMachine.h"
#include "src/machines/DroneMachine.h"
#include "src/machines/DrumMachine.h"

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
// ⚠️ One machine is NOT implemented: the arpeggio.
static Machines::SequencerMachine sequencerMachines[Models::CHANNEL_COUNT];
static Machines::ChordMachine     chordMachines[Models::CHANNEL_COUNT];
static Machines::DroneMachine     droneMachines[Models::CHANNEL_COUNT];
static Machines::DrumMachine      drumMachines[Models::CHANNEL_COUNT];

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
  if (type == Models::MACHINE_CHORD) {
    chordMachines[channelIndex].Create(channels[channelIndex],
                                       Midi::MidiController::Instance(), ui);
    next = &chordMachines[channelIndex];
  } else if (type == Models::MACHINE_DRONE) {
    droneMachines[channelIndex].Create(channels[channelIndex],
                                       Midi::MidiController::Instance(), ui);
    next = &droneMachines[channelIndex];
  } else if (type == Models::MACHINE_DRUM) {
    drumMachines[channelIndex].Create(channels[channelIndex],
                                      Midi::MidiController::Instance(), ui);
    next = &drumMachines[channelIndex];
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
    case Models::MACHINE_CHORD: return "chord";
    case Models::MACHINE_DRONE: return "drone";
    case Models::MACHINE_DRUM:  return "drum";
    default:                    return "sequencer";
  }
}


// The cycle order of the machine types. The documents give sequencer, chord, drone,
// arpeggio and drum, wrapping.
// ⚠️ The arpeggio does not exist, so this cycle has FOUR entries. Add the
// arpeggio to this function when it arrives.
static uint8_t nextMachineType(uint8_t type) {
  switch (type) {
    case Models::MACHINE_SEQUENCER: return Models::MACHINE_CHORD;
    case Models::MACHINE_CHORD:     return Models::MACHINE_DRONE;
    case Models::MACHINE_DRONE:     return Models::MACHINE_DRUM;
    default:                        return Models::MACHINE_SEQUENCER;
  }
}

// MachineSwitcher serves the panel gesture: hold a green button, then press a yellow
// button. UI finds the gesture and calls this class. This class owns the machine objects
// through setMachine(), which UI cannot reach.
class MachineSwitcher : public MachineCycler {
public:
  void CycleMachine(uint8_t channelIndex) override {
    if (channelIndex >= Models::CHANNEL_COUNT) return;
    setMachine(channelIndex, nextMachineType(machineType[channelIndex]));

    // The select LED cannot show the machine on this panel, because slot 1 has no red.
    // Therefore print each change.
    Serial.print(F("channel "));
    Serial.print(channelIndex + 1);
    Serial.print(F(" machine="));
    Serial.println(machineName(machineType[channelIndex]));
  }
};

static MachineSwitcher machineSwitcher;
// Names the three CC numbers that a new drone channel takes. Any other number has no name.
static const char *ccName(uint8_t number) {
  switch (number) {
    case 1:   return " (modulation)";
    case 10:  return " (pan)";
    case 74:  return " (frequency)";
    default:  return "";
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
  Serial.print(F("  source="));
  Serial.print(clock_.IsExternal() ? F("EXTERNAL, the CLOCK IN jack on Teensy pin 15")
                                   : F("INTERNAL software clock, a bench aid"));
  Serial.println();
  if (clock_.IsExternal()) {
    Serial.print(F("  armed="));
    Serial.print(clock_.IsArmed() ? F("yes") : F("no, press 'p' to arm"));
    Serial.print(F("  signal on the jack="));
    Serial.print(clock_.ClockPresent() ? F("yes") : F("NO"));
    Serial.print(F("  measured bpm="));
    if (clock_.MeasuredBpm() == 0) Serial.print(F("(not yet, 24 pulses are needed)"));
    else                           Serial.print(clock_.MeasuredBpm());
    Serial.println();
    Serial.print(F("  edges received="));   Serial.print(clock_.PulsesReceived());
    Serial.print(F("  rejected as phantom=")); Serial.print(clock_.EdgesRejected());
    Serial.print(F("  largest backlog="));  Serial.print(clock_.BacklogHighWater());
    Serial.print(F("  ms since the last edge="));
    Serial.println(clock_.MillisSinceLastPulse());
    // 🔑 The PPQN table. The module assumes 24 PPQN, which the manual specifies. When the
    // measured BPM is not what the source shows, read the source's own number out of this
    // table and it names the PPQN that the wire is really carrying.
    if (clock_.MeasuredIntervalMicros() > 0) {
      Serial.print(F("  measured pulse interval="));
      Serial.print(clock_.MeasuredIntervalMicros());
      Serial.println(F(" us"));
      Serial.println(F("  If the measured bpm is not what your source shows, find your"));
      Serial.println(F("  source's number here. It names the PPQN on the wire:"));
      static const uint8_t ppqnOptions[3] = { 12, 24, 48 };
      for (uint8_t i = 0; i < 3; i++) {
        const uint32_t denom = clock_.MeasuredIntervalMicros() * ppqnOptions[i];
        Serial.print(F("    "));
        Serial.print(ppqnOptions[i]);
        Serial.print(F(" PPQN would mean "));
        Serial.print(denom == 0 ? 0 : (60000000UL / denom));
        Serial.print(F(" BPM"));
        Serial.println((ppqnOptions[i] == Clock::PPQN) ? F("   <- what this module assumes")
                                                       : F(""));
      }
      Serial.println(F("  This module has NO input divider. A source that is not 24 PPQN"));
      Serial.println(F("  also plays every step at the wrong speed, not only the display."));
    }
    if (clock_.PulsesReceived() == 0) {
      Serial.println(F("  NO EDGE HAS EVER ARRIVED. Check these four items:"));
      Serial.println(F("   1. The external source runs and sends 24 PPQN at +5 V."));
      Serial.println(F("   2. The cable reaches the CLOCK IN jack, J21, not CLOCK OUT."));
      Serial.println(F("   3. U12 is fitted. It is the 74HCT14 that conditions the clock."));
      Serial.println(F("   4. Send 'j' to run the internal clock. If that plays, the"));
      Serial.println(F("      firmware is good and the fault is the jack or the board."));
    }
  }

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

  {
    Midi::MidiController &midi = Midi::MidiController::Instance();
    Serial.println(F("--- usb host ---"));
    Serial.print(F("  devices="));
    Serial.print(midi.UsbDeviceCount());
    Serial.print(F(" of "));
    Serial.print(Midi::USB_SLOTS);
    Serial.print(F("  messages read="));
    Serial.print(midi.UsbInMessages());
    Serial.print(F("  monitor="));
    Serial.println(midi.UsbMonitor() ? F("on") : F("off"));
    midi.PrintUsbSlots();
    if (midi.UsbDeviceCount() == 0) {
      Serial.println(F("  No device. Check these, cheapest first:"));
      Serial.println(F("   1. Is the hub powered? A lit device proves the +5 V wire only."));
      Serial.println(F("   2. Are D+ and D- swapped? Swap J20 pad 2 and pad 3. No damage."));
      Serial.println(F("   3. Is GND common between the hub and the host header?"));
      Serial.println(F("   4. Is the device a MIDI class device? Only MIDI class enumerates"));
      Serial.println(F("      into a slot here. A HID-only controller does not."));
    } else {
      Serial.println(F("  A device in a slot proves D+ and D- in both directions."));
      Serial.println(F("  Send 'h' to print each message. USB host feeds no step and no clock."));
    }
  }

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
    Serial.print(ccName(m.ModulatorCcNumber(i)));
    Serial.print(F("  sweeps 0 to "));
    Serial.print(m.ModulatorCcTop(i));
    if (m.ModulatorSpeed(i) == 0) Serial.print(F("   (off, no CC is sent)"));
    else if (m.ModulatorCcNumber(i) == Models::STEP_VALUE_NONE)
      Serial.print(F("   (no CC number, nothing is sent)"));
    Serial.println();
  }
}

// Prints what one chord channel holds. It prints the derived chord of each active step,
// so the bench reads the same notes that the wire carries.
// ⚠️ The four NOTE bytes do not hold four MIDI notes on this machine. NOTE 1 is the root,
// NOTE 2 and NOTE 3 are scale degrees of 1 to 48, and NOTE 4 is 1 to 3 octaves down.
static void dumpChord(uint8_t channelIndex) {
  Models::Channel &c = channels[channelIndex];
  Machines::ChordMachine &m = chordMachines[channelIndex];

  Serial.print(F("channel "));
  Serial.print(channelIndex + 1);
  Serial.print(F("  machine=chord  lastStep="));
  Serial.print(c.LastStep);
  Serial.print(F("  divider="));
  Serial.print(c.Divider);
  Serial.print(F("  volume="));
  Serial.print(c.Volume);
  Serial.print(F("  mode="));
  Serial.print(m.Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
  Serial.print(F("  output="));
  Serial.print(c.Mute ? F("off") : F("on"));
  Serial.print(F("  midi out ch="));
  Serial.println(c.MidiOutChannel);

  Serial.print(F("  scale="));
  Serial.print(Music::Name(c.Scale));
  Serial.print(F(" (index "));
  Serial.print(c.Scale);
  Serial.print(F(", "));
  Serial.print(Music::NotesPerOctave(Music::Mask(c.Scale)));
  Serial.print(F(" notes per octave)   channel gate length="));
  Serial.print(c.Length);
  Serial.println(F(" tenths of a step"));

  // The triad is a major triad snapped into the scale, so every scale gives a real chord.
  // Chromatic passes +4 and +7 through unchanged, which is a major triad.
  {
    const uint16_t mask  = Music::Mask(c.Scale);
    const int16_t  third = Music::Snap(mask, Machines::ChordMachine::TRIAD_SEMITONE_3);
    const int16_t  fifth = Music::Snap(mask, Machines::ChordMachine::TRIAD_SEMITONE_5);
    Serial.print(F("  the triad is root, +"));
    Serial.print(third);
    Serial.print(F(" and +"));
    Serial.print(fifth);
    Serial.print(F(" semitones, which is "));
    Serial.print(triadQuality(third, fifth));
    Serial.println(F(".  Send 'a' to change the scale."));
  }

  Serial.print(F("  playhead="));
  if (m.PlayingStep() < 0) Serial.print(F("stopped"));
  else                     Serial.print(m.PlayingStep() + 1);
  Serial.println();

  uint8_t notes[Machines::ChordMachine::MAX_CHORD_NOTES];
  for (uint8_t s = 0; s < c.LastStep && s < Models::CHANNEL_STEPS; s++) {
    if (!c.Steps[s].State) continue;
    Serial.print(F("  step "));
    Serial.print(s + 1);
    Serial.print(F(": root="));
    printNote(c.Steps[s].Note1);
    Serial.print(F("  degree2="));
    printNote(c.Steps[s].Note2);
    Serial.print(F("  degree3="));
    printNote(c.Steps[s].Note3);
    Serial.print(F("  bass octaves="));
    printNote(c.Steps[s].Note4);
    Serial.print(F("  ->  notes"));
    const uint8_t count = m.BuildChord(s, notes);
    for (uint8_t i = 0; i < count; i++) {
      Serial.print(' ');
      Serial.print(notes[i]);
    }
    if (count == 0) Serial.print(F(" (none, the root is empty)"));
    Serial.println();
  }
}

// Names the quality of a triad from the offset of its third.
static const char *triadQuality(int16_t third, int16_t fifth) {
  if (fifth != 7) return "altered";
  if (third == 4) return "major";
  if (third == 3) return "minor";
  if (third == 5) return "sus4";
  if (third == 2) return "sus2";
  return "other";
}

// Prints the scale of one channel, the triad it builds, and the four scales to choose from.
// The scale is a CHANNEL field, so it applies on every machine. Only the chord machine
// reads it today.
static void printScaleState(uint8_t channelIndex) {
  Models::Channel &c = channels[channelIndex];
  const uint16_t mask  = Music::Mask(c.Scale);
  const int16_t  third = Music::Snap(mask, Machines::ChordMachine::TRIAD_SEMITONE_3);
  const int16_t  fifth = Music::Snap(mask, Machines::ChordMachine::TRIAD_SEMITONE_5);

  Serial.print(F("channel "));
  Serial.print(channelIndex + 1);
  Serial.print(F("  scale="));
  Serial.print(Music::Name(c.Scale));
  Serial.print(F(" (index "));
  Serial.print(c.Scale);
  Serial.print(F(")  "));
  Serial.print(Music::NotesPerOctave(mask));
  Serial.println(F(" notes per octave"));

  Serial.print(F("  the triad is root, +"));
  Serial.print(third);
  Serial.print(F(" and +"));
  Serial.print(fifth);
  Serial.print(F(" semitones, which is "));
  Serial.println(triadQuality(third, fifth));

  Serial.print(F("  a root of 62 gives notes 62, "));
  Serial.print(62 + third);
  Serial.print(F(" and "));
  Serial.println(62 + fifth);

  Serial.println(F("  Press 'a' again for the next scale:"));
  for (uint8_t i = 0; i < Music::SCALE_COUNT; i++) {
    Serial.print((i == c.Scale) ? F("   > ") : F("     "));
    Serial.print(i);
    Serial.print(' ');
    Serial.print(Music::Name(i));
    Serial.print(F("  semitones"));
    for (uint8_t bit = 0; bit < 12; bit++) {
      if (!((Music::SCALE_MASKS[i] >> bit) & 1)) continue;
      Serial.print(' ');
      Serial.print(bit);
    }
    Serial.println();
  }
  if (machineType[channelIndex] != Models::MACHINE_CHORD) {
    Serial.println(F("  NOTE: this channel does not run the chord machine, so nothing"));
    Serial.println(F("  reads the scale yet. The note lock is not implemented."));
  }
}

// Changes the scale of the selected channel to the next one of the four.
static void cycleScale() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  Models::Channel &c = channels[focus];
  c.Scale = (uint8_t)((c.Scale + 1) % Music::SCALE_COUNT);
  printScaleState((uint8_t)focus);
}

// Prints what one drum channel holds: the channel fields and all eight lanes.
// ⚠️ On this machine the 128 steps are 8 lanes of 16, and each lane head's Length, Volume
// and CC bytes are that LANE's settings, not that step's.
static void dumpDrum(uint8_t channelIndex) {
  Models::Channel &c = channels[channelIndex];
  Machines::DrumMachine &m = drumMachines[channelIndex];

  Serial.print(F("channel "));
  Serial.print(channelIndex + 1);
  Serial.print(F("  machine=drum  divider="));
  Serial.print(c.Divider);
  Serial.print(F("  volume="));
  Serial.print(c.Volume);
  Serial.print(F("  mode="));
  Serial.print(m.Mode == Machines::MachineMode::Edit ? F("Edit") : F("Play"));
  Serial.print(F("  output="));
  Serial.print(c.Mute ? F("off") : F("on"));
  Serial.print(F("  midi out ch="));
  Serial.println(c.MidiOutChannel);

  Serial.print(F("  all 8 lanes advance together, because the divider is channel-wide. "));
  Serial.print(Machines::DrumMachine::PULSES_PER_SIXTEENTH * (c.Divider == 0 ? 1 : c.Divider));
  Serial.println(F(" pulses for each step."));
  Serial.println(F("  A lane is 1 to 16 steps. The documents ask for 64, which does not fit"));
  Serial.println(F("  in the 128 steps of a channel. Send 'i' and read the note in the docs."));

  for (uint8_t lane = 0; lane < Machines::DrumMachine::LANES; lane++) {
    m.PrintLaneSettings(lane);
  }
}

// Prints what the machine of the selected channel holds.
static void dumpChannel() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected.")); return; }

  if (machineType[focus] == Models::MACHINE_DRONE) { dumpDrone((uint8_t)focus); return; }
  if (machineType[focus] == Models::MACHINE_CHORD) { dumpChord((uint8_t)focus); return; }
  if (machineType[focus] == Models::MACHINE_DRUM)  { dumpDrum((uint8_t)focus); return; }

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
  if (machineType[focus] == Models::MACHINE_CHORD) {
    Serial.println(F("That channel runs the chord machine. Send '6' instead, or 't' to"));
    Serial.println(F("cycle the channel back to the sequencer machine."));
    Serial.println(F("NOTE 2, NOTE 3 and NOTE 4 are not MIDI notes on the chord machine."));
    return;
  }
  if (machineType[focus] == Models::MACHINE_DRUM) {
    Serial.println(F("That channel runs the drum machine. Send '5' instead, or 't' to"));
    Serial.println(F("cycle the channel back to the sequencer machine."));
    Serial.println(F("The 128 steps are 8 lanes of 16 on the drum machine."));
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
  if (machineType[focus] == Models::MACHINE_CHORD) {
    Serial.println(F("That channel runs the chord machine. Send '6' instead, or 't' to"));
    Serial.println(F("cycle the channel back to the sequencer machine."));
    Serial.println(F("NOTE 2, NOTE 3 and NOTE 4 are not MIDI notes on the chord machine."));
    return;
  }
  if (machineType[focus] == Models::MACHINE_DRUM) {
    Serial.println(F("That channel runs the drum machine. Send '5' instead, or 't' to"));
    Serial.println(F("cycle the channel back to the sequencer machine."));
    Serial.println(F("The 128 steps are 8 lanes of 16 on the drum machine."));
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

// A bench fixture for the chord machine. It puts the chord machine on the selected
// channel, it sets a pentatonic major scale, it writes four chords and it enables the
// output. One step is one quarter note, because the chord divider is 4.
// ⚠️ This is a test fixture. No document specifies it.
//
// 🔑 **IT SETS THE SCALE ON PURPOSE**, so a bench pass proves the scale path and not only
// the default. Pentatonic major holds both +4 and +7, so the triad stays a MAJOR triad,
// the same chord the chromatic default gives. Send 'a' to walk the four scales and hear
// the triad change: pentatonic minor and blues both snap the third down to +3, which is a
// MINOR triad.
static void benchChord() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  setMachine((uint8_t)focus, Models::MACHINE_CHORD);

  Models::Channel &c = channels[focus];
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) ChannelHelper::ResetStep(c.Steps[s]);

  c.LastStep = 16;
  c.Scale    = 1;       // Pentatonic major. Index 1 of the four implemented scales
  c.Divider  = 4;       // One step is one quarter note, which the manual asks for
  c.Length   = 8;       // The gate is 0.8 of a step, so a chord ends before the next one
  c.Mute     = false;

  // Four roots, one for each bar: A3, C4, F3 and G3. Each one takes a bass note one
  // octave below the root. Step 1 also takes one extra note, at scale degree 6.
  const uint8_t roots[4] = { 57, 60, 53, 55 };
  const uint8_t at[4]    = { 0, 4, 8, 12 };
  for (uint8_t i = 0; i < 4; i++) {
    Models::Step &step = c.Steps[at[i]];
    step.State = true;
    step.Note1 = roots[i];          // The root
    step.Note4 = 1;                 // The bass note, one octave below the root
  }
  c.Steps[0].Note2 = 6;             // One extra note, at scale degree 6 above the root

  chordMachines[focus].Repaint();

  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.println(F(": the chord machine, pentatonic major, divider 4."));
  Serial.println(F("Steps 1, 5, 9 and 13 hold roots 57, 60, 53 and 55, each with a bass"));
  Serial.println(F("note one octave down. Step 1 also holds scale degree 6."));
  Serial.println(F("The triad is a major triad snapped into the scale, so the chords are"));
  Serial.println(F("major. Send 'a' for another scale, 'd' to read every derived note."));
  Serial.println(F("The output is on. Press 'p' to play."));
}

// A bench fixture for the drum machine. It puts the drum machine on the selected channel,
// it writes a plain beat on three lanes and it enables the output.
// ⚠️ This is a test fixture. No document specifies it.
// The notes come from ApplyDrumDefaults(), which holds the human's map of 2026-12-13:
// lane 1 is 36 kick, lane 2 is 38 snare, lane 4 is 42 closed hat.
// ⚠️ The external device must answer that map. On General MIDI it listens on channel 10,
// and this fixture does NOT move the channel.
// 🔑 Ableton Live labels note 36 "C1" and this firmware labels it "C2". Read the number.

// Prints one bench lane as the number, this firmware's note name and the voice name.
static void printBenchLane(const __FlashStringHelper *label, uint8_t note) {
  char name[5];
  Music::NoteName(note, name);
  Serial.print(label);
  Serial.print(F("note "));
  Serial.print(note);
  Serial.print(F(" ("));
  Serial.print(name);
  const char *voice = Music::PercussionName(note);
  if (voice[0] != 0) {
    Serial.print(F(", "));
    Serial.print(voice);
  }
  Serial.println(F(")"));
}

static void benchDrum() {
  const int8_t focus = ui.SelectedChannelIndex();
  if (focus < 0) { Serial.println(F("No channel is selected. Press a yellow button.")); return; }

  Models::Channel &c = channels[focus];
  for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) ChannelHelper::ResetStep(c.Steps[s]);

  setMachine((uint8_t)focus, Models::MACHINE_DRUM);     // It writes the eight voice notes

  c.Divider = 1;        // One step is a 16th note
  c.Mute    = false;

  const uint8_t kick  = Machines::DrumMachine::LaneHeadIndex(0);
  const uint8_t snare = Machines::DrumMachine::LaneHeadIndex(1);
  // ⚠️ **THE HAT IS ON LANE 4, NOT LANE 3.** The human's map of 2026-12-13 is one unbroken
  // run, 36 to 47, so lane 3 holds 41, a low floor tom, and lane 4 holds 42, the closed hat.
  // The first map put the closed hat on lane 3.
  const uint8_t hat   = Machines::DrumMachine::LaneHeadIndex(3);

  for (uint8_t col = 0; col < 16; col += 4) c.Steps[kick + col].State = true;
  c.Steps[snare + 4].State  = true;
  c.Steps[snare + 12].State = true;
  for (uint8_t col = 0; col < 16; col += 2) c.Steps[hat + col].State = true;

  drumMachines[focus].Repaint();

  Serial.print(F("channel "));
  Serial.print(focus + 1);
  Serial.println(F(": the drum machine, divider 1, three lanes."));
  // 🔑 **READ THE NOTES BACK FROM THE LANE HEADS. DO NOT PRINT A LITERAL.** An earlier
  // fixture printed note numbers that its own code did not write, and that message made a
  // clean capture look corrupt for a whole round of work.
  printBenchLane(F("Lane 1, columns 1, 5, 9 and 13:  "), c.Steps[kick].Note1);
  printBenchLane(F("Lane 2, columns 5 and 13:        "), c.Steps[snare].Note1);
  printBenchLane(F("Lane 4, every other column:      "), c.Steps[hat].Note1);
  Serial.println(F("Lanes 3, 5, 6, 7 and 8 hold a voice note but no hit."));
  Serial.print(F("The output is on, on MIDI channel "));
  Serial.print(c.MidiOutChannel);
  Serial.println(F(". Send 'd' to read the lanes, 'p' to play."));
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

  // The three CC numbers come from ChannelHelper, which setMachine() applied above.
  // ⚠️ Do not write a CC NUMBER again here. Two sources of one number drift apart.
  // The fixture does override the CC1 sweep top. The default top is 0, which gives no
  // movement at all, and this fixture exists to make movement audible.
  c.Steps[0].CC1Value = 127;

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
  Serial.print(F("  CC1 number "));
  Serial.print(c.Steps[0].CC1Parameter);
  Serial.print(F(" sweeps 0 to "));
  Serial.print(c.Steps[0].CC1Value);
  Serial.println(F(", one cycle for each bar. CC2 and CC3 are off."));
  Serial.println(F("  divider=4, so one bar is 384 pulses, which is 4 quarter notes."));
  Serial.println(F("  To change the notes: hold STEP 1 and play up to four keys."));
  Serial.println(F("  The output is on. Press 'p' to play. The notes start on the first"));
  Serial.println(F("  pulse, and they hold until you press the green button."));
}

static void handleChar(char ch) {
  switch (ch) {
    case 'p':
      if (clock_.IsExternal()) {
        clock_.SetArmed(!clock_.IsArmed());
        if (clock_.IsArmed()) {
          Serial.println(F("Armed. The transport starts on the next edge of the CLOCK IN"));
          Serial.print(F("jack. Signal on the jack now: "));
          Serial.println(clock_.ClockPresent() ? F("yes.") : F("NO. Start your clock."));
        } else {
          Serial.println(F("Disarmed. Every track is back at step 1. Each edge on the"));
          Serial.println(F("jack is counted and dropped. Press 'p' to arm."));
        }
      } else if (clock_.IsRunning()) {
        clock_.Stop();
        Serial.println(F("Transport stopped. Every track is back at step 1."));
      } else {
        clock_.Start();
        Serial.print(F("Transport running at "));
        Serial.print(clock_.Bpm());
        Serial.println(F(" BPM, on the INTERNAL clock."));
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
    case 'j':
      clock_.SetSource(clock_.IsExternal() ? Clock::SOURCE_INTERNAL
                                           : Clock::SOURCE_EXTERNAL);
      Serial.print(F("Clock source is "));
      if (clock_.IsExternal()) {
        Serial.println(F("EXTERNAL, the CLOCK IN jack. The transport starts on"));
        Serial.println(F("the next edge. The [ and ] keys now do nothing."));
      } else {
        Serial.println(F("INTERNAL, the software clock. Press 'p' to play."));
      }
      Serial.println(F("The transport stopped. Every track is back at step 1."));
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
    case 'h': {
      Midi::MidiController &midi = Midi::MidiController::Instance();
      midi.SetUsbMonitor(!midi.UsbMonitor());
      Serial.print(F("The USB host monitor is "));
      Serial.println(midi.UsbMonitor() ? F("on.") : F("off."));
      Serial.print(F("  devices now: "));
      Serial.print(midi.UsbDeviceCount());
      Serial.print(F(" of "));
      Serial.println(Midi::USB_SLOTS);
      midi.PrintUsbSlots();
      Serial.print(F("  messages read since boot: "));
      Serial.println(midi.UsbInMessages());
      if (midi.UsbMonitor()) {
        Serial.println(F("  Every USB host MIDI message now prints."));
        Serial.println(F("  ⚠️ This is diagnostic only. USB host feeds no step and no clock."));
        Serial.println(F("  A slot with a device already proves D+ and D-."));
      }
      break;
    }
    case '5': benchDrum(); break;
    case '6': benchChord(); break;
    case 'a': cycleScale(); break;
    case '7': benchDrone(); break;
    case 't': {
      // Changes the machine of the selected channel. The panel gesture for this is green
      // held plus a press on yellow, and UI does not implement it yet.
      // ⚠️ Only two of the five machines exist, so this command moves between those two.
      // The documented cycle is sequencer, chord, drone, arpeggio, drum.
      const int8_t focus = ui.SelectedChannelIndex();
      if (focus < 0) { Serial.println(F("No channel is selected.")); break; }
      const uint8_t next = nextMachineType(machineType[focus]);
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
      if (next == Models::MACHINE_CHORD) {
        Serial.println(F("  The chord machine KEEPS the step pattern, but NOTE 2, NOTE 3"));
        Serial.println(F("  and NOTE 4 now mean scale degrees and bass octaves, not MIDI"));
        Serial.println(F("  notes. The divider is 4, so one step is a quarter note."));
        Serial.println(F("  Send 'a' to read or change the scale of this channel."));
      }
      if (next == Models::MACHINE_DRONE) {
        Serial.println(F("  The drone takes the step bytes, so the step pattern is gone."));
        Serial.println(F("  Row 1 is the gate. Rows 6, 7 and 8 are the CC speeds."));
      }
      if (next == Models::MACHINE_DRUM) {
        Serial.println(F("  The drum machine KEEPS the step pattern and reads it as 8 lanes"));
        Serial.println(F("  of 16. STEP 1, 17, 33, 49, 65, 81, 97 and 113 are the lane"));
        Serial.println(F("  heads: each one holds its lane's note, length, volume and CCs."));
        Serial.println(F("  Long press a lane head to print its settings. Send '5' for a"));
        Serial.println(F("  bench beat, or 'd' to read all eight lanes."));
      }
      break;
    }
    case 'o': {
      // Selects the next channel from the serial port. Every fixture needs a selected
      // channel, and a bench pass over the serial port cannot press a yellow button.
      const int8_t focus = ui.SelectedChannelIndex();
      const uint8_t next = (focus < 0) ? 0
                                       : (uint8_t)((focus + 1) % Models::CHANNEL_COUNT);
      ui.SelectChannel(next);
      Serial.print(F("selected channel "));
      Serial.print(next + 1);
      Serial.print(F("  machine="));
      Serial.println(machineName(machineType[next]));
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

  ui.SetMachineCycler(&machineSwitcher);

  clock_.Begin(ui, Midi::MidiController::Instance());
  clock_.SetBpm(80);

  Serial.println();
  Serial.println(F("Kosmo 16-channel MIDI sequencer. 16 channels, 16 machines."));
  Serial.println(F("  p=arm/play  u=pause  x=reset  j=clock source  [ ]=tempo  k=midi clock out"));
  Serial.println(F("  9=bench pattern  8=bench chords  7=bench drone  6=bench chords  5=bench drums  t=machine type"));
  Serial.println(F("  m=raw midi in  i=info  s=raw state"));
  Serial.println(F("  d=channel  c=clear LEDs"));
  Serial.println(F("  l=button event log  e=change the mode  a=scale  +/-=intensity"));
  Serial.println();
  Serial.println(F("To hear the sequencer on MIDI OUT 1:"));
  Serial.println(F("  1. Press the yellow button of channel 1, to select it."));
  Serial.println(F("  2. Send '9', which programs four steps and enables the output."));
  Serial.println(F("  3. Start the external clock. The playhead walks the first 16 step LEDs."));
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
  if (clock_.TakeClockLostFlag()) {
    Serial.print(F("CLOCK LOST. No edge on the CLOCK IN jack for "));
    Serial.print(Clock::CLOCK_LOSS_MS);
    Serial.println(F(" ms. The transport stopped and every note is off."));
  }
  ui.Update();         // Buttons, note scheduler, the two control rows, the step grid
  Midi::MidiController::Instance().Update();
}
