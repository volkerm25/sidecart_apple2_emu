/**
 * File: a2disk.h
 * Description: A Disk II controller in slot 6 with one 5.25" drive, read
 * only. Plain C without the Pico SDK, so tools/host builds it for the PC
 * too.
 * License: GPL v3
 *
 * The controller follows Apple's description of the card: $C0E0-$C0E7 turn
 * the four stepper phases off and on, $C0E8/$C0E9 the motor, $C0EA/$C0EB
 * select drive 1 or 2, $C0EC-$C0EF are the Q6 and Q7 switches. With both
 * low, an even address reads the data latch; with Q6 high and Q7 low it
 * reads the write protect sense (always protected here).
 *
 * A track comes in one of two forms. As nibbles (.dsk, .do, .po, .nib) it
 * turns under the head at a nibble per 32 cycles, so a program that reads
 * the latch faster sees each nibble once with bit 7 set, then bit 7 clear
 * until the next. As a bit stream (.woz) it turns at a bit per 4 us, and
 * the latch works as the card's sequencer does: bits shift in from the
 * right until bit 7 is set, the byte stays until the next 1 bit has passed,
 * and four 0 bits in a row read as noise, as from the drive's
 * amplifier. The bits are shifted in when the program reads, for the time
 * since its last read, so a drive nobody reads costs nothing. An empty
 * drive (drive 2 is always empty) reads only noise, so a program that looks
 * for a disk there gets an I/O error instead of waiting forever.
 *
 * The slot ROM at $C600-$C6FF is Apple's P5 boot ROM (341-0027), which
 * comes from the SD card like the other ROMs; without it slot 6 is empty.
 * The card goes into the slot with the first disk: an Apple with the card
 * and no disk would try to boot it at power on and wait for it forever,
 * where the emulator, which starts with the drive empty, should give the
 * BASIC prompt.
 *
 * Only the track under the head is in memory, as nibbles. The head
 * moves in half tracks; core 1 (the machine) says which half track it is
 * on, core 0 brings the data the image has there and hands it over with
 * a2disk_setTrack. Until then the drive reads nothing.
 */

#ifndef A2DISK_H
#define A2DISK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define A2DISK_TRACKS 35
#define A2DISK_HALF_TRACKS (A2DISK_TRACKS * 2)
#define A2DISK_SECTORS 16
#define A2DISK_SECTOR_BYTES 256
#define A2DISK_IMAGE_BYTES (A2DISK_TRACKS * A2DISK_SECTORS * A2DISK_SECTOR_BYTES)
#define A2DISK_SLOT_ROM_BYTES 256

// Nibbles in a track as a2disk_nibblizeSector lays them out.
#define A2DISK_TRACK_NIBBLES 6656

// Power on: no disk, the head on track 0, the motor off. p5 is the slot
// ROM (A2DISK_SLOT_ROM_BYTES, must stay valid) or NULL for an empty slot.
void a2disk_init(const uint8_t *p5);

// True if there is a P5 ROM, so that a disk can go in.
bool a2disk_available(void);

// For the machine (core 1). True if slot 6 holds the card.
bool a2disk_present(void);
// A read of $C600-$C6FF.
uint8_t a2disk_slotRom(uint8_t offset);
// An access to $C0E0-$C0EF (n = 0-15) at the given cycle; returns what is
// on the data bus afterwards (bus if the card does not drive it).
uint8_t a2disk_io(uint8_t n, bool read, uint8_t bus, uint32_t cycle);

// For core 0, safe while core 1 runs.
// A disk is in drive 1 (or not); taking it out also drops the track. The
// first disk puts the card into the slot, where it then stays.
void a2disk_insert(bool inserted);
// The half track (0 .. A2DISK_HALF_TRACKS - 1) the head of drive 1 is on
// while a disk is in, else -1. Track t is half track 2t.
int a2disk_wantedHalfTrack(void);
// The same as a whole track (the one below a half track), or -1, to show.
int a2disk_wantedTrack(void);
// The half track loaded (-1: none), and its data: bits 0 for a track of
// A2DISK_TRACK_NIBBLES nibbles, else a stream of that many bits, the
// first in bit 7 of data[0]. Call with -1 before changing the buffer, then
// with the half track once it is complete.
int a2disk_loadedHalfTrack(void);
void a2disk_setTrack(int halfTrack, const uint8_t *data, uint32_t bits);
// The motor of drive 1 is on, for a status line.
bool a2disk_motorOn(void);

// Saved states: io reads or writes size bytes at data, false on failure.
typedef bool (*A2StateIo)(void *data, unsigned size);

// Core 1 stopped between frames: write the controller and the head
// (a2disk_state with a writer), or read them back (with a reader), then
// call a2disk_stateLoaded. The disk itself is a2drive's: put it in first.
bool a2disk_state(A2StateIo io);
void a2disk_stateLoaded(void);

// Lay out physical sector `sector` (0-15) of `track` in the track's
// nibbles `out` (A2DISK_TRACK_NIBBLES): the sync gap before it, its
// address field (volume 254) and its data field, 6-and-2 encoded from the
// 256 bytes in data. Calling it for the 16 sectors fills the whole track.
void a2disk_nibblizeSector(uint8_t *out, int track, int sector,
                           const uint8_t *data);

// The sector of the image (0-15 within the track) that physical sector
// `sector` holds: DOS 3.3 order (.dsk, .do) or ProDOS order (.po).
int a2disk_imageSector(int sector, bool prodosOrder);

#ifdef __cplusplus
}
#endif

#endif  // A2DISK_H
