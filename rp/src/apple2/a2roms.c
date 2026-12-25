/**
 * File: a2roms.c
 * Description: The Apple ][+ ROMs from the SD card, kept in flash and run
 * from RAM (see a2roms.h).
 * License: GPL v3
 *
 * Flash layout (A2ROMS_FLASH): the system ROM (12 KB) at 0, the character
 * ROM (2 KB) in the sector at 12 KB, the Disk II's P5 ROM (256 bytes) in
 * the next, then a descriptor sector. The
 * descriptor is written last, so ROMs whose write did not finish are never
 * used.
 */

#include "a2roms.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "a2machine.h"
#include "a2window.h"
#include "ff.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

extern uint8_t __a2roms_flash_start[];

#define ROM_SIZE A2MACHINE_ROM_SIZE  // a multiple of FLASH_SECTOR_SIZE
#define CHAR_OFFSET ROM_SIZE
#define DISK_OFFSET (CHAR_OFFSET + FLASH_SECTOR_SIZE)
#define DESCRIPTOR_OFFSET (DISK_OFFSET + FLASH_SECTOR_SIZE)
#define AREA_SIZE (DESCRIPTOR_OFFSET + FLASH_SECTOR_SIZE)
#define DESCRIPTOR_MAGIC 0x33524132u  // "2AR3": with the P5 ROM

typedef struct {
  uint32_t magic;
  uint32_t hasChar;  // 1 if the character ROM is at CHAR_OFFSET
  uint32_t hasDisk;  // 1 if the P5 ROM is at DISK_OFFSET
} Descriptor;

#define DESCRIPTOR \
  ((const Descriptor *)(__a2roms_flash_start + DESCRIPTOR_OFFSET))

static const char *const romNames[] = {"apple2plus.rom", "apple2p.rom",
                                       "apple2_plus.rom"};
static const char *const charNames[] = {"apple2plus_char.rom",
                                        "apple2plus.chr"};
static const char *const diskNames[] = {"disk2.rom", "341-0027.rom",
                                        "disk2_p5.rom", "disk2.bin",
                                        "341-0027.bin"};
#define NAMES(list) (sizeof(list) / sizeof(list[0]))

// The 6502 reads the ROM all the time; from flash it would compete with the
// code for the 16 KB cache. The ROM and the P5 ROM sit in the cartridge
// window, past what the ST reads (a2window.h), which is RAM as fast as any
// and costs none of the RAM the rest needs. The character ROM, read only
// for text lines that changed, is read from its copy in flash; charInRam
// holds the file only while a2roms_load compares it with that copy.
_Static_assert(A2WINDOW_ROM_SIZE == ROM_SIZE, "the ROM's place in the window");
_Static_assert(A2WINDOW_DISK_ROM_SIZE == A2ROMS_DISK_SIZE,
               "the P5 ROM's place in the window");
#define romInRam (A2WINDOW_BASE + A2WINDOW_ROM_OFFSET)
#define diskInRam (A2WINDOW_BASE + A2WINDOW_DISK_ROM_OFFSET)
static uint8_t *charInRam;
static bool haveChar;
static bool haveDisk;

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

// The P5 ROM starts with LDX #$20 / LDY #$00 / LDX #$03, the bytes the
// Autostart ROM looks for when it searches the slots for a disk controller.
static bool hasP5Id(const uint8_t *p5) {
  return p5[1] == 0x20 && p5[3] == 0x00 && p5[5] == 0x03;
}

// Some P5 files are dumps read from the PROM as a programmer sees it, with
// the controller board's wiring left out: address bits 5 and 7 swapped,
// data bits 4-7 in reverse order. Put such a file into the order the 6502
// sees; any other file stays as it is.
static void fromPromDump(uint8_t *p5) {
  if (hasP5Id(p5)) return;
  uint8_t dump[A2ROMS_DISK_SIZE];
  memcpy(dump, p5, sizeof(dump));
  for (unsigned a = 0; a < A2ROMS_DISK_SIZE; a++) {
    unsigned from = (a & 0x5F) | ((a & 0x20) << 2) | ((a & 0x80) >> 2);
    uint8_t v = dump[from];
    p5[a] = (uint8_t)((v & 0x0F) | ((v & 0x10) << 3) | ((v & 0x20) << 1) |
                      ((v & 0x40) >> 1) | ((v & 0x80) >> 3));
  }
  if (!hasP5Id(p5)) memcpy(p5, dump, sizeof(dump));  // not such a dump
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
  if (descriptor->hasDisk) {
    flash_range_program(offset + DISK_OFFSET, diskInRam, A2ROMS_DISK_SIZE);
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
                 A2ROMS_CHAR_SIZE) == 0) &&
         (!descriptor->hasDisk ||
          memcmp(__a2roms_flash_start + DISK_OFFSET, diskInRam,
                 A2ROMS_DISK_SIZE) == 0);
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
  charInRam = malloc(A2ROMS_CHAR_SIZE);
  if (charInRam == NULL) {
    snprintf(statusText, sizeof(statusText), "no memory for the ROMs");
    return NULL;
  }
  if (openFirst(charNames, NAMES(charNames), &file, &name)) {
    haveChar = readTail(&file, charInRam, A2ROMS_CHAR_SIZE, A2ROMS_CHAR_SIZE);
    f_close(&file);
  } else if (descriptorValid() && DESCRIPTOR->hasChar) {
    memcpy(charInRam, __a2roms_flash_start + CHAR_OFFSET, A2ROMS_CHAR_SIZE);
    haveChar = true;
  }
  // The P5 ROM, the same way; without it slot 6 is empty.
  haveDisk = false;
  if (openFirst(diskNames, NAMES(diskNames), &file, &name)) {
    haveDisk = readTail(&file, diskInRam, A2ROMS_DISK_SIZE, A2ROMS_DISK_SIZE);
    f_close(&file);
    if (haveDisk) fromPromDump(diskInRam);
  } else if (descriptorValid() && DESCRIPTOR->hasDisk) {
    memcpy(diskInRam, __a2roms_flash_start + DISK_OFFSET, A2ROMS_DISK_SIZE);
    haveDisk = true;
  }
  Descriptor descriptor = {DESCRIPTOR_MAGIC, haveChar ? 1u : 0u,
                           haveDisk ? 1u : 0u};
  bool flashed = flashMatches(&descriptor);
  if (!flashed) {
    writeFlash(&descriptor);
    flashed = flashMatches(&descriptor);
  }
  free(charInRam);
  charInRam = NULL;
  if (!flashed) {
    snprintf(statusText, sizeof(statusText), "flash write failed");
    return NULL;
  }
  snprintf(statusText, sizeof(statusText), "][+%s%s",
           haveChar ? "" : ", no char ROM", haveDisk ? "" : ", no P5 ROM");
  return romInRam;
}

const uint8_t *a2roms_charRom(void) {
  return haveChar ? __a2roms_flash_start + CHAR_OFFSET : NULL;
}

const uint8_t *a2roms_diskRom(void) { return haveDisk ? diskInRam : NULL; }

const char *a2roms_status(void) { return statusText; }
