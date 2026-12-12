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
  // keeps them in the note and CC bytes of step 1.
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

    for (uint8_t s = 0; s < 16; s++) channel.Steps[s].State = true;          // Row 1
    for (uint8_t s = 16; s < Models::CHANNEL_STEPS; s++) {                   // Rows 2 to 8
      channel.Steps[s].State = false;
    }
  }

  // Sets all 16 channels of one array to their default values.
  static void ResetAll(Models::Channel *channels) {
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) Reset(channels[i], i);
  }
};

#endif
