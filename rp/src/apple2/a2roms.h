/**
 * File: a2roms.h
 * Description: The Apple's ROMs, copied from the SD card into a reserved
 * flash area (A2ROMS_FLASH in memmap_rp.ld) and served from RAM. Apple's
 * ROMs are not part of this firmware.
 * License: GPL v3
 *
 * The files go into A2ROMS_FOLDER. The Apple is a //e when its ROM is
 * there, else a ][+ (or the other way round, when the ][+ is preferred):
 *   apple2e.rom (or apple2ee.rom, apple2e_enhanced.rom)   the //e
 *     16 KB of $C000-$FFFF, or a 32 KB file whose last 16 KB they are
 *     (the enhanced //e, 342-0304 and 342-0303; its ID byte at $FBB3 must
 *     be $06)
 *   apple2e_video.rom (or 342-0265-a.bin, 342-0265-a.rom, apple2e.chr)
 *     for the //e's picture: its 4 KB video ROM (342-0265, of an 8 KB file
 *     the first 4 KB): 8 bytes per character, bit 0 the left dot, a dot
 *     on where its bit is 0
 *   apple2plus.rom (or apple2p.rom, apple2_plus.rom)       the ][+
 *     12 KB of $D000-$FFFF (Applesoft and the Autostart Monitor), or 16 KB
 *     of $C000-$FFFF, whose first 4 KB are skipped
 *   apple2plus_char.rom (or apple2plus.chr)                for its picture
 *     the 2 KB video ROM (341-0036): 8 bytes per character, bit 6 the left
 *     dot
 *   disk2.rom (or 341-0027.rom, disk2_p5.rom, disk2.bin, 341-0027.bin)
 *     for the Disk II: the 256-byte boot ROM P5 (341-0027) of the
 *     16-sector controller, as the 6502 sees it or as a dump read straight
 *     from the PROM (address bits 5 and 7 swapped, data bits 4-7
 *     reversed), which is put in order
 * At every start they are compared with the copy in flash and written only
 * if they differ. Once in flash the Apple starts without them on the card.
 */

#ifndef A2ROMS_H
#define A2ROMS_H

#include <stdbool.h>
#include <stdint.h>

#include "a2machine.h"

#define A2_FOLDER "/apple2"
#define A2ROMS_FOLDER A2_FOLDER "/roms"

#define A2ROMS_CHAR_SIZE 0x800       // the ][+'s
#define A2ROMS_IIE_CHAR_SIZE 0x1000  // the //e's
#define A2ROMS_DISK_SIZE 0x100

#ifdef __cplusplus
extern "C" {
#endif

// Core 0, core 1 stopped: bring the ROMs from the SD card to flash if they
// differ, and into RAM; the //e's first, or with preferIIPlus the ][+'s. NULL
// if there is no usable system ROM (a2roms_status says why), else the ROM for
// a2machine_init with the model a2roms_model returns.
const uint8_t *a2roms_load(bool preferIIPlus);
A2MachineModel a2roms_model(void);

// The character ROM of the model (A2ROMS_CHAR_SIZE or A2ROMS_IIE_CHAR_SIZE
// bytes), or NULL if there is none.
const uint8_t *a2roms_charRom(void);

// The P5 ROM (A2ROMS_DISK_SIZE bytes), or NULL if there is none.
const uint8_t *a2roms_diskRom(void);

// What a2roms_load found, for the setup menu: "//e" or "][+", followed by
// ", no char ROM" and ", no P5 ROM" for what is missing, or why there is no
// ROM (at most 28 characters).
const char *a2roms_status(void);

#ifdef __cplusplus
}
#endif

#endif  // A2ROMS_H
