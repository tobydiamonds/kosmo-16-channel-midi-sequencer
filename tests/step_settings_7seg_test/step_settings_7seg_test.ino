/*
  Step settings board - 7-segment count test.

  Target: U28 (MAX7219) drives U14 (3-digit display) and U19 (2-digit display).
  U14 counts 000 to 999. U19 counts 00 to 99. Both counters advance together.

  Wiring, as reported by the human on 2026-12-18:
    Arduino pin 8  -> J14 pad 5 (MAX DIN)  -> wire direct to U28 chip pin 1 (DIN)
    Arduino pin 9  -> J14 pad 8 (MAX LOAD) -> board net /MAX_LOAD -> U28 chip pin 12
    Arduino pin 10 -> J14 pad 7 (MAX CLK)  -> board net /MAX_CLK  -> U28 chip pin 13
    5 V and ground come from the Arduino.

  The direct DIN wire bypasses U5. In the board design U5 is chip 1 and U28 is
  chip 2 (U5 chip pin 24 DOUT -> U28 chip pin 1 DIN). With the direct wire U28
  is the only chip in the chain, so one frame of two bytes addresses it.

  THE MAPPING IS UNKNOWN. The human re-attached the displays, so no digit line
  and no segment line is trusted. This sketch keeps two tables that you change
  over the serial port at run time:

    digitReg[5]  which MAX7219 digit register lights each display position
    segBit[2][7]  which bit of the data byte lights segment A to G.
                  Row 0 is U14. Row 1 is U19. The two displays need
                  SEPARATE maps - see the measured note below.

  Both tables start at the values the rev2 PCB netlist shows:
    U14 en1 chip pin 12 = /2_DIG_0, en2 chip pin 9 = /2_DIG_1, en3 chip pin 8 = /2_DIG_2
    U19 en1 chip pin 9  = /2_DIG_3, en2 chip pin 6 = /2_DIG_4
    Segments of U14 and U19 share one set of lines, as a MAX7219 needs.
  This is the DESIGN mapping, not a measured mapping.

  Serial port: 115200 baud. Send ? for the command list.

  Current: R25 is 33 kOhm, so each segment takes about 22.5 mA. The scan limit
  starts at 8 digits, so one digit is lit at a time and the all-segments current
  is about 180 mA at full intensity. The intensity starts at 0x04 to hold the
  average current near 50 mA. Display test ignores the intensity register, so
  it draws the full current. This is not verified on the bench.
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

// Display positions, in reading order.
// 0,1,2 = U14 hundreds, tens, units.  3,4 = U19 tens, units.
const uint8_t POSITIONS = 5;
uint8_t digitReg[POSITIONS] = { 0, 1, 2, 3, 4 };

// Bit of the data byte for each segment, in the order A B C D E F G.
// The datasheet order is A=6, B=5, C=4, D=3, E=2, F=1, G=0, with bit 7 the
// decimal point. The board as built matches neither.
//
// MEASURED ON THE BENCH 2026-12-18 by the human, with the s0 to s7 holds.
// Every one of the eight bits lit exactly one bar on each display, and both
// rows below are a complete permutation of all eight bits. So no segment
// line is bridged and none is open.
//
// U14 bit -> bar: 0 top-right, 1 bottom-right, 2 middle, 3 top-left,
//                 4 top, 5 bottom, 6 bottom-left, 7 dot
// U19 bit -> bar: 0 top, 1 bottom, 2 dot, 3 middle, 4 top-left,
//                 5 bottom-left, 6 bottom-right, 7 top-right
//
// U14 and U19 DO NOT SHARE A SEGMENT MAP. The MAX7219 SEG lines are one
// shared bus, so the same line reaches both displays - but each display has
// its segment pins on DIFFERENT lines of that bus. One map cannot serve both.
const uint8_t GROUPS = 2;
const uint8_t GROUP_U14 = 0;
const uint8_t GROUP_U19 = 1;

uint8_t segBit[GROUPS][7] = {
  { 4, 0, 1, 5, 6, 3, 2 },   // U14, order A B C D E F G
  { 0, 7, 6, 1, 5, 4, 3 }    // U19, order A B C D E F G
};

// Which display holds each position. Positions 0 to 2 are U14. 3 and 4 are U19.
const uint8_t posGroup[5] = { GROUP_U14, GROUP_U14, GROUP_U14, GROUP_U19, GROUP_U19 };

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
uint8_t scanLimit = 7;      // 7 means eight digits scan.
bool dispTest = false;

uint32_t counter = 0;
uint32_t lastStepMs = 0;
uint16_t stepMs = 200;

uint8_t walkIndex = 0;
uint32_t lastWalkMs = 0;
const uint16_t WALK_MS = 1500;

char lineBuf[48];
uint8_t lineLen = 0;

// ---------------------------------------------------------------- transport

void sendRaw(uint8_t reg, uint8_t data) {
  digitalWrite(PIN_LOAD, LOW);
  shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, reg);
  shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, data);
  digitalWrite(PIN_LOAD, HIGH);
}

void writeConfig() {
  sendRaw(REG_SHUTDOWN, 0x01);               // Normal operation.
  sendRaw(REG_DISPTEST, dispTest ? 1 : 0);
  sendRaw(REG_DECODE,   0x00);               // No decode. Raw segments.
  sendRaw(REG_SCANLIM,  scanLimit);
  sendRaw(REG_INTENS,   intensity);
}

void blankAll() {
  for (uint8_t d = 0; d < 8; d++) sendRaw(REG_DIGIT0 + d, 0x00);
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
  sendRaw(REG_DIGIT0 + digitReg[position],
          mapPattern(posGroup[position], NUMERAL[numeral]));
}

// ---------------------------------------------------------------- the count

void paintCount() {
  uint16_t three = (uint16_t)(counter % 1000);
  uint8_t  two   = (uint8_t)(counter % 100);

  showPosition(0, (uint8_t)(three / 100));
  showPosition(1, (uint8_t)((three / 10) % 10));
  showPosition(2, (uint8_t)(three % 10));
  showPosition(3, (uint8_t)(two / 10));
  showPosition(4, (uint8_t)(two % 10));
}

// ---------------------------------------------------------------- reporting

void printMaps() {
  Serial.println(F("--- paste these two lines into the sketch ---"));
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
    Serial.print(g == 0 ? F(" },  // U14") : F(" }   // U19"));
    Serial.println(F(", order A B C D E F G"));
  }
  Serial.println(F("};"));
  Serial.println(F("--------------------------------------------"));
}

void printInfo() {
  Serial.println(F("== step settings 7-segment test =="));
  Serial.print(F("pins        DIN=")); Serial.print(PIN_DIN);
  Serial.print(F(" LOAD="));           Serial.print(PIN_LOAD);
  Serial.print(F(" CLK="));            Serial.println(PIN_CLK);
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
  Serial.print(F("decode      no decode, raw segments"));
  Serial.println();
  Serial.print(F("disp test   ")); Serial.println(dispTest ? F("ON") : F("off"));
  Serial.print(F("count       ")); Serial.println(counter);
  Serial.print(F("step        ")); Serial.print(stepMs); Serial.println(F(" ms"));
  Serial.print(F("chips       1 (direct wire J14 pad 5 to U28 chip pin 1)"));
  Serial.println();
  printMaps();
  Serial.println(F("A dark display? Check in this order:"));
  Serial.println(F("  1 read the supply CURRENT, not the voltage"));
  Serial.println(F("  2 confirm U28 sits in its socket, if it has one"));
  Serial.println(F("  3 send g to re-send the config, then t for display test"));
  Serial.println(F("  4 send + to raise the intensity"));
}

void printHelp() {
  Serial.println(F("commands"));
  Serial.println(F("  ?         this list"));
  Serial.println(F("  i         state, maps and the dark-display order"));
  Serial.println(F("  n         count mode, 000-999 and 00-99"));
  Serial.println(F("  e         blank every digit register"));
  Serial.println(F("  t         display test on or off"));
  Serial.println(F("  g         re-send the config registers"));
  Serial.println(F("  +  -      intensity up or down"));
  Serial.println(F("  k         scan limit, 8 digits or 5 digits"));
  Serial.println(F("  f <ms>    count step time, 50 to 2000"));
  Serial.println(F("  z         counter back to zero"));
  Serial.println(F("  D         walk the digit registers, every segment on"));
  Serial.println(F("  d <n>     hold digit register n, 0 to 7"));
  Serial.println(F("  S         walk the segment bits, on every digit"));
  Serial.println(F("  s <n>     hold segment bit n, 0 to 7, on every digit"));
  Serial.println(F("  o a b c d e   set digitReg, five register numbers"));
  Serial.println(F("  m 14 a b c d e f g   set U14 segment bits, order A to G"));
  Serial.println(F("  m 19 a b c d e f g   set U19 segment bits, order A to G"));
  Serial.println(F("  p         print both maps as C code"));
  Serial.println();
  Serial.println(F("how to find the mapping"));
  Serial.println(F("  1 send D. One digit lights at a time and the port names"));
  Serial.println(F("    its register. Write down the register of each digit,"));
  Serial.println(F("    left to right, U14 first, then U19."));
  Serial.println(F("  2 send o with those five numbers."));
  Serial.println(F("  3 send S. One segment lights on every digit and the port"));
  Serial.println(F("    names its bit. Write down the bit of segment A, then B,"));
  Serial.println(F("    up to G. A is the top bar. G is the middle bar."));
  Serial.println(F("  4 send m with those seven numbers."));
  Serial.println(F("  5 send n. The displays must now count."));
  Serial.println(F("  6 send p and paste the two lines into this sketch."));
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
}

void enterSegWalk() {
  mode = MODE_SEGWALK;
  walkIndex = 0;
  lastWalkMs = 0;
  Serial.println(F("segment walk. One bit lights on all eight digit registers."));
}

void holdDigit(uint8_t d) {
  if (d > 7) { Serial.println(F("digit register must be 0 to 7")); return; }
  mode = MODE_HOLD;
  blankAll();
  sendRaw(REG_DIGIT0 + d, 0xFF);
  Serial.print(F("hold digit register ")); Serial.print(d);
  Serial.print(F(" (chip register 0x")); Serial.print(REG_DIGIT0 + d, HEX);
  Serial.println(F("), all eight bits on"));
}

void holdSegment(uint8_t b) {
  if (b > 7) { Serial.println(F("segment bit must be 0 to 7")); return; }
  mode = MODE_HOLD;
  uint8_t data = (uint8_t)(1 << b);
  for (uint8_t d = 0; d < 8; d++) sendRaw(REG_DIGIT0 + d, data);
  Serial.print(F("hold segment bit ")); Serial.print(b);
  Serial.print(F(" (datasheet name ")); Serial.print(SEG_NAME[b]);
  Serial.println(F(") on every digit register"));
}

void runDigWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;
  blankAll();
  sendRaw(REG_DIGIT0 + walkIndex, 0xFF);
  Serial.print(F("DIGIT REGISTER ")); Serial.print(walkIndex);
  Serial.print(F("   chip register 0x")); Serial.println(REG_DIGIT0 + walkIndex, HEX);
  walkIndex = (uint8_t)((walkIndex + 1) & 0x07);
}

void runSegWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;
  uint8_t data = (uint8_t)(1 << walkIndex);
  for (uint8_t d = 0; d < 8; d++) sendRaw(REG_DIGIT0 + d, data);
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
  uint8_t vals[8];

  switch (cmd) {
    case '?': printHelp(); break;
    case 'i': printInfo(); break;
    case 'n': enterCount(); break;

    case 'e':
      mode = MODE_BLANK;
      blankAll();
      Serial.println(F("blanked every digit register"));
      break;

    case 't':
      dispTest = !dispTest;
      sendRaw(REG_DISPTEST, dispTest ? 1 : 0);
      Serial.print(F("display test "));
      Serial.println(dispTest ? F("ON - it ignores the intensity register") : F("off"));
      break;

    case 'g':
      writeConfig();
      Serial.println(F("config re-sent"));
      break;

    case '+':
      if (intensity < 0x0F) intensity++;
      sendRaw(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      break;

    case '-':
      if (intensity > 0x01) intensity--;   // Clamped at 1. Zero reads as dead.
      sendRaw(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      break;

    case 'k':
      scanLimit = (scanLimit == 7) ? 4 : 7;
      sendRaw(REG_SCANLIM, scanLimit);
      Serial.print(F("scan limit 0x")); Serial.print(scanLimit, HEX);
      Serial.print(F("  ")); Serial.print(scanLimit + 1);
      Serial.println(F(" digits scan"));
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
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send d then a register number")); break; }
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
        Serial.println(F("send o then five register numbers"));
        break;
      }
      for (uint8_t i = 0; i < POSITIONS; i++) {
        if (vals[i] > 7) { Serial.println(F("a register number must be 0 to 7")); return; }
      }
      for (uint8_t i = 0; i < POSITIONS; i++) digitReg[i] = vals[i];
      Serial.println(F("digit map set"));
      printMaps();
      enterCount();
      break;
    }

    case 'm': {
      if (readNumbers(rest, vals, 8) != 8) {
        Serial.println(F("send m, then 14 or 19, then seven bit numbers for A to G"));
        break;
      }
      uint8_t g;
      if      (vals[0] == 14) g = GROUP_U14;
      else if (vals[0] == 19) g = GROUP_U19;
      else { Serial.println(F("name the display as 14 or 19")); break; }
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
