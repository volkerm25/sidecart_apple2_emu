/**
 * File: a2woz.h
 * Description: .woz disk images (WOZ 1 and 2): the tracks of a 5.25" disk
 * as the bits the drive's head reads, which keeps copy protection that
 * .dsk and .nib lose. Plain C without the Pico SDK or FatFs, so
 * tools/host builds it for the PC too; the file is read through a
 * function the caller gives.
 * License: GPL v3
 *
 * The format is the one the Applesauce project publishes: a 12-byte header
 * ("WOZ1" or "WOZ2", FF 0A 0D 0A, a CRC that is not checked), then chunks
 * of an id and a size. INFO says what disk it is, TMAP maps each quarter
 * track to a track of TRKS (255: no flux there), TRKS holds the tracks.
 * WOZ1 stores each track in a block of 6656 bytes, its bit count near the
 * end; WOZ2 lists start block, block count and bit count of each track
 * first and keeps the bits in 512-byte blocks of the file.
 */

#ifndef A2WOZ_H
#define A2WOZ_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define A2WOZ_QUARTER_TRACKS 160
// The bytes of a track with no flux (TMAP 255): as long as a usual track.
#define A2WOZ_EMPTY_TRACK_BITS 51200u
#define A2WOZ_NO_TRACK 0xFF

// Reads size bytes at offset of the file into data; false on failure.
typedef bool (*A2WozRead)(uint32_t offset, void *data, uint32_t size);

typedef struct {
  uint8_t version;  // 1 or 2
  uint8_t tmap[A2WOZ_QUARTER_TRACKS];
  uint32_t trks;           // the TRKS chunk's data in the file
  uint32_t largestBytes;   // the longest track's bytes
} A2Woz;

// Read the image's header. NULL, or why it cannot go in.
const char *a2woz_open(A2Woz *woz, A2WozRead read, uint32_t fileSize);

// The track the head finds on half track `half` (TMAP's entry for quarter
// track 2 * half), or A2WOZ_NO_TRACK. Equal numbers: the same bits.
uint8_t a2woz_trackAt(const A2Woz *woz, int half);

// Bring track `track` (from a2woz_trackAt) into data (size bytes, at least
// woz->largestBytes). Returns its bit count, 0 on failure. A2WOZ_NO_TRACK
// gives A2WOZ_EMPTY_TRACK_BITS 0 bits, which the controller reads as noise.
uint32_t a2woz_load(const A2Woz *woz, A2WozRead read, uint8_t track,
                    uint8_t *data, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif  // A2WOZ_H
