#pragma once
// A pet backup file (.bkp): this header, then the Pet, Settings and History structs as they are in
// memory. Boards write them to the SD card; the phone app saves and opens the same format, so a
// backup made on one can be restored on the other.
#include <stdint.h>

struct BackupHdr {
  char magic[4];          // "BYBK"
  uint16_t version, hdrSize;
  uint32_t saved;         // real time
  uint32_t uid;
  char board[16];
  char pet[12];           // its name, for lists
  uint8_t species, alive, _p[2];
  uint16_t petSize, settingsSize, historySize, _p2;
  uint32_t crc;           // of everything after the header
};
static_assert(sizeof(BackupHdr) == 60, "backup layout");
