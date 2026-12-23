/**
 * File: a2machine.c
 * Description: The Apple ][+ around Reload's 6502 (see a2machine.h).
 * License: GPL v3
 *
 * Reload's own machine (src/systems/apple2.h) is not used: it carries a
 * 53 KB picture buffer in its state, mixes floating point into the speaker,
 * and needs its Language Card and Disk II files, which have no licence.
 * The Language Card here follows Apple's description of the card.
 */

#include "a2machine.h"

#include "a2disk.h"

#include <assert.h>  // the 6502 asserts its unreachable steps directly
#include <string.h>

#define CHIPS_IMPL
#define CHIPS_ASSERT(c) ((void)0)
// Third-party code: its warnings are not ours to fix.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#include "chips/mos6502cpu.h"
#pragma GCC diagnostic pop

static mos6502cpu_t cpu;

// $0000-$BFFF.
static uint8_t ram[0xC000];

// The Language Card: bank 1 of $D000-$DFFF at 0, bank 2 at $1000, then
// $E000-$FFFF at $2000.
static uint8_t lcRam[0x4000];
static const uint8_t *rom;

// What the CPU sees at $D000, $E000 and $F000 (4 KB each). A write page of
// NULL is write-protected.
static const uint8_t *readPage[3];
static uint8_t *writePage[3];

static bool lcReadRam;
static bool lcWriteEnabled;
static bool lcPrewrite;  // one read of an odd address seen
static bool lcBank2;

static uint8_t keyLatch;  // bit 7: a key not yet taken
static uint8_t video;     // A2MACHINE_VIDEO_*
static uint32_t speakerClicks;
// The speaker: its level (each click flips it), the frame cycle it last
// flipped at, and per slot of the frame the cycles it was high.
static bool speakerHigh;
static uint32_t speakerEdge;
static uint16_t speakerSlots[A2MACHINE_SPEAKER_SLOTS];

// Add the high time from frame cycle `from` to `to` to the slots it spans;
// the last slot takes the frame's few cycles past the others.
static void speakerAddHigh(uint32_t from, uint32_t to) {
  while (from < to) {
    uint32_t slot = from / A2MACHINE_SPEAKER_SLOT_CYCLES;
    uint32_t end = to;
    if (slot >= A2MACHINE_SPEAKER_SLOTS - 1) {
      slot = A2MACHINE_SPEAKER_SLOTS - 1;
    } else if (end > (slot + 1) * A2MACHINE_SPEAKER_SLOT_CYCLES) {
      end = (slot + 1) * A2MACHINE_SPEAKER_SLOT_CYCLES;
    }
    speakerSlots[slot] = (uint16_t)(speakerSlots[slot] + (end - from));
    from = end;
  }
}

// Cycles since power on at the start of the frame being emulated.
static uint32_t frameCycle;

// Game port, set by core 0 while core 1 runs. A paddle's timer runs for
// about 11 cycles per step of its value after $C070 starts it: the
// Monitor's PREAD loop counts one step per 11 cycles.
#define PADDLE_CYCLES_PER_STEP 11
// What core 0 set survives a power cycle; no paddle: the timer runs out.
static volatile uint8_t paddle[4] = {255, 255, 255, 255};
static volatile uint8_t buttons;  // bit n: button n down
static uint32_t paddleTrigger;    // the cycle $C070 was last touched

static void mapLanguageCard(void) {
  uint8_t *d000 = lcRam + (lcBank2 ? 0x1000 : 0x0000);
  readPage[0] = lcReadRam ? d000 : rom;
  readPage[1] = lcReadRam ? lcRam + 0x2000 : rom + 0x1000;
  readPage[2] = lcReadRam ? lcRam + 0x3000 : rom + 0x2000;
  writePage[0] = lcWriteEnabled ? d000 : NULL;
  writePage[1] = lcWriteEnabled ? lcRam + 0x2000 : NULL;
  writePage[2] = lcWriteEnabled ? lcRam + 0x3000 : NULL;
}

// $C080-$C08F. Bit 3 picks bank 1 (set) or bank 2 for $D000. Bits 0-1: 0
// and 3 read the card's RAM, 1 and 2 the ROM. An odd address read twice in
// a row enables writing to the card; an even address disables it, and a
// write in between restarts the count.
static void languageCard(uint8_t n, bool read) {
  if ((n & 1) == 0) {
    lcPrewrite = false;
    lcWriteEnabled = false;
  } else if (read) {
    if (lcPrewrite) lcWriteEnabled = true;
    lcPrewrite = true;
  } else {
    lcPrewrite = false;
  }
  lcReadRam = (n & 3) == 0 || (n & 3) == 3;
  lcBank2 = (n & 8) == 0;
  mapLanguageCard();
}

// $C000-$CFFF. Reads the switches do not answer leave the data bus as it
// was (the real machine shows the byte the video circuit last fetched).
static void io(mos6502cpu_t *c, uint16_t addr, uint32_t cycle) {
  if (addr >= 0xC100) {  // slot ROMs: only the Disk II's in slot 6
    if ((addr >> 8) == 0xC6 && c->rw && a2disk_present()) {
      c->data = a2disk_slotRom((uint8_t)addr);
    }
    return;
  }
  uint8_t n = addr & 0x0F;
  switch (addr & 0xF0) {
    case 0x00:  // keyboard
      if (c->rw) c->data = keyLatch;
      break;
    case 0x10:  // keyboard strobe
      keyLatch &= 0x7F;
      break;
    case 0x30:  // speaker
      speakerClicks++;
      if (speakerHigh) speakerAddHigh(speakerEdge, cycle - frameCycle);
      speakerHigh = !speakerHigh;
      speakerEdge = cycle - frameCycle;
      break;
    case 0x50:  // video; $C058-$C05F are the annunciators
      if (n < 8) {
        // Pairs: graphics/text, full/mixed, page 1/2, lo-res/hi-res; the odd
        // address of a pair sets the switch.
        static const uint8_t pairBits[4] = {
            A2MACHINE_VIDEO_TEXT, A2MACHINE_VIDEO_MIXED,
            A2MACHINE_VIDEO_PAGE2, A2MACHINE_VIDEO_HIRES};
        uint8_t bit = pairBits[n >> 1];
        if (n & 1) {
          video |= bit;
        } else {
          video &= (uint8_t)~bit;
        }
      }
      break;
    case 0x60:  // game port inputs in bit 7; bits 0-6 stay as they were
      if (c->rw) {
        bool high = false;
        if (n >= 1 && n <= 3) {
          high = (buttons >> (n - 1)) & 1;
        } else if (n >= 4 && n <= 7) {
          high = cycle - paddleTrigger <
                 (uint32_t)paddle[n - 4] * PADDLE_CYCLES_PER_STEP;
        }
        c->data = (uint8_t)((c->data & 0x7F) | (high ? 0x80 : 0));
      }
      break;
    case 0x70:  // start the paddle timers
      paddleTrigger = cycle;
      break;
    case 0x80:
      languageCard(n, c->rw);
      break;
    case 0xE0:  // slot 6
      if (a2disk_present()) c->data = a2disk_io(n, c->rw, c->data, cycle);
      break;
    default:
      break;
  }
}

static inline void bus(mos6502cpu_t *c, uint32_t cycle) {
  uint16_t addr = c->addr;
  if (addr < 0xC000) {
    if (c->rw) {
      c->data = ram[addr];
    } else {
      ram[addr] = c->data;
    }
  } else if (addr >= 0xD000) {
    unsigned page = (addr >> 12) - 0xD;
    if (c->rw) {
      c->data = readPage[page][addr & 0x0FFF];
    } else if (writePage[page] != NULL) {
      writePage[page][addr & 0x0FFF] = c->data;
    }
  } else {
    io(c, addr, frameCycle + cycle);
  }
}

void a2machine_init(const uint8_t *romImage) {
  rom = romImage;
  memset(ram, 0, sizeof(ram));
  memset(lcRam, 0, sizeof(lcRam));
  // The card comes up reading the ROM, bank 2, writing enabled.
  lcReadRam = false;
  lcWriteEnabled = true;
  lcPrewrite = false;
  lcBank2 = true;
  mapLanguageCard();
  keyLatch = 0;
  video = A2MACHINE_VIDEO_TEXT;
  speakerClicks = 0;
  speakerHigh = false;
  frameCycle = 0;
  paddleTrigger = 0;
  mos6502cpu_init(&cpu, &(mos6502cpu_desc_t){0});  // starts with a reset
}

void a2machine_reset(void) { MOS6502CPU_RESET(&cpu); }

void a2machine_frame(void) {
  mos6502cpu_t *c = &cpu;
  memset(speakerSlots, 0, sizeof(speakerSlots));
  speakerEdge = 0;
  for (uint32_t i = 0; i < A2MACHINE_CYCLES_PER_FRAME; i++) {
    mos6502cpu_tick(c);
    bus(c, i);
  }
  if (speakerHigh) speakerAddHigh(speakerEdge, A2MACHINE_CYCLES_PER_FRAME);
  frameCycle += A2MACHINE_CYCLES_PER_FRAME;
}

// One list of fields for both directions. The game port is not in it: it
// is the ST's joystick as it is now.
static bool transferState(A2StateIo io) {
  return io(&cpu, sizeof(cpu)) && io(ram, sizeof(ram)) &&
         io(lcRam, sizeof(lcRam)) && io(&lcReadRam, sizeof(lcReadRam)) &&
         io(&lcWriteEnabled, sizeof(lcWriteEnabled)) &&
         io(&lcPrewrite, sizeof(lcPrewrite)) && io(&lcBank2, sizeof(lcBank2)) &&
         io(&keyLatch, sizeof(keyLatch)) && io(&video, sizeof(video)) &&
         io(&speakerHigh, sizeof(speakerHigh)) &&
         io(&frameCycle, sizeof(frameCycle)) &&
         io(&paddleTrigger, sizeof(paddleTrigger)) && a2disk_state(io);
}

bool a2machine_saveState(A2StateIo io) { return transferState(io); }

bool a2machine_loadState(A2StateIo io) {
  // The 6502's callbacks (only a 6510 has any) are this build's, not the
  // file's.
  mos6502cpu_t kept = cpu;
  bool ok = transferState(io);
  cpu.in_cb = kept.in_cb;
  cpu.out_cb = kept.out_cb;
  cpu.user_data = kept.user_data;
  mapLanguageCard();
  a2disk_stateLoaded();
  return ok;
}

static unsigned countedBytes;
static bool countState(void *data, unsigned size) {
  (void)data;
  countedBytes += size;
  return true;
}

unsigned a2machine_stateSize(void) {
  countedBytes = 0;
  (void)transferState(countState);
  return countedBytes;
}

bool a2machine_keyPending(void) { return (keyLatch & 0x80) != 0; }

void a2machine_key(uint8_t ascii) { keyLatch = (uint8_t)(ascii | 0x80); }

void a2machine_setPaddle(int n, uint8_t value) {
  if (n >= 0 && n < 4) paddle[n] = value;
}

void a2machine_setButtons(uint8_t down) { buttons = down & 0x07; }

void a2machine_getRegs(A2MachineRegs *regs) {
  regs->pc = cpu.PC;
  regs->a = cpu.A;
  regs->x = cpu.X;
  regs->y = cpu.Y;
  regs->s = cpu.S;
  regs->p = _get_flags(&cpu);
}

uint8_t a2machine_videoMode(void) { return video; }

const uint8_t *a2machine_ram(void) { return ram; }

uint32_t a2machine_speakerClicks(void) { return speakerClicks; }

const uint16_t *a2machine_speakerSlots(void) { return speakerSlots; }

void a2machine_getTextRow(int row, char text[41]) {
  uint16_t base = (video & A2MACHINE_VIDEO_PAGE2) ? 0x0800 : 0x0400;
  const uint8_t *line = ram + base + 128 * (row & 7) + 40 * (row >> 3);
  for (int col = 0; col < 40; col++) {
    // Six bits pick the character: $00-$1F are @A-Z[\]^_, $20-$3F are
    // space to ?. Bits 6-7 make it inverse, flashing or normal.
    uint8_t code = line[col] & 0x3F;
    text[col] = (char)(code < 0x20 ? code + 0x40 : code);
  }
  text[40] = '\0';
}
