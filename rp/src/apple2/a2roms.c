/**
 * File: a2roms.c
 * Description: The Apple ][+ ROM from the SD card, kept in flash and run
 * from RAM (see a2roms.h).
 * License: GPL v3
 *
 * Flash layout (A2ROMS_FLASH): the ROM (12 KB) at 0, then a descriptor
 * sector. The descriptor is written last, so a ROM whose write did not
 * finish is never used.
 */

#include "a2roms.h"

#include <stdio.h>
#include <string.h>

#include "a2machine.h"
#include "ff.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

extern uint8_t __a2roms_flash_start[];

#define ROM_SIZE A2MACHINE_ROM_SIZE  // a multiple of FLASH_SECTOR_SIZE
#define AREA_SIZE (ROM_SIZE + FLASH_SECTOR_SIZE)
#define DESCRIPTOR_MAGIC 0x31524132u  // "2AR1"

typedef struct {
  uint32_t magic;
} Descriptor;

#define DESCRIPTOR ((const Descriptor *)(__a2roms_flash_start + ROM_SIZE))

static const char *const romNames[] = {"apple2plus.rom", "apple2p.rom",
                                       "apple2_plus.rom"};
#define NAMES(list) (sizeof(list) / sizeof(list[0]))

// The 6502 reads the ROM all the time; from flash it would compete with the
// code for the 16 KB cache.
static uint8_t romInRam[ROM_SIZE];

// Not initialised, to keep it out of .data; a2roms_load sets it.
static char statusText[29];

static bool descriptorValid(void) {
  return DESCRIPTOR->magic == DESCRIPTOR_MAGIC;
}

// Open the first of romNames that exists in A2ROMS_FOLDER.
static bool openRom(FIL *file, const char **found) {
  for (size_t i = 0; i < NAMES(romNames); i++) {
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", A2ROMS_FOLDER, romNames[i]);
    if (f_open(file, path, FA_READ) == FR_OK) {
      *found = romNames[i];
      return true;
    }
  }
  return false;
}

// The last ROM_SIZE bytes of a 12 or 16 KB file into romInRam.
static bool readRom(FIL *file) {
  FSIZE_t size = f_size(file);
  if (size != ROM_SIZE && size != 0x4000) return false;
  UINT got = 0;
  return f_lseek(file, size - ROM_SIZE) == FR_OK &&
         f_read(file, romInRam, ROM_SIZE, &got) == FR_OK && got == ROM_SIZE;
}

static void writeFlash(void) {
  uint32_t offset = (uint32_t)(uintptr_t)__a2roms_flash_start - XIP_BASE;
  uint8_t page[FLASH_PAGE_SIZE];
  Descriptor descriptor = {DESCRIPTOR_MAGIC};
  memset(page, 0xFF, sizeof(page));
  memcpy(page, &descriptor, sizeof(descriptor));
  uint32_t irq = save_and_disable_interrupts();
  flash_range_erase(offset, AREA_SIZE);
  flash_range_program(offset, romInRam, ROM_SIZE);
  flash_range_program(offset + ROM_SIZE, page, sizeof(page));
  restore_interrupts(irq);
}

const uint8_t *a2roms_load(void) {
  FIL file;
  const char *name = NULL;
  if (!openRom(&file, &name)) {
    // None on the card: the copy in flash, if there is one.
    if (!descriptorValid()) {
      snprintf(statusText, sizeof(statusText), "no apple2plus.rom in roms");
      return NULL;
    }
    memcpy(romInRam, __a2roms_flash_start, ROM_SIZE);
    snprintf(statusText, sizeof(statusText), "][+ (flash)");
    return romInRam;
  }
  bool ok = readRom(&file);
  f_close(&file);
  if (!ok) {
    snprintf(statusText, sizeof(statusText), "bad %.24s", name);
    return NULL;
  }
  if (!descriptorValid() ||
      memcmp(__a2roms_flash_start, romInRam, ROM_SIZE) != 0) {
    writeFlash();
    if (!descriptorValid() ||
        memcmp(__a2roms_flash_start, romInRam, ROM_SIZE) != 0) {
      snprintf(statusText, sizeof(statusText), "flash write failed");
      return NULL;
    }
  }
  snprintf(statusText, sizeof(statusText), "][+");
  return romInRam;
}

const char *a2roms_status(void) { return statusText; }
