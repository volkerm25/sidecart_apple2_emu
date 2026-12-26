/**
 * File: a2disk.c
 * Description: The Disk II controller and drive (see a2disk.h).
 * License: GPL v3
 *
 * The track format is DOS 3.3's 16-sector format as "Beneath Apple DOS"
 * describes it: a sync gap, then per sector an address field (D5 AA 96,
 * volume, track, sector and their checksum in 4-and-4, DE AA EB), a short
 * gap, the data field (D5 AA AD, 342 6-bit values and a checksum in
 * 6-and-2, DE AA EB) and a gap before the next sector.
 */

#include "a2disk.h"

#include <stddef.h>

#define VOLUME 254
#define HALF_TRACKS A2DISK_HALF_TRACKS
#define CYCLES_PER_NIBBLE_SHIFT 5  // 32 cycles
// A bit stream's bits: 16 in 65 cycles, 4.06 cycles a bit (4 us at the
// Apple's 1.02 MHz is 4.08).
#define BITS_PER_LINE 16
#define CYCLES_PER_LINE 65
// After a pause, shifting in the last bits is enough to know the latch.
#define BITS_AFTER_PAUSE 64

// The controller's accesses run from RAM: in flash, core 1 shares the
// cache with core 0, which loads the next track at the same time.
#ifdef A2_HOST_TEST
#define A2DISK_IN_RAM
#else
#define A2DISK_IN_RAM __attribute__((section(".time_critical.a2disk")))
#endif

#define GAP1 320  // before sector 0
#define GAP2 6    // between address and data field
#define GAP3 27   // after the data field
#define ADDRESS_FIELD 14
#define DATA_FIELD 349
#define SECTOR_NIBBLES (ADDRESS_FIELD + GAP2 + DATA_FIELD + GAP3)

_Static_assert(GAP1 + A2DISK_SECTORS * SECTOR_NIBBLES == A2DISK_TRACK_NIBBLES,
               "the track's nibbles");

static const uint8_t *slotRom;
static volatile bool plugged;  // the card is in the slot (see a2disk.h)

// Controller and drive state, core 1 only.
static uint8_t phases;    // bit n: phase n on
static int halfTrack;     // 0 .. HALF_TRACKS - 1
static bool q6, q7;
static bool drive2;
static uint32_t lastNibble;  // the nibble number last read, cycle >> 5
static uint8_t latch;
// A bit stream's: where the head is, and the sequencer.
static uint32_t bitPos;     // the next bit to come under the head
static uint32_t lastCycle;  // of the last read
static uint32_t cycleRest;  // of the cycles to bits division
static uint8_t headWindow;  // the last four bits under the head
static bool oneWaiting;     // a 1 bit came after a complete byte
static uint16_t noise = 0xACE1u;

// Shared with core 0.
static volatile bool inserted;
static volatile bool motor;
static volatile int wantedHalfTrack = -1;
static volatile int loadedHalfTrack = -1;
static const uint8_t *volatile trackData;
static volatile uint32_t trackBits;  // 0: nibbles

void a2disk_init(const uint8_t *p5) {
  slotRom = p5;
  phases = 0;
  halfTrack = 0;
  q6 = q7 = false;
  drive2 = false;
  lastNibble = 0;
  latch = 0;
  bitPos = 0;
  lastCycle = 0;
  cycleRest = 0;
  headWindow = 0;
  oneWaiting = false;
  motor = false;
  wantedHalfTrack = inserted ? 0 : -1;
}

bool a2disk_available(void) { return slotRom != NULL; }

bool a2disk_present(void) { return plugged && slotRom != NULL; }

uint8_t a2disk_slotRom(uint8_t offset) { return slotRom[offset]; }

static A2DISK_IN_RAM void publishWantedTrack(void) {
  wantedHalfTrack = (inserted && !drive2) ? halfTrack : -1;
}

// A phase turned on pulls the head to the nearest half track that phase
// holds: half track h sits under phase h mod 4.
static A2DISK_IN_RAM void stepper(uint8_t phase, bool on) {
  if (on) {
    phases |= (uint8_t)(1u << phase);
    int delta = (phase - halfTrack) & 3;
    if (delta == 1 && halfTrack < HALF_TRACKS - 1) {
      halfTrack++;
    } else if (delta == 3 && halfTrack > 0) {
      halfTrack--;
    }
    publishWantedTrack();
  } else {
    phases &= (uint8_t)~(1u << phase);
  }
}

// The MC3470's noise where the disk has no flux changes: about three
// bits in ten are 1, as the WOZ reference suggests.
static A2DISK_IN_RAM uint8_t noiseBit(void) {
  noise = (uint16_t)((noise >> 1) ^ (-(noise & 1u) & 0xB400u));
  return (noise & 0xFF) < 77;
}

// A drive without a disk: no flux changes, so the amplifier reads noise.
// Programs that look for a second drive rely on that: an empty or missing
// drive gives them bytes without an address field, and an I/O error.
#define EMPTY_TRACK_BYTES 32
static uint8_t emptyTrack[EMPTY_TRACK_BYTES];  // in RAM, as the loop is

// The track under the head as a bit stream, or NULL.
static A2DISK_IN_RAM const uint8_t *bitTrack(uint32_t *bits) {
  if (drive2 || !inserted) {
    *bits = EMPTY_TRACK_BYTES * 8;
    return emptyTrack;
  }
  const uint8_t *track = trackData;
  *bits = trackBits;
  if (*bits == 0 || loadedHalfTrack != halfTrack) return NULL;
  return track;
}

// The bits that passed under the head up to cycle. In read mode (Q6 and Q7
// low) they go through the sequencer into the latch; otherwise they only
// pass.
static A2DISK_IN_RAM void advanceBits(uint32_t cycle, const uint8_t *data,
                                      uint32_t bits) {
  uint32_t scaled = cycle - lastCycle;
  lastCycle = cycle;
  if (scaled > (1u << 20)) scaled = 1u << 20;  // keeps the product in range
  scaled = scaled * BITS_PER_LINE + cycleRest;
  uint32_t count = 0;
  if (scaled < CYCLES_PER_LINE * 8) {
    // The usual case, a few cycles since the last access: no division.
    while (scaled >= CYCLES_PER_LINE) {
      scaled -= CYCLES_PER_LINE;
      count++;
    }
  } else {
    count = scaled / CYCLES_PER_LINE;
    scaled -= count * CYCLES_PER_LINE;
  }
  cycleRest = scaled;
  if (count == 0) return;
  uint32_t pos = bitPos;
  if (pos >= bits) pos %= bits;  // another track, maybe shorter
  bool shift = !q6 && !q7;
  if (count > BITS_AFTER_PAUSE || !shift) {
    uint32_t skip = shift ? count - BITS_AFTER_PAUSE : count;
    pos += skip;
    if (pos >= bits) pos %= bits;
    count -= skip;
  }
  uint8_t l = latch;
  uint8_t window = headWindow;
  bool waiting = oneWaiting;
  while (count > 0) {
    // Up to the end of the track, the bits of one byte at a time.
    uint32_t run = bits - pos;
    if (run > count) run = count;
    count -= run;
    const uint8_t *p = data + (pos >> 3);
    uint32_t avail = 8 - (pos & 7);
    uint32_t cur = (uint32_t)*p++ << (24 + (pos & 7));  // next bit: bit 31
    pos += run;
    if (pos == bits) pos = 0;
    while (run-- > 0) {
      if (avail == 0) {
        cur = (uint32_t)*p++ << 24;
        avail = 8;
      }
      uint8_t b = (uint8_t)(cur >> 31);
      cur <<= 1;
      avail--;
      // The drive's amplifier, as the WOZ reference has it: the bit a cell
      // late, and noise once four cells in a row had no flux change.
      window = (uint8_t)(((window << 1) | b) & 0x0F);
      b = window != 0 ? (uint8_t)((window >> 1) & 1) : noiseBit();
      if (!(l & 0x80)) {
        l = (uint8_t)((l << 1) | b);
      } else if (waiting) {
        // The byte stayed for the bit cell of the 1 after it.
        l = (uint8_t)(2 | b);
        waiting = false;
      } else {
        waiting = b;
      }
    }
  }
  bitPos = pos;
  latch = l;
  headWindow = window;
  oneWaiting = waiting;
}

// stream: the bit stream under the head, already advanced, or NULL.
static A2DISK_IN_RAM uint8_t readData(uint32_t cycle, const uint8_t *stream) {
  if (stream != NULL) return latch;
  const uint8_t *track = trackData;
  // The track is still on its way from the card.
  bool noTrack = loadedHalfTrack != halfTrack || track == NULL;
  uint32_t nibble = cycle >> CYCLES_PER_NIBBLE_SHIFT;
  if (nibble == lastNibble) return latch & 0x7F;  // the next not yet in
  lastNibble = nibble;
  latch = noTrack ? 0 : track[nibble % A2DISK_TRACK_NIBBLES];
  return latch;
}

A2DISK_IN_RAM uint8_t a2disk_io(uint8_t n, bool read, uint8_t bus,
                                uint32_t cycle) {
  // A bit stream: the bits up to now in the mode they came in.
  uint32_t bits;
  const uint8_t *stream = bitTrack(&bits);
  if (stream != NULL) advanceBits(cycle, stream, bits);
  if (n < 8) {
    stepper(n >> 1, n & 1);
  } else {
    switch (n) {
      case 0x8:
        motor = false;
        break;
      case 0x9:
        motor = true;
        break;
      case 0xA:
        drive2 = false;
        publishWantedTrack();
        break;
      case 0xB:
        drive2 = true;
        publishWantedTrack();
        break;
      case 0xC:
        q6 = false;
        break;
      case 0xD:
        // Q6 high clears the latch: the next byte starts at the next 1
        // bit, which copy protection uses to read a track out of step.
        if (stream != NULL && !q7) {
          latch = 0;
          oneWaiting = false;
        }
        q6 = true;
        break;
      case 0xE:
        q7 = false;
        break;
      default:
        q7 = true;
        break;
    }
  }
  if (!read || (n & 1) || q7) return bus;  // writing is not emulated
  if (q6) return 0x80;                      // write protected
  return readData(cycle, stream);
}

void a2disk_insert(bool in) {
  if (in) plugged = true;
  loadedHalfTrack = -1;
  inserted = in;
  wantedHalfTrack = (in && !drive2) ? halfTrack : -1;
}

int a2disk_wantedHalfTrack(void) { return wantedHalfTrack; }

int a2disk_wantedTrack(void) {
  int half = wantedHalfTrack;
  return half < 0 ? -1 : half / 2;
}

int a2disk_loadedHalfTrack(void) { return loadedHalfTrack; }

void a2disk_setTrack(int half, const uint8_t *data, uint32_t bits) {
  if (half < 0) {
    loadedHalfTrack = -1;
    return;
  }
  trackData = data;
  trackBits = bits;
  loadedHalfTrack = half;
}

bool a2disk_motorOn(void) { return motor; }

bool a2disk_state(A2StateIo io) {
  bool isPlugged = plugged;
  bool motorOn = motor;
  bool ok = io(&phases, sizeof(phases)) && io(&halfTrack, sizeof(halfTrack)) &&
            io(&q6, sizeof(q6)) && io(&q7, sizeof(q7)) &&
            io(&drive2, sizeof(drive2)) &&
            io(&lastNibble, sizeof(lastNibble)) && io(&latch, sizeof(latch)) &&
            io(&bitPos, sizeof(bitPos)) && io(&lastCycle, sizeof(lastCycle)) &&
            io(&cycleRest, sizeof(cycleRest)) && io(&headWindow, sizeof(headWindow)) &&
            io(&oneWaiting, sizeof(oneWaiting)) && io(&noise, sizeof(noise)) &&
            io(&motorOn, sizeof(motorOn)) && io(&isPlugged, sizeof(isPlugged));
  plugged = isPlugged;
  motor = motorOn;
  return ok;
}

void a2disk_stateLoaded(void) {
  if (halfTrack < 0 || halfTrack >= HALF_TRACKS) halfTrack = 0;
  if (noise == 0) noise = 0xACE1u;
  loadedHalfTrack = -1;
  publishWantedTrack();
}

// 6-bit values to disk bytes.
static const uint8_t writeTable[64] = {
    0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC,
    0xAD, 0xAE, 0xAF, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xBA,
    0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xCB, 0xCD, 0xCE, 0xCF, 0xD3, 0xD6,
    0xD7, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE5, 0xE6, 0xE7,
    0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF5,
    0xF6, 0xF7, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};

static uint8_t *put44(uint8_t *p, uint8_t value) {
  *p++ = (uint8_t)((value >> 1) | 0xAA);
  *p++ = (uint8_t)(value | 0xAA);
  return p;
}

static uint8_t *putFill(uint8_t *p, int count) {
  while (count-- > 0) *p++ = 0xFF;
  return p;
}

void a2disk_nibblizeSector(uint8_t *out, int track, int sector,
                           const uint8_t *data) {
  uint8_t *p = out + (sector == 0 ? 0 : GAP1 + sector * SECTOR_NIBBLES);
  if (sector == 0) p = putFill(p, GAP1);

  *p++ = 0xD5;
  *p++ = 0xAA;
  *p++ = 0x96;
  p = put44(p, VOLUME);
  p = put44(p, (uint8_t)track);
  p = put44(p, (uint8_t)sector);
  p = put44(p, (uint8_t)(VOLUME ^ track ^ sector));
  *p++ = 0xDE;
  *p++ = 0xAA;
  *p++ = 0xEB;
  p = putFill(p, GAP2);

  // 6-and-2: 86 values with the low two bits of each byte (byte i in bits
  // 0-1 of value i mod 86, shifted by 2 for each 86, each pair swapped),
  // then the 256 bytes' upper six bits. Each value goes out XORed with the
  // one before; the last value itself is the checksum.
  uint8_t values[342];
  for (int i = 0; i < 86; i++) values[i] = 0;
  for (int i = 0; i < 256; i++) {
    uint8_t v = data[i];
    uint8_t low = (uint8_t)(((v & 1) << 1) | ((v >> 1) & 1));
    values[i % 86] |= (uint8_t)(low << (2 * (i / 86)));
    values[86 + i] = v >> 2;
  }
  *p++ = 0xD5;
  *p++ = 0xAA;
  *p++ = 0xAD;
  uint8_t last = 0;
  for (int i = 0; i < 342; i++) {
    *p++ = writeTable[values[i] ^ last];
    last = values[i];
  }
  *p++ = writeTable[last];
  *p++ = 0xDE;
  *p++ = 0xAA;
  *p++ = 0xEB;
  (void)putFill(p, GAP3);
}

int a2disk_imageSector(int sector, bool prodosOrder) {
  static const uint8_t dosOrder[16] = {0, 7, 14, 6,  13, 5,  12, 4,
                                       11, 3, 10, 2, 9,  1,  8,  15};
  static const uint8_t prodos[16] = {0, 8,  1, 9,  2, 10, 3, 11,
                                     4, 12, 5, 13, 6, 14, 7, 15};
  return (prodosOrder ? prodos : dosOrder)[sector & 15];
}
