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
#include "ff.h"

static FIL file;  // small: FF_FS_TINY keeps the sector buffer in the volume
static bool fileOpen = false;
static bool prodosOrder = false;
static char shownName[40];
static int failedTrack = -1;  // a track that could not be read, not retried

// The track's nibbles, from the heap at the first insert.
static uint8_t *nibbles = NULL;

static bool hasExtension(const char *name, const char *extension) {
  const char *dot = strrchr(name, '.');
  return dot != NULL && strcasecmp(dot, extension) == 0;
}

bool a2drive_isImage(const char *name, uint32_t size) {
  return size == A2DISK_IMAGE_BYTES &&
         (hasExtension(name, ".dsk") || hasExtension(name, ".do") ||
          hasExtension(name, ".po"));
}

const char *a2drive_insert(const char *name) {
  a2drive_eject();
  if (nibbles == NULL) {
    nibbles = malloc(A2DISK_TRACK_NIBBLES);
    if (nibbles == NULL) return "No memory for the track.";
  }
  char path[sizeof(A2DRIVE_FOLDER) + FF_MAX_LFN + 1];
  snprintf(path, sizeof(path), "%s/%s", A2DRIVE_FOLDER, name);
  if (f_open(&file, path, FA_READ) != FR_OK) return "The image cannot be read.";
  if (!a2drive_isImage(name, (uint32_t)f_size(&file))) {
    f_close(&file);
    return "Not a 140 KB .dsk, .do or .po image.";
  }
  fileOpen = true;
  prodosOrder = hasExtension(name, ".po");
  snprintf(shownName, sizeof(shownName), "%s", name);
  failedTrack = -1;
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
static bool loadTrack(int track) {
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
    a2disk_nibblizeSector(nibbles, track, physical, sector);
  }
  return true;
}

void a2drive_poll(void) {
  if (!fileOpen) return;
  int track = a2disk_wantedTrack();
  if (track < 0 || track == a2disk_loadedTrack() || track == failedTrack) {
    return;
  }
  a2disk_setTrack(-1, NULL);  // core 1 reads nothing while it changes
  if (loadTrack(track)) {
    a2disk_setTrack(track, nibbles);
  } else {
    failedTrack = track;
  }
}
