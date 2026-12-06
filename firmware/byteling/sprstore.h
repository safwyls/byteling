// Where uploaded sprite sheets (.spr) live on the board.
//   S3: files on the FAT partition, read into PSRAM when drawn.
//   C6: one fixed slot per sheet name in a raw "sprites" partition, drawn straight from flash
//       (memory-mapped), because there's no PSRAM to copy a 147 KB creature sheet into.
// Both also implement the sprFsLoad / sprFsFree hooks from sprites.h.
#pragma once
#include <stddef.h>
#include <stdint.h>

bool storeBegin();
bool storeHas(const char* name);
bool storeDelete(const char* name);
size_t storeFree();   // bytes left for uploads

// An upload arrives in pieces. Begin, write each piece, then end: the sheet is checked with
// `check` (nullptr = fine, else the reason) and kept only if it passes. Returns an HTTP status
// and sets *err for failures.
typedef const char* (*StoreCheck)(const char* name, const uint8_t* data, size_t len);
bool storeWriteBegin(const char* name);
void storeWrite(const uint8_t* p, size_t n);
int storeWriteEnd(StoreCheck check, const char** err);
