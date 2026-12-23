/**
 * File: a2input.h
 * Description: Keyboard and joystick from the ST's viewer to the Apple.
 * License: GPL v3
 *
 * The viewer (target/atarist/src/userfw.s) reads keys from TOS, which has
 * already applied the ST's keyboard layout, and sends A2INPUT_CMD when it
 * has keys or the joystick changed, with 16 bytes in four longs:
 *
 *   long 0: bits 16-31 a sequence number, new for each command (a retry of
 *           the same keys carries it again, so they are typed only once);
 *           bits 8-11 the number of keys (0-6); bits 0-7 the joystick
 *           (bit 0 up, 1 down, 2 left, 3 right, as the IKBD sends them;
 *           bit 7 fire)
 *   longs 1-3: up to six keys, a word each from the high word of long 1:
 *           the scancode in the high byte, TOS's ASCII code in the low byte
 *
 * Keys: lower case becomes upper case (the ][+ has none), the cursor keys
 * give the Apple's arrow codes, F9 is RESET; codes the ][+ keyboard cannot
 * produce are dropped. F7, F8 and F10, and every key while the disk menu
 * (a2menu.h) is open, go to the menu instead, as scancodes. The joystick drives
 * paddles 0 (left/right) and 1 (up/down) to 0, 128 or 255, and its fire
 * button is button 0.
 */

#ifndef A2INPUT_H
#define A2INPUT_H

#include <stdbool.h>
#include <stdint.h>

#define A2INPUT_CMD 0x6401  // must match userfw.s
#define A2INPUT_SCAN_F7 0x41
#define A2INPUT_SCAN_F8 0x42
#define A2INPUT_SCAN_F10 0x44

// Register the command with chandler (after chandler_init), and publish the
// quit counter.
void a2input_init(void);

// While on, keys go to the menu's queue, not to the Apple.
void a2input_setMenuMode(bool on);

// The next scancode for the menu, oldest first; false when none waits.
bool a2input_nextMenuKey(uint8_t *scancode);

// Make the viewer return to the desktop (it watches A2WINDOW_QUIT_OFFSET).
void a2input_requestQuit(void);

#endif  // A2INPUT_H
