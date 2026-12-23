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
 * produce are dropped. The joystick drives paddles 0 (left/right) and 1
 * (up/down) to 0, 128 or 255, and its fire button is button 0.
 */

#ifndef A2INPUT_H
#define A2INPUT_H

#define A2INPUT_CMD 0x6401  // must match userfw.s

// Register the command with chandler (after chandler_init).
void a2input_init(void);

#endif  // A2INPUT_H
