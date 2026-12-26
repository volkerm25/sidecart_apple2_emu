/**
 * File: a2drive.c
 * Description: Disk images on the SD card for the Disk II (see a2drive.h).
 * License: GPL v3
 */

#include "a2drive.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "a2disk.h"
#include "a2woz.h"
#include "ff.h"

static FIL file;  // small: FF_FS_TINY keeps the sector buffer in the volume
static bool fileOpen = false;
static bool prodosOrder = false;
static bool nibbleImage = false;  // .nib: the tracks as nibbles already
static bool wozImage = false;     // .woz: the tracks as bits
static A2Woz woz;
static char shownName[A2DRIVE_NAME_SIZE];
// The image's track in the buffer (a .woz's track number, else the track
// on the disk), or -1; and one that could not be read, not retried.
static int loadedData = -1;
static int failedData = -1;

// The track's nibbles or bits, from the heap at the first insert, and
// larger for a .woz with longer tracks.
static uint8_t *buffer = NULL;
static uint32_t bufferSize = 0;
static uint32_t bufferBits = 0;  // 0: nibbles

static bool hasExtension(const char *name, const char *extension) {
  const char *dot = strrchr(name, '.');
  return dot != NULL && strcasecmp(dot, extension) == 0;
}

bool a2drive_isImage(const char *name, uint32_t size) {
  if (hasExtension(name, ".nib")) return size == A2DRIVE_NIB_BYTES;
  if (hasExtension(name, ".woz")) return size > A2DRIVE_WOZ_MIN_BYTES;
  return size == A2DISK_IMAGE_BYTES &&
         (hasExtension(name, ".dsk") || hasExtension(name, ".do") ||
          hasExtension(name, ".po"));
}

static bool readAt(uint32_t offset, void *data, uint32_t size) {
  UINT got = 0;
  return f_lseek(&file, (FSIZE_t)offset) == FR_OK &&
         f_read(&file, data, size, &got) == FR_OK && got == size;
}

// A buffer of at least size bytes.
static bool reserve(uint32_t size) {
  if (bufferSize >= size) return true;
  free(buffer);
  buffer = malloc(size);
  bufferSize = buffer != NULL ? size : 0;
  return buffer != NULL;
}

const char *a2drive_insert(const char *name) {
  a2drive_eject();
  if (strlen(name) >= A2DRIVE_NAME_SIZE) return "The image's name is too long.";
  char path[sizeof(A2DRIVE_FOLDER) + FF_MAX_LFN + 1];
  snprintf(path, sizeof(path), "%s/%s", A2DRIVE_FOLDER, name);
  if (f_open(&file, path, FA_READ) != FR_OK) return "The image cannot be read.";
  uint32_t size = (uint32_t)f_size(&file);
  if (!a2drive_isImage(name, size)) {
    f_close(&file);
    return "Not a .dsk, .do, .po, .nib or .woz image.";
  }
  wozImage = hasExtension(name, ".woz");
  const char *error = wozImage ? a2woz_open(&woz, readAt, size) : NULL;
  uint32_t need = wozImage ? woz.largestBytes : A2DISK_TRACK_NIBBLES;
  if (error == NULL && !reserve(need)) error = "No memory for the track.";
  if (error != NULL) {
    f_close(&file);
    return error;
  }
  fileOpen = true;
  prodosOrder = hasExtension(name, ".po");
  nibbleImage = hasExtension(name, ".nib");
  snprintf(shownName, sizeof(shownName), "%s", name);
  loadedData = -1;
  failedData = -1;
  a2disk_insert(true);
  return NULL;
}

void a2drive_eject(void) {
  a2disk_insert(false);
  if (fileOpen) f_close(&file);
  fileOpen = false;
  shownName[0] = '\0';
}

const char *a2drive_name(void) { return shownName; }

// The 16 sectors of the track, each into its place in the nibbles.
// A .nib track: its nibbles as they are. A .woz track: its bits.
static bool loadTrack(int track) {
  bufferBits = 0;
  if (wozImage) {
    bufferBits = a2woz_load(&woz, readAt, (uint8_t)track, buffer, bufferSize);
    return bufferBits != 0;
  }
  if (nibbleImage) {
    return readAt((uint32_t)track * A2DISK_TRACK_NIBBLES, buffer,
                  A2DISK_TRACK_NIBBLES);
  }
  static uint8_t sector[A2DISK_SECTOR_BYTES];
  for (int physical = 0; physical < A2DISK_SECTORS; physical++) {
    int inImage = a2disk_imageSector(physical, prodosOrder);
    FSIZE_t offset =
        ((FSIZE_t)track * A2DISK_SECTORS + inImage) * A2DISK_SECTOR_BYTES;
    UINT got = 0;
    if (f_lseek(&file, offset) != FR_OK ||
        f_read(&file, sector, sizeof(sector), &got) != FR_OK ||
        got != sizeof(sector)) {
      return false;
    }
    a2disk_nibblizeSector(buffer, track, physical, sector);
  }
  return true;
}

// A half track of a .dsk, .do, .po or .nib reads as the track below it.
void a2drive_poll(void) {
  if (!fileOpen) return;
  int half = a2disk_wantedHalfTrack();
  if (half < 0 || half == a2disk_loadedHalfTrack()) return;
  int track = wozImage ? a2woz_trackAt(&woz, half) : half / 2;
  if (track == loadedData) {  // the same bits on the next half track
    a2disk_setTrack(half, buffer, bufferBits);
    return;
  }
  if (track == failedData) return;
  a2disk_setTrack(-1, NULL, 0);  // core 1 reads nothing while it changes
  loadedData = -1;
  if (loadTrack(track)) {
    loadedData = track;
    a2disk_setTrack(half, buffer, bufferBits);
  } else {
    failedData = track;
  }
}
