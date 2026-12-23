/**
 * File: a2menu.h
 * Description: The disk menu over the Apple's picture on the ST: F10 opens
 * it, the Apple pauses, and a disk image from the SD card folder
 * A2DRIVE_FOLDER goes into drive 1.
 * License: GPL v3
 *
 * Keys: cursor up/down choose, left/right turn pages, RETURN puts the disk
 * in and switches the Apple off and on, so that it boots the disk, SPACE
 * puts it in without that (the next disk of a program), E empties the
 * drive, R presses RESET, Q returns the ST to the desktop, F10 or Esc
 * closes the menu.
 */

#ifndef A2MENU_H
#define A2MENU_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Core 0: handle the keys queued for the menu (F10 opens it). Call from the
// main loop.
void a2menu_poll(void);

// Whether the menu is open.
bool a2menu_isOpen(void);

#ifdef __cplusplus
}
#endif

#endif  // A2MENU_H
