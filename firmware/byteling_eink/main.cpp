// Byteling on the Seeed Wio Tracker L1 E-Ink (nRF52840).
// The game core, rules and command API are shared with the colour board and the phone app; this
// file is the board: clock, saves, the trackball, the e-ink panel, the buzzer, the battery,
// BLE to the phone app, LoRa to other Bytelings, and the GPS for the time.
#include <Arduino.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <bluefruit.h>
#include <stdio.h>
#include <string.h>
#include "api.h"
#include "battery.h"
#include "canvas.h"
#include "config.h"
#include "epd.h"
#include "gsprites.h"
#include "host.h"
#include "lora_link.h"
#include "pet.h"
#include "history.h"
#include "ui.h"

using namespace Adafruit_LittleFS_Namespace;

// ---- pins (Arduino numbers from the variant) --------------------------------------
constexpr int P_TB_UP = 25, P_TB_DOWN = 26, P_TB_LEFT = 27, P_TB_RIGHT = 28, P_TB_PRESS = 29;
constexpr int P_BUTTON = 13;     // user button, active low
constexpr int P_BUZZER = 12;
constexpr int P_LED = 11;
constexpr int P_VBAT = 16, P_VBAT_EN = 30;
constexpr int P_GPS_WAKE = 0;

Pet gPet;
World gWorld;

// ---- game clock ---------------------------------------------------------------------
// Real time = gBaseUnix + seconds since gBaseMs. Game time = real time + gOffset (the offset
// grows while the game runs fast, and bridges the gap before the clock is set).
uint32_t gBaseUnix = 1767225600u;   // 2026-01-01 until the phone or GPS says otherwise
uint32_t gBaseMs = 0;
int64_t gOffset = 0;
bool gReal = false;                 // game time is anchored to a real clock
float gOffsetFrac = 0;

uint32_t realNow() { return gBaseUnix + (millis() - gBaseMs) / 1000; }
uint32_t gameNow() { return (uint32_t)((int64_t)realNow() + gOffset); }

void setRealClock(uint32_t t) {
  uint32_t game = gameNow();
  gBaseUnix = t;
  gBaseMs = millis();
  if (gSettings.speed > 1 || gReal) {
    gOffset = (int64_t)game - t;   // keep game time continuous
  } else {
    // first real time: move the pet's timeline with it, no catch-up through the gap
    int64_t delta = (int64_t)t - game;
    gPet.lastTick = (uint32_t)((int64_t)gPet.lastTick + delta);
    gPet.born = (uint32_t)((int64_t)gPet.born + delta);
    for (auto& e : gPet.log)
      if (e.t) e.t = (uint32_t)((int64_t)e.t + delta);
    gOffset = 0;
  }
  gReal = true;
  gWorld.timeOk = true;
}

void clockUpdate(float dt) {
  if (gSettings.speed > 1) {
    gOffsetFrac += dt * (gSettings.speed - 1);
    int whole = (int)gOffsetFrac;
    gOffset += whole;
    gOffsetFrac -= whole;
  } else if (gWorld.timeOk && gOffset != 0) {
    gOffset = 0;   // back to x1 with a real clock: game time is real time
  }
  gWorld.now = gameNow();
}

// ---- saves (internal flash, LittleFS) ---------------------------------------------------
struct SaveClock {
  uint32_t magic, game;
  uint8_t real, _p[3];
  int32_t tz;
};
constexpr uint32_t CLOCK_MAGIC = 0xB7C10C02u;
bool gDirty = false;
uint32_t gDirtyAt = 0, gLastSave = 0;

bool writeFile(const char* path, const void* d, size_t n) {
  InternalFS.remove(path);
  File f(InternalFS);
  if (!f.open(path, FILE_O_WRITE)) return false;
  bool ok = f.write((const uint8_t*)d, n) == n;
  f.close();
  return ok;
}

bool readFile(const char* path, void* d, size_t n) {
  File f(InternalFS);
  if (!f.open(path, FILE_O_READ)) return false;
  bool ok = f.size() == n && f.read(d, n) == (int)n;
  f.close();
  return ok;
}

void saveNow() {
  writeFile("/pet.bin", &gPet, sizeof gPet);
  writeFile("/settings.bin", &gSettings, sizeof gSettings);
  if (gHistoryDirty) { writeFile("/hist.bin", &gHistory, sizeof gHistory); gHistoryDirty = false; }
  SaveClock c = {CLOCK_MAGIC, gameNow(), (uint8_t)gReal, {0, 0, 0}, gWorld.tz};
  writeFile("/clock.bin", &c, sizeof c);
  gDirty = false;
  gLastSave = millis();
}

void loadAll() {
  settingsDefaults(gSettings);
  {
    File f(InternalFS);
    if (f.open("/settings.bin", FILE_O_READ)) {
      uint8_t raw[sizeof(Settings)];
      size_t n = f.size();
      if (n <= sizeof raw && f.read(raw, n) == (int)n) settingsFromBytes(gSettings, raw, n);
      f.close();
    }
  }
  gSettings.nick[sizeof gSettings.nick - 1] = 0;
  if (gSettings.speed != 1 && gSettings.speed != 10 && gSettings.speed != 60) gSettings.speed = 1;
  gWorld.tz = gSettings.tzManual;
  SaveClock c;
  if (readFile("/clock.bin", &c, sizeof c) && c.magic == CLOCK_MAGIC) {
    // carry on from the last save until the phone or GPS gives the real time
    gBaseUnix = c.game;
    gBaseMs = millis();
    gReal = c.real;
    gWorld.tz = c.tz;
  }
  readFile("/hist.bin", &gHistory, sizeof gHistory);
  if (!readFile("/pet.bin", &gPet, sizeof gPet) || !petValid(gPet)) petNew(gPet, gameNow(), 1, random(0x7fffffff));
  if (gPet.lastTick > gameNow()) gPet.lastTick = gameNow();
  historyAdopt(gPet);
}

// ---- custom sprites (uploaded from the phone into the internal file system) --------------
uint8_t* gCustom[24];
char gCustomName[24][16];
int gCustomCount = 0;

bool hostGsprLoad(const char* name, const uint8_t** data, size_t* len) {
  char path[32];
  snprintf(path, sizeof path, "/s_%s.gspr", name);
  File f(InternalFS);
  if (!f.open(path, FILE_O_READ)) return false;
  size_t n = f.size();
  uint8_t* buf = n && n < 40000 && gCustomCount < 24 ? (uint8_t*)malloc(n) : nullptr;
  bool ok = buf && f.read(buf, n) == (int)n;
  f.close();
  if (!ok) { free(buf); return false; }
  gCustom[gCustomCount] = buf;
  snprintf(gCustomName[gCustomCount], 16, "%s", name);
  gCustomCount++;
  *data = buf;
  *len = n;
  return true;
}

void dropCustom(const char* name) {
  gsheetForget(name);
  for (int i = 0; i < gCustomCount; i++)
    if (!strcmp(gCustomName[i], name)) {
      free(gCustom[i]);
      gCustom[i] = gCustom[--gCustomCount];
      memcpy(gCustomName[i], gCustomName[gCustomCount], 16);
      return;
    }
}

// Sprite upload over BLE: "gsprput <name> <offset> <base64>", "gsprcommit <name> <size> <crc>",
// "gsprdel <name>". Staged in RAM, checked, then written to flash.
uint8_t* gStage = nullptr;
size_t gStageCap = 0;

int spriteCommand(const char* cmd, const char* arg, char* out, size_t n) {
  char name[16] = "";
  int used = 0;
  sscanf(arg, "%15s %n", name, &used);
  const char* rest = arg + used;
  if (!gsheetBuiltin(name)) return snprintf(out, n, "{\"ok\":false,\"err\":\"unknown sheet\"}");
  if (!strcmp(cmd, "gsprput")) {
    unsigned long off = strtoul(rest, (char**)&rest, 10);
    while (*rest == ' ') rest++;
    if (!gStage) { gStageCap = 40000; gStage = (uint8_t*)malloc(gStageCap); }
    if (!gStage || off >= gStageCap) return snprintf(out, n, "{\"ok\":false,\"err\":\"too big\"}");
    int k = apiB64Decode(rest, gStage + off, gStageCap - off);
    if (k < 0) return snprintf(out, n, "{\"ok\":false,\"err\":\"bad base64\"}");
    return snprintf(out, n, "{\"ok\":true,\"got\":%d}", k);
  }
  if (!strcmp(cmd, "gsprcommit")) {
    unsigned long size = strtoul(rest, (char**)&rest, 10);
    unsigned long crc = strtoul(rest, (char**)&rest, 10);
    if (!gStage || size > gStageCap) return snprintf(out, n, "{\"ok\":false,\"err\":\"nothing staged\"}");
    if (apiCrc32(gStage, size) != crc) return snprintf(out, n, "{\"ok\":false,\"err\":\"crc mismatch\"}");
    if (const char* why = gsprWhyNot(name, gStage, size)) return snprintf(out, n, "{\"ok\":false,\"err\":\"%s\"}", why);
    char path[32];
    snprintf(path, sizeof path, "/s_%s.gspr", name);
    dropCustom(name);
    if (!writeFile(path, gStage, size)) {
      InternalFS.remove(path);
      return snprintf(out, n, "{\"ok\":false,\"err\":\"not enough space on the board\"}");
    }
    free(gStage);
    gStage = nullptr;
    return snprintf(out, n, "{\"ok\":true}");
  }
  if (!strcmp(cmd, "gsprdel")) {
    char path[32];
    snprintf(path, sizeof path, "/s_%s.gspr", name);
    dropCustom(name);
    InternalFS.remove(path);
    return snprintf(out, n, "{\"ok\":true}");
  }
  return 0;
}

// ---- host hooks ---------------------------------------------------------------------------
volatile bool gGpsWanted = false;
bool gLinkOn = false;

void hostSave() {
  if (!gDirty) gDirtyAt = millis();
  gDirty = true;
}
void hostApplySettings() { loraSetBand(gSettings.loraBand); }
void hostSettingsChanged(bool) { hostApplySettings(); hostSave(); }
void hostWifiSetup() {}
void hostWifiSync() { if (!gWorld.timeOk) gGpsWanted = true; }
void hostLinkScan(bool on) { gLinkOn = on; loraScan(on); }
void hostLinkChallenge(uint32_t uid) { loraChallenge(uid, gPet); }
void hostLinkAnswer(bool accept) { loraAnswer(accept, gPet); }
bool hostLinkGift(uint32_t uid, uint8_t item) { return loraGift(uid, item, gPet); }
void hostSleepNow() {}
void hostNewEgg() {
  petNew(gPet, gameNow(), gPet.generation + 1, random(0x7fffffff));
  gPetEvolvedFrom = -1;
  gPetDied = false;
  hostSave();
}
uint32_t hostRandom() { return (uint32_t)random(0x7fffffff) ^ ((uint32_t)random(0x7fffffff) << 1); }
Pet& hostPet() { return gPet; }
const World& hostWorld() { return gWorld; }
void hostPetReplaced() {
  gPetEvolvedFrom = -1;
  gPetDied = false;
  uiInit(&gPet);
  saveNow();
}
void hostSetTime(uint32_t t, int32_t tz) {
  gWorld.tz = tz;
  gSettings.tzManual = tz;
  if (!gWorld.timeOk || (int64_t)t - (int64_t)realNow() > 5 || (int64_t)realNow() - (int64_t)t > 5) setRealClock(t);
  gWorld.timeOk = true;
  hostSave();
}
void hostSetWeather(int code, float tempC, bool isDay, const char* place) {
  gWorld.weatherCode = code;
  gWorld.tempC = tempC;
  gWorld.isDay = isDay;
  snprintf(gWorld.place, sizeof gWorld.place, "%s", place ? place : "");
}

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

void tickPet() {
  uint32_t now = gameNow();
  if (gPet.lastTick > now) gPet.lastTick = now;
  if (now - gPet.lastTick >= 60) {
    uint32_t mins = petTick(gPet, now, gWorld.tz, currentMods());
    if (mins && (millis() - gLastSave > 10 * 60000 || gPetEvolvedFrom >= 0 || gPetDied)) hostSave();
  }
}

// ---- input --------------------------------------------------------------------------------
// The L1's "trackball" is a 5-way joystick: each push gives one falling edge on its line, and
// the line stays low while it's held. One edge = one step (with a short debounce), and holding
// a direction repeats.
enum { D_UP, D_DOWN, D_LEFT, D_RIGHT };
const int DIR_PIN[4] = {P_TB_UP, P_TB_DOWN, P_TB_LEFT, P_TB_RIGHT};
volatile uint8_t gEdges[4] = {0, 0, 0, 0};
volatile uint32_t gEdgeAt[4] = {0, 0, 0, 0};
volatile uint32_t gLastEdge = 0;
volatile uint32_t gRawCount[6] = {0, 0, 0, 0, 0, 0};   // for the input test screen
constexpr uint32_t DEBOUNCE_MS = 60, REPEAT_AFTER_MS = 450, REPEAT_EVERY_MS = 220;

void edge(int d) {
  uint32_t t = millis();
  gRawCount[d]++;
  gLastEdge = t;
  if (t - gEdgeAt[d] < DEBOUNCE_MS) return;
  gEdgeAt[d] = t;
  gEdges[d]++;
}
void isrUp() { edge(D_UP); }
void isrDown() { edge(D_DOWN); }
void isrLeft() { edge(D_LEFT); }
void isrRight() { edge(D_RIGHT); }
void isrPress() { gLastEdge = millis(); gRawCount[4]++; }
void isrBack() { gLastEdge = millis(); gRawCount[5]++; }

struct Btn {
  int pin;
  bool down;
  uint32_t since;
  bool longFired;
};
Btn gPress = {P_TB_PRESS, false, 0, false}, gBack = {P_BUTTON, false, 0, false};
uint32_t gHeldSince[4] = {0, 0, 0, 0}, gNextRepeat[4] = {0, 0, 0, 0};

Input readInput() {
  Input in;
  memset(&in, 0, sizeof in);
  in.ms = millis();
  bool step[4];
  noInterrupts();
  for (int d = 0; d < 4; d++) { step[d] = gEdges[d] > 0; gEdges[d] = 0; }
  interrupts();
  for (int d = 0; d < 4; d++) {
    bool low = digitalRead(DIR_PIN[d]) == LOW;
    if (step[d]) { gHeldSince[d] = in.ms; gNextRepeat[d] = in.ms + REPEAT_AFTER_MS; }
    else if (low && gHeldSince[d] && (int32_t)(in.ms - gNextRepeat[d]) >= 0) {
      step[d] = true;   // held: repeat
      gNextRepeat[d] = in.ms + REPEAT_EVERY_MS;
    }
    if (!low && !step[d]) gHeldSince[d] = 0;
  }
  // The joystick's lines are named for the board held upright (as Meshtastic uses it). Byteling
  // holds it sideways, so each line means the direction 90 degrees round from its name.
  in.up = step[D_RIGHT];
  in.down = step[D_LEFT];
  in.left = step[D_UP];
  in.right = step[D_DOWN];
  if (gSettings.flip) {   // the board upside down: directions swap
    bool t = in.left; in.left = in.right; in.right = t;
    t = in.up; in.up = in.down; in.down = t;
  }
  // trackball click: press on release (so holding can mean something else)
  bool pd = digitalRead(gPress.pin) == LOW;
  if (pd && !gPress.down) { gPress.down = true; gPress.since = in.ms; gPress.longFired = false; }
  if (pd) {
    float h = (in.ms - gPress.since) / 1500.f;
    in.hold = h > 1 ? 1 : h;
    if (h >= 1 && !gPress.longFired) { in.clear = true; gPress.longFired = true; }
  }
  if (!pd && gPress.down) {
    gPress.down = false;
    if (!gPress.longFired && in.ms - gPress.since > 20) in.press = true;
  }
  bool bd = digitalRead(gBack.pin) == LOW;
  if (bd && !gBack.down) { gBack.down = true; gBack.since = in.ms; }
  if (!bd && gBack.down) {
    gBack.down = false;
    if (in.ms - gBack.since > 20) in.back = true;
  }
  return in;
}

void hostInputDebug(char lines[][36], int& n) {
  // by the direction you push, as the screen is held
  static const char* nm[6] = {"UP", "DOWN", "LEFT", "RIGHT", "PRESS", "BUTTON"};
  const int pins[6] = {P_TB_RIGHT, P_TB_LEFT, P_TB_UP, P_TB_DOWN, P_TB_PRESS, P_BUTTON};
  const int idx[6] = {D_RIGHT, D_LEFT, D_UP, D_DOWN, 4, 5};
  n = 6;
  for (int i = 0; i < 6; i++)
    snprintf(lines[i], 36, "%-6s EDGES %-5lu %s", nm[i], (unsigned long)gRawCount[idx[i]],
             digitalRead(pins[i]) == LOW ? "LOW" : "HIGH");
}

bool anyInput(const Input& in) { return in.up || in.down || in.left || in.right || in.press || in.back || in.hold > 0; }

// ---- display ------------------------------------------------------------------------------
extern uint32_t gLastInput;
uint8_t gImg[cv::PANEL_BYTES], gShown[cv::PANEL_BYTES];
int gPartials = 0;
uint32_t gLastShow = 0, gLastFullMs = 0;
bool gEverShown = false;

void showIfChanged(bool interactive) {
  cv::toPanel(gImg, gSettings.flip);
  bool wantFull = uiWantsFull();
  if (gEverShown && !memcmp(gImg, gShown, sizeof gImg) && !wantFull) return;
  bool full = !gEverShown || wantFull || gPartials >= FULL_EVERY_PARTIALS ||
              (!interactive && millis() - gLastFullMs > 30UL * 60000);   // tidy up every half hour
  // Back-to-back full refreshes are slow and flash: when the user is busy, use a fast one now
  // and owe a full one later.
  if (full && interactive && gEverShown && millis() - gLastFullMs < 15000 && gPartials < FULL_EVERY_PARTIALS) full = false;
  // The routine anti-ghosting refresh takes a couple of seconds: hold it while buttons are being
  // pressed and do it at the next change after a pause (within limits, or ghosting builds up).
  if (full && !wantFull && gEverShown && millis() - gLastInput < 5000 && gPartials < FULL_EVERY_PARTIALS * 2)
    full = false;
  epdShow(gImg, full);
  memcpy(gShown, gImg, sizeof gImg);
  gEverShown = true;
  gLastShow = millis();
  if (full) { gPartials = 0; gLastFullMs = millis(); }
  else gPartials++;
}

// ---- buzzer and LED -------------------------------------------------------------------------
bool gWasCalling = false;
uint32_t gNextNag = 0;

// A passive piezo on P1.00: left floating it picks up the activity around it and ticks.
void buzzerQuiet() {
  pinMode(P_BUZZER, OUTPUT);
  digitalWrite(P_BUZZER, LOW);
}

void chirp(int times) {
  if (!gSettings.sound) return;
  for (int i = 0; i < times; i++) {
    tone(P_BUZZER, 2600, 70);
    delay(110);
  }
  noTone(P_BUZZER);
  buzzerQuiet();
}

void callingUpdate() {
  bool calling = gPet.alive && petCalling(gPet);
  uint32_t now = millis();
  if (calling && !gWasCalling) { chirp(3); gNextNag = now + 10UL * 60000; }
  else if (calling && (int32_t)(now - gNextNag) >= 0) { chirp(2); gNextNag = now + 10UL * 60000; }
  gWasCalling = calling;
  // a short green blink every 4 s while it calls
  digitalWrite(P_LED, calling && (now % 4000) < 60 ? HIGH : LOW);
}

// ---- battery ----------------------------------------------------------------------------------
BattGauge gGauge;
uint32_t gLastBatt = 0;

void batteryUpdate() {
  uint32_t now = millis();
  if (gLastBatt && now - gLastBatt < 30000) return;
  float dt = gLastBatt ? (now - gLastBatt) / 1000.f : 0;
  gLastBatt = now;
  digitalWrite(P_VBAT_EN, HIGH);
  delay(5);
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(P_VBAT);
  float v = sum / 8.f / 4095.f * 3.6f * 2.0f;
  gGauge.update(v, dt);
  gWorld.battPct = gGauge.percent();
  gWorld.battV = gGauge.volts;
  gWorld.battCharging = gGauge.charging;
}

// ---- GPS: only for the time, and only until it has it ---------------------------------------
uint32_t gGpsSince = 0;
bool gGpsOn = false;
char gNmea[100];
int gNmeaLen = 0;

int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

void gpsPower(bool on) {
  gGpsOn = on;
  digitalWrite(P_GPS_WAKE, on ? HIGH : LOW);
  if (on) { Serial1.begin(9600); gGpsSince = millis(); }
  else Serial1.end();
}

// $GxRMC,hhmmss.ss,A,....,ddmmyy,... : the time and date, once the receiver trusts them.
void gpsLine(const char* s) {
  if (strncmp(s + 3, "RMC,", 4)) return;
  const char* f[12];
  int nf = 0;
  f[nf++] = s;
  for (const char* p = s; *p && nf < 12; p++)
    if (*p == ',') f[nf++] = p + 1;
  if (nf < 10 || f[2][0] != 'A') return;
  int hh, mm, ss, dd, mo, yy;
  if (sscanf(f[1], "%2d%2d%2d", &hh, &mm, &ss) != 3 || sscanf(f[9], "%2d%2d%2d", &dd, &mo, &yy) != 3) return;
  if (yy < 25) return;
  int64_t t = daysFromCivil(2000 + yy, mo, dd) * 86400 + hh * 3600 + mm * 60 + ss;
  setRealClock((uint32_t)t);
  hostSave();
  gpsPower(false);
}

void gpsUpdate() {
  if (gGpsWanted && !gGpsOn && !gWorld.timeOk) gpsPower(true);
  gGpsWanted = false;
  if (!gGpsOn) return;
  while (Serial1.available()) {
    char c = Serial1.read();
    if (c == '$') gNmeaLen = 0;
    if (c == '\n' || c == '\r') {
      gNmea[gNmeaLen] = 0;
      if (gNmeaLen > 6) gpsLine(gNmea);
      gNmeaLen = 0;
    } else if (gNmeaLen < (int)sizeof gNmea - 1) {
      gNmea[gNmeaLen++] = c;
    }
  }
  if (gGpsOn && (gWorld.timeOk || millis() - gGpsSince > 10UL * 60000)) gpsPower(false);   // give up after 10 min
}

// ---- BLE: the same service and protocol as the colour board ----------------------------------
BLEService gSvc;
BLECharacteristic gCmdChr, gOutChr, gStateChr;
char gLines[6][192];
volatile int gLineHead = 0, gLineTail = 0;
char gReply[3072];
char gMsg[3300];
uint32_t gLastPush = 0, gLastHash = 0;
bool gJustConnected = false;

void uuidFrom(const char* s, uint8_t out[16]) {
  // "b7e10001-5a1e-..." -> 16 bytes, least significant first (what Bluefruit wants)
  uint8_t b[16];
  int k = 0;
  for (const char* p = s; *p && k < 16; p++) {
    if (*p == '-') continue;
    auto hv = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    b[k++] = (uint8_t)(hv(p[0]) << 4 | hv(p[1]));
    p++;
  }
  for (int i = 0; i < 16; i++) out[i] = b[15 - i];
}

void onCmdWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  // split into lines; the loop runs them
  static char cur[192];
  static int n = 0;
  for (int i = 0; i < len; i++) {
    char c = (char)data[i];
    if (c == '\n' || c == '\r') {
      if (n) {
        cur[n] = 0;
        int next = (gLineHead + 1) % 6;
        if (next != gLineTail) { memcpy(gLines[gLineHead], cur, n + 1); gLineHead = next; }
      }
      n = 0;
    } else if (n < 191) {
      cur[n++] = c;
    }
  }
}

void onConnect(uint16_t conn) {
  gWorld.ble = true;
  gJustConnected = true;
  BLEConnection* c = Bluefruit.Connection(conn);
  if (c) c->requestMtuExchange(247);
}
void onDisconnect(uint16_t, uint8_t) { gWorld.ble = false; }

void sendMsg(const char* re, const char* data, size_t len) {
  if (!Bluefruit.connected()) return;
  int n = snprintf(gMsg, sizeof gMsg, "{\"re\":\"%s\",\"data\":%.*s}\n", re, (int)len, data);
  if (n <= 0) return;
  if (n >= (int)sizeof gMsg) n = sizeof gMsg - 1;
  uint16_t mtu = 23;
  BLEConnection* c = Bluefruit.Connection(0);
  if (c) mtu = c->getMtu();
  int chunk = (mtu > 23 ? mtu : 23) - 3;
  for (int off = 0; off < n; off += chunk) {
    int k = n - off < chunk ? n - off : chunk;
    gOutChr.notify((uint8_t*)gMsg + off, k);
  }
}

void bleBegin() {
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  // Bluefruit blinks its "connection LED" while advertising. The variant borrowed from
  // Meshtastic maps that LED to D12, which is the buzzer: it clicked 4 times a second.
  Bluefruit.autoConnLed(false);
  if (!Bluefruit.begin()) {
    snprintf(gWorld.apName, sizeof gWorld.apName, "BLUETOOTH FAILED");
    return;
  }
  Bluefruit.autoConnLed(false);
  buzzerQuiet();
  Bluefruit.setTxPower(0);
  Bluefruit.setName("Byteling");
  Bluefruit.Periph.setConnectCallback(onConnect);
  Bluefruit.Periph.setDisconnectCallback(onDisconnect);
  uint8_t u[16];
  uuidFrom("b7e10001-5a1e-4c2b-9f00-6279746c6e67", u);
  gSvc = BLEService(u);
  gSvc.begin();
  uuidFrom("b7e10002-5a1e-4c2b-9f00-6279746c6e67", u);
  gCmdChr = BLECharacteristic(u);
  gCmdChr.setProperties(CHR_PROPS_WRITE | CHR_PROPS_WRITE_WO_RESP);
  gCmdChr.setPermission(SECMODE_NO_ACCESS, SECMODE_OPEN);
  gCmdChr.setMaxLen(244);
  gCmdChr.setWriteCallback(onCmdWrite);
  gCmdChr.begin();
  uuidFrom("b7e10003-5a1e-4c2b-9f00-6279746c6e67", u);
  gOutChr = BLECharacteristic(u);
  gOutChr.setProperties(CHR_PROPS_NOTIFY);
  gOutChr.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  gOutChr.setMaxLen(244);
  gOutChr.begin();
  uuidFrom("b7e10004-5a1e-4c2b-9f00-6279746c6e67", u);
  gStateChr = BLECharacteristic(u);
  gStateChr.setProperties(CHR_PROPS_READ);
  gStateChr.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  gStateChr.setMaxLen(244);
  gStateChr.begin();
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addService(gSvc);
  Bluefruit.Advertising.addName();     // fits: flags 3 + service 18 + name 10 = 31 bytes
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(800, 1600);   // 0.5-1 s: easy to find, light on the battery
  bool ok = Bluefruit.Advertising.start(0);
  snprintf(gWorld.apName, sizeof gWorld.apName, ok ? "BLUETOOTH ON" : "BLUETOOTH: NO ADVERTISING");
}

void blePoll() {
  for (int i = 0; i < 3 && gLineTail != gLineHead; i++) {
    const char* line = gLines[gLineTail];
    char re[16] = "";
    int j = 0;
    while (line[j] && line[j] != ' ' && j < 15) { re[j] = line[j]; j++; }
    re[j] = 0;
    const char* arg = line + j;
    while (*arg == ' ') arg++;
    int n = spriteCommand(re, arg, gReply, sizeof gReply);
    if (!n) n = apiCommand(line, gReply, sizeof gReply);
    sendMsg(re, gReply, n);
    gLineTail = (gLineTail + 1) % 6;
    gLastHash = 0;
  }
  if (!Bluefruit.connected()) return;
  uint32_t now = millis();
  if (now - gLastPush < 2000 && !gJustConnected && gLastHash) return;
  int n = apiState(gReply, sizeof gReply);
  const char* t = strstr(gReply, "\"time\":");
  const char* te = t ? strchr(t, ',') : nullptr;
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++) {
    const char* c = gReply + i;
    if (t && te && c >= t && c < te) continue;
    h = (h ^ (uint8_t)*c) * 16777619u;
  }
  if (h != gLastHash || gJustConnected) {
    sendMsg("state", gReply, n);
    gJustConnected = false;
  }
  gLastHash = h ? h : 1;
  gLastPush = now;
}

// ---- main ---------------------------------------------------------------------------------------
uint32_t gLastTick = 0, gLastFrame = 0, gLastInput = 0, gLastClock = 0;

void setup() {
  Serial.begin(115200);
  pinMode(P_LED, OUTPUT);
  digitalWrite(P_LED, LOW);
  buzzerQuiet();
  pinMode(P_VBAT_EN, OUTPUT);
  pinMode(P_GPS_WAKE, OUTPUT);
  digitalWrite(P_GPS_WAKE, LOW);
  analogReference(AR_INTERNAL);   // 3.6 V full scale
  analogReadResolution(12);
  const int inputs[] = {P_TB_UP, P_TB_DOWN, P_TB_LEFT, P_TB_RIGHT, P_TB_PRESS, P_BUTTON};
  for (int p : inputs) pinMode(p, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(P_TB_UP), isrUp, FALLING);
  attachInterrupt(digitalPinToInterrupt(P_TB_DOWN), isrDown, FALLING);
  attachInterrupt(digitalPinToInterrupt(P_TB_LEFT), isrLeft, FALLING);
  attachInterrupt(digitalPinToInterrupt(P_TB_RIGHT), isrRight, FALLING);
  attachInterrupt(digitalPinToInterrupt(P_TB_PRESS), isrPress, CHANGE);
  attachInterrupt(digitalPinToInterrupt(P_BUTTON), isrBack, CHANGE);
  randomSeed(NRF_FICR->DEVICEADDR[0] ^ micros());

  InternalFS.begin();
  memset(&gWorld, 0, sizeof gWorld);
  gWorld.weatherCode = -1;
  gWorld.battPct = -1;
  loadAll();
  gWorld.now = gameNow();
  epdBegin();
  bleBegin();
  loraBegin(NRF_FICR->DEVICEADDR[0], gSettings.loraBand);
  gGpsWanted = true;   // get the time from the sky if the phone doesn't give it first
  uiInit(&gPet);
  batteryUpdate();
  gLastClock = millis();
}

void loop() {
  uint32_t now = millis();
  clockUpdate((now - gLastClock) / 1000.f);
  gLastClock = now;

  Input in = readInput();
  bool active = anyInput(in);
  if (active) gLastInput = now;

  if (now - gLastTick >= 10000 || !gLastTick) { gLastTick = now; tickPet(); }
  blePoll();
  loraPoll(gWorld, gPet);
  gpsUpdate();
  batteryUpdate();
  callingUpdate();

  // Draw: right away on input, often while something animates, otherwise once a few seconds
  // (the clock only changes once a minute, so most of these find nothing new to show).
  bool interactive = active || uiAnimating() || now - gLastInput < 5000 || uiBusy();
  uint32_t every = uiAnimating() ? 120 : (interactive ? 60 : 5000);
  if (active || now - gLastFrame >= every) {
    gLastFrame = now;
    uiFrame(in, gWorld);
    showIfChanged(interactive);
  }

  if (gHistoryDirty && !gDirty) hostSave();
  if (gDirty && (millis() - gDirtyAt > 3000 || millis() - gLastSave > 60000)) saveNow();

  // Idle: let the chip sleep between checks. Trackball edges wake it through the interrupts.
  if (!interactive && !gLinkOn && !gGpsOn) {
    uint32_t t = millis();
    while (millis() - t < 1000 && millis() - gLastEdge > 50 && digitalRead(P_TB_PRESS) == HIGH &&
           digitalRead(P_BUTTON) == HIGH && gLineTail == gLineHead)
      delay(50);
  } else {
    delay(interactive ? 15 : 40);
  }
}
