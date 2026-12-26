# Apple II Emulator for the SidecarTridge Multi-device

Play Apple II games on your Atari ST. This microfirmware app turns the
[SidecarTridge Multi-device](https://docs.sidecartridge.com/sidecartridge-multidevice/)
into an Apple //e enhanced with 128 KB, or an Apple ][+ with 64 KB, with
a Disk II drive: the cartridge's RP2040
runs the Apple, and the Atari ST shows its picture, plays its speaker on
the YM2149 and lends it keyboard and joystick. Disk images come from the
cartridge's SD card.

The project is young (see [CHANGELOG.md](CHANGELOG.md)) and is in the
store's **Testing** channel. Many games run, but not all; the
[limits](#what-does-not-work-yet) below say why.

## What you need

- A SidecarTridge Multi-device with the Booster firmware and an SD card.
- An Atari ST, STE, Mega ST or Mega STE with a **colour monitor**. The
  Apple's picture uses the ST's low resolution at 60 Hz, the Apple's own
  rate, and its medium resolution for 80 columns. The app uses only what
  a plain ST has, so no STE features are needed.
- A joystick in the ST's joystick port (port 1, not the mouse port).
- The **Apple ROMs**, which are Apple's and not part of this app. Take
  them from your own machine or from an installation of an Apple II
  emulator. For the //e:
  - `apple2e.rom`: the enhanced //e's ROM (342-0304 and 342-0303), 16 KB
    (`$C000`-`$FFFF`), or a 32 KB file whose last 16 KB they are, as some
    emulators keep it (`APPLE2E.ROM`).
  - `apple2e_video.rom` (4 KB): its video ROM with lower case and
    MouseText (342-0265).

  For the ][+:
  - `apple2plus.rom`: Applesoft BASIC and the Autostart Monitor, 12 KB
    (`$D000`-`$FFFF`) or 16 KB (`$C000`-`$FFFF`).
  - `apple2plus_char.rom` (2 KB): the video ROM with the character set
    (341-0036).

  One of the two system ROMs is required. Without the video ROM, text
  stays black and F10 returns to the desktop instead of opening the disk
  menu. For both:
  - `disk2.rom` (256 bytes): the Disk II controller's boot ROM P5
    (341-0027, 16 sectors). Without it, there is no disk drive. A dump
    read straight from the PROM, with its address and data lines in the
    chip's order, works too.

## Installation

The app is in the Testing channel of the
[SidecarTridge Microfirmware Store](https://md-store.sidecartridge.com/?channel=test#atari-st).
To install it from the Booster:

1. Open the Booster's web page and go to **Apps**. Switch to the
   **Testing** channel, find **Apple II Emulator** and click
   **Download**.
2. Copy the ROM files to the folder `/apple2/roms` of the SD card. These
   names work too: `apple2ee.rom` or `apple2e_enhanced.rom` for the //e's
   ROM, `342-0265-a.bin`, `342-0265-a.rom` or `apple2e.chr` for its video
   ROM, `apple2p.rom` or `apple2_plus.rom` for the ][+'s ROM,
   `apple2plus.chr` for its character set, `341-0027.rom`,
   `disk2_p5.rom`, `disk2.bin` or `341-0027.bin` for the P5 ROM. The app
   creates `/apple2` and `/apple2/roms` at its first start if they are
   missing, so you can also launch it once and then copy the ROMs.
3. Launch **Apple II Emulator** from the Booster.

### Installing by hand

1. Download the release from
   [GitHub](https://github.com/volkerm25/sidecart_apple2_emu/releases):
   `51f75f15-7875-4073-bcd2-e6f0dd78c1c9-<version>.uf2`
   and `51f75f15-7875-4073-bcd2-e6f0dd78c1c9.json`.
2. Copy both to the `/apps` folder of the SD card. Name the `.uf2` file
   without the version: `51f75f15-7875-4073-bcd2-e6f0dd78c1c9.uf2`.
3. Create the folder `/apple2/roms` and copy the ROM files into it, as in
   step 2 above.
4. Put the SD card back, open the Booster (its web page or its menu on the
   ST) and launch **Apple II Emulator**.

At its first start the app copies the ROMs to the cartridge's flash. After
that the Apple runs even without them on the card.

## The SD card

```
/apps/                         the app (see Installation)
/apple2/                       disk images
/apple2/Some Game.dsk
/apple2/roms/apple2e.rom       the Apple ROMs
/apple2/roms/apple2e_video.rom
/apple2/roms/apple2plus.rom
/apple2/roms/apple2plus_char.rom
/apple2/roms/disk2.rom
/apple2/states/                saved games (F7), made by the app
```

**Disks:** 5.25" images of 140 KB, `.dsk` and `.do` in DOS 3.3's sector
order and `.po` in ProDOS's, and `.nib` images (232,960 bytes), which
hold the tracks as the drive reads them and so also carry many copy
protected disks, and `.woz` images (WOZ 1 and 2), the bit streams of
original disks, which carry most of the rest. They are read only: a program that writes to its disk
gets the answer of a write-protected disk.

## Using it

### The setup menu

When the ST boots with the cartridge, it shows the app's setup menu:

| Key | |
|---|---|
| **F** | Start the Apple on the ST |
| **A** | Apple status (speed, the drive, the 6502, the Apple's text screen) |
| **S** | Settings |
| **C** | Switch between the //e and the ][+ |
| **E** | Leave to the GEM desktop |
| **X** | Back to the Booster |

The Apple is a //e when its ROM is on the card, else a ][+; **C** switches
to the other one (when its ROMs are there too) and keeps the choice. The
line `Apple ROM` says which Apple runs ("//e" or "][+") or what is
missing ("no char ROM", "no P5 ROM"). A short press on the cartridge's
SELECT button restarts the app, for instance after you have copied files
to the card.

### Playing

Press **F**: the Apple starts on the ST with Applesoft's `]` prompt.
Press **F10** for the disk menu, which lists the disk images in `/apple2`
by name. Its third line shows how fast the Apple runs and where the
drive's head is.

| Key | |
|---|---|
| Cursor up / down | Choose |
| Cursor left / right | Page |
| **Return** | Insert the disk and switch the Apple off and on, so that it boots the disk |
| **Space** | Insert the disk without that (the next disk of a game) |
| **E** | Empty the drive |
| **R** | Press the Apple's RESET key |
| **T** | Turbo on or off: the Apple runs at up to twice its speed |
| **Q** | Leave the Apple and return to the desktop |
| **F10** or **Esc** | Close the menu |

The Apple pauses, and is silent, while the menu is open. The disk
controller appears in slot 6 with the first disk you insert, so the
Apple starts at the BASIC prompt instead of waiting for an empty drive,
as a real one would.

The turbo shortens loading, and the waits in text adventures that load
from the disk all the time. The Apple runs as fast as the RP keeps up, up
to twice its speed; how much faster depends on the game (the menu's load
figure: at 70 % about 1.4 times). Games and the key repeat run faster too,
and the sound is choppy. The title line shows TURBO while it is on; it
stays on until you press **T** again or restart the app.

### Saving and loading a game

**F7** saves the state of the running game: the whole Apple, memory,
processor and drive, as it is at that moment. **F8** puts it back, and
the game goes on from there, for instance before a difficult part. Each
game has one saved state, a file in `/apple2/states` named after the
game's disk image; the next F7 replaces it. It survives switching off.

The game is the disk you booted with **Return** in the disk menu; a disk
inserted with **Space** counts as its next one. F8 puts back the disk that
was in the drive when the state was saved. To go on with a game after
switching on, boot its disk with **Return** and press F8. A line at the
top of the picture says what happened.

### Keyboard

Keys come through TOS, so the ST's keyboard layout, Shift, Control, Caps
Lock and key repeat apply. The //e types lower case and Delete; the ][+
has no lower case: there letters arrive as capitals.

| ST | Apple |
|---|---|
| Cursor left, Backspace | ← (Control-H) |
| Cursor right | → (Control-U) |
| Cursor up, down | Control-K, Control-J (the //e's arrow codes) |
| Esc | ESC |
| Control + letter | Control + letter |
| F7, F8 | save and load the game's state |
| F9 | RESET |
| F10 | the disk menu |

Keys the Apple's keyboard cannot type (umlauts; on the ][+ also Delete
and the characters after `_` in ASCII, such as `{`, `|` and `~`) are
ignored. The //e's Open Apple and Solid Apple keys are the joystick's
buttons 0 and 1; there are no ST keys for them yet.

### Joystick

The ST's joystick is the Apple's joystick: left and right are paddle 0,
up and down paddle 1, each at one end or in the middle (0, 128 or 255).
Fire is button 0; a mouse click also counts as fire.

Some games calibrate the joystick at their start: they ask you to push it
in a direction and press fire. Hold the direction until after you have
released the button, as these games read the position only then.

### The //e's picture

80 columns of text turn the ST to its medium resolution (640 x 200). In
the mixed mode, a picture above four rows of 80-column text, only those
rows are medium: the ST changes its resolution in the middle of the frame,
and the picture above keeps its colours. Double hi-res stays in low
resolution, in 16 colours at 280 pixels across.

### Sound

The Apple's speaker becomes samples: the RP2040 measures, 128 times per
frame, how long the speaker was on, and the ST plays these 7,680 values a
second as the volume of one of the YM2149's channels. Beeps, music and
most effects sound as they should; very high tones are muffled.

## What does not work yet

- **The //e** is the enhanced one, with a 65C02. An original //e's ROM
  may run on it but is untested. No //c, no IIgs.
- **Writing to disks.** Disks are read only, so games cannot store high
  scores or saved games on them; F7 and F8 save and load any game instead.
  There is no second drive.
- **The joystick** is digital: a game that needs positions between the
  ends and the middle, as an analogue Apple joystick gives, cannot be
  steered precisely.
- **The picture.** Hi-res colours follow the usual rule (a dot next to a
  lit one is white, a lone dot violet, green, blue or orange by its
  column), without the finer colour fringes of a real NTSC monitor.
  Double lo-res shows as lo-res.
- No Mockingboard, no other cards in the slots, no cassette.

## When something goes wrong

- **"Apple ROM: …"** in the setup menu says what is missing: check the
  folder `/apple2/roms` and the file sizes (//e: 16 or 32 KB and 4 KB;
  ][+: 12 or 16 KB and 2 KB; P5: 256 bytes), then press SELECT.
- **A disk boots to the BASIC prompt or hangs:** check that the setup
  menu does not say "no P5 ROM". Then go back to the setup menu and press
  **A**: it shows the drive's track, the 6502's registers and the Apple's
  text screen; attach that and the image's name to a bug report.

## For developers

The app is built on the
[SidecarTridge microfirmware template](https://docs.sidecartridge.com/sidecartridge-multidevice/programming/).
`make release` builds the release (`dist/`), `make deploy` a release build
with the development UUID for a Booster in development mode.
`tools/host/build.sh` builds the same emulator for a Linux PC
(`tools/host/build/a2test`): without arguments it runs a self-test that
needs no Apple ROMs (`cputest6502` and `cputest65c02` run Klaus Dormann's
CPU tests, which are not included); with a ROM, typed text, the character ROM, the P5 ROM
and a disk image it runs the Apple without the hardware and writes the
picture as the ST would show it.
[AGENTS.md](AGENTS.md) describes the build host,
[programming.md](programming.md) the memory shared between the ST and the
cartridge, and [docs/ARCHITEKTUR.md](docs/ARCHITEKTUR.md) (German) the
emulator's design and what was measured on the hardware.

## Credits and licence

The 6502 is `mos6502cpu.h` from
[Reload](https://github.com/vsladkov/reload-emulator) (vsladkov), which
derives from Andre Weissflog's [chips](https://github.com/floooh/chips)
(zlib licence). It is included unchanged as a submodule; the //e's 65C02
is generated from it at build time (`tools/gen_65c02.py`). The Apple
around them (memory, Language Card, the //e's auxiliary memory, video,
keyboard, game port, speaker, Disk II) is the app's own. The firmware framework is SidecarTridge's microfirmware
template.

The source code is licensed under the GNU General Public License v3.0;
see [LICENSE](LICENSE). Apple's ROMs are not included.
