#ifndef Clock_h
#define Clock_h

// Clock is the 24 PPQN pulse source. It has TWO sources and it starts on the EXTERNAL one.
//
//   SOURCE_EXTERNAL  The CLOCK IN jack on the front panel. An interrupt on the rising edge
//                    of Teensy pin 15. This is the real clock of the module.
//   SOURCE_INTERNAL  A software clock made from micros(). It lets the sequencer run on the
//                    bench with no jack connected. It is a bench aid, not a feature.
//
// Hardware path of the external clock, read from
// docs/16-channel-sequencer-hardware.md -> "Clock - a hardware pass-through":
//
//   J21 CLOCK IN (+5 V, 24 PPQN) -> D20 -> R68 1K / R69 100K -> U12 gate C -> gate D
//     -> U12 pin 8 = /CLOCK_IN_5V -> D18 -> J18 CLOCK OUT          (the 5 V copy)
//     -> R70 2K2 / R71 3K3 divider -> /CLOCK_IN -> Teensy pad 37 = PIN 15  (this input)
//
// The divider presents 3.00 V at a 5 V rail, and the 100 K to ground holds the node low
// with nothing patched. Therefore the pin takes pinMode INPUT. ⚠️ Do NOT use INPUT_PULLUP.
// The internal pull-up would fight the 3.3 K lower leg of the divider.
//
// One pulse does two things. It sends one MIDI clock byte, 0xF8, to the DIN pair and to the
// USB host devices. It then calls UI::Pulse(), which gives the pulse to all 16 machines.
//
// ⚠️ The interrupt does NO work. It counts the edge and stores the time. Everything else
// happens in Update(), from loop(). SendToMaxChain() holds noInterrupts() for ~350 us and
// the MIDI sends block, so a pulse handled inside the interrupt would corrupt a panel frame.
//
// 🔑 A pending edge is NOT lost while interrupts are off. The pin latches it and the handler
// runs when interrupts return. Only a SECOND edge inside that window merges with the first.
// The shortest period this module accepts is 8,333 us, at 300 BPM, against ~350 us of
// blocking, so that merge needs a source 24 times faster than the panel can display.

#include <Arduino.h>
#include "UI.h"
#include "MidiController.h"

// The pin that the CLOCK IN jack reaches, through the divider. Teensy 4.1 pad 37.
static const uint8_t PIN_CLOCK_IN = 15;

// The shortest gap between two edges that counts as two pulses, in microseconds. A gap
// below this is a phantom edge and the handler drops it. 1,000 us at 24 PPQN is 2,500 BPM,
// so no real source reaches it. The hardware doc asks for this guard in the handler, as
// well as the Schmitt trigger on the board.
static const uint32_t MIN_PULSE_INTERVAL_MICROS = 1000;

// The interrupt writes these three and Update() reads them. They sit at file scope because
// attachInterrupt() takes a plain function.
static volatile uint32_t g_clockPulsesIn    = 0;   // Edges that Update() has not taken yet
static volatile uint32_t g_clockTotalIn     = 0;   // Every edge accepted since boot
static volatile uint32_t g_clockRejectedIn  = 0;   // Every edge dropped by the guard
static volatile uint32_t g_clockLastMicros  = 0;   // micros() of the last accepted edge

static void clockIsr() {
  const uint32_t now  = micros();
  const uint32_t last = g_clockLastMicros;

  // The first edge after boot has no previous edge to measure against. Accept it.
  if (g_clockTotalIn != 0 && (now - last) < MIN_PULSE_INTERVAL_MICROS) {
    g_clockRejectedIn++;
    return;
  }

  g_clockLastMicros = now;
  g_clockPulsesIn++;
  g_clockTotalIn++;
}

class Clock {
public:
  enum Source : uint8_t {
    SOURCE_EXTERNAL = 0,   // The CLOCK IN jack. The default
    SOURCE_INTERNAL = 1    // The software clock, for the bench
  };

  static const uint8_t  PPQN        = 24;    // Pulses for each quarter note
  static const uint16_t DEFAULT_BPM = 120;
  static const uint16_t MIN_BPM     = 20;
  static const uint16_t MAX_BPM     = 300;

  // The maximum count of pulses that one Update() sends on the INTERNAL source. A long
  // block in loop() must not make the clock send a burst of 100 pulses to catch up.
  // ⚠️ The EXTERNAL source has no such cap. It sends every edge the jack delivered, because
  // dropping one would put every step counter behind the master clock for ever.
  static const uint8_t MAX_CATCHUP = 4;

  // The module stops when the external clock goes away for this long, in milliseconds.
  // ⚠️ 2,000 ms copies the Drum Sequencer. The spec records it as an open question.
  static const uint32_t CLOCK_LOSS_MS = 2000;

  void Begin(UI &ui, Midi::MidiController &midi) {
    _ui   = &ui;
    _midi = &midi;
    SetBpm(DEFAULT_BPM);

    // INPUT, not INPUT_PULLUP. The reason is at the head of this file.
    pinMode(PIN_CLOCK_IN, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_CLOCK_IN), clockIsr, RISING);
  }

  // ---- the source --------------------------------------------------------------------

  Source GetSource() const  { return _source; }
  bool   IsExternal() const { return _source == SOURCE_EXTERNAL; }

  // Changes the source. It stops the transport first, so no note hangs across the change.
  void SetSource(Source source) {
    if (source == _source) return;
    if (_running) Stop();
    _source = source;
    TakePending();          // Drop the edges that arrived under the old source
    _backlogHighWater = 0;
  }

  // ---- the tempo ---------------------------------------------------------------------

  // The tempo of the INTERNAL source, in beats for each minute. The pulse period is
  // 60e6 / (bpm x 24) microseconds. At 120 BPM that is 20,833 us, and one 16th note is
  // 6 pulses, or 125 ms. ⚠️ This value does nothing on the external source.
  void SetBpm(uint16_t bpm) {
    if (bpm < MIN_BPM) bpm = MIN_BPM;
    if (bpm > MAX_BPM) bpm = MAX_BPM;
    _bpm = bpm;
    _periodMicros = (uint32_t)(60000000UL / ((uint32_t)bpm * PPQN));
  }

  uint16_t Bpm() const               { return _bpm; }
  uint32_t PulsePeriodMicros() const { return _periodMicros; }

  // The tempo that the external clock actually runs at. The clock measures it over one
  // whole quarter note, 24 pulses, so one jittery edge does not move it. It reads 0 until
  // 24 pulses have arrived.
  uint16_t MeasuredBpm() const { return _measuredBpm; }

  // The average gap between two edges over the last window, in microseconds. It reads 0
  // until 24 pulses have arrived.
  // 🔑 This is the number that settles a tempo that reads wrong. The module assumes 24 PPQN,
  // so BPM = 60e6 / (interval x 24). If the source shows TWICE the measured BPM, the source
  // sends 12 pulses for each quarter note, not 24.
  uint32_t MeasuredIntervalMicros() const { return _measuredIntervalMicros; }

  // ---- state -------------------------------------------------------------------------

  bool     IsRunning() const    { return _running; }
  bool     IsArmed() const      { return _armed; }
  uint32_t PulseCount() const   { return _pulseCount; }
  uint8_t  PpqnCounter() const  { return _ppqn; }

  uint32_t PulsesReceived() const { return g_clockTotalIn; }
  uint32_t EdgesRejected() const  { return g_clockRejectedIn; }
  uint32_t BacklogHighWater() const { return _backlogHighWater; }

  // True when an edge arrived inside the clock-loss window. It says the jack has a signal,
  // which is a different question from whether the transport runs.
  bool ClockPresent() const {
    if (g_clockTotalIn == 0) return false;
    return (millis() - _lastPulseMillis) < CLOCK_LOSS_MS;
  }

  // Milliseconds since the last accepted edge. It reads 0 when no edge has ever arrived.
  uint32_t MillisSinceLastPulse() const {
    if (g_clockTotalIn == 0) return 0;
    return millis() - _lastPulseMillis;
  }

  // MIDI clock out. The docs ask the module to forward the clock, so this starts true.
  // Set it false to read a MIDI monitor without 24 clock bytes for each quarter note.
  void SetSendMidiClock(bool on) { _sendMidiClock = on; }
  bool SendsMidiClock() const    { return _sendMidiClock; }

  // ---- the transport -----------------------------------------------------------------

  // Arms or disarms the module.
  //
  //   INTERNAL  Arming starts the transport at once. Disarming stops it.
  //   EXTERNAL  Arming permits output. The transport then starts on the NEXT edge from the
  //             jack. Disarming stops the transport and the clock discards each later edge
  //             until the operator arms it again.
  //
  // 🔑 The jack carries no start, stop or continue. The user manual makes the external
  // clock the transport: "When you start the clock, midi notes will be sent". So an armed
  // module plays whenever the jack pulses. The arm flag exists to silence the module on
  // the bench without unplugging the clock.
  void SetArmed(bool armed) {
    _armed = armed;
    if (!_armed) {
      if (_running) Stop();
      TakePending();
      return;
    }
    if (_source == SOURCE_INTERNAL) Start();
  }

  // Starts the transport. MidiController sends Start, 0xFA, or Continue, 0xFB, after a
  // pause. On the internal source the first pulse goes out at once.
  void Start() {
    if (_ui == nullptr || _midi == nullptr || _running) return;

    // A continue keeps the beat phase. A fresh start takes the phase from pulse 1.
    if (!_midi->IsPaused()) _ppqn = 0;

    _midi->Start();
    _nextPulseMicros = micros();
    _running         = true;
    _armed           = true;
    _lastPulseMillis = millis();
    _beatStartMicros = micros();
    _beatPulses      = 0;
  }

  // Stops the transport and returns every track to step 1.
  void Stop() {
    if (_ui == nullptr || _midi == nullptr) return;
    _running = false;
    _midi->Stop();            // 0xFC, and it flushes with CC123
    _ui->ResetSequences();    // Step 1, and a note-off for each sounding note
    _ppqn        = 0;
    _pulseCount  = 0;
    _beatPulses  = 0;
    _measuredBpm = 0;
  }

  // Stops the transport and keeps the step counters.
  void Pause() {
    if (_ui == nullptr || _midi == nullptr) return;
    _running = false;
    _midi->Pause();           // 0xFC, and it keeps the paused state
    _ui->FlushAllNotes();     // No hanging note, and the step counters stay
    _beatPulses = 0;
  }

  // ---- the pulse loop ----------------------------------------------------------------

  // Update() sends each pulse that is now due. Call it from loop() each time.
  void Update() {
    if (_source == SOURCE_EXTERNAL) UpdateExternal();
    else                            UpdateInternal();
  }

  // True once, after the external clock went away and the clock stopped the transport.
  // The caller clears it by reading it. The sketch prints a line when it reads true.
  bool TakeClockLostFlag() {
    const bool lost = _clockLost;
    _clockLost = false;
    return lost;
  }

private:
  // Takes the edges that the interrupt counted and clears the count. It blocks interrupts
  // for the two instructions that read and clear, and for nothing else.
  uint32_t TakePending() {
    noInterrupts();
    const uint32_t pending = g_clockPulsesIn;
    g_clockPulsesIn = 0;
    interrupts();
    return pending;
  }

  void UpdateExternal() {
    const uint32_t pending = TakePending();

    if (pending > _backlogHighWater) _backlogHighWater = pending;

    if (pending > 0) {
      _lastPulseMillis = millis();

      if (!_armed) return;        // The operator silenced the module. Drop the edges

      // The first edge of a run starts the transport. The jack has no start byte.
      if (!_running) Start();

      // Send every edge. The external clock is the master, so the module must not drop one.
      for (uint32_t i = 0; i < pending; i++) EmitPulse();
      return;
    }

    // No edge this pass. Stop when the clock has been away for the whole window.
    if (_running && (millis() - _lastPulseMillis) >= CLOCK_LOSS_MS) {
      Stop();
      _clockLost = true;
    }
  }

  void UpdateInternal() {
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

  void EmitPulse() {
    if (_sendMidiClock) _midi->SendClock();
    _ui->Pulse();
    _pulseCount++;
    _ppqn = (uint8_t)((_ppqn + 1) % PPQN);
    MeasureTempo();
  }

  // Measures the tempo over one whole quarter note. 24 pulses smooth the jitter of one
  // edge, and of the ~350 us that a panel frame can delay the handler.
  void MeasureTempo() {
    _beatPulses++;
    if (_beatPulses < PPQN) return;

    const uint32_t now     = micros();
    const uint32_t elapsed = now - _beatStartMicros;
    _beatStartMicros = now;
    _beatPulses      = 0;

    if (elapsed == 0) return;
    _measuredIntervalMicros = elapsed / PPQN;
    const uint32_t bpm = 60000000UL / elapsed;
    _measuredBpm = (bpm > 9999) ? 9999 : (uint16_t)bpm;
  }

  UI                   *_ui   = nullptr;
  Midi::MidiController *_midi = nullptr;

  Source   _source           = SOURCE_EXTERNAL;
  uint16_t _bpm              = DEFAULT_BPM;
  uint32_t _periodMicros     = 20833;
  uint32_t _nextPulseMicros  = 0;
  uint32_t _pulseCount       = 0;
  uint32_t _lastPulseMillis  = 0;
  uint32_t _beatStartMicros  = 0;
  uint32_t _backlogHighWater = 0;
  uint32_t _measuredIntervalMicros = 0;
  uint16_t _measuredBpm      = 0;
  uint8_t  _beatPulses       = 0;
  uint8_t  _ppqn             = 0;
  bool     _running          = false;
  bool     _armed            = true;
  bool     _clockLost        = false;
  bool     _sendMidiClock    = true;
};

#endif
