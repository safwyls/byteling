// The microSD card (S3 and C6 boards): pet backups, a battery log, every past life with a stat
// timeline, and a library of sprite sheets.
//
// Layout, shared by every board that sees the card (each keeps its own folder by board id, so one
// card can move between boards):
//   /byteling/<uid>/board.txt            which board this folder belongs to
//   /byteling/<uid>/backup.bkp           the latest backup (pet, settings, past pets)
//   /byteling/<uid>/daily/YYYYMMDD.bkp   one a day, the last 14 kept
//   /byteling/<uid>/replaced-<t>.bkp     the pet a restore replaced
//   /byteling/<uid>/batt/YYYYMMDD.csv    battery: time,mv,pct,flags (1 charging, 2 full, 4 screen, 8 asleep)
//   /byteling/<uid>/lives.bin            every ended life (PastPet records, oldest first)
//   /byteling/<uid>/lives/<born>.csv     a stat row every 30 min for each life
//   /byteling/<uid>/installed.txt        which library sprite is installed for each sheet
//   /byteling/sprites/<sheet>/<label>.spr   the sprite library (any board can install from it)
//
// C6: SPI mode on the display's bus (GPIO1 CLK, 2 MOSI, 3 MISO, 4 CS). S3: SD_MMC, 4-bit.
// The card stays powered (there's no switch), so it's only mounted while the board is awake.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct CardTick {
  float volts;            // calibrated battery reading
  int pct;                // -1 unknown
  bool charging, full, screen;
};

bool cardBegin();                 // mount (again); false if there's no card
void cardEnd();                   // flush and unmount
extern bool gCardLazy;            // mount only while in use (the C6, for RAM)
void cardRelease();               // C6: unmount now if nothing needs it (frees RAM for the radios)
bool cardReady();
bool cardInfo(uint32_t& totalMB, uint32_t& freeMB);
void cardLoop(uint32_t ms, const CardTick& t);   // logging, archiving and backups as they come due
void cardBeforeSleep(const CardTick& t);         // a last row and backup, then unmount
void cardSleepWake(const CardTick& t);           // a timer wake while asleep: mount, log, unmount

// Backups. A restore replaces the pet (and, from this board's own folder, its settings too).
bool cardBackupNow();
struct CardBackup {
  char rel[48];           // under /byteling, e.g. "1a2b3c4d/backup.bkp"
  char label[24];         // for the device's menu: "NAME (C6)"
  uint32_t saved;
};
int cardBackups(CardBackup* out, int max);       // the latest from each board's folder, newest first
bool cardRestore(const char* rel, const char** err);
bool cardFreshOffer();
bool cardRevive(const char** err);               // a dead pet back as at its last timeline row                           // a backup to offer at boot (no pet was saved)

// The API (api.cpp hands commands it doesn't know to this): card, backup, backups, restore,
// battdays, battlog, lives, timeline, lib, libinstall, libsave, libdel, librevert, libput,
// libcommit. Returns -1 when `cmd` isn't one of these.
int cardCommand(const char* cmd, const char* arg, char* buf, size_t n);

// For the web server: a file under /byteling to stream, and library uploads.
void* cardOpen(const char* rel, const char* mode);      // FILE*, or nullptr
bool cardLibUploadBegin(const char* sheet, const char* label);
void cardLibUploadWrite(const uint8_t* p, size_t n);
const char* cardLibUploadEnd();                         // nullptr = kept, else why not
