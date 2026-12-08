#ifndef ChannelHelper_h
#define ChannelHelper_h

// ChannelHelper sets a Channel and a Step to their default values.
// The model structs hold data only. Every function that writes a default value is here.

#include <Arduino.h>
#include "models/Channel.h"
#include "models/Step.h"

class ChannelHelper {
public:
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

  // Sets all 16 channels of one array to their default values.
  static void ResetAll(Models::Channel *channels) {
    for (uint8_t i = 0; i < Models::CHANNEL_COUNT; i++) Reset(channels[i], i);
  }
};

#endif
