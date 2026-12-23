/**
 * File: a2roms.h
 * Description: The Apple ][+ ROM, copied from the SD card into a reserved
 * flash area (A2ROMS_FLASH in memmap_rp.ld) and served from RAM. Apple's
 * ROMs are not part of this firmware.
 * License: GPL v3
 *
 * The file goes into A2ROMS_FOLDER as apple2plus.rom (or apple2p.rom,
 * apple2_plus.rom): 12 KB of $D000-$FFFF (Applesoft and the Autostart
 * Monitor), or 16 KB of $C000-$FFFF, whose first 4 KB are skipped. At every
 * start it is compared with the copy in flash and written only if it
 * differs. Once in flash the Apple starts without it on the card.
 */

#ifndef A2ROMS_H
#define A2ROMS_H

#include <stdbool.h>
#include <stdint.h>

#define A2_FOLDER "/apple2"
#define A2ROMS_FOLDER A2_FOLDER "/roms"

#ifdef __cplusplus
extern "C" {
#endif

// Core 0, before core 1 starts: bring the ROM from the SD card to flash if
// it differs, and into RAM. NULL if there is no usable ROM
// (a2roms_status says why), else the ROM for a2machine_init.
const uint8_t *a2roms_load(void);

// What a2roms_load found, for the setup menu: "][+" or why there is no ROM
// (at most 28 characters).
const char *a2roms_status(void);

#ifdef __cplusplus
}
#endif

#endif  // A2ROMS_H
