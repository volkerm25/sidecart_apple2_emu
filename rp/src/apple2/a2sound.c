/**
 * File: a2sound.c
 * Description: The Apple's speaker on the ST's YM2149 (see a2sound.h).
 * License: GPL v3
 */

#include "a2sound.h"

#include "a2machine.h"
#include "a2window.h"

static uint16_t blocks;

// The YM2149 volume nearest to k/16 of the full level; a volume step is
// about 3 dB (half the level every two steps).
static const uint8_t volumeOfSixteenths[17] = {0,  7,  9,  10, 11, 12,
                                               12, 13, 13, 13, 14, 14,
                                               14, 14, 15, 15, 15};

uint8_t a2sound_volume(uint32_t high) {
  uint32_t sixteenths =
      (high * 16 + A2MACHINE_SPEAKER_SLOT_CYCLES / 2) /
      A2MACHINE_SPEAKER_SLOT_CYCLES;
  if (sixteenths > 16) sixteenths = 16;
  return volumeOfSixteenths[sixteenths];
}

void a2sound_frame(void) {
  const uint16_t *slots = a2machine_speakerSlots();
  volatile uint16_t *block = A2WINDOW_WORDS(
      A2WINDOW_SAMPLES_OFFSET +
      (blocks % A2WINDOW_SAMPLE_BLOCKS) * A2WINDOW_SAMPLE_BLOCK);
  // Two samples per word: the ST reads the high byte first.
  for (int i = 0; i < A2WINDOW_SAMPLE_BLOCK; i += 2) {
    block[i / 2] = (uint16_t)((a2sound_volume(slots[i]) << 8) |
                              a2sound_volume(slots[i + 1]));
  }
  blocks++;
  A2WINDOW_WORDS(A2WINDOW_SAMPLE_COUNT_OFFSET)[0] = blocks;
}

void a2sound_init(void) {
  blocks = 0;
  volatile uint16_t *samples = A2WINDOW_WORDS(A2WINDOW_SAMPLES_OFFSET);
  for (int i = 0; i < A2WINDOW_SAMPLE_BLOCKS * A2WINDOW_SAMPLE_BLOCK / 2;
       i++) {
    samples[i] = 0;
  }
  A2WINDOW_WORDS(A2WINDOW_SAMPLE_COUNT_OFFSET)[0] = 0;
}
