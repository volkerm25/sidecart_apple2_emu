/**
 * File: a2woz.c
 * Description: .woz disk images (see a2woz.h).
 * License: GPL v3
 */

#include "a2woz.h"

#include <string.h>

#define HEADER_BYTES 12
#define CHUNK_HEADER_BYTES 8
#define INFO_BYTES 60
#define WOZ1_TRACK_BYTES 6656  // a WOZ1 track's block
#define WOZ1_BITS_BYTES 6646   // of which the bits
#define WOZ1_BIT_COUNT 6648    // offset of the track's bit count
#define WOZ2_TRK_BYTES 8       // a WOZ2 track's entry in TRKS
#define WOZ2_BLOCK 512
#define DISK_525 1

static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

const char *a2woz_open(A2Woz *woz, A2WozRead read, uint32_t fileSize) {
  uint8_t header[HEADER_BYTES];
  if (!read(0, header, sizeof(header))) return "The image cannot be read.";
  if (memcmp(header, "WOZ", 3) != 0 || (header[3] != '1' && header[3] != '2') ||
      memcmp(header + 4, "\xFF\x0A\x0D\x0A", 4) != 0) {
    return "Not a WOZ image.";
  }
  woz->version = (uint8_t)(header[3] - '0');
  woz->trks = 0;
  woz->largestBytes = WOZ1_BITS_BYTES;
  bool haveInfo = false;
  bool haveTmap = false;
  uint32_t at = HEADER_BYTES;
  while (at + CHUNK_HEADER_BYTES <= fileSize) {
    uint8_t chunk[CHUNK_HEADER_BYTES];
    if (!read(at, chunk, sizeof(chunk))) return "The image cannot be read.";
    uint32_t size = le32(chunk + 4);
    uint32_t data = at + CHUNK_HEADER_BYTES;
    if (size > fileSize - data) break;  // a damaged or cut file
    if (memcmp(chunk, "INFO", 4) == 0 && size >= INFO_BYTES) {
      uint8_t info[INFO_BYTES];
      if (!read(data, info, sizeof(info))) return "The image cannot be read.";
      if (info[1] != DISK_525) return "Not a 5.25\" disk.";
      // WOZ2 knows its longest track, in blocks.
      if (woz->version == 2 && le16(info + 44) != 0) {
        woz->largestBytes = (uint32_t)le16(info + 44) * WOZ2_BLOCK;
      }
      haveInfo = true;
    } else if (memcmp(chunk, "TMAP", 4) == 0 &&
               size >= A2WOZ_QUARTER_TRACKS) {
      if (!read(data, woz->tmap, A2WOZ_QUARTER_TRACKS)) {
        return "The image cannot be read.";
      }
      haveTmap = true;
    } else if (memcmp(chunk, "TRKS", 4) == 0) {
      woz->trks = data;
    }
    at = data + size;
  }
  if (!haveInfo || !haveTmap || woz->trks == 0) {
    return "The WOZ image lacks INFO, TMAP or TRKS.";
  }
  if (woz->largestBytes < A2WOZ_EMPTY_TRACK_BITS / 8) {
    woz->largestBytes = A2WOZ_EMPTY_TRACK_BITS / 8;
  }
  return NULL;
}

uint8_t a2woz_trackAt(const A2Woz *woz, int half) {
  int quarter = half * 2;
  if (quarter < 0 || quarter >= A2WOZ_QUARTER_TRACKS) return A2WOZ_NO_TRACK;
  return woz->tmap[quarter];
}

uint32_t a2woz_load(const A2Woz *woz, A2WozRead read, uint8_t track,
                    uint8_t *data, uint32_t size) {
  if (track == A2WOZ_NO_TRACK) {
    uint32_t bytes = A2WOZ_EMPTY_TRACK_BITS / 8;
    if (bytes > size) return 0;
    memset(data, 0, bytes);
    return A2WOZ_EMPTY_TRACK_BITS;
  }
  uint32_t offset;
  uint32_t bits;
  if (woz->version == 1) {
    offset = woz->trks + (uint32_t)track * WOZ1_TRACK_BYTES;
    uint8_t count[2];
    if (!read(offset + WOZ1_BIT_COUNT, count, sizeof(count))) return 0;
    bits = le16(count);
  } else {
    uint8_t trk[WOZ2_TRK_BYTES];
    if (!read(woz->trks + (uint32_t)track * WOZ2_TRK_BYTES, trk,
              sizeof(trk))) {
      return 0;
    }
    offset = (uint32_t)le16(trk) * WOZ2_BLOCK;
    bits = le32(trk + 4);
  }
  uint32_t bytes = (bits + 7) / 8;
  if (bits == 0 || bytes > size || !read(offset, data, bytes)) return 0;
  return bits;
}
