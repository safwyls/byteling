// Desktop test for card.cpp: a temp folder stands in for the SD card (built with CARD_HOST_TEST).
// Backups and restores, the battery log, past lives and their timeline, the sprite library, and
// the API commands the app uses.
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <map>
#include <string>
#include <vector>
#include "api.h"
#include "card.h"
#include "history.h"
#include "host.h"
#include "pet.h"
#include "species.h"
#include "sprites.h"
#include "sprstore.h"

static const char* ROOT = CARD_MNT;
static int fails = 0;
#define CHECK(c, ...) do { if (c) printf("ok   " __VA_ARGS__); else { printf("FAIL " __VA_ARGS__); fails++; } printf("\n"); } while (0)

// ---- what card.cpp expects from main.cpp ----
Pet gPet;
World gWorld;

static int64_t gNow = 1796400000;   // 2026-12-04
int64_t hostRealNow() { return gNow; }
void hostSaveNow() {}
Pet& hostPet() { return gPet; }
const World& hostWorld() { return gWorld; }
void hostApplySettings() {}
static int replaced = 0;
void hostPetReplaced() { replaced++; }
void hostSave() {}
bool gMountOk = true;
uint32_t hostTestMs = 1;
static int mounts = 0;
bool hostTestMount() {
  if (!gMountOk) return false;
  mounts++;
  mkdir(ROOT, 0775);
  return true;
}

// ---- api.cpp's helpers (the same code) ----
uint32_t apiCrc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
size_t apiB64Encode(const uint8_t* in, size_t n, char* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    if (o + 4 >= cap) break;
    out[o++] = B64[v >> 18 & 63];
    out[o++] = B64[v >> 12 & 63];
    out[o++] = i + 1 < n ? B64[v >> 6 & 63] : '=';
    out[o++] = i + 2 < n ? B64[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}
int apiB64Decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (; *in && *in != '='; in++) {
    const char* p = strchr(B64, *in);
    if (!p) return -1;
    acc = acc << 6 | (uint32_t)(p - B64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return -1;
      out[o++] = (uint8_t)(acc >> bits);
    }
  }
  return (int)o;
}

// ---- sprite storage: in memory ----
static std::map<std::string, std::vector<uint8_t>> store;
static std::string upName;
static std::vector<uint8_t> up;
bool storeBegin() { return true; }
bool storeHas(const char* n) { return store.count(n) > 0; }
bool storeDelete(const char* n) { return store.erase(n) > 0; }
size_t storeFree() { return 1 << 20; }
bool storeWriteBegin(const char* n) { upName = n; up.clear(); return true; }
void storeWrite(const uint8_t* p, size_t n) { up.insert(up.end(), p, p + n); }
int storeWriteEnd(StoreCheck check, const char** err) {
  if (const char* why = check ? check(upName.c_str(), up.data(), up.size()) : nullptr) { *err = why; return 400; }
  store[upName] = up;
  sheetForget(upName.c_str());
  return 200;
}
bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  auto it = store.find(name);
  if (it == store.end()) return false;
  *data = (uint8_t*)malloc(it->second.size());
  memcpy(*data, it->second.data(), it->second.size());
  *len = it->second.size();
  return true;
}

// ---- helpers ----
static std::string cmd(const char* line) {
  static char buf[4096];
  char c[16] = "", a[240] = "";
  sscanf(line, "%15s %239[^\n]", c, a);
  int n = cardCommand(c, a, buf, sizeof buf);
  return n < 0 ? std::string("(not ours)") : std::string(buf, n);
}
static int sys(const std::string& c) { return system(c.c_str()); }
static bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }
static long fsize(const std::string& p) { struct stat st; return stat(p.c_str(), &st) ? -1 : (long)st.st_size; }
static std::string dir() { return std::string(ROOT) + "/byteling/a1b2c3d4"; }

// A creature sheet that fits `name` (built-in dims), filled with one colour.
static std::vector<uint8_t> makeSpr(const char* name, uint16_t colour) {
  int w, h, n;
  builtinDims(name, w, h, n);
  std::vector<uint8_t> v(8 + (size_t)w * h * n * 2);
  uint8_t hdr[8] = {'B', 'S', 'P', 'R', 1, (uint8_t)w, (uint8_t)h, (uint8_t)n};
  memcpy(v.data(), hdr, 8);
  for (size_t i = 8; i + 1 < v.size(); i += 2) { v[i] = colour & 0xFF; v[i + 1] = colour >> 8; }
  return v;
}

int main() {
  sys(std::string("rm -rf ") + ROOT);
  settingsDefaults(gSettings);
  gWorld.now = (uint32_t)gNow;
  gWorld.tz = -8 * 3600;
  petNew(gPet, (uint32_t)gNow, 1, 1234);
  historyAdopt(gPet);

  // no card
  gMountOk = false;
  CHECK(!cardBegin(), "no card: doesn't mount");
  CHECK(has(cmd("card"), "\"card\":0"), "card says none");
  CHECK(has(cmd("backup"), "no card"), "backup without a card");
  gMountOk = true;
  CHECK(cardBegin(), "mounts");
  CHECK(fsize(dir() + "/board.txt") > 0, "board.txt written");
  CHECK(has(cmd("card"), "\"card\":1") && has(cmd("card"), "a1b2c3d4"), "card: %s", cmd("card").c_str());
  CHECK(cmd("nonsense") == "(not ours)", "other commands pass through");

  // the battery log and the first backup come due on the first loop
  CardTick t = {3.95f, 74, false, false, true};
  cardLoop(1000, t);
  CHECK(fsize(dir() + "/backup.bkp") > 0, "first backup");
  CHECK(fsize(dir() + "/daily/20261204.bkp") > 0, "today's daily (local date, UTC-8)");
  cmd("backup");
  CHECK(fsize(dir() + "/recent/1.bkp") > 0, "the backup before the latest is kept");
  for (int i = 0; i < 6; i++) cmd("backup");
  CHECK(fsize(dir() + "/recent/4.bkp") > 0 && fsize(dir() + "/recent/5.bkp") < 0, "four recent ones, no more");
  gNow += 60; cardLoop(61000, {3.94f, 73, true, false, true});
  gNow += 60; cardLoop(121000, {4.02f, 80, true, false, false});
  std::string days = cmd("battdays");
  CHECK(has(days, "\"20261204\""), "battdays: %s", days.c_str());
  std::string log = cmd("battlog 20261204");
  CHECK(has(log, "time,mv,pct,flags") && has(log, ",3950,74,4") && has(log, ",4020,80,1") && has(log, "\"next\":-1"),
        "battlog rows: %s", log.c_str());
  CHECK(has(cmd("battlog ../x"), "\"ok\":false"), "battlog won't leave its folder");

  // a timeline row was written for the live pet
  char tl[64];
  snprintf(tl, sizeof tl, "timeline %lu", (unsigned long)gPet.born);
  std::string tlr = cmd(tl);
  CHECK(has(tlr, "age_min,species") && has(tlr, ",egg,"), "timeline: %.120s", tlr.c_str());

  // a life ends: archived and backed up
  PastPet first = {};
  gPet.alive = 0;
  gPet.death = 1;
  historyEnded(gPet, 1);
  first = gHistory.past[0];
  gNow += 60;
  cardLoop(181000, t);
  CHECK(fsize(dir() + "/lives.bin") == (long)sizeof(PastPet), "the life went to lives.bin");
  // a second life, ended too, then the list
  petNew(gPet, (uint32_t)gNow, 2, 99);
  gSettings.nick[0] = 0;
  gPet.alive = 0;
  historyEnded(gPet, 2);
  cardLoop(182000, t);
  cardLoop(183000, t);   // no change: no duplicate
  CHECK(fsize(dir() + "/lives.bin") == 2 * (long)sizeof(PastPet), "two lives, no duplicates");
  std::string lives = cmd("lives");
  CHECK(has(lives, "\"total\":2") && has(lives, "\"generation\":2") && has(lives, "\"forms\":["), "lives: %.160s",
        lives.c_str());
  CHECK(lives.find("\"generation\":2") < lives.find("\"generation\":1"), "newest first");

  // a remount doesn't archive them again
  cardEnd();
  cardBegin();
  CHECK(fsize(dir() + "/lives.bin") == 2 * (long)sizeof(PastPet), "remount: still two");

  // backups and restore
  petNew(gPet, (uint32_t)gNow, 3, 7);
  strcpy(gSettings.nick, "BYTE");
  gSettings.flip = 1;
  CHECK(has(cmd("backup"), "\"ok\":true"), "backup now");
  uint32_t savedSeed = gPet.seed;
  std::string bl = cmd("backups");
  CHECK(has(bl, "\"here\":1") && has(bl, "\"pet\":\"BYTE\"") && has(bl, "a1b2c3d4/backup.bkp"), "backups: %.200s",
        bl.c_str());
  // another board's folder (a copy of ours under another id)
  std::string other = std::string(ROOT) + "/byteling/0badf00d";
  mkdir(other.c_str(), 0775);
  sys("cp " + dir() + "/backup.bkp " + other + "/backup.bkp");
  CardBackup list[6];
  int nb = cardBackups(list, 6);
  CHECK(nb == 2, "two boards' backups listed (%d)", nb);
  bool sawHere = false, sawOther = false;
  for (int i = 0; i < nb; i++) {
    if (has(list[i].label, "(HERE)")) sawHere = true;
    if (has(list[i].label, "(S3)")) sawOther = true;
  }
  CHECK(sawHere && sawOther, "labels: %s / %s", list[0].label, nb > 1 ? list[1].label : "");

  // wreck the pet, restore ours: everything back, incl. settings; the replaced one kept
  petNew(gPet, (uint32_t)gNow, 9, 555);
  strcpy(gSettings.nick, "OTHER");
  gSettings.flip = 0;
  gSettings.battCal = 321;
  std::string r = cmd("restore a1b2c3d4/backup.bkp");
  CHECK(has(r, "\"ok\":true"), "restore: %s", r.c_str());
  CHECK(gPet.seed == savedSeed && gPet.generation == 3, "the pet came back");
  CHECK(!strcmp(gSettings.nick, "BYTE") && gSettings.flip == 1, "its settings came back (same board)");
  CHECK(gSettings.battCal == 321, "but not the battery calibration");
  CHECK(replaced == 1, "the host was told");
  bool kept = false;
  if (DIR* d = opendir(dir().c_str())) {
    while (struct dirent* e = readdir(d)) if (!strncmp(e->d_name, "replaced-", 9)) kept = true;
    closedir(d);
  }
  CHECK(kept, "the replaced pet was kept on the card");
  // from another board: the pet and its name, not that board's screen settings
  gSettings.flip = 0;
  r = cmd("restore 0badf00d/backup.bkp");
  CHECK(has(r, "\"ok\":true") && gSettings.flip == 0 && !strcmp(gSettings.nick, "BYTE"), "another board's pet: %s",
        r.c_str());
  CHECK(has(cmd("restore ../../etc/passwd"), "bad path"), "restore won't leave /byteling");
  // a damaged backup is refused
  {
    std::string p = other + "/backup.bkp";
    FILE* f = fopen(p.c_str(), "r+b");
    fseek(f, 100, SEEK_SET);
    fputc(0x5A, f);
    fclose(f);
    r = cmd("restore 0badf00d/backup.bkp");
    CHECK(has(r, "damaged"), "damaged: %s", r.c_str());
  }

  // the sprite library: upload over BLE pieces, install, save, delete, revert
  std::vector<uint8_t> spr = makeSpr("mote", 0x07E0);
  uint32_t crc = apiCrc32(spr.data(), spr.size());
  bool sent = true;
  for (size_t off = 0; off < spr.size(); off += 128) {
    size_t k = spr.size() - off < 128 ? spr.size() - off : 128;
    char b64[200];
    apiB64Encode(spr.data() + off, k, b64, sizeof b64);
    char line[300];
    snprintf(line, sizeof line, "libput mote green %zu %s", off, b64);
    std::string rr = cmd(line);
    if (!has(rr, "\"ok\":true")) { sent = false; printf("     %s -> %s\n", line, rr.c_str()); break; }
  }
  CHECK(sent, "libput pieces (%zu bytes)", spr.size());
  char commit[96];
  snprintf(commit, sizeof commit, "libcommit mote green %zu %u", spr.size(), crc);
  r = cmd(commit);
  CHECK(has(r, "\"ok\":true"), "libcommit: %s", r.c_str());
  CHECK(fsize(std::string(ROOT) + "/byteling/sprites/mote/green.spr") == (long)spr.size(), "in the library");
  // a bad crc, and art that doesn't fit the sheet
  cmd("libput mote bad 0 QUJD");
  CHECK(has(cmd("libcommit mote bad 3 1"), "crc mismatch"), "bad crc refused");
  std::vector<uint8_t> wrong = makeSpr("egg", 1);   // egg-sized art...
  {
    std::string p = std::string(ROOT) + "/byteling/sprites/glytch";
    mkdir(p.c_str(), 0775);
    FILE* f = fopen((p + "/wrong.spr").c_str(), "wb");
    fwrite(wrong.data(), 1, wrong.size(), f);
    fclose(f);
  }
  r = cmd("libinstall glytch wrong");
  int ew, eh, en, gw, gh, gn;
  builtinDims("egg", ew, eh, en);
  builtinDims("glytch", gw, gh, gn);
  if (en != gn || ew != gw) CHECK(has(r, "\"ok\":false"), "...on another sheet: %s", r.c_str());
  r = cmd("libinstall mote green");
  CHECK(has(r, "\"ok\":true") && storeHas("mote"), "install: %s", r.c_str());
  std::string lib = cmd("lib");
  CHECK(has(lib, "\"sheet\":\"mote\",\"label\":\"green\"") && has(lib, "\"installed\":1"), "lib: %.200s", lib.c_str());
  r = cmd("libsave mote copy");
  CHECK(has(r, "\"ok\":true") && fsize(std::string(ROOT) + "/byteling/sprites/mote/copy.spr") == (long)spr.size(),
        "save the installed art: %s", r.c_str());
  lib = cmd("lib");
  CHECK(has(lib, "\"label\":\"copy\",\"size\":") && has(lib, ("\"label\":\"copy\",\"size\":" + std::to_string(spr.size()) + ",\"installed\":1").c_str()),
        "the saved copy is the installed one now");
  CHECK(has(cmd("libdel mote green"), "\"ok\":true"), "delete");
  CHECK(has(cmd("librevert mote"), "\"ok\":true") && !storeHas("mote"), "revert to built-in art");
  CHECK(has(cmd("libinstall mote ../x"), "\"ok\":false"), "labels are checked");
  CHECK(has(cmd("libinstall nosuch x"), "\"ok\":false"), "sheets are checked");

  // web upload path
  CHECK(cardLibUploadBegin("mote", "web"), "web upload begins");
  cardLibUploadWrite(spr.data(), spr.size());
  const char* why = cardLibUploadEnd();
  CHECK(!why, "web upload kept (%s)", why ? why : "");

  // sleep: a row marked asleep, then unmounted
  cardBeforeSleep(t);
  int ms0 = mounts;
  cardBegin();
  CHECK(mounts == ms0 + 1, "unmounted before sleep");
  cardEnd();
  gNow += 600;
  cardSleepWake({3.90f, 70, false, false, false});
  ms0 = mounts;
  cardBegin();
  CHECK(mounts == ms0 + 1, "a timer wake leaves it unmounted");
  log = cmd("battlog 20261204");
  CHECK(has(log, ",3900,70,8"), "the asleep row");

  // restoring a backup older than now: it carries on from then, and a death it had is taken back
  {
    cardBegin();
    petNew(gPet, (uint32_t)gNow, 12, 4242);
    historyAdopt(gPet);
    gWorld.now = (uint32_t)gNow;
    cmd("backup");
    sys("cp " + dir() + "/backup.bkp " + dir() + "/keep.bkp");
    gNow += 3 * 86400;                    // three days later...
    gWorld.now = (uint32_t)gNow;
    gPet.alive = 0;
    historyEnded(gPet, 1);                // ...it died, and that went to the card
    cardLoop(900000, t);
    long before = fsize(dir() + "/lives.bin");
    std::string rr = cmd("restore a1b2c3d4/keep.bkp");
    CHECK(has(rr, "\"ok\":true") && gPet.alive && gPet.generation == 12, "restored the living pet: %s", rr.c_str());
    CHECK(gPet.lastTick == (uint32_t)gNow, "it carries on from now, not three days back");
    CHECK(fsize(dir() + "/lives.bin") == before - (long)sizeof(PastPet), "its death record came off lives.bin");
  }

  // revive: a death after the last timeline row is undone from that row
  {
    cardBegin();
    petNew(gPet, (uint32_t)gNow, 20, 777);
    historyAdopt(gPet);
    gPet.ageMin = 2880; gPet.stageMin = 900; gPet.hunger = 4; gPet.strength = 3; gPet.weight = 42;
    gPet.totalMistakes = 1; gPet.mistakes = 1;
    gNow += 3600;
    cardLoop(1200000, t);                 // a timeline row: age 2880, 1 mistake
    int hc = gHistory.count;
    long lb = fsize(dir() + "/lives.bin");
    // the catch-up: a week, starved, 10 more mistakes, dead
    gPet.ageMin += 7000; gPet.stageMin += 7000; gPet.hunger = 0; gPet.strength = 0; gPet.weight = 30;
    gPet.totalMistakes += 10; gPet.mistakes += 10; gPet.alive = 0; gPet.death = 1;
    historyEnded(gPet, 1);
    cardLoop(1210000, t);
    CHECK(gHistory.count == hc + 1 && fsize(dir() + "/lives.bin") == lb + (long)sizeof(PastPet), "its death was recorded");
    std::string rr = cmd("revive");
    CHECK(has(rr, "\"ok\":true"), "revive: %s", rr.c_str());
    CHECK(gPet.alive && gPet.ageMin == 2880 && gPet.stageMin == 900 && gPet.hunger == 4 && gPet.strength == 3 &&
          gPet.weight == 42 && gPet.totalMistakes == 1 && gPet.mistakes == 1,
          "back as it was: age %u stage %u hunger %u mistakes %u/%u", gPet.ageMin, gPet.stageMin, gPet.hunger,
          gPet.mistakes, gPet.totalMistakes);
    CHECK(gPet.lastTick == gWorld.now, "and carries on from now");
    CHECK(gHistory.count == hc && gHistory.cur.generation == 20, "its end is out of past pets");
    CHECK(fsize(dir() + "/lives.bin") == lb, "and off the card");
    CHECK(has(cmd("revive"), "alive"), "can't revive a living pet");
  }

  // the C6 way: mounted only while in use
  gCardLazy = true;
  cardEnd();
  int m0 = mounts;
  CHECK(has(cmd("card"), "\"card\":1") && mounts == m0 + 1, "lazy: mounts to answer");
  cardLoop(hostTestMs, t);                 // whatever is due
  hostTestMs += 11000;
  cardLoop(hostTestMs, t);                 // then idle 11 s: lets go
  int m1 = mounts;
  CHECK(has(cmd("battlog 20261204"), "\"ok\":true") && mounts == m1 + 1, "lazy: mounts again for the next command");
  cmd("lives");
  CHECK(mounts == m1 + 1, "lazy: stays mounted while in use");
  hostTestMs += 11000;
  cardLoop(hostTestMs, t);
  CHECK(cardReady(), "lazy: still counts as present when let go");
  gCardLazy = false;
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails ? 1 : 0;
}
