#ifndef ChannelHelper_h
#define ChannelHelper_h

// ChannelHelper sets a Channel and a Step to their default values.
// The model structs hold data only. Every function that writes a default value is here.

#include <Arduino.h>
#include "models/Channel.h"
#include "models/Step.h"

class ChannelHelper {
public:
  // The first note of the drone cluster on a new drone channel. MIDI 57 is A3.
  static const uint8_t DRONE_DEFAULT_NOTE_1 = 57;

  // The three CC numbers of a new drone channel, and the top of each sweep.
  // The human chose these three numbers on 2026-12-12.
  //   CC1 number 1 is modulation.
  //   CC2 number 74 is filter frequency, which many synths label brightness.
  //   CC3 number 10 is pan, and 64 is the centre.
  // The three values below are the human's choice of 2026-12-12: 0, 0 and 64.
  // ⚠️⚠️ **THESE VALUES AND THE DOCUMENTED SWEEP DISAGREE, AND THE DISAGREEMENT IS NOT
  // RESOLVED.** Both documents define the modulator as a sine that sweeps the CC "from 0
  // up to the value set on that CC's encoder", so the value is the TOP of the sweep.
  //   A top of 0 produces NO MOVEMENT. So CC1 and CC2 send one value of 0 and then nothing,
  //   whatever the bar on their row says.
  //   A top of 64 on pan sweeps from hard left to the centre. It does not rest at centre.
  // Read as RESTING values, which is what 0, 0 and 64 are on a synth, these three numbers
  // make sense at once. That reading needs the bar to be a DEPTH around the value, and it
  // is not what either document says.
  // ❓ The human must settle which model the value follows. The code follows the documents.
  static const uint8_t DRONE_DEFAULT_CC1       = 1;
  static const uint8_t DRONE_DEFAULT_CC1_VALUE = 0;
  static const uint8_t DRONE_DEFAULT_CC2       = 74;
  static const uint8_t DRONE_DEFAULT_CC2_VALUE = 0;
  static const uint8_t DRONE_DEFAULT_CC3       = 10;
  static const uint8_t DRONE_DEFAULT_CC3_VALUE = 64;

  // Sets one step to empty. The step is not active and it holds no value.
  static void ResetStep(Models::Step &step) {
    step.State        = false;
    step.Note1        = Models::STEP_VALUE_NONE;
    step.Note2        = Models::STEP_VALUE_NONE;
    step.Note3        = Models::STEP_VALUE_NONE;
    step.Note4        = Models::STEP_VALUE_NONE;
    step.Length       = Models::STEP_VALUE_NONE;
    step.Volume       = Models::STEP_VALUE_NONE;
    step.CC1Parameter = Models::STEP_VALUE_NONE;
    step.CC1Value     = Models::STEP_VALUE_NONE;
    step.CC2Parameter = Models::STEP_VALUE_NONE;
    step.CC2Value     = Models::STEP_VALUE_NONE;
    step.CC3Parameter = Models::STEP_VALUE_NONE;
    step.CC3Value     = Models::STEP_VALUE_NONE;
    step.Envelope     = Models::ENV_GAT;
    step.Program      = Models::STEP_VALUE_NONE;
    step.Trigger      = Models::STEP_VALUE_NONE;
  }

  // Sets one channel to its default values. Every step becomes empty.
  // channelIndex is 0 to 15. It sets the two MIDI channels, which are 1 to 16.
  // A new channel has 16 steps in its loop and it sends no MIDI output.
  // Volume is the MIDI velocity of a note, 0 to 127. A value of 103 shows as 80 on the
  // 2-digit panel window, which is the value on the panel artwork.
  // WARNING: a velocity of 0 is a note-off on the wire, so 0 would make a channel silent.
  static void Reset(Models::Channel &channel, uint8_t channelIndex) {
    for (uint8_t s = 0; s < Models::CHANNEL_STEPS; s++) ResetStep(channel.Steps[s]);

    channel.LastStep       = 16;
    channel.Divider        = 1;
    channel.Length         = 16;
    channel.Volume         = 103;
    channel.Scale          = 0;
    channel.Mute           = true;
    channel.MidiInChannel  = (uint8_t)(channelIndex + 1);
    channel.MidiOutChannel = (uint8_t)(channelIndex + 1);
  }

  // ---- the drone machine ----------------------------------------------------------
  // Sets the drone defaults on one channel. The drone machine calls this function
  // from Create(), because the panel creates a machine on a channel that held another
  // machine before.
  // The drone reads the 128 step bytes as its own map:
  //   Row 1, steps 1 to 16    the gate pattern. The default is all 16 columns on
  //   Rows 2 to 5             not used. They stay dark
  //   Row 6, steps 81 to 96   the CC1 modulation speed, as a bar. The default is 0
  //   Row 7, steps 97 to 112  the CC2 modulation speed
  //   Row 8, steps 113 to 128 the CC3 modulation speed
  // The four cluster notes and the three CC numbers are CHANNEL values, and the drone
  // keeps them in the note and CC bytes of step 1. The notes and the CC values survive a
  // second create. Only the step rows are reset.
  // WARNING: this function writes the step data. A swap to the drone machine therefore
  // discards the step pattern of the machine that ran before.
  // The notes stay, so a swap away and back keeps the cluster.
  // DRONE_DEFAULT_NOTE_1 is the same A3 that an active sequencer step takes.
  // The drone has no document for this default. Without one note the channel is silent.
  static void ApplyDroneDefaults(Models::Channel &channel) {
    Models::Step &first = channel.Steps[0];
    const uint8_t none = Models::STEP_VALUE_NONE;
    const bool noNotes = (first.Note1 == none && first.Note2 == none &&
                          first.Note3 == none && first.Note4 == none);
    if (noNotes) first.Note1 = DRONE_DEFAULT_NOTE_1;

    // The three CC numbers and their sweep tops. Each one is written only when it is
    // empty, so a value that the operator set survives a second create.
    if (first.CC1Parameter == none) first.CC1Parameter = DRONE_DEFAULT_CC1;
    if (first.CC1Value     == none) first.CC1Value     = DRONE_DEFAULT_CC1_VALUE;
    if (first.CC2Parameter == none) first.CC2Parameter = DRONE_DEFAULT_CC2;
    if (first.CC2Value     == none) first.CC2Value     = DRONE_DEFAULT_CC2_VALUE;
    if (first.CC3Parameter == none) first.CC3Parameter = DRONE_DEFAULT_CC3;
    if (first.CC3Value     == none) first.CC3Value     = DRONE_DEFAULT_CC3_VALUE;

    for (uint8_t s = 0; s < 16; s++) channel.Steps[s].State = true;          // Row 1
    for (uint8_t s = 16; s < Models::CHANNEL_STEPS; s++) {                   // Rows 2 to 8
      channel.Steps[s].State = false;
    }
  }

  // ---- the chord machine ----------------------------------------------------------
  // Sets the chord defaults on one channel. ChordMachine calls this from Create().
  //
  // The manual gives this machine one default: "Default channel divider is 4 (every step
  // is a 1/4 note)." Each field below is written ONLY while it still holds the value that
  // Reset() wrote, so a value that the operator set survives a second create. That is the
  // same rule the drone uses for its CC numbers.
  //
  // ⚠️ This function does NOT touch the step data. A swap to the chord machine therefore
  // KEEPS the step pattern, unlike a swap to the drone. The chord machine reads NOTE 2,
  // NOTE 3 and NOTE 4 as scale degrees and octaves, so a pattern written by the sequencer
  // is reinterpreted. ❓ Whether a swap should clear those three bytes is NOT decided.
  static const uint8_t CHORD_DEFAULT_DIVIDER = 4;

  // The gate length of a chord, in tenths of one step interval. A value of 8 is 0.8 of a
  // step, so one chord ends before the next chord starts.
  // ⚠️⚠️ **NO DOCUMENT GIVES THIS VALUE, AND `Channel.Length` HAS NO DOCUMENTED UNIT.**
  // Reset() writes 16 to that field, which reads as a copy of LastStep and not as a gate.
  // Read as tenths, 16 is 1.6 step intervals, so every chord would swallow the chord after
  // it — the manual's own rule for a gate that runs into the next active step.
  static const uint8_t CHORD_DEFAULT_LENGTH_TENTHS = 8;

  static void ApplyChordDefaults(Models::Channel &channel) {
    if (channel.Divider == 1)  channel.Divider = CHORD_DEFAULT_DIVIDER;
    if (channel.Length  == 16) channel.Length  = CHORD_DEFAULT_LENGTH_TENTHS;
  }

  // ---- the drum machine -----------------------------------------------------------
  // The eight drum voice notes of a new drum channel, one for each lane.
  // ✅ **THE HUMAN CHOSE THESE EIGHT ON 2026-12-13**, by note name, one for each row:
  // row 1 C, row 2 D, row 3 F, row 4 F#, row 5 G, row 6 A, row 7 A#, row 8 B.
  // 🔑 They are the eight most useful pads of an Ableton Live drum rack, which is the
  // reason the human gave for the choice.
  //
  // 🔑🔑 **THE HUMAN NAMED THE OCTAVE "1" AND THIS FIRMWARE CALLS IT "2". THE NUMBER ON THE
  // WIRE IS THE SAME NUMBER.** Ableton Live labels MIDI note 36 as C1. This firmware uses
  // C4 = 60, which is scientific pitch notation, and which the sequencer machine's own
  // A3 = 57 default fixes. So this firmware prints MIDI note 36 as C2.
  // ⚠️ Do not "correct" either label. Read the NUMBER.
  //
  // 🔑 The eight notes are also the core of the General MIDI percussion map, so the Ableton
  // pad layout and the General MIDI map agree here:
  //   36 kick, 38 snare, 41 low floor tom, 42 closed hat, 43 high floor tom,
  //   45 low tom, 46 open hat, 47 low-mid tom.
  // ⚠️ **A SUPERSEDED SET:** the first version used 36, 38, 42, 46, 39, 45, 48, 49. That set
  // put the two hats on rows 3 and 4 and a clap on row 5. The human's set is one unbroken
  // run of eight notes, 36 to 47.
  // ❓ Whether a drum channel should also move its MIDI OUT to channel 10, which is the
  // General MIDI drum channel, is still NOT decided. The code does NOT move it.
  static const uint8_t DRUM_LANES = 8;

  // Sets the drum defaults on one channel. DrumMachine calls this from Create().
  // Each lane's note is written ONLY while that lane head holds no note, so a note the
  // operator set survives a second create.
  //
  // ⚠️ This function does NOT touch the step data, so a swap to the drum machine KEEPS the
  // pattern of the machine before it. The drum machine then reads the 128 steps as 8 lanes
  // of 16, and it reads each lane head's Length, Volume and CC bytes as that LANE's
  // settings. A pattern written by the sequencer is therefore reinterpreted, and a
  // sequencer NOTE 1 that happens to sit on a lane head becomes that lane's voice note.
  // ❓ Whether a swap should clear the lane heads is NOT decided.
  static void ApplyDrumDefaults(Models::Channel &channel) {
    static const uint8_t voices[DRUM_LANES] = { 36, 38, 41, 42, 43, 45, 46, 47 };
    for (uint8_t lane = 0; lane < DRUM_LANES; lane++) {
      Models::Step &head = channel.Steps[lane * 16];
      if (head.Note1 == Models::STEP_VALUE_NONE) head.Note1 = voices[lane];
    }
  }

  // Sets all 16 channels of one array to their default values.
  static void ResetAll(Models::Channel *channels) {
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) Reset(channels[i], i);
  }
};

#endif
