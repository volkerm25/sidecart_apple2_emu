/**
 * File: cputest.c
 * Description: Runs a 6502 test program on Reload's 6502 or on the 65C02
 * that tools/gen_65c02.py generates from it.
 * License: GPL v3
 *
 * Made for Klaus Dormann's functional tests (6502_functional_test.bin,
 * 65C02_extended_opcodes_test.bin; not part of this repository): a 64 KB
 * image started at $0400 that stops in a jump or branch to itself, at its
 * success address when every test passed and at the failing test otherwise.
 *
 * cputest <image.bin> <success address in hex> [start address in hex]
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHIPS_IMPL
#define CHIPS_ASSERT(c) ((void)0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#ifdef CPU65C02
#include "chips/mos65c02cpu.h"
#define CPU(name) mos65c02cpu_##name
#else
#include "chips/mos6502cpu.h"
#define CPU(name) mos6502cpu_##name
#endif
#pragma GCC diagnostic pop

static uint8_t mem[0x10000];

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: %s <image.bin> <success hex> [start hex]\n", argv[0]);
    return 2;
  }
  FILE *f = fopen(argv[1], "rb");
  if (f == NULL || fread(mem, 1, sizeof mem, f) != sizeof mem) {
    fprintf(stderr, "cannot read 64 KB from %s\n", argv[1]);
    return 2;
  }
  fclose(f);
  unsigned success = (unsigned)strtoul(argv[2], NULL, 16);
  unsigned start = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 16) : 0x400;

  // The reset vector leads to the test; restored afterwards is not needed,
  // the tests do not read it.
  mem[0xFFFC] = start & 0xFF;
  mem[0xFFFD] = start >> 8;
  CPU(t) cpu;
  CPU(init)(&cpu, &(CPU(desc_t)){0});

  unsigned long long cycles = 0, instructions = 0;
  unsigned lastPc = 0x10000;
  int repeats = 0;
  for (;;) {
    CPU(tick)(&cpu);
    cycles++;
    if (cpu.rw) {
      cpu.data = mem[cpu.addr];
    } else {
      mem[cpu.addr] = cpu.data;
    }
    if (cpu.sync) {
      // cpu.addr is the address of the next opcode.
      instructions++;
      if (cpu.addr == lastPc) {
        if (++repeats > 3) {
          break;
        }
      } else {
        repeats = 0;
      }
      lastPc = cpu.addr;
    }
    if (cycles > 500000000ULL) {
      printf("no trap after %llu cycles, PC %04X\n", cycles, cpu.addr);
      return 1;
    }
  }
  printf("trap at $%04X after %llu instructions, %llu cycles: %s\n", lastPc,
         instructions, cycles, lastPc == success ? "PASS" : "FAIL");
  return lastPc == success ? 0 : 1;
}
