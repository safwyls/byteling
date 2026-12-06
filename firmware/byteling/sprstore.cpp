#include "sprstore.h"
#include <Arduino.h>
#include <string.h>
#include "config.h"
#include "mem.h"
#include "sprites.h"

namespace {
constexpr size_t SPR_MAX = 8 + 96 * 96 * 8 * 2;   // the biggest sheet: 8 creature frames of 96 px
char gName[25];
size_t gLen = 0;
bool gTooBig = false, gBad = false;
}  // namespace

#if BOARD_C6
// ---- C6: fixed slots in a raw partition, read through the flash cache ---------------------------
#include <esp_partition.h>

namespace {
// Slot i belongs to BUILTIN_SHEETS[i]. A slot starts with {magic, length}, written last, then the
// .spr bytes, so the pixels sit at slot + 16 (2-byte aligned, as sprParse wants).
constexpr uint32_t SECTOR = 4096;
constexpr uint32_t SLOT = 37 * SECTOR;              // 151,552 >= 8 + SPR_MAX
constexpr uint32_t MAGIC = 0x4C534259;              // "BYSL"
constexpr esp_partition_subtype_t SUBTYPE = (esp_partition_subtype_t)0x40;
static_assert(SLOT >= 8 + SPR_MAX, "slot too small");

struct Hdr { uint32_t magic, len; };
struct Map { uint8_t* data; esp_partition_mmap_handle_t h; };

const esp_partition_t* gPart = nullptr;
Map gMaps[24];
int gSlot = -1;
size_t gTotal = 0;
uint8_t gHead[8];
bool gErased = false;

int slotOf(const char* name) {
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++)
    if (strcmp(BUILTIN_SHEETS[i].name, name) == 0) return i;
  return -1;
}
uint32_t base(int slot) { return (uint32_t)slot * SLOT; }

bool readHdr(int slot, Hdr& h) {
  return gPart && slot >= 0 && esp_partition_read(gPart, base(slot), &h, sizeof h) == ESP_OK && h.magic == MAGIC &&
         h.len >= 8 && h.len <= SLOT - 8;
}
void wipe(int slot) {   // erasing the first sector clears the header: the slot reads as empty
  if (gPart && slot >= 0) esp_partition_erase_range(gPart, base(slot), SECTOR);
}
}  // namespace

bool storeBegin() {
  gPart = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, SUBTYPE, "sprites");
  if (gPart && gPart->size < SLOT * (uint32_t)BUILTIN_SHEET_COUNT) gPart = nullptr;
  return gPart != nullptr;
}

bool storeHas(const char* name) {
  Hdr h;
  return readHdr(slotOf(name), h);
}

bool storeDelete(const char* name) {
  int s = slotOf(name);
  if (s < 0 || !gPart) return false;
  sheetForget(name);
  wipe(s);
  return true;
}

size_t storeFree() {
  if (!gPart) return 0;
  size_t n = 0;
  Hdr h;
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++)
    if (!readHdr(i, h)) n += SLOT - 8;
  return n;
}

bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  int s = slotOf(name);
  Hdr h;
  if (!readHdr(s, h)) return false;
  int m = -1;
  for (int i = 0; i < 24; i++)
    if (!gMaps[i].data) { m = i; break; }
  if (m < 0) return false;
  const void* p = nullptr;
  esp_partition_mmap_handle_t mh;
  if (esp_partition_mmap(gPart, base(s), 8 + h.len, ESP_PARTITION_MMAP_DATA, &p, &mh) != ESP_OK) return false;
  gMaps[m].data = (uint8_t*)p + 8;
  gMaps[m].h = mh;
  *data = gMaps[m].data;
  *len = h.len;
  return true;
}

void sprFsFree(uint8_t* data) {
  for (auto& m : gMaps)
    if (m.data == data) {
      esp_partition_munmap(m.h);
      m.data = nullptr;
      return;
    }
}

bool storeWriteBegin(const char* name) {
  int s = slotOf(name);
  if (s < 0 || !gPart) return false;
  sheetForget(name);   // unmap it before it changes
  strncpy(gName, name, sizeof gName - 1);
  gName[sizeof gName - 1] = 0;
  gSlot = s;
  gLen = gTotal = 0;
  gTooBig = gBad = gErased = false;
  return true;
}

void storeWrite(const uint8_t* p, size_t n) {
  if (gSlot < 0 || gBad) return;
  size_t off = 0;
  while (gLen < 8 && off < n) gHead[gLen++] = p[off++];
  if (gLen == 8 && !gErased) {
    // The header says how big the sheet is: erase just enough, then write as it arrives.
    if (memcmp(gHead, "BSPR", 4) != 0 || gHead[4] != 1) { gBad = true; return; }
    gTotal = 8 + (size_t)gHead[5] * gHead[6] * gHead[7] * 2;
    if (gTotal > SLOT - 8) { gTooBig = gBad = true; return; }
    uint32_t span = (uint32_t)((8 + gTotal + SECTOR - 1) / SECTOR) * SECTOR;
    if (esp_partition_erase_range(gPart, base(gSlot), span) != ESP_OK ||
        esp_partition_write(gPart, base(gSlot) + 8, gHead, 8) != ESP_OK) { gBad = true; return; }
    gErased = true;
  }
  if (off < n && gErased) {
    if (gLen + (n - off) > gTotal) { gTooBig = gBad = true; return; }
    if (esp_partition_write(gPart, base(gSlot) + 8 + gLen, p + off, n - off) != ESP_OK) { gBad = true; return; }
    gLen += n - off;
  }
}

int storeWriteEnd(StoreCheck check, const char** err) {
  int slot = gSlot;
  gSlot = -1;
  if (slot < 0) { *err = "no upload"; return 400; }
  if (gTooBig || gBad || !gErased || gLen != gTotal) {
    if (gErased) wipe(slot);
    *err = gTooBig ? "file too big" : "not a valid .spr file";
    return gTooBig ? 413 : 400;
  }
  const void* p = nullptr;
  esp_partition_mmap_handle_t mh;
  if (esp_partition_mmap(gPart, base(slot), 8 + gLen, ESP_PARTITION_MMAP_DATA, &p, &mh) != ESP_OK) {
    wipe(slot);
    *err = "can't read it back";
    return 500;
  }
  const char* why = check ? check(gName, (const uint8_t*)p + 8, gLen) : nullptr;
  esp_partition_munmap(mh);
  if (why) { wipe(slot); *err = why; return 400; }
  Hdr h = {MAGIC, (uint32_t)gLen};
  if (esp_partition_write(gPart, base(slot), &h, sizeof h) != ESP_OK) { wipe(slot); *err = "can't write the file"; return 500; }
  sheetForget(gName);
  return 200;
}

#else
// ---- S3: files on the FAT partition --------------------------------------------------------------
#include <FFat.h>

namespace {
uint8_t* gBuf = nullptr;   // the upload, in PSRAM, until it's checked
bool gOk = false;

void pathOf(const char* name, char* path, size_t n) { snprintf(path, n, "/sprites/%s.spr", name); }
}  // namespace

bool storeBegin() {
  gOk = FFat.begin(true);
  return gOk;
}

bool storeHas(const char* name) {
  if (!gOk) return false;
  char path[48];
  pathOf(name, path, sizeof path);
  return FFat.exists(path);
}

bool storeDelete(const char* name) {
  if (!gOk) return false;
  char path[48];
  pathOf(name, path, sizeof path);
  FFat.remove(path);
  sheetForget(name);
  return true;
}

size_t storeFree() { return gOk ? FFat.totalBytes() - FFat.usedBytes() : 0; }

bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  if (!gOk) return false;
  char path[48];
  pathOf(name, path, sizeof path);
  if (!FFat.exists(path)) return false;
  File f = FFat.open(path, FILE_READ);
  if (!f) return false;
  size_t n = f.size();
  if (n < 8 || n > SPR_MAX) { f.close(); return false; }
  uint8_t* buf = (uint8_t*)bigAlloc(n);
  if (!buf) { f.close(); return false; }
  size_t got = f.read(buf, n);
  f.close();
  if (got != n) { free(buf); return false; }
  *data = buf;
  *len = n;
  return true;
}

bool storeWriteBegin(const char* name) {
  if (!gOk) return false;
  if (!gBuf) gBuf = (uint8_t*)bigAlloc(SPR_MAX);
  if (!gBuf) return false;
  strncpy(gName, name, sizeof gName - 1);
  gName[sizeof gName - 1] = 0;
  gLen = 0;
  gTooBig = gBad = false;
  return true;
}

void storeWrite(const uint8_t* p, size_t n) {
  if (!gBuf || gTooBig) return;
  if (gLen + n > SPR_MAX) { gTooBig = true; return; }
  memcpy(gBuf + gLen, p, n);
  gLen += n;
}

int storeWriteEnd(StoreCheck check, const char** err) {
  if (!gBuf) { *err = "no upload"; return 400; }
  if (gTooBig) { *err = "file too big"; return 413; }
  if (const char* why = check ? check(gName, gBuf, gLen) : nullptr) { *err = why; return 400; }
  if (!FFat.exists("/sprites")) FFat.mkdir("/sprites");
  char path[48];
  pathOf(gName, path, sizeof path);
  File f = FFat.open(path, FILE_WRITE);
  if (!f) { *err = "can't write the file"; return 500; }
  size_t w = f.write(gBuf, gLen);
  f.close();
  if (w != gLen) { FFat.remove(path); *err = "storage full"; return 507; }
  sheetForget(gName);
  return 200;
}
#endif
