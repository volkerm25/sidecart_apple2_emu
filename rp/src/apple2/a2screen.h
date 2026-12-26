/**
 * File: a2screen.h
 * Description: Turns the Apple's picture into an ST screen in the
 * cartridge window (layout in a2window.h), from which the ST copies the
 * lines that changed.
 * License: GPL v3
 *
 * Lines: the Apple's 192, each 280 pixels from ST pixel 20 on; the viewer
 * puts them on ST lines 4 to 195. Text (40 x 24, 7 x 8 dots from the
 * character ROM, inverse below $40, flashing at $40-$7F), lo-res (40 x 48
 * blocks, 16 colours) and hi-res (280 x 192; a dot next to a lit one is
 * white, a lone one violet, green, blue or orange by its column and its
 * byte's bit 7, and a gap of one dot between two lone dots takes their
 * colour), and the mixed mode's four text rows at the bottom.
 *
 * The //e: 80 columns (560 dots, the even columns from auxiliary memory)
 * are ST medium resolution, 640 dots. A text frame is all medium, in four
 * greys (the message row over it shows each pixel twice in the grey of its
 * colour). In the mixed mode only the four text rows are medium: the REZ
 * word's high byte names their first line, MIXED_TEXT_LINE, and the viewer
 * changes the Shifter there; the picture above keeps its colours. Double
 * hi-res is low resolution, 280 ST pixels of two dots each in the 16 lo-res
 * colours, each the colour of the four dots around it.
 *
 * Colours: the ST palette is fixed, the Apple's lo-res colour n in entry n
 * (0 black, the ST's border too), except white and violet, which change
 * places: white is entry 3, which medium lines show as their brightest
 * colour. Hi-res uses violet, 6 blue, 9 orange and 12 green, which are the
 * same NTSC hues.
 *
 * Changes: each line's 40 source bytes, its kind and, for text with
 * flashing characters, the flash phase are hashed; only a line whose hash
 * changed is converted and stamped.
 *
 * Protocol: the ST keeps, per screen buffer of its own, the FRAME value it
 * last copied, and copies a line again when (int16_t)(stamp - copied) > 0.
 * A line changed while the ST copies it carries a stamp newer than the
 * FRAME the ST read before copying, so the ST takes it again on its next
 * pass.
 */

#ifndef A2SCREEN_H
#define A2SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The REZ word (a2window.h): 0 low resolution, A2SCREEN_REZ_MEDIUM medium,
// or low from the frame's start and medium from the line in the high byte.
#define A2SCREEN_REZ_MEDIUM 1

// Clear the screen area, publish the palette, mark every line as changed.
// Call before the ST can read the window.
void a2screen_init(void);

// The character ROM for text, the ][+'s (A2ROMS_CHAR_SIZE bytes) or with
// iie the //e's (A2ROMS_IIE_CHAR_SIZE); NULL draws text lines black.
void a2screen_setCharRom(const uint8_t *charRom, bool iie);

// Convert the lines that changed, from the Apple's RAM and video switches
// as they are now; appleFrame (the Apple's frame count) times the flashing.
// Returns the number of lines converted.
int a2screen_update(uint32_t appleFrame);

// Show count rows of text (40 columns, upper case; at most 24 rows) in
// place of the picture, row invertRow (or none: -1) in inverse, with the
// character ROM, which must be there. The picture stays away until
// a2screen_showPicture.
void a2screen_showText(const char *const rows[], int count, int invertRow);
void a2screen_showPicture(void);

// One row of text (as for a2screen_showText) in inverse over the picture's
// first eight lines, or none (NULL). The character ROM must be there.
void a2screen_setMessage(const char *text);

#ifndef A2_HOST_TEST
// Pick a new boot number for the window (see a2window.h). Call before the
// ST can read the window.
void a2screen_publishBootId(void);

// Core 0's main loop: convert once per frame the Apple finished.
void a2screen_poll(void);

typedef struct {
  uint32_t lastUs;      // the last conversion
  uint32_t worstUs;     // the longest so far
  uint32_t lastLines;   // lines it converted
  uint32_t updates;     // conversions so far
} A2ScreenStats;
void a2screen_getStats(A2ScreenStats *stats);
#endif

#ifdef __cplusplus
}
#endif

#endif  // A2SCREEN_H
