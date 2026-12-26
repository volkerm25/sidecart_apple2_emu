/**
 * File: a2host.h
 * Description: Runs the Apple ][+ (a2machine) on core 1 of the RP2040 and
 * reports how fast it runs.
 * License: GPL v3
 */

#ifndef A2HOST_H
#define A2HOST_H

#include <stdbool.h>
#include <stdint.h>

#include "a2machine.h"

#ifdef __cplusplus
extern "C" {
#endif

// Speed figures, measured on core 1 over windows of A2HOST_WINDOW_FRAMES
// emulated frames (one second). The core is paced to the Apple's frame
// rate; "busy" is the time it spends emulating, the rest it waits.
#define A2HOST_WINDOW_FRAMES 60

typedef struct {
  bool running;           // core 1 has been started
  uint32_t frames;        // frames emulated since the start
  uint32_t lastWindowUs;  // duration of the last complete window
  uint32_t busyWindowUs;  // time spent emulating in the last window
  uint32_t worstFrameUs;  // longest a single frame took to emulate so far
  A2MachineRegs regs;     // the 6502 now (read while core 1 runs)
  uint8_t video;          // A2MACHINE_VIDEO_*
  uint32_t speakerClicks;
} A2HostStats;

// Bring the ROM from the SD card (a2roms; the //e's first, or with
// preferIIPlus the ][+'s), power the Apple on and start emulating it on core
// 1. Call at boot, or after a2host_stop to start afresh. False, with nothing
// started, when there is no usable ROM (a2roms_status says why).
bool a2host_start(bool preferIIPlus);

// Hold core 1 in reset. Call before anything that writes the flash or
// leaves this app: core 1 executes from flash (XIP), which a flash write
// takes away, and a jump to Booster does not reset core 1.
void a2host_stop(void);

// Core 0: type text on the Apple's keyboard, a key each time the Apple has
// taken the last one. '\n' is RETURN; lower case becomes upper case (the
// ][+ has none). What does not fit in the queue is dropped.
void a2host_type(const char *text);

// Core 0: queue one key as it is (an Apple code, $00-$7F). False when the
// queue is full and the key was dropped.
bool a2host_key(uint8_t ascii);

// Core 0: press the RESET key; core 1 does it before its next frame.
void a2host_reset(void);

// Core 0: switch the Apple off and on before its next frame: memory is
// cleared, and the Autostart ROM boots the disk in slot 6 if there is one.
void a2host_powerCycle(void);

// Core 0: stop the Apple between two frames (for the disk menu), or let it
// go on. A RESET or power cycle asked for meanwhile still happens.
void a2host_setPaused(bool on);

// Core 0: stop the Apple between two frames and wait until it stands
// still, as a saved state needs. False (and it runs on) if it did not stop
// within 100 ms. a2host_setPaused(false) lets it go on.
bool a2host_pause(void);

// Core 0: turbo on or off. In turbo core 1 runs the Apple at up to twice
// its speed, as far as it keeps up; the sound plays a frame's worth per
// 1/60 s, the rest is dropped. Off at the start.
void a2host_setTurbo(bool on);
bool a2host_isTurbo(void);

// Frames the Apple has finished since the start (core 0).
uint32_t a2host_frames(void);

// A copy of the current speed figures.
void a2host_getStats(A2HostStats *stats);

#ifdef __cplusplus
}
#endif

#endif  // A2HOST_H
