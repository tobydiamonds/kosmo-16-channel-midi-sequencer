#ifndef MidiController_h
#define MidiController_h

// MidiController sends every MIDI message. It is a singleton.
// Use MidiController::Instance() to reach it.
//
// One stream goes to every output. The module sends the same bytes to MIDI OUT 1, to
// MIDI OUT 2 and to each USB host device. There is no port field on a channel. A channel
// is addressed by its MIDI channel number only. Source: docs/16-channel-sequencer.md,
// section MIDI Ports and Routing, decided 2026-10-11.
//
// The two DIN sockets share one UART. MIDI is on Serial2 at 31250 baud. Teensy pin 7 is
// RX2 and pin 8 is TX2. Serial1 holds the encoder chain, so MIDI cannot use it.
// Source: docs/16-channel-sequencer-hardware.md, Teensy pin table.
//
// WARNING: every note-on needs a note-off. The module must send the note-offs on stop, on
// reset, on a part change, on a channel disable and on clock loss. This class does not
// track sounding notes. The scheduler must do that. Source: docs, section Hanging notes.

#include <Arduino.h>
#include <USBHost_t36.h>

namespace Midi {

// MIDI status bytes.
static const uint8_t MIDI_NOTE_OFF  = 0x80;
static const uint8_t MIDI_NOTE_ON   = 0x90;
static const uint8_t MIDI_CC        = 0xB0;
static const uint8_t MIDI_PROGRAM   = 0xC0;
static const uint8_t MIDI_CLOCK     = 0xF8;
static const uint8_t MIDI_START     = 0xFA;
static const uint8_t MIDI_CONTINUE  = 0xFB;
static const uint8_t MIDI_STOP      = 0xFC;

// Controller number 123 is All Notes Off.
static const uint8_t MIDI_CC_ALL_NOTES_OFF = 123;

static const uint32_t MIDI_BAUD = 31250;

// The USB host objects. The docs give this exact list.
// One object for the hub. One object for each device slot. Slots 3 and 4 are spare.
// Source: docs, section USB MIDI Host.
static USBHost              usbHost;
static USBHub               usbHub(usbHost);
static MIDIDevice_BigBuffer usbMidi1(usbHost);   // K-2
static MIDIDevice_BigBuffer usbMidi2(usbHost);   // PRO-800
static MIDIDevice_BigBuffer usbMidi3(usbHost);   // Spare
static MIDIDevice_BigBuffer usbMidi4(usbHost);   // Spare

static const uint8_t USB_SLOTS = 4;
static MIDIDevice_BigBuffer *usbSlot[USB_SLOTS] = {
  &usbMidi1, &usbMidi2, &usbMidi3, &usbMidi4
};

class MidiController {
public:
  // Returns the one instance.
  static MidiController &Instance() {
    static MidiController instance;
    return instance;
  }

  // Opens Serial2 and starts the USB host.c:\Users\tobyd\OneDrive\Workspaces\kosmo\kosmo 16 channel sequencer\firmware\v1\16-channel-midi-sequencer\src\machines\Machine.h
  void Begin() {
    Serial2.begin(MIDI_BAUD);
    usbHost.begin();
  }

  // Services the USB host. Call this function from loop() each time.
  void Update() {
    usbHost.Task();
  }

  // The channel is 1 to 16. The note is 0 to 127. The velocity is 0 to 127.
  void SendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) {
    sendThree(MIDI_NOTE_ON, channel, note, velocity);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendNoteOn(note, velocity, channel);
  }

  // The velocity of a note-off is 0. No document gives another value.
  void SendNoteOff(uint8_t channel, uint8_t note) {
    sendThree(MIDI_NOTE_OFF, channel, note, 0);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendNoteOff(note, 0, channel);
  }

  // Sends a control change. The number is 0 to 127. The value is 0 to 127.
  void SendCC(uint8_t channel, uint8_t number, uint8_t value) {
    sendThree(MIDI_CC, channel, number, value);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendControlChange(number, value, channel);
  }

  // Sends a program change. The program is 0 to 127.
  void SendPC(uint8_t channel, uint8_t program) {
    sendTwo(MIDI_PROGRAM, channel, program);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendProgramChange(program, channel);
  }

  // Sends one clock byte. The clock input is 24 PPQN, which is the MIDI clock rate.
  // Therefore one input pulse gives one clock byte. No division is needed.
  void SendClock() {
    sendRealTime(MIDI_CLOCK);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendRealTime(MIDI_CLOCK);
  }

  // Sends All Notes Off, CC123 value 0, on all 16 MIDI channels.
  // The docs ask for a note-off for every sounding note on a stop, and they accept All
  // Notes Off in place of the list. This class does not track the sounding notes, so it
  // sends the controller message. The docs ask only for the channels that the module has
  // used. All 16 channels is more than that, and the extra messages do no harm.
  // ⚠️ Some synths ignore CC123. A list of tracked note-offs is the better method, and
  // the docs name it first. The scheduler must still keep that list for the gate lengths.
  // 16 messages are 48 bytes, which is about 15 ms on the DIN pair.
  // Source: docs/16-channel-sequencer.md, section Hanging notes.
  void SendAllNotesOff() {
    for (uint8_t ch = 1; ch <= 16; ch++) SendCC(ch, MIDI_CC_ALL_NOTES_OFF, 0);
  }

  // ✅ DECIDED 2026-12-07 by the human: after a pause, Start() sends Continue, 0xFB.
  // Start, 0xFA, makes external gear go back to its own first step, and a resume from a
  // pause must not do that. Therefore this class keeps the paused state.
  void Start() {
    if (_paused) {
      sendRealTime(MIDI_CONTINUE);
      for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendRealTime(MIDI_CONTINUE);
      _paused = false;
      return;
    }
    sendRealTime(MIDI_START);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendRealTime(MIDI_START);
  }

  // A stop returns the transport to the start. Therefore it clears the paused state.
  void Stop() {
    sendRealTime(MIDI_STOP);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendRealTime(MIDI_STOP);
    SendAllNotesOff();
    _paused = false;
  }

  // ✅ DECIDED 2026-12-07 by the human: a pause is a stop that keeps the current step.
  // MIDI has no pause message, so this function sends Stop, 0xFC. Stop() sends the same
  // byte. The step counter is the only difference, and the transport owner keeps that
  // counter. This class keeps the paused state only, so that Start() can send Continue.
  // ✅ A pause also flushes the notes. Agreed 2026-12-07.
  // ⚠️ The order of the two messages is not specified. This function sends the transport
  // byte first, because the transport byte is the one with a timing meaning.
  void Pause() {
    sendRealTime(MIDI_STOP);
    for (uint8_t i = 0; i < USB_SLOTS; i++) usbSlot[i]->sendRealTime(MIDI_STOP);
    SendAllNotesOff();
    _paused = true;
  }

  // Returns true after a Pause() and before the next Start() or Stop().
  bool IsPaused() const { return _paused; }

private:
  MidiController() {}
  MidiController(const MidiController &) = delete;
  MidiController &operator=(const MidiController &) = delete;

  // The API uses channels 1 to 16. The wire uses 0 to 15.
  static inline uint8_t wireChannel(uint8_t channel) {
    return (uint8_t)((channel >= 1 && channel <= 16) ? (channel - 1) : 0);
  }

  void sendThree(uint8_t status, uint8_t channel, uint8_t d1, uint8_t d2) {
    Serial2.write((uint8_t)(status | wireChannel(channel)));
    Serial2.write((uint8_t)(d1 & 0x7F));
    Serial2.write((uint8_t)(d2 & 0x7F));
  }

  void sendTwo(uint8_t status, uint8_t channel, uint8_t d1) {
    Serial2.write((uint8_t)(status | wireChannel(channel)));
    Serial2.write((uint8_t)(d1 & 0x7F));
  }

  // True after a Pause() and before the next Start() or Stop().
  bool _paused = false;

  void sendRealTime(uint8_t status) {
    Serial2.write(status);
  }
};

}  // midi namespace

#endif
