/*
  Step settings board - 7-segment count test. ALL SIX CHIPS.

  THE RIG CHANGED ON 2026-12-23. The human fitted all six MAX7219 chips and
  every 7-segment display except U26 and U27. The human also REMOVED the
  short cuts that made the earlier two-chip rig. So the chain now runs in
  COPPER from end to end, and this sketch drives all six chips.

  Reported by the human on 2026-12-23. NOT VERIFIED by this sketch:
    - all six MAX7219 chips sit in their sockets
    - every display is fitted except U26 and U27
    - the Arduino pin 8 to U28 chip pin 1 patch wire is REMOVED
    - the U28 chip pin 24 to U31 chip pin 1 temporary wire is REMOVED

  WARNING. If either wire stays on the board, two outputs drive one node.
  The pin 8 wire fights U5 chip pin 1 at the DIN end. The U28 to U31 wire
  fights U29 chip pin 24. Confirm both wires are off before power-up.

  THE CHAIN, read from the rev2 .kicad_pcb, pad 1 and pad 24 of each chip:

    J14 pad 5 (/MAX_DIN)
      -> U5  chip 1 of 6
      -> U28 chip 2 of 6
      -> U30 chip 3 of 6
      -> U29 chip 4 of 6
      -> U31 chip 5 of 6
      -> U32 chip 6 of 6
      -> J14 pad 6 (/MAX_DOUT)

  THE NET PREFIX IS NOT THE CHAIN POSITION, AND READING IT AS ONE IS A TRAP.
  The digit nets carry a group number from the schematic, not a chain index.
  U30 sits third in the chain and carries the /4_DIG_ nets. U29 sits fourth
  and carries the /3_DIG_ nets. So the two middle chips swap between the two
  numbering systems. This sketch counts chain position only.

  THE FIFTEEN WINDOWS. Each panel label comes from the rev2 schematic text,
  matched to the display symbol by position. Each digit register comes from
  the rev2 netlist, pad to net.

    chain 1  U5   NOTE 1 (U13)         2 digits   registers 0, 1
             U5   NOTE 2 (U16)         2 digits   registers 2, 3
             U5   NOTE 3 (U17)         2 digits   registers 4, 5
             U5   NOTE 4 (U18)         2 digits   registers 6, 7
    chain 2  U28  LENGTH (U14)         3 digits   registers 0, 1, 2
             U28  VOLUME (U19)         2 digits   registers 3, 4
             U28  CC1 PARAMETER (U20)  3 digits   registers 5, 6, 7
    chain 3  U30  CC1 VALUE (U21)      3 digits   registers 0, 1, 2
             U30  CC2 VALUE (U23)      3 digits   registers 3, 4, 5
    chain 4  U29  CC2 PARAMETER (U22)  3 digits   registers 0, 1, 2
             U29  CC3 PARAMETER (U24)  3 digits   registers 3, 4, 5
    chain 5  U31  CC3 VALUE (U25)      3 digits   registers 0, 1, 2
             U31  GATE (U15)           4 digits   registers 6, 3, 4, 5
    chain 6  U32  PROGRAM (U27)        3 digits   registers 0, 1, 2
             U32  TRIGGER (U26)        4 digits   registers 6, 3, 4, 5

  THE TWO 4-DIGIT WINDOWS ARE "GATE" AND "TRIGGER". The hardware doc names
  them "ENV" and "TRIGGER". The rev2 schematic holds no text that reads
  "ENV". This sketch follows the schematic, which is the artifact. The
  difference is NOT RESOLVED and the human must settle it.

  U26 AND U27 ARE NOT FITTED, so chip U32 drives no display at all. A dark
  chain position 6 is the expected result, not a fault. The chip still takes
  a word in every frame, because the frame length must match the chain.

  THE FRAME. A frame now carries TWELVE bytes, two for each of six chips.
  The chip FURTHEST from the Arduino takes the FIRST word. So U32's word
  goes out first and U5's word goes out last.

  ONE FRAME CARRIES ONE DIGIT REGISTER FOR ALL SIX CHIPS. This sketch holds
  a frame buffer of six chips by eight registers, and it sends eight frames
  to paint everything. A full repaint costs 96 bytes. The earlier sketch sent
  one whole frame for each digit it changed, which would cost 42 frames, or
  504 bytes, for the same picture. The fins' firmware hit this same problem
  and the same fix solved it.

  THE SEGMENT MAPS. The human re-attached every display by hand, so the data
  bit that lights each bar does not follow the datasheet. Three maps are
  MEASURED on the bench:

    2-digit, measured on VOLUME (U19) 2026-12-18
      bit -> bar: 0 top, 1 bottom, 2 dot, 3 middle, 4 top-left,
                  5 bottom-left, 6 bottom-right, 7 top-right
    3-digit, measured on LENGTH (U14) 2026-12-18
      bit -> bar: 0 top-right, 1 bottom-right, 2 middle, 3 top-left,
                  4 top, 5 bottom, 6 bottom-left, 7 dot
    4-digit, confirmed on GATE (U15) 2026-12-19
      the same map as the 3-digit one

  THE HUMAN RATIFIED A GENERALISATION ON 2026-12-18: every 2-digit window
  wires like VOLUME, and every 3-digit window wires like LENGTH. This sketch
  applies that rule to all fifteen windows. WARNING. That rule is a decision
  and not a measurement. Only three of the fifteen windows are measured. The
  copper assigns the correct segment letter to the correct pad on every
  window, so any difference comes from the rework and not from the board.
  Check the first window of each type that you look at. Use the s0 to s7
  holds and the m command to correct any window on its own.

  THE 4-DIGIT DIGIT ORDER. Left to right, GATE reads registers 6, 3, 4, 5.
  The human measured that on 2026-12-19 and it CORRECTED a wrong reading
  taken from the standard 12-pin pinout. TRIGGER carries the same copper
  structure, so this sketch gives it the same order. THAT IS AN ASSUMPTION
  AND IT IS NOT MEASURED. TRIGGER is not fitted, so nothing proves it yet.

  THE 2-DIGIT AND 3-DIGIT ORDERS FOLLOW THE NETLIST, and the two measured
  windows agree with it. LENGTH reads registers 0, 1, 2 left to right, and
  VOLUME reads registers 3, 4. So this sketch gives every 2-digit and
  3-digit window its registers in rising order, left to right.

  THE SCAN LIMIT MUST COVER EIGHT DIGITS. CC1 PARAMETER sits on registers 5,
  6 and 7, and NOTE 4 sits on registers 6 and 7. A digit above the scan
  limit never lights at all. The k command drops the limit and names every
  window it hides.

  ONLY ONE COLUMN LIGHTS AT A TIME. The Arduino cannot supply the whole
  panel, so the count mode and the identify mode light THREE windows and
  blank the other twelve. Send 1 to 5 to pick a column. Send 0 to light the
  whole panel, which the sketch warns about.

  THE FIVE COLUMNS, read from the rev2 .kicad_pcb footprint positions. The
  fifteen displays sit at five X values and three Y values, which is exactly
  five columns of three.

    column 1   NOTE 1 (U13)           NOTE 2 (U16)           NOTE 3 (U17)
    column 2   NOTE 4 (U18)           LENGTH (U14)           VOLUME (U19)
    column 3   CC1 PARAMETER (U20)    CC2 PARAMETER (U22)    CC3 PARAMETER (U24)
    column 4   CC1 VALUE (U21)        CC2 VALUE (U23)        CC3 VALUE (U25)
    column 5   GATE (U15)             PROGRAM (U27)          TRIGGER (U26)

  Each column holds a group that belongs together, which supports the
  reading. Column 3 holds the three CC parameters and column 4 holds the
  three CC values.

  WARNING. THE COLUMN NUMBERS RUN BY RISING PCB X, AND NOTHING HERE PROVES
  THAT RISING X IS LEFT TO RIGHT ON THE FRONT PANEL. The board may mount
  either way round. The row order inside a column carries the same doubt,
  because PCB Y rises downward. So read the window NAMES that each column
  command prints, and renumber the columns if the panel reads the other way.

  A COLUMN DOES NOT MATCH A CHIP, and that is worth knowing before you read
  a current figure. Column 1 sits wholly on chip U5. Every other column
  spans two chips. Column 5 sits on U31 and U32, and U32 drives nothing yet.

  WHY THE COLUMN LIMIT SAVES CURRENT. A MAX7219 lights one digit at a time
  and steps through all eight digit positions. A blanked digit draws nothing
  in its own slot. So blanking twelve windows cuts the average current in
  proportion to the digits it blanks. It also cuts the PEAK, because the peak
  counts the chips that light a digit at the same moment, and a column
  reaches at most two chips instead of six.

  THE CHIPS FREE-RUN. Each MAX7219 holds its own oscillator, so two chips
  can light a digit at the same instant. The peak figure assumes they do.

  CURRENT. WARNING. THIS IS THE BIGGEST CHANGE OF THE SIX-CHIP RIG.
  Resistors R18, R25, R26, R27, R28 and R29 are all 33 kOhm, read from the
  rev2 schematic. So each chip gives about 22.5 mA for each segment. One
  digit of a chip lights at a time, so one chip takes about 180 mA with all
  eight segments on. SIX CHIPS TAKE ABOUT 1.08 A at full intensity.

  The intensity register sets a duty of (2n + 1) / 32. This sketch starts at
  0x04, the value the two-chip rig used, because the column limit now holds
  the load down. Column 1 at 0x04 takes about 37 mA on average and reaches
  about 180 mA at its peak. The whole panel at 0x04 takes about 220 mA on
  average and reaches about 900 mA at its peak.

  The i command and every column change print both figures, computed from
  the digits that are actually lit. The sketch counts a window that is not
  fitted as drawing nothing.

  WARNING. DISPLAY TEST IGNORES THE INTENSITY REGISTER. The t command draws
  the full 1.08 A from the 5 V pin. A USB port cannot supply that. The rail
  will sag, and a MAX7219 below its power-on-reset voltage dumps its whole
  register file to defaults. That reads as a dark or a partial display, and
  it looks exactly like a solder fault. USE AN EXTERNAL 5 V SUPPLY FOR THE
  DISPLAY TEST. None of these figures is measured on this board.

  Wiring, as reported by the human on 2026-12-18 and corrected 2026-12-23:
    Arduino pin 8  -> J14 pad 5 (MAX DIN)  -> net /MAX_DIN -> U5 chip pin 1
    Arduino pin 9  -> J14 pad 8 (MAX LOAD) -> net /MAX_LOAD -> chip pin 12
    Arduino pin 10 -> J14 pad 7 (MAX CLK)  -> net /MAX_CLK  -> chip pin 13
    5 V and ground come from the Arduino. See the current warning above.

  VALIDATED ON HARDWARE 2026-12-23. All thirteen fitted windows read
  correctly. The human found six faults and repaired every one.

  EVERY FAULT WAS A SOLDER SHORT BETWEEN A SEGMENT PAD AND A DIGIT PAD.
  Keep this, because the symptom looks like a dead LED and it is not.

  During one digit's slot the chip pulls that digit's pin low to sink the
  common cathode. A segment line shorted to that pin is tied to the active
  low node, so the segment current runs through the short into the digit
  sink instead of through the LED. The bar stays dark. During every other
  digit's slot that digit pin is off, so the bar lights normally.

  SO ONE BAR DARK ON ONE DIGIT, WITH THE REST OF THE WINDOW CORRECT, IS A
  SHORT AND NOT A DEAD DIE. An OPEN cannot do it. An open segment pad kills
  that bar on every digit. An open digit pad kills every bar of that digit.

  A SHORT IS NOT ALWAYS A BLACK BAR. A low-resistance short gives black. A
  high-resistance short gives DIM. An intermittent short gives FLICKER. All
  three are one fault class, and the severity reports the resistance only.

  THE 3-DIGIT FOOTPRINT HAS THREE ADJACENT SEGMENT-TO-DIGIT PAIRS, and each
  kills a different bar on a different digit. Every digit pad sits on the
  pads 7 to 12 row, so every short is on that one side.

    bottom-left bar dark on digit 1   check pads 12 and 11
    bottom-right bar dark on digit 2  check pads 9 and 10
    bottom bar dark on digit 3        check pads 8 and 7

  Bar to pad on that footprint: top = pad 4, top-right = pad 5,
  bottom-right = pad 10, bottom = pad 7, bottom-left = pad 11,
  top-left = pad 2, middle = pad 1, dot = pad 3.
  Digit 1 = pad 12, digit 2 = pad 9, digit 3 = pad 8.

  WARNING. THE BAR LETTERS DO NOT MATCH THE NET NAMES. The net the schematic
  calls F reaches the bar the datasheet calls C, because the displays were
  re-attached by hand. Work from the pad number, never from the letter.

  WARNING. The top-right bar is pad 5, and pad 5 has NO digit pad beside it
  on this footprint. Two faults on pad 5 were still shorts. The path is NOT
  established, so the table above does not cover that position.

  THE TWO 74HC165 CHAINS ARE WIRED AND READ, 2026-12-23. Twelve rotary
  encoders and their twelve push switches. Parts SW29 to SW40. Not run on
  hardware. Send b for the state, v for the event log, a to zero the counts.

  Arduino pin 7  -> J14 pad 14  /165_BTN_QH
  Arduino pin 6  -> J14 pad 16  /165_BTN_SH-LD
  Arduino pin 5  -> J14 pad 15  /165_BTN_CLK
  Arduino pin 4  -> J14 pad 19  /165_ENC_CLK
  Arduino pin 3  -> J14 pad 18  /165_ENC_QH
  Arduino pin 2  -> J14 pad 20  /165_ENC_SH-LD

  THE BIT MAP WAS WRONG IN THE FIRST VERSION, AND THE HUMAN FOUND IT ON THE
  BENCH, 2026-12-24. Chip pins 11, 12, 13 and 14 map to bits 0, 1, 2 and 3.
  The first version had them reversed as 3, 2, 1, 0. Pins 3, 4, 5 and 6 map
  to bits 4, 5, 6 and 7, which was right from the start. So the NOTE 3 and
  NOTE 4 encoders read correctly while NOTE 1 and NOTE 2 swapped, and all
  four NOTE buttons read in reverse. That one reading confirms all eight pin
  positions. THE CORRECTED MAP IS A STRAIGHT RUN, which is the proof: control
  n takes encoder A at bit 2n, encoder B at bit 2n+1 and its button at bit n.

  ENCODER MODE SHOWS THE VALUES ON THE 7-SEGMENTS. Send u. A window lights
  while its knob turns and for 5 seconds after it settles, then it blanks.
  The human asked for that on 2026-12-24. It ignores the column limit, and
  it does not need one - nothing lights until a knob moves, so it is the
  lightest load of any mode.

  A CC PAIR SHARES ONE KNOB AND ONE BUTTON. Each press of a CC button changes
  which of the two windows the knob edits, and the window it edits shows a
  decimal point. Each window keeps its own value. The human stated the shared
  knob and the button on 2026-12-24. Pressing any OTHER encoder shaft zeroes
  that one count.

  THE TWO SETS OF INPUTS HAVE OPPOSITE POLARITY. Read from the rev2 netlist:
  the encoder A and B lines carry 4K7 pull-UPS to +3V3 and their common pad C
  goes to GND, so A and B idle at 1. The buttons carry 4K7 pull-DOWNS to GND
  and the switch pad S2 feeds +3V3, so A BUTTON PRESS READS 1. The buttons
  are ACTIVE HIGH, which is the opposite of the row board buttons.

  THE 5 V FEED IS SAFE FOR THIS TEST, as the human reported. The +3V3 net of
  this board carries only the five 74HC165 chips, the 36 pull resistors, the
  twelve switch feeds at pad S2, five decoupling caps and J14 pad 12. A
  74HC165 runs from 2 V to 6 V, and the Arduino reads 5 V logic directly.

  WARNING. DO NOT CONNECT THE TEENSY WHILE THESE CHIPS RUN AT 5 V. The Q7
  outputs would then present 5 V to a Teensy 4.1 input, which is NOT 5 V
  tolerant. Put the board back on +3V3 before the Teensy goes on.
  NOT VERIFIED: that the five decoupling caps on +3V3 are rated above 5 V.
  Ceramic parts normally are. Read the parts if you leave 5 V on for long.

  WARNING. "ENV" IS THE ENCODER NAME FOR THE CONTROL WHOSE DISPLAY SAYS
  "GATE", and "PC" is the encoder name for "PROGRAM". Both names sit on the
  rev2 schematic, in different places. SW38 carries /ENV_A and sits next to
  U15, which the schematic text labels GATE. This sketch uses the encoder
  names for the controls and the display text for the windows, so the two
  name sets appear side by side. That is deliberate, not a slip.

  Serial port: 115200 baud. Send ? for the command list.
*/

#include <avr/pgmspace.h>

const uint8_t PIN_DIN  = 8;
const uint8_t PIN_LOAD = 9;
const uint8_t PIN_CLK  = 10;

// The two 74HC165 chains, as the human wired them on 2026-12-23.
// "LOAD" is the SH/LD line, chip pin 1. It loads on a LOW pulse.
const uint8_t PIN_BTN_QH   = 7;   // J14 pad 14, /165_BTN_QH
const uint8_t PIN_BTN_LOAD = 6;   // J14 pad 16, /165_BTN_SH-LD
const uint8_t PIN_BTN_CLK  = 5;   // J14 pad 15, /165_BTN_CLK
const uint8_t PIN_ENC_CLK  = 4;   // J14 pad 19, /165_ENC_CLK
const uint8_t PIN_ENC_QH   = 3;   // J14 pad 18, /165_ENC_QH
const uint8_t PIN_ENC_LOAD = 2;   // J14 pad 20, /165_ENC_SH-LD

// MAX7219 register addresses.
const uint8_t REG_NOOP     = 0x00;
const uint8_t REG_DIGIT0   = 0x01;
const uint8_t REG_DECODE   = 0x09;
const uint8_t REG_INTENS   = 0x0A;
const uint8_t REG_SCANLIM  = 0x0B;
const uint8_t REG_SHUTDOWN = 0x0C;
const uint8_t REG_DISPTEST = 0x0F;

// ------------------------------------------------------------------ chain

// Chip 0 sits nearest the Arduino and takes the LAST word of a frame.
const uint8_t CHIPS = 6;
const char CHIP_NAME[CHIPS][4] = { "U5", "U28", "U30", "U29", "U31", "U32" };

// How many digit registers the copper uses on each chip. Read from the rev2
// netlist. A register above this count has no display wired to it.
const uint8_t CHIP_DIGITS[CHIPS] = { 8, 8, 6, 6, 7, 7 };

// ---------------------------------------------------------------- windows

const uint8_t WINDOWS = 15;

// Display types. The segment map follows the type.
const uint8_t TYPE_2 = 0;
const uint8_t TYPE_3 = 1;
const uint8_t TYPE_4 = 2;

// The designator number of each window, so U13 reads as 13.
const uint8_t WIN_DESIG[WINDOWS] PROGMEM = {
  13, 16, 17, 18,   14, 19, 20,   21, 23,   22, 24,   25, 15,   27, 26
};

// The chain position of the chip that drives each window.
const uint8_t WIN_CHIP[WINDOWS] PROGMEM = {
   0,  0,  0,  0,    1,  1,  1,    2,  2,    3,  3,    4,  4,    5,  5
};

// How many digits each window holds.
const uint8_t WIN_DIGITS[WINDOWS] PROGMEM = {
   2,  2,  2,  2,    3,  2,  3,    3,  3,    3,  3,    3,  4,    3,  4
};

// The front panel column of each window, 1 to 5. Read from the rev2
// .kicad_pcb footprint positions, by rising X. WARNING. Nothing proves that
// rising X is left to right on the panel. Read the names that 1 to 5 print.
const uint8_t COLUMNS = 5;
const uint8_t WIN_COL[WINDOWS] PROGMEM = {
   1,  1,  1,  2,    2,  2,  3,    4,  4,    3,  3,    4,  5,    5,  5
};

// The display type of each window.
const uint8_t WIN_TYPE[WINDOWS] PROGMEM = {
  TYPE_2, TYPE_2, TYPE_2, TYPE_2,
  TYPE_3, TYPE_2, TYPE_3,
  TYPE_3, TYPE_3,
  TYPE_3, TYPE_3,
  TYPE_3, TYPE_4,
  TYPE_3, TYPE_4
};

// The panel label of each window, from the rev2 schematic text.
const char WIN_LABEL[WINDOWS][14] PROGMEM = {
  "NOTE 1", "NOTE 2", "NOTE 3", "NOTE 4",
  "LENGTH", "VOLUME", "CC1 PARAMETER",
  "CC1 VALUE", "CC2 VALUE",
  "CC2 PARAMETER", "CC3 PARAMETER",
  "CC3 VALUE", "GATE",
  "PROGRAM", "TRIGGER"
};

// The digit register of each digit, LEFT TO RIGHT. 0xFF marks an unused slot.
// The 4-digit order 6, 3, 4, 5 is MEASURED on GATE and ASSUMED on TRIGGER.
const uint8_t WIN_REG_DEFAULT[WINDOWS][4] PROGMEM = {
  { 0, 1, 0xFF, 0xFF },   // NOTE 1
  { 2, 3, 0xFF, 0xFF },   // NOTE 2
  { 4, 5, 0xFF, 0xFF },   // NOTE 3
  { 6, 7, 0xFF, 0xFF },   // NOTE 4
  { 0, 1, 2,    0xFF },   // LENGTH
  { 3, 4, 0xFF, 0xFF },   // VOLUME
  { 5, 6, 7,    0xFF },   // CC1 PARAMETER
  { 0, 1, 2,    0xFF },   // CC1 VALUE
  { 3, 4, 5,    0xFF },   // CC2 VALUE
  { 0, 1, 2,    0xFF },   // CC2 PARAMETER
  { 3, 4, 5,    0xFF },   // CC3 PARAMETER
  { 0, 1, 2,    0xFF },   // CC3 VALUE
  { 6, 3, 4,    5    },   // GATE      MEASURED 2026-12-19
  { 0, 1, 2,    0xFF },   // PROGRAM
  { 6, 3, 4,    5    }    // TRIGGER   ASSUMED, copied from GATE
};

// The measured maps, one for each display type. Order A B C D E F G.
const uint8_t TYPE_SEG[3][7] PROGMEM = {
  { 0, 7, 6, 1, 5, 4, 3 },   // 2-digit, MEASURED on VOLUME
  { 4, 0, 1, 5, 6, 3, 2 },   // 3-digit, MEASURED on LENGTH
  { 4, 0, 1, 5, 6, 3, 2 }    // 4-digit, CONFIRMED on GATE
};

// Run-time state. Change all of this over the serial port.
uint8_t winReg[WINDOWS][4];
uint8_t segBit[WINDOWS][7];
bool    fitted[WINDOWS];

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
const uint8_t MODE_IDENT   = 1;
const uint8_t MODE_DIGWALK = 2;
const uint8_t MODE_SEGWALK = 3;
const uint8_t MODE_HOLD    = 4;
const uint8_t MODE_BLANK   = 5;
const uint8_t MODE_ENCODER = 6;

uint8_t mode = MODE_COUNT;
uint8_t intensity = 0x04;   // 9/32 duty. The column limit holds the load down.
uint8_t scanLimit = 7;      // 7 means eight digits scan. Eight are needed.
bool dispTest = false;

// Which front panel column lights. 1 to 5, or 0 for the whole panel.
// THE ARDUINO CANNOT SUPPLY THE WHOLE PANEL, so this starts at column 1.
uint8_t activeColumn = 1;

uint32_t counter = 0;
uint32_t lastStepMs = 0;
uint16_t stepMs = 200;

uint8_t walkIndex = 0;
uint32_t lastWalkMs = 0;
const uint16_t WALK_MS = 1500;

// The frame buffer. One byte for each digit register of each chip.
uint8_t fb[CHIPS][8];

// What the chips were last told. The flush sends only what changed.
uint8_t fbShadow[CHIPS][8];
bool    fbShadowValid = false;

char lineBuf[64];
uint8_t lineLen = 0;

char labelBuf[14];

// ------------------------------------------------------- window accessors

uint8_t winDesig(uint8_t w)  { return pgm_read_byte(&WIN_DESIG[w]); }
uint8_t winChip(uint8_t w)   { return pgm_read_byte(&WIN_CHIP[w]); }
uint8_t winDigits(uint8_t w) { return pgm_read_byte(&WIN_DIGITS[w]); }
uint8_t winType(uint8_t w)   { return pgm_read_byte(&WIN_TYPE[w]); }
uint8_t winCol(uint8_t w)    { return pgm_read_byte(&WIN_COL[w]); }

// True when the active column lights this window. Column 0 lights them all.
bool winIsLit(uint8_t w) {
  if (activeColumn == 0) return true;
  return winCol(w) == activeColumn;
}

const char* winLabel(uint8_t w) {
  strncpy_P(labelBuf, WIN_LABEL[w], sizeof(labelBuf) - 1);
  labelBuf[sizeof(labelBuf) - 1] = '\0';
  return labelBuf;
}

// Find a window by its designator number. Returns 0xFF when none matches.
uint8_t winFromDesig(uint8_t d) {
  for (uint8_t w = 0; w < WINDOWS; w++) {
    if (winDesig(w) == d) return w;
  }
  return 0xFF;
}

void printWinName(uint8_t w) {
  Serial.print('U');
  Serial.print(winDesig(w));
}

void resetMaps() {
  for (uint8_t w = 0; w < WINDOWS; w++) {
    for (uint8_t i = 0; i < 4; i++) {
      winReg[w][i] = pgm_read_byte(&WIN_REG_DEFAULT[w][i]);
    }
    uint8_t t = winType(w);
    for (uint8_t i = 0; i < 7; i++) {
      segBit[w][i] = pgm_read_byte(&TYPE_SEG[t][i]);
    }
  }
}

// ----------------------------------------------------------------- inputs

// TWELVE ROTARY ENCODERS, EACH WITH A PUSH SWITCH. Parts SW29 to SW40, read
// from the rev2 .kicad_pcb. Each part has five pads: A, B, C, S1 and S2.
//   pad A and pad B  the quadrature contacts
//   pad C            GND, the common of the quadrature contacts
//   pad S1           the push switch, to the button chain
//   pad S2           +3V3
//
// THE TWO SETS OF INPUTS HAVE OPPOSITE POLARITY, AND THAT IS THE TRAP HERE.
//   ENCODER A and B  pulled UP to +3V3 by 4K7, common to GND.
//                    So idle reads 1 and a closed contact reads 0.
//   BUTTONS          pulled DOWN to GND by 4K7, the switch feeds +3V3.
//                    So idle reads 0 and a PRESS reads 1.
// The buttons are ACTIVE HIGH. That is the opposite of the row board
// buttons, and the opposite of the usual convention.
//
// THE ENCODER CHAIN, three chips. Read from pad 9 (Q7) and pad 10 (DS):
//   U8 pad 10 = GND, so U8 is the far end
//   U8 pad 9 -> U7 pad 10,  U7 pad 9 -> U6 pad 10,  U6 pad 9 -> the Arduino
// So byte 0 is U6, byte 1 is U7 and byte 2 is U8.
//
// THE BUTTON CHAIN, two chips:
//   U10 pad 10 = J14 pad 13, a header pin that reaches nothing on this board
//   U10 pad 9 -> U9 pad 10,  U9 pad 9 -> the Arduino
// So byte 0 is U9 and byte 1 is U10.
//
// THE PIN TO BIT MAP, MEASURED ON THE BENCH 2026-12-24. Chip pin 15
// (CLK INH) is tied to GND on every chip. A byte reads with the FIRST bit
// out in bit 7.
//
//   chip pin 11 -> bit 0     chip pin 3 -> bit 4
//   chip pin 12 -> bit 1     chip pin 4 -> bit 5
//   chip pin 13 -> bit 2     chip pin 5 -> bit 6
//   chip pin 14 -> bit 3     chip pin 6 -> bit 7
//
// THE FIRST VERSION HAD PINS 11 TO 14 THE OTHER WAY ROUND, AS 3, 2, 1, 0.
// The human found it: the NOTE 1 and NOTE 2 encoders reported as each other
// and all four NOTE buttons reported in reverse. Pins 3 to 6 were right from
// the start, which is why the NOTE 3 and NOTE 4 encoders read correctly.
// All eight pin positions are now confirmed by that one reading.
//
// THE CORRECTED MAP IS A STRAIGHT RUN, AND THAT IS THE PROOF IT IS RIGHT.
// Control n takes encoder A at bit 2n and encoder B at bit 2n+1, and its
// button at bit n. The wrong map produced an irregular pattern in which the
// A and B order appeared to flip between the two halves of each chip. That
// anomaly was an artifact of the error, not a property of the board.
//
// WARNING. "ENV" IS THE ENCODER NAME FOR THE CONTROL WHOSE DISPLAY READS
// "GATE". Both names sit on the rev2 schematic. SW38 carries /ENV_A at
// x=377.4 y=314.5, and the nearest display is U15 at x=349.0 y=320.8, which
// the schematic text labels GATE. The same holds for PC and PROGRAM.
// This sketch uses the ENCODER names, because they are the net names.

const uint8_t CONTROLS  = 12;
const uint8_t ENC_BYTES = 3;
const uint8_t BTN_BYTES = 2;

const char CTRL_NAME[CONTROLS][8] PROGMEM = {
  "NOTE 1", "NOTE 2", "NOTE 3", "NOTE 4", "LENGTH", "VOLUME",
  "CC1", "CC2", "CC3", "ENV", "PC", "TRIGGER"
};

// Bit of the encoder chain for each control. Bit 0 is the last bit out of
// byte 0. Byte 0 is U6, byte 1 is U7, byte 2 is U8.
//   U6  NOTE 1, NOTE 2, NOTE 3, NOTE 4    bits  0 to 7
//   U7  LENGTH, VOLUME, CC1, CC2          bits  8 to 15
//   U8  CC3, ENV, PC, TRIGGER             bits 16 to 23
const uint8_t ENC_A_BIT[CONTROLS] PROGMEM = { 0, 2, 4, 6,  8, 10, 12, 14, 16, 18, 20, 22 };
const uint8_t ENC_B_BIT[CONTROLS] PROGMEM = { 1, 3, 5, 7,  9, 11, 13, 15, 17, 19, 21, 23 };

// Bit of the button chain for each control. Byte 0 is U9, byte 1 is U10.
//   U9   NOTE 1 to NOTE 4, LENGTH, VOLUME, CC1, CC2   bits 0 to 7
//   U10  CC3, ENV, PC, TRIGGER, then four GND inputs  bits 8 to 15
const uint8_t BTN_BIT[CONTROLS]   PROGMEM = { 0, 1, 2, 3,  4,  5,  6,  7,  8,  9, 10, 11 };

// Button chain bits 12 to 15 are U10 D4 to D7, which are TIED TO GND in
// copper. They must always read 0. That is a free chain integrity test.
const uint16_t BTN_GND_MASK = 0xF000;

// Quadrature transition table, indexed by (previous state << 2) | new state,
// where a state is (A << 1) | B. A zero means no change, or an invalid jump
// of both bits at once. An invalid jump means a missed sample or a bouncing
// contact, and this sketch counts those for each encoder.
const int8_t QUAD_STEP[16] PROGMEM = {
   0, -1,  1,  0,
   1,  0,  0, -1,
  -1,  0,  0,  1,
   0,  1, -1,  0
};

uint8_t encRaw[ENC_BYTES];
uint8_t btnRaw[BTN_BYTES];

// WHICH WINDOW EACH CONTROL WRITES TO IN THE ENCODER MODE. The index is the
// window index, the same order as WIN_DESIG. A CC control owns TWO windows,
// its PARAMETER and its VALUE.
//
// A CC PAIR SHARES ONE ENCODER AND ONE BUTTON. A press of the button changes
// which of the two windows the knob edits. The human stated this on
// 2026-12-24. Each window keeps its own value, so the knob changes one window
// and leaves the other window as it was.
//
// The window the knob edits shows a decimal point. ALL SIX CC WINDOWS HAVE 3
// DIGITS, and the 3-digit segment map leaves data bit 7 free, so the dot
// costs no segment. WHETHER DATA BIT 7 REACHES THE DECIMAL POINT IS NOT
// VERIFIED on these reworked displays. A dot that never lights hides the
// marker and nothing else, because both values stay on the panel.
const uint8_t CTRL_WIN_A[CONTROLS] PROGMEM = { 0, 1, 2, 3, 4, 5,  6,  9, 10, 12, 13, 14 };
const uint8_t CTRL_WIN_B[CONTROLS] PROGMEM = {
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,  7,  8, 11, 0xFF, 0xFF, 0xFF
};

// FOUR QUADRATURE STEPS MAKE ONE DETENT. That is the usual figure for a
// panel encoder and it is AN ASSUMPTION - the part is not identified.
// Turn one click and read b. It prints steps and detents side by side, so
// the step count of one click measures this number directly.
const uint8_t STEPS_PER_DETENT = 4;

// The window stays lit while the encoder moves, and for this long after it
// settles. The human asked for 5 seconds on 2026-12-24.
const uint16_t ENC_HOLD_MS = 5000;

// The encoder mode repaints no faster than this. A changed digit register
// costs about 1.4 ms, so an unthrottled repaint on every quadrature step
// would crowd out the input polling.
const uint8_t ENC_REPAINT_MS = 40;

uint8_t  encState[CONTROLS];
int16_t  encSteps[CONTROLS];     // Raw quadrature steps, for the serial log.
int8_t   encFrac[CONTROLS];      // Steps held over towards the next detent.
int16_t  encDetents[CONTROLS];   // The value the display shows.
uint16_t encErrors[CONTROLS];
bool     btnDown[CONTROLS];

// A CC control holds TWO values, one for each of its two windows. encDetents
// is the PARAMETER window and encDetentsB is the VALUE window. Every other
// control uses encDetents alone and leaves encDetentsB at zero.
int16_t  encDetentsB[CONTROLS];
bool     ccOnValue[CONTROLS];    // true means the knob edits the VALUE window.

// Activity tracking for the encoder mode.
uint32_t ctrlActiveMs[CONTROLS];
bool     ctrlActive[CONTROLS];
bool     panelDirty = false;

bool inputLog = true;
bool inputsSeen = false;

char ctrlBuf[8];

const char* ctrlName(uint8_t c) {
  strncpy_P(ctrlBuf, CTRL_NAME[c], sizeof(ctrlBuf) - 1);
  ctrlBuf[sizeof(ctrlBuf) - 1] = '\0';
  return ctrlBuf;
}

// True for a control that owns a PARAMETER window and a VALUE window. Only
// the three CC controls own two windows.
bool ctrlHasPair(uint8_t c) { return pgm_read_byte(&CTRL_WIN_B[c]) != 0xFF; }

// The value the knob changes now. A press of a CC button moves this between
// the PARAMETER value and the VALUE value.
int16_t* ctrlValue(uint8_t c) {
  if (ctrlHasPair(c) && ccOnValue[c]) return &encDetentsB[c];
  return &encDetents[c];
}

// Read one byte, most significant bit first. THE READ COMES BEFORE THE
// CLOCK, which matters. The chip presents D7 as soon as the load pulse ends,
// so a clock edge before the first read would throw D7 away. The Arduino
// shiftIn() raises the clock first, so it loses D7 unless the clock already
// idles high. This loop avoids that question.
uint8_t readShiftByte(uint8_t qhPin, uint8_t clkPin) {
  uint8_t v = 0;
  for (uint8_t i = 0; i < 8; i++) {
    v = (uint8_t)(v << 1);
    if (digitalRead(qhPin)) v |= 1;
    digitalWrite(clkPin, HIGH);
    digitalWrite(clkPin, LOW);
  }
  return v;
}

void readChain(uint8_t loadPin, uint8_t clkPin, uint8_t qhPin,
               uint8_t* out, uint8_t bytes) {
  digitalWrite(clkPin, LOW);
  digitalWrite(loadPin, LOW);        // The load is asynchronous.
  delayMicroseconds(5);
  digitalWrite(loadPin, HIGH);
  for (uint8_t i = 0; i < bytes; i++) out[i] = readShiftByte(qhPin, clkPin);
}

bool rawBit(const uint8_t* buf, uint8_t bit) {
  return (buf[bit >> 3] >> (bit & 0x07)) & 0x01;
}

// Start, or restart, this control's 5 second window. The encoder mode lights
// its display while the window runs.
void markActive(uint8_t c) {
  ctrlActiveMs[c] = millis();
  ctrlActive[c] = true;
  panelDirty = true;
}

void reportEncoder(uint8_t c, int8_t step) {
  Serial.print(F("ENC  "));
  Serial.print(ctrlName(c));
  for (uint8_t i = (uint8_t)strlen(ctrlBuf); i < 8; i++) Serial.print(' ');
  Serial.print(step > 0 ? F("UP    ") : F("DOWN  "));
  Serial.print(F("steps "));
  Serial.print(encSteps[c]);
  Serial.print(F("   detents "));
  Serial.print(encDetents[c]);
  if (encErrors[c]) {
    Serial.print(F("   bad transitions "));
    Serial.print(encErrors[c]);
  }
  Serial.println();
}

void reportButton(uint8_t c, bool down) {
  Serial.print(F("BTN  "));
  Serial.print(ctrlName(c));
  for (uint8_t i = (uint8_t)strlen(ctrlBuf); i < 8; i++) Serial.print(' ');
  Serial.println(down ? F("DOWN") : F("UP"));
}

// Poll both chains and decode. Call this every pass of loop().
void pollInputs() {
  readChain(PIN_ENC_LOAD, PIN_ENC_CLK, PIN_ENC_QH, encRaw, ENC_BYTES);
  readChain(PIN_BTN_LOAD, PIN_BTN_CLK, PIN_BTN_QH, btnRaw, BTN_BYTES);

  for (uint8_t c = 0; c < CONTROLS; c++) {
    uint8_t a = rawBit(encRaw, pgm_read_byte(&ENC_A_BIT[c])) ? 1 : 0;
    uint8_t b = rawBit(encRaw, pgm_read_byte(&ENC_B_BIT[c])) ? 1 : 0;
    uint8_t now = (uint8_t)((a << 1) | b);
    uint8_t was = encState[c];
    if (now != was) {
      int8_t step = (int8_t)pgm_read_byte(&QUAD_STEP[(was << 2) | now]);
      encState[c] = now;
      if (step == 0) {
        // Both bits moved between samples. One step was missed.
        if (encErrors[c] < 65535) encErrors[c]++;
      } else {
        encSteps[c] = (int16_t)(encSteps[c] + step);

        // Count detents symmetrically, in both directions. Dividing the step
        // count by four instead would change the display after ONE step
        // downwards but after FOUR steps upwards.
        encFrac[c] = (int8_t)(encFrac[c] + step);
        int16_t* v = ctrlValue(c);
        if (encFrac[c] >= (int8_t)STEPS_PER_DETENT) {
          encFrac[c] = (int8_t)(encFrac[c] - STEPS_PER_DETENT);
          (*v)++;
        } else if (encFrac[c] <= -(int8_t)STEPS_PER_DETENT) {
          encFrac[c] = (int8_t)(encFrac[c] + STEPS_PER_DETENT);
          (*v)--;
        }

        inputsSeen = true;
        markActive(c);
        if (inputLog) reportEncoder(c, step);
      }
    }

    // The buttons are ACTIVE HIGH. A press reads 1.
    bool down = rawBit(btnRaw, pgm_read_byte(&BTN_BIT[c]));
    if (down != btnDown[c]) {
      btnDown[c] = down;
      inputsSeen = true;
      markActive(c);
      // A press of a CC button changes which window of the pair the knob
      // edits. Every other button zeroes its own control, so the display
      // shows the button working as well as the serial port.
      if (down && ctrlHasPair(c)) {
        ccOnValue[c] = !ccOnValue[c];
        encFrac[c] = 0;
      } else if (down && mode == MODE_ENCODER) {
        encSteps[c] = 0;
        encFrac[c] = 0;
        encDetents[c] = 0;
        encDetentsB[c] = 0;
      }
      if (inputLog) reportButton(c, down);
      if (down && ctrlHasPair(c) && inputLog) {
        Serial.print(F("              knob now edits "));
        Serial.println(ccOnValue[c] ? F("VALUE") : F("PARAMETER"));
      }
    }
  }
}

void printBits(uint8_t v) {
  for (int8_t i = 7; i >= 0; i--) Serial.print((v >> i) & 1);
}

void printInputs() {
  Serial.println(F("== inputs =="));
  Serial.print(F("enc pins    QH=")); Serial.print(PIN_ENC_QH);
  Serial.print(F(" CLK="));           Serial.print(PIN_ENC_CLK);
  Serial.print(F(" LOAD="));          Serial.println(PIN_ENC_LOAD);
  Serial.print(F("btn pins    QH=")); Serial.print(PIN_BTN_QH);
  Serial.print(F(" CLK="));           Serial.print(PIN_BTN_CLK);
  Serial.print(F(" LOAD="));          Serial.println(PIN_BTN_LOAD);
  Serial.println(F("polarity    encoder A and B idle 1, a closed contact is 0"));
  Serial.println(F("            buttons idle 0, A PRESS IS 1 (active high)"));

  Serial.print(F("enc raw     "));
  for (uint8_t i = 0; i < ENC_BYTES; i++) {
    printBits(encRaw[i]);
    Serial.print(' ');
  }
  Serial.print(F("  (U6 U7 U8, D7 on the left)"));
  Serial.println();

  Serial.print(F("btn raw     "));
  for (uint8_t i = 0; i < BTN_BYTES; i++) {
    printBits(btnRaw[i]);
    Serial.print(' ');
  }
  Serial.println(F("  (U9 U10, D7 on the left)"));

  // Two free integrity checks.
  uint16_t btnWord = (uint16_t)(btnRaw[0] | ((uint16_t)btnRaw[1] << 8));
  if (btnWord & BTN_GND_MASK) {
    Serial.println(F("FAULT  U10 D4 to D7 are tied to GND and must read 0."));
    Serial.println(F("       They do not. Check the button chain wiring,"));
    Serial.println(F("       the 5 V feed, and that U9 and U10 are fitted."));
  } else {
    Serial.println(F("check   OK  U10 D4 to D7 read 0, as the copper demands"));
  }
  bool allHigh = true;
  for (uint8_t i = 0; i < ENC_BYTES; i++) if (encRaw[i] != 0xFF) allHigh = false;
  if (allHigh) {
    Serial.println(F("check   OK  every encoder line idles high, so all three"));
    Serial.println(F("            encoder chips are powered and loading"));
  } else {
    Serial.println(F("note    an encoder line reads 0. That is correct while a"));
    Serial.println(F("        detent holds a contact closed. A WHOLE BYTE of 0"));
    Serial.println(F("        means that chip is unpowered, absent or not loading."));
  }

  Serial.println();
  Serial.println(F("control   A bit  B bit  A  B  steps  detents  bad  button"));
  for (uint8_t c = 0; c < CONTROLS; c++) {
    uint8_t ab = pgm_read_byte(&ENC_A_BIT[c]);
    uint8_t bb = pgm_read_byte(&ENC_B_BIT[c]);
    Serial.print(ctrlName(c));
    for (uint8_t i = (uint8_t)strlen(ctrlBuf); i < 9; i++) Serial.print(' ');
    Serial.print(F("  "));   Serial.print(ab);
    if (ab < 10) Serial.print(' ');
    Serial.print(F("     ")); Serial.print(bb);
    if (bb < 10) Serial.print(' ');
    Serial.print(F("    ")); Serial.print(rawBit(encRaw, ab) ? 1 : 0);
    Serial.print(F("  "));   Serial.print(rawBit(encRaw, bb) ? 1 : 0);
    Serial.print(F("  "));   Serial.print(encSteps[c]);
    Serial.print(F("      "));  Serial.print(encSteps[c] / 4);
    Serial.print(F("        ")); Serial.print(encErrors[c]);
    Serial.print(F("    "));  Serial.println(btnDown[c] ? F("DOWN") : F("up"));
  }
  Serial.println();
  Serial.println(F("CC pair   PARAMETER  VALUE  the knob edits"));
  for (uint8_t c = 0; c < CONTROLS; c++) {
    if (!ctrlHasPair(c)) continue;
    Serial.print(ctrlName(c));
    for (uint8_t i = (uint8_t)strlen(ctrlBuf); i < 9; i++) Serial.print(' ');
    Serial.print(F("  "));     Serial.print(encDetents[c]);
    Serial.print(F("          ")); Serial.print(encDetentsB[c]);
    Serial.print(F("      "));
    Serial.println(ccOnValue[c] ? F("VALUE") : F("PARAMETER"));
  }

  if (!inputsSeen) {
    Serial.println();
    Serial.println(F("NOTHING HAS MOVED YET. Turn a knob, or press and HOLD a"));
    Serial.println(F("button and send b again - a held button shows in this dump"));
    Serial.println(F("with no capture window to miss."));
  }
}

// ---------------------------------------------------------------- transport

// Send one register write to ONE chip of the chain. Every other chip gets a
// no-op. Use this for a register that is not a digit register.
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

// Write one byte into the frame buffer.
void fbSet(uint8_t chip, uint8_t reg, uint8_t data) {
  if (chip >= CHIPS) return;
  if (reg > 7) return;
  fb[chip][reg] = data;
}

void fbClear() {
  for (uint8_t c = 0; c < CHIPS; c++) {
    for (uint8_t d = 0; d < 8; d++) fb[c][d] = 0x00;
  }
}

// Send the frame buffer. One frame carries one digit register for all six
// chips, so eight frames paint everything.
//
// ONLY THE DIGIT REGISTERS THAT CHANGED GO OUT. The shadow holds what the
// chips were last told. A frame costs about 1.4 ms of shiftOut on an Uno, so
// a full repaint costs about 11 ms. The encoder mode repaints many times a
// second, and without this it would spend a quarter of its time shifting and
// would start to miss quadrature steps.
void fbFlush() {
  for (uint8_t d = 0; d < 8; d++) {
    if (fbShadowValid) {
      bool dirty = false;
      for (uint8_t c = 0; c < CHIPS; c++) {
        if (fb[c][d] != fbShadow[c][d]) { dirty = true; break; }
      }
      if (!dirty) continue;
    }
    digitalWrite(PIN_LOAD, LOW);
    for (int8_t c = (int8_t)CHIPS - 1; c >= 0; c--) {
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, (uint8_t)(REG_DIGIT0 + d));
      shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, fb[c][d]);
    }
    digitalWrite(PIN_LOAD, HIGH);
    for (uint8_t c = 0; c < CHIPS; c++) fbShadow[c][d] = fb[c][d];
  }
  fbShadowValid = true;
}

// Forget what the chips hold, so the next flush sends all eight frames. Use
// this whenever the chips may have reset, or after the config is re-sent.
void fbInvalidate() {
  fbShadowValid = false;
}

void writeConfig() {
  sendAll(REG_SHUTDOWN, 0x01);               // Normal operation.
  sendAll(REG_DISPTEST, dispTest ? 1 : 0);
  sendAll(REG_DECODE,   0x00);               // No decode. Raw segments.
  sendAll(REG_SCANLIM,  scanLimit);
  sendAll(REG_INTENS,   intensity);
}

void blankAll() {
  fbClear();
  fbFlush();
}

// Turn a numeral pattern into a data byte through one window's segment map.
uint8_t mapPattern(uint8_t w, uint8_t pattern) {
  uint8_t out = 0;
  for (uint8_t s = 0; s < 7; s++) {
    if (pattern & (1 << s)) out |= (uint8_t)(1 << segBit[w][s]);
  }
  return out;
}

// Paint one value into one window. The value wraps at the window's size.
void paintWindow(uint8_t w, uint32_t value) {
  uint8_t n = winDigits(w);
  uint32_t div = 1;
  for (uint8_t i = 1; i < n; i++) div *= 10;
  for (uint8_t i = 0; i < n; i++) {
    uint8_t numeral = (uint8_t)((value / div) % 10);
    fbSet(winChip(w), winReg[w][i], mapPattern(w, NUMERAL[numeral]));
    div /= 10;
  }
}

// ---------------------------------------------------------------- the modes

// Every window of the active column counts from one counter. A window wraps
// at its own size. Every other window stays blank, to hold the current down.
void paintCount() {
  fbClear();
  for (uint8_t w = 0; w < WINDOWS; w++) {
    if (winIsLit(w)) paintWindow(w, counter);
  }
  fbFlush();
}

// Every window of the active column shows its own designator number. This
// proves the chain order and the window map in one look, with no counting
// to follow.
void paintIdent() {
  fbClear();
  for (uint8_t w = 0; w < WINDOWS; w++) {
    if (winIsLit(w)) paintWindow(w, winDesig(w));
  }
  fbFlush();
}

// Paint one control's detent count into its window, or its two windows.
// The value wraps inside the window, so 0 turned down once reads 99 on a
// 2-digit window. That makes a turn visible in both directions.
void paintControl(uint8_t c) {
  for (uint8_t slot = 0; slot < 2; slot++) {
    uint8_t w = (slot == 0) ? pgm_read_byte(&CTRL_WIN_A[c])
                            : pgm_read_byte(&CTRL_WIN_B[c]);
    if (w == 0xFF) continue;
    int16_t det = (slot == 0) ? encDetents[c] : encDetentsB[c];
    uint32_t size = 1;
    for (uint8_t i = 0; i < winDigits(w); i++) size *= 10;
    int32_t m = (int32_t)det % (int32_t)size;
    if (m < 0) m += (int32_t)size;
    paintWindow(w, (uint32_t)m);

    // Show a decimal point on the window the knob edits.
    if (ctrlHasPair(c) && ((slot == 1) == ccOnValue[c])) {
      uint8_t r = winReg[w][winDigits(w) - 1];
      if (winChip(w) < CHIPS && r <= 7) fb[winChip(w)][r] |= 0x80;
    }
  }
}

// Light only the controls that moved inside the last 5 seconds. Everything
// else stays blank. The Arduino cannot supply the whole panel, so this mode
// is the lightest load of all - it draws nothing until a knob turns.
void paintEncoderMode() {
  fbClear();
  for (uint8_t c = 0; c < CONTROLS; c++) {
    if (ctrlActive[c]) paintControl(c);
  }
  fbFlush();
}

// Repaint whichever panel mode is running.
void repaintMode() {
  if      (mode == MODE_COUNT)   paintCount();
  else if (mode == MODE_IDENT)   paintIdent();
  else if (mode == MODE_ENCODER) paintEncoderMode();
}

void enterEncoderMode() {
  mode = MODE_ENCODER;
  panelDirty = true;
  paintEncoderMode();
  Serial.println(F("encoder mode. A window lights while its knob turns, and"));
  Serial.print(F("for "));
  Serial.print(ENC_HOLD_MS / 1000);
  Serial.println(F(" seconds after it settles. Then it blanks."));
  Serial.println(F("THE PANEL STAYS DARK UNTIL YOU TURN A KNOB. That is correct."));
  Serial.println(F("A CC PAIR SHARES ONE KNOB AND ONE BUTTON. Each press of a"));
  Serial.println(F("CC button changes which window the knob edits, and that"));
  Serial.println(F("window shows a decimal point. Each window keeps its own"));
  Serial.println(F("value. Press any OTHER shaft to zero that one count."));
  Serial.println(F("This is the lightest load of any mode."));
}

// Expire the 5 second windows and repaint when something changed. The
// repaint is throttled, because a changed digit register costs about 1.4 ms
// and a fast turn would otherwise crowd out the input polling.
void runEncoderMode() {
  uint32_t now = millis();
  for (uint8_t c = 0; c < CONTROLS; c++) {
    if (ctrlActive[c] && (now - ctrlActiveMs[c]) >= ENC_HOLD_MS) {
      ctrlActive[c] = false;
      panelDirty = true;
    }
  }
  if (!panelDirty) return;
  if ((now - lastStepMs) < ENC_REPAINT_MS) return;
  lastStepMs = now;
  panelDirty = false;
  paintEncoderMode();
}

void enterCount() {
  mode = MODE_COUNT;
  blankAll();
  lastStepMs = millis();
  Serial.println(F("count mode. Every window of the lit column counts from one counter."));
  Serial.println(F("A 2-digit window wraps at 100. A 4-digit window wraps at 10000."));
  Serial.print(F("column "));
  if (activeColumn == 0) Serial.println(F("0, THE WHOLE PANEL IS LIT"));
  else { Serial.print(activeColumn); Serial.println(F(" is lit. Send 1 to 5 to change it.")); }
}

void enterIdent() {
  mode = MODE_IDENT;
  paintIdent();
  Serial.println(F("identify mode. Every window of the lit column shows its own number."));
  Serial.println(F("NOTE 1 reads 13. LENGTH reads 014. GATE reads 0015."));
  Serial.println(F("A wrong number means the chain order or the window map is wrong."));
  Serial.println(F("PROGRAM and TRIGGER stay dark. They are not fitted."));
  Serial.print(F("column "));
  if (activeColumn == 0) Serial.println(F("0, THE WHOLE PANEL IS LIT"));
  else { Serial.print(activeColumn); Serial.println(F(" is lit. Send 1 to 5 to change it.")); }
}

void enterDigWalk() {
  mode = MODE_DIGWALK;
  walkIndex = 0;
  lastWalkMs = 0;
  Serial.println(F("digit walk. Every segment lights on one digit register."));
  Serial.print(F("It covers all "));
  Serial.print(CHIPS);
  Serial.println(F(" chips, nearest the Arduino first."));
}

void enterSegWalk() {
  mode = MODE_SEGWALK;
  walkIndex = 0;
  lastWalkMs = 0;
  Serial.println(F("segment walk. One bit lights on every digit of every chip."));
}

// n is 0 to 47. Chip = n / 8. Digit register = n % 8.
void holdDigit(uint8_t n) {
  if (n >= CHIPS * 8) {
    Serial.print(F("digit register must be 0 to "));
    Serial.println(CHIPS * 8 - 1);
    return;
  }
  uint8_t chip = (uint8_t)(n / 8);
  uint8_t d    = (uint8_t)(n % 8);
  mode = MODE_HOLD;
  fbClear();
  fbSet(chip, d, 0xFF);
  fbFlush();
  Serial.print(F("hold chain "));
  Serial.print(chip + 1);
  Serial.print(F(" of "));
  Serial.print(CHIPS);
  Serial.print(F(", chip "));
  Serial.print(CHIP_NAME[chip]);
  Serial.print(F(", digit register "));
  Serial.print(d);
  Serial.print(F(" (chip register 0x"));
  Serial.print(REG_DIGIT0 + d, HEX);
  Serial.println(F("), all eight bits on"));
  if (d >= CHIP_DIGITS[chip]) {
    Serial.print(F("NOTE this register has no display wired to it. "));
    Serial.print(CHIP_NAME[chip]);
    Serial.print(F(" uses "));
    Serial.print(CHIP_DIGITS[chip]);
    Serial.println(F(" registers only."));
  }
}

void holdSegment(uint8_t b) {
  if (b > 7) { Serial.println(F("segment bit must be 0 to 7")); return; }
  mode = MODE_HOLD;
  uint8_t data = (uint8_t)(1 << b);
  for (uint8_t c = 0; c < CHIPS; c++) {
    for (uint8_t d = 0; d < 8; d++) fb[c][d] = data;
  }
  fbFlush();
  Serial.print(F("hold segment bit ")); Serial.print(b);
  Serial.print(F(" (datasheet name ")); Serial.print(SEG_NAME[b]);
  Serial.println(F(") on every digit register of every chip"));
}

// Light every segment of every digit on ONE chip. This finds a chip in the
// chain, and it proves the chain position of the windows it lights.
void holdChip(uint8_t chip) {
  if (chip >= CHIPS) {
    Serial.print(F("chain position must be 1 to ")); Serial.println(CHIPS);
    return;
  }
  mode = MODE_HOLD;
  fbClear();
  for (uint8_t d = 0; d < 8; d++) fb[chip][d] = 0xFF;
  fbFlush();
  Serial.print(F("hold chain "));
  Serial.print(chip + 1);
  Serial.print(F(" of "));
  Serial.print(CHIPS);
  Serial.print(F(", chip "));
  Serial.print(CHIP_NAME[chip]);
  Serial.println(F(", every segment of every digit"));
  Serial.println(F("these windows must light:"));
  for (uint8_t w = 0; w < WINDOWS; w++) {
    if (winChip(w) != chip) continue;
    Serial.print(F("  "));
    printWinName(w);
    Serial.print(F("  "));
    Serial.print(winLabel(w));
    if (!fitted[w]) Serial.print(F("   NOT FITTED, it stays dark"));
    Serial.println();
  }
}

// Light every segment of ONE window. This names a window on the panel.
void holdWindow(uint8_t w) {
  mode = MODE_HOLD;
  fbClear();
  for (uint8_t i = 0; i < winDigits(w); i++) {
    fbSet(winChip(w), winReg[w][i], 0xFF);
  }
  fbFlush();
  Serial.print(F("hold window "));
  printWinName(w);
  Serial.print(F("  "));
  Serial.print(winLabel(w));
  Serial.print(F("  on chain "));
  Serial.print(winChip(w) + 1);
  Serial.print(F(", chip "));
  Serial.println(CHIP_NAME[winChip(w)]);
  if (!fitted[w]) {
    Serial.println(F("THIS WINDOW IS NOT FITTED. Dark is the expected result."));
  }
}

void runDigWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;

  uint8_t chip = (uint8_t)(walkIndex / 8);
  uint8_t d    = (uint8_t)(walkIndex % 8);

  fbClear();
  fbSet(chip, d, 0xFF);
  fbFlush();

  Serial.print(F("CHAIN "));
  Serial.print(chip + 1);
  Serial.print(F(" of "));
  Serial.print(CHIPS);
  Serial.print(F("   CHIP "));
  Serial.print(CHIP_NAME[chip]);
  Serial.print(F("   DIGIT REGISTER "));
  Serial.print(d);
  Serial.print(F("   chip register 0x"));
  Serial.print(REG_DIGIT0 + d, HEX);
  if (d >= CHIP_DIGITS[chip]) Serial.print(F("   no display wired"));
  Serial.println();

  walkIndex = (uint8_t)((walkIndex + 1) % (CHIPS * 8));
}

void runSegWalk() {
  uint32_t now = millis();
  if (lastWalkMs != 0 && now - lastWalkMs < WALK_MS) return;
  lastWalkMs = now;
  uint8_t data = (uint8_t)(1 << walkIndex);
  for (uint8_t c = 0; c < CHIPS; c++) {
    for (uint8_t d = 0; d < 8; d++) fb[c][d] = data;
  }
  fbFlush();
  Serial.print(F("SEGMENT BIT ")); Serial.print(walkIndex);
  Serial.print(F("   datasheet name ")); Serial.println(SEG_NAME[walkIndex]);
  walkIndex = (uint8_t)((walkIndex + 1) & 0x07);
}

// ---------------------------------------------------------------- reporting

void printMaps() {
  Serial.println(F("--- paste these lines into the sketch ---"));
  Serial.println(F("uint8_t winReg[WINDOWS][4] = {"));
  for (uint8_t w = 0; w < WINDOWS; w++) {
    Serial.print(F("  { "));
    for (uint8_t i = 0; i < 4; i++) {
      if (winReg[w][i] == 0xFF) Serial.print(F("0xFF"));
      else                      Serial.print(winReg[w][i]);
      if (i < 3) Serial.print(F(", "));
    }
    Serial.print(w == WINDOWS - 1 ? F(" }    // ") : F(" },   // "));
    printWinName(w);
    Serial.print(' ');
    Serial.println(winLabel(w));
  }
  Serial.println(F("};"));
  Serial.println(F("uint8_t segBit[WINDOWS][7] = {"));
  for (uint8_t w = 0; w < WINDOWS; w++) {
    Serial.print(F("  { "));
    for (uint8_t i = 0; i < 7; i++) {
      Serial.print(segBit[w][i]);
      if (i < 6) Serial.print(F(", "));
    }
    Serial.print(w == WINDOWS - 1 ? F(" }    // ") : F(" },   // "));
    printWinName(w);
    Serial.print(' ');
    Serial.print(winLabel(w));
    Serial.println(F(", order A B C D E F G"));
  }
  Serial.println(F("};"));
  Serial.println(F("----------------------------------------"));
}

void printWindows() {
  Serial.println(F("col  lit  chain  chip  window  digits  registers L to R  fitted  label"));
  for (uint8_t w = 0; w < WINDOWS; w++) {
    Serial.print(F(" "));
    Serial.print(winCol(w));
    Serial.print(F("   "));
    Serial.print(winIsLit(w) ? F("on ") : F("off"));
    Serial.print(F("    "));
    Serial.print(winChip(w) + 1);
    Serial.print(F("    "));
    Serial.print(CHIP_NAME[winChip(w)]);
    if (strlen(CHIP_NAME[winChip(w)]) < 3) Serial.print(' ');
    Serial.print(F("   "));
    printWinName(w);
    Serial.print(F("     "));
    Serial.print(winDigits(w));
    Serial.print(F("      "));
    for (uint8_t i = 0; i < 4; i++) {
      if (winReg[w][i] == 0xFF) Serial.print(F("-  "));
      else { Serial.print(winReg[w][i]); Serial.print(F("  ")); }
    }
    Serial.print(F("       "));
    Serial.print(fitted[w] ? F("yes ") : F("NO  "));
    Serial.print(F("   "));
    Serial.println(winLabel(w));
  }
}

void printScanWarning() {
  bool any = false;
  for (uint8_t w = 0; w < WINDOWS; w++) {
    for (uint8_t i = 0; i < winDigits(w); i++) {
      if (winReg[w][i] != 0xFF && winReg[w][i] > scanLimit) {
        if (!any) {
          Serial.println(F("WARNING the scan limit hides digits on these windows:"));
          any = true;
        }
        Serial.print(F("  "));
        printWinName(w);
        Serial.print(F("  "));
        Serial.print(winLabel(w));
        Serial.print(F("   register "));
        Serial.println(winReg[w][i]);
      }
    }
  }
}

// Count the lit digits of one chip. A window that is not fitted draws
// nothing, so it does not count.
uint8_t litDigitsOnChip(uint8_t chip) {
  uint8_t n = 0;
  for (uint8_t w = 0; w < WINDOWS; w++) {
    if (winChip(w) != chip) continue;
    if (!fitted[w]) continue;
    if (!winIsLit(w)) continue;
    n = (uint8_t)(n + winDigits(w));
  }
  return n;
}

void printCurrent() {
  // One chip takes about 180 mA while it lights eight segments of one digit.
  // A chip steps through (scanLimit + 1) digit slots, and a blank slot draws
  // nothing, so the average follows the lit digit count. The peak counts the
  // chips that can light a digit at the same moment. The chips free-run, so
  // the peak assumes they all do.
  uint8_t  chipsLit  = 0;
  uint16_t digitsLit = 0;
  for (uint8_t c = 0; c < CHIPS; c++) {
    uint8_t n = litDigitsOnChip(c);
    if (n > 0) chipsLit++;
    digitsLit = (uint16_t)(digitsLit + n);
  }
  uint16_t duty = (uint16_t)(2 * intensity + 1);
  uint16_t peak = (uint16_t)(180U * chipsLit);
  uint16_t avg  = (uint16_t)(((uint32_t)180U * duty * digitsLit)
                             / (32UL * (uint32_t)(scanLimit + 1)));
  Serial.print(F("current     about "));
  Serial.print(avg);
  Serial.print(F(" mA average, about "));
  Serial.print(peak);
  Serial.println(F(" mA peak with every segment on"));
  Serial.print(F("            "));
  Serial.print(digitsLit);
  Serial.print(F(" lit digits on "));
  Serial.print(chipsLit);
  Serial.println(F(" chips"));
  if (chipsLit > 2) {
    Serial.println(F("            WARNING more than two chips light at once."));
    Serial.println(F("            Pick one column with 1 to 5, or use an external 5 V supply."));
  }
  Serial.println(F("            display test ignores the intensity and takes the peak"));
  Serial.println(F("            NOT MEASURED on this board"));
}

void printColumns() {
  Serial.print(F("column      "));
  if (activeColumn == 0) Serial.println(F("0, THE WHOLE PANEL"));
  else                   Serial.println(activeColumn);
  for (uint8_t col = 1; col <= COLUMNS; col++) {
    Serial.print(activeColumn == col ? F(" >") : F("  "));
    Serial.print(col);
    Serial.print(F("  "));
    for (uint8_t w = 0; w < WINDOWS; w++) {
      if (winCol(w) != col) continue;
      printWinName(w);
      Serial.print(' ');
      Serial.print(winLabel(w));
      if (!fitted[w]) Serial.print(F(" (NOT FITTED)"));
      Serial.print(F(" / "));
    }
    Serial.println();
  }
  Serial.println(F("  the column numbers run by rising PCB X."));
  Serial.println(F("  NOTHING PROVES THAT IS LEFT TO RIGHT ON THE PANEL."));
  Serial.println(F("  Read the names, and renumber WIN_COL if it reads the other way."));
}

// A map change on a blanked window shows nothing. Say so, or the human reads
// a working change as a dead window.
void warnIfNotLit(uint8_t w) {
  if (winIsLit(w)) return;
  Serial.print(F("NOTE this window sits in column "));
  Serial.print(winCol(w));
  Serial.print(F(", and column "));
  Serial.print(activeColumn);
  Serial.println(F(" is lit, so it stays blank."));
  Serial.print(F("Send "));
  Serial.print(winCol(w));
  Serial.println(F(" to light it."));
}

void selectColumn(uint8_t col) {
  activeColumn = col;
  repaintMode();
  if (col == 0) {
    Serial.println(F("THE WHOLE PANEL IS LIT. The Arduino may not supply it."));
    Serial.println(F("Send 1 to 5 to go back to one column."));
  } else {
    Serial.print(F("column "));
    Serial.print(col);
    Serial.println(F(" lights. Every other window is blank."));
    for (uint8_t w = 0; w < WINDOWS; w++) {
      if (winCol(w) != col) continue;
      Serial.print(F("  "));
      printWinName(w);
      Serial.print(F("  "));
      Serial.print(winLabel(w));
      Serial.print(F("   chain "));
      Serial.print(winChip(w) + 1);
      Serial.print(F(", chip "));
      Serial.print(CHIP_NAME[winChip(w)]);
      if (!fitted[w]) Serial.print(F("   NOT FITTED, it stays dark"));
      Serial.println();
    }
  }
  printCurrent();
}

void printInfo() {
  Serial.println(F("== step settings 7-segment test, all six chips =="));
  Serial.print(F("pins        DIN=")); Serial.print(PIN_DIN);
  Serial.print(F(" LOAD="));           Serial.print(PIN_LOAD);
  Serial.print(F(" CLK="));            Serial.println(PIN_CLK);
  Serial.print(F("chain       "));
  for (uint8_t c = 0; c < CHIPS; c++) {
    Serial.print(CHIP_NAME[c]);
    if (c < CHIPS - 1) Serial.print(F(" -> "));
  }
  Serial.println();
  Serial.println(F("            the chip FURTHEST from the Arduino takes the FIRST word"));
  Serial.print(F("frame       "));
  Serial.print(CHIPS * 2);
  Serial.println(F(" bytes, and 8 frames paint every digit"));
  Serial.print(F("mode        "));
  switch (mode) {
    case MODE_COUNT:   Serial.println(F("count")); break;
    case MODE_IDENT:   Serial.println(F("identify")); break;
    case MODE_ENCODER: Serial.println(F("encoder follow")); break;
    case MODE_DIGWALK: Serial.println(F("digit walk")); break;
    case MODE_SEGWALK: Serial.println(F("segment walk")); break;
    case MODE_HOLD:    Serial.println(F("hold")); break;
    default:           Serial.println(F("blank")); break;
  }
  Serial.print(F("intensity   0x")); Serial.println(intensity, HEX);
  Serial.print(F("scan limit  0x")); Serial.print(scanLimit, HEX);
  Serial.print(F("  ("));            Serial.print(scanLimit + 1);
  Serial.println(F(" digits scan, 8 are needed)"));
  printScanWarning();
  Serial.println(F("decode      no decode, raw segments"));
  Serial.print(F("disp test   ")); Serial.println(dispTest ? F("ON") : F("off"));
  Serial.print(F("count       ")); Serial.println(counter);
  Serial.print(F("step        ")); Serial.print(stepMs); Serial.println(F(" ms"));
  printCurrent();
  Serial.println();
  printColumns();
  Serial.println();
  printWindows();
  Serial.println();
  Serial.println(F("WHAT IS MEASURED AND WHAT IS ASSUMED"));
  Serial.println(F("  measured  VOLUME 2-digit map, LENGTH 3-digit map,"));
  Serial.println(F("            GATE 4-digit map, GATE digit order 6 3 4 5"));
  Serial.println(F("  assumed   every other 2-digit window wires like VOLUME"));
  Serial.println(F("  assumed   every other 3-digit window wires like LENGTH"));
  Serial.println(F("  assumed   TRIGGER takes the GATE digit order"));
  Serial.println(F("  the human ratified the type rule on 2026-12-18."));
  Serial.println(F("  It is a DECISION and not a measurement. Check each type."));
  Serial.println();
  Serial.println(F("A dark display? Check in this order:"));
  Serial.println(F("  0 CHECK THE COLUMN FIRST. Only one column lights, so twelve"));
  Serial.println(F("      windows are blank BY DESIGN. Send 0 to light them all,"));
  Serial.println(F("      or send the column number from the table above."));
  Serial.println(F("  1 read the supply CURRENT, not the voltage"));
  Serial.println(F("  2 confirm every chip sits in its socket"));
  Serial.println(F("  3 confirm BOTH temporary chain wires are removed:"));
  Serial.println(F("      Arduino pin 8 to U28 chip pin 1, and"));
  Serial.println(F("      U28 chip pin 24 to U31 chip pin 1"));
  Serial.println(F("  4 send g to re-send the config, then + to raise the intensity"));
  Serial.println(F("  5 send y 13 to light one window, then c 1 to light one chip"));
  Serial.println(F("  6 a dark chain position, AND every position after it, means"));
  Serial.println(F("      the DOUT to DIN link of that chip is open"));
  Serial.println(F("  7 PROGRAM and TRIGGER are NOT FITTED and must stay dark"));
}

void printHelp() {
  Serial.println(F("commands"));
  Serial.println(F("  ?          this list"));
  Serial.println(F("  i          state, the window table and the dark-display order"));
  Serial.println(F("  1 .. 5     light ONE front panel column of three windows"));
  Serial.println(F("  0          light the WHOLE PANEL. The Arduino may not supply it."));
  Serial.println(F("  n          count mode, the lit column counts"));
  Serial.println(F("  w          identify mode, the lit column shows its own numbers"));
  Serial.println(F("  u          ENCODER MODE. A window lights while its knob turns,"));
  Serial.println(F("               and for 5 seconds after it settles. It ignores the"));
  Serial.println(F("               column, and it is the lightest load of any mode."));
  Serial.println(F("  e          blank every digit register on every chip"));
  Serial.println(F("  t          display test on or off. IT TAKES THE FULL CURRENT."));
  Serial.println(F("  g          re-send the config registers"));
  Serial.println(F("  +  -       intensity up or down"));
  Serial.println(F("  k          scan limit, 8 then 7 then 5 digits"));
  Serial.println(F("  f <ms>     count step time, 50 to 2000"));
  Serial.println(F("  z          counter back to zero"));
  Serial.println(F("  D          walk all 48 digit registers, every segment on"));
  Serial.println(F("  d <n>      hold digit register n, 0 to 47"));
  Serial.println(F("               n / 8 is the chain position, n % 8 is the register"));
  Serial.println(F("  S          walk the segment bits on every digit of every chip"));
  Serial.println(F("  s <n>      hold segment bit n, 0 to 7, on every digit"));
  Serial.println(F("  c <n>      hold chain position n, 1 to 6, every segment on"));
  Serial.println(F("  y <win>    hold one window, every segment on"));
  Serial.println(F("  x <win>    mark a window fitted or not fitted"));
  Serial.println(F("  o <win> .. set the digit registers of one window, left to right"));
  Serial.println(F("  m <win> .. set the segment map of one window, order A to G"));
  Serial.println(F("  r          reset every map to the built-in default"));
  Serial.println(F("  p          print every map as C code"));
  Serial.println(F("  b          read both 165 chains NOW and print everything"));
  Serial.println(F("  v          encoder and button log on or off"));
  Serial.println(F("  a          zero every encoder count and error count"));
  Serial.println();
  Serial.println(F("<win> is a designator number: 13 14 15 16 17 18 19 20 21 22"));
  Serial.println(F("23 24 25 26 27. Send i for the window table."));
  Serial.println();
  Serial.println(F("THE COLUMN LIMIT. The count mode and the identify mode light"));
  Serial.println(F("three windows and blank the other twelve, because the Arduino"));
  Serial.println(F("cannot supply the whole panel. The diagnostic holds, d D s S c"));
  Serial.println(F("and y, ignore the column and are safe on their own."));
  Serial.println();
  Serial.println(F("the twelve encoders and their buttons"));
  Serial.println(F("  Turn a knob or press its shaft and the port names it."));
  Serial.println(F("  Four quadrature steps make one detent on most parts."));
  Serial.println(F("  UP and DOWN are the net sense, NOT a proven direction."));
  Serial.println(F("  A rising bad transition count means a bouncing contact"));
  Serial.println(F("  or a wrong bit in the table."));
  Serial.println(F("  BUTTONS ARE ACTIVE HIGH on this board. A press reads 1."));
  Serial.println();
  Serial.println(F("examples"));
  Serial.println(F("  y 21                  light CC1 VALUE, to name it on the panel"));
  Serial.println(F("  c 3                   light every window of chain 3, chip U30"));
  Serial.println(F("  o 15 6 3 4 5          GATE reads registers 6, 3, 4, 5 left to right"));
  Serial.println(F("  m 14 4 0 1 5 6 3 2    LENGTH takes the measured 3-digit map"));
  Serial.println();
  Serial.println(F("how to bring up a window that reads wrong"));
  Serial.println(F("  0 send its column number, so the count mode shows it later."));
  Serial.println(F("    The holds in steps 1, 2 and 4 ignore the column."));
  Serial.println(F("  1 send y with its number. Every bar must light."));
  Serial.println(F("    Nothing lights means the digit registers are wrong, or the"));
  Serial.println(F("    window is open. Send c with its chain position to split those."));
  Serial.println(F("  2 send D. One digit lights at a time and the port names its"));
  Serial.println(F("    chain position and its register. Write down the register of"));
  Serial.println(F("    each digit of the window, leftmost first."));
  Serial.println(F("  3 send o with the window number and those registers."));
  Serial.println(F("  4 send S. One segment lights on every digit and the port names"));
  Serial.println(F("    its bit. Read the bars. Write down the bit of segment A, then"));
  Serial.println(F("    B, up to G. A is the top bar. G is the middle bar."));
  Serial.println(F("  5 send m with the window number and those seven bits."));
  Serial.println(F("  6 send n. The window must now count."));
  Serial.println(F("  7 send p and paste the lines into this sketch."));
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
  uint8_t vals[9];

  switch (cmd) {
    case '?': printHelp(); break;
    case 'i': printInfo(); break;
    case 'n': enterCount(); break;
    case 'w': enterIdent(); break;
    case 'u': enterEncoderMode(); break;

    // The column picker. 1 to 5 light three windows. 0 lights the panel.
    case '0': case '1': case '2': case '3': case '4': case '5':
      selectColumn((uint8_t)(cmd - '0'));
      break;

    case 'e':
      mode = MODE_BLANK;
      blankAll();
      Serial.println(F("blanked every digit register on every chip"));
      break;

    case 't':
      if (!dispTest) {
        Serial.println(F("WARNING display test ignores the intensity register."));
        Serial.print(F("It takes about "));
        Serial.print(180U * CHIPS);
        Serial.println(F(" mA. A USB port cannot supply that."));
        Serial.println(F("A sagging rail drops a MAX7219 below its power-on reset,"));
        Serial.println(F("and the chip then reads as dark or partial. Use an"));
        Serial.println(F("external 5 V supply. Send t again to turn it off."));
      }
      dispTest = !dispTest;
      sendAll(REG_DISPTEST, dispTest ? 1 : 0);
      Serial.print(F("display test "));
      Serial.println(dispTest ? F("ON") : F("off"));
      break;

    case 'g':
      writeConfig();
      fbInvalidate();   // The chips may have reset, so send every frame.
      repaintMode();
      Serial.print(F("config re-sent to all "));
      Serial.print(CHIPS);
      Serial.println(F(" chips"));
      break;

    case '+':
      if (intensity < 0x0F) intensity++;
      sendAll(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      printCurrent();
      break;

    case '-':
      if (intensity > 0x01) intensity--;   // Clamped at 1. Zero reads as dead.
      sendAll(REG_INTENS, intensity);
      Serial.print(F("intensity 0x")); Serial.println(intensity, HEX);
      printCurrent();
      break;

    case 'k':
      // Eight digits, then seven, then five. Eight is the only limit that
      // covers every window. CC1 PARAMETER and NOTE 4 reach register 7.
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
      if (readNumbers(rest, vals, 1) != 1) {
        Serial.print(F("send d then 0 to ")); Serial.println(CHIPS * 8 - 1);
        break;
      }
      holdDigit(vals[0]);
      break;
    }

    case 's': {
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send s then a bit number")); break; }
      holdSegment(vals[0]);
      break;
    }

    case 'c': {
      if (readNumbers(rest, vals, 1) != 1) {
        Serial.print(F("send c then a chain position, 1 to ")); Serial.println(CHIPS);
        break;
      }
      if (vals[0] < 1 || vals[0] > CHIPS) {
        Serial.print(F("chain position must be 1 to ")); Serial.println(CHIPS);
        break;
      }
      holdChip((uint8_t)(vals[0] - 1));
      break;
    }

    case 'y': {
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send y then a window number")); break; }
      uint8_t w = winFromDesig(vals[0]);
      if (w == 0xFF) { Serial.println(F("no window has that number. Send i for the table.")); break; }
      holdWindow(w);
      break;
    }

    case 'x': {
      if (readNumbers(rest, vals, 1) != 1) { Serial.println(F("send x then a window number")); break; }
      uint8_t w = winFromDesig(vals[0]);
      if (w == 0xFF) { Serial.println(F("no window has that number. Send i for the table.")); break; }
      fitted[w] = !fitted[w];
      printWinName(w);
      Serial.print(F("  "));
      Serial.print(winLabel(w));
      Serial.println(fitted[w] ? F("  marked FITTED") : F("  marked NOT FITTED"));
      break;
    }

    case 'o': {
      uint8_t got = (uint8_t)readNumbers(rest, vals, 5);
      if (got < 2) {
        Serial.println(F("send o, then a window number, then its digit registers"));
        Serial.println(F("give them LEFT TO RIGHT, one for each digit"));
        break;
      }
      uint8_t w = winFromDesig(vals[0]);
      if (w == 0xFF) { Serial.println(F("no window has that number. Send i for the table.")); break; }
      uint8_t n = winDigits(w);
      if (got - 1 != n) {
        printWinName(w);
        Serial.print(F(" holds "));
        Serial.print(n);
        Serial.println(F(" digits, so give that many registers"));
        break;
      }
      for (uint8_t i = 1; i <= n; i++) {
        if (vals[i] > 7) { Serial.println(F("a register number must be 0 to 7")); return; }
      }
      // Two digits on one register means a typo. The walk would show it.
      for (uint8_t i = 1; i <= n; i++) {
        for (uint8_t k = (uint8_t)(i + 1); k <= n; k++) {
          if (vals[i] == vals[k]) {
            Serial.println(F("two digits cannot share one register - check the list"));
            return;
          }
        }
      }
      for (uint8_t i = 0; i < 4; i++) {
        winReg[w][i] = (i < n) ? vals[i + 1] : 0xFF;
      }
      Serial.print(F("digit map set for "));
      printWinName(w);
      Serial.println();
      printWindows();
      printScanWarning();
      warnIfNotLit(w);
      enterCount();
      break;
    }

    case 'm': {
      if (readNumbers(rest, vals, 8) != 8) {
        Serial.println(F("send m, then a window number, then seven bits for A to G"));
        break;
      }
      uint8_t w = winFromDesig(vals[0]);
      if (w == 0xFF) { Serial.println(F("no window has that number. Send i for the table.")); break; }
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
      for (uint8_t i = 0; i < 7; i++) segBit[w][i] = vals[i + 1];
      Serial.print(F("segment map set for "));
      printWinName(w);
      Serial.println();
      printMaps();
      warnIfNotLit(w);
      enterCount();
      break;
    }

    case 'r':
      resetMaps();
      Serial.println(F("every map is back to the built-in default"));
      printWindows();
      enterCount();
      break;

    case 'p': printMaps(); break;

    case 'b': printInputs(); break;

    case 'v':
      inputLog = !inputLog;
      Serial.print(F("encoder and button log "));
      Serial.println(inputLog ? F("ON") : F("off"));
      break;

    case 'a':
      for (uint8_t c = 0; c < CONTROLS; c++) {
        encSteps[c] = 0;
        encErrors[c] = 0;
        encFrac[c] = 0;
        encDetents[c] = 0;
        encDetentsB[c] = 0;
      }
      Serial.println(F("every encoder count and error count is zero"));
      break;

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

  // The two 74HC165 chains. SH/LD parks HIGH, which is the shift state.
  // The inputs carry their own 4K7 pull resistors, so NEVER use INPUT_PULLUP
  // here - an internal pull-up would fight the 4K7 pull-down on a button.
  pinMode(PIN_ENC_LOAD, OUTPUT);
  pinMode(PIN_ENC_CLK,  OUTPUT);
  pinMode(PIN_ENC_QH,   INPUT);
  pinMode(PIN_BTN_LOAD, OUTPUT);
  pinMode(PIN_BTN_CLK,  OUTPUT);
  pinMode(PIN_BTN_QH,   INPUT);
  digitalWrite(PIN_ENC_LOAD, HIGH);
  digitalWrite(PIN_BTN_LOAD, HIGH);
  digitalWrite(PIN_ENC_CLK,  LOW);
  digitalWrite(PIN_BTN_CLK,  LOW);

  resetMaps();
  for (uint8_t w = 0; w < WINDOWS; w++) fitted[w] = true;
  // U26 TRIGGER and U27 PROGRAM wait for their sockets, 2026-12-23.
  fitted[winFromDesig(26)] = false;
  fitted[winFromDesig(27)] = false;

  Serial.begin(115200);
  delay(200);

  writeConfig();
  blankAll();

  // Take a first reading so the decoder starts from the real idle state.
  // Without this every encoder reports a false step on the first poll.
  readChain(PIN_ENC_LOAD, PIN_ENC_CLK, PIN_ENC_QH, encRaw, ENC_BYTES);
  readChain(PIN_BTN_LOAD, PIN_BTN_CLK, PIN_BTN_QH, btnRaw, BTN_BYTES);
  for (uint8_t c = 0; c < CONTROLS; c++) {
    uint8_t a = rawBit(encRaw, pgm_read_byte(&ENC_A_BIT[c])) ? 1 : 0;
    uint8_t b = rawBit(encRaw, pgm_read_byte(&ENC_B_BIT[c])) ? 1 : 0;
    encState[c] = (uint8_t)((a << 1) | b);
    btnDown[c]  = rawBit(btnRaw, pgm_read_byte(&BTN_BIT[c]));
  }

  printInfo();
  Serial.println();
  printInputs();
  Serial.println();
  Serial.println(F("send ? for the command list"));
  enterCount();
}

void loop() {
  pollSerial();

  // Poll the inputs every pass. A quadrature step must not be missed, and
  // the display work costs only about 5 ms once per step period.
  pollInputs();

  if (mode == MODE_COUNT) {
    uint32_t now = millis();
    if (now - lastStepMs >= stepMs) {
      lastStepMs = now;
      paintCount();
      counter++;
    }
  } else if (mode == MODE_ENCODER) {
    runEncoderMode();
  } else if (mode == MODE_DIGWALK) {
    runDigWalk();
  } else if (mode == MODE_SEGWALK) {
    runSegWalk();
  }
}
