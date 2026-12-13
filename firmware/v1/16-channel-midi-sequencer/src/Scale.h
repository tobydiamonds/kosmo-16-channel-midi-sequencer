#ifndef Scale_h
#define Scale_h

// Scale holds the note sets of the channel Scale field, and the degree arithmetic that the
// chord machine needs.
//
// A scale is a 12-bit pitch-class mask. Bit n is semitone n above the ROOT. The whole table
// is eight bytes, and "is this note in the scale" is one bit test.
//
// 🔑 **The mask is relative to the root, not to a key.** There is no track-level key field
// in the data model. The chord machine takes its root from NOTE 1 of the step, so the root
// is in the scale by definition and every other note is counted in degrees from it.
//
// ⚠️ **FOUR SCALES, by the decision of 2026-10-05: the set grows only after these four
// work.** docs/16-channel-sequencer.md -> "Scale" holds the fourteen-scale roadmap.
//
// ⚠️⚠️ **THE INDEX ORDER BELOW IS A READING, NOT A DECISION.** The documents fix only
// index 0 as Chromatic. The order here follows the four-scale table of the same document.
// The fourteen-scale roadmap table lists the scales in a DIFFERENT order, so these indexes
// must be pinned again before the set grows — a channel Scale value is a saved byte.
//
// ✅ **The snap rule IS implemented here**, and the chord machine uses it to place the two
// notes above the root. ⚠️ No machine applies the scale as a note LOCK on its output yet.
// See open question 10, which also asks WHEN a note lock would run.

#include <Arduino.h>

namespace Music {

static const uint8_t SCALE_COUNT = 4;

// Bit n is semitone n above the root.
//   0  Chromatic          all 12
//   1  Pentatonic Major   0 2 4 7 9
//   2  Pentatonic Minor   0 3 5 7 10
//   3  Blues              0 3 5 6 7 10
static const uint16_t SCALE_MASKS[SCALE_COUNT] = { 0x0FFF, 0x0295, 0x04A9, 0x04E9 };

// The display codes of the four scales. ⚠️ A 7-segment digit cannot form the M of PMa and
// PMI, and the two differ only by the case of that M. See open question 9.
static const char *const SCALE_NAMES[SCALE_COUNT] = { "CHr", "PMa", "PMI", "BLU" };

// The mask of one scale index. An index outside the set reads as Chromatic.
inline uint16_t Mask(uint8_t scaleIndex) {
  if (scaleIndex >= SCALE_COUNT) return SCALE_MASKS[0];
  return SCALE_MASKS[scaleIndex];
}

inline const char *Name(uint8_t scaleIndex) {
  if (scaleIndex >= SCALE_COUNT) return SCALE_NAMES[0];
  return SCALE_NAMES[scaleIndex];
}

// The count of notes in one octave of the scale.
inline uint8_t NotesPerOctave(uint16_t mask) {
  uint8_t count = 0;
  for (uint8_t bit = 0; bit < 12; bit++) if ((mask >> bit) & 1) count++;
  return count;
}

// True when a note sits in the scale. semitonesFromRoot may be any positive offset.
inline bool InScale(uint16_t mask, uint8_t semitonesFromRoot) {
  return ((mask >> (semitonesFromRoot % 12)) & 1) != 0;
}

// Snap() returns the nearest note of the scale to one offset above the root.
// It is the rule the documents settle: nearest note in the scale, and on a TIE the LOWER
// note. Testing the low side first at each distance IS the tie rule.
// semitonesFromRoot may be any offset. The result may sit in the next octave.
// 🔑 With the chromatic mask every note is in the scale, so d is 0 and the offset is
// returned unchanged.
inline int16_t Snap(uint16_t mask, int16_t semitonesFromRoot) {
  if (mask == 0) return semitonesFromRoot;

  for (int16_t d = 0; d <= 12; d++) {
    const int16_t low = (int16_t)(semitonesFromRoot - d);
    if (low >= 0 && InScale(mask, (uint8_t)(low % 12))) return low;
    const int16_t high = (int16_t)(semitonesFromRoot + d);
    if (InScale(mask, (uint8_t)(high % 12))) return high;
  }
  return semitonesFromRoot;
}

// The count of semitones above the root for one scale degree.
// Degree 0 is the root. Degree 1 is the next note of the scale. The degree counts past the
// octave, so on a 5-note scale degree 5 is the root one octave up.
// It returns -1 when the mask holds no note.
inline int16_t SemitonesForDegree(uint16_t mask, uint16_t degree) {
  const uint8_t count = NotesPerOctave(mask);
  if (count == 0) return -1;

  const uint16_t octave = (uint16_t)(degree / count);
  const uint8_t  wanted = (uint8_t)(degree % count);

  uint8_t seen = 0;
  for (uint8_t bit = 0; bit < 12; bit++) {
    if (!((mask >> bit) & 1)) continue;
    if (seen == wanted) return (int16_t)(12 * octave + bit);
    seen++;
  }
  return -1;      // Unreachable. The loop always finds the wanted bit
}


// ---- note names ---------------------------------------------------------------------
//
// 🔑 **THE OCTAVE CONVENTION OF THIS FIRMWARE IS C4 = 60**, which is scientific pitch
// notation. The sequencer's own default proves it: `STEP_DEFAULT_NOTE_1` is 57 and its
// comment calls that A3, and 57 = A3 only when 60 = C4.
// Under that convention MIDI 36 is **C2**, which is also General MIDI "Bass Drum 1".
// ⚠️ Some instruments label MIDI 36 as C1 and some as C3. The number on the wire is the
// same. Read the number, not the label, when the two disagree.
static const char *const NOTE_LETTERS[12] = {
  "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

// Writes a note name such as "C2" or "F#2" into out, which needs 5 bytes.
// It writes "--" for an empty value.
inline void NoteName(uint8_t midiNote, char *out) {
  if (midiNote > 127) { out[0] = '-'; out[1] = '-'; out[2] = 0; return; }
  const char   *letter = NOTE_LETTERS[midiNote % 12];
  const int8_t  octave = (int8_t)(midiNote / 12) - 1;
  uint8_t i = 0;
  out[i++] = letter[0];
  if (letter[1] != 0) out[i++] = letter[1];
  if (octave < 0) out[i++] = '-';
  out[i++] = (char)('0' + (octave < 0 ? -octave : octave));
  out[i]   = 0;
}

// Returns the General MIDI percussion voice name of a note, or an empty string.
//
// 🔑🔑 **WHY THIS EXISTS: AN OCTAVE LABEL IS READ TWO WAYS AND A VOICE NAME IS NOT.**
// This firmware uses C4 = 60 and prints MIDI note 36 as "C2". Ableton Live, and many drum
// instruments, label the same note "C1". So the lane print gives the number, the name in
// this firmware's convention AND the voice name. "kick" cannot be read two ways.
//
// ⚠️ The range is 35 to 51, which is the part of the General MIDI percussion map the drum
// machine's eight default lanes use. A note outside it returns "", which prints nothing.
// ⚠️ These names describe the General MIDI map only. The external device decides the real
// voice, and a drum rack may map anything to any note.
inline const char *PercussionName(uint8_t midiNote) {
  switch (midiNote) {
    case 35: return "acoustic kick";
    case 36: return "kick";
    case 37: return "side stick";
    case 38: return "snare";
    case 39: return "clap";
    case 40: return "electric snare";
    case 41: return "low floor tom";
    case 42: return "closed hat";
    case 43: return "high floor tom";
    case 44: return "pedal hat";
    case 45: return "low tom";
    case 46: return "open hat";
    case 47: return "low-mid tom";
    case 48: return "high-mid tom";
    case 49: return "crash 1";
    case 50: return "high tom";
    case 51: return "ride 1";
    default: return "";
  }
}
}  // music namespace

#endif
