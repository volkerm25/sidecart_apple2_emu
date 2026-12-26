/**
 * File: a2host.c
 * Description: Runs the Apple ][+ on core 1 (see a2host.h): paces the core
 * to the Apple's frame rate, measures how long frames take, and types what
 * core 0 queues.
 * License: GPL v3
 */

#include "a2host.h"

#include "a2disk.h"
#include "a2roms.h"
#include "a2screen.h"
#include "a2sound.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

// Written by core 1 only, read by core 0.
static volatile bool hostRunning = false;
static volatile uint32_t frameCount = 0;
static volatile uint32_t lastWindowUs = 0;
static volatile uint32_t busyWindowUs = 0;
static volatile uint32_t worstFrameUs = 0;

// Keys to type: core 0 writes at typeHead, core 1 reads at typeTail.
#define TYPE_QUEUE_SIZE 64  // a power of two
static char typeQueue[TYPE_QUEUE_SIZE];
static volatile uint32_t typeHead = 0;
static volatile uint32_t typeTail = 0;

// Set by core 0, cleared by core 1 once it pressed RESET or switched the
// Apple off and on.
static volatile bool resetRequested = false;
static volatile bool powerCycleRequested = false;
static volatile bool paused = false;
// Core 1: true while it stands still for paused. It clears this before it
// reads paused, so a true here means paused was seen after the last frame.
static volatile bool pausedNow = false;
static volatile bool turbo = false;

static const uint8_t *systemRom;

static void typeNextKey(void) {
  uint32_t tail = typeTail;
  if (tail == typeHead || a2machine_keyPending()) return;
  __dmb();  // the key was written before typeHead moved
  a2machine_key((uint8_t)typeQueue[tail % TYPE_QUEUE_SIZE]);
  typeTail = tail + 1;
}

// Measure the frame just emulated, then wait until its time is up (in
// turbo half of it). A core that falls more than a frame behind starts
// afresh instead of racing to catch up.
static void endFrame(uint32_t frameStartUs, uint32_t *nextFrameUs,
                     uint32_t *windowStartUs, uint32_t *busyUs) {
  uint32_t now = time_us_32();
  uint32_t busy = now - frameStartUs;
  *busyUs += busy;
  uint32_t frames = frameCount + 1;
  frameCount = frames;
  // The first window includes the start of the firmware; skip it.
  if (frames > A2HOST_WINDOW_FRAMES && busy > worstFrameUs) {
    worstFrameUs = busy;
  }
  if ((frames % A2HOST_WINDOW_FRAMES) == 0) {
    lastWindowUs = now - *windowStartUs;
    *windowStartUs = now;
    busyWindowUs = *busyUs;
    *busyUs = 0;
  }
  // The viewer's sample rate sets the pace (a2sound.h).
  *nextFrameUs += turbo ? A2SOUND_FRAME_US / 2 : A2SOUND_FRAME_US;
  if ((int32_t)(*nextFrameUs - now) < -(int32_t)A2SOUND_FRAME_US) {
    *nextFrameUs = now;
  }
  while ((int32_t)(*nextFrameUs - time_us_32()) > 0) {
    tight_loop_contents();
  }
}

static void core1Main(void) {
  uint32_t windowStartUs = time_us_32();
  uint32_t nextFrameUs = windowStartUs;
  uint32_t busyUs = 0;
  uint32_t nextSoundUs = windowStartUs;
  hostRunning = true;
  while (true) {
    if (powerCycleRequested) {
      a2machine_init(a2roms_model(), systemRom);
      a2disk_init(a2roms_diskRom());
      powerCycleRequested = false;
    }
    if (resetRequested) {
      a2machine_reset();
      resetRequested = false;
    }
    pausedNow = false;
    if (paused) {
      pausedNow = true;
      // The Apple stands still (the viewer holds the last sample, which is
      // silence); the measurement starts afresh after.
      nextFrameUs = windowStartUs = time_us_32();
      busyUs = 0;
      continue;
    }
    typeNextKey();
    uint32_t frameStartUs = time_us_32();
    a2machine_frame();
    // The viewer plays a block per 1/60 s: in turbo only the frames whose
    // time has come send theirs, the others' sound is dropped.
    if (!turbo) {
      a2sound_frame();
      nextSoundUs = frameStartUs + A2SOUND_FRAME_US;
    } else if ((int32_t)(frameStartUs - nextSoundUs) >= 0) {
      a2sound_frame();
      nextSoundUs += A2SOUND_FRAME_US;
      if ((int32_t)(frameStartUs - nextSoundUs) >= 0) {
        nextSoundUs = frameStartUs + A2SOUND_FRAME_US;
      }
    }
    endFrame(frameStartUs, &nextFrameUs, &windowStartUs, &busyUs);
  }
}

bool a2host_start(bool preferIIPlus) {
  const uint8_t *rom = a2roms_load(preferIIPlus);
  if (rom == NULL) return false;
  resetRequested = false;
  powerCycleRequested = false;
  paused = false;
  systemRom = rom;
  a2machine_init(a2roms_model(), rom);
  a2disk_init(a2roms_diskRom());
  a2sound_init();
  a2screen_setCharRom(a2roms_charRom(), a2roms_model() == A2MACHINE_IIE);
  multicore_launch_core1(core1Main);
  return true;
}

void a2host_stop(void) {
  multicore_reset_core1();
  hostRunning = false;
}

void a2host_type(const char *text) {
  for (; *text != '\0'; text++) {
    char ch = *text;
    if (ch == '\n') ch = '\r';
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (!a2host_key((uint8_t)ch)) break;
  }
}

bool a2host_key(uint8_t ascii) {
  uint32_t head = typeHead;
  if (head - typeTail >= TYPE_QUEUE_SIZE) return false;
  typeQueue[head % TYPE_QUEUE_SIZE] = (char)ascii;
  __dmb();  // the key is written before typeHead moves
  typeHead = head + 1;
  return true;
}

void a2host_reset(void) { resetRequested = true; }

void a2host_powerCycle(void) { powerCycleRequested = true; }

void a2host_setPaused(bool on) { paused = on; }

bool a2host_pause(void) {
  paused = true;
  absolute_time_t until = make_timeout_time_ms(100);
  while (!pausedNow) {
    if (absolute_time_diff_us(get_absolute_time(), until) <= 0) {
      paused = false;
      return false;
    }
  }
  return true;
}

void a2host_setTurbo(bool on) { turbo = on; }

bool a2host_isTurbo(void) { return turbo; }

uint32_t a2host_frames(void) { return frameCount; }

void a2host_getStats(A2HostStats *stats) {
  stats->running = hostRunning;
  stats->frames = frameCount;
  stats->lastWindowUs = lastWindowUs;
  stats->busyWindowUs = busyWindowUs;
  stats->worstFrameUs = worstFrameUs;
  a2machine_getRegs(&stats->regs);
  stats->video = a2machine_videoMode();
  stats->speakerClicks = a2machine_speakerClicks();
}
