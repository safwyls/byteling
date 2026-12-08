// What the UI needs from the board (clock, weather, radios), and what it asks the board
// to do. The device implements these in main.cpp/net.cpp/link.cpp; the desktop test
// harness implements them with stubs.
#pragma once
#include <stdint.h>
#include "battle.h"
#include <stddef.h>
#include "pet.h"

struct Settings {
  uint32_t magic;
  uint8_t speed;        // game clock multiplier: 1, 10 or 60
  uint8_t sleepMin;     // deep sleep after this many idle minutes (0 = never)
  uint8_t bright;       // backlight 20..255
  uint8_t flip;         // screen rotated 180 degrees
  uint8_t mortal;       // pets can die
  uint8_t weatherFx;    // real weather affects care rates
  uint8_t loraBand;     // unused (the retired e-ink board's LoRa band); kept so saved settings line up
  uint8_t sound;        // speaker (AMOLED-1.8, app): 0 off, 1 quiet, 2 medium, 3 loud
  int32_t tzManual;     // seconds east of UTC, used until the weather service gives one
  float lat, lon;       // 0,0 = find from IP address
  char ssid[33];
  char pass[65];
  char webhook[128];    // POST pet JSON here every 15 min and on events (empty = off)
  char nick[12];        // pet nickname (empty = species name)
  uint8_t tempF;        // show temperatures in Fahrenheit (sits in what was padding: saves stay valid)
  uint8_t difficulty;   // Difficulty (pet.h); 0 = Normal, also padding before, so old saves read Normal
  // ---- 264 bytes up to here. Fields below are new: older saves are shorter and get defaults.
  uint8_t bootScreen;   // touch boards: BOOT turns the screen on/off (and does nothing else)
  uint8_t tiltOff;      // touch boards: tilting doesn't move the cursor (0 = it does, as without touch)
  int16_t battCal;      // this board's battery reading correction, in 0.01% (the ADC and divider vary)
  // ---- 268 bytes up to here.
  uint8_t music;        // boards with a speaker: 0 off, 1 everywhere (home, games, battles), 2 battles only
  uint8_t stepsOff;     // walking doesn't give energy (0 = it does; boards also stop counting steps in sleep)
};
inline float battCalGain(const Settings& s) { return 1.f + s.battCal / 10000.f; }

// Sound (boards with a speaker: the AMOLED-1.8). Boards without one get the defaults in api.cpp,
// which do nothing. Names match sounds/sounds.txt.
enum SoundId : uint8_t {
  SND_MOVE, SND_SELECT, SND_BACK, SND_EAT, SND_EAT2, SND_REFUSE, SND_HAPPY, SND_SAD, SND_PET, SND_POOP,
  SND_CLEAN, SND_HEAL, SND_LIGHTS_OFF, SND_LIGHTS_ON, SND_CALL, SND_GIFT, SND_SHOT, SND_TRAIN_HIT,
  SND_MISS, SND_SHAKE, SND_WIN, SND_LOSE, SND_LINK, SND_HATCH, SND_EVOLVE, SND_DEATH,
  // battles (SND_SHOT is training's; a battle has its own set)
  SND_VS, SND_CHARGE, SND_BSHOT, SND_BHIT, SND_HURT, SND_BMISS, SND_KO, SND_COUNT
};
enum : uint8_t { MUSIC_OFF, MUSIC_ON, MUSIC_BATTLES };   // Settings::music
enum MusicId : uint8_t { MUS_NONE, MUS_HOME, MUS_GAME, MUS_BATTLE, MUS_COUNT };
void hostSound(uint8_t id);   // play once (if sound is on)
void hostMusic(uint8_t id);   // the music wanted now: ask every frame; it stops soon after the asking does
bool hostHasSpeaker();

// A status LED: flash it n times (false = this board has none). Boards without one get the
// default in api.cpp.
bool hostLedFlash(int n);
bool hostHasLed();
// The host can count steps (an IMU's pedometer, the phone's step sensor). Hosts that can't get
// the default in api.cpp, which says no; then walking gives no energy and the UI doesn't mention it.
bool hostCountsSteps();
constexpr uint32_t SETTINGS_MAGIC = 0xB715E701u;
constexpr size_t SETTINGS_V1_SIZE = 264;   // a save from before bootScreen
void settingsDefaults(Settings& s);
// Settings from saved bytes: the current size, or an older, shorter save (the rest defaults).
bool settingsFromBytes(Settings& out, const void* data, size_t n);
extern Settings gSettings;
inline bool stepsActive() { return hostCountsSteps() && !gSettings.stepsOff; }  // walking gives energy here

enum NetState : uint8_t { NET_OFF, NET_CONNECTING, NET_ONLINE, NET_SETUP_AP, NET_FAILED };

struct LinkPeer {
  uint32_t uid;
  Fighter f;
  uint8_t stage;
  uint32_t seenMs;
};
constexpr int LINK_PEERS = 4;

struct World {
  uint32_t now;          // game-clock unix seconds
  bool timeOk;           // clock has been set from the network (else counting from the last save)
  int32_t tz;            // seconds east of UTC in use
  int weatherCode;       // WMO code, -1 = unknown
  float tempC;
  bool isDay;
  char place[24];
  uint8_t wifi;          // WifiState
  char ip[16];           // the board's IP; on hosts with no web page, how they're online ("VIA THE PHONE")
  char apName[24];
  char host[16];         // the web page's name, "byteling-3f2a" -> byteling-3f2a.local ("" = no web page here)
  uint8_t apState;       // setup access point: 0 off, 1 starting, 2 up, 3 failed to start
  bool ble;              // phone app connected
  int battPct;           // -1 = no battery
  float battV;           // battery voltage, 0 = none seen
  bool battCharging;     // worked out from the voltage (battery.h)
  int peerCount;
  LinkPeer peers[LINK_PEERS];
  char netErr[40];       // why WiFi didn't join, for the app and the WiFi page ("" = nothing to say)
};

// ---- requests from the UI ----
void hostSave();                         // persist pet + settings soon
void hostApplySettings();                // brightness, flip, etc. changed
void hostWifiSetup();                    // start the setup access point
void hostWifiSync();                     // reconnect, re-sync time and weather now
void hostLinkScan(bool on);              // advertise / listen for nearby Bytelings
void hostLinkChallenge(uint32_t uid);
void hostLinkAnswer(bool accept);        // reply to an incoming challenge
bool hostLinkGift(uint32_t uid, uint8_t item);  // false: gift on cooldown
bool hostGiftConfirms();   // true: hostLinkGift's result comes later, through uiGiftDelivered
// A phone connected over BLE takes part in LINK through commands (api.h "peer", "linkanswer").
// Boards without that bridge get the defaults in api.cpp, which say no.
bool hostPhonePeer(uint32_t uid, const Fighter& f, uint8_t stage);  // it's on its LINK screen
bool hostPhoneAnswer(bool accept, uint32_t seed, const Fighter& f);  // its answer to our challenge

// The SD card (S3/C6). Hosts without one get the defaults in ui.cpp / api.cpp.
int hostCardStatus(char* line, size_t n);        // -1 no card support, 0 none in, 1 ready ("CARD 28 GB FREE")
bool hostCardMount();                            // look for a card again
bool hostCardBackupNow();
int hostCardBackups(char labels[][24], int max); // the latest backup from each board, newest first
bool hostCardRestore(int i, const char** err);   // replaces the pet
int hostCardCommand(const char* cmd, const char* arg, char* buf, size_t n);  // -1: not a card command
void hostSleepNow();                     // deep sleep (BOOT wakes)
void hostNewEgg();                       // start over (the UI already confirmed)
uint32_t hostRandom();

// ---- events the host delivers to the UI (see ui.h) ----
