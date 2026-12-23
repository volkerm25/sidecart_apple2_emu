/**
 * File: a2test.c
 * Description: Runs the Apple ][+ (rp/src/apple2/a2machine.c with Reload's
 * 6502) on the PC, without hardware.
 * License: GPL v3
 *
 *   a2test                          self-test with a built-in program
 *   a2test <rom> [frames] [text] [out.ppm] [char.rom]
 *                                   run an Apple ][+ ROM, type text (a
 *                                   newline is a RETURN), print the screen;
 *                                   with out.ppm convert the picture
 *                                   (a2screen) and write it as the ST would
 *                                   show it, 320 x 200
 *
 * <rom> is the 12 KB image of $D000-$FFFF, or 16 KB of $C000-$FFFF;
 * char.rom the 2 KB video ROM. Apple's ROMs are not part of this
 * repository.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "a2machine.h"
#include "a2screen.h"
#include "a2window.h"

static uint8_t rom[A2MACHINE_ROM_SIZE];
static uint8_t charRom[0x800];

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

static void printScreen(void) {
  for (int row = 0; row < 24; row++) {
    char text[41];
    a2machine_getTextRow(row, text);
    printf("|%s|\n", text);
  }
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
    a2machine_frame();
  }
  return (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / frames;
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
  fprintf(f, "P6\n320 200\n255\n");
  for (int y = 0; y < 200; y++) {
    int line = y - 4;
    for (int x = 0; x < 320; x++) {
      int c = 0;
      if (line >= 0 && line < A2WINDOW_LINES) {
        const volatile uint16_t *w = A2WINDOW_WORDS(
            A2WINDOW_SCREEN_OFFSET + line * A2WINDOW_LINE_BYTES + (x / 16) * 8);
        int bit = 15 - (x & 15);
        for (int plane = 0; plane < 4; plane++) {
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

static int selfTestRun(void) {
  memset(rom, 0, sizeof(rom));
  memcpy(rom + 0x2F00, selfTest, sizeof(selfTest));
  memcpy(rom + 0x2F40, selfTestMessage, sizeof(selfTestMessage));
  memcpy(rom + 0x2F60, selfTestCard, sizeof(selfTestCard));
  rom[0x2FFC] = 0x00;  // reset vector: $FF00
  rom[0x2FFD] = 0xFF;
  a2machine_init(rom);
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
  return failed == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
  if (argc < 2) return selfTestRun();

  FILE *f = fopen(argv[1], "rb");
  if (f == NULL) {
    perror(argv[1]);
    return 1;
  }
  static uint8_t file[0x4000 + 1];
  size_t size = fread(file, 1, sizeof(file), f);
  fclose(f);
  if (size != 0x3000 && size != 0x4000) {
    fprintf(stderr, "%s: want 12288 or 16384 bytes, not %zu\n", argv[1], size);
    return 1;
  }
  memcpy(rom, file + size - A2MACHINE_ROM_SIZE, A2MACHINE_ROM_SIZE);
  int frames = argc > 2 ? atoi(argv[2]) : 120;
  const char *text = argc > 3 ? argv[3] : NULL;

  if (argc > 5) {
    FILE *c = fopen(argv[5], "rb");
    if (c == NULL || fread(charRom, 1, sizeof(charRom), c) != sizeof(charRom)) {
      fprintf(stderr, "%s: want 2048 bytes\n", argv[5]);
      return 1;
    }
    fclose(c);
  }

  a2machine_init(rom);
  // A joystick held left and centred vertically, its button down, so that
  // PRINT PDL(0);PDL(1);PEEK(49249) shows the game port: about 0, 128 and
  // a value of 128 or more.
  a2machine_setPaddle(0, 0);
  a2machine_setPaddle(1, 128);
  a2machine_setButtons(0x01);
  a2screen_init();
  a2screen_setCharRom(argc > 5 ? charRom : NULL);
  // A second to boot first: the Monitor's reset routine clears the keyboard
  // strobe, so a key typed meanwhile is lost, as on the real machine.
  run(60, NULL);
  double us = run(frames, text);
  printf("%d frames, %.1f us/frame on this PC (the Apple's: %d)\n", frames, us,
         A2MACHINE_FRAME_US);
  A2MachineRegs r;
  a2machine_getRegs(&r);
  printf("PC %04X A %02X X %02X Y %02X S %02X P %02X, video %02X, %u clicks\n",
         r.pc, r.a, r.x, r.y, r.s, r.p, a2machine_videoMode(),
         (unsigned)a2machine_speakerClicks());
  printScreen();
  if (argc > 4) {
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
