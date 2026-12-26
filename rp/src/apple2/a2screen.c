/**
 * File: a2screen.c
 * Description: The Apple's picture as an ST screen (see a2screen.h).
 * License: GPL v3
 */

#include "a2screen.h"

#include <stdbool.h>
#include <string.h>

#include "a2machine.h"
#include "a2window.h"

#ifndef A2_HOST_TEST
#include "a2host.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#endif

#define ST_LEFT 20  // the ST pixel of the Apple's pixel 0
#define MIXED_TEXT_LINE 160

#define BLACK 0
#define VIOLET 3
#define BLUE 6
#define ORANGE 9
#define GREEN 12
#define WHITE 15

enum {
  KIND_TEXT = 1,
  KIND_LORES = 2,
  KIND_HIRES = 3,
  KIND_TEXT80 = 4,  // the //e's 80 columns
  KIND_DHIRES = 5,  // the //e's double hi-res
};

// In a medium-resolution frame (80 columns on screen) the colours become
// four greys, by their brightness.
static const uint8_t greyOf[16] = {0, 1, 1, 2, 1, 2, 2, 2,
                                   1, 2, 2, 2, 2, 3, 2, 3};
static const uint16_t greyPalette[4] = {0x000, 0x333, 0x555, 0x777};
// The REZ word as published: the resolution, and the line where medium
// starts (see a2screen.h).
static uint16_t publishedRez;

// The ST palette entry of each of the Apple's colours: white and violet
// change places, so that in a frame of both resolutions the medium lines'
// colour 3 is white with the low lines' palette.
static uint8_t stEntry(unsigned colour) {
  return (uint8_t)(colour == 3 ? 15 : colour == 15 ? 3 : colour);
}

// The Apple's 16 lo-res colours as ST palette words ($0RGB, 0-7 each),
// from the NTSC colours as most emulators show them.
static const uint16_t palette[16] = {
    0x000,  // 0 black
    0x502,  // 1 magenta
    0x217,  // 2 dark blue
    0x717,  // 3 purple (hi-res violet)
    0x032,  // 4 dark green
    0x444,  // 5 grey
    0x147,  // 6 medium blue (hi-res blue)
    0x547,  // 7 light blue
    0x230,  // 8 brown
    0x730,  // 9 orange (hi-res orange)
    0x444,  // 10 grey
    0x745,  // 11 pink
    0x160,  // 12 light green (hi-res green)
    0x570,  // 13 yellow
    0x375,  // 14 aqua
    0x777,  // 15 white
};

static const uint8_t *charRom;
static bool charRomIie;  // the //e's: bit 0 the left dot, 0 bits lit
static uint32_t lineHash[A2WINDOW_LINES];
static bool convertAll;
static bool textShown;  // a2screen_showText's text is over the picture
// a2screen_setMessage's row over the picture's first eight lines.
static bool messageOn;
static uint8_t messageCodes[40];
static uint16_t renderingFrame;

// One line as ST colour indexes; the 20 pixels at each side stay black.
static uint8_t pixels[320];

// Per colour index, its four plane bits, one per byte (see packLine).
static uint32_t planeBits[16];

static uint16_t textAddress(int row, bool page2) {
  return (uint16_t)((page2 ? 0x0800 : 0x0400) + 128 * (row & 7) +
                    40 * (row >> 3));
}

static uint16_t hiresAddress(int y, bool page2) {
  return (uint16_t)((page2 ? 0x4000 : 0x2000) + 1024 * (y & 7) +
                    128 * ((y >> 3) & 7) + 40 * (y >> 6));
}

static uint32_t hashLine(const uint8_t *src, uint32_t seed) {
  uint32_t h = 2166136261u ^ seed;
  for (int i = 0; i < 40; i++) h = (h ^ src[i]) * 16777619u;
  return h;
}

static bool hasFlashing(const uint8_t *src) {
  for (int i = 0; i < 40; i++) {
    if ((src[i] & 0xC0) == 0x40) return true;
  }
  return false;
}

// The //e's video ROM holds the alternate set: $00-$3F inverse, $40-$5F
// MouseText, $60-$7F inverse lower case, $80-$FF normal. In the primary
// set $40-$7F flash instead, with the inverse characters of $00-$3F.
// The dots of one row of a //e character, bit 0 the left one.
static uint8_t glyphIie(unsigned code, int dotRow, bool flashOn,
                        bool altChar) {
  uint8_t flip = 0;
  if (!altChar && code >= 0x40 && code < 0x80) {
    code &= 0x3F;
    if (!flashOn) flip = 0x7F;
  }
  uint8_t bits =
      charRom != NULL ? (uint8_t)(~charRom[code * 8 + dotRow] & 0x7F) : 0;
  return bits ^ flip;
}

static void renderTextIie(const uint8_t *src, int dotRow, bool flashOn,
                          bool altChar) {
  uint8_t *p = pixels + ST_LEFT;
  for (int col = 0; col < 40; col++, p += 7) {
    uint8_t bits = glyphIie(src[col], dotRow, flashOn, altChar);
    for (int i = 0; i < 7; i++) p[i] = ((bits >> i) & 1) ? WHITE : BLACK;
  }
}

static void renderText(const uint8_t *src, int dotRow, bool flashOn,
                       bool altChar) {
  if (charRomIie) {
    renderTextIie(src, dotRow, flashOn, altChar);
    return;
  }
  uint8_t *p = pixels + ST_LEFT;
  for (int col = 0; col < 40; col++, p += 7) {
    uint8_t code = src[col];
    uint8_t bits = charRom != NULL ? charRom[code * 8 + dotRow] & 0x7F : 0;
    if (code < 0x40 || (code < 0x80 && flashOn)) bits ^= 0x7F;
    for (int i = 0; i < 7; i++) p[i] = ((bits >> (6 - i)) & 1) ? WHITE : BLACK;
  }
}

static void renderLores(const uint8_t *src, bool lowerBlock) {
  uint8_t *p = pixels + ST_LEFT;
  for (int col = 0; col < 40; col++, p += 7) {
    uint8_t c = lowerBlock ? (uint8_t)(src[col] >> 4) : (uint8_t)(src[col] & 15);
    memset(p, c, 7);
  }
}

static uint8_t hiresColour(int x, bool shifted) {
  if (x & 1) return shifted ? ORANGE : GREEN;
  return shifted ? BLUE : VIOLET;
}

static void renderHires(const uint8_t *src) {
  // on[x + 1] is dot x; on[0] and on[281] stay dark.
  uint8_t on[282];
  bool shifted[280];
  on[0] = 0;
  on[281] = 0;
  for (int col = 0; col < 40; col++) {
    uint8_t b = src[col];
    for (int i = 0; i < 7; i++) {
      on[col * 7 + i + 1] = (b >> i) & 1;
      shifted[col * 7 + i] = (b & 0x80) != 0;
    }
  }
  uint8_t *p = pixels + ST_LEFT;
  for (int x = 0; x < 280; x++) {
    uint8_t left = on[x], self = on[x + 1], right = on[x + 2];
    if (self) {
      p[x] = (left || right) ? WHITE : hiresColour(x, shifted[x]);
    } else if (left && right) {
      p[x] = hiresColour(x - 1, shifted[x - 1]);
    } else {
      p[x] = BLACK;
    }
  }
}

// Double hi-res in low resolution: the 560 dots, per byte column the
// auxiliary byte's seven then the main one's, as 280 ST pixels of two dots
// each. A pixel with both dots dark is black; else it takes the colour of
// the four dots around it (one before, its two, one after), each dot
// standing for the bit of the colour its place in the colour cycle gives,
// the first dot of the line bit 1 (checked on Rampage's title picture). So
// fine detail, white text on a picture for one, keeps the shape it has on a
// colour monitor instead of becoming blocks of four dots.
static void renderDhires(const uint8_t *aux, const uint8_t *src) {
  uint32_t dots[18] = {0};  // 560 dots, dot d in bit d % 32 of word d / 32
  for (int col = 0; col < 40; col++) {
    uint32_t pair = (uint32_t)(aux[col] & 0x7F) |
                    ((uint32_t)(src[col] & 0x7F) << 7);
    int d = col * 14;
    dots[d >> 5] |= pair << (d & 31);
    if ((d & 31) > 32 - 14) dots[(d >> 5) + 1] |= pair >> (32 - (d & 31));
  }
#define DOT(d) \
  ((d) >= 0 && (d) < 560 ? (dots[(d) >> 5] >> ((d) & 31)) & 1u : 0u)
  uint8_t *p = pixels + ST_LEFT;
  for (int k = 0; k < 280; k++) {
    int d = 2 * k;
    if (!(DOT(d) | DOT(d + 1))) {
      p[k] = BLACK;
      continue;
    }
    unsigned c = 0;
    for (int e = d - 1; e <= d + 2; e++) c |= DOT(e) << ((e + 1) & 3);
    p[k] = (uint8_t)c;
  }
#undef DOT
}

// A medium-resolution line, written dot by dot: per 16 dots, planes 0 and
// 1, the leftmost dot in bit 15. 640 dots: 40 black, the Apple's 560, 40
// black.
typedef struct {
  volatile uint16_t *out;
  uint32_t plane0, plane1;
  int count;
} MidLine;

static inline void midDot(MidLine *m, unsigned grey) {
  m->plane0 = (m->plane0 << 1) | (grey & 1u);
  m->plane1 = (m->plane1 << 1) | (grey >> 1);
  if (++m->count == 16) {
    m->out[0] = (uint16_t)m->plane0;
    m->out[1] = (uint16_t)m->plane1;
    m->out += 2;
    m->count = 0;
  }
}

static void midBlack(MidLine *m, int dots) {
  while (dots-- > 0) midDot(m, 0);
}

// 80 columns: the even ones from auxiliary memory, the odd ones from main.
static void midText80(volatile uint16_t *out, const uint8_t *aux,
                      const uint8_t *src, int dotRow, bool flashOn,
                      bool altChar) {
  MidLine m = {out, 0, 0, 0};
  midBlack(&m, 40);
  for (int col = 0; col < 80; col++) {
    uint8_t code = (col & 1) ? src[col >> 1] : aux[col >> 1];
    uint8_t bits = glyphIie(code, dotRow, flashOn, altChar);
    for (int i = 0; i < 7; i++) midDot(&m, ((bits >> i) & 1) ? 3 : 0);
  }
  midBlack(&m, 40);
}

// The low-resolution line in pixels as a medium one: each pixel twice, in
// the grey of its colour.
static void midFromPixels(volatile uint16_t *out) {
  MidLine m = {out, 0, 0, 0};
  for (int x = 0; x < 320; x++) {
    unsigned g = greyOf[pixels[x]];
    midDot(&m, g);
    midDot(&m, g);
  }
}

// The palette for the resolution: four greys for a frame all in medium,
// otherwise the 16 colours.
static void publishRez(uint16_t rez) {
  volatile uint16_t *pal = A2WINDOW_WORDS(A2WINDOW_PALETTE_OFFSET);
  for (unsigned i = 0; i < 16; i++) {
    if (rez == A2SCREEN_REZ_MEDIUM) {
      pal[i] = i < 4 ? greyPalette[i] : 0;
    } else {
      pal[stEntry(i)] = palette[i];
    }
  }
  A2WINDOW_WORDS(A2WINDOW_REZ_OFFSET)[0] = rez;
  publishedRez = rez;
}

// The line in pixels into ST low-resolution words: per 16 pixels, planes 0
// to 3, the leftmost pixel in bit 15. Each colour's plane bits sit one per
// byte of a word, so eight pixels shift into four planes at once.
static void packLine(volatile uint16_t *out) {
  const uint8_t *px = pixels;
  for (int g = 0; g < 20; g++) {
    uint32_t left = 0, right = 0;
    for (int i = 0; i < 8; i++) left = (left << 1) | planeBits[*px++];
    for (int i = 0; i < 8; i++) right = (right << 1) | planeBits[*px++];
    for (int plane = 0; plane < 4; plane++) {
      out[plane] = (uint16_t)((((left >> (8 * plane)) & 0xFF) << 8) |
                              ((right >> (8 * plane)) & 0xFF));
    }
    out += 4;
  }
}

void a2screen_init(void) {
  for (unsigned c = 0; c < 16; c++) {
    unsigned e = stEntry(c);
    planeBits[c] = (e & 1u) | ((e & 2u) << 7) | ((e & 4u) << 14) |
                   ((e & 8u) << 21);
  }
  memset(pixels, BLACK, sizeof(pixels));
  volatile uint16_t *screen = A2WINDOW_WORDS(A2WINDOW_SCREEN_OFFSET);
  for (unsigned i = 0; i < A2WINDOW_SCREEN_SIZE / 2; i++) screen[i] = 0;
  publishRez(0);
  // Every line counts as changed in frame 1, newer than anything an ST
  // buffer can have copied (it starts by copying everything anyway).
  renderingFrame = 1;
  A2WINDOW_WORDS(A2WINDOW_FRAME_OFFSET)[0] = 0;
  volatile uint16_t *stamps = A2WINDOW_WORDS(A2WINDOW_STAMPS_OFFSET);
  for (unsigned line = 0; line < A2WINDOW_LINES; line++) {
    stamps[line] = renderingFrame;
  }
  convertAll = true;
}

void a2screen_setCharRom(const uint8_t *rom, bool iie) {
  charRom = rom;
  charRomIie = iie;
  convertAll = true;
}

int a2screen_update(uint32_t appleFrame) {
  const uint8_t *ram = a2machine_ram();
  const uint8_t *auxRam = a2machine_auxRam();
  uint8_t video = a2machine_videoMode();
  bool page2 = (video & A2MACHINE_VIDEO_PAGE2) != 0;
  bool altChar = (video & A2MACHINE_VIDEO_ALTCHAR) != 0;
  bool col80 = (video & A2MACHINE_VIDEO_80COL) != 0;
  // Double hi-res needs 80COL and HIRES too.
  bool dhires = col80 && (video & A2MACHINE_VIDEO_DHIRES) &&
                (video & A2MACHINE_VIDEO_HIRES);
  // Medium resolution for 80 columns of text: the whole frame, or with a
  // picture above them only their four rows.
  bool allText = (video & A2MACHINE_VIDEO_TEXT) != 0;
  bool split = col80 && !allText && (video & A2MACHINE_VIDEO_MIXED);
  uint16_t rez = (col80 && allText) ? A2SCREEN_REZ_MEDIUM
                 : split ? (uint16_t)(MIXED_TEXT_LINE << 8)
                         : 0;
  if (rez != publishedRez) convertAll = true;
  // The ][+ flashes at about 2 Hz.
  bool flashOn = ((appleFrame >> 4) & 1) != 0;
  volatile uint16_t *stamps = A2WINDOW_WORDS(A2WINDOW_STAMPS_OFFSET);
  int converted = 0;
  for (int y = 0; y < A2WINDOW_LINES; y++) {
    int kind;
    if ((video & A2MACHINE_VIDEO_TEXT) ||
        ((video & A2MACHINE_VIDEO_MIXED) && y >= MIXED_TEXT_LINE)) {
      kind = KIND_TEXT;
    } else {
      kind = (video & A2MACHINE_VIDEO_HIRES) ? KIND_HIRES : KIND_LORES;
    }
    if (kind == KIND_TEXT && col80) kind = KIND_TEXT80;
    if (kind == KIND_HIRES && dhires) kind = KIND_DHIRES;
    // A copy, so the hash and the picture come from the same bytes while
    // core 1 writes on; 80 columns and double hi-res take the auxiliary
    // bytes as well.
    uint16_t address = (kind == KIND_HIRES || kind == KIND_DHIRES)
                           ? hiresAddress(y, page2)
                           : textAddress(y >> 3, page2);
    uint8_t src[40];
    uint8_t aux[40];
    bool withAux = kind == KIND_TEXT80 || kind == KIND_DHIRES;
    memcpy(src, ram + address, sizeof(src));
    if (withAux) memcpy(aux, auxRam + address, sizeof(aux));
    bool medium = rez == A2SCREEN_REZ_MEDIUM || (split && y >= MIXED_TEXT_LINE);
    uint32_t seed = (uint32_t)kind | ((uint32_t)medium << 8);
    if (messageOn && y < 8) {
      memcpy(src, messageCodes, sizeof(src));
      kind = KIND_TEXT;
      withAux = false;
      seed = KIND_TEXT | 0x20 | ((uint32_t)medium << 8);
    }
    bool textKind = kind == KIND_TEXT || kind == KIND_TEXT80;
    if (textKind && flashOn && !altChar &&
        (hasFlashing(src) || (withAux && hasFlashing(aux)))) {
      seed |= 0x10;
    }
    if (textKind && altChar) seed |= 0x40;
    uint32_t hash = hashLine(src, seed);
    if (withAux) hash = hashLine(aux, hash);
    if (!convertAll && hash == lineHash[y]) continue;
    lineHash[y] = hash;
    volatile uint16_t *out =
        A2WINDOW_WORDS(A2WINDOW_SCREEN_OFFSET + y * A2WINDOW_LINE_BYTES);
    switch (kind) {
      case KIND_TEXT80:
        midText80(out, aux, src, y & 7, flashOn, altChar);
        break;
      case KIND_DHIRES:
        renderDhires(aux, src);
        break;
      case KIND_TEXT:
        renderText(src, y & 7, flashOn, altChar);
        break;
      case KIND_LORES:
        renderLores(src, (y & 4) != 0);
        break;
      default:
        renderHires(src);
        break;
    }
    if (kind != KIND_TEXT80) {
      if (medium) {
        midFromPixels(out);
      } else {
        packLine(out);
      }
    }
    stamps[y] = renderingFrame;
    converted++;
  }
  convertAll = false;
  if (converted > 0) {
    // The lines and their resolution together (the ST sets the resolution
    // it reads after copying).
    if (rez != publishedRez) publishRez(rez);
    A2WINDOW_WORDS(A2WINDOW_FRAME_OFFSET)[0] = renderingFrame;
    renderingFrame++;
  }
  return converted;
}

// ASCII to the codes of the Apple's text page, 40 of them.
static void textCodes(const char *text, bool inverse, uint8_t codes[40]) {
  size_t len = strlen(text);
  for (size_t col = 0; col < 40; col++) {
    uint8_t ch = col < len ? (uint8_t)text[col] : ' ';
    if (ch >= 0x60) ch = (uint8_t)(ch - 0x20);  // no lower case on a ][+
    if (ch < 0x20 || ch >= 0x60) ch = '?';
    // Normal characters are $A0-$DF, inverse ones $00-$3F.
    codes[col] = inverse ? (uint8_t)(ch & 0x3F) : (uint8_t)(ch | 0x80);
  }
}

void a2screen_setMessage(const char *text) {
  messageOn = text != NULL;
  if (messageOn) textCodes(text, true, messageCodes);
}

void a2screen_showText(const char *const rows[], int count, int invertRow) {
  volatile uint16_t *stamps = A2WINDOW_WORDS(A2WINDOW_STAMPS_OFFSET);
  if (publishedRez != 0) publishRez(0);  // the menu is in low resolution
  for (int y = 0; y < A2WINDOW_LINES; y++) {
    int row = y >> 3;
    const char *text = (row < count && rows[row] != NULL) ? rows[row] : "";
    uint8_t codes[40];
    textCodes(text, row == invertRow, codes);
    renderText(codes, y & 7, false, false);
    packLine(A2WINDOW_WORDS(A2WINDOW_SCREEN_OFFSET + y * A2WINDOW_LINE_BYTES));
    stamps[y] = renderingFrame;
  }
  A2WINDOW_WORDS(A2WINDOW_FRAME_OFFSET)[0] = renderingFrame;
  renderingFrame++;
  textShown = true;
}

void a2screen_showPicture(void) {
  textShown = false;
  convertAll = true;
}

#ifndef A2_HOST_TEST

static uint32_t lastAppleFrame;
static A2ScreenStats stats;

void a2screen_publishBootId(void) {
  uint16_t id = (uint16_t)get_rand_32();
  if (id == 0) id = 1;
  A2WINDOW_WORDS(A2WINDOW_BOOT_ID_OFFSET)[0] = id;
}

void a2screen_poll(void) {
  uint32_t frame = a2host_frames();
  if (textShown || frame == lastAppleFrame) return;
  lastAppleFrame = frame;
  uint32_t start = time_us_32();
  stats.lastLines = (uint32_t)a2screen_update(frame);
  stats.lastUs = time_us_32() - start;
  if (stats.lastUs > stats.worstUs) stats.worstUs = stats.lastUs;
  stats.updates++;
}

void a2screen_getStats(A2ScreenStats *out) { *out = stats; }

#endif
