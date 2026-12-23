/**
 * File: a2state.c
 * Description: Saved states of the Apple on the SD card (see a2state.h).
 * License: GPL v3
 *
 * A file is a StateHeader, then the state as a2machine writes it. It holds
 * no pointers the 6502 uses, but it is an image of this build's
 * structures: when they change, its size does, and an older file is
 * refused ("from another version"). When fields change at the same size,
 * count up STATE_MAGIC.
 */

#include "a2state.h"

#include <stdio.h>
#include <string.h>

#include "a2host.h"
#include "a2machine.h"
#include "ff.h"

#define STATE_MAGIC "A2STATE1"
#define STATE_TEMPORARY A2STATE_FOLDER "/state.tmp"

typedef struct {
  char magic[8];
  uint32_t size;  // bytes after the header
  char disk[A2DRIVE_NAME_SIZE];
} StateHeader;

static FIL *stateFile;

static bool stateWrite(void *data, unsigned size) {
  UINT done = 0;
  return f_write(stateFile, data, size, &done) == FR_OK && done == size;
}

static bool stateRead(void *data, unsigned size) {
  UINT done = 0;
  return f_read(stateFile, data, size, &done) == FR_OK && done == size;
}

const char *a2state_save(const char *path) {
  StateHeader header;
  memset(&header, 0, sizeof(header));
  memcpy(header.magic, STATE_MAGIC, sizeof(header.magic));
  header.size = a2machine_stateSize();
  snprintf(header.disk, sizeof(header.disk), "%s", a2drive_name());
  f_mkdir(A2STATE_FOLDER);  // there already: FR_EXIST
  FIL file;
  if (f_open(&file, STATE_TEMPORARY, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
    return "CANNOT CREATE THE STATE FILE";
  }
  if (!a2host_pause()) {
    f_close(&file);
    f_unlink(STATE_TEMPORARY);
    return "THE APPLE DOES NOT STOP";
  }
  stateFile = &file;
  bool ok = stateWrite(&header, sizeof(header)) &&
            a2machine_saveState(stateWrite);
  a2host_setPaused(false);
  ok = (f_close(&file) == FR_OK) && ok;
  if (!ok) {
    f_unlink(STATE_TEMPORARY);
    return "CANNOT WRITE THE STATE (CARD FULL?)";
  }
  f_unlink(path);  // none there yet: FR_NO_FILE
  if (f_rename(STATE_TEMPORARY, path) != FR_OK) {
    return "CANNOT RENAME THE STATE FILE";
  }
  return NULL;
}

const char *a2state_load(const char *path) {
  FIL file;
  FRESULT result = f_open(&file, path, FA_READ);
  if (result == FR_NO_FILE || result == FR_NO_PATH) {
    return "NO SAVED STATE FOR THIS GAME";
  }
  if (result != FR_OK) return "CANNOT OPEN THE STATE FILE";
  StateHeader header;
  stateFile = &file;
  if (!stateRead(&header, sizeof(header)) ||
      memcmp(header.magic, STATE_MAGIC, sizeof(header.magic)) != 0 ||
      f_size(&file) != sizeof(header) + header.size) {
    f_close(&file);
    return "NOT A SAVED STATE";
  }
  if (header.size != a2machine_stateSize()) {
    f_close(&file);
    return "STATE FROM ANOTHER VERSION";
  }
  header.disk[sizeof(header.disk) - 1] = '\0';
  if (!a2host_pause()) {
    f_close(&file);
    return "THE APPLE DOES NOT STOP";
  }
  const char *error = NULL;
  if (header.disk[0] != '\0' && strcmp(header.disk, a2drive_name()) != 0) {
    error = a2drive_insert(header.disk);
  }
  if (error == NULL && !a2machine_loadState(stateRead)) {
    a2host_powerCycle();  // half a state will not run
    error = "STATE FILE BROKEN, APPLE RESTARTED";
  }
  a2host_setPaused(false);
  f_close(&file);
  return error;
}
