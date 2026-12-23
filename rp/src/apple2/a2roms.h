/**
 * File: a2roms.h
 * Description: The Apple ][+ ROMs, copied from the SD card into a reserved
 * flash area (A2ROMS_FLASH in memmap_rp.ld) and served from RAM. Apple's
 * ROMs are not part of this firmware.
 * License: GPL v3
 *
 * The files go into A2ROMS_FOLDER:
 *   apple2plus.rom (or apple2p.rom, apple2_plus.rom)    required
 *     12 KB of $D000-$FFFF (Applesoft and the Autostart Monitor), or 16 KB
 *     of $C000-$FFFF, whose first 4 KB are skipped
 *   apple2plus_char.rom (or apple2plus.chr)             for the picture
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

#define A2_FOLDER "/apple2"
#define A2ROMS_FOLDER A2_FOLDER "/roms"

#define A2ROMS_CHAR_SIZE 0x800
#define A2ROMS_DISK_SIZE 0x100

#ifdef __cplusplus
extern "C" {
#endif

// Core 0, before core 1 starts: bring the ROMs from the SD card to flash if
// they differ, and into RAM. NULL if there is no usable system ROM
// (a2roms_status says why), else the ROM for a2machine_init.
const uint8_t *a2roms_load(void);

// The character ROM (A2ROMS_CHAR_SIZE bytes), or NULL if there is none.
const uint8_t *a2roms_charRom(void);

// The P5 ROM (A2ROMS_DISK_SIZE bytes), or NULL if there is none.
const uint8_t *a2roms_diskRom(void);

// What a2roms_load found, for the setup menu: "][+", followed by
// ", no char ROM" and ", no P5 ROM" for what is missing, or why there is no
// ROM (at most 28 characters).
const char *a2roms_status(void);

#ifdef __cplusplus
}
#endif

#endif  // A2ROMS_H
