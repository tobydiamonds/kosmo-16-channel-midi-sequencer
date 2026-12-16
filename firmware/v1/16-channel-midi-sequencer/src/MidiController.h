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

  // Opens Serial2 and starts the USB host.
  void Begin() {
    Serial2.begin(MIDI_BAUD);
    usbHost.begin();
  }

  // ---- the slow-baud rise-time test, REMOVED 2026-12-09 ----------------------------------
  // A serial command once switched this port between 31250 and 3125 baud. It found a tired
  // 6N138 on MIDI IN: the bytes were clean at 3125 and corrupt at 31250, which proved that
  // the input could not follow the edges and excluded every static fault at once.
  // To repeat that test, change MIDI_BAUD above and patch MIDI OUT A into MIDI IN, so that
  // the Teensy drives both ends. No instrument talks at any rate but 31250, so the test
  // needs the loopback cable.

  // Services the USB host. Call this function from loop() each time.
  void Update() {
    usbHost.Task();
    PollUsb();
    PollDin();
  }

  // ---- the USB host monitor ----------------------------------------------------------------
  // This is a DIAGNOSTIC path only. It proves that the D+ and D- pair of the host header
  // works. It does NOT route anything: USB host is not a note entry source and not a clock
  // source, so a key played on a USB keyboard still changes no step.
  //
  // Two separate facts come out of it:
  //   1. ENUMERATION. A device that appears in a slot has completed control transfers on
  //      D+ and D-, in both directions. That alone proves the data pair.
  //      ⚠️ Power on the device proves only the +5 V wire. A hub powers every port whether
  //      or not D+ and D- are connected at all.
  //   2. DATA. Each message that arrives raises UsbInMessages().
  //
  // What the output tells you:
  //   No slot at all        — D+ or D- is open or swapped, or the hub did not enumerate.
  //   A slot, no messages   — the pair works. The device sends nothing, or it sends on a
  //                           cable number this object does not claim.
  //   Messages              — the whole host path works.
  void SetUsbMonitor(bool on) { _usbMonitor = on; }
  bool UsbMonitor() const     { return _usbMonitor; }

  // The count of USB host MIDI messages read since boot, of every kind.
  uint32_t UsbInMessages() const { return _usbInMessages; }

  // True when a MIDI device holds this slot. The slot is 0 to USB_SLOTS - 1.
  bool UsbSlotPresent(uint8_t slot) const {
    if (slot >= USB_SLOTS) return false;
    return (bool)*usbSlot[slot];
  }

  // The count of slots that hold a device.
  uint8_t UsbDeviceCount() const {
    uint8_t n = 0;
    for (uint8_t i = 0; i < USB_SLOTS; i++) if (UsbSlotPresent(i)) n++;
    return n;
  }

  // Prints one line for each USB host slot.
  void PrintUsbSlots() {
    for (uint8_t i = 0; i < USB_SLOTS; i++) {
      Serial.print(F("  slot "));
      Serial.print(i + 1);
      Serial.print(F(": "));
      if (!UsbSlotPresent(i)) { Serial.println(F("empty")); continue; }
      printUsbIdentity(i);
      Serial.println();
    }
  }

  // =======================================================================================
  // MIDI input — note entry
  // =======================================================================================
  // DIN IN carries note entry. The operator holds a step button and strikes a key.
  // This class parses the port and holds the note-on messages in a queue. UI drains the
  // queue and gives each note to the machine of the selected channel.
  // MIDI IN is not a clock source and it is not a thru.
  //
  // ⚠️ The USB host devices are NOT read for note entry. Only DIN IN is.

  // One note-on from the input port. The channel is 1 to 16.
  struct NoteIn {
    uint8_t channel;
    uint8_t note;
    uint8_t velocity;
  };

  // Takes the oldest note-on out of the queue. Returns false when the queue is empty.
  bool ReadNoteOn(NoteIn &out) {
    if (_noteInCount == 0) return false;
    out = _noteIn[_noteInHead];
    _noteInHead = (uint8_t)((_noteInHead + 1) % NOTE_IN_QUEUE);
    _noteInCount--;
    return true;
  }

  // Drops every note-on that is still in the queue.
  void ClearNoteIn() { _noteInHead = 0; _noteInCount = 0; }

  // The count of note-on messages that this class has read from DIN IN since boot.
  // A keyboard that plays with no effect on a step still raises this number, so it splits
  // a dead input port from a gesture that UI did not accept.
  uint32_t NoteInTotal() const { return _noteInTotal; }

  // The count of note-on messages that the queue dropped because it was full.
  uint16_t NoteInOverflows() const { return _noteInOverflows; }

  // ---- the raw input monitor ---------------------------------------------------------------
  // The monitor prints every byte that arrives on DIN IN. Use it when no note reaches a step.
  // It answers the first question, which is whether ANY byte crosses the opto.
  //
  // What the output tells you:
  //   Nothing at all        — no signal reaches Teensy pin 7, or the line sits idle HIGH.
  //   FE every ~300 ms      — active sensing. The whole input chain WORKS with no key pressed.
  //   A flood of 00 or F8   — the line sits LOW. The opto output or the DIN polarity is wrong.
  //   9n nn vv              — a note-on. The port and the parser are both good.
  void SetRawMonitor(bool on) { _rawMonitor = on; }
  bool RawMonitor() const     { return _rawMonitor; }

  // The count of bytes read from DIN IN since boot, of every kind.
  // This number stays at 0 when the hardware path is broken, whatever a keyboard sends.
  uint32_t RawInBytes() const { return _rawInBytes; }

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

  // ---- the DIN input parser --------------------------------------------------------------
  // PollDin() reads every byte that waits on Serial2 and finds the note-on messages.
  // It keeps the running status, which a keyboard uses to send a stream of notes with no
  // repeated status byte.
  //
  // A note-on with a velocity of 0 is a note-off on the wire. Note entry needs the key
  // strikes only, so this parser drops it.

  static const uint8_t NOTE_IN_QUEUE = 8;

  // Returns the count of data bytes that one status byte needs.
  static uint8_t dataBytesFor(uint8_t status) {
    switch (status & 0xF0) {
      case 0xC0: return 1;   // Program change
      case 0xD0: return 1;   // Channel pressure
      default:   return 2;   // Note off, note on, poly pressure, CC, pitch bend
    }
  }

  void PollDin() {
    while (Serial2.available() > 0) {
      const uint8_t b = (uint8_t)Serial2.read();
      _rawInBytes++;
      if (_rawMonitor) printInByte(b);

      // 0xF8 to 0xFF are the real-time messages. They can arrive between the bytes of
      // another message and they must not touch the running status.
      if (b >= 0xF8) continue;

      if (b & 0x80) {
        // 0xF0 to 0xF7 are the system common messages. They cancel the running status.
        if (b >= 0xF0) { _inStatus = 0; _inCount = 0; continue; }
        _inStatus = b;
        _inCount  = 0;
        continue;
      }

      if (_inStatus == 0) continue;        // A data byte with no status before it

      _inData[_inCount++] = b;
      if (_inCount < dataBytesFor(_inStatus)) continue;
      _inCount = 0;

      if ((_inStatus & 0xF0) != MIDI_NOTE_ON) continue;
      if (_inData[1] == 0) continue;       // A velocity of 0 is a note-off

      if (_rawMonitor) {
        Serial.print(F("   note on  ch="));
        Serial.print((_inStatus & 0x0F) + 1);
        Serial.print(F(" note="));
        Serial.print(_inData[0]);
        Serial.print(F(" vel="));
        Serial.print(_inData[1]);
      }
      pushNoteIn((uint8_t)((_inStatus & 0x0F) + 1), _inData[0], _inData[1]);
    }
  }

  // Adds one note-on to the queue. A full queue drops the note and counts it.
  void pushNoteIn(uint8_t channel, uint8_t note, uint8_t velocity) {
    _noteInTotal++;
    if (_noteInCount >= NOTE_IN_QUEUE) { _noteInOverflows++; return; }
    const uint8_t tail = (uint8_t)((_noteInHead + _noteInCount) % NOTE_IN_QUEUE);
    _noteIn[tail].channel  = channel;
    _noteIn[tail].note     = note;
    _noteIn[tail].velocity = velocity;
    _noteInCount++;
  }

  NoteIn   _noteIn[NOTE_IN_QUEUE] = {};
  uint8_t  _noteInHead      = 0;
  uint8_t  _noteInCount     = 0;
  uint16_t _noteInOverflows = 0;
  uint32_t _noteInTotal     = 0;

  uint8_t _inStatus   = 0;    // The running status, or 0 for none
  uint8_t _inCount    = 0;    // Data bytes taken for the current message
  uint8_t _inData[2]  = {};

  uint32_t _rawInBytes = 0;
  bool     _rawMonitor = false;

  bool     _usbPresent[USB_SLOTS] = {};
  uint32_t _usbInMessages         = 0;
  bool     _usbMonitor            = false;

  // Reads every USB host slot. It prints each arrival and each removal, and it drains the
  // receive queue of each device. The drain is NOT optional: a queue that fills stalls the
  // device. The messages go nowhere else.
  void PollUsb() {
    for (uint8_t i = 0; i < USB_SLOTS; i++) {
      const bool present = (bool)*usbSlot[i];
      if (present != _usbPresent[i]) {
        _usbPresent[i] = present;
        Serial.print(F("USB HOST slot "));
        Serial.print(i + 1);
        if (present) {
          Serial.print(F(": device found  "));
          printUsbIdentity(i);
          Serial.println();
          Serial.println(F("  D+ and D- both work. Enumeration needs the pair."));
        } else {
          Serial.println(F(": device removed."));
        }
      }
      if (!present) continue;
      while (usbSlot[i]->read()) {
        _usbInMessages++;
        if (_usbMonitor) printUsbMessage(i);
      }
    }
  }

  // Prints the vendor, the product and the name of one slot.
  // ⚠️ The name string arrives asynchronously, so it can be empty on the first print.
  void printUsbIdentity(uint8_t slot) {
    Serial.print(F("VID:PID "));
    printHex16(usbSlot[slot]->idVendor());
    Serial.print(':');
    printHex16(usbSlot[slot]->idProduct());
    const uint8_t *name = usbSlot[slot]->product();
    if (name != nullptr && *name != 0) {
      Serial.print(F("  \""));
      Serial.print((const char *)name);
      Serial.print('"');
    }
  }

  // Prints one received USB host MIDI message.
  void printUsbMessage(uint8_t slot) {
    const uint8_t type = usbSlot[slot]->getType();
    Serial.print(F("USB"));
    Serial.print(slot + 1);
    Serial.print(F(" cable "));
    Serial.print(usbSlot[slot]->getCable());
    Serial.print(' ');
    printHex8(type);
    Serial.print(' ');
    switch (type) {
      case 0x80: Serial.print(F("note off")); break;
      case 0x90: Serial.print(F("note on ")); break;
      case 0xA0: Serial.print(F("poly at ")); break;
      case 0xB0: Serial.print(F("cc      ")); break;
      case 0xC0: Serial.print(F("program ")); break;
      case 0xD0: Serial.print(F("chan at ")); break;
      case 0xE0: Serial.print(F("bend    ")); break;
      case 0xF8: Serial.print(F("clock   ")); break;
      case 0xFA: Serial.print(F("start   ")); break;
      case 0xFB: Serial.print(F("continue")); break;
      case 0xFC: Serial.print(F("stop    ")); break;
      case 0xFE: Serial.print(F("sensing ")); break;
      default:   Serial.print(F("other   ")); break;
    }
    if (type < 0xF0) {
      Serial.print(F("  ch "));
      Serial.print(usbSlot[slot]->getChannel());
      Serial.print(F("  d1 "));
      Serial.print(usbSlot[slot]->getData1());
      Serial.print(F("  d2 "));
      Serial.print(usbSlot[slot]->getData2());
    }
    Serial.println();
  }

  void printHex8(uint8_t v) {
    if (v < 0x10) Serial.print('0');
    Serial.print(v, HEX);
  }

  void printHex16(uint16_t v) {
    printHex8((uint8_t)(v >> 8));
    printHex8((uint8_t)(v & 0xFF));
  }

  // Prints one received byte. A status byte starts a new line.
  void printInByte(uint8_t b) {
    if (b & 0x80) {
      Serial.println();
      Serial.print(F("IN "));
    }
    if (b < 0x10) Serial.print('0');
    Serial.print(b, HEX);
    Serial.print(' ');
  }

  void sendRealTime(uint8_t status) {
    Serial2.write(status);
  }
};

}  // midi namespace

#endif
