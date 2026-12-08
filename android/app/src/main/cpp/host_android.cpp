// The Android host for the Byteling game core: the same pet, rules, screens and sprites as
// the board, driven from Kotlin through JNI (dev.byteling.app.nativecore.Core).
//
// Everything here runs under one lock: frames come from the UI thread, Bluetooth replies and
// the background worker from other threads.
#include <android/bitmap.h>
#include <android/log.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <deque>
#include <mutex>
#include <string>
#include "api.h"
#include "backup.h"
#include "battle.h"
#include "config.h"
#include "gfx.h"
#include "host.h"
#include "pet.h"
#include "history.h"
#include "sprites.h"
#include "touchgest.h"
#include "ui.h"

// How far a finger must travel (frame pixels) for a swipe, as on the AMOLED-1.8.
#ifndef SWIPE_PX
#define SWIPE_PX 28
#endif

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "byteling", __VA_ARGS__)

namespace {

std::mutex gLock;
bool gReady = false;
std::string gDir;
Pet gPet;
World gWorld;
uint16_t gFb[gfx::W * gfx::H];
bool gDirty = false;
int64_t gDirtyMs = 0, gLastMs = 0;
int64_t gOffset = 0;          // game clock - real clock (speed x10 / x60)
float gOffsetFrac = 0;
std::deque<std::string> gEvents;
// The finger on the game screen, in frame pixels (the Kotlin side maps it), and the gestures it makes.
bool gTouchDown = false;
int16_t gTouchX = 0, gTouchY = 0;
TouchGestures gGestures;
// Sounds the game asked for since the Kotlin side last collected them, and the music it wants.
std::deque<uint8_t> gSounds;
uint8_t gMusic = MUS_NONE;
uint32_t gDuelSeed = 0;
int64_t gLastGiftMs = -1;
// A challenge waiting for the player: from a phone nearby, or from the connected board (uid 1).
struct Challenge {
  bool pending;
  uint32_t uid, seed;
  Fighter f;
} gChal = {};

bool writeFile(const std::string& path, const void* data, size_t n) {
  std::string tmp = path + ".tmp";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(data, 1, n, f) == n;
  ok = (fflush(f) == 0) && ok;
  fclose(f);
  return ok && rename(tmp.c_str(), path.c_str()) == 0;
}

bool readFile(const std::string& path, void* data, size_t n) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  bool ok = fread(data, 1, n, f) == n;
  fclose(f);
  return ok;
}

void saveNow() {
  writeFile(gDir + "/pet.bin", &gPet, sizeof gPet);
  writeFile(gDir + "/settings.bin", &gSettings, sizeof gSettings);
  if (gHistoryDirty) { writeFile(gDir + "/hist.bin", &gHistory, sizeof gHistory); gHistoryDirty = false; }
  gDirty = false;
}

uint32_t gameNow(int64_t real) { return (uint32_t)(real + gOffset); }

Mods currentMods() {
  Mods m;
  m.mortal = gSettings.mortal;
  m.difficulty = gSettings.difficulty;
  if (gSettings.weatherFx && gWorld.weatherCode >= 0) {
    if (gWorld.tempC >= 28) m.hungerRate = 1.3f;
    if (gWorld.tempC <= 5) m.strengthRate = 1.3f;
    if (gWorld.weatherCode >= 95) { m.hungerRate *= 1.15f; m.strengthRate *= 1.15f; }
  }
  return m;
}

void tick(int64_t real) {
  uint32_t now = gameNow(real);
  gWorld.now = now;
  if (gPet.lastTick > now) gPet.lastTick = now;
  if (now - gPet.lastTick >= 60) {
    if (petTick(gPet, now, gWorld.tz, currentMods())) gDirty = true;
  }
}

void initLocked(const char* dir, int64_t real, int tz) {
  gDir = dir;
  settingsDefaults(gSettings);
  if (FILE* f = fopen((gDir + "/settings.bin").c_str(), "rb")) {
    uint8_t raw[sizeof(Settings)];
    size_t n = fread(raw, 1, sizeof raw, f);
    fclose(f);
    settingsFromBytes(gSettings, raw, n);
  }
  gSettings.nick[sizeof gSettings.nick - 1] = 0;
  if (gSettings.speed != 1 && gSettings.speed != 10 && gSettings.speed != 60) gSettings.speed = 1;
  memset(&gWorld, 0, sizeof gWorld);
  gWorld.timeOk = true;      // the phone's clock is always set
  gWorld.tz = tz;
  gWorld.weatherCode = -1;
  gWorld.wifi = NET_ONLINE;  // the phone's own internet
  // No web page here (gWorld.host stays empty), so instead of an address the WiFi screen shows this.
  strcpy(gWorld.ip, "VIA THE PHONE");
  gWorld.battPct = -1;
  readFile(gDir + "/hist.bin", &gHistory, sizeof gHistory);
  if (!readFile(gDir + "/pet.bin", &gPet, sizeof gPet) || !petValid(gPet)) {
    petNew(gPet, (uint32_t)real, 1, (uint32_t)arc4random());
    gDirty = true;
  }
  historyAdopt(gPet);
  gfx::fb = gFb;
  uiInit(&gPet);
  uiSetTouch(true);
  gReady = true;
  tick(real);
  LOG("core ready: species %d, gen %d", gPet.species, gPet.generation);
}

std::string jstr(JNIEnv* env, jstring s) {
  if (!s) return "";
  const char* c = env->GetStringUTFChars(s, nullptr);
  std::string r(c ? c : "");
  if (c) env->ReleaseStringUTFChars(s, c);
  return r;
}

}  // namespace

// ---- host.h / api.h ----
void hostSave() {
  if (!gDirty) gDirtyMs = gLastMs;
  gDirty = true;
}
void hostApplySettings() { hostSave(); }
void hostSettingsChanged(bool) { hostSave(); }
void hostWifiSetup() {}
void hostWifiSync() { gEvents.push_back("sync"); }
void hostLinkScan(bool on) { gEvents.push_back(on ? "scan 1" : "scan 0"); }
// The Kotlin side carries these: uid 1 is the connected board, anything else a phone nearby.
void hostLinkChallenge(uint32_t uid) {
  gDuelSeed = arc4random();
  gEvents.push_back("challenge " + std::to_string(uid) + " " + std::to_string(gDuelSeed));
}
void hostLinkAnswer(bool accept) {
  if (!gChal.pending) return;
  gChal.pending = false;
  gEvents.push_back(std::string("answer ") + (accept ? "1 " : "0 ") + std::to_string(gChal.uid) + " " +
                    std::to_string(gChal.seed));
  if (accept) uiLinkBattle(gChal.f, gChal.seed, false);  // the challenger is fighter "A" on both
}
bool hostLinkGift(uint32_t uid, uint8_t item) {
  if (gLastGiftMs >= 0 && gLastMs - gLastGiftMs < 20 * 60000LL) return false;
  gLastGiftMs = gLastMs;
  const char* name = gSettings.nick[0] ? gSettings.nick : petSpecies(gPet).name;
  gEvents.push_back("gift " + std::to_string(uid) + " " + itemName(item) + " " + name);
  return true;
}
void hostSleepNow() {}
// The phone plays these (SoundPlayer.kt), at the volume in Settings. Outside the namespace, so they
// replace api.cpp's weak defaults.
void hostSound(uint8_t id) {
  if (gSettings.sound && id < SND_COUNT && gSounds.size() < 16) gSounds.push_back(id);
}
void hostMusic(uint8_t id) { gMusic = id < MUS_COUNT ? id : MUS_NONE; }
bool hostHasSpeaker() { return true; }
static bool gStepSensor = false;   // the phone has a step counter and the app may read it
bool hostCountsSteps() { return gStepSensor; }
void hostNewEgg() {
  petNew(gPet, gWorld.now, gPet.generation + 1, (uint32_t)arc4random());
  gPetEvolvedFrom = -1;
  gPetDied = false;
  saveNow();
}
uint32_t hostRandom() { return (uint32_t)arc4random(); }
Pet& hostPet() { return gPet; }
const World& hostWorld() { return gWorld; }
// The phone has its own clock and weather; these commands are for boards.
void hostSetTime(uint32_t, int32_t) {}
void hostSetWeather(int, float, bool, const char*) {}
void hostPetReplaced() {
  gPetEvolvedFrom = -1;
  gPetDied = false;
  uiInit(&gPet);
  saveNow();
}

bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  std::string path = gDir + "/sprites/" + name + ".spr";
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n < 8 || n > 8 + 96 * 96 * 8 * 2) { fclose(f); return false; }
  uint8_t* buf = (uint8_t*)malloc(n);
  if (!buf) { fclose(f); return false; }
  bool ok = fread(buf, 1, n, f) == (size_t)n;
  fclose(f);
  if (!ok) { free(buf); return false; }
  *data = buf;
  *len = (size_t)n;
  return true;
}

// ---- JNI ----
#define JFN(ret, name) extern "C" JNIEXPORT ret JNICALL Java_dev_byteling_app_nativecore_Core_##name

JFN(void, init)(JNIEnv* env, jobject, jstring dir, jlong now, jint tz) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady) initLocked(jstr(env, dir).c_str(), now, tz);
}

// Advances the pet, runs one UI frame and copies it into an RGB_565 bitmap.
// Returns bit 0: calling, bit 1: busy (menu, game or animation), bit 2: alive.
JFN(jint, frame)(JNIEnv* env, jobject, jobject bitmap, jboolean press, jboolean dbl, jboolean clear, jfloat hold,
                 jboolean tiltL, jboolean tiltR, jfloat jolt, jlong ms, jlong now, jint tz) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady) return 0;
  float dt = gLastMs ? (ms - gLastMs) / 1000.f : 0;
  gLastMs = ms;
  if (gSettings.speed > 1) {
    gOffsetFrac += dt * (gSettings.speed - 1);
    int whole = (int)gOffsetFrac;
    gOffset += whole;
    gOffsetFrac -= whole;
  } else {
    gOffset = 0;
  }
  gWorld.tz = tz;
  tick(now);
  Input in = {};
  in.press = press;
  in.dbl = dbl;
  in.clear = clear;
  in.hold = hold;
  in.tiltL = tiltL;
  in.tiltR = tiltR;
  in.jolt = jolt;
  in.ms = (uint32_t)ms;
  gGestures.feed(gTouchDown, gTouchX, gTouchY, (uint32_t)ms, SWIPE_PX, in);
  gMusic = MUS_NONE;   // the frame asks again for the music it wants
  uiFrame(in, gWorld);
  if (bitmap) {
    AndroidBitmapInfo info;
    void* px = nullptr;
    if (AndroidBitmap_getInfo(env, bitmap, &info) == 0 && info.format == ANDROID_BITMAP_FORMAT_RGB_565 &&
        info.width == (uint32_t)gfx::W && info.height == (uint32_t)gfx::H &&
        AndroidBitmap_lockPixels(env, bitmap, &px) == 0) {
      for (int y = 0; y < gfx::H; y++)
        memcpy((uint8_t*)px + (size_t)y * info.stride, gFb + y * gfx::W, gfx::W * 2);
      AndroidBitmap_unlockPixels(env, bitmap);
    }
  }
  if (gHistoryDirty && !gDirty) hostSave();
  if (gDirty && ms - gDirtyMs > 2000) saveNow();
  return (petCalling(gPet) && gPet.alive ? 1 : 0) | (uiBusy() ? 2 : 0) | (gPet.alive ? 4 : 0);
}

// The game frame's height: 263, the AMOLED-1.8's layout (gfx.h).
JFN(jint, height)(JNIEnv*, jobject) { return gfx::H; }

// The finger on the game screen, in frame pixels; read by the next frame.
JFN(void, touch)(JNIEnv*, jobject, jboolean down, jint x, jint y) {
  std::lock_guard<std::mutex> l(gLock);
  gTouchDown = down;
  gTouchX = (int16_t)(x < 0 ? 0 : x >= gfx::W ? gfx::W - 1 : x);
  gTouchY = (int16_t)(y < 0 ? 0 : y >= gfx::H ? gfx::H - 1 : y);
}

// What to play: [volume 0-3, music wanted (MusicId, 0 = none), sound ids since the last call...].
JFN(jintArray, audio)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  int n = 2 + (int)gSounds.size();
  jintArray out = env->NewIntArray(n);
  jint* o = env->GetIntArrayElements(out, nullptr);
  o[0] = gSettings.sound;
  o[1] = gMusic;
  for (int i = 2; i < n; i++) { o[i] = gSounds.front(); gSounds.pop_front(); }
  env->ReleaseIntArrayElements(out, o, 0);
  return out;
}

// The phone's step counter: whether there is one the app may read, and steps walked since the
// last report. Walking tops energy up (pet.h); returns the energy points it gave.
JFN(void, setStepsAvailable)(JNIEnv*, jobject, jboolean on) {
  std::lock_guard<std::mutex> l(gLock);
  gStepSensor = on;
}

JFN(jint, addSteps)(JNIEnv*, jobject, jlong steps, jlong now) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady || steps <= 0 || !stepsActive()) return 0;
  tick(now);   // up to date first: waking up starts a new day's allowance
  uint16_t before = gPet.stepCount;
  int got = petAddSteps(gPet, (uint32_t)(steps > 1000000 ? 1000000 : steps));
  if (got || gPet.stepCount != before) hostSave();
  return got;
}

JFN(void, save)(JNIEnv*, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  if (gReady) saveNow();
}

JFN(void, setWeather)(JNIEnv* env, jobject, jint code, jfloat tempC, jboolean isDay, jstring place) {
  std::lock_guard<std::mutex> l(gLock);
  gWorld.weatherCode = code;
  gWorld.tempC = tempC;
  gWorld.isDay = isDay;
  std::string p = jstr(env, place);
  strncpy(gWorld.place, p.c_str(), sizeof gWorld.place - 1);
}

namespace {
Fighter makeFighter(int species, int strength, int effort, int power, const char* name) {
  Fighter f;
  memset(&f, 0, sizeof f);
  f.species = (uint8_t)species;
  f.strength = (uint8_t)(strength < 0 ? 0 : strength > 4 ? 4 : strength);
  f.effort = (uint8_t)(effort < 0 ? 0 : effort > 4 ? 4 : effort);
  f.power = (uint16_t)(power < 0 ? 0 : power > 999 ? 999 : power);
  strncpy(f.name, name && name[0] ? name : SPECIES[species].name, sizeof f.name - 1);
  return f;
}
}  // namespace

// Who's on the LINK screen: one per line, "uid species strength effort power stage name". The
// connected board is uid 1; the others are phones nearby.
JFN(void, setPeers)(JNIEnv* env, jobject, jstring text, jboolean boardConnected) {
  std::lock_guard<std::mutex> l(gLock);
  gWorld.ble = boardConnected;
  std::string s = jstr(env, text);
  int n = 0;
  size_t pos = 0;
  while (pos < s.size() && n < LINK_PEERS) {
    size_t e = s.find('\n', pos);
    if (e == std::string::npos) e = s.size();
    std::string line = s.substr(pos, e - pos);
    pos = e + 1;
    unsigned long uid;
    int sp, st, ef, pw, stage;
    char name[16] = "";
    if (sscanf(line.c_str(), "%lu %d %d %d %d %d %15[^\n]", &uid, &sp, &st, &ef, &pw, &stage, name) < 6) continue;
    if (!uid || sp < 0 || sp >= SP_COUNT) continue;
    LinkPeer& p = gWorld.peers[n++];
    memset(&p, 0, sizeof p);
    p.uid = (uint32_t)uid;
    p.f = makeFighter(sp, st, ef, pw, name);
    p.stage = (uint8_t)(stage >= 0 ? stage : SPECIES[sp].stage);
    p.seenMs = (uint32_t)gLastMs;
  }
  gWorld.peerCount = n;
}

// Someone challenged us: the board (uid 1) or a phone nearby. The prompt answers through
// hostLinkAnswer, which hands the answer back as an event.
JFN(void, linkChallenged)(JNIEnv* env, jobject, jlong uid, jint species, jint strength, jint effort, jint power,
                          jint stage, jstring name, jlong seed) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady || species < 0 || species >= SP_COUNT) return;
  std::string n = jstr(env, name);
  gChal.pending = true;
  gChal.uid = (uint32_t)uid;
  gChal.seed = (uint32_t)seed;
  gChal.f = makeFighter(species, strength, effort, power, n.c_str());
  LinkPeer p;
  memset(&p, 0, sizeof p);
  p.uid = gChal.uid;
  p.f = gChal.f;
  p.stage = (uint8_t)stage;
  p.seenMs = (uint32_t)gLastMs;
  uiLinkChallenged(p);
}

// The phone's pet gives a gift outside the LINK screen (the Board tab): the same 20-minute
// limit as LINK gifts. It goes out as a "gift" event. False while the limit is on.
JFN(jboolean, giftOut)(JNIEnv*, jobject, jlong uid, jint item) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady || item < 0 || item >= ITEM_COUNT || !gPet.alive) return false;
  if (!hostLinkGift((uint32_t)uid, (uint8_t)item)) return false;
  petLog(gPet, EV_GIFT_OUT, (uint8_t)item);
  hostSave();
  return true;
}

JFN(void, giftReceived)(JNIEnv* env, jobject, jstring from, jint item) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady || item < 0 || item >= ITEM_COUNT) return;
  std::string n = jstr(env, from);
  uiGiftReceived(n.c_str(), (uint8_t)item);
}

// What nearby phones see: "species strength effort power stage name", or "" without a live pet.
JFN(jstring, linkCard)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  char b[64] = "";
  if (gReady && gPet.alive)
    snprintf(b, sizeof b, "%u %u %d %d %u %s", gPet.species, gPet.strength, petEffort(gPet), petPower(gPet),
             (unsigned)petSpecies(gPet).stage, gSettings.nick[0] ? gSettings.nick : petSpecies(gPet).name);
  return env->NewStringUTF(b);
}

JFN(void, linkBattle)(JNIEnv* env, jobject, jint species, jint strength, jint effort, jint power, jstring name,
                      jlong seed, jboolean iAmA) {
  std::lock_guard<std::mutex> l(gLock);
  if (species < 0 || species >= SP_COUNT) return;
  Fighter f;
  memset(&f, 0, sizeof f);
  f.species = (uint8_t)species;
  f.strength = (uint8_t)strength;
  f.effort = (uint8_t)effort;
  f.power = (uint16_t)power;
  std::string n = jstr(env, name);
  strncpy(f.name, n.c_str(), sizeof f.name - 1);
  uiLinkBattle(f, (uint32_t)seed, iAmA);
}

JFN(void, linkDeclined)(JNIEnv*, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  uiLinkDeclined();
}

JFN(jstring, command)(JNIEnv* env, jobject, jstring line) {
  std::lock_guard<std::mutex> l(gLock);
  static char buf[4096];
  if (!gReady) return env->NewStringUTF("{\"ok\":false,\"err\":\"not ready\"}");
  apiCommand(jstr(env, line).c_str(), buf, sizeof buf);
  return env->NewStringUTF(buf);
}

// Requests from the game for the Kotlin side, one per line ("scan 1", "duel <seed>", "gift ...", "sync").
JFN(jstring, pollEvents)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  if (gEvents.empty()) return nullptr;
  std::string s;
  while (!gEvents.empty()) {
    s += gEvents.front();
    s += '\n';
    gEvents.pop_front();
  }
  return env->NewStringUTF(s.c_str());
}

// "species strength effort power name" for a duel line, or "" if it can't battle.
JFN(jstring, fighter)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  char b[64] = "";
  if (gReady && petCanBattle(gPet))
    snprintf(b, sizeof b, "%u %u %d %d %s", gPet.species, gPet.strength, petEffort(gPet), petPower(gPet),
             gSettings.nick[0] ? gSettings.nick : petSpecies(gPet).name);
  return env->NewStringUTF(b);
}

JFN(jstring, cantBattleReason)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  const Pet& p = gPet;
  const char* r = !gReady ? "not ready" : petCanBattle(p) ? "" : !p.alive ? "it's gone" : p.asleep ? "it's asleep"
                  : (p.sick || p.injured) ? "it needs medicine" : petSpecies(p).stage < ST_CHILD ? "too young to battle"
                  : "no energy left";
  return env->NewStringUTF(r);
}

JFN(jlong, duelSeed)(JNIEnv*, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  return (jlong)gDuelSeed;
}

// One frame of a sheet as ARGB pixels: [w, h, px...]. Custom sprites included.
JFN(jintArray, sheetFrame)(JNIEnv* env, jobject, jstring name, jint frame) {
  std::lock_guard<std::mutex> l(gLock);
  std::string n = jstr(env, name);
  const Sheet& s = sheetGet(n.c_str());
  if (!s.ok()) return nullptr;
  int f = frame < 0 ? 0 : (frame >= s.n ? s.n - 1 : frame);
  int count = s.w * s.h;
  jintArray out = env->NewIntArray(2 + count);
  jint* o = env->GetIntArrayElements(out, nullptr);
  o[0] = s.w;
  o[1] = s.h;
  FrameReader px(s, f);
  for (int i = 0; i < count; i++) {
    uint16_t c = px.at(i % s.w, i / s.w);
    if (c == SPR_KEY) { o[2 + i] = 0; continue; }
    uint32_t r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    o[2 + i] = (jint)(0xFF000000u | r << 16 | g << 8 | b);
  }
  env->ReleaseIntArrayElements(out, o, 0);
  return out;
}

JFN(jstring, speciesSheet)(JNIEnv* env, jobject, jint species) {
  if (species < 0 || species >= SP_COUNT) return env->NewStringUTF("egg");
  return env->NewStringUTF(SPECIES[species].sheet);
}

// "" if this .spr would be used for `name`, else why not.
JFN(jstring, checkSprite)(JNIEnv* env, jobject, jstring name, jbyteArray data) {
  std::lock_guard<std::mutex> l(gLock);
  std::string n = jstr(env, name);
  if (!sprNameOk(n.c_str()) || !builtinFrameCount(n.c_str())) return env->NewStringUTF("unknown sheet name");
  jsize len = env->GetArrayLength(data);
  std::string bytes(len, '\0');
  env->GetByteArrayRegion(data, 0, len, (jbyte*)&bytes[0]);
  Sheet s;
  if (!sprParse((const uint8_t*)bytes.data(), bytes.size(), s)) return env->NewStringUTF("not a valid sprite sheet");
  if (const char* why = sprWhyNot(n.c_str(), s)) return env->NewStringUTF(why);
  return env->NewStringUTF("");
}

JFN(void, forgetSheet)(JNIEnv* env, jobject, jstring name) {
  std::lock_guard<std::mutex> l(gLock);
  sheetForget(jstr(env, name).c_str());
}

// [w, h, frames] of the built-in sheet, or null.
JFN(jintArray, builtinInfo)(JNIEnv* env, jobject, jstring name) {
  std::string n = jstr(env, name);
  int w = 0, h = 0, fc = 0;
  if (!builtinDims(n.c_str(), w, h, fc)) return nullptr;
  jintArray out = env->NewIntArray(3);
  jint v[3] = {w, h, fc};
  env->SetIntArrayRegion(out, 0, 3, v);
  return out;
}

// For the background worker: bring the pet up to date and save it.
// Returns bit 0: calling, bit 2: alive.
JFN(jint, backgroundTick)(JNIEnv* env, jobject, jstring dir, jlong now, jint tz) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady) initLocked(jstr(env, dir).c_str(), now, tz);
  gWorld.tz = tz;
  tick(now);
  saveNow();
  return (petCalling(gPet) && gPet.alive ? 1 : 0) | (gPet.alive ? 4 : 0);
}

// The current screen as ARGB pixels (W x H), for screenshots.
JFN(jintArray, framePixels)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  const int n = gfx::W * gfx::H;
  jintArray out = env->NewIntArray(n);
  jint* o = env->GetIntArrayElements(out, nullptr);
  for (int i = 0; i < n; i++) {
    uint16_t c = gFb[i];
    uint32_t r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    o[i] = (jint)(0xFF000000u | r << 16 | g << 8 | b);
  }
  env->ReleaseIntArrayElements(out, o, 0);
  return out;
}

// The pet as a backup file, in the same format boards write to their SD card (backup.h).
JFN(jbyteArray, backup)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady) return nullptr;
  BackupHdr h = {};
  memcpy(h.magic, "BYBK", 4);
  h.version = 1;
  h.hdrSize = sizeof h;
  h.saved = (uint32_t)time(nullptr);
  strncpy(h.board, "android", sizeof h.board - 1);
  strncpy(h.pet, gSettings.nick[0] ? gSettings.nick : SPECIES[gPet.species].name, sizeof h.pet - 1);
  h.species = gPet.species;
  h.alive = gPet.alive;
  h.petSize = sizeof(Pet);
  h.settingsSize = sizeof(Settings);
  h.historySize = sizeof(History);
  size_t k = sizeof(Pet) + sizeof(Settings) + sizeof(History);
  std::string buf(sizeof h + k, '\0');
  uint8_t* body = (uint8_t*)&buf[sizeof h];
  memcpy(body, &gPet, sizeof(Pet));
  memcpy(body + sizeof(Pet), &gSettings, sizeof(Settings));
  memcpy(body + sizeof(Pet) + sizeof(Settings), &gHistory, sizeof(History));
  h.crc = apiCrc32(body, k);
  memcpy(&buf[0], &h, sizeof h);
  jbyteArray out = env->NewByteArray((jsize)buf.size());
  env->SetByteArrayRegion(out, 0, (jsize)buf.size(), (const jbyte*)buf.data());
  return out;
}

// Replaces the phone's pet with one from a backup file (the phone's own or a board's). Brings its
// history, name and rules (difficulty, mortal); keeps the phone's own setup. It carries on from now,
// as on a board: the time since it was saved isn't lived through. Returns "" or what was wrong.
JFN(jstring, restore)(JNIEnv* env, jobject, jbyteArray data) {
  std::lock_guard<std::mutex> l(gLock);
  if (!gReady) return env->NewStringUTF("not ready");
  jsize n = data ? env->GetArrayLength(data) : 0;
  std::string raw((size_t)n, '\0');
  if (n) env->GetByteArrayRegion(data, 0, n, (jbyte*)&raw[0]);
  BackupHdr h;
  if ((size_t)n < sizeof h) return env->NewStringUTF("not a Byteling backup");
  memcpy(&h, raw.data(), sizeof h);
  if (memcmp(h.magic, "BYBK", 4) || h.hdrSize != sizeof h) return env->NewStringUTF("not a Byteling backup");
  if (h.petSize != sizeof(Pet) || h.historySize != sizeof(History) || h.settingsSize > sizeof(Settings) + 64)
    return env->NewStringUTF("made by a different version");
  size_t k = (size_t)h.petSize + h.settingsSize + h.historySize;
  if ((size_t)n < sizeof h + k) return env->NewStringUTF("the file is cut short");
  const uint8_t* body = (const uint8_t*)raw.data() + sizeof h;
  if (apiCrc32(body, k) != h.crc) return env->NewStringUTF("the backup is damaged");
  Pet pet;
  memcpy(&pet, body, sizeof pet);
  if (!petValid(pet)) return env->NewStringUTF("not a valid pet");
  Settings s = gSettings;
  settingsFromBytes(s, body + h.petSize, h.settingsSize);
  memcpy(gSettings.nick, s.nick, sizeof gSettings.nick);
  gSettings.difficulty = s.difficulty;
  gSettings.mortal = s.mortal;
  memcpy(&gHistory, body + h.petSize + h.settingsSize, sizeof(History));
  gHistoryDirty = true;
  gPet = pet;
  if (gWorld.now) gPet.lastTick = gWorld.now;
  hostPetReplaced();   // saves
  return env->NewStringUTF("");
}

JFN(jstring, petName)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> l(gLock);
  return env->NewStringUTF(gSettings.nick[0] ? gSettings.nick : petSpecies(gPet).name);
}
