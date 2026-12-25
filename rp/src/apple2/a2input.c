/**
 * File: a2input.c
 * Description: Keyboard and joystick from the ST's viewer (see a2input.h).
 * License: GPL v3
 */

#include "a2input.h"

#include "a2host.h"
#include "a2machine.h"
#include "a2window.h"
#include "chandler.h"
#include "tprotocol.h"

#define SCAN_UP 0x48
#define SCAN_LEFT 0x4B
#define SCAN_RIGHT 0x4D
#define SCAN_DOWN 0x50
#define SCAN_F9 0x43

#define JOY_UP 0x01
#define JOY_DOWN 0x02
#define JOY_LEFT 0x04
#define JOY_RIGHT 0x08
#define JOY_FIRE 0x80

#define KEY_DROP (-1)
#define KEY_RESET (-2)

static uint16_t lastSequence;
static bool sequenceSeen = false;
static bool menuMode = false;
static uint16_t quitCount = 0;

// Scancodes for the menu; one slot stays free.
#define MENU_QUEUE_SIZE 16
static uint8_t menuQueue[MENU_QUEUE_SIZE];
static unsigned menuHead, menuTail;

static void queueMenuKey(uint8_t scan) {
  unsigned next = (menuHead + 1u) % MENU_QUEUE_SIZE;
  if (next == menuTail) return;  // full: drop
  menuQueue[menuHead] = scan;
  menuHead = next;
}

// The Apple code for a key from TOS, KEY_DROP or KEY_RESET.
static int translate(uint8_t scan, uint8_t ascii) {
  switch (scan) {
    case SCAN_LEFT:
      return 0x08;
    case SCAN_RIGHT:
      return 0x15;
    case SCAN_UP:
      return 0x0B;
    case SCAN_DOWN:
      return 0x0A;
    case SCAN_F9:
      return KEY_RESET;
    default:
      break;
  }
  // The //e's keyboard gives $00-$7F, lower case and DELETE included.
  if (a2machine_model() == A2MACHINE_IIE) {
    return (ascii == 0 || ascii >= 0x80) ? KEY_DROP : ascii;
  }
  if (ascii >= 'a' && ascii <= 'z') return ascii - 'a' + 'A';
  // The ][+ keyboard gives $00-$5F; nothing else, umlauts and DEL included.
  if (ascii == 0 || ascii >= 0x60) return KEY_DROP;
  return ascii;
}

static uint8_t axis(uint8_t joy, uint8_t low, uint8_t high) {
  if (joy & low) return 0;
  if (joy & high) return 255;
  return 128;
}

// From chandler_loop() in core 0's main loop.
static void commandCb(TransmissionProtocol *protocol, uint16_t *payloadPtr) {
  if (protocol->command_id != A2INPUT_CMD) return;
  if (protocol->payload_size < 4 + 16) return;
  uint32_t head = TPROTO_GET_PAYLOAD_PARAM32(payloadPtr);
  payloadPtr += 2;
  uint8_t joy = (uint8_t)head;
  a2machine_setPaddle(0, axis(joy, JOY_LEFT, JOY_RIGHT));
  a2machine_setPaddle(1, axis(joy, JOY_UP, JOY_DOWN));
  a2machine_setButtons((joy & JOY_FIRE) ? 0x01 : 0x00);

  uint16_t sequence = (uint16_t)(head >> 16);
  if (sequenceSeen && sequence == lastSequence) return;  // a retry
  sequenceSeen = true;
  lastSequence = sequence;
  unsigned count = (head >> 8) & 0x0F;
  if (count > 6) count = 6;
  // From F10 on, the keys are the menu's (it opens when it reads F10).
  bool toMenu = menuMode;
  for (unsigned i = 0; i < count; i += 2) {
    uint32_t pair = TPROTO_GET_PAYLOAD_PARAM32(payloadPtr);
    payloadPtr += 2;
    for (unsigned k = 0; k < 2 && i + k < count; k++) {
      uint16_t key = (uint16_t)(k == 0 ? pair >> 16 : pair);
      uint8_t scan = (uint8_t)(key >> 8);
      if (scan == A2INPUT_SCAN_F10) toMenu = true;
      if (toMenu || scan == A2INPUT_SCAN_F7 || scan == A2INPUT_SCAN_F8) {
        queueMenuKey(scan);
        continue;
      }
      int code = translate(scan, (uint8_t)key);
      if (code == KEY_RESET) {
        a2host_reset();
      } else if (code != KEY_DROP) {
        (void)a2host_key((uint8_t)code);
      }
    }
  }
}

void a2input_init(void) {
  A2WINDOW_WORDS(A2WINDOW_QUIT_OFFSET)[0] = quitCount;
  chandler_addCB(commandCb);
}

void a2input_setMenuMode(bool on) { menuMode = on; }

bool a2input_nextMenuKey(uint8_t *scancode) {
  if (menuTail == menuHead) return false;
  *scancode = menuQueue[menuTail];
  menuTail = (menuTail + 1u) % MENU_QUEUE_SIZE;
  return true;
}

void a2input_requestQuit(void) {
  quitCount++;
  A2WINDOW_WORDS(A2WINDOW_QUIT_OFFSET)[0] = quitCount;
}
