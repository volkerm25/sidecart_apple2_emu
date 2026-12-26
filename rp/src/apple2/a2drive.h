/**
 * File: a2drive.h
 * Description: Disk images on the SD card for the Disk II (a2disk.h): the
 * image in drive 1 and the track under its head, brought in by core 0.
 * License: GPL v3
 *
 * Images in A2DRIVE_FOLDER: 140 KB (35 tracks of 16 sectors) as .dsk and
 * .do in DOS 3.3 sector order or .po in ProDOS order, and .nib, the 35
 * tracks as the drive reads them, 6656 nibbles each (so also disks in
 * other formats, some copy protected ones among them), and .woz, the
 * tracks as the bits on the disk, with their length, half tracks and the
 * gaps copy protection checks (a2woz.h). They are read only.
 */

#ifndef A2DRIVE_H
#define A2DRIVE_H

#include <stdbool.h>
#include <stdint.h>

#include "a2disk.h"
#include "a2roms.h"

#define A2DRIVE_FOLDER A2_FOLDER
#define A2DRIVE_NIB_BYTES (A2DISK_TRACKS * A2DISK_TRACK_NIBBLES)
// A .woz is longer than its header, INFO and TMAP.
#define A2DRIVE_WOZ_MIN_BYTES 256u
// The longest image name the drive takes, with its terminating zero.
#define A2DRIVE_NAME_SIZE 128

#ifdef __cplusplus
extern "C" {
#endif

// Whether a file of this name (in A2DRIVE_FOLDER) and size is an image the
// drive can take.
bool a2drive_isImage(const char *name, uint32_t size);

// Put the image `name` from A2DRIVE_FOLDER into drive 1. NULL, or why not
// (the drive is then empty).
const char *a2drive_insert(const char *name);

// Take the disk out of drive 1.
void a2drive_eject(void);

// The image in drive 1, or "" if there is none.
const char *a2drive_name(void);

// From core 0's main loop: bring the track the head is on into memory.
void a2drive_poll(void);

#ifdef __cplusplus
}
#endif

#endif  // A2DRIVE_H
