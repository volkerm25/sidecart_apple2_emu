/**
 * File: a2state.h
 * Description: Saved states of the Apple on the SD card: the whole machine
 * (a2machine_saveState) behind a header with the name of the disk in
 * drive 1, so that loading puts that disk back in.
 * License: GPL v3
 */

#ifndef A2STATE_H
#define A2STATE_H

#include "a2drive.h"

#define A2STATE_FOLDER A2DRIVE_FOLDER "/states"
#define A2STATE_EXTENSION ".a2s"

#ifdef __cplusplus
extern "C" {
#endif

// Core 0. Each returns NULL, or why not as a line for the screen.

// Stop the Apple, write it to path (through a temporary file, so a failed
// save leaves the old state), let it run on.
const char *a2state_save(const char *path);

// Stop the Apple, put the state's disk into drive 1 if another one is in,
// read the state, let it run on. A state that breaks off halfway switches
// the Apple off and on.
const char *a2state_load(const char *path);

#ifdef __cplusplus
}
#endif

#endif  // A2STATE_H
