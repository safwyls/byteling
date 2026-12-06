// The microSD card: see card.h for what's kept where.
#include "card.h"
#ifdef CARD_HOST_TEST
#include "card_host_test.h"   // tools/: a folder on the desktop stands in for the card
#else
#include <Arduino.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#endif
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "api.h"
#include "config.h"
#include "history.h"
#include "host.h"
#include "pet.h"
#include "species.h"
#include "sprites.h"
#include "sprstore.h"

#if defined(CARD_HOST_TEST)
#elif BOARD_C6
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <sdmmc_cmd.h>
#else
#include <SD_MMC.h>
#endif

// From the host (main.cpp)
int64_t hostRealNow();   // the system clock (real time once it's been set)
void hostSaveNow();      // write the pet and settings now

namespace {

// Working memory for one card job, from the heap and given back when it's done. (The C6 has no
// RAM to spare: buffers kept for good would be gone from what Wi-Fi, BLE and the mount need.)
template <class T> struct Tmp {
  T* p;
  explicit Tmp(size_t n = 1) : p((T*)malloc(sizeof(T) * n)) {}
  ~Tmp() { free(p); }
  Tmp(const Tmp&) = delete;
  Tmp& operator=(const Tmp&) = delete;
  explicit operator bool() const { return p != nullptr; }
  T* operator->() { return p; }
  T& operator[](size_t i) { return p[i]; }
};
typedef char Name16[16];
typedef char Day12[12];

#ifndef CARD_MNT
#define CARD_MNT "/sdcard"
#endif
constexpr const char* MNT = CARD_MNT;
constexpr int DAILY_KEEP = 14;
constexpr uint32_t BATT_EVERY_MS = 60000;      // a battery row a minute while awake
constexpr uint32_t BATT_FLUSH_MS = 5 * 60000;  // written out every 5 min (and before sleep)
constexpr int64_t TIMELINE_EVERY_S = 30 * 60;  // a stat row every 30 min
constexpr uint32_t BACKUP_EVERY_MS = 15 * 60000;

bool gMounted = false;
char gMountErr[48] = "";       // why the last mount failed (for the app)
// A sprite upload in progress (BLE pieces or the web server): to <label>.tmp until it's checked.
char gUpSheet[24] = "", gUpLabel[24] = "";
FILE* gUpFile = nullptr;
long gUpLen = 0;
bool gPresent = false;         // a card was there the last time we looked
uint32_t gUseAt = 0;           // last use, for letting go of it when idle
// The C6 has no PSRAM: FATFS keeps ~4 KB per open-file slot plus 4 KB for the volume (4 KB
// sectors), and the radios need that RAM. So it mounts only while in use. The S3 stays mounted.

char gUid[9] = "";
char gDir[64] = "";            // /sdcard/byteling/<uid>
#if BOARD_C6 && !defined(CARD_HOST_TEST)
sdmmc_card_t* gCard = nullptr;
#endif

char gBatt[1024];              // battery rows not written out yet (~35 of them; flushed when full)
size_t gBattLen = 0;
char gBattDay[12] = "";
uint32_t gBattAt = 0, gBattFlushAt = 0;
RTC_DATA_ATTR int64_t gTimelineAt = 0;   // real time of the last stat row (kept across deep sleep)
uint32_t gBackupCheckAt = 0;
uint32_t gBackupCrc = 0;       // what the latest backup holds
uint32_t gHistSig = 0;         // past lives already archived (a signature of the newest)

}  // namespace
#if BOARD_C6 || BOARD_AMOLED18
// Mounted only while used (released 10 s after): on the C6 for its RAM, on the AMOLED-1.8 so the
// SD host isn't clocking an idle card between the battery log's flushes.
bool gCardLazy = true;
#else
bool gCardLazy = false;
#endif
namespace {

// ---- small helpers ----------------------------------------------------------------------------

struct Out {
  char* b;
  size_t n, len = 0;
  Out(char* buf, size_t cap) : b(buf), n(cap) { b[0] = 0; }
  void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (len + 1 >= n) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(b + len, n - len, fmt, ap);
    va_end(ap);
    if (k > 0) len = len + (size_t)k < n ? len + k : n - 1;
  }
  int fail(const char* why) {
    len = 0;
    add("{\"ok\":false,\"err\":\"%s\"}", why);
    return (int)len;
  }
  int ok() { add("{\"ok\":true}"); return (int)len; }
};

void mkdirs(const char* path) {
  char p[160];
  strncpy(p, path, sizeof p - 1);
  p[sizeof p - 1] = 0;
  for (char* s = p + strlen(MNT) + 1; *s; s++) {
    if (*s != '/') continue;
    *s = 0;
    mkdir(p, 0775);
    *s = '/';
  }
  mkdir(p, 0775);
}

bool exists(const char* path) {
  struct stat st;
  return stat(path, &st) == 0;
}

long fileSize(const char* path) {
  struct stat st;
  return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

// "a2b3c4d5/backup.bkp" style paths only: nothing that climbs out of /byteling.
bool relOk(const char* rel) {
  if (!rel || !*rel || rel[0] == '/' || strstr(rel, "..") || strlen(rel) > 80) return false;
  for (const char* c = rel; *c; c++)
    if (!(isalnum((unsigned char)*c) || *c == '/' || *c == '.' || *c == '_' || *c == '-')) return false;
  return true;
}

void full(char* out, size_t n, const char* rel) { snprintf(out, n, "%s/byteling/%s", MNT, rel); }

bool labelOk(const char* s) {
  size_t k = strlen(s);
  if (k == 0 || k > 16) return false;
  for (const char* c = s; *c; c++)
    if (!(islower((unsigned char)*c) || isdigit((unsigned char)*c) || *c == '_' || *c == '-')) return false;
  return true;
}

bool sheetOk(const char* s) { return sprNameOk(s) && builtinFrameCount(s) > 0; }

// Local date for a real time: "20261204", or "unsynced" before the clock has been set.
void dayOf(int64_t t, char* out, size_t n) {
  if (t < 1700000000) { snprintf(out, n, "unsynced"); return; }
  time_t lt = (time_t)(t + hostWorld().tz);
  struct tm tm;
  gmtime_r(&lt, &tm);
  snprintf(out, n, "%04d%02d%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

const char* boardShort(const char* id) {
  if (strstr(id, "c6")) return "C6";
  if (!strcmp(id, "esp32-lcd")) return "S3";
  if (strstr(id, "amoled")) return "AMOLED";
  return "?";
}

// JSON string: copies with quotes and backslashes escaped, newlines as \n.
void addEscaped(Out& o, const char* s, size_t n) {
  for (size_t i = 0; i < n && o.len + 4 < o.n; i++) {
    char c = s[i];
    if (c == '\n') o.add("\\n");
    else if (c == '"' || c == '\\') o.add("\\%c", c);
    else if ((unsigned char)c >= 32) o.add("%c", c);
  }
}

// ---- mounting ---------------------------------------------------------------------------------

#if BOARD_C6 && !defined(CARD_HOST_TEST)
// The mount asks for FATFS and its one file slot in a single piece (~9 KB: both carry a 4 KB
// sector buffer on this build). Once Wi-Fi and BLE have chopped up the heap, a piece that size
// may not exist even with enough free in total ("ESP_ERR_NO_MEM, 17 KB free (9 KB block)"). So
// one is set aside at boot, before the radios start, and handed over just as the card mounts;
// it's taken back when the card is let go. Its cost is paid for by the card's buffers no longer
// being kept for good (Tmp above).
void* gReserve = nullptr;
constexpr size_t RESERVE = sizeof(FATFS) + sizeof(FIL) + 1536;
void reserveTake() {
  if (!gReserve) gReserve = heap_caps_malloc(RESERVE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
void reserveGive() {
  free(gReserve);
  gReserve = nullptr;
}
#endif

bool mount() {
#if defined(CARD_HOST_TEST)
  return hostTestMount();
#elif BOARD_C6
  // The display already set up the bus (lcd.cpp, with GPIO3 as MISO); the card is a second
  // device on it. No pull-ups are fitted on this board's card lines, so use the chip's.
  gpio_set_pull_mode((gpio_num_t)PIN_SD_MISO, GPIO_PULLUP_ONLY);
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI2_HOST;
  host.max_freq_khz = SDMMC_FREQ_DEFAULT;
  sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
  dev.gpio_cs = (gpio_num_t)PIN_SD_CS;
  dev.host_id = SPI2_HOST;
  esp_vfs_fat_sdmmc_mount_config_t mc = {};
  mc.format_if_mount_failed = false;
  // One file at a time (nothing here opens two): each slot is a 4 KB buffer on this build
  // (4 KB FAT sectors), and the mount wants it in one piece next to Wi-Fi and BLE.
  mc.max_files = 1;
  mc.allocation_unit_size = 16 * 1024;
  reserveGive();
  esp_err_t e = esp_vfs_fat_sdspi_mount(MNT, &host, &dev, &mc, &gCard);
  if (e != ESP_OK) {
    snprintf(gMountErr, sizeof gMountErr, "%s, %u KB free (%u KB block)", esp_err_to_name(e),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >> 10));
    Serial.printf("card: mount failed: %s\n", gMountErr);
    gCard = nullptr;
    reserveTake();
    pinMode(PIN_SD_CS, OUTPUT);
    digitalWrite(PIN_SD_CS, HIGH);   // back off the display's bus
    return false;
  }
  return true;
#elif SD_1BIT
  // AMOLED-1.8: one data line; D3 is held high by the IO expander (boardBegin).
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
  if (SD_MMC.begin(MNT, true, false, SDMMC_FREQ_DEFAULT, 2)) return true;
  snprintf(gMountErr, sizeof gMountErr, "SD_MMC didn't start");
  return false;
#else
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0, PIN_SD_D1, PIN_SD_D2, PIN_SD_D3);
  if (SD_MMC.begin(MNT, false, false, SDMMC_FREQ_DEFAULT, 2)) return true;
  snprintf(gMountErr, sizeof gMountErr, "SD_MMC didn't start");
  return false;
#endif
}

void unmount() {
#if defined(CARD_HOST_TEST)
#elif BOARD_C6
  if (gCard) esp_vfs_fat_sdcard_unmount(MNT, gCard);
  gCard = nullptr;
  reserveTake();
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);   // keep it off the display's traffic
#else
  SD_MMC.end();
#endif
}

// Mounted for what comes next (and noted as used, so an idle C6 can let go of it).
bool use() {
  if (!gUid[0]) {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);   // the same id the board uses on LINK
    snprintf(gUid, sizeof gUid, "%02x%02x%02x%02x", mac[2], mac[3], mac[4], mac[5]);
  }
  if (!gMounted) {
    if (!mount()) { gPresent = false; return false; }
    gMounted = gPresent = true;
    snprintf(gDir, sizeof gDir, "%s/byteling/%s", MNT, gUid);
    mkdirs(gDir);
  }
  gUseAt = millis();
  return true;
}

// ---- battery log ------------------------------------------------------------------------------

void battFlush() {
  if (!gBattLen || gUpFile || !use()) return;   // an upload has the card's one file slot (C6)
  char dir[160], path[160];
  snprintf(dir, sizeof dir, "%s/batt", gDir);
  mkdirs(dir);
  snprintf(path, sizeof path, "%s/%s.csv", dir, gBattDay);
  bool fresh = !exists(path);
  if (FILE* f = fopen(path, "a")) {
    if (fresh) fputs("time,mv,pct,flags\n", f);
    fwrite(gBatt, 1, gBattLen, f);
    fclose(f);
  }
  gBattLen = 0;
}

void battRow(const CardTick& t, bool asleep) {
  if (t.volts < 2.5f) return;   // no battery
  int64_t now = hostRealNow();
  char day[12];
  dayOf(now, day, sizeof day);
  if (gBattLen && strcmp(day, gBattDay)) battFlush();
  strcpy(gBattDay, day);
  int flags = (t.charging ? 1 : 0) | (t.full ? 2 : 0) | (t.screen ? 4 : 0) | (asleep ? 8 : 0);
  char row[64];
  int k = snprintf(row, sizeof row, "%lld,%d,%d,%d\n", (long long)now, (int)(t.volts * 1000.f + 0.5f), t.pct, flags);
  if (gBattLen + k >= sizeof gBatt) battFlush();
  if (gBattLen + k < sizeof gBatt) { memcpy(gBatt + gBattLen, row, k); gBattLen += k; }
}

// ---- past lives -------------------------------------------------------------------------------

void timelineRow() {
  if (!hostPet().alive || !use()) return;
  char dir[160], path[160];
  snprintf(dir, sizeof dir, "%s/lives", gDir);
  mkdirs(dir);
  snprintf(path, sizeof path, "%s/%lu.csv", dir, (unsigned long)hostPet().born);
  bool fresh = !exists(path);
  FILE* f = fopen(path, "a");
  if (!f) return;
  if (fresh)
    fputs("time,age_min,species,weight,hunger,strength,energy,effort,power,mistakes,trainings,battles,wins,"
          "poop,sick,injured,asleep\n", f);
  const Pet& p = hostPet();
  fprintf(f, "%lld,%lu,%s,%u,%u,%u,%u,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u\n", (long long)hostRealNow(), (unsigned long)p.ageMin,
          SPECIES[p.species].sheet, p.weight, p.hunger, p.strength, p.energy, petEffort(p), petPower(p),
          p.totalMistakes, p.totalTrainings, p.totalBattles, p.totalWins, p.poop, p.sick, p.injured, p.asleep);
  fclose(f);
}

uint32_t histSig() {
  if (!historyValid(gHistory) || !gHistory.count) return 0;
  const PastPet& n = gHistory.past[0];
  return n.born * 2654435761u ^ n.ended ^ (uint32_t)gHistory.count << 24;
}

// Appends the lives that ended since the last one on the card (oldest first).
void archiveLives() {
  if (!historyValid(gHistory) || !use()) return;
  char path[160];
  snprintf(path, sizeof path, "%s/lives.bin", gDir);
  PastPet last = {};
  long sz = fileSize(path);
  if (sz >= (long)sizeof(PastPet)) {
    if (FILE* f = fopen(path, "rb")) {
      fseek(f, sz - (long)sizeof(PastPet) - sz % (long)sizeof(PastPet), SEEK_SET);
      if (fread(&last, sizeof last, 1, f) != 1) memset(&last, 0, sizeof last);
      fclose(f);
    }
  }
  FILE* f = nullptr;
  for (int i = gHistory.count - 1; i >= 0; i--) {
    const PastPet& p = gHistory.past[i];
    if (!p.ended) continue;
    if (p.ended < last.ended || (p.ended == last.ended && p.born == last.born)) continue;
    if (!f) f = fopen(path, "ab");
    if (!f) return;
    fwrite(&p, sizeof p, 1, f);
  }
  if (f) fclose(f);
  gHistSig = histSig();
}

// ---- backups ----------------------------------------------------------------------------------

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

uint32_t payloadCrc() {
  uint32_t a = apiCrc32((const uint8_t*)&hostPet(), sizeof(Pet));
  uint32_t b = apiCrc32((const uint8_t*)&gSettings, sizeof gSettings);
  uint32_t c = apiCrc32((const uint8_t*)&gHistory, sizeof gHistory);
  return a ^ (b * 31u) ^ (c * 131u);
}

bool writeBackup(const char* path) {
  BackupHdr h = {};
  memcpy(h.magic, "BYBK", 4);
  h.version = 1;
  h.hdrSize = sizeof h;
  h.saved = (uint32_t)hostRealNow();
  h.uid = (uint32_t)strtoul(gUid, nullptr, 16);
  strncpy(h.board, BOARD_ID, sizeof h.board - 1);
  strncpy(h.pet, gSettings.nick[0] ? gSettings.nick : SPECIES[hostPet().species].name, sizeof h.pet - 1);
  h.species = hostPet().species;
  h.alive = hostPet().alive;
  h.petSize = sizeof(Pet);
  h.settingsSize = sizeof gSettings;
  h.historySize = sizeof gHistory;
  uint8_t* buf = (uint8_t*)malloc(sizeof(Pet) + sizeof gSettings + sizeof gHistory);
  if (!buf) return false;
  size_t k = 0;
  memcpy(buf + k, &hostPet(), sizeof(Pet)); k += sizeof(Pet);
  memcpy(buf + k, &gSettings, sizeof gSettings); k += sizeof gSettings;
  memcpy(buf + k, &gHistory, sizeof gHistory); k += sizeof gHistory;
  h.crc = apiCrc32(buf, k);
  char tmp[176];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "wb");
  bool ok = f && fwrite(&h, sizeof h, 1, f) == 1 && fwrite(buf, 1, k, f) == k;
  if (f) ok = fclose(f) == 0 && ok;
  free(buf);
  if (!ok) { unlink(tmp); return false; }
  unlink(path);
  return rename(tmp, path) == 0;
}

bool readHdr(const char* path, BackupHdr& h) {
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  bool ok = fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, "BYBK", 4) && h.hdrSize == sizeof h;
  fclose(f);
  return ok;
}

void pruneDaily() {
  char dir[160];
  snprintf(dir, sizeof dir, "%s/daily", gDir);
  DIR* d = opendir(dir);
  if (!d) return;
  Tmp<Name16> names(40);
  if (!names) { closedir(d); return; }
  int n = 0;
  while (struct dirent* e = readdir(d)) {
    if (n < 40 && strlen(e->d_name) < 16 && strstr(e->d_name, ".bkp")) strcpy(names[n++], e->d_name);
  }
  closedir(d);
  if (n <= DAILY_KEEP) return;
  qsort(names.p, n, sizeof(Name16), [](const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); });
  for (int i = 0; i < n - DAILY_KEEP; i++) {
    char p[160];
    snprintf(p, sizeof p, "%s/%s", dir, names[i]);
    unlink(p);
  }
}

// The last few backups are kept (recent/1 is the one before the latest, and so on), so a backup
// written right after something went wrong doesn't take the good one with it.
constexpr int RECENT_KEEP = 4;

bool backupNow() {
  if (!use()) return false;
  char path[160], a[176], b[176];
  snprintf(path, sizeof path, "%s/backup.bkp", gDir);
  if (exists(path)) {
    snprintf(a, sizeof a, "%s/recent", gDir);
    mkdirs(a);
    snprintf(a, sizeof a, "%s/recent/%d.bkp", gDir, RECENT_KEEP);
    unlink(a);
    for (int i = RECENT_KEEP - 1; i >= 1; i--) {
      snprintf(a, sizeof a, "%s/recent/%d.bkp", gDir, i);
      snprintf(b, sizeof b, "%s/recent/%d.bkp", gDir, i + 1);
      rename(a, b);
    }
    snprintf(a, sizeof a, "%s/recent/1.bkp", gDir);
    rename(path, a);
  }
  if (!writeBackup(path)) return false;
  gBackupCrc = payloadCrc();
  // One a day, named by the real date, or by the game's while the board has no real time yet
  // (the C6 has no clock of its own until Wi-Fi or the phone sets it).
  char day[12];
  int64_t t = hostRealNow();
  if (t < 1700000000) t = hostWorld().now;
  dayOf(t, day, sizeof day);
  if (strcmp(day, "unsynced")) {
    char dir[160], dp[160];
    snprintf(dir, sizeof dir, "%s/daily", gDir);
    mkdirs(dir);
    snprintf(dp, sizeof dp, "%s/%s.bkp", dir, day);
    if (!exists(dp)) { writeBackup(dp); pruneDaily(); }
  }
  return true;
}

// ---- sprite library ---------------------------------------------------------------------------

const char* checkSheet(const char* name, const uint8_t* data, size_t len) {
  Sheet s;
  if (!sprParse(data, len, s)) return "not a valid .spr file";
  return sprWhyNot(name, s);
}

// The header says what the file is; the pixels aren't needed to tell whether it fits the sheet.
const char* checkHeader(const char* sheet, const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return "can't read it";
  uint8_t h[8];
  bool got = fread(h, 1, 8, f) == 8;
  fclose(f);
  if (!got || memcmp(h, "BSPR", 4) || h[4] != 1 || !h[5] || !h[6] || !h[7]) return "not a valid .spr file";
  if (fileSize(path) != 8 + (long)h[5] * h[6] * h[7] * 2) return "the file is the wrong size";
  Sheet s;
  s.w = h[5];
  s.h = h[6];
  s.n = h[7];
  return sprWhyNot(sheet, s);
}

void libPath(char* out, size_t n, const char* sheet, const char* label, const char* ext = "spr") {
  snprintf(out, n, "%s/byteling/sprites/%s/%s.%s", MNT, sheet, label, ext);
}

// installed.txt: "sheet label" lines.
void installedGet(const char* sheet, char* label, size_t n) {
  label[0] = 0;
  char path[160];
  snprintf(path, sizeof path, "%s/installed.txt", gDir);
  FILE* f = fopen(path, "r");
  if (!f) return;
  char line[64], s[24], l[24];
  while (fgets(line, sizeof line, f))
    if (sscanf(line, "%23s %23s", s, l) == 2 && !strcmp(s, sheet)) { strncpy(label, l, n - 1); label[n - 1] = 0; }
  fclose(f);
}

void installedSet(const char* sheet, const char* label) {
  char path[160], tmp[176];
  snprintf(path, sizeof path, "%s/installed.txt", gDir);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  // Read it all first: only one file is open at a time (the C6 mounts with a single slot).
  constexpr size_t KEEP = 1536;
  Tmp<char> keep(KEEP);
  if (!keep) return;
  size_t k = 0;
  char line[64], s[24], l[24];
  keep[0] = 0;
  if (FILE* in = fopen(path, "r")) {
    while (fgets(line, sizeof line, in))
      if (sscanf(line, "%23s %23s", s, l) == 2 && strcmp(s, sheet) && k + 52 < KEEP)
        k += snprintf(keep.p + k, KEEP - k, "%s %s\n", s, l);
    fclose(in);
  }
  FILE* out = fopen(tmp, "w");
  if (!out) return;
  fputs(keep.p, out);
  if (label && *label) fprintf(out, "%s %s\n", sheet, label);
  fclose(out);
  unlink(path);
  rename(tmp, path);
}

const char* libInstall(const char* sheet, const char* label) {
  char path[160];
  libPath(path, sizeof path, sheet, label);
  long sz = fileSize(path);
  if (sz < 0) return "not in the library";
  if (const char* why = checkHeader(sheet, path)) return why;
  FILE* f = fopen(path, "rb");
  if (!f) return "can't read it";
  if (!storeWriteBegin(sheet)) { fclose(f); return "no sprite storage on this board"; }
  uint8_t* buf = (uint8_t*)malloc(4096);
  if (!buf) { fclose(f); return "out of memory"; }
  size_t k;
  while ((k = fread(buf, 1, 4096, f)) > 0) storeWrite(buf, k);
  free(buf);
  fclose(f);
  const char* err = nullptr;
  if (storeWriteEnd(checkSheet, &err) != 200) return err ? err : "it didn't fit";
  installedSet(sheet, label);
  return nullptr;
}

const char* libSave(const char* sheet, const char* label) {
  if (!storeHas(sheet)) return "this board has no custom art for it";
  const Sheet& s = sheetGet(sheet);
  if (!s.custom || !s.px) return "this board has no custom art for it";
  char dir[160], path[160];
  snprintf(dir, sizeof dir, "%s/byteling/sprites/%s", MNT, sheet);
  mkdirs(dir);
  libPath(path, sizeof path, sheet, label);
  FILE* f = fopen(path, "wb");
  if (!f) return "can't write to the card";
  uint8_t h[8] = {'B', 'S', 'P', 'R', 1, s.w, s.h, s.n};
  size_t px = (size_t)s.w * s.h * s.n * 2;
  bool ok = fwrite(h, 1, 8, f) == 8 && fwrite(s.px, 1, px, f) == px;
  ok = fclose(f) == 0 && ok;
  if (!ok) { unlink(path); return "can't write to the card"; }
  installedSet(sheet, label);
  return nullptr;
}

// Uploads (BLE pieces or the web server) go to <label>.tmp, checked before they replace .spr.


bool upBegin(const char* sheet, const char* label) {
  if (gUpFile) { fclose(gUpFile); gUpFile = nullptr; }
  if (!sheetOk(sheet) || !labelOk(label) || !use()) return false;
  char dir[160], path[160];
  snprintf(dir, sizeof dir, "%s/byteling/sprites/%s", MNT, sheet);
  mkdirs(dir);
  libPath(path, sizeof path, sheet, label, "tmp");
  gUpFile = fopen(path, "wb");
  strncpy(gUpSheet, sheet, sizeof gUpSheet - 1);
  strncpy(gUpLabel, label, sizeof gUpLabel - 1);
  gUpLen = 0;
  return gUpFile != nullptr;
}

const char* upEnd(long wantSize, uint32_t wantCrc, bool checkCrc) {
  if (!gUpFile) return "no upload";
  fclose(gUpFile);
  gUpFile = nullptr;
  char tmp[176], path[160];
  libPath(tmp, sizeof tmp, gUpSheet, gUpLabel, "tmp");
  libPath(path, sizeof path, gUpSheet, gUpLabel);
  if (wantSize >= 0 && fileSize(tmp) != wantSize) { unlink(tmp); return "size mismatch"; }
  if (checkCrc) {
    uint32_t crc = 0;
    if (FILE* f = fopen(tmp, "rb")) {
      // apiCrc32 is one-shot; run the same CRC-32 in pieces
      uint8_t buf[256];
      uint32_t c = 0xFFFFFFFFu;
      size_t k;
      while ((k = fread(buf, 1, sizeof buf, f)) > 0)
        for (size_t i = 0; i < k; i++) {
          c ^= buf[i];
          for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
        }
      fclose(f);
      crc = ~c;
    }
    if (crc != wantCrc) { unlink(tmp); return "crc mismatch"; }
  }
  if (const char* why = checkHeader(gUpSheet, tmp)) { unlink(tmp); return why; }
  unlink(path);
  if (rename(tmp, path) != 0) { unlink(tmp); return "can't write to the card"; }
  return nullptr;
}

// ---- API pieces -------------------------------------------------------------------------------

// Up to `max` bytes of whole lines from `path`, starting at `off`.
int sendChunk(Out& o, const char* path, long off) {
  long sz = fileSize(path);
  if (sz < 0) return o.fail("no such file");
  if (off < 0) off = 0;
  size_t want = o.n > 700 ? o.n - 300 : 400;
  if (want > 2400) want = 2400;
  char* buf = (char*)malloc(want + 1);
  if (!buf) return o.fail("out of memory");
  size_t k = 0;
  if (FILE* f = fopen(path, "rb")) {
    fseek(f, off, SEEK_SET);
    k = fread(buf, 1, want, f);
    fclose(f);
  }
  if (off + (long)k < sz) {   // keep whole lines; the next call starts after the last one
    size_t cut = k;
    while (cut && buf[cut - 1] != '\n') cut--;
    if (cut) k = cut;
  }
  o.add("{\"ok\":true,\"size\":%ld,\"data\":\"", sz);
  addEscaped(o, buf, k);
  free(buf);
  long next = off + (long)k;
  o.add("\",\"next\":%ld}", next >= sz ? -1L : next);
  return (int)o.len;
}

void addLife(Out& o, const PastPet& p, bool current) {
  o.add("{\"born\":%lu,\"ended\":%lu,\"ageMin\":%lu,\"generation\":%u,\"end\":\"%s\",\"current\":%d,"
        "\"mistakes\":%u,\"trainings\":%u,\"battles\":%u,\"wins\":%u,\"difficulty\":\"%s\",\"nick\":\"",
        (unsigned long)p.born, (unsigned long)p.ended, (unsigned long)p.ageMin, p.generation,
        current ? "" : historyEndName(p.death), current ? 1 : 0, p.mistakes, p.trainings, p.battles, p.wins,
        difficultyName(p.difficulty));
  addEscaped(o, p.nick, strnlen(p.nick, sizeof p.nick));
  o.add("\",\"forms\":[");
  for (int i = 0; i < p.forms && i < LIFE_FORMS; i++) {
    int sp = p.species[i] < SP_COUNT ? p.species[i] : 0;
    o.add("%s{\"sheet\":\"%s\",\"name\":\"%s\",\"at\":%lu}", i ? "," : "", SPECIES[sp].sheet, SPECIES[sp].name,
          (unsigned long)p.at[i]);
  }
  o.add("]}");
}

int cmdBackups(Out& o) {
  char root[96];
  snprintf(root, sizeof root, "%s/byteling", MNT);
  DIR* d = opendir(root);
  if (!d) return o.add("{\"ok\":true,\"boards\":[]}"), (int)o.len;
  o.add("{\"ok\":true,\"boards\":[");
  int nb = 0;
  while (struct dirent* e = readdir(d)) {
    if (strlen(e->d_name) != 8 || !strcmp(e->d_name, "sprites")) continue;
    char p[160];
    snprintf(p, sizeof p, "%s/%s/backup.bkp", root, e->d_name);
    BackupHdr h;
    if (!readHdr(p, h)) continue;
    char nm[16] = "";
    memcpy(nm, h.pet, sizeof h.pet);
    o.add("%s{\"uid\":\"%s\",\"here\":%d,\"board\":\"%.15s\",\"pet\":\"", nb++ ? "," : "", e->d_name,
          !strcmp(e->d_name, gUid) ? 1 : 0, h.board);
    addEscaped(o, nm, strlen(nm));
    o.add("\",\"species\":\"%s\",\"alive\":%d,\"saved\":%lu,\"files\":[{\"rel\":\"%s/backup.bkp\",\"saved\":%lu}",
          SPECIES[h.species < SP_COUNT ? h.species : 0].name, h.alive, (unsigned long)h.saved, e->d_name,
          (unsigned long)h.saved);
    // the dailies and what restores replaced
    const char* subs[] = {"recent", "daily", ""};
    for (const char* sub : subs) {
      char dir[160];
      snprintf(dir, sizeof dir, "%s/%s%s%s", root, e->d_name, *sub ? "/" : "", sub);
      DIR* dd = opendir(dir);
      if (!dd) continue;
      int nf = 0;
      while (struct dirent* f = readdir(dd)) {
        if (!strstr(f->d_name, ".bkp") || !strcmp(f->d_name, "backup.bkp") || nf >= 20) continue;
        char fp[200];
        snprintf(fp, sizeof fp, "%s/%s", dir, f->d_name);
        BackupHdr fh;
        if (!readHdr(fp, fh)) continue;
        o.add(",{\"rel\":\"%s/%s%s%s\",\"saved\":%lu}", e->d_name, sub, *sub ? "/" : "", f->d_name,
              (unsigned long)fh.saved);
        nf++;
      }
      closedir(dd);
    }
    o.add("]}");
  }
  closedir(d);
  o.add("]}");
  return (int)o.len;
}

int cmdLib(Out& o, long off) {
  char root[96];
  snprintf(root, sizeof root, "%s/byteling/sprites", MNT);
  o.add("{\"ok\":true,\"items\":[");
  long idx = 0;
  int shown = 0;
  bool more = false;
  if (DIR* d = opendir(root)) {
    while (struct dirent* e = readdir(d)) {
      if (!sheetOk(e->d_name)) continue;
      char dir[160];
      snprintf(dir, sizeof dir, "%s/%s", root, e->d_name);
      char inst[24];
      installedGet(e->d_name, inst, sizeof inst);
      bool custom = storeHas(e->d_name);
      DIR* dd = opendir(dir);
      if (!dd) continue;
      while (struct dirent* f = readdir(dd)) {
        const char* dot = strrchr(f->d_name, '.');
        if (!dot || strcmp(dot, ".spr")) continue;
        if (idx++ < off) continue;
        if (shown >= 24) { more = true; continue; }
        char label[24];
        size_t L = dot - f->d_name < 23 ? dot - f->d_name : 23;
        memcpy(label, f->d_name, L);
        label[L] = 0;
        char fp[200];
        snprintf(fp, sizeof fp, "%s/%s", dir, f->d_name);
        o.add("%s{\"sheet\":\"%s\",\"label\":\"%s\",\"size\":%ld,\"installed\":%d}", shown++ ? "," : "", e->d_name,
              label, fileSize(fp), custom && !strcmp(inst, label) ? 1 : 0);
      }
      closedir(dd);
    }
    closedir(d);
  }
  o.add("],\"next\":%ld}", more ? off + shown : -1L);
  return (int)o.len;
}

}  // namespace

// ---- public -----------------------------------------------------------------------------------

bool cardBegin() {
  if (gMounted) return true;
  if (!use()) { Serial.println("card: none"); return false; }
  char p[160];
  snprintf(p, sizeof p, "%s/board.txt", gDir);
  if (!exists(p))
    if (FILE* f = fopen(p, "w")) { fprintf(f, "%s\n", BOARD_ID); fclose(f); }
  uint32_t t = 0, fr = 0;
  cardInfo(t, fr);
  Serial.printf("card: %lu MB, %lu MB free, folder %s\n", (unsigned long)t, (unsigned long)fr, gDir);
  archiveLives();
  return true;
}

void cardEnd() {
  if (!gMounted) return;
  battFlush();
  if (gUpFile) { fclose(gUpFile); gUpFile = nullptr; }
  unmount();
  gMounted = false;
}

void cardRelease() {
  if (gCardLazy && gMounted && !gUpFile) cardEnd();
}

bool cardReady() { return gPresent; }

bool cardInfo(uint32_t& totalMB, uint32_t& freeMB) {
  if (!use()) return false;
  uint64_t total = 0, fr = 0;
  if (esp_vfs_fat_info(MNT, &total, &fr) != ESP_OK) return false;
  totalMB = (uint32_t)(total >> 20);
  freeMB = (uint32_t)(fr >> 20);
  return true;
}

void cardLoop(uint32_t ms, const CardTick& t) {
  if (!gPresent) return;
  if (!gBattAt || ms - gBattAt >= BATT_EVERY_MS) { gBattAt = ms; battRow(t, false); }
  if (gBattLen && ms - gBattFlushAt >= BATT_FLUSH_MS) { gBattFlushAt = ms; battFlush(); }
  int64_t now = hostRealNow();
  if (hostPet().alive && (now - gTimelineAt >= TIMELINE_EVERY_S || now < gTimelineAt)) { gTimelineAt = now; timelineRow(); }
  if (histSig() != gHistSig) { archiveLives(); backupNow(); }
  if (!gBackupCheckAt || ms - gBackupCheckAt >= BACKUP_EVERY_MS) {
    gBackupCheckAt = ms;
    if (payloadCrc() != gBackupCrc) backupNow();
  }
  if (gUpFile && millis() - gUseAt > 60000) {   // a Bluetooth upload that stopped coming
    fclose(gUpFile);
    gUpFile = nullptr;
    char tmp[176];
    libPath(tmp, sizeof tmp, gUpSheet, gUpLabel, "tmp");
    unlink(tmp);
  }
  if (gCardLazy && gMounted && millis() - gUseAt > 10000) cardRelease();
}

void cardBeforeSleep(const CardTick& t) {
  if (!gPresent) return;
  battRow(t, false);
  if (payloadCrc() != gBackupCrc) backupNow();
  cardEnd();
}

void cardSleepWake(const CardTick& t) {
  if (!cardBegin()) return;
  battRow(t, true);
  int64_t now = hostRealNow();
  if (hostPet().alive && (now - gTimelineAt >= TIMELINE_EVERY_S || now < gTimelineAt)) { gTimelineAt = now; timelineRow(); }
  if (histSig() != gHistSig) { archiveLives(); backupNow(); }
  cardEnd();
}

bool cardBackupNow() { return backupNow(); }

int cardBackups(CardBackup* out, int max) {
  if (!use()) return 0;
  char root[96];
  snprintf(root, sizeof root, "%s/byteling", MNT);
  DIR* d = opendir(root);
  if (!d) return 0;
  int n = 0;
  while (struct dirent* e = readdir(d)) {
    if (strlen(e->d_name) != 8 || n >= max) continue;
    char p[160];
    snprintf(p, sizeof p, "%s/%s/backup.bkp", root, e->d_name);
    BackupHdr h;
    if (!readHdr(p, h)) continue;
    CardBackup& b = out[n++];
    snprintf(b.rel, sizeof b.rel, "%s/backup.bkp", e->d_name);
    char nm[13] = "";
    strncpy(nm, h.pet, 12);
    char bd[17] = "";
    strncpy(bd, h.board, 16);
    snprintf(b.label, sizeof b.label, "%.11s (%s)", nm, !strcmp(e->d_name, gUid) ? "HERE" : boardShort(bd));
    for (char* c = b.label; *c; c++) *c = (char)toupper((unsigned char)*c);
    b.saved = h.saved;
  }
  closedir(d);
  for (int i = 1; i < n; i++)   // newest first
    for (int j = i; j > 0 && out[j].saved > out[j - 1].saved; j--) { CardBackup t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return n;
}

bool cardRestore(const char* rel, const char** err) {
  static const char* e;
  if (!err) err = &e;
  if (!relOk(rel)) { *err = "bad path"; return false; }
  if (!use()) { *err = "no card"; return false; }
  char path[160];
  full(path, sizeof path, rel);
  BackupHdr h;
  if (!readHdr(path, h)) { *err = "not a backup"; return false; }
  if (h.petSize != sizeof(Pet) || h.historySize != sizeof(History) || h.settingsSize > sizeof(Settings) + 64) {
    *err = "made by a different firmware";
    return false;
  }
  size_t k = (size_t)h.petSize + h.settingsSize + h.historySize;
  uint8_t* buf = (uint8_t*)malloc(k);
  if (!buf) { *err = "out of memory"; return false; }
  FILE* f = fopen(path, "rb");
  bool ok = f && fseek(f, sizeof h, SEEK_SET) == 0 && fread(buf, 1, k, f) == k;
  if (f) fclose(f);
  if (!ok || apiCrc32(buf, k) != h.crc) { free(buf); *err = "the backup is damaged"; return false; }
  // Off the stack (the loop's is small and FATFS below us needs its share), and not kept after.
  struct Got { Pet pet; History hist; Settings s; };
  Tmp<Got> got;
  if (!got) { free(buf); *err = "out of memory"; return false; }
  Pet& pet = got->pet;
  memcpy(&pet, buf, sizeof pet);
  History& hist = got->hist;
  memcpy(&hist, buf + h.petSize + h.settingsSize, sizeof hist);
  if (!petValid(pet)) { free(buf); *err = "not a valid pet"; return false; }
  // Keep what's here, in case this was the wrong choice.
  char keep[176];
  snprintf(keep, sizeof keep, "%s/replaced-%lu.bkp", gDir, (unsigned long)hostRealNow());
  writeBackup(keep);
  bool here = !strncmp(rel, gUid, 8);
  Settings& s = got->s;
  s = gSettings;
  settingsFromBytes(s, buf + h.petSize, h.settingsSize);
  free(buf);
  if (here) {
    int16_t cal = gSettings.battCal;   // the card may predate a calibration; it's the board's
    gSettings = s;
    gSettings.battCal = cal;
  } else {
    // Another board's pet: bring its name and rules, keep this board's own setup.
    memcpy(gSettings.nick, s.nick, sizeof gSettings.nick);
    gSettings.difficulty = s.difficulty;
    gSettings.mortal = s.mortal;
  }
  hostPet() = pet;
  // It carries on from the moment it was saved: the time since isn't lived through (a restore
  // is usually undoing something), or an older backup would starve on the spot.
  if (hostWorld().now) hostPet().lastTick = hostWorld().now;
  gHistory = hist;
  gHistoryDirty = true;
  hostApplySettings();
  hostPetReplaced();
  hostSaveNow();
  // If this pet's own end was archived (restoring it after it died), take that record back off.
  {
    char lp[160];
    snprintf(lp, sizeof lp, "%s/lives.bin", gDir);
    long sz = fileSize(lp);
    PastPet last;
    bool drop = false;
    if (sz >= (long)sizeof last) {
      if (FILE* f = fopen(lp, "rb")) {
        fseek(f, sz - (long)sizeof last, SEEK_SET);
        drop = fread(&last, sizeof last, 1, f) == 1 && last.born == pet.born && last.generation == pet.generation;
        fclose(f);
      }
    }
    if (drop && pet.alive && truncate(lp, sz - (long)sizeof last) != 0) Serial.println("card: couldn't trim lives.bin");
  }
  gHistSig = histSig();   // its past lives are on the card already (in its own folder)
  backupNow();
  return true;
}

// Brings back a pet that died, as it was at its last timeline row (every 30 min while alive). For
// deaths that weren't fair, like the clock catch-up fixed in 1.3.1: the stats come from that row,
// so whatever happened after it is undone.
bool cardRevive(const char** err) {
  Pet& p = hostPet();
  if (p.alive) { *err = "it's alive"; return false; }
  if (!use()) { *err = "no card"; return false; }
  char path[160];
  snprintf(path, sizeof path, "%s/lives/%lu.csv", gDir, (unsigned long)p.born);
  long sz = fileSize(path);
  if (sz <= 0) { *err = "no timeline for it on the card"; return false; }
  constexpr long TAIL = 1024;
  Tmp<char> tail(TAIL);
  if (!tail) { *err = "out of memory"; return false; }
  long from = sz > TAIL - 1 ? sz - TAIL + 1 : 0;
  size_t k = 0;
  if (FILE* f = fopen(path, "rb")) {
    fseek(f, from, SEEK_SET);
    k = fread(tail.p, 1, TAIL - 1, f);
    fclose(f);
  }
  tail[k] = 0;
  while (k && (tail[k - 1] == '\n' || tail[k - 1] == '\r')) tail[--k] = 0;
  char* row = strrchr(tail.p, '\n');
  row = row ? row + 1 : tail.p;
  long long t;
  unsigned long age;
  char sp[24];
  unsigned w, hu, st, en, mi, tr, ba, wi, po, si, in, as;
  int ef, pw;
  if (sscanf(row, "%lld,%lu,%23[^,],%u,%u,%u,%u,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u", &t, &age, sp, &w, &hu, &st, &en, &ef, &pw,
             &mi, &tr, &ba, &wi, &po, &si, &in, &as) != 17) {
    *err = "its timeline has no rows yet";
    return false;
  }
  if (strcmp(sp, SPECIES[p.species].sheet) || age > p.ageMin) { *err = "its timeline doesn't match it"; return false; }
  uint32_t lost = p.ageMin - (uint32_t)age;
  p.ageMin = (uint32_t)age;
  p.stageMin = p.stageMin > lost ? p.stageMin - lost : 0;
  p.weight = (uint16_t)w;
  p.hunger = (uint8_t)hu;
  p.strength = (uint8_t)st;
  p.energy = (uint8_t)en;
  int extra = (int)p.totalMistakes - (int)mi;   // mistakes made after that row
  p.mistakes = (uint8_t)((int)p.mistakes - extra > 0 ? (int)p.mistakes - extra : 0);
  p.totalMistakes = (uint16_t)mi;
  p.poop = (uint8_t)po;
  p.sick = (uint8_t)si;
  p.injured = (uint8_t)in;
  p.asleep = (uint8_t)as;
  p.neglectMin = p.sickMin = 0;
  p.hungerCall = p.strengthCall = p.lightsCall = 0;
  p.alive = 1;
  p.death = 0;
  if (hostWorld().now) p.lastTick = hostWorld().now;
  // Take its end back out of the past lives (on the board, and on the card if it got there).
  if (historyValid(gHistory) && gHistory.count && gHistory.past[0].born == p.born &&
      gHistory.past[0].generation == p.generation) {
    memmove(&gHistory.past[0], &gHistory.past[1], sizeof(PastPet) * (HISTORY_MAX - 1));
    memset(&gHistory.past[HISTORY_MAX - 1], 0, sizeof(PastPet));
    gHistory.count--;
  }
  memset(&gHistory.cur, 0, sizeof gHistory.cur);
  historyAdopt(p);
  gHistoryDirty = true;
  char lp[160];
  snprintf(lp, sizeof lp, "%s/lives.bin", gDir);
  long lsz = fileSize(lp);
  if (lsz >= (long)sizeof(PastPet)) {
    PastPet last;
    bool drop = false;
    if (FILE* f = fopen(lp, "rb")) {
      fseek(f, lsz - (long)sizeof last, SEEK_SET);
      drop = fread(&last, sizeof last, 1, f) == 1 && last.born == p.born && last.generation == p.generation;
      fclose(f);
    }
    if (drop && truncate(lp, lsz - (long)sizeof last) != 0) Serial.println("card: couldn't trim lives.bin");
  }
  gHistSig = histSig();
  hostPetReplaced();
  hostSaveNow();
  backupNow();
  Serial.printf("card: revived from its timeline at age %lu min\n", age);
  return true;
}

bool cardFreshOffer() {
  CardBackup b[1];
  return cardBackups(b, 1) > 0;
}

void* cardOpen(const char* rel, const char* mode) {
  if (!relOk(rel) || !use()) return nullptr;
  char path[160];
  full(path, sizeof path, rel);
  return fopen(path, mode);
}

bool cardLibUploadBegin(const char* sheet, const char* label) { return upBegin(sheet, label); }
void cardLibUploadWrite(const uint8_t* p, size_t n) {
  if (gUpFile && fwrite(p, 1, n, gUpFile) == n) gUpLen += n;
}
const char* cardLibUploadEnd() { return upEnd(-1, 0, false); }

int cardCommand(const char* cmd, const char* arg, char* buf, size_t n) {
  Out o(buf, n);
  auto needCard = [&]() { return use(); };

  if (!strcmp(cmd, "card")) {
    uint32_t t = 0, fr = 0;
    cardInfo(t, fr);   // mounts if it can (a card put in since)
    o.add("{\"ok\":true,\"card\":%d,\"totalMB\":%lu,\"freeMB\":%lu,\"uid\":\"%s\",\"err\":\"%s\"}",
          gPresent ? 1 : 0, (unsigned long)t, (unsigned long)fr, gUid, gPresent ? "" : gMountErr);
    return (int)o.len;
  }
  if (!strcmp(cmd, "backup")) {
    if (!needCard()) return o.fail("no card");
    return backupNow() ? o.ok() : o.fail("can't write to the card");
  }
  if (!strcmp(cmd, "backups")) {
    if (!needCard()) return o.fail("no card");
    return cmdBackups(o);
  }
  if (!strcmp(cmd, "restore")) {
    if (!needCard()) return o.fail("no card");
    const char* err = nullptr;
    return cardRestore(arg, &err) ? o.ok() : o.fail(err);
  }
  if (!strcmp(cmd, "revive")) {    // a dead pet, back as it was at its last timeline row
    const char* err = nullptr;
    if (!cardRevive(&err)) return o.fail(err);
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "battdays")) {   // battdays: this board's days with a log, newest first
    if (!needCard()) return o.fail("no card");
    battFlush();
    char dir[160];
    snprintf(dir, sizeof dir, "%s/batt", gDir);
    Tmp<Day12> days(90);
    if (!days) return o.fail("out of memory");
    int k = 0;
    if (DIR* d = opendir(dir)) {
      while (struct dirent* e = readdir(d))
        if (k < 90 && strstr(e->d_name, ".csv") && strlen(e->d_name) < 16) {
          strncpy(days[k], e->d_name, 11);
          days[k][11] = 0;
          if (char* dot = strchr(days[k], '.')) *dot = 0;
          k++;
        }
      closedir(d);
    }
    qsort(days.p, k, sizeof(Day12), [](const void* a, const void* b) { return -strcmp((const char*)a, (const char*)b); });
    o.add("{\"ok\":true,\"days\":[");
    for (int i = 0; i < k; i++) o.add("%s\"%s\"", i ? "," : "", days[i]);
    o.add("]}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "battlog")) {    // battlog <day> [offset]
    if (!needCard()) return o.fail("no card");
    char day[16] = "";
    long off = 0;
    if (sscanf(arg, "%15s %ld", day, &off) < 1 || !relOk(day)) return o.fail("battlog <day> [offset]");
    battFlush();
    char path[160];
    snprintf(path, sizeof path, "%s/batt/%s.csv", gDir, day);
    return sendChunk(o, path, off);
  }
  if (!strcmp(cmd, "lives")) {      // lives [offset]: newest first, the one alive now at offset 0
    if (!needCard()) return o.fail("no card");
    long off = atol(arg);
    char path[160];
    snprintf(path, sizeof path, "%s/lives.bin", gDir);
    long total = fileSize(path);
    total = total > 0 ? total / (long)sizeof(PastPet) : 0;
    o.add("{\"ok\":true,\"total\":%ld,\"lives\":[", total);
    int shown = 0;
    if (off == 0 && historyValid(gHistory) && gHistory.cur.generation && hostPet().alive) {
      PastPet c = gHistory.cur;
      c.ageMin = hostPet().ageMin;
      addLife(o, c, true);
      shown++;
    }
    long i = off;
    if (FILE* f = fopen(path, "rb")) {
      for (; i < total && shown < 6; i++) {
        PastPet p;
        fseek(f, (total - 1 - i) * (long)sizeof(PastPet), SEEK_SET);
        if (fread(&p, sizeof p, 1, f) != 1) break;
        if (shown++) o.add(",");
        addLife(o, p, false);
      }
      fclose(f);
    }
    o.add("],\"next\":%ld}", i < total ? i : -1L);
    return (int)o.len;
  }
  if (!strcmp(cmd, "timeline")) {   // timeline <born> [offset]
    if (!needCard()) return o.fail("no card");
    unsigned long born = 0;
    long off = 0;
    if (sscanf(arg, "%lu %ld", &born, &off) < 1) return o.fail("timeline <born> [offset]");
    char path[160];
    snprintf(path, sizeof path, "%s/lives/%lu.csv", gDir, born);
    return sendChunk(o, path, off);
  }
  if (!strcmp(cmd, "lib")) {        // lib [offset]: the sprite library
    if (!needCard()) return o.fail("no card");
    return cmdLib(o, atol(arg));
  }
  char sheet[24] = "", label[24] = "";
  int got = sscanf(arg, "%23s %23s", sheet, label);
  if (!strcmp(cmd, "librevert")) {  // back to the built-in art
    if (got < 1 || !sheetOk(sheet)) return o.fail("unknown sheet");
    storeDelete(sheet);
    sheetForget(sheet);
    if (use()) installedSet(sheet, nullptr);
    return o.ok();
  }
  if (!strcmp(cmd, "libinstall") || !strcmp(cmd, "libsave") || !strcmp(cmd, "libdel")) {
    if (!needCard()) return o.fail("no card");
    if (got < 2 || !sheetOk(sheet) || !labelOk(label)) return o.fail("<sheet> <label: a-z 0-9 _ -, up to 16>");
    const char* why = nullptr;
    if (!strcmp(cmd, "libinstall")) why = libInstall(sheet, label);
    else if (!strcmp(cmd, "libsave")) why = libSave(sheet, label);
    else {
      char path[160], inst[24];
      libPath(path, sizeof path, sheet, label);
      if (unlink(path) != 0) why = "not in the library";
      installedGet(sheet, inst, sizeof inst);
      if (!why && !strcmp(inst, label)) installedSet(sheet, nullptr);
    }
    return why ? o.fail(why) : o.ok();
  }
  if (!strcmp(cmd, "libput")) {     // libput <sheet> <label> <offset> <base64>
    if (!needCard()) return o.fail("no card");
    char s[24], l[24];
    long off;
    int used = 0;
    if (sscanf(arg, "%23s %23s %ld %n", s, l, &off, &used) < 3 || !used) return o.fail("libput <sheet> <label> <offset> <b64>");
    if (off == 0 && !upBegin(s, l)) return o.fail("bad sheet or label");
    if (!gUpFile || strcmp(s, gUpSheet) || strcmp(l, gUpLabel)) return o.fail("start at offset 0");
    if (off != gUpLen) return o.fail("out of order");
    uint8_t data[200];
    int k = apiB64Decode(arg + used, data, sizeof data);
    if (k <= 0) return o.fail("bad data");
    cardLibUploadWrite(data, k);
    o.add("{\"ok\":true,\"next\":%ld}", gUpLen);
    return (int)o.len;
  }
  if (!strcmp(cmd, "libcommit")) {  // libcommit <sheet> <label> <size> <crc>
    char s[24], l[24];
    long size;
    unsigned long crc;
    if (sscanf(arg, "%23s %23s %ld %lu", s, l, &size, &crc) < 4) return o.fail("libcommit <sheet> <label> <size> <crc>");
    if (!gUpFile || strcmp(s, gUpSheet) || strcmp(l, gUpLabel)) return o.fail("nothing uploaded");
    const char* why = upEnd(size, (uint32_t)crc, true);
    return why ? o.fail(why) : o.ok();
  }
  return -1;
}
