/**
 * File: a2test.c
 * Description: Runs the Apple ][+ and //e (rp/src/apple2/a2machine.c with
 * Reload's 6502 and the 65C02 generated from it) on the PC, without
 * hardware.
 * License: GPL v3
 *
 *   a2test                          self-test with a built-in program
 *   a2test <rom> [frames] [text] [out.ppm] [char.rom] [p5.rom disk]
 *                                   run an Apple ][+ ROM, type text (a
 *                                   newline is a RETURN), print the screen;
 *                                   with out.ppm convert the picture
 *                                   (a2screen) and write it as the ST would
 *                                   show it, 320 x 200; with p5.rom and a
 *                                   disk image boot the disk in slot 6
 *                                   ("-" leaves out.ppm or char.rom out)
 *
 * <rom> is the 12 KB image of $D000-$FFFF, or 16 KB of $C000-$FFFF, or
 * 32 KB whose last 16 KB are $C000-$FFFF; a ROM with the //e's ID byte
 * ($06 at $FBB3) runs a //e;
 * char.rom the 2 KB video ROM (the //e's: 4 KB), p5.rom the Disk II's 256-byte boot ROM, disk
 * a 140 KB .dsk/.do (DOS order) or .po (ProDOS order), a .nib or a .woz. Apple's
 * ROMs are not part of this repository.
 *
 * A2TEST_TYPE_AT=n: start typing text n frames into the run.
 * A2TEST_STATE=n: after the run, save the state, run n frames, load the
 * state, run the n frames again and compare RAM, registers and picture.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "a2disk.h"
#include "a2machine.h"
#include "a2screen.h"
#include "a2sound.h"
#include "a2window.h"
#include "a2woz.h"

static uint8_t rom[A2MACHINE_IIE_ROM_SIZE];
static uint8_t charRom[0x1000];
static uint8_t p5Rom[A2DISK_SLOT_ROM_BYTES];
#define IMAGE_MAX 0x100000  // a .woz's size, at most
static uint8_t image[IMAGE_MAX];
static uint32_t imageSize;
static bool imageProdos;
static bool imageNib;
static bool imageWoz;
static A2Woz woz;
static uint8_t trackBuffer[0x4000];
static uint32_t trackBits;
static int loadedData = -1;  // as in a2drive.c

static const uint8_t *imageData = image;  // what readImage reads

static bool readImage(uint32_t offset, void *data, uint32_t size) {
  if (offset > imageSize || size > imageSize - offset) return false;
  memcpy(data, imageData + offset, size);
  return true;
}

// What a2drive.c does on the device: the track under the head, from the
// image into nibbles or bits.
static void serveTrack(void) {
  int half = a2disk_wantedHalfTrack();
  if (half < 0 || half == a2disk_loadedHalfTrack()) return;
  int track = imageWoz ? a2woz_trackAt(&woz, half) : half / 2;
  if (track != loadedData) {
    a2disk_setTrack(-1, NULL, 0);
    loadedData = -1;
    trackBits = 0;
    if (imageWoz) {
      trackBits = a2woz_load(&woz, readImage, (uint8_t)track, trackBuffer,
                             sizeof(trackBuffer));
      if (trackBits == 0) return;
    } else if (imageNib) {
      memcpy(trackBuffer, image + track * A2DISK_TRACK_NIBBLES,
             A2DISK_TRACK_NIBBLES);
    } else {
      for (int p = 0; p < A2DISK_SECTORS; p++) {
        int s = a2disk_imageSector(p, imageProdos);
        a2disk_nibblizeSector(trackBuffer, track, p,
                              image + (track * A2DISK_SECTORS + s) * 256);
      }
    }
    loadedData = track;
  }
  a2disk_setTrack(half, trackBuffer, trackBits);
}

// The cartridge window, as a2window.h expects it for the host test.
uint8_t a2test_window[0x10000];

// The self-test program at $FF00, written for this test (no Apple code): it
// copies a routine to $0300 and calls it there (once the Language Card's
// RAM is read, $FF00 is no longer the ROM); the routine writes the card's
// RAM and reads it back. Then the program prints HELLO on row 0, and
// echoes every key on row 8 with a speaker click.
static const uint8_t selfTest[] = {
    0xA2, 0x1D,        // FF00 LDX #$1D
    0xBD, 0x60, 0xFF,  // FF02 LDA $FF60,X
    0x9D, 0x00, 0x03,  // FF05 STA $0300,X
    0xCA,              // FF08 DEX
    0x10, 0xF7,        // FF09 BPL $FF02
    0x20, 0x00, 0x03,  // FF0B JSR $0300
    0xA2, 0x00,        // FF0E LDX #0
    0xBD, 0x40, 0xFF,  // FF10 LDA $FF40,X
    0xF0, 0x06,        // FF13 BEQ $FF1B
    0x9D, 0x00, 0x04,  // FF15 STA $0400,X  row 0
    0xE8,              // FF18 INX
    0xD0, 0xF5,        // FF19 BNE $FF10
    0xAD, 0x30, 0xC0,  // FF1B LDA $C030    click
    0xAD, 0x00, 0xC0,  // FF1E LDA $C000
    0x10, 0xFB,        // FF21 BPL $FF1E    wait for a key
    0x8D, 0x10, 0xC0,  // FF23 STA $C010    take it
    0x8D, 0x28, 0x04,  // FF26 STA $0428    row 8, column 0
    0x4C, 0x1B, 0xFF,  // FF29 JMP $FF1B
};
static const uint8_t selfTestMessage[] = {0xC8, 0xC5, 0xCC, 0xCC, 0xCF, 0x00};
// At $FF60, run at $0300.
static const uint8_t selfTestCard[] = {
    0xAD, 0x81, 0xC0,  // 0300 LDA $C081    read ROM, write RAM: once
    0xAD, 0x81, 0xC0,  // 0303 LDA $C081    and twice: writing enabled
    0xA9, 0xD3,        // 0306 LDA #'S'
    0x8D, 0x00, 0xD0,  // 0308 STA $D000    into the card's bank 2
    0xAD, 0x80, 0xC0,  // 030B LDA $C080    read the card's RAM
    0xAD, 0x00, 0xD0,  // 030E LDA $D000
    0x8D, 0x50, 0x04,  // 0311 STA $0450    row 16, column 0: 'S'
    0xAD, 0x82, 0xC0,  // 0314 LDA $C082    read the ROM again
    0xAD, 0x00, 0xD0,  // 0317 LDA $D000    the ROM's 0
    0x8D, 0x51, 0x04,  // 031A STA $0451    row 16, column 1: '@'
    0x60,              // 031D RTS
};

// The //e self-test, at $C400 of the //e's internal ROM (written for this
// test, no Apple code), reached from $FF00 with INTCXROM on, so that it
// keeps running while it switches the Language Card. It leaves its results
// in main memory at $0300.
static const uint8_t iieTestStart[] = {
    0x8D, 0x07, 0xC0,  // FF00 STA $C007    INTCXROM on
    0x4C, 0x00, 0xC4,  // FF03 JMP $C400
};
static const uint8_t iieTest[] = {
    0x8D, 0x05, 0xC0,  // C400 STA $C005    RAMWRT on
    0xA9, 0xAA,        // C403 LDA #$AA
    0x8D, 0x00, 0x08,  // C405 STA $0800    auxiliary
    0x8D, 0x04, 0xC0,  // C408 STA $C004    RAMWRT off
    0xA9, 0x55,        // C40B LDA #$55
    0x8D, 0x00, 0x08,  // C40D STA $0800    main
    0x8D, 0x03, 0xC0,  // C410 STA $C003    RAMRD on
    0xAD, 0x00, 0x08,  // C413 LDA $0800    $AA
    0x8D, 0x00, 0x03,  // C416 STA $0300
    0xAD, 0x13, 0xC0,  // C419 LDA $C013    RAMRD: bit 7
    0x8D, 0x02, 0x03,  // C41C STA $0302
    0x8D, 0x02, 0xC0,  // C41F STA $C002    RAMRD off
    0xAD, 0x00, 0x08,  // C422 LDA $0800    $55
    0x8D, 0x01, 0x03,  // C425 STA $0301
    0x8D, 0x09, 0xC0,  // C428 STA $C009    ALTZP on
    0xA9, 0x11,        // C42B LDA #$11
    0x85, 0x10,        // C42D STA $10      auxiliary zero page
    0x8D, 0x08, 0xC0,  // C42F STA $C008    ALTZP off
    0xA9, 0x22,        // C432 LDA #$22
    0x85, 0x10,        // C434 STA $10      main zero page
    0x8D, 0x09, 0xC0,  // C436 STA $C009    ALTZP on
    0xA5, 0x10,        // C439 LDA $10      $11
    0x8D, 0x03, 0x03,  // C43B STA $0303
    0xAD, 0x83, 0xC0,  // C43E LDA $C083    the card's RAM, bank 2:
    0xAD, 0x83, 0xC0,  // C441 LDA $C083    read and write
    0xA9, 0x77,        // C444 LDA #$77
    0x8D, 0x00, 0xD0,  // C446 STA $D000    the auxiliary card
    0x8D, 0x08, 0xC0,  // C449 STA $C008    ALTZP off
    0xAD, 0x00, 0xD0,  // C44C LDA $D000    the main card: 0
    0x8D, 0x05, 0x03,  // C44F STA $0305
    0x8D, 0x09, 0xC0,  // C452 STA $C009    ALTZP on
    0xAD, 0x00, 0xD0,  // C455 LDA $D000    $77
    0x8D, 0x04, 0x03,  // C458 STA $0304
    0x8D, 0x08, 0xC0,  // C45B STA $C008    ALTZP off
    0xAD, 0x82, 0xC0,  // C45E LDA $C082    the ROM again
    0x8D, 0x01, 0xC0,  // C461 STA $C001    80STORE on
    0x8D, 0x55, 0xC0,  // C464 STA $C055    PAGE2: auxiliary
    0xA9, 0xC1,        // C467 LDA #$C1
    0x8D, 0x00, 0x04,  // C469 STA $0400
    0x8D, 0x54, 0xC0,  // C46C STA $C054    PAGE1: main
    0xA9, 0xC2,        // C46F LDA #$C2
    0x8D, 0x00, 0x04,  // C471 STA $0400
    0x8D, 0x00, 0xC0,  // C474 STA $C000    80STORE off
    0xAD, 0x00, 0xC3,  // C477 LDA $C300    internal ROM: $A5
    0x8D, 0x06, 0x03,  // C47A STA $0306
    0xA9, 0xFF,        // C47D LDA #$FF
    0x8D, 0x07, 0x03,  // C47F STA $0307
    0x9C, 0x07, 0x03,  // C482 STZ $0307    65C02: 0
    0x80, 0xFE,        // C485 BRA $C485
};

static void printScreen(void) {
  for (int row = 0; row < 24; row++) {
    char text[41];
    a2machine_getTextRow(row, text);
    printf("|%s|\n", text);
  }
}

// Frames whose samples (a2sound) change, and the changes in them: a tone
// of f Hz makes 2 f / 60 changes a frame.
static int toneFrames;
static long toneChanges;

static void noteSound(void) {
  a2sound_frame();
  const volatile uint16_t *words = A2WINDOW_WORDS(
      A2WINDOW_SAMPLES_OFFSET +
      ((A2WINDOW_WORDS(A2WINDOW_SAMPLE_COUNT_OFFSET)[0] - 1) %
       A2WINDOW_SAMPLE_BLOCKS) * A2WINDOW_SAMPLE_BLOCK);
  // In the order the ST reads them: each word's high byte first.
  uint8_t block[A2WINDOW_SAMPLE_BLOCK];
  for (int i = 0; i < A2WINDOW_SAMPLE_BLOCK; i += 2) {
    block[i] = (uint8_t)(words[i / 2] >> 8);
    block[i + 1] = (uint8_t)words[i / 2];
  }
  int changes = 0;
  for (int i = 1; i < A2WINDOW_SAMPLE_BLOCK; i++) {
    if (block[i] != block[i - 1]) changes++;
  }
  if (changes == 0) return;
  toneFrames++;
  toneChanges += changes;
}

// Run frames frames, typing text a key at a time as the program takes them.
static double run(int frames, const char *text) {
  clock_t t0 = clock();
  for (int i = 0; i < frames; i++) {
    if (text != NULL && *text != '\0' && !a2machine_keyPending()) {
      char ch = *text++;
      if (ch == '\n') ch = '\r';
      if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
      a2machine_key((uint8_t)ch);
    }
    serveTrack();
    a2machine_frame();
    noteSound();
  }
  return (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / frames;
}

// Saved states in memory, as a2state.c writes them to a file.
static uint8_t stateBuffer[0x24000];  // a //e's state: about 128 KB
static unsigned stateAt;

static bool stateToBuffer(void *data, unsigned size) {
  if (stateAt + size > sizeof(stateBuffer)) return false;
  memcpy(stateBuffer + stateAt, data, size);
  stateAt += size;
  return true;
}

static bool stateFromBuffer(void *data, unsigned size) {
  if (stateAt + size > sizeof(stateBuffer)) return false;
  memcpy(data, stateBuffer + stateAt, size);
  stateAt += size;
  return true;
}

typedef struct {
  uint8_t ram[0xC000];
  A2MachineRegs regs;
  uint8_t video;
  uint8_t screen[A2WINDOW_SCREEN_SIZE];
} Snapshot;

static void snapshot(Snapshot *s) {
  memcpy(s->ram, a2machine_ram(), sizeof(s->ram));
  a2machine_getRegs(&s->regs);
  s->video = a2machine_videoMode();
  (void)a2screen_update(0);
  memcpy(s->screen, a2test_window + A2WINDOW_SCREEN_OFFSET,
         sizeof(s->screen));
}

// Save, run frames, load, run them again: the Apple must end where it did.
static bool stateRoundTrip(int frames) {
  stateAt = 0;
  if (!a2machine_saveState(stateToBuffer) ||
      stateAt != a2machine_stateSize()) {
    return false;
  }
  unsigned size = stateAt;
  static Snapshot first, second;
  run(frames, NULL);
  snapshot(&first);
  stateAt = 0;
  if (!a2machine_loadState(stateFromBuffer) || stateAt != size) return false;
  run(frames, NULL);
  snapshot(&second);
  printf("state: %u bytes, after %d frames %s\n", size, frames,
         memcmp(&first, &second, sizeof(first)) == 0 ? "the same" : "DIFFERENT");
  return memcmp(&first, &second, sizeof(first)) == 0;
}

// Write the window as the ST shows it: palette, then the 192 lines of
// bitplanes on ST lines 4 to 195 of a 320 x 200 picture.
static int writePicture(const char *path) {
  FILE *f = fopen(path, "wb");
  if (f == NULL) {
    perror(path);
    return 1;
  }
  const volatile uint16_t *pal = A2WINDOW_WORDS(A2WINDOW_PALETTE_OFFSET);
  // Medium resolution (80 columns): 640 x 200, two planes; a frame of both
  // resolutions is medium from the line in the REZ word's high byte, and
  // its low lines show each pixel twice.
  uint16_t rez = A2WINDOW_WORDS(A2WINDOW_REZ_OFFSET)[0];
  int mediumFrom = rez == 1 ? 0 : (rez >> 8) != 0 ? rez >> 8 : A2WINDOW_LINES;
  int width = rez != 0 ? 640 : 320;
  fprintf(f, "P6\n%d 200\n255\n", width);
  for (int y = 0; y < 200; y++) {
    int line = y - 4;
    bool medium = line >= mediumFrom;
    int planes = medium ? 2 : 4;
    for (int x = 0; x < width; x++) {
      int c = 0;
      int sx = (width == 640 && !medium) ? x / 2 : x;
      if (line >= 0 && line < A2WINDOW_LINES) {
        const volatile uint16_t *w = A2WINDOW_WORDS(
            A2WINDOW_SCREEN_OFFSET + line * A2WINDOW_LINE_BYTES +
            (sx / 16) * 2 * planes);
        int bit = 15 - (sx & 15);
        for (int plane = 0; plane < planes; plane++) {
          c |= ((w[plane] >> bit) & 1) << plane;
        }
      }
      uint16_t rgb = pal[c];
      uint8_t px[3] = {(uint8_t)(((rgb >> 8) & 7) * 255 / 7),
                       (uint8_t)(((rgb >> 4) & 7) * 255 / 7),
                       (uint8_t)((rgb & 7) * 255 / 7)};
      fwrite(px, 1, 3, f);
    }
  }
  fclose(f);
  return 0;
}

static int check(const char *what, bool ok) {
  printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
  return ok ? 0 : 1;
}

// The disk test: a 140 KB image with a pattern, its track 17 read back
// through the controller as DOS's RWTS reads it (latch polled every 7
// cycles, fields found by their marks, 6-and-2 decoded by a table built
// here), every sector compared. Then the same as a WOZ 2 image made here,
// with 10-bit sync bytes in the gaps, which the latch has to find its
// way into from wherever on the track reading starts.
static uint32_t diskCycle;

static uint8_t nextNibble(void) {
  for (int i = 0; i < 1000; i++) {
    diskCycle += 7;
    uint8_t v = a2disk_io(0xC, true, 0, diskCycle);
    if (v & 0x80) {
      diskCycle += 9;  // what RWTS does with it before the next read
      return v;
    }
  }
  return 0;
}

static bool findMark(uint8_t third) {
  for (int i = 0; i < 20000; i++) {
    if (nextNibble() != 0xD5) continue;
    if (nextNibble() != 0xAA) continue;
    if (nextNibble() == third) return true;
  }
  return false;
}

static uint8_t read44(void) {
  uint8_t a = nextNibble();
  uint8_t b = nextNibble();
  return (uint8_t)(((a << 1) | 1) & b);
}

// The pattern image as a WOZ 2 at out: each track nibblized, each nibble
// 8 bits and the gaps' FF 10 bits. Returns the file's size.
#define WOZ_TEST_BLOCKS 14
static uint32_t makeWoz(uint8_t *out) {
  static const int gap1 = 320, address = 14, gap2 = 6, data = 349, gap3 = 27;
  const int sector = address + gap2 + data + gap3;
  const uint32_t trks = 256, first = 3;  // TRKS data, the first track block
  uint32_t size = first * 512 + A2DISK_TRACKS * WOZ_TEST_BLOCKS * 512;
  memset(out, 0, size);
  memcpy(out, "WOZ2\xFF\x0A\x0D\x0A", 8);
  memcpy(out + 12, "INFO", 4);
  out[16] = 60;
  out[20] = 2;  // INFO version
  out[21] = 1;  // 5.25"
  out[20 + 44] = WOZ_TEST_BLOCKS;
  memcpy(out + 80, "TMAP", 4);
  out[84] = 160;
  for (int q = 0; q < 160; q++) {
    int t = (q + 1) / 4;
    out[88 + q] = (uint8_t)(t < A2DISK_TRACKS ? t : 0xFF);
  }
  memcpy(out + trks - 8, "TRKS", 4);
  uint32_t trksSize = size - trks;
  for (int i = 0; i < 4; i++) out[trks - 4 + i] = (uint8_t)(trksSize >> (8 * i));
  uint8_t nibbles[A2DISK_TRACK_NIBBLES];
  for (int t = 0; t < A2DISK_TRACKS; t++) {
    for (int p = 0; p < A2DISK_SECTORS; p++) {
      a2disk_nibblizeSector(nibbles, t, p,
                            image + (t * A2DISK_SECTORS +
                                     a2disk_imageSector(p, false)) * 256);
    }
    uint8_t *bits = out + (first + t * WOZ_TEST_BLOCKS) * 512;
    uint32_t n = 0;
    for (int i = 0; i < A2DISK_TRACK_NIBBLES; i++) {
      int o = (i - gap1) % sector;
      bool gap = i < gap1 || (o >= address && o < address + gap2) ||
                 o >= address + gap2 + data;
      for (int b = 7; b >= 0; b--, n++) {
        if ((nibbles[i] >> b) & 1) bits[n >> 3] |= (uint8_t)(0x80 >> (n & 7));
      }
      if (gap) n += 2;  // the sync byte's two 0 bits
    }
    uint8_t *trk = out + trks + t * 8;
    uint16_t block = (uint16_t)(first + t * WOZ_TEST_BLOCKS);
    trk[0] = (uint8_t)block;
    trk[1] = (uint8_t)(block >> 8);
    trk[2] = WOZ_TEST_BLOCKS;
    for (int i = 0; i < 4; i++) trk[4 + i] = (uint8_t)(n >> (8 * i));
  }
  return size;
}

static int diskTestRun(bool asWoz) {
  static const uint8_t table[64] = {
      0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC,
      0xAD, 0xAE, 0xAF, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xBA,
      0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xCB, 0xCD, 0xCE, 0xCF, 0xD3, 0xD6,
      0xD7, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE5, 0xE6, 0xE7,
      0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF5,
      0xF6, 0xF7, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
  uint8_t decode[256];
  memset(decode, 0xFF, sizeof(decode));
  for (int i = 0; i < 64; i++) decode[table[i]] = (uint8_t)i;
  for (int i = 0; i < A2DISK_IMAGE_BYTES; i++) {
    image[i] = (uint8_t)(i * 7 + (i >> 8) * 13 + (i >> 12));
  }
  imageProdos = false;
  imageNib = false;
  imageWoz = asWoz;
  imageData = image;
  loadedData = -1;
  const char *kind = asWoz ? ".woz: " : ".dsk: ";
  if (asWoz) {
    imageData = image + 0x30000;
    imageSize = makeWoz(image + 0x30000);
    const char *error = a2woz_open(&woz, readImage, imageSize);
    if (error != NULL) printf("%s\n", error);
    if (check(".woz: header read", error == NULL)) return 1;
  }
  memset(p5Rom, 0x60, sizeof(p5Rom));
  a2disk_init(p5Rom);
  a2disk_insert(true);
  int failed = 0;
  // To track 17 as RWTS steps: the next phase on, the last one off.
  int phase = 0;
  for (int half = 0; half < 34; half++) {
    int next = (phase + 1) & 3;
    a2disk_io((uint8_t)(next * 2 + 1), true, 0, 0);
    a2disk_io((uint8_t)(phase * 2), true, 0, 0);
    phase = next;
  }
  failed += check("head stepped to track 17", a2disk_wantedTrack() == 17);
  a2disk_io(0x9, true, 0, 0);  // motor on
  a2disk_io(0xE, true, 0, 0);  // Q7 low: read
  serveTrack();
  diskCycle = 12345;  // somewhere in the track
  bool seen[16] = {false};
  int good = 0;
  for (int n = 0; n < 32 && good < 16; n++) {
    if (!findMark(0x96)) break;
    uint8_t vol = read44(), trk = read44(), sec = read44(), sum = read44();
    if (vol != 254 || trk != 17 || sec > 15 || (vol ^ trk ^ sec) != sum) {
      break;
    }
    if (!findMark(0xAD)) break;
    uint8_t values[343];
    uint8_t last = 0;
    for (int i = 0; i < 343; i++) {
      last ^= decode[nextNibble()];
      values[i] = last;
    }
    if (values[342] != 0) break;  // the checksum
    uint8_t data[256];
    for (int i = 0; i < 256; i++) {
      uint8_t low = (uint8_t)((values[i % 86] >> (2 * (i / 86))) & 3);
      data[i] = (uint8_t)((values[86 + i] << 2) | ((low & 1) << 1) |
                          (low >> 1));
    }
    int s = a2disk_imageSector(sec, false);
    if (memcmp(data, image + (17 * 16 + s) * 256, 256) != 0) break;
    if (!seen[sec]) good++;
    seen[sec] = true;
  }
  char label[64];
  snprintf(label, sizeof(label), "%s16 sectors of track 17 read back", kind);
  failed += check(label, good == 16);
  a2disk_io(0xD, true, 0, diskCycle);  // Q6 high
  failed += check("write protected",
                  a2disk_io(0xE, true, 0, diskCycle) == 0x80);
  imageWoz = false;
  imageData = image;
  return failed;
}

static int iieSelfTestRun(void) {
  memset(rom, 0, sizeof(rom));
  memcpy(rom + 0x3F00, iieTestStart, sizeof(iieTestStart));
  memcpy(rom + 0x0400, iieTest, sizeof(iieTest));
  rom[0x0300] = 0xA5;  // $C300
  rom[0x3FFC] = 0x00;  // reset vector: $FF00
  rom[0x3FFD] = 0xFF;
  a2machine_init(A2MACHINE_IIE, rom);
  a2machine_frame();
  const uint8_t *main = a2machine_ram(), *aux = a2machine_auxRam();
  A2MachineRegs r;
  a2machine_getRegs(&r);
  int failed = 0;
  failed += check("//e: test program ran to its end",
                  r.pc >= 0xC485 && r.pc <= 0xC487);
  failed += check("//e: RAMWRT writes auxiliary memory",
                  aux[0x0800] == 0xAA && main[0x0800] == 0x55);
  failed += check("//e: RAMRD reads auxiliary memory",
                  main[0x0300] == 0xAA && main[0x0301] == 0x55);
  failed += check("//e: RAMRD status at $C013", main[0x0302] & 0x80);
  failed += check("//e: ALTZP", aux[0x10] == 0x11 && main[0x10] == 0x22 &&
                                    main[0x0303] == 0x11);
  failed += check("//e: auxiliary Language Card",
                  main[0x0304] == 0x77 && main[0x0305] == 0x00);
  failed += check("//e: 80STORE with PAGE2",
                  aux[0x0400] == 0xC1 && main[0x0400] == 0xC2);
  failed += check("//e: internal ROM at $C300", main[0x0306] == 0xA5);
  failed += check("//e: 65C02 STZ", main[0x0307] == 0x00);
  failed += check("//e: state saved and loaded", stateRoundTrip(5));
  return failed;
}

static int selfTestRun(void) {
  memset(rom, 0, sizeof(rom));
  memcpy(rom + 0x2F00, selfTest, sizeof(selfTest));
  memcpy(rom + 0x2F40, selfTestMessage, sizeof(selfTestMessage));
  memcpy(rom + 0x2F60, selfTestCard, sizeof(selfTestCard));
  rom[0x2FFC] = 0x00;  // reset vector: $FF00
  rom[0x2FFD] = 0xFF;
  a2machine_init(A2MACHINE_IIPLUS, rom);
  run(5, "AB");
  printScreen();
  char row0[41], row8[41], row16[41];
  a2machine_getTextRow(0, row0);
  a2machine_getTextRow(8, row8);
  a2machine_getTextRow(16, row16);
  int failed = 0;
  failed += check("text output on row 0", strncmp(row0, "HELLO", 5) == 0);
  failed += check("Language Card RAM written and read", row16[0] == 'S');
  failed += check("ROM back after $C082", row16[1] == '@');
  failed += check("keyboard echo on row 8", row8[0] == 'B');
  failed += check("key taken by $C010", !a2machine_keyPending());
  failed += check("speaker clicks", a2machine_speakerClicks() == 3);
  failed += check("text mode", a2machine_videoMode() == A2MACHINE_VIDEO_TEXT);
  failed += check("state saved and loaded", stateRoundTrip(30));
  failed += diskTestRun(false);
  failed += diskTestRun(true);
  failed += iieSelfTestRun();
  return failed == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
  if (argc < 2) return selfTestRun();

  FILE *f = fopen(argv[1], "rb");
  if (f == NULL) {
    perror(argv[1]);
    return 1;
  }
  static uint8_t file[0x8000 + 1];
  size_t size = fread(file, 1, sizeof(file), f);
  fclose(f);
  if (size != 0x3000 && size != 0x4000 && size != 0x8000) {
    fprintf(stderr, "%s: want 12288, 16384 or 32768 bytes, not %zu\n",
            argv[1], size);
    return 1;
  }
  // The ID byte at $FBB3: $06 on a //e.
  A2MachineModel model = size >= 0x4000 && file[size - (0x10000 - 0xFBB3)] == 0x06
                             ? A2MACHINE_IIE
                             : A2MACHINE_IIPLUS;
  size_t romSize =
      model == A2MACHINE_IIE ? A2MACHINE_IIE_ROM_SIZE : A2MACHINE_ROM_SIZE;
  memcpy(rom, file + size - romSize, romSize);
  printf("%s\n", model == A2MACHINE_IIE ? "Apple //e" : "Apple ][+");
  int frames = argc > 2 ? atoi(argv[2]) : 120;
  const char *text = argc > 3 ? argv[3] : NULL;

  bool haveChar = argc > 5 && strcmp(argv[5], "-") != 0;
  if (haveChar) {
    // The ][+'s 2 KB, or the //e's 4 KB (the first of an 8 KB file).
    size_t want = model == A2MACHINE_IIE ? 0x1000 : 0x800;
    FILE *c = fopen(argv[5], "rb");
    if (c == NULL || fread(charRom, 1, want, c) != want) {
      fprintf(stderr, "%s: want %zu bytes\n", argv[5], want);
      return 1;
    }
    fclose(c);
  }

  const uint8_t *p5 = NULL;
  if (argc > 7) {
    FILE *c = fopen(argv[6], "rb");
    if (c == NULL || fread(p5Rom, 1, sizeof(p5Rom), c) != sizeof(p5Rom)) {
      fprintf(stderr, "%s: want 256 bytes\n", argv[6]);
      return 1;
    }
    fclose(c);
    const char *dot = strrchr(argv[7], '.');
    imageProdos = dot != NULL && strcmp(dot, ".po") == 0;
    imageNib = dot != NULL && strcmp(dot, ".nib") == 0;
    imageWoz = dot != NULL && strcmp(dot, ".woz") == 0;
    size_t want = imageNib ? (size_t)A2DISK_TRACKS * A2DISK_TRACK_NIBBLES
                           : A2DISK_IMAGE_BYTES;
    c = fopen(argv[7], "rb");
    size_t got = c != NULL ? fread(image, 1, sizeof(image), c) : 0;
    if (c == NULL || (!imageWoz && got != want)) {
      fprintf(stderr, "%s: want %zu bytes\n", argv[7], want);
      return 1;
    }
    fclose(c);
    imageSize = (uint32_t)got;
    if (imageWoz) {
      const char *error = a2woz_open(&woz, readImage, imageSize);
      if (error != NULL) {
        fprintf(stderr, "%s: %s\n", argv[7], error);
        return 1;
      }
      printf("WOZ%d, longest track %u bytes\n", woz.version,
             (unsigned)woz.largestBytes);
    }
    p5 = p5Rom;
  }
  a2machine_init(model, rom);
  a2disk_init(p5);
  if (p5 != NULL) a2disk_insert(true);
  // A joystick held left and centred vertically, its button down, so that
  // PRINT PDL(0);PDL(1);PEEK(49249) shows the game port: about 0, 128 and
  // a value of 128 or more.
  a2machine_setPaddle(0, 0);
  a2machine_setPaddle(1, 128);
  a2machine_setButtons(0x01);
  a2screen_init();
  a2screen_setCharRom(haveChar ? charRom : NULL, model == A2MACHINE_IIE);
  // A second to boot first: the Monitor's reset routine clears the keyboard
  // strobe, so a key typed meanwhile is lost, as on the real machine.
  run(60, NULL);
  const char *typeAt = getenv("A2TEST_TYPE_AT");
  int wait = typeAt != NULL ? atoi(typeAt) : 0;
  if (wait > 0 && wait < frames) {
    run(wait, NULL);
    frames -= wait;
  }
  double us = run(frames, text);
  printf("%d frames, %.1f us/frame on this PC (the Apple's: %d)\n", frames, us,
         A2MACHINE_FRAME_US);
  A2MachineRegs r;
  a2machine_getRegs(&r);
  printf("PC %04X A %02X X %02X Y %02X S %02X P %02X, video %02X, %u clicks\n",
         r.pc, r.a, r.x, r.y, r.s, r.p, a2machine_videoMode(),
         (unsigned)a2machine_speakerClicks());
  printScreen();
  const char *stateFrames = getenv("A2TEST_STATE");
  if (stateFrames != NULL && !stateRoundTrip(atoi(stateFrames))) return 1;
  if (toneFrames > 0) {
    printf("sound: %d frames with a tone, %ld changes a frame (%ld Hz)\n",
           toneFrames, toneChanges / toneFrames,
           toneChanges / toneFrames * 30);
  }
  if (argc > 4 && strcmp(argv[4], "-") != 0) {
    clock_t t0 = clock();
    int lines = a2screen_update(60 + (uint32_t)frames);
    double ms = (double)(clock() - t0) * 1e3 / CLOCKS_PER_SEC;
    int again = a2screen_update(60 + (uint32_t)frames);
    printf("converted %d lines in %.2f ms on this PC; unchanged after: %d\n",
           lines, ms, again);
    return writePicture(argv[4]);
  }
  return 0;
}
