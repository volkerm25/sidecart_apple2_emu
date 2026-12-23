/**
 * File: a2sound.h
 * Description: The Apple's speaker on the ST's YM2149, as samples: after
 * every frame a block of 128 volumes goes into a ring in the cartridge
 * window, which the viewer plays through channel A from MFP Timer A at
 * 7680 Hz.
 * License: GPL v3
 *
 * The speaker is one bit that every access to $C030 flips. Each sample is
 * the share of its slot (a 128th of the frame, 133 cycles) the speaker was
 * high, as the YM2149 volume (logarithmic, 0-15) closest to that share of
 * the full level. A tone becomes a square wave of volumes, and the fast
 * flipping programs use for softer sounds and for two voices comes out as
 * the levels in between.
 *
 * Rate: 128 samples per frame at the ST's 7680 Hz make a frame 16667 us,
 * so core 1 paces the Apple to that (A2SOUND_FRAME_US), 0.13 % faster than
 * the real machine's 16688 us; the two clocks then drift by their crystals
 * only.
 *
 * Window (a2window.h): SAMPLE_COUNT, the blocks written, and SAMPLES, the
 * ring of A2WINDOW_SAMPLE_BLOCKS blocks; block n is at (n mod 4) * 128.
 * The block is written before the count moves. The viewer plays two blocks
 * behind and holds the last volume (silence) when no new block is there,
 * as while the Apple is paused.
 *
 * Builds for the RP2040 and, unchanged, for the PC (tools/host).
 */

#ifndef A2SOUND_H
#define A2SOUND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define A2SOUND_FRAME_US 16667

// The YM2149 volume for a slot whose speaker was high `high` cycles.
uint8_t a2sound_volume(uint32_t high);

// Core 1, after each frame: put the frame's samples into the ring.
void a2sound_frame(void);

// Empty ring, count 0 (at the start, before the ST can read the window).
void a2sound_init(void);

#ifdef __cplusplus
}
#endif

#endif  // A2SOUND_H
