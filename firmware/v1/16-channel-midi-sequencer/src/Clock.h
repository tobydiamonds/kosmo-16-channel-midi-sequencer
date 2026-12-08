#ifndef Clock_h
#define Clock_h

// Clock is a STUB clock source. It makes the 24 PPQN pulses in software, from micros().
//
// ⚠️ This is not the real clock. The module takes 24 PPQN on the CLOCK IN jack, on an
// interrupt on the rising edge, from Case 1. That jack is not wired and no interrupt
// handler exists. This class lets the sequencer run on the bench without it.
// Replace Update() with the interrupt, and keep EmitPulse().
//
// One pulse does two things. It sends one MIDI clock byte, 0xF8, to the DIN pair and to
// the USB host devices. It then calls UI::Pulse(), which gives the pulse to all 16
// machines.

#include <Arduino.h>
#include "UI.h"
#include "MidiController.h"

class Clock {
public:
  static const uint8_t  PPQN        = 24;    // Pulses for each quarter note
  static const uint16_t DEFAULT_BPM = 120;
  static const uint16_t MIN_BPM     = 20;
  static const uint16_t MAX_BPM     = 300;

  // The maximum count of pulses that one Update() sends. A long block in loop() must not
  // make the clock send a burst of 100 pulses to catch up.
  static const uint8_t MAX_CATCHUP = 4;

  void Begin(UI &ui, Midi::MidiController &midi) {
    _ui   = &ui;
    _midi = &midi;
    SetBpm(DEFAULT_BPM);
  }

  // The tempo in beats for each minute. The pulse period is 60e6 / (bpm x 24) microseconds.
  // At 120 BPM that is 20,833 us, and one 16th note is 6 pulses, or 125 ms.
  void SetBpm(uint16_t bpm) {
    if (bpm < MIN_BPM) bpm = MIN_BPM;
    if (bpm > MAX_BPM) bpm = MAX_BPM;
    _bpm = bpm;
    _periodMicros = (uint32_t)(60000000UL / ((uint32_t)bpm * PPQN));
  }

  uint16_t Bpm() const               { return _bpm; }
  uint32_t PulsePeriodMicros() const { return _periodMicros; }
  bool     IsRunning() const         { return _running; }
  uint32_t PulseCount() const        { return _pulseCount; }
  uint8_t  PpqnCounter() const       { return _ppqn; }

  // MIDI clock out. The docs ask the module to forward the clock, so this starts true.
  // Set it false to read a MIDI monitor without 24 clock bytes for each quarter note.
  void SetSendMidiClock(bool on) { _sendMidiClock = on; }
  bool SendsMidiClock() const    { return _sendMidiClock; }

  // Starts the transport. MidiController sends Start, 0xFA, or Continue, 0xFB, after a
  // pause. The first pulse goes out at once.
  void Start() {
    if (_ui == nullptr || _midi == nullptr || _running) return;
    _midi->Start();
    _nextPulseMicros = micros();
    _running = true;
  }

  // Stops the transport and returns every track to step 1.
  void Stop() {
    if (_ui == nullptr || _midi == nullptr) return;
    _running = false;
    _midi->Stop();            // 0xFC, and it flushes with CC123
    _ui->ResetSequences();    // Step 1, and a note-off for each sounding note
    _ppqn       = 0;
    _pulseCount = 0;
  }

  // Stops the transport and keeps the step counters.
  void Pause() {
    if (_ui == nullptr || _midi == nullptr) return;
    _running = false;
    _midi->Pause();           // 0xFC, and it keeps the paused state
    _ui->FlushAllNotes();     // No hanging note, and the step counters stay
  }

  // Update() sends each pulse that is now due. Call it from loop() each time.
  void Update() {
    if (!_running) return;

    const uint32_t now = micros();
    uint8_t sent = 0;

    while ((int32_t)(now - _nextPulseMicros) >= 0 && sent < MAX_CATCHUP) {
      _nextPulseMicros += _periodMicros;
      sent++;
      EmitPulse();
    }

    // The loop fell too far behind. Drop the backlog instead of sending a burst.
    if (sent >= MAX_CATCHUP && (int32_t)(now - _nextPulseMicros) >= 0) {
      _nextPulseMicros = now + _periodMicros;
    }
  }

private:
  void EmitPulse() {
    if (_sendMidiClock) _midi->SendClock();
    _ui->Pulse();
    _pulseCount++;
    _ppqn = (uint8_t)((_ppqn + 1) % PPQN);
  }

  UI                   *_ui   = nullptr;
  Midi::MidiController *_midi = nullptr;

  uint16_t _bpm             = DEFAULT_BPM;
  uint32_t _periodMicros    = 20833;
  uint32_t _nextPulseMicros = 0;
  uint32_t _pulseCount      = 0;
  uint8_t  _ppqn            = 0;
  bool     _running         = false;
  bool     _sendMidiClock   = true;
};

#endif
