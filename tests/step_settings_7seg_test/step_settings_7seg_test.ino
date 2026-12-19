/*
  Step settings board - 7-segment count test.

  TWO MAX7219 chips are in the chain for this test.

    Chip 1, nearest the Arduino: U28. It drives U14 (3-digit) and U19 (2-digit).
    Chip 2, second in the chain:  U31. It drives U15 (4-digit).

  U15 counts 0000 to 9999. U14 counts 000 to 999. U19 counts 00 to 99.
  All three counters advance together from one counter.

  Wiring, as reported by the human on 2026-12-18 and 2026-12-19:
    Arduino pin 8  -> J14 pad 5 (MAX DIN)  -> wire direct to U28 chip pin 1 (DIN)
    Arduino pin 9  -> J14 pad 8 (MAX LOAD) -> board net /MAX_LOAD -> chip pin 12
    Arduino pin 10 -> J14 pad 7 (MAX CLK)  -> board net /MAX_CLK  -> chip pin 13
    U28 chip pin 24 (DOUT) -> U31 chip pin 1 (DIN)   TEMPORARY WIRE
    5 V and ground come from the Arduino.

  THE DESIGNED CHAIN IS SIX CHIPS LONG, AND THIS TEST IS NOT IT. Read from the
  rev2 .kicad_pcb, pad to net:
    /MAX_DIN -> U5 -> U28 -> U30 -> U29 -> U31 -> U32 -> /MAX_DOUT
  So U31 is chip 5 by design, and its DIN sits on net Net-(U29-DOUT).

  WARNING, NOT RESOLVED: the temporary wire puts a second driver on U31 chip
  pin 1. U29 chip pin 24 already drives that net in copper. If U29 and U30 are
  fitted, two outputs fight each other on that node. This is safe only while
  U29 and U30 are OUT of their sockets. Confirm that before power-up.

  Chain order and the frame: the chip FURTHEST from the Arduino takes the FIRST
  word of a frame. So each frame of four bytes carries U31's word first and
  U28's word last. sendRaw() does this and sends a no-op to the chip it is not
  addressing.

  THE MAPPING IS NOT TRUSTED. The human re-attached the displays, so no digit
  line and no segment line is proven. This sketch keeps three tables that you
  change over the serial port at run time:

    digitReg[9]   which MAX7219 digit register lights each display position
    segBit[3][7]  which bit of the data byte lights segment A to G, per display

  U14 and U19 segment maps, MEASURED ON THE BENCH 2026-12-18 by the human with
  the s0 to s7 holds. Every one of the eight bits lit exactly one bar on each
  display, and both rows are a complete permutation of all eight bits. So no
  segment line is bridged and none is open.

    U14 bit -> bar: 0 top-right, 1 bottom-right, 2 middle, 3 top-left,
                    4 top, 5 bottom, 6 bottom-left, 7 dot
    U19 bit -> bar: 0 top, 1 bottom, 2 dot, 3 middle, 4 top-left,
                    5 bottom-left, 6 bottom-right, 7 top-right

  U14 and U19 DO NOT SHARE A SEGMENT MAP. The MAX7219 SEG lines are one shared
  bus, so the same line reaches both displays - but each display has its
  segment pins on DIFFERENT lines of that bus. One map cannot serve both.

  U15 DIGIT REGISTERS. Left to right the registers are 6, 3, 4 and 5.

  This came off the BENCH on 2026-12-19, and it CORRECTS a wrong reading. The
  rev2 .kicad_pcb gives these four nets, and the netlist part is sound:
    U15 pad 12 = /5_DIG_3 = U31 chip pin 7
    U15 pad  9 = /5_DIG_4 = U31 chip pin 3
    U15 pad  8 = /5_DIG_5 = U31 chip pin 10
    U15 pad  6 = /5_DIG_6 = U31 chip pin 5
  The wrong step was the ORDER. The first version read the four pads against
  the standard 12-pin 4-digit pinout, in which pad 12 is digit 1 and pad 6 is
  digit 4, and called the order 3, 4, 5, 6. Every SEGMENT pad of U15 does match
  that standard pinout, and that agreement is what made the order look proven.
  IT DOES NOT PROVE THE ORDER. The human re-attached the displays by hand, so
  the digit commons carry their own scramble.

  The human reported the count one place rotated. The wanted digits are T, H,
  Te and U, and the display showed U, T, H, Te from left to right, so the slots
  carry registers 6, 3, 4, 5. A scramble of 6, 3, 4, 5 is not a reversal of
  3, 4, 5, 6, which is a second sign of hand wiring and not of a different part.

  Note that U15 uses register 6, so the scan limit must cover seven digits.

  U15 SEGMENT MAP: CONFIRMED ON THE BENCH 2026-12-19. It is a copy of the
  measured U14 map. The human predicted this, because they wired the 4-digit
  display "similar" to the 3-digit one, and the count proved it.

  The proof is the shape of the fault that remained. Only the digit ORDER was
  wrong, and every numeral read correctly. The numerals 0 to 9 light all seven
  segments between them, so a correct numeral on every digit exercises every
  one of the seven bits. A wrong segment map gives broken bars, not a rotation.

  NOT PROVEN: bit 7, the decimal point. This sketch never lights it on U15.

  Note that U15 sits on a DIFFERENT chip from U14, so the two segment buses are
  physically separate and the match was not guaranteed by anything.

  Serial port: 115200 baud. Send ? for the command list.

  Current: R25 and R28 are both 33 kOhm, so each chip gives about 22.5 mA per
  segment. One digit of each chip is lit at a time, so the all-segments peak is
  about 180 mA per chip and about 360 mA for the pair. The intensity starts at
  0x04 to hold the average near 100 mA for the pair. Display test ignores the
  intensity register, so it draws the full current. This is not verified on
  the bench.
*/

const uint8_t PIN_DIN  = 8;
const uint8_t PIN_LOAD = 9;
const uint8_t PIN_CLK  = 10;

// MAX7219 register addresses.
const uint8_t REG_NOOP     = 0x00;
const uint8_t REG_DIGIT0   = 0x01;
const uint8_t REG_DECODE   = 0x09;
const uint8_t REG_INTENS   = 0x0A;
const uint8_t REG_SCANLIM  = 0x0B;
const uint8_t REG_SHUTDOWN = 0x0C;
const uint8_t REG_DISPTEST = 0x0F;

// The chain. Chip 0 is nearest the Arduino.
const uint8_t CHIPS = 2;
const uint8_t CHIP_U28 = 0;
const uint8_t CHIP_U31 = 1;

const char CHIP_NAME[CHIPS][4] = { "U28", "U31" };

// Display positions, in reading order.
//   0,1,2   = U14 hundreds, tens, units        (chip U28)
//   3,4     = U19 tens, units                  (chip U28)
//   5,6,7,8 = U15 thousands, hundreds, tens, units  (chip U31)
const uint8_t POSITIONS = 9;

// U15 holds 6, 3, 4, 5 from the bench, not the 3, 4, 5, 6 of the first reading.
uint8_t digitReg[POSITIONS] = { 0, 1, 2, 3, 4, 6, 3, 4, 5 };

// Which chip of the chain holds each position. Fixed by the board, not by a map.
const uint8_t posChip[POSITIONS] = {
  CHIP_U28, CHIP_U28, CHIP_U28, CHIP_U28, CHIP_U28,
  CHIP_U31, CHIP_U31, CHIP_U31, CHIP_U31
};

// Bit of the data byte for each segment, in the order A B C D E F G.
// The datasheet order is A=6, B=5, C=4, D=3, E=2, F=1, G=0, with bit 7 the
// decimal point. The board as built matches neither.
const uint8_t GROUPS = 3;
const uint8_t GROUP_U14 = 0;
const uint8_t GROUP_U19 = 1;
const uint8_t GROUP_U15 = 2;

uint8_t segBit[GROUPS][7] = {
  { 4, 0, 1, 5, 6, 3, 2 },   // U14, order A B C D E F G   MEASURED
  { 0, 7, 6, 1, 5, 4, 3 },   // U19, order A B C D E F G   MEASURED
  { 4, 0, 1, 5, 6, 3, 2 }    // U15, order A B C D E F G   CONFIRMED, as U14
};

// Which display holds each position.
const uint8_t posGroup[POSITIONS] = {
  GROUP_U14, GROUP_U14, GROUP_U14, GROUP_U19, GROUP_U19,
  GROUP_U15, GROUP_U15, GROUP_U15, GROUP_U15
};

const char GROUP_NAME[GROUPS][4] = { "U14", "U19", "U15" };

// Segment patterns of the numerals. Bit 0 = A, bit 1 = B, up to bit 6 = G.
const uint8_t NUMERAL[10] = {
  0b0111111,  // 0 = A B C D E F
  0b0000110,  // 1 = B C
  0b1011011,  // 2 = A B D E G
  0b1001111,  // 3 = A B C D G
  0b1100110,  // 4 = B C F G
  0b1101101,  // 5 = A C D F G
  0b1111101,  // 6 = A C D E F G
  0b0000111,  // 7 = A B C
  0b1111111,  // 8 = all seven
  0b1101111   // 9 = A B C D F G
};

const char SEG_NAME[8][8] = { "G", "F", "E", "D", "C", "B", "A", "DP" };

// Run modes.
const uint8_t MODE_COUNT   = 0;
const uint8_t MODE_DIGWALK = 1;
const uint8_t MODE_SEGWALK = 2;
const uint8_t MODE_HOLD    = 3;
const uint8_t MODE_BLANK   = 4;

uint8_t mode = MODE_COUNT;
uint8_t intensity = 0x04;
uint8_t scanLimit = 7;      // 7 means eight digits scan. U15 needs 6 or more.
bool dispTest = false;

uint32_t counter = 0;
uint32_t lastStepMs = 0;
uint16_t stepMs = 200;

uint8_t walkIndex = 0;
uint32_t lastWalkMs = 0;
const uint16_t WALK_MS = 1500;

char lineBuf[64];
uint8_t lineLen = 0;

// ---------------------------------------------------------------- transport

// Send one register write to ONE chip of the chain.
// The chip furthest from the Arduino takes the FIRST word of the frame, so the
// loop counts down from the far end. Every other chip gets a no-op.
void sendRaw(uint8_t chip, uint8_t reg, uint8_t data) {
  digitalWrite(PIN_LOAD, LOW);
  for (int8_t c = (int8_t)CHIPS - 1; c >= 0; c--) {
    if (c == (int8_t)chip) {
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, reg);
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, data);
    } else {
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, REG_NOOP);
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, 0x00);
    }
  }
  digitalWrite(PIN_LOAD, HIGH);
}

// Send the same register write to every chip in one frame.
void sendAll(uint8_t reg, uint8_t data) {
  digitalWrite(PIN_LOAD, LOW);
  for (int8_t c = (int8_t)CHIPS - 1; c >= 0; c--) {
    shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, reg);
    shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, data);
  }
  digitalWrite(PIN_LOAD, HIGH);
}

void writeConfig() {
  sendAll(REG_SHUTDOWN, 0x01);               // Normal operation.
  sendAll(REG_DISPTEST, dispTest ? 1 : 0);
  sendAll(REG_DECODE,   0x00);               // No decode. Raw segments.
  sendAll(REG_SCANLIM,  scanLimit);
  sendAll(REG_INTENS,   intensity);
}

void blankAll() {
  for (uint8_t d = 0; d < 8; d++) sendAll(REG_DIGIT0 + d, 0x00);
}

// Turn a numeral pattern into a data byte through the segment map.
uint8_t mapPattern(uint8_t group, uint8_t pattern) {
  uint8_t out = 0;
  for (uint8_t s = 0; s < 7; s++) {
    if (pattern & (1 << s)) out |= (uint8_t)(1 << segBit[group][s]);
  }
  return out;
}

void showPosition(uint8_t position, uint8_t numeral) {
  if (position >= POSITIONS) return;
  if (numeral > 9) return;
  sendRaw(posChip[position],
          REG_DIGIT0 + digitReg[position],
          mapPattern(posGroup[position], NUMERAL[numeral]));
}

// ---------------------------------------------------------------- the count

void paintCount() {
  uint16_t four  = (uint16_t)(counter % 10000);
  uint16_t three = (uint16_t)(counter % 1000);
  uint8_t  two   = (uint8_t)(counter % 100);

  showPosition(0, (uint8_t)(three / 100));
  showPosition(1, (uint8_t)((three / 10) % 10));
  showPosition(2, (uint8_t)(three % 10));

  showPosition(3, (uint8_t)(two / 10));
  showPosition(4, (uint8_t)(two % 10));

  showPosition(5, (uint8_t)(four / 1000));
  showPosition(6, (uint8_t)((four / 100) % 10));
  showPosition(7, (uint8_t)((four / 10) % 10));
  showPosition(8, (uint8_t)(four % 10));
}

// ---------------------------------------------------------------- reporting

void printMaps() {
  Serial.println(F("--- paste these lines into the sketch ---"));
  Serial.print(F("uint8_t digitReg[POSITIONS] = { "));
  for (uint8_t i = 0; i < POSITIONS; i++) {
    Serial.print(digitReg[i]);
    if (i < POSITIONS - 1) Serial.print(F(", "));
  }
  Serial.println(F(" };"));
  Serial.println(F("uint8_t segBit[GROUPS][7] = {"));
  for (uint8_t g = 0; g < GROUPS; g++) {
    Serial.print(F("  { "));
    for (uint8_t i = 0; i < 7; i++) {
      Serial.print(segBit[g][i]);
      if (i < 6) Serial.print(F(", "));
    }
    Serial.print(g == GROUPS - 1 ? F(" }   // ") : F(" },  // "));
    Serial.print(GROUP_NAME[g]);
    Serial.println(F(", order A B C D E F G"));
  }
  Serial.println(F("};"));
  Serial.println(F("----------------------------------------"));
}

void printPositions() {
  Serial.println(F("position  display  chip  digit register"));
  for (uint8_t i = 0; i < POSITIONS; i++) {
    Serial.print(F("   "));       Serial.print(i);
    Serial.print(F("        "));  Serial.print(GROUP_NAME[posGroup[i]]);
    Serial.print(F("     "));     Serial.print(CHIP_NAME[posChip[i]]);
    Serial.print(F("      "));    Serial.println(digitReg[i]);
  }
}

void printScanWarning() {
  if (scanLimit < 6) {
    Serial.println(F("WARNING the scan limit hides U15 digits on registers 5 and 6"));
  }
}

void printInfo() {
  Serial.println(F("== step settings 7-segment test =="));
  Serial.print(F("pins        DIN=")); Serial.print(PIN_DIN);
  Serial.print(F(" LOAD="));           Serial.print(PIN_LOAD);
  Serial.print(F(" CLK="));            Serial.println(PIN_CLK);
  Serial.print(F("chips       "));     Serial.print(CHIPS);
  Serial.println(F("  (1 = U28 nearest the Arduino, 2 = U31)"));
  Serial.println(F("            U28 drives U14 3-digit and U19 2-digit"));
  Serial.println(F("            U31 drives U15 4-digit, on a TEMPORARY wire"));
  Serial.print(F("mode        "));
  switch (mode) {
    case MODE_COUNT:   Serial.println(F("count")); break;
    case MODE_DIGWALK: Serial.println(F("digit walk")); break;
    case MODE_SEGWALK: Serial.println(F("segment walk")); break;
    case MODE_HOLD:    Serial.println(F("hold")); break;
    default:           Serial.println(F("blank")); break;
  }
  Serial.print(F("intensity   0x")); Serial.println(intensity, HEX);
  Serial.print(F("scan limit  0x")); Serial.print(scanLimit, HEX);
  Serial.print(F("  ("));            Serial.print(scanLimit + 1);
  Serial.println(F(" digits scan)"));
  printScanWarning();
  Serial.println(F("decode      no decode, raw segments"));
  Serial.print(F("disp test   ")); Serial.println(dispTest ? F("ON") : F("off"));
  Serial.print(F("count       ")); Serial.println(counter);
  Serial.print(F("step        ")); Serial.print(stepMs); Serial.println(F(" ms"));
  Serial.println();
  printPositions();
  Serial.println();
  printMaps();
  Serial.println(F("All three segment maps are confirmed on the bench."));
  Serial.println(F("The U15 map is a copy of U14. Bit 7, the dot, is untested."));
  Serial.println();
  Serial.println(F("A dark display? Check in this order:"));
  Serial.println(F("  1 read the supply CURRENT, not the voltage"));
  Serial.println(F("  2 confirm the chip sits in its socket"));
  Serial.println(F("  3 confirm U29 and U30 are OUT - they fight the U31 wire"));
  Serial.println(F("  4 send g to re-send the config, then t for display test"));
  Serial.println(F("  5 send + to raise the intensity"));
  Serial.println(F("  6 one dark chip only? Check the U28 DOUT to U31 DIN wire"));
}

void printHelp() {
  Serial.println(F("commands"));
  Serial.println(F("  ?         this list"));
  Serial.println(F("  i         state, maps and the dark-display order"));
  Serial.println(F("  n         count mode, 0000-9999, 000-999 and 00-99"));
  Serial.println(F("  e         blank every digit register on both chips"));
  Serial.println(F("  t         display test on or off"));
  Serial.println(F("  g         re-send the config registers"));
  Serial.println(F("  +  -      intensity up or down"));
  Serial.println(F("  k         scan limit, 8 then 7 then 5 digits"));
  Serial.println(F("  f <ms>    count step time, 50 to 2000"));
  Serial.println(F("  z         counter back to zero"));
  Serial.println(F("  D         walk all 16 digit registers, every segment on"));
  Serial.println(F("  d <n>     hold digit register n, 0 to 15"));
  Serial.println(F("              0 to 7  = U28 registers 0 to 7"));
  Serial.println(F("              8 to 15 = U31 registers 0 to 7"));
  Serial.println(F("  S         walk the segment bits, on every digit of both chips"));
  Serial.println(F("  s <n>     hold segment bit n, 0 to 7, on every digit"));
  Serial.println(F("  o a b ... set digitReg, NINE register numbers"));
  Serial.println(F("              three for U14, two for U19, four for U15"));
  Serial.println(F("  m 14 a..g set U14 segment bits, order A to G"));
  Serial.println(F("  m 19 a..g set U19 segment bits, order A to G"));
  Serial.println(F("  m 15 a..g set U15 segment bits, order A to G"));
  Serial.println(F("  p         print all three maps as C code"));
  Serial.println();
  Serial.println(F("how to find the U15 mapping"));
  Serial.println(F("  1 send D. One digit lights at a time and the port names"));
  Serial.println(F("    its chip and its register. Write down the register of"));
  Serial.println(F("    each U15 digit, leftmost first."));
  Serial.println(F("  2 send o with all nine numbers, U14 then U19 then U15."));
  Serial.println(F("  3 send S. One segment lights on every digit and the port"));
  Serial.println(F("    names its bit. Read the bars on U15. Write down the bit"));
  Serial.println(F("    of segment A, then B, up to G. A is the top bar."));
  Serial.println(F("    G is the middle bar."));
  Serial.println(F("  4 send m 15 with those seven numbers."));
  Serial.println(F("  5 send n. All three displays must now count."));
  Serial.println(F("  6 send p and paste the lines into this sketch."));
}

// ---------------------------------------------------------------- the modes

void enterCount() {
  mode = MODE_COUNT;
  blankAll();
  lastStepMs = millis();
  Serial.println(F("count mode"));
}

void enterDigWalk() {
  mode = MODE_DIGWALK;
  walkIndex = 0;
  lastWalkMs = 0;
  Serial.println(F("digit walk. Every segment lights on one digit register."));
  Serial.println(F("It covers both chips, U28 first, then U31."));
}

void enterSegWalk() {
  mode = MODE_SEGWALK;
  walkIndex = 0;
  lastWalkMs = 0;
  Serial.println(F("segment walk. One bit lights on every digit of both chips."));
}

// n is 0 to 15. 0 to 7 is U28. 8 to 15 is U31.
void holdDigit(uint8_t n) {
  if (n > 15) { Serial.println(F("digit register must be 0 to 15")); return; }
  uint8_t chip = (uint8_t)(n / 8);
  uint8_t d    = (uint8_t)(n % 8);
  mode = MODE_HOLD;
  blankAll();
  sendRaw(chip, REG_DIGIT0 + d, 0xFF);
  Serial.print(F("hold chip "));          Serial.print(CHIP_NAME[chip]);
  Serial.print(F(" digit register "));    Serial.print(d);
  Serial.print(F(" (chip register 0x"));  Serial.print(REG_DIGIT0 + d, HEX);
  Serial.println(F("), all eight bits on"));
}

void holdSegment(uint8_t b) {
  if (b > 7) { Serial.println(F("segment bit must be 0 to 7")); return; }
  mode = MODE_HOLD;
  uint8_t data = (uint8_t)(1 << b);
  for (uint8_t d = 0; d < 8; d++) sendAll(REG_DIGIT0 + d, data);
  Serial.print(F("hold segment bit ")); Serial.print(b);
  Serial.print(F(" (datasheet name ")); Serial.print(SEG_NAME[b]);
  Serial.println(F(") on every digit register of both chips"));
}

void runDigWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;

  uint8_t chip = (uint8_t)(walkIndex / 8);
  uint8_t d    = (uint8_t)(walkIndex % 8);

  blankAll();
  sendRaw(chip, REG_DIGIT0 + d, 0xFF);

  Serial.print(F("CHIP "));               Serial.print(CHIP_NAME[chip]);
  Serial.print(F("   DIGIT REGISTER "));  Serial.print(d);
  Serial.print(F("   chip register 0x")); Serial.println(REG_DIGIT0 + d, HEX);

  walkIndex = (uint8_t)((walkIndex + 1) % (CHIPS * 8));
}

void runSegWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;
  uint8_t data = (uint8_t)(1 << walkIndex);
  for (uint8_t d = 0; d < 8; d++) sendAll(REG_DIGIT0 + d, data);
  Serial.print(F("SEGMENT BIT ")); Serial.print(walkIndex);
  Serial.print(F("   datasheet name ")); Serial.println(SEG_NAME[walkIndex]);
  walkIndex = (uint8_t)((walkIndex + 1) & 0x07);
}

// ---------------------------------------------------------------- the parser

int readNumbers(const char* s, uint8_t* out, uint8_t want) {
  uint8_t got = 0;
  while (*s && got < want) {
    while (*s == ' ' || *s == ',' || *s == '\t') s++;
    if (*s < '0' || *s > '9') break;
    uint16_t v = 0;
    while (*s >= '0' && *s <= '9') { v = (uint16_t)(v * 10 + (*s - '0')); s++; }
    out[got++] = (uint8_t)v;
  }
  return got;
}

void handleLine(char* line) {
  char cmd = line[0];
  char* rest = line + 1;
  uint8_t vals[POSITIONS + 1];

  switch (cmd) {
    case '?': printHelp(); break;
    case 'i': printInfo(); break;
    case 'n': enterCount(); break;

    case 'e':
      mode = MODE_BLANK;
      blankAll();
      Serial.println(F("blanked every digit register on both chips"));
      break;

    case 't':
      dispTest = !dispTest;
      sendAll(REG_DISPTEST, dispTest ? 1 : 0);
      Serial.print(F("display test "));
      Serial.println(dispTest ? F("ON - it ignores the intensity register") : F("off"));
      break;

    case 'g':
      writeConfig();
      Serial.println(F("config re-sent to both chips"));
      break;

    case '+':
      if (intensity < 0x0F) intensity++;
      sendAll(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      break;

    case '-':
      if (intensity > 0x01) intensity--;   // Clamped at 1. Zero reads as dead.
      sendAll(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      break;

    case 'k':
      // Eight digits, then seven, then five. Seven is the least that covers
      // U15, which sits on registers 3 to 6.
      if      (scanLimit == 7) scanLimit = 6;
      else if (scanLimit == 6) scanLimit = 4;
      else                     scanLimit = 7;
      sendAll(REG_SCANLIM, scanLimit);
      Serial.print(F("scan limit 0x")); Serial.print(scanLimit, HEX);
      Serial.print(F("  ")); Serial.print(scanLimit + 1);
      Serial.println(F(" digits scan"));
      printScanWarning();
      break;

    case 'f': {
      uint16_t ms = 0;
      char* p = rest;
      while (*p == ' ') p++;
      while (*p >= 0x30 && *p <= 0x39) { ms = (uint16_t)(ms * 10 + (*p - 0x30)); p++; }
      if (ms < 50 || ms > 2000) { Serial.println(F("step time must be 50 to 2000 ms")); break; }
      stepMs = ms;
      Serial.print(F("step time ")); Serial.print(stepMs); Serial.println(F(" ms"));
      break;
    }

    case 'z':
      counter = 0;
      Serial.println(F("counter zero"));
      break;

    case 'D': enterDigWalk(); break;
    case 'S': enterSegWalk(); break;

    case 'd': {
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send d then 0 to 15")); break; }
      holdDigit(vals[0]);
      break;
    }

    case 's': {
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send s then a bit number")); break; }
      holdSegment(vals[0]);
      break;
    }

    case 'o': {
      if (readNumbers(rest, vals, POSITIONS) != POSITIONS) {
        Serial.println(F("send o then NINE register numbers"));
        Serial.println(F("three for U14, two for U19, four for U15"));
        break;
      }
      for (uint8_t i = 0; i < POSITIONS; i++) {
        if (vals[i] > 7) { Serial.println(F("a register number must be 0 to 7")); return; }
      }
      for (uint8_t i = 0; i < POSITIONS; i++) digitReg[i] = vals[i];
      Serial.println(F("digit map set"));
      printPositions();
      printMaps();
      enterCount();
      break;
    }

    case 'm': {
      if (readNumbers(rest, vals, 8) != 8) {
        Serial.println(F("send m, then 14, 19 or 15, then seven bit numbers for A to G"));
        break;
      }
      uint8_t g;
      if      (vals[0] == 14) g = GROUP_U14;
      else if (vals[0] == 19) g = GROUP_U19;
      else if (vals[0] == 15) g = GROUP_U15;
      else { Serial.println(F("name the display as 14, 19 or 15")); break; }
      for (uint8_t i = 1; i < 8; i++) {
        if (vals[i] > 7) { Serial.println(F("a bit number must be 0 to 7")); return; }
      }
      // Two segments on one bit means a typo, or a bridge the walk would show.
      for (uint8_t i = 1; i < 8; i++) {
        for (uint8_t k = (uint8_t)(i + 1); k < 8; k++) {
          if (vals[i] == vals[k]) {
            Serial.println(F("two segments cannot share one bit - check the list"));
            return;
          }
        }
      }
      for (uint8_t i = 0; i < 7; i++) segBit[g][i] = vals[i + 1];
      Serial.print(F("segment map set for U"));
      Serial.println(vals[0]);
      printMaps();
      enterCount();
      break;
    }

    case 'p': printMaps(); break;

    default:
      Serial.print(F("unknown command: "));
      Serial.println(cmd);
      break;
  }
}

void pollSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (lineLen > 0) {
        lineBuf[lineLen] = '\0';
        handleLine(lineBuf);
        lineLen = 0;
      }
      continue;
    }
    if (lineLen < sizeof(lineBuf) - 1) lineBuf[lineLen++] = c;
  }
}

// ---------------------------------------------------------------- framework

void setup() {
  pinMode(PIN_DIN, OUTPUT);
  pinMode(PIN_CLK, OUTPUT);
  pinMode(PIN_LOAD, OUTPUT);
  digitalWrite(PIN_LOAD, HIGH);
  digitalWrite(PIN_CLK, LOW);
  digitalWrite(PIN_DIN, LOW);

  Serial.begin(115200);
  delay(200);

  writeConfig();
  blankAll();

  printInfo();
  Serial.println();
  Serial.println(F("send ? for the command list"));
  enterCount();
}

void loop() {
  pollSerial();

  if (mode == MODE_COUNT) {
    uint32_t now = millis();
    if (now - lastStepMs >= stepMs) {
      lastStepMs = now;
      paintCount();
      counter++;
    }
  } else if (mode == MODE_DIGWALK) {
    runDigWalk();
  } else if (mode == MODE_SEGWALK) {
    runSegWalk();
  }
}
