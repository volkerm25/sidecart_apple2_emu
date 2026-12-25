/**
 * File: a2machine.h
 * Description: An Apple ][+ with 48 KB of RAM and a 16 KB Language Card,
 * around the 6502 of the Reload emulator (third_party/reload-emulator,
 * src/chips/mos6502cpu.h, never edited), or an Apple //e enhanced with
 * 128 KB around the 65C02 that tools/gen_65c02.py generates from it. Plain
 * C without the Pico SDK, so tools/host builds it for the PC too.
 * License: GPL v3
 *
 * Emulated so far: the keyboard latch ($C000/$C010), the speaker ($C030,
 * counted), the video switches ($C050-$C057), the game port (buttons
 * $C061-$C063, paddles $C064-$C067 with their timer started at $C070) and
 * the Language Card ($C080-$C08F), and a Disk II in slot 6 (a2disk.h). The
 * other slots are empty: their addresses read whatever was last on the bus.
 *
 * The //e adds its memory management: the soft switches $C000-$C00F
 * (80STORE, RAMRD, RAMWRT, INTCXROM, ALTZP, SLOTC3ROM, 80COL, ALTCHARSET),
 * their status at $C011-$C01F, the auxiliary 64 KB with its own Language
 * Card, the internal ROM at $C100-$CFFF, and the double hi-res switch
 * ($C05E/$C05F).
 */

#ifndef A2MACHINE_H
#define A2MACHINE_H

#include <stdbool.h>
#include <stdint.h>

#include "a2disk.h"  // A2StateIo

#ifdef __cplusplus
extern "C" {
#endif

// An NTSC frame: 262 lines of 65 cycles at 1.0205 MHz, 59.92 per second.
#define A2MACHINE_CYCLES_PER_FRAME 17030
#define A2MACHINE_FRAME_US 16688

typedef enum { A2MACHINE_IIPLUS, A2MACHINE_IIE } A2MachineModel;

// The ][+'s ROM at $D000-$FFFF (Applesoft and the Autostart Monitor), and
// the //e's at $C000-$FFFF (its first 256 bytes, behind the I/O, unused).
#define A2MACHINE_ROM_SIZE 0x3000
#define A2MACHINE_IIE_ROM_SIZE 0x4000

// Video switches, as a2machine_videoMode returns them.
#define A2MACHINE_VIDEO_TEXT 0x01
#define A2MACHINE_VIDEO_MIXED 0x02
#define A2MACHINE_VIDEO_PAGE2 0x04
#define A2MACHINE_VIDEO_HIRES 0x08
// The //e's: 80 columns, the alternate character set, double hi-res.
#define A2MACHINE_VIDEO_80COL 0x10
#define A2MACHINE_VIDEO_ALTCHAR 0x20
#define A2MACHINE_VIDEO_DHIRES 0x40

typedef struct {
  uint16_t pc;
  uint8_t a, x, y, s, p;
} A2MachineRegs;

// Power on with the ROM (A2MACHINE_ROM_SIZE bytes for the ][+,
// A2MACHINE_IIE_ROM_SIZE for the //e; it must stay valid).
void a2machine_init(A2MachineModel model, const uint8_t *rom);
A2MachineModel a2machine_model(void);

// The RESET key: the CPU restarts, memory and the Language Card stay; on
// the //e the memory switches go back to main memory and the ROM.
void a2machine_reset(void);

// Emulate one frame (A2MACHINE_CYCLES_PER_FRAME cycles).
void a2machine_frame(void);

// The keyboard: true while the last key has not been taken ($C010), so the
// next one would overwrite it. a2machine_key latches an ASCII code.
bool a2machine_keyPending(void);
void a2machine_key(uint8_t ascii);

// The game port, safe to call from the other core: paddle n (0-3) at 0-255
// (255 when none is plugged in, the power-on value), and the buttons, bit n
// for button n (0-2) down.
void a2machine_setPaddle(int n, uint8_t value);
void a2machine_setButtons(uint8_t down);

void a2machine_getRegs(A2MachineRegs *regs);
// The switches as the picture needs them: PAGE2 only when it shows page 2
// (with 80STORE on it picks the memory instead).
uint8_t a2machine_videoMode(void);

// The 48 KB of RAM at $0000-$BFFF, main and the //e's auxiliary, for the
// picture (read while core 1 runs).
const uint8_t *a2machine_ram(void);
const uint8_t *a2machine_auxRam(void);

// Speaker clicks ($C030 accesses) since power on.
uint32_t a2machine_speakerClicks(void);

// The speaker in the last frame emulated, as samples: the frame in
// A2MACHINE_SPEAKER_SLOTS slots of A2MACHINE_SPEAKER_SLOT_CYCLES (the last
// one takes the rest), and per slot the cycles the speaker was high. Core
// 1, between frames.
#define A2MACHINE_SPEAKER_SLOTS 128
#define A2MACHINE_SPEAKER_SLOT_CYCLES 133
const uint16_t *a2machine_speakerSlots(void);

// Saved states, core 1 stopped between frames: the CPU, RAM, Language
// Card, switches and the Disk II (a2disk_state), written or read through
// io, and on the //e its auxiliary memory and switches after them;
// a2machine_stateSize is how many bytes that is. A state is an image of
// this build's structures: a file of another size is from another version
// or the other model.
// After a failed load the Apple must be switched off and on.
bool a2machine_saveState(A2StateIo io);
bool a2machine_loadState(A2StateIo io);
unsigned a2machine_stateSize(void);

// Row (0-23) of the text page on display as ASCII, inverse and flashing
// characters as normal ones: 40 characters and a terminating zero.
void a2machine_getTextRow(int row, char text[41]);

#ifdef __cplusplus
}
#endif

#endif  // A2MACHINE_H
