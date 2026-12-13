#ifndef DrumMachine_h
#define DrumMachine_h

// DrumMachine arranges one channel as 8 drum lanes of 16 columns. The machine colour is
// BLUE. The grid rows are drum voices, not a step line — this is the first machine that
// reads the grid as a 2-D lane map.
//
// The manual: "The drum machine arranges the channel in 8 individual tracks where Note 1
// defines how the track maps to the external midi device. Step 1, 17, 33, 49, 65, 81, 97
// and 113 acts as track edit buttons as well as the first step in each track."
//
// 🔑 **THE LANE HEAD NUMBERS FIX THE MAPPING.** Steps 1, 17, 33 … 113 are the first column
// of each row, so lane L column C is `Steps[L * 16 + C]`, and the 128 steps of a channel map
// exactly onto 8 lanes of 16. The mapping is read from the manual, not chosen.
//
// 🔑 **A LANE'S SETTINGS ARE ITS FIRST STEP'S FIELDS**, confirmed 2026-10-05. The drum
// machine needs no new storage:
//
//   Steps[L*16].Note1    The MIDI note that addresses that drum voice
//   Steps[L*16].Length   ⚠️ THE LANE'S STEP COUNT, not a gate length
//   Steps[L*16].Volume   The note-on velocity of every hit on that lane
//   Steps[L*16].CC1..3   The lane's CC messages
//   Steps[L*16].Trigger  The lane's trigger condition. ⚠️ NOT IMPLEMENTED on any machine
//
// ⚠️⚠️ **`Length` ON A LANE HEAD MEANS SOMETHING ELSE THAN ON EVERY OTHER MACHINE.** Every
// other machine reads `Step.Length` as a gate, in tenths of a step interval. Here the
// machines doc maps the manual's "Set track length - min 1 max 64 steps" onto that same
// field, so on a lane head it is a COUNT OF STEPS.
//
// ⚠️⚠️⚠️ **A LANE CANNOT BE LONGER THAN 16 STEPS, AND THAT IS A STORAGE CONFLICT IN THE
// PLAN, NOT A SHORTCUT.** The documents ask for 1 to 64 steps for each lane, which is 8 × 64
// = 512 step slots. A channel holds 128. The 8 × 16 mapping that the lane head numbers fix
// uses all 128 of them. So pages 2, 3 and 4 of a lane have nowhere to live, and the manual's
// own paging question ("We need some way to page through the pages (1-4) ... TBD") has no
// answer either. This machine therefore clamps a lane to 16 steps.
// ❓ **The human must settle this. It changes the save-file format.**

#include "Machine.h"
#include "../UI.h"
#include "../ChannelHelper.h"
#include "../Scale.h"

namespace Machines {

class DrumMachine : public Machine {
public:
  static const uint8_t MACHINE_COLOUR = COL_BLUE;

  uint8_t Colour() const override { return MACHINE_COLOUR; }

  // The grid. 8 lanes of 16 columns fills the 128 steps of a channel exactly.
  static const uint8_t LANES        = 8;
  static const uint8_t LANE_COLUMNS = 16;

  // The grid colours.
  //   A step that triggers is BLUE, the machine colour.
  //   A step inside the lane length that does not trigger is WHITE.
  //   A step past the lane length is not lit, so the lit part shows the lane length.
  //   The playhead is RED. Each lane has its own playhead column, because each lane has its
  //   own length and they all advance together.
  // ❓ **What a LANE HEAD LED shows is explicitly open** in the machines doc, because a lane
  // head carries two meanings. This machine paints it exactly like any other step, which
  // shows its own trigger state.
  static const uint8_t COL_STEP_INACTIVE = COL_WHITE;
  static const uint8_t COL_STEP_ACTIVE   = COL_BLUE;
  static const uint8_t COL_STEP_PLAYHEAD = COL_RED;

  static const uint8_t PULSES_PER_SIXTEENTH = 6;

  // The gate of one drum hit, in microseconds.
  // ⚠️ **NO DOCUMENT GIVES THIS.** A drum voice needs a trigger rather than a held note, and
  // the lane-head `Length` field is spent on the lane's step count, so there is no gate
  // field left to read. 20 ms is long enough for any synth to latch the note-on.
  static const uint32_t GATE_MICROS = 20000;

  // Eight lanes can fire on one step, and a gate may still be open on the next one.
  static const uint8_t MAX_SOUNDING = 12;

  void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) override {
    _channel = &channel;
    _midi    = &midi;
    _ui      = &ui;

    ChannelHelper::ApplyDrumDefaults(channel);

    Type = Models::MACHINE_DRUM;
    Mode = MachineMode::Play;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) _sounding[i].active = false;
    for (uint8_t i = 0; i < LANES; i++) _laneColumn[i] = 0;
    _pulseInStep = 0;
    _playing     = false;
    Repaint();
  }

  // ---- the clock -------------------------------------------------------------------------

  // 🔑 **`Divider` stays channel-wide on a drum channel**, confirmed 2026-10-05, because it is
  // not one of the per-lane settings. All 8 lanes advance together. Lanes of different
  // lengths still drift against each other, which is polymeter, not polyrhythm.
  void Pulse() override {
    if (_channel == nullptr) return;

    if (_pulseInStep == 0) FireStep();

    _pulseInStep++;
    if (_pulseInStep >= PulsesPerStep()) {
      _pulseInStep = 0;
      for (uint8_t lane = 0; lane < LANES; lane++) {
        uint8_t column = (uint8_t)(LaneColumn(lane) + 1);
        if (column >= LaneLength(lane)) column = 0;
        _laneColumn[lane] = column;
      }
    }
  }

  void Tick(uint32_t nowMicros) override {
    if (_midi == nullptr) return;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (!_sounding[i].active) continue;
      if ((int32_t)(nowMicros - _sounding[i].offAtMicros) < 0) continue;
      _midi->SendNoteOff(_sounding[i].channel, _sounding[i].note);
      _sounding[i].active = false;
    }
  }

  void Reset() override {
    FlushNotes();
    for (uint8_t i = 0; i < LANES; i++) _laneColumn[i] = 0;
    _pulseInStep = 0;
    _playing     = false;
    Repaint();
  }

  void FlushNotes() override {
    if (_midi == nullptr) return;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (!_sounding[i].active) continue;
      _midi->SendNoteOff(_sounding[i].channel, _sounding[i].note);
      _sounding[i].active = false;
    }
  }

  // The step of lane 1, so the serial log has one number to print.
  int16_t PlayingStep() const override {
    if (!_playing) return -1;
    return (int16_t)LaneColumn(0);
  }

  // ---- the lanes -------------------------------------------------------------------------

  // The step index of the head of one lane. Lane 0 is step index 0, which the panel calls
  // STEP 1, and lane 7 is step index 112, which the panel calls STEP 113.
  static uint8_t LaneHeadIndex(uint8_t lane) { return (uint8_t)(lane * LANE_COLUMNS); }

  // True when a step index is the head of a lane.
  static bool IsLaneHead(uint8_t stepIndex) { return (stepIndex % LANE_COLUMNS) == 0; }

  static uint8_t LaneOf(uint8_t stepIndex)   { return (uint8_t)(stepIndex / LANE_COLUMNS); }
  static uint8_t ColumnOf(uint8_t stepIndex) { return (uint8_t)(stepIndex % LANE_COLUMNS); }

  // The count of steps in one lane, 1 to 16. It reads the lane head's Length field.
  // ⚠️ The documents ask for 1 to 64. See the warning at the head of this file.
  uint8_t LaneLength(uint8_t lane) const {
    if (_channel == nullptr || lane >= LANES) return LANE_COLUMNS;
    const uint8_t stored = _channel->Steps[LaneHeadIndex(lane)].Length;
    if (stored == Models::STEP_VALUE_NONE || stored == 0) return LANE_COLUMNS;
    if (stored > LANE_COLUMNS) return LANE_COLUMNS;
    return stored;
  }

  // The column that one lane plays now. Each lane keeps its OWN column and wraps on its own
  // length.
  // 🔑 A single shared counter would not do. A counter that wraps at 16 repeats a column on
  // every lane whose length does not divide 16 — a lane of 5 would play column 1 twice when
  // the shared counter wrapped. Each lane therefore counts for itself.
  uint8_t LaneColumn(uint8_t lane) const {
    if (lane >= LANES) return 0;
    const uint8_t column = _laneColumn[lane];
    return (column >= LaneLength(lane)) ? 0 : column;      // The length may have shrunk
  }

  // The MIDI note that addresses one drum voice.
  uint8_t LaneNote(uint8_t lane) const {
    if (_channel == nullptr || lane >= LANES) return Models::STEP_VALUE_NONE;
    return _channel->Steps[LaneHeadIndex(lane)].Note1;
  }

  // The note-on velocity of one lane. It falls back to the channel volume.
  uint8_t LaneVelocity(uint8_t lane) const {
    if (_channel == nullptr || lane >= LANES) return 0;
    const uint8_t stored = _channel->Steps[LaneHeadIndex(lane)].Volume;
    return (stored == Models::STEP_VALUE_NONE) ? _channel->Volume : stored;
  }

  bool IsPlaying() const { return _playing; }

  // ---- the grid --------------------------------------------------------------------------

  void Run(unsigned long now) override {
    (void)now;
    if (_channel == nullptr || _ui == nullptr) return;

    for (uint8_t lane = 0; lane < LANES; lane++) {
      const uint8_t length = LaneLength(lane);
      const uint8_t head   = LaneHeadIndex(lane);
      const uint8_t column = LaneColumn(lane);

      for (uint8_t c = 0; c < LANE_COLUMNS; c++) {
        const uint8_t s = (uint8_t)(head + c);
        uint8_t colour = COL_OFF;
        if (c < length) {
          colour = _channel->Steps[s].State ? COL_STEP_ACTIVE : COL_STEP_INACTIVE;
          if (_playing && c == column) colour = COL_STEP_PLAYHEAD;
        }
        if (!_repaintAll && colour == _painted[s]) continue;
        _painted[s] = colour;
        _ui->SetStepLed(s, colour);
      }
    }
    _repaintAll = false;
  }

  // The operator released a step button.
  // A plain press toggles the trigger of that step on that lane.
  // Green plus a step sets the LANE LENGTH of the lane that holds that step, which is the
  // lane gesture read across from the sequencer's loop-length gesture.
  // ⚠️ `LastStep` is NOT used on this machine. A lane's length is its own.
  void OnStepButtonPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;
    if (Mode != MachineMode::Edit) return;

    if (!pressed.any()) {
      _channel->Steps[stepIndex].State = !_channel->Steps[stepIndex].State;
      _selectedStepIndex = (int8_t)stepIndex;
      return;
    }

    const PressedButton *otherButtonPressed = pressed.single();
    if (otherButtonPressed == nullptr) return;

    // Set the length of this lane. The column is 0-based, so the count is column + 1.
    if (otherButtonPressed->type == ButtonType::ChannelEditButton) {
      const uint8_t head = LaneHeadIndex(LaneOf(stepIndex));
      _channel->Steps[head].Length = (uint8_t)(ColumnOf(stepIndex) + 1);
      Repaint();
      return;
    }

    // Copy one step. One assignment copies all 16 bytes.
    // ⚠️ A copy ONTO a lane head overwrites that lane's note, length, volume and CCs,
    // because those are the lane-head step's own fields.
    if (otherButtonPressed->type == ButtonType::StepButton) {
      if (otherButtonPressed->index < Models::CHANNEL_STEPS) {
        _channel->Steps[stepIndex] = _channel->Steps[otherButtonPressed->index];
      }
      return;
    }
  }

  // The operator held a step button past the long-press time. That button then gives NO
  // release event, so a handler that does nothing DISCARDS the press.
  //
  // 🔑 **A long press on a LANE HEAD is the documented gesture that opens that lane's
  // settings.** This firmware has no encoders, so there is no editor to open. It prints the
  // lane's settings on the serial port instead, which at least tells the operator that the
  // gesture registered. ⚠️ That is a stand-in, not the specified behaviour.
  //
  // 🔑 **A long press on any OTHER step does the same as a press**, which is the rule the
  // drone machine already needed. Without it, every press the operator holds for 2 seconds
  // while watching an LED is thrown away.
  void OnStepButtonLongPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;
    if (Mode != MachineMode::Edit) return;

    if (IsLaneHead(stepIndex)) {
      PrintLaneSettings(LaneOf(stepIndex));
      return;
    }
    OnStepButtonPressed(stepIndex, pressed);
  }

  // A MIDI key sets the VOICE NOTE of the lane that holds the held step.
  //
  // 🔑 NOTE 1 on a lane head is a device mapping, not a pitch — the main doc says a drum
  // channel ignores play-mode transposition for exactly that reason. So a key writes the
  // lane's voice note, which is the only MIDI note this machine owns. The velocity writes
  // the lane volume. Every key of one hold replaces both, so the last key wins.
  // ❓ **No document gives a note entry gesture for this machine.**
  bool OnNoteEntry(uint8_t stepIndex, uint8_t note, uint8_t velocity,
                   bool firstOfHold) override {
    (void)firstOfHold;
    if (_channel == nullptr || stepIndex >= Models::CHANNEL_STEPS) return false;
    if (note > 127) return false;

    Models::Step &head = _channel->Steps[LaneHeadIndex(LaneOf(stepIndex))];
    head.Note1 = note;
    if (velocity > 0) head.Volume = velocity;

    // The held step becomes a hit, so one gesture both maps the voice and writes a trigger.
    _channel->Steps[stepIndex].State = true;
    _selectedStepIndex = (int8_t)stepIndex;
    return true;
  }

  int8_t SelectedStepIndex() const { return _selectedStepIndex; }

  // Prints one lane. The serial dump and the long-press stand-in both call it.
  void PrintLaneSettings(uint8_t lane) const {
    if (_channel == nullptr || lane >= LANES) return;
    const Models::Step &head = _channel->Steps[LaneHeadIndex(lane)];

    Serial.print(F("  lane "));
    Serial.print(lane + 1);
    Serial.print(F(" (fin row "));
    Serial.print(lane + 3);          // Fin rows 1 and 2 are the two control rows
    Serial.print(F(", STEP "));
    Serial.print(LaneHeadIndex(lane) + 1);
    Serial.print(F("): note="));
    if (head.Note1 == Models::STEP_VALUE_NONE) {
      Serial.print(F("--"));
    } else {
      char name[5];
      Music::NoteName(head.Note1, name);
      // 🔑 Print the number, this firmware's name AND the General MIDI voice name.
      // Ableton Live calls note 36 "C1" and this firmware calls it "C2". The voice name
      // settles which note the lane really holds.
      Serial.print(head.Note1);
      Serial.print(F(" ("));
      Serial.print(name);
      const char *voice = Music::PercussionName(head.Note1);
      if (voice[0] != 0) {
        Serial.print(F(", "));
        Serial.print(voice);
      }
      Serial.print(F(")"));
    }
    Serial.print(F("  length="));
    Serial.print(LaneLength(lane));
    Serial.print(F("  velocity="));
    Serial.print(LaneVelocity(lane));
    Serial.print(F("  cc="));
    PrintLaneCc(head.CC1Parameter, head.CC1Value);
    PrintLaneCc(head.CC2Parameter, head.CC2Value);
    PrintLaneCc(head.CC3Parameter, head.CC3Value);
    Serial.print(F("  pattern "));
    for (uint8_t c = 0; c < LANE_COLUMNS; c++) {
      if (c >= LaneLength(lane))                              Serial.print('_');
      else if (_channel->Steps[LaneHeadIndex(lane) + c].State) Serial.print('1');
      else                                                     Serial.print('.');
    }
    Serial.println();
  }

private:
  struct SoundingNote {
    uint32_t offAtMicros;
    uint8_t  note;
    uint8_t  channel;
    bool     active;
  };

  static void PrintLaneCc(uint8_t number, uint8_t value) {
    if (number == Models::STEP_VALUE_NONE) return;
    Serial.print(number);
    Serial.print('=');
    Serial.print((value == Models::STEP_VALUE_NONE) ? 0 : value);
    Serial.print(' ');
  }

  uint16_t PulsesPerStep() const {
    const uint8_t divider = (_channel->Divider == 0) ? 1 : _channel->Divider;
    return (uint16_t)PULSES_PER_SIXTEENTH * divider;
  }

  // FireStep() plays every lane that has a hit on its current column.
  //
  // ⚠️ **The lane's CC messages go out when that lane reaches its own column 1**, once for
  // each cycle of the lane, whether or not column 1 holds a hit. ❓ **No document gives a
  // send point for a lane CC.** The sequencer sends its per-step CCs on every step, but a
  // lane CC is one value for the whole lane, so repeating it on each hit would fill the DIN
  // port with the same byte.
  void FireStep() {
    _playing = true;
    if (_midi == nullptr || _channel->Mute) return;

    const uint8_t outChannel = _channel->MidiOutChannel;

    for (uint8_t lane = 0; lane < LANES; lane++) {
      const uint8_t column = LaneColumn(lane);
      Models::Step &head   = _channel->Steps[LaneHeadIndex(lane)];

      if (column == 0) {
        if (head.Program != Models::STEP_VALUE_NONE) {
          _midi->SendPC(outChannel, head.Program);
        }
        if (head.CC1Parameter != Models::STEP_VALUE_NONE) {
          _midi->SendCC(outChannel, head.CC1Parameter, CcValue(head.CC1Value));
        }
        if (head.CC2Parameter != Models::STEP_VALUE_NONE) {
          _midi->SendCC(outChannel, head.CC2Parameter, CcValue(head.CC2Value));
        }
        if (head.CC3Parameter != Models::STEP_VALUE_NONE) {
          _midi->SendCC(outChannel, head.CC3Parameter, CcValue(head.CC3Value));
        }
      }

      if (!_channel->Steps[LaneHeadIndex(lane) + column].State) continue;
      StartNote(LaneNote(lane), outChannel, LaneVelocity(lane));
    }
  }

  static uint8_t CcValue(uint8_t value) {
    return (value == Models::STEP_VALUE_NONE) ? 0 : value;
  }

  // Sends one hit and books its note-off. A hit that is already sounding is retriggered,
  // because two lanes may address the same drum voice.
  void StartNote(uint8_t note, uint8_t channel, uint8_t velocity) {
    if (note == Models::STEP_VALUE_NONE || note > 127) return;

    for (uint8_t i = 0; i < MAX_SOUNDING; i++) {
      if (_sounding[i].active) continue;
      _sounding[i].note        = note;
      _sounding[i].channel     = channel;
      _sounding[i].offAtMicros = micros() + GATE_MICROS;
      _sounding[i].active      = true;
      _midi->SendNoteOn(channel, note, velocity);
      MarkNoteOn();
      return;
    }
    // Every slot is busy. The hit is dropped, because a note-on with no booked note-off
    // becomes a hanging note.
  }

  int8_t   _selectedStepIndex = -1;
  uint8_t  _laneColumn[LANES] = {};  // The column each lane plays now
  uint16_t _pulseInStep = 0;
  bool     _playing     = false;

  SoundingNote _sounding[MAX_SOUNDING] = {};
  uint8_t      _painted[Models::CHANNEL_STEPS] = {};
};

}  // machines namespace

#endif
