/**
 * File: a2window.h
 * Description: The emulator's part of the cartridge window, which the ST
 * reads at $FA0000 + offset. Mirrored in target/atarist/src/userfw.s.
 * License: GPL v3
 *
 *   SCREEN   30720 B  the Apple's 192 lines as ST lines of 160 bytes
 *   FRAME        2 B  number of the last finished frame (counts up, wraps)
 *   REZ          2 B  that frame's ST resolution: 0 low, 1 medium; or
 *                     medium from the line in the high byte (a2screen.h)
 *   PALETTE     32 B  the 16 ST palette words
 *   STAMPS     384 B  per line: number of the frame that last changed it
 *   BOOT_ID      2 B  a number the RP picks at each boot, never 0
 *   QUIT         2 B  requests to leave the viewer (counts up)
 *   SAMPLE_COUNT 2 B  sample blocks written so far (counts up, wraps)
 *   SAMPLES    512 B  a ring of 4 blocks of 128 YM2149 volumes, block n at
 *                     (n mod 4) * 128 (see a2sound.h)
 *   ROM      16384 B  the Apple's ROM, the //e's $C000-$FFFF or the ][+'s
 *                     $D000-$FFFF (a2roms.c), and
 *   DISK_ROM   256 B  the Disk II's P5 ROM: not for the ST, which never
 *                     reads them; here they take no RAM of their own
 *
 * The ST never writes back. See a2screen.h for the screen protocol. The
 * viewer notes BOOT_ID and QUIT at its start: when BOOT_ID changes (the RP
 * restarted, SELECT) it resets the ST into the setup menu; when QUIT
 * changes (Q in the disk menu) it returns to the desktop.
 */

#ifndef A2WINDOW_H
#define A2WINDOW_H

#include <stdint.h>

#ifdef A2_HOST_TEST
// The PC test (tools/host) keeps the window in an array of its own.
#define CHANDLER_APP_FREE_OFFSET 0x2300
extern uint8_t a2test_window[];
#define A2WINDOW_BASE a2test_window
#else
#include "chandler.h"
#include "constants.h"
#define A2WINDOW_BASE ((uint8_t *)&__rom_in_ram_start__)
#endif

#define A2WINDOW_LINES 192
#define A2WINDOW_LINE_BYTES 160
#define A2WINDOW_SCREEN_SIZE (A2WINDOW_LINES * A2WINDOW_LINE_BYTES)

#define A2WINDOW_SCREEN_OFFSET CHANDLER_APP_FREE_OFFSET
#define A2WINDOW_FRAME_OFFSET (A2WINDOW_SCREEN_OFFSET + A2WINDOW_SCREEN_SIZE)
#define A2WINDOW_REZ_OFFSET (A2WINDOW_FRAME_OFFSET + 2)
#define A2WINDOW_PALETTE_OFFSET (A2WINDOW_REZ_OFFSET + 2)
#define A2WINDOW_STAMPS_OFFSET (A2WINDOW_PALETTE_OFFSET + 32)
#define A2WINDOW_BOOT_ID_OFFSET (A2WINDOW_STAMPS_OFFSET + 2 * A2WINDOW_LINES)
#define A2WINDOW_QUIT_OFFSET (A2WINDOW_BOOT_ID_OFFSET + 2)
#define A2WINDOW_SAMPLE_COUNT_OFFSET (A2WINDOW_QUIT_OFFSET + 2)
#define A2WINDOW_SAMPLES_OFFSET (A2WINDOW_SAMPLE_COUNT_OFFSET + 2)
#define A2WINDOW_SAMPLE_BLOCKS 4
#define A2WINDOW_SAMPLE_BLOCK 128
#define A2WINDOW_ROM_OFFSET \
  (A2WINDOW_SAMPLES_OFFSET + A2WINDOW_SAMPLE_BLOCKS * A2WINDOW_SAMPLE_BLOCK)
#define A2WINDOW_ROM_SIZE 0x4000
#define A2WINDOW_DISK_ROM_OFFSET (A2WINDOW_ROM_OFFSET + A2WINDOW_ROM_SIZE)
#define A2WINDOW_DISK_ROM_SIZE 0x100
#define A2WINDOW_END_OFFSET \
  (A2WINDOW_DISK_ROM_OFFSET + A2WINDOW_DISK_ROM_SIZE)

#ifndef A2_HOST_TEST
// Below the setup menu's framebuffer, which the terminal draws into.
_Static_assert(A2WINDOW_END_OFFSET <= CHANDLER_FRAMEBUFFER_OFFSET,
               "the emulator's part of the window overlaps the framebuffer");
#endif

// The ROM4 engine serves each 16-bit halfword of ROM_IN_RAM as one m68k
// word, so a native uint16_t store is the word the ST reads.
#define A2WINDOW_WORDS(offset) \
  ((volatile uint16_t *)(A2WINDOW_BASE + (offset)))

#endif  // A2WINDOW_H
