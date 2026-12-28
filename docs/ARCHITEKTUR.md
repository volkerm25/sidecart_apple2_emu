# Apple II auf dem SidecarTridge Multi-device – Ausgangslage und Architektur

Stand 2026-12-23, vor Phase 0; Nachträge bis v1.0.0 (2026-12-28). Fünftes Emulatorprojekt nach `sidecart_c64_emu`,
`sidecart_800xl_emu`, `sidecart_cpc_emu` und dessen RP2350-Port `sidecart_cpc_rp2350`
(Nachbarordner unter `~/prj/`). Deren `docs/ARCHITEKTUR.md` enthalten die Messungen
und Entscheidungen zur ST-Ein-/Ausgabe, die hier weiter gelten. Am nächsten liegt
`sidecart_cpc_emu` (v0.3.2): gleiche Aufteilung, gleicher Viewer, gleiche Menüs.

## 1. Konzept (wie bei C64, 800XL und CPC)

- Der **RP2040** (Pico W, 250 MHz, 1,15 V) emuliert den Apple II auf **core 1**.
  Core 0 bedient das Template: Cartridge-Bus zum ST, Befehle, SD-Karte, Setup-Menü,
  Bildumwandlung.
- Der **Atari ST** (einfacher ST, keine STE-Funktionen; läuft aber auch auf dem STE)
  zeigt nur das Bild, spielt den Ton auf dem YM2149 und liefert Tastatur und Joystick.
- Disketten, Programme und ROMs kommen von der SD-Karte der Cartridge (Ordner z. B.
  `/apple2`, `/apple2/roms`).
- Grundlage ist `md-microfirmware-template` v1.3.0 (Remote `template`). Ein eigenes
  GitHub-Repo (`origin`) legt der Nutzer an. Dev-UUID wie immer `44444444-…`; für die
  App vorgemerkt: `51f75f15-7875-4073-bcd2-e6f0dd78c1c9` (in `desc/app.json` und
  `Makefile` erst zum ersten Release eintragen).
- Wi-Fi bleibt aus (kostet ~6 KB RAM für CYW43 und lwIP, siehe CPC-Projekt
  `CPC_NO_WIFI`). Die LED des Pico W hängt am Wi-Fi-Chip; Blinken bei Diskzugriff
  daher nur, wenn das RAM reicht.

## 2. Der Kern – Kandidaten (Entscheidung in Phase 0)

| Kern | Sprache, Lizenz | Modelle | Pro | Contra |
|---|---|---|---|---|
| **Reload** (github.com/vsladkov/reload-emulator) | C, Header im Stil von floooh/chips; `apple2.h`, `apple2e.h`, `mos6502cpu.h`, `beeper.h` zlib; `disk2_fdc.h`/`disk2_fdd.h`/`apple2_lc.h` ohne Vermerk, Repo ohne LICENSE (klären) | ][+ (48 KB + Language Card), //e (128 KB, 80 Spalten), Disk II Slot 6, ProDOS-HDD Slot 7 | **Läuft schon auf dem RP2040** (Olimex Neo6502/RP2040pc, mit DVI), taktgenau, kompakt (~11.000 Zeilen inkl. 6502), PC-Fassung (sokol) als Referenz und Host-Test | 6502-Kern taktgestuft (Kosten auf dem M0+ messen), Disk-II-Lizenz offen, letzte Änderung 06/2025 |
| **aiie / MCUME picoaiie** (Jorj Bauer, Fassung von J.-M. Harvengt) | C++, Repo ohne LICENSE-Feld | //e | Für Mikrocontroller geschrieben (Teensy) | In MCUME nur für **RP2350** (`MCUME_pico2/picoaiie`), nicht für den RP2040 |
| microM8 (Paleotronic) | Go, Open Source | ][ bis //e, viele Extras | Sehr vollständig | Go mit Laufzeit, Desktop – nicht auf den RP2040 portierbar; höchstens Referenz |
| izapple2 (ivanizag) | Go, GPL-3.0 | ][+, //e, viele Karten | Gut lesbar, aktiv | Go – nur als Referenz |
| POM2 (github.com/habib256/pom2, geprüft 2026-12-23) | C++17, GPL-3.0 (wie dieses Repo, also verträglich) | ][, ][+, //e, //c, //c Plus, PAL | Sehr genau (6502/65C02 gegen die Tom-Harte-Testvektoren, Disk II bitgenau mit WOZ); **eigenes Disk-II-Boot-PROM ohne Apples Bytes** (`src/DiskIIBootRom.h`) | Desktop/WASM-Anwendung mit ~510.000 Zeilen; `Memory` allein hält über 250 KB Arrays (64 KB RAM + 64 KB `writable`-Flags + 64 KB Aux + LC-Bänke), dazu `std::mutex`/`map`/`deque`/`vector`, ein virtueller Aufruf je Buszugriff – auf dem RP2040 nicht einsetzbar. Als Referenz und als Vorlage einer eigenen Disk-II-Emulation brauchbar |
| AppleWin, LinApple, MAME, Epple-II | C/C++ | alle | Referenz für Verhalten und Disk-II-Timing | Viel zu groß für den RP2040 |

Vorschlag: **Reload** als Submodul `third_party/reload-emulator`, nie direkt ändern,
nur `src/` bauen (wie frank-cpc im CPC-Projekt nur `src/cap32/`). Erst **Apple ][+**
(64 KB passen wie die 64 KB des CPC), //e später (128 KB: zweite 64 KB ganz oder
teilweise auf der SD-Karte wie die 6128-Seiten im CPC-Projekt – oder nur im
RP2350-Port). Vor dem Einbinden die Lizenz der Disk-II-Dateien klären (Issue beim
Autor oder eigene Disk-II-Emulation nach AppleWin/izapple2/POM2 als Vorbild; POM2 ist
GPL-3 wie dieses Repo, sein Boot-PROM ohne Apple-Code könnte das P5-ROM auf der
SD-Karte optional machen). Stand 2026-12-23: Reload unverändert seit 06/2025, weiter
ohne LICENSE; `apple2.h` und `mos6502cpu.h` zlib, `disk2_fdc.h`, `disk2_fdd.h` und
`apple2_lc.h` ohne Vermerk.

## 2a. Phase 0 (erledigt 2026-12-23, auf dem Gerät getestet)

**Entscheidung:** Reload ist Submodul (`third_party/reload-emulator`, shallow, ohne
seine eigenen Submodule – `rp/build.sh` holt nur pico-sdk, pico-extras und fatfs-sdk
rekursiv). Genutzt wird **nur der 6502** (`src/chips/mos6502cpu.h`, zlib, aus
floooh/chips abgeleitet, taktgestuft, Register als Struct statt 64-Bit-Pins). Reloads
Maschine `apple2.h` nicht: 53 KB Bildpuffer im Zustand, Gleitkomma im Beeper, braucht
`apple2_lc.h`/`disk2_*.h` (ohne Lizenz) und `apple2_fdc_rom.h` – **das ist Apples
P5-ROM als C-Array**, darf nie eingebunden werden. `mem.h` auch nicht (zwei statische
4-KB-Seiten).

- `rp/src/apple2/a2machine.c`: eigene Maschine nach Apples Beschreibung – 48 KB RAM,
  Language Card 16 KB ($C080–$C08F, Schreibfreigabe nach zwei Lesezugriffen auf eine
  ungerade Adresse), Tastaturlatch $C000/$C010, Lautsprecher $C030 (nur gezählt),
  Videoschalter $C050–$C057. Seitentabelle für $D000/$E000/$F000 (4 KB). Noch nicht:
  Slots, Paddles, Knöpfe, Floating Bus (nicht beantwortete Lesezugriffe lassen den Bus
  stehen). Reiner C-Code ohne Pico-SDK.
- `rp/src/apple2/a2roms.c`: `/apple2/roms/apple2plus.rom` (auch `apple2p.rom`,
  `apple2_plus.rom`; 12 KB $D000–$FFFF oder 16 KB $C000–$FFFF) → Flash `A2ROMS_FLASH`
  (0x10118000, 32 KB, oberes Ende von `ROM_TEMP`, ROM + Deskriptor-Sektor) → RAM.
  Ohne Datei auf der Karte startet der Apple aus der Flash-Kopie.
- `rp/src/apple2/a2host.c`: core 1, 17.030 Takte pro Bild, getaktet auf 16.688 µs,
  Messfenster 60 Bilder; Tastenwarteschlange von core 0 (eine Taste, sobald der Apple
  die letzte genommen hat). Core 1 wird vor jedem Flash-Schreiben gestoppt (save,
  erase, langer SELECT-Druck, Sprung zum Booster).
- Setup-Menü: `a` (Status: fps, Last, schlechtester Frame, 6502-Register, Videomodus,
  Lautsprecher-Klicks, 16 Textzeilen; `a 8` ab Zeile 8), `type <Text>` (tippt Text +
  RETURN, Kleinbuchstaben werden groß).
- `tools/host/build.sh` → `tools/host/build/a2test`: ohne Argument Selbsttest mit
  eigenem, handassembliertem Programm statt Apple-ROM (Text, Language Card,
  Tastatur, Strobe, Lautsprecher, Videomodus; alle 7 PASS); mit ROM-Datei bootet er
  den ][+ und tippt optional Text.
- 250 MHz / 1,15 V (Makefile, wie die Nachbarprojekte), Wi-Fi aus (`A2_NO_WIFI`).
- **Speicher (Release-Build):** `a2machine.c` ganz im RAM (6502-Code 7 KB +
  Sprungtabelle 8 KB, per `EXCLUDE_FILE` im Linkerskript – Achtung, dort ein
  Leerzeichen nach `*libm.a:`, sonst liest ld `*libm.a:*a2machine.c.o` als
  Archivmitglied). `.data` endet bei 0x20006C70, damit `commRing` bei 0x20008000
  (~5 KB Verschnitt). Heap 32 KB, danach 10,4 KB frei. Flash 114 KB Code.
- **Gemessen auf dem Gerät** (250 MHz / 1,15 V, Release-Build, ][+ am
  Applesoft-Prompt, ROM aus `/apple2/roms`): bootet mit Banner und Piepton (192
  Klicks) zum `]`-Prompt, `type PRINT 2+2` → `4`. **59,9 fps, Last 54 %, schlechtester
  Frame 54 %** (~9 ms von 16,7 ms). Ein Apple-Takt kostet also ~130 RP-Takte
  (6502-Schritt + Bus), von ~245 verfügbaren.
- **Folgerung:** Reloads 6502 aus dem RAM reicht mit Reserve; anders als beim CPC
  ist kein eigener Kernumbau nötig. Die übrigen ~46 % von core 1 stehen für Video-
  Aufzeichnung (Phase 1), Disk II (Phase 3) und Lautsprecher (Phase 4) bereit.
  Bei 225 MHz wären es rechnerisch ~60 % – ob der Takt sinken kann, wird mit Bild
  und Disk II neu gemessen.

## 2b. Phase 1 (erledigt 2026-12-23, auf dem Gerät getestet)

- `rp/src/apple2/a2window.h`: Fensteraufbau ab `APP_FREE` – Bild 192 Zeilen × 160 Byte
  (30.720), Bildzähler, Palette (16 Wörter), 192 Zeilenstempel, `BOOT_ID`. Dieselben
  Werte als `equ` in `userfw.s`.
- `rp/src/apple2/a2screen.c` (core 0, aus der Hauptschleife, sobald core 1 ein neues
  Bild hat): Text (Zeichensatz 341-0036, inverse, blinkend nach Bild >> 4), Lo-Res,
  Hi-Res (NTSC-Artefaktregel, Palettenbit) und gemischter Modus → 320 Pixel →
  4 Bitplanes, 20 Pixel Rand. Feste Palette = die 16 Lo-Res-Farben; Hi-Res nutzt
  davon Violett, Blau, Orange, Grün, Weiß. Je Zeile ein FNV-1a-Hash der 40
  Quellbytes: unveränderte Zeilen werden übersprungen, geänderte gestempelt.
- `rp/src/apple2/a2roms.c`: zusätzlich der Zeichensatz (`apple2plus_char.rom` oder
  `apple2plus.chr`, 2 KB, optional) im eigenen Flash-Sektor; Flash wird nur
  geschrieben, wenn sich etwas unterscheidet.
- `userfw.s`: Viewer im RAM (Low-Res, 60 Hz über `$FFFF820A`, Doppelpuffer, kopiert
  gestempelte Zeilen, Palette aus dem Fenster), F10 zurück zum Desktop, neue
  `BOOT_ID` (RP neu gestartet, z. B. SELECT) → ST-Reset ins Menü. Cartridge-Code
  3.542 von 8.192 Byte.
- Host-Test: `a2test <rom> [frames] [text] [out.ppm] [char.rom]` schreibt das Bild,
  wie der ST es zeigt, als PPM (Text, Lo-Res-Balken, Hi-Res HCOLOR 0–7 geprüft).
- **Gemessen auf dem Gerät:** Lo-Res-Balken, gemischter Text und Hi-Res korrekt, F10
  und SELECT wie vorgesehen. Core 1 unverändert 59,9 fps, Last 54 % (die Umwandlung
  läuft auf core 0). RAM nach dem 32-KB-Heap: ~7,1 KB frei.

## 2c. Phase 2 (erledigt 2026-12-23, auf dem Gerät getestet)

- **Tastatur über TOS**, nicht über einen eigenen ACIA-Handler wie im CPC-Projekt:
  der ][+ braucht nur ASCII-Zeichen, keine Matrix. TOS liefert sie mit der
  Belegung des ST (deutsch), Shift, Ctrl, Caps Lock und Wiederholung; der
  Tastenklick ist im Viewer aus (conterm). Bis zu sechs Tasten pro Bild.
- **Joystick über Kbdvbase:** `joyvec` (Port 1 im dritten Byte des Pakets – auf
  dem Gerät bestätigt) und `mousevec` (in TOS' Mausmodus kommt der Feuerknopf als
  Maustaste), beide reichen an TOS weiter.
- `A2INPUT_CMD` ($6401, `rp/src/apple2/a2input.h`): Folgenummer, Tastenzahl,
  Joystick, sechs Tasten (Scancode + ASCII). Eine Wiederholung mit derselben Nummer
  tippt nicht noch einmal. Mega-STE-Cache um jeden Sendevorgang aus.
- RP: Kleinbuchstaben → groß, Cursortasten → $08/$15/$0B/$0A, **F9 = RESET**,
  Zeichen ab $60 (Umlaute, DEL) verworfen. Joystick → Paddle 0/1 auf 0/128/255,
  Feuer → Knopf 0.
- `a2machine.c`: Gameport – Knöpfe $C061–$C063, Paddles $C064–$C067 mit Zeitglied ab
  $C070 (11 Takte pro Schritt, wie die PREAD-Schleife), ohne Paddle 255.
  Host-Test: `PRINT PDL(0);PDL(1);PDL(2);PEEK(49249)` → `0 128 255 192`.
- Setup-Menü wieder in 24 Zeilen (Optionen auf zwei Zeilen wie im CPC-Projekt);
  vorher scrollte es, und die Live-Zeilen (SD-Karte, SELECT) erschienen doppelt.
- Cartridge-Code 3.902 von 8.192 Byte, RP-RAM +16 Byte.

## 2d. Phase 3 (erledigt 2026-12-23, auf dem Gerät getestet)

- **Disk II, eigene Umsetzung** (`rp/src/apple2/a2disk.c`, reines C, auf core 1 im
  RAM; Reloads `disk2_*.h` haben keine Lizenz): Stepper mit vier Phasen in
  Halbspuren, Q6/Q7, Datenlatch mit einem Nibble pro 32 Takte (wer schneller liest,
  sieht jedes Nibble einmal mit Bit 7), Schreibschutz, nur Laufwerk 1, nur lesen.
  Spurformat nach „Beneath Apple DOS“ (Adress- und Datenfeld, 6-and-2), DOS- und
  ProDOS-Sektorreihenfolge.
- **Nur die Spur unter dem Kopf im Speicher:** core 1 meldet die Spur, core 0
  (`a2drive.c`) liest ihre 16 Sektoren von der SD-Karte und kodiert sie in einen
  Spurpuffer (6.656 Nibbles, vom Heap beim ersten Einlegen).
- **P5-ROM** (341-0027) von der SD-Karte wie die anderen ROMs, eigener Flash-Sektor.
  Der Dump des Nutzers war roh aus dem PROM gelesen (Adressbits 5 und 7 vertauscht,
  Datenbits 4–7 gespiegelt): die Autostart-Slotsuche fand die Kennbytes nicht und
  sprang nach BASIC. `a2roms.c` erkennt diese Form und sortiert um (danach MD5 des
  Standard-Dumps, `2020aa14…`).
- **Der Controller steckt erst mit der ersten Diskette im Slot:** sonst sucht das
  Autostart-ROM beim Einschalten das leere Laufwerk und wartet ewig (wie das echte
  Gerät), statt den BASIC-Prompt zu zeigen.
- **Diskmenü wie im CPC-Projekt:** F10 im Viewer geht an den RP, der Apple pausiert,
  `a2menu.c` zeigt die Images aus `/apple2/` (sortiert, mit dem Zeichensatz des
  Apple) über dem Bild. RETURN bootet (Kaltstart), SPACE legt nur ein, E wirft aus,
  R = RESET, Q = Desktop (Zähler `QUIT` im Fenster), F10/Esc zurück.
- Host-Test: Selbsttest (Stepper, 16 Sektoren über den Controller zurückgelesen,
  Schreibschutz) und `a2test <rom> … <p5.rom> <disk>`. Lode Runner (.do), Zorro und
  Goonies (.dsk) booten auf dem PC und auf dem Gerät.
- Gelernt: Goonies kalibriert den Joystick erst nach dem Loslassen des Feuerknopfs
  – Richtung bis danach halten, sonst gilt die Mitte als Anschlag.
- Noch nicht: `.nib` und `.woz` (Bitstrom, Kopierschutz), Schreiben, Laufwerk 2,
  letzte Diskette merken.
- Nachtrag `.woz` (nach v0.2.0): `a2woz.c` liest WOZ1/WOZ2 (INFO, TMAP, TRKS)
  über einen Lese-Callback; a2disk kennt Halbspuren und einen Bitstrom-Modus,
  der lazy bei jedem Controller-Zugriff 16 Bit je 65 Takte nachschiebt (nach
  einer Pause nur die letzten 64). MC3470 wie in der WOZ-Referenz: 4-Bit-Fenster,
  bei vier 0-Bits Rauschen (~30 % Einsen); `$C08D` bei Q7 low löscht den Latch
  (Bit-Slip-Prüfung von Ikari Warriors). Der Spurpuffer wächst auf die längste
  Spur des Images. Gerät: Ghostbusters 59 fps, Last 97 %, schlechtester Frame 154 %;
  mit `a2disk_io` im RAM und einer Bit-Schleife ohne Neuladen je Bit 60 fps, 87 %, 137 %.
- Cartridge-Code 3.916 Byte; nach dem Heap ~5,3 KB statisches RAM frei.

## 2e. Phase 4: .nib und Ton (erledigt 2026-12-23, auf dem Gerät getestet)

- **`.nib`** (35 × 6.656 Byte): die Spur wird roh in den Spurpuffer gelesen, ohne
  Kodierung. Getestet mit The Guild of Thieves.
- **Ton als Samples:** core 1 teilt jeden Frame (17.030 Takte) in 128 Abschnitte zu
  133 Takten und zählt, wie lange der Lautsprecher ($C030) darin an war. `a2sound.c`
  macht daraus YM-Lautstärken (Tabelle in Sechzehnteln, logarithmisch) und schreibt
  sie in einen Ring aus 4 Blöcken im Fenster, mit einem Blockzähler. Der RP taktet
  die Frames auf 16.667 µs (60 Hz), damit die Rate zum ST passt.
- **ST:** MFP Timer A mit 7.680 Hz (2,4576 MHz / 4 / 80) schreibt Sample für Sample
  in die Lautstärke von Kanal A (Töne und Rauschen aus), zwei Blöcke hinter dem RP.
  Fehlt ein Block (Menü, Drift), hält er den letzten Wert und startet erst mit zwei
  Blöcken Vorlauf wieder; liegt er weiter als der Ring zurück, springt er vor. Beim
  Verlassen bekommt TOS seinen Timer-A-Vektor zurück.
- Die erste Version (Tonhöhe je Frame geschätzt, YM-Ton im VBL) war hörbar, aber
  „sehr rudimentär“; die Samples klingen deutlich besser, 59,9 fps bleiben.
- **F10-Menü** zeigt in Zeile 3 fps, Last, schlechteste Last, Spur und Motor: man muss
  dafür nicht mehr zurück ins Setup-Menü.
- Cartridge-Code 4.234 Byte.

## 2f. Spielstände F7/F8 (erledigt 2026-12-23, auf dem Gerät getestet)

- F7 im Viewer sichert den ganzen Apple nach `/apple2/states/<Spiel>.a2s`, F8 lädt
  ihn, wie im CPC-Projekt. Das Spiel ist die Disk, die zuletzt mit RETURN gebootet
  wurde (oder mit SPACE eingelegt, wenn noch keine gebootet war); so bleibt es bei
  einem Stand, auch wenn ein Spiel die Disk wechselt.
- `a2state.c`: Kopf (Kennung `A2STATE1`, Größe, Name der Disk in Laufwerk 1), dann
  der Zustand: `a2machine.c` `transferState` (6502, 48 KB RAM, 16 KB Language Card,
  Schalter, Zeitpunkte) und `a2disk_state` (Stepper, Kopf, Q6/Q7, Latch, Motor),
  eine Feldliste für beide Richtungen, 65.638 Byte. Der Game-Port ist nicht dabei
  (er ist der Joystick, wie er jetzt ist). Andere Größe → „STATE FROM ANOTHER
  VERSION“; ändern sich Felder bei gleicher Größe, die Kennung hochzählen.
- Anders als beim CPC muss nicht auf eine Lücke gewartet werden: der Disk II hat
  keinen Zustand außer Kopf und Latch, die Spur bringt `a2drive` nach dem Laden neu.
  `a2host_pause` wartet, bis core 1 zwischen zwei Frames steht.
- Erst `state.tmp`, dann ersetzt es den alten Stand. Eine Zeile oben im Bild
  (`a2screen_setMessage`, invers) sagt 2 s lang, was passiert ist.
- Host-Test: Selbsttest und `A2TEST_STATE=n a2test …` sichern, laufen n Frames,
  laden, laufen dieselben n Frames und vergleichen RAM, Register und Bild (Lode
  Runner, Guild of Thieves, auch mitten im Laden von der Disk: gleich).

## 2g. RAM freigemacht (2026-12-25, auf dem Gerät getestet)

Anlass: Spiele für den //e mit 128 KB (Rampage: sein 128-KB-Test schaltet ALTZP mit
`$C009`, was auf dem ][+ nichts tut, besteht deshalb und läuft später in Bank 2 der
Language Card in eine Tabelle). Ein //e bräuchte 64 KB Zusatzspeicher und ein 16-KB-ROM.

- Gemessen (Heap-Zeile unter `[A]`, zeitweise im F10-Menü): Spitze 21.240 Byte mit
  Wi-Fi, Disk, F10-Menü (20 Images) und F7. Garantierter Heap jetzt 26 KB (`PICO_HEAP_SIZE`).
- Protokollpuffer: `MAX_PROTOCOL_PAYLOAD_SIZE` 256 statt `2048 + 64` (ohne Klammern,
  `payload[]` war 4.160 Byte groß), vier Puffer. Ring der Befehle 8 KB statt 16 KB.
- System-ROM und P5 im ungenutzten Teil des Cartridge-Fensters hinter dem Sound-Ring
  (`a2window.h`, `_Static_assert` gegen den Framebuffer); der Zeichensatz bleibt im RAM.
- Ergebnis: `.bss` 126.216 → 89.864 Byte, Heap bis zum Fenster 37.624 → 73.976 Byte;
  über die Garantie hinaus 46,2 KB frei. Auf dem Gerät: Heap-Spitze 20.728 Byte.
- 6502-Code aus dem Flash (Test, nicht übernommen): weitere 19,4 KB, 60 fps gehalten,
  Last 54 % → 70 %, schlechtester Frame 102 %. Reserve für den //e.

## 2h. 65C02 und Speicher des //e (2026-12-25, ][+ auf dem Gerät getestet)

Ziel: Apple //e enhanced mit 128 KB. ROMs vom Anwender: `APPLE2E.ROM` (32 KB, die letzten
16 KB sind `$C000-$FFFF`, MD5 von CD/EF passen zu 342-0304-A/342-0303-A, also enhanced)
und das Video-ROM 342-0265-A (4 KB, MD5 `9123fff3442c0e688cc6816be88dd4ab`).

- Reload hat keinen 65C02, auch upstream nicht. `tools/gen_65c02.py` erzeugt ihn beim Build
  aus `mos6502cpu.h` (Blöcke der illegalen Opcodes ersetzt, neue Namen `mos65c02cpu`):
  neue Befehle, JMP (abs) ohne Seitenfehler, D gelöscht bei BRK/IRQ/NMI/Reset, N/Z im
  Dezimalmodus, übrige Opcodes NOPs mit 65C02-Länge. Rockwell-Befehle nur mit `--rockwell`.
  Nicht nachgebildet: Extratakt im Dezimalmodus, 6-Takt-RMW abs,X, andere Leerzugriffe.
- Test: `tools/host/cputest.c` mit Klaus Dormanns Binaries (GPL, nicht im Repo):
  6502_functional_test auf beiden CPUs PASS, 65C02_extended_opcodes_test (mit Rockwell) PASS.
- `a2machine.c`: beide Modelle; `$0000-$BFFF` über vier Bereiche (ZP/Stack, Rest, Text 1,
  Hi-Res 1) mit je einem Lese- und Schreibzeiger; aux-Language-Card über ALTZP; internes
  ROM `$C100-$CFFF`; Status `$C011-$C01F`; DHIRES. Self-Test (eigenes Programm) 10 PASS.
  Host: `APPLE2E.ROM` bootet zu `]`, Rampage läuft bis zur Spielerauswahl (DHIRES).
- RAM: aux 64 KB statt Code im RAM. `a2machine.c` und `a2disk.c` laufen aus dem Flash,
  der Zeichensatz wird aus der Flash-Kopie gelesen. Heap bis zum Fenster 26.820 Byte.
  Gerät (][+): 59,9 fps, Last 67 %, schlechtester Frame 111 %; Heap nach Reset 8.244,
  Spitze 14.532.

## 2i. ROMs, Bild, Leistung und Modellwahl des //e (2026-12-25, auf dem Gerät getestet)

- ROMs (`a2roms.c`): erst die des //e (ID-Byte `$FBB3` = `$06`), sonst die des ][+;
  Flash-Ablage mit Modell im Deskriptor, System-ROM 16 KB im Fenster. Einstellung `MODEL`
  (0 //e, 1 ][+), Taste `C` im Setup-Menü startet Kern 1 mit dem anderen Modell neu.
- Video-ROM 342-0265-A: 0-Bits leuchten, Bit 0 links; erste 2 KB im Aufbau des
  Alternativsatzes, im Primärsatz blinken `$40-$7F` mit den inversen Zeichen von `$00-$3F`.
- Bild: Wort REZ im Fenster (wie beim CPC), der Viewer setzt `$FF8260` nach dem Kopieren.
  80 Spalten → mittlere Auflösung (560 Punkte, Grafikzeilen als 4 Graustufen); DHIRES bleibt
  niedrig, 140 Pixel in 16 Farben. Farbe von vier Punkten: Lores-Farbe, eine Stelle rotiert
  (am Titelbild von Rampage geprüft).
- Leistung: 65C02 im Flash: Last 84 %, schlechtester Frame 272 %. Der Befehlsring (DMA, auf
  seine Größe ausgerichtet) ließ am Anfang von `.bss` 5 KB Lücke; jetzt 4 KB oben im RAM
  (`.comm_ring`). Damit 65C02-Tick und Frame-Schleife im RAM: Last 71 %, schlechtester
  Frame 122 %. Heap-Garantie 25 KB, Spitze 17.448 Byte; der Textpuffer des F10-Menüs liegt
  beim Zeichnen auf dem Heap.

## 3. Abbildung auf den ST

- **Bild:** Apple II 280 × 192 (Text 40 × 24 mit 7 × 8 Zeichen, Lo-Res 40 × 48, Hi-Res
  280 × 192) → ST Low-Res 320 × 200, 16 Farben: passt ohne Skalierung, 20 Pixel Rand
  links und rechts, 4 Zeilen oben und unten. Hi-Res-Farben (Schwarz, Weiß, Violett,
  Grün, Blau, Orange nach NTSC-Artefaktregel) und die 16 Lo-Res-Farben auf
  ST-Stufen 0–7 runden; die 16 ST-Farben reichen für alle Modi gleichzeitig (gemischter
  Modus: 4 Textzeilen unten). 80 Spalten und Double Hi-Res (560 breit) → ST Mid-Res
  (640 × 200, 4 Farben), wie MODE 2 im CPC-Projekt.
- **Bildrate:** Apple II 59,92 Hz (NTSC). Der ST kann **60 Hz** fahren, und 192 Zeilen
  passen in seine 200: kein Öffnen des unteren Randes nötig (anders als CPC und 800XL,
  dort Timer B und die STE-/Timer-C-Lektionen aus v0.3.1/v0.3.2 bzw. v1.0.1/v1.0.2).
  Ein ST, der auf 50 Hz bleiben muss (Monitor), zeigt jedes sechste Bild nicht.
- **Ton:** der 1-Bit-Lautsprecher ($C030) ist die größte offene Frage. Wege: (a) pro
  Bild oder Teilbild die Flankenfrequenz messen und als YM-Ton ausgeben (Pieptöne und
  einfache Musik gut, Sprache und PWM-Tricks nicht); (b) Abtastwerte auf dem RP
  bilden und den ST per MFP Timer A über das YM-Lautstärkeregister abspielen lassen
  (wie Sample-Wiedergabe; kostet ST-Rechenzeit neben dem Bildkopieren, im C64-Projekt
  gibt es dazu Messungen). Mockingboard (2 × AY) ginge direkt auf den YM2149 (wie der
  AY im CPC-Projekt: Perioden verdoppeln), aber nur 3 Kanäle.
- **Tastatur:** einfacher als bei CPC und 800XL: der Apple II liest ein ASCII-Zeichen
  ($C000, Bit 7 = neu, Strobe $C010), keine Matrix. Der Viewer schickt die Tasten wie
  im CPC-Projekt; der RP übersetzt nach dem auf der deutschen ST-Tastatur gedruckten
  Zeichen (][+: nur Großbuchstaben). Open/Solid Apple → Alternate/Control oder
  Joystickknöpfe.
- **Joystick:** Apple-Paddles sind analog (Zeitglied 558, $C064–$C067 nach $C070). Der
  digitale ST-Joystick → Paddlewerte 0 / 127 / 255; Feuer → Knopf 0 ($C061).
- **Disketten:** `.dsk`/`.do`/`.po` (140 KB) von der SD-Karte, spurweise im RAM (35
  Spuren, je Spur 16 × 256 Byte oder ~6.400 Nibbles), wie der Track-Cache im
  CPC-Projekt. `.nib` und `.woz` später. Dateimenü (F10), Autostart per Boot von
  Laufwerk 1. Schreiben später.

## 4. Speicher (Schätzung, in Phase 0 messen)

- RAM 192 KB bis zum Cartridge-Fenster (0x20030000). Template mit Puffern, Stacks,
  `commRing` 16 KB: im CPC-Projekt blieben neben den 64 KB CPC-RAM rund 12 KB frei.
- Apple ][+: 48 KB RAM + 16 KB Language Card = 64 KB, ROMs (12 KB + 256 Byte P5 + 2 KB
  Zeichensatz) in den Flash (wie `cpcroms.c`), eine Diskettenspur ~6,5 KB.
- //e: +64 KB Zusatzspeicher – auf dem RP2040 nur mit SD-Auslagerung.

## 5. Phasenplan (Vorschlag, wie im CPC-Projekt)

0. **Machbarkeit:** Kern als Submodul auf core 1, ROMs von SD in Flash, Messung im
   Setup-Menü (fps, Last), Textbildschirm erkennen und im Menü zeigen, Host-Test auf
   dem PC (`tools/host/`, Muster aus dem CPC-Projekt). Entscheidung Kern und Takt.
1. **Bild zum ST:** Umwandlung Text/Lo-Res/Hi-Res → Bitplanes auf core 0
   (Inter-Core-FIFO, Zeilenstempel), Viewer aus dem CPC-Projekt bei 60 Hz.
2. **Tastatur und Joystick.**
3. **Disketten** (.dsk/.do/.po, nur lesen) mit Dateimenü.
4. **Ton** (Lautsprecher, siehe Abschnitt 3).
5. **Release v0.1.0** in den Test-Kanal des Stores (Katalog `volkerm25/sidecartridge-apps`,
   `apps-test.json`, wie der CPC). Dazu: README für Nutzer, CHANGELOG, Icon, Version im
   Titel des Setup-Menüs, `/apple2` und `/apple2/roms` werden angelegt, `make release`
   mit der App-UUID, Release-Workflow mit `apps.json`. Die CI baut nur Release: der
   Debug-Build passt nicht in den RAM (23.100 Byte zu viel). Erst nach dem ersten
   Release die URL in `merge_apps.py` unter `TEST_SOURCES` eintragen (eine Quelle, die
   nicht geladen werden kann, stoppt das Skript).
6. **v0.2.0** – Apple //e enhanced mit 128 KB (65C02, 80 Spalten, Double Hi-Res),
   `[C]` im Setup-Menü. **v0.3.0** – `.woz`, Rauschen leerer Laufwerke, Disk II im RAM,
   Bild über 80-Spalten-Text in Farbe (Timer-B-Umschaltung).
7. **v1.0.0** – v0.3.0 plus Turbo, im **stable-Kanal**: die Apple-URL steht in
   `merge_apps.py` jetzt in `SOURCES`, damit listen sie `apps.json` und
   `apps-test.json`.

## 6. Gelernte Lektionen aus den Nachbarprojekten

- **Nichts von Apple ausliefern:** ROMs nie ins Repo oder in die Firmware; von der
  SD-Karte laden und in den Flash schreiben (CPC: `cpcroms.c`, Bereich am oberen Ende
  von `ROM_TEMP`).
- **Kern nie im Submodul ändern:** Patchskript (`rp/src/cpc/patch_fdc.cmake`) oder
  `-Wl,--wrap`.
- **RAM-Klippe:** der 16-KB-ausgerichtete `commRing` springt, sobald `.data` über
  eine 16-KB-Grenze wächst; heißen Code bewusst in den RAM (`.time_critical.*`), den
  großen CPU-Kern im Flash lassen (`rp/src/memmap_rp.ld` im CPC-Projekt).
- **Bildumwandlung auf core 0** aus dem FIFO-Interrupt, mit Tabellen (Byte →
  Bitplane-Bits), nur geänderte Zeilen zum ST (Zeilenstempel); der Viewer
  (`target/atarist/src/userfw.s`) läuft aus dem ST-RAM, kopiert nur gestempelte Zeilen,
  setzt Auflösung und Palette im VBL, nimmt den ACIA-Interrupt für die Tastatur
  (in den ersten 50 VBLs an TOS durchgereicht), schreibt die YM-Register im VBL.
- **Interrupts im Viewer:** Handler, die Timer B nicht aufhalten dürfen, auf IPL 5
  senken; TOS' Timer C (200 Hz) läuft sonst auf IPL 6 (CPC v0.3.2).
- **Flash schreiben** nur mit gestopptem core 1 (er läuft aus dem Flash).
- **Kein Debug-Probe, keine serielle Konsole:** Diagnose über das Setup-Menü (im CPC
  Befehl `C`). `make build`, dann `make upload launch`, sobald der Nutzer
  „Booster läuft“ sagt. „Request refused“ (HTTP 400) vom Booster: SD-Karte fehlt, der
  Katalog steht nicht auf Development, oder die DEV APP ist nicht installiert.
- **Messen statt vermuten:** Host-Test auf dem PC gegen einen Referenzemulator,
  SysTick-Messung auf dem Gerät.
