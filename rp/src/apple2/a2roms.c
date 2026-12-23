/**
 * File: a2roms.c
 * Description: The Apple ][+ ROMs from the SD card, kept in flash and run
 * from RAM (see a2roms.h).
 * License: GPL v3
 *
 * Flash layout (A2ROMS_FLASH): the system ROM (12 KB) at 0, the character
 * ROM (2 KB) in the sector at 12 KB, then a descriptor sector. The
 * descriptor is written last, so ROMs whose write did not finish are never
 * used.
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
#define CHAR_OFFSET ROM_SIZE
#define DESCRIPTOR_OFFSET (CHAR_OFFSET + FLASH_SECTOR_SIZE)
#define AREA_SIZE (DESCRIPTOR_OFFSET + FLASH_SECTOR_SIZE)
#define DESCRIPTOR_MAGIC 0x32524132u  // "2AR2"

typedef struct {
  uint32_t magic;
  uint32_t hasChar;  // 1 if the character ROM is at CHAR_OFFSET
} Descriptor;

#define DESCRIPTOR \
  ((const Descriptor *)(__a2roms_flash_start + DESCRIPTOR_OFFSET))

static const char *const romNames[] = {"apple2plus.rom", "apple2p.rom",
                                       "apple2_plus.rom"};
static const char *const charNames[] = {"apple2plus_char.rom",
                                        "apple2plus.chr"};
#define NAMES(list) (sizeof(list) / sizeof(list[0]))

// The 6502 reads the ROM all the time; from flash it would compete with the
// code for the 16 KB cache. The character ROM is read for every text line.
static uint8_t romInRam[ROM_SIZE];
static uint8_t charInRam[A2ROMS_CHAR_SIZE];
static bool haveChar;

// Not initialised, to keep it out of .data; a2roms_load sets it.
static char statusText[29];

static bool descriptorValid(void) {
  return DESCRIPTOR->magic == DESCRIPTOR_MAGIC;
}

// Open the first of names that exists in A2ROMS_FOLDER.
static bool openFirst(const char *const *names, size_t count, FIL *file,
                      const char **found) {
  for (size_t i = 0; i < count; i++) {
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", A2ROMS_FOLDER, names[i]);
    if (f_open(file, path, FA_READ) == FR_OK) {
      *found = names[i];
      return true;
    }
  }
  return false;
}

// The last size bytes of the file into dest; the file must be one of the
// two sizes given.
static bool readTail(FIL *file, uint8_t *dest, uint32_t size,
                     uint32_t otherSize) {
  FSIZE_t fileSize = f_size(file);
  if (fileSize != size && fileSize != otherSize) return false;
  UINT got = 0;
  return f_lseek(file, fileSize - size) == FR_OK &&
         f_read(file, dest, size, &got) == FR_OK && got == size;
}

static void writeFlash(const Descriptor *descriptor) {
  uint32_t offset = (uint32_t)(uintptr_t)__a2roms_flash_start - XIP_BASE;
  uint8_t page[FLASH_PAGE_SIZE];
  memset(page, 0xFF, sizeof(page));
  memcpy(page, descriptor, sizeof(*descriptor));
  uint32_t irq = save_and_disable_interrupts();
  flash_range_erase(offset, AREA_SIZE);
  flash_range_program(offset, romInRam, ROM_SIZE);
  if (descriptor->hasChar) {
    flash_range_program(offset + CHAR_OFFSET, charInRam, A2ROMS_CHAR_SIZE);
  }
  flash_range_program(offset + DESCRIPTOR_OFFSET, page, sizeof(page));
  restore_interrupts(irq);
}

static bool flashMatches(const Descriptor *descriptor) {
  return descriptorValid() &&
         memcmp(DESCRIPTOR, descriptor, sizeof(*descriptor)) == 0 &&
         memcmp(__a2roms_flash_start, romInRam, ROM_SIZE) == 0 &&
         (!descriptor->hasChar ||
          memcmp(__a2roms_flash_start + CHAR_OFFSET, charInRam,
                 A2ROMS_CHAR_SIZE) == 0);
}

const uint8_t *a2roms_load(void) {
  FIL file;
  const char *name = NULL;
  // The system ROM: from the card, else the copy in flash.
  if (openFirst(romNames, NAMES(romNames), &file, &name)) {
    bool ok = readTail(&file, romInRam, ROM_SIZE, 0x4000);
    f_close(&file);
    if (!ok) {
      snprintf(statusText, sizeof(statusText), "bad %.24s", name);
      return NULL;
    }
  } else if (descriptorValid()) {
    memcpy(romInRam, __a2roms_flash_start, ROM_SIZE);
  } else {
    snprintf(statusText, sizeof(statusText), "no apple2plus.rom in roms");
    return NULL;
  }
  // The character ROM, the same way; the Apple runs without it.
  haveChar = false;
  if (openFirst(charNames, NAMES(charNames), &file, &name)) {
    haveChar = readTail(&file, charInRam, A2ROMS_CHAR_SIZE, A2ROMS_CHAR_SIZE);
    f_close(&file);
  } else if (descriptorValid() && DESCRIPTOR->hasChar) {
    memcpy(charInRam, __a2roms_flash_start + CHAR_OFFSET, A2ROMS_CHAR_SIZE);
    haveChar = true;
  }
  Descriptor descriptor = {DESCRIPTOR_MAGIC, haveChar ? 1u : 0u};
  if (!flashMatches(&descriptor)) {
    writeFlash(&descriptor);
    if (!flashMatches(&descriptor)) {
      snprintf(statusText, sizeof(statusText), "flash write failed");
      return NULL;
    }
  }
  snprintf(statusText, sizeof(statusText), "%s",
           haveChar ? "][+" : "][+, no char ROM");
  return romInRam;
}

const uint8_t *a2roms_charRom(void) { return haveChar ? charInRam : NULL; }

const char *a2roms_status(void) { return statusText; }
