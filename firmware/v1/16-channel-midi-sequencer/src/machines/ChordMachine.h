#ifndef ChordMachine_h
#define ChordMachine_h

// ChordMachine is a variant of the sequencer with its focus on chords.
// Each step plays a 3-note triad, up to 2 more notes and one bass note. Six notes at most.
// The machine colour is CYAN. The grid is one line of 128 steps, 8 rows of 16.
//
// The manual: "Variant of the sequencer with focus on playing chords. Each step is a 3 note
// triade with optional 2 additional notes and a single bass note."
//
// ⚠️ **THE GRID IS A READING, NOT A DECISION.** The machines doc records the grid of this
// machine as undefined, and names the sequencer's 128-step line as the obvious reading.
// This machine takes that reading.
//
// 🔑🔑 **THE FOUR NOTE BYTES DO NOT HOLD FOUR MIDI NOTES ON THIS MACHINE.**
//
//   NOTE 1   The ROOT, as a MIDI note. The triad adds a major 3rd and a 5th, each
//            snapped into the scale
//   NOTE 2   The 4th note of the chord, as a scale DEGREE of 1 to 48 above the root
//   NOTE 3   The 5th note of the chord, as a scale DEGREE of 1 to 48 above the root
//   NOTE 4   The BASS note, as a count of 1 to 3 OCTAVES below the root
//
// ⚠️⚠️ **A SWAP FROM THE SEQUENCER REINTERPRETS NOTE 2, NOTE 3 and NOTE 4.** A sequencer
// step holding MIDI note 60 in NOTE 2 becomes degree 60 here, which this machine drops as
// out of range. A sequencer NOTE 2 of 40 is a valid degree and plays an absurdly high note.
// The machine KEEPS the bytes, because clearing them would destroy the sequencer's chord
// on a swap back. ❓ Whether a swap should clear them is NOT decided.
//
// ⚠️ The same hazard is already on record for the display: three of the four NOTE windows
// must not use the letter-plus-octave format on this machine.

#include "Machine.h"
#include "../UI.h"
#include "../Scale.h"
#include "../ChannelHelper.h"

namespace Machines {

class ChordMachine : public Machine {
public:
  // The machine colour, decided 2026-10-06. The manual gave yellow to the sequencer.
  // ⚠️ Cyan is green plus blue on one shared current setting. A bring-up item asks whether
  // it reads apart from blue and from white.
  static const uint8_t MACHINE_COLOUR = COL_CYAN;

  uint8_t Colour() const override { return MACHINE_COLOUR; }

  // The step grid colours, read across from the sequencer machine, because no document
  // says what a chord step LED shows.
  //   A step inside the loop, and not active, is WHITE.
  //   An active step is CYAN, the machine colour.
  //   A step after LastStep is not lit, so the lit part shows the loop length.
  //   The playhead is RED.
  // ⚠️ Cyan is two dies and white is three, the same one-die difference that makes the
  // sequencer's yellow hard to find against white.
  static const uint8_t COL_STEP_INACTIVE = COL_WHITE;
  static const uint8_t COL_STEP_ACTIVE   = COL_CYAN;
  static const uint8_t COL_STEP_PLAYHEAD = COL_RED;

  // The clock gives 24 pulses for each quarter note. A divider of 1 is a 16th note.
  static const uint8_t PULSES_PER_SIXTEENTH = 6;

  // A new active step takes this root. MIDI 57 is A3, the same default the sequencer uses.
  static const uint8_t STEP_DEFAULT_ROOT = 57;

  // The two notes above the root that complete the base triad.
  //
  // 🔑🔑 **THE TRIAD IS A MAJOR TRIAD SNAPPED INTO THE SCALE: +4 and +7 semitones, each
  // moved to the nearest note of the scale, and to the LOWER note on a tie.**
  //
  // The manual gives a degree count for NOTE 2 and NOTE 3 — "the 4th note (1-48) relative
  // to the root and scale" — but for the triad it says only "Scale determines the next 2
  // notes of the base chord". It gives NO degree count there.
  //
  // ⚠️ **A FIRST VERSION OF THIS MACHINE READ THE TRIAD AS SCALE DEGREES 0, 2 and 4. THAT
  // WAS WRONG.** On the chromatic default it played the root plus 2 and plus 4 semitones,
  // so a root of D3 gave notes 62, 64 and 66. The human found it on the bench on
  // 2026-12-13 and named the expected result: a D major, notes 62, 66 and 69.
  // 🔑 Snapping chord tones gives that with NO special case for chromatic, because every
  // note is in the chromatic scale, so +4 and +7 pass through unchanged.
  // It also gives a real triad on each of the other three scales:
  //   Pentatonic Major  0 2 4 7 9    +4 and +7 are both in the scale  -> MAJOR
  //   Pentatonic Minor  0 3 5 7 10   +4 snaps down to 3, +7 is in     -> MINOR
  //   Blues             0 3 5 6 7 10 +4 snaps down to 3, +7 is in     -> MINOR
  static const uint8_t TRIAD_SEMITONE_3 = 4;
  static const uint8_t TRIAD_SEMITONE_5 = 7;

  // The largest scale degree that NOTE 2 and NOTE 3 accept. The manual gives 1 to 48.
  static const uint8_t MAX_EXTRA_DEGREE = 48;

  // The largest bass offset that NOTE 4 accepts, in octaves. The manual gives 1 to 3.
  static const uint8_t MAX_BASS_OCTAVES = 3;

  // Six notes for each step, and a gate longer than one step lets the next step add more.
  static const uint8_t MAX_CHORD_NOTES = 6;
  static const uint8_t MAX_SOUNDING    = 12;

  // The gate length of a channel that holds no LENGTH value, in tenths of one step
  // interval. ⚠️ No document gives this default.
  static const uint8_t DEFAULT_LENGTH_TENTHS = 8;

  void Create(Models::Channel &channel, Midi::MidiController &midi, UI &ui) override {
    _channel = &channel;
    _midi    = &midi;
    _ui      = &ui;

    ChannelHelper::ApplyChordDefaults(channel);

    Type = Models::MACHINE_CHORD;
    Mode = MachineMode::Play;
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) _sounding[i].active = false;
    _stepIndex   = 0;
    _pulseInStep = 0;
    _playStep    = -1;
    Repaint();
  }

  // ---- the clock -------------------------------------------------------------------------

  // Pulse() fires a step on the first pulse of that step, and it moves to the next step
  // after 6 x Divider pulses. The default divider of this machine is 4, so one step is one
  // quarter note.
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
    _stepIndex   = 0;
    _pulseInStep = 0;
    _playStep    = -1;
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

  int16_t PlayingStep() const override { return _playStep; }

  // ---- the chord -------------------------------------------------------------------------

  // BuildChord() writes the MIDI notes of one step and returns the count.
  // out must hold MAX_CHORD_NOTES bytes. The serial dump calls this function too, so the
  // bench reads the same notes that the wire carries.
  //
  // The order is the root, the two triad notes, NOTE 2, NOTE 3, then the bass note.
  // A duplicate note is dropped. Two note-ons of one note share one sound, so the first
  // note-off would cut it short.
  uint8_t BuildChord(uint8_t stepIndex, uint8_t *out) const {
    if (_channel == nullptr || out == nullptr) return 0;
    if (stepIndex >= Models::CHANNEL_STEPS) return 0;

    const Models::Step &step = _channel->Steps[stepIndex];
    const uint8_t none = Models::STEP_VALUE_NONE;

    // No root means no chord. The step still sends its program change and its CCs.
    if (step.Note1 == none || step.Note1 > 127) return 0;

    const uint16_t mask = Music::Mask(_channel->Scale);
    const int16_t  root = (int16_t)step.Note1;
    uint8_t count = 0;

    AddNote(out, count, root);
    AddChordTone(out, count, mask, root, TRIAD_SEMITONE_3);
    AddChordTone(out, count, mask, root, TRIAD_SEMITONE_5);

    // NOTE 2 and NOTE 3 are scale degrees above the root, 1 to 48. A value outside that
    // range is empty or is a MIDI note left by another machine, so it is dropped.
    if (step.Note2 != none && step.Note2 >= 1 && step.Note2 <= MAX_EXTRA_DEGREE) {
      AddDegree(out, count, mask, root, step.Note2);
    }
    if (step.Note3 != none && step.Note3 >= 1 && step.Note3 <= MAX_EXTRA_DEGREE) {
      AddDegree(out, count, mask, root, step.Note3);
    }

    // NOTE 4 is the bass note, 1 to 3 octaves below the root. It is not a scale degree.
    if (step.Note4 != none && step.Note4 >= 1 && step.Note4 <= MAX_BASS_OCTAVES) {
      AddNote(out, count, (int16_t)(root - 12 * (int16_t)step.Note4));
    }

    return count;
  }

  // ---- the grid --------------------------------------------------------------------------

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

  // The operator released a step button.
  // ⚠️ **THE STEP GESTURES ARE READ ACROSS FROM THE SEQUENCER.** The machines doc records
  // the step gestures and the ALT layer of this machine as undefined.
  void OnStepButtonPressed(uint8_t stepIndex, const PressedButtons &pressed) override {
    if (_channel == nullptr) return;
    if (stepIndex >= Models::CHANNEL_STEPS) return;
    if (Mode != MachineMode::Edit) return;

    // Set a step. An active step takes the default root.
    if (!pressed.any()) {
      Models::Step &step = _channel->Steps[stepIndex];
      const bool wasOn = step.State;
      step.State = !wasOn;
      if (!wasOn && step.Note1 == Models::STEP_VALUE_NONE) step.Note1 = STEP_DEFAULT_ROOT;
      _selectedStepIndex = (int8_t)stepIndex;
      return;
    }

    const PressedButton *otherButtonPressed = pressed.single();
    if (otherButtonPressed == nullptr) return;

    // Set the loop length. LastStep is a count, so this line writes stepIndex + 1.
    if (otherButtonPressed->type == ButtonType::ChannelEditButton) {
      _channel->LastStep = (uint8_t)(stepIndex + 1);
      if (_stepIndex >= _channel->LastStep) _stepIndex = 0;
      Repaint();
      return;
    }

    // Copy a step. One assignment copies all 16 bytes.
    if (otherButtonPressed->type == ButtonType::StepButton) {
      if (otherButtonPressed->index < Models::CHANNEL_STEPS) {
        _channel->Steps[stepIndex] = _channel->Steps[otherButtonPressed->index];
      }
      return;
    }
  }

  // The operator holds a step button and strikes a key on the MIDI IN port.
  //
  // 🔑🔑 **THE KEY SETS THE ROOT, AND ONLY THE ROOT.** NOTE 2, NOTE 3 and NOTE 4 are not
  // MIDI notes on this machine, so a second key must not fill them. A chord of four keys
  // would otherwise write degrees 60, 64 and 67, which are nonsense.
  // Every key of one hold therefore REPLACES the root, and the last key wins.
  // ⚠️ That differs from the sequencer, where a second key adds a note to the step.
  // ❓ No document gives a note entry gesture for this machine.
  //
  // The velocity writes the step volume, as on the sequencer. No LENGTH is captured, and
  // the gesture does not filter on MidiInChannel.
  bool OnNoteEntry(uint8_t stepIndex, uint8_t note, uint8_t velocity,
                   bool firstOfHold) override {
    (void)firstOfHold;
    if (_channel == nullptr || stepIndex >= Models::CHANNEL_STEPS) return false;
    if (note > 127) return false;

    Models::Step &step = _channel->Steps[stepIndex];
    step.Note1 = note;
    if (velocity > 0) step.Volume = velocity;
    step.State         = true;
    _selectedStepIndex = (int8_t)stepIndex;
    return true;
  }

  // The step that the encoders edit. A value of -1 means that no step is selected.
  int8_t SelectedStepIndex() const { return _selectedStepIndex; }

private:
  struct SoundingNote {
    uint32_t offAtMicros;
    uint8_t  note;
    uint8_t  channel;
    bool     active;
  };

  // Adds one MIDI note to the chord. It drops a note outside 0 to 127, and a duplicate.
  static void AddNote(uint8_t *out, uint8_t &count, int16_t note) {
    if (count >= MAX_CHORD_NOTES) return;
    if (note < 0 || note > 127) return;
    for (uint8_t i = 0; i < count; i++) if (out[i] == (uint8_t)note) return;
    out[count++] = (uint8_t)note;
  }


  // Adds a chord tone, snapped into the scale. semitones is the offset of that tone in a
  // major triad, so 4 is the third and 7 is the fifth.
  static void AddChordTone(uint8_t *out, uint8_t &count, uint16_t mask, int16_t root,
                           uint8_t semitones) {
    const int16_t offset = Music::Snap(mask, (int16_t)semitones);
    if (offset < 0) return;
    AddNote(out, count, (int16_t)(root + offset));
  }
  // Adds the note that sits one scale degree above the root.
  static void AddDegree(uint8_t *out, uint8_t &count, uint16_t mask, int16_t root,
                        uint16_t degree) {
    const int16_t offset = Music::SemitonesForDegree(mask, degree);
    if (offset < 0) return;
    AddNote(out, count, (int16_t)(root + offset));
  }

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

  // FireStep() plays the chord of the step that the playhead is on.
  // The message order is the program change, then the CCs, then the note-ons.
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

    // A gate that runs over this step swallows the note-ons of this step. The manual states
    // this rule for every machine: "If the length of a step extends into other active
    // steps, these will not produce note-on events."
    if (AnyNoteSounding()) return;

    uint8_t notes[MAX_CHORD_NOTES];
    const uint8_t count = BuildChord(_stepIndex, notes);
    if (count == 0) return;

    const uint8_t velocity = (step.Volume != Models::STEP_VALUE_NONE) ? step.Volume
                                                                      : _channel->Volume;
    const uint32_t gate = GateMicros();

    for (uint8_t i = 0; i < count; i++) StartNote(notes[i], outChannel, velocity, gate);
  }

  static uint8_t CcValue(uint8_t value) {
    return (value == Models::STEP_VALUE_NONE) ? 0 : value;
  }

  bool AnyNoteSounding() const {
    for (uint8_t i = 0; i < MAX_SOUNDING; i++) if (_sounding[i].active) return true;
    return false;
  }

  // The gate time of one chord.
  //
  // 🔑 **THE CHANNEL LENGTH OVERRIDES EVERY STEP LENGTH on this machine**, which is what
  // the manual asks for: "Set the gate length of all steps in the chords. This is a
  // shortcut to set all step lengths in one operation. Changes will be stored on channel
  // level and override the length of any steps."
  // The unit is tenths of one step interval, as on a step. A value of 10 is one whole step.
  // ⚠️ **`Channel.Length` HAS NO DOCUMENTED UNIT.** `ChannelHelper::Reset()` sets it to 16,
  // which reads as a copy of LastStep rather than as a gate. Read as tenths, 16 is 1.6 step
  // intervals, so every chord would swallow the chord after it. `ApplyChordDefaults()`
  // therefore writes a gate value when the field still holds that 16.
  uint32_t GateMicros() const {
    uint8_t tenths = _channel->Length;
    if (tenths == 0 || tenths == Models::STEP_VALUE_NONE) tenths = DEFAULT_LENGTH_TENTHS;
    const uint32_t stepMicros = (uint32_t)PulsesPerStep() * _ui->PulseIntervalMicros();
    uint32_t gate = (stepMicros / 10) * tenths;
    if (gate == 0) gate = 1000;        // Never send a note-on with no gate at all
    return gate;
  }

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
  uint8_t  _stepIndex   = 0;
  uint16_t _pulseInStep = 0;
  int16_t  _playStep    = -1;

  SoundingNote _sounding[MAX_SOUNDING] = {};
  uint8_t      _painted[Models::CHANNEL_STEPS] = {};
};

}  // machines namespace

#endif
