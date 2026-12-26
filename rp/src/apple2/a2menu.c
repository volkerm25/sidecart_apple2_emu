/**
 * File: a2menu.c
 * Description: The disk menu over the Apple's picture (see a2menu.h).
 * License: GPL v3
 *
 * The list shows the disk images in A2DRIVE_FOLDER, sorted by name (case
 * ignored), a page at a time, drawn with the Apple's character set. The
 * names are read when the menu opens, into one heap block that is freed
 * when it closes.
 */

#include "a2menu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "a2disk.h"
#include "a2drive.h"
#include "a2host.h"
#include "a2input.h"
#include "a2machine.h"
#include "a2roms.h"
#include "a2screen.h"
#include "a2state.h"
#include "ff.h"
#include "pico/time.h"

#define ROWS 24
#define COLS 40
#define LIST_FIRST_ROW 3
#define LIST_ROWS 17

#define SC_ESC 0x01
#define SC_Q 0x10
#define SC_E 0x12
#define SC_R 0x13
#define SC_T 0x14
#define SC_RETURN 0x1C
#define SC_SPACE 0x39
#define SC_UP 0x48
#define SC_LEFT 0x4B
#define SC_RIGHT 0x4D
#define SC_DOWN 0x50
#define SC_ENTER 0x72

static bool menuOpen;
static int fileCount;  // images in the folder
static int pageStart;  // index of the first image on the page
static int selected;   // index of the chosen image
// The sorted names: fileCount pointers into one heap block (NULL while the
// menu is closed).
static char **names;
static char message[COLS + 1];
// The game the saved state is named after (see a2menu.h), "" for none.
static char gameName[A2DRIVE_NAME_SIZE];
// The row over the picture after F7 or F8, until statusUntil.
#define STATUS_MS 2000
static bool statusShown;
static absolute_time_t statusUntil;

static void freeNames(void) {
  free(names);  // the pointers and the names are one block
  names = NULL;
  fileCount = 0;
}

static int compareNames(const void *a, const void *b) {
  return strcasecmp(*(char *const *)a, *(char *const *)b);
}

// One pass over the folder: count the images and the bytes of their names,
// or (into != NULL) copy up to count of them there.
static void scanFolder(int *count, size_t *bytes, char **into) {
  DIR dir;
  FILINFO info;
  int found = 0;
  size_t used = 0;
  char *text = into ? (char *)(into + *count) : NULL;
  if (f_opendir(&dir, A2DRIVE_FOLDER) == FR_OK) {
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
      if ((info.fattrib & (AM_DIR | AM_HID | AM_SYS)) ||
          !a2drive_isImage(info.fname, (uint32_t)info.fsize)) {
        continue;
      }
      size_t len = strlen(info.fname) + 1;
      if (into != NULL) {
        if (found >= *count || used + len > *bytes) break;  // card changed
        into[found] = text + used;
        memcpy(text + used, info.fname, len);
      }
      found++;
      used += len;
    }
    f_closedir(&dir);
  }
  *count = found;
  *bytes = used;
}

// Read and sort the names. False when they do not fit in the heap.
static bool loadNames(void) {
  freeNames();
  int count = 0;
  size_t bytes = 0;
  scanFolder(&count, &bytes, NULL);
  if (count == 0) return true;
  char **block = malloc((size_t)count * sizeof(char *) + bytes);
  if (block == NULL) return false;
  scanFolder(&count, &bytes, block);
  qsort(block, (size_t)count, sizeof(char *), compareNames);
  names = block;
  fileCount = count;
  return true;
}

static void render(void) {
  // On the heap while it draws: static RAM is short (the //e's memory).
  char(*text)[COLS + 1] = calloc(ROWS, COLS + 1);
  if (text == NULL) return;
  const char *rows[ROWS];
  const char *disk = a2drive_name();
  snprintf(text[0], COLS + 1, "APPLE %s - DISKS IN " A2DRIVE_FOLDER "%s",
           a2roms_model() == A2MACHINE_IIE ? "//E" : "][+",
           a2host_isTurbo() ? " TURBO" : "");
  snprintf(text[1], COLS + 1, "DRIVE 1: %.31s", disk[0] ? disk : "EMPTY");
  // How the emulation ran before the menu paused it: frames per second,
  // core 1's load and its longest frame, and where the drive's head is.
  A2HostStats st;
  a2host_getStats(&st);
  uint32_t fps10 =
      st.lastWindowUs
          ? (uint32_t)(A2HOST_WINDOW_FRAMES * 10000000ULL / st.lastWindowUs)
          : 0;
  uint32_t busy = st.busyWindowUs / A2HOST_WINDOW_FRAMES;
  snprintf(text[2], COLS + 1, "%lu.%lu FPS LOAD %lu%% WORST %lu%% T%d %s",
           (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
           (unsigned long)(busy * 100 / A2MACHINE_FRAME_US),
           (unsigned long)(st.worstFrameUs * 100 / A2MACHINE_FRAME_US),
           a2disk_wantedTrack(), a2disk_motorOn() ? "ON" : "OFF");
  if (!a2disk_available()) {
    snprintf(text[LIST_FIRST_ROW], COLS + 1, " NO DISK II: DISK2.ROM MISSING");
  } else if (fileCount == 0) {
    snprintf(text[LIST_FIRST_ROW], COLS + 1, " NO .DSK, .DO, .PO, .NIB OR .WOZ FILES");
  }
  for (int i = 0; i < LIST_ROWS && pageStart + i < fileCount; i++) {
    snprintf(text[LIST_FIRST_ROW + i], COLS + 1, " %.38s",
             names[pageStart + i]);
  }
  if (fileCount > LIST_ROWS) {
    snprintf(text[20], COLS + 1, " PAGE %d/%d  (CURSOR LEFT/RIGHT)",
             pageStart / LIST_ROWS + 1,
             (fileCount + LIST_ROWS - 1) / LIST_ROWS);
  }
  snprintf(text[21], COLS + 1, "%s", message);
  snprintf(text[22], COLS + 1, "RETURN BOOT  SPACE INSERT  F7/F8 STATE");
  snprintf(text[23], COLS + 1, "E EJECT R RESET T TURBO Q DESK ESC BACK");
  for (int i = 0; i < ROWS; i++) rows[i] = text[i];
  int invertRow =
      (fileCount > 0) ? LIST_FIRST_ROW + (selected - pageStart) : -1;
  a2screen_showText(rows, ROWS, invertRow);
  free(text);
}

static void showStatus(const char *text) {
  a2screen_setMessage(text);
  statusShown = true;
  statusUntil = make_timeout_time_ms(STATUS_MS);
}

static void hideStatus(void) {
  if (!statusShown) return;
  a2screen_setMessage(NULL);
  statusShown = false;
}

#define STATE_PATH_SIZE \
  (sizeof(A2STATE_FOLDER) + A2DRIVE_NAME_SIZE + sizeof(A2STATE_EXTENSION))

static void statePath(char path[STATE_PATH_SIZE]) {
  snprintf(path, STATE_PATH_SIZE, A2STATE_FOLDER "/%s" A2STATE_EXTENSION,
           gameName);
}

static void saveState(void) {
  if (gameName[0] == '\0') {
    showStatus("BOOT A DISK WITH F10 TO SAVE IT");
    return;
  }
  char path[STATE_PATH_SIZE];
  statePath(path);
  const char *error = a2state_save(path);
  showStatus(error ? error : "STATE SAVED (F8 LOADS IT)");
}

static void loadState(void) {
  if (gameName[0] == '\0') {
    showStatus("BOOT THE GAME WITH F10 FIRST");
    return;
  }
  char path[STATE_PATH_SIZE];
  statePath(path);
  const char *error = a2state_load(path);
  showStatus(error ? error : "STATE LOADED");
}

static void openMenu(void) {
  hideStatus();
  a2host_setPaused(true);
  a2input_setMenuMode(true);
  menuOpen = true;
  message[0] = '\0';
  if (a2disk_available() && !loadNames()) {
    snprintf(message, sizeof(message), "TOO MANY FILES TO LIST.");
  }
  if (selected >= fileCount) selected = 0;
  pageStart = selected - selected % LIST_ROWS;
  render();
}

static void closeMenu(void) {
  menuOpen = false;
  freeNames();
  a2input_setMenuMode(false);
  a2screen_showPicture();
  a2host_setPaused(false);
}

static void choose(int index) {
  if (fileCount == 0) return;
  if (index < 0) index = 0;
  if (index >= fileCount) index = fileCount - 1;
  selected = index;
  pageStart = selected - selected % LIST_ROWS;
}

// Put the chosen disk into drive 1; with boot, switch the Apple off and on.
static void insertSelected(bool boot) {
  if (fileCount == 0) return;
  const char *error = a2drive_insert(names[selected]);
  if (error != NULL) {
    snprintf(message, sizeof(message), "%.40s", error);
    return;
  }
  // Without RETURN it is the next disk of the game, unless there is none.
  if (boot || gameName[0] == '\0') {
    snprintf(gameName, sizeof(gameName), "%s", names[selected]);
  }
  if (boot) a2host_powerCycle();
  closeMenu();
}

static void handleKey(uint8_t scancode) {
  if (!menuOpen) {
    if ((scancode == A2INPUT_SCAN_F7 || scancode == A2INPUT_SCAN_F8) &&
        a2roms_charRom() != NULL) {
      if (scancode == A2INPUT_SCAN_F7) {
        saveState();
      } else {
        loadState();
      }
      return;
    }
    if (scancode != A2INPUT_SCAN_F10) return;
    if (a2roms_charRom() == NULL) {
      a2input_requestQuit();  // no character set to draw a menu with
    } else {
      openMenu();
    }
    return;
  }
  message[0] = '\0';
  switch (scancode) {
    case SC_UP:
      choose(selected - 1);
      break;
    case SC_DOWN:
      choose(selected + 1);
      break;
    case SC_LEFT:
      choose(selected - LIST_ROWS);
      break;
    case SC_RIGHT:
      choose(selected + LIST_ROWS);
      break;
    case SC_RETURN:
    case SC_ENTER:
      insertSelected(true);
      if (!menuOpen) return;
      break;
    case SC_SPACE:
      insertSelected(false);
      if (!menuOpen) return;
      break;
    case SC_E:
      a2drive_eject();
      snprintf(message, sizeof(message), "DRIVE 1 IS EMPTY.");
      break;
    case SC_R:
      a2host_reset();
      closeMenu();
      return;
    case SC_T:
      a2host_setTurbo(!a2host_isTurbo());
      snprintf(message, sizeof(message), "%s",
               a2host_isTurbo() ? "TURBO ON: UP TO DOUBLE SPEED" : "TURBO OFF");
      break;
    case SC_Q:
      a2input_requestQuit();
      closeMenu();
      return;
    case A2INPUT_SCAN_F10:
    case SC_ESC:
      closeMenu();
      return;
    default:
      return;
  }
  render();
}

void a2menu_poll(void) {
  uint8_t scancode;
  while (a2input_nextMenuKey(&scancode)) handleKey(scancode);
  if (statusShown && time_reached(statusUntil)) hideStatus();
}

bool a2menu_isOpen(void) { return menuOpen; }
