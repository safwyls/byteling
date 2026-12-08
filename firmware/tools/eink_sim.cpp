// Desktop harness for the e-ink build: drives the e-ink UI through its screens and writes what the
// panel would show (dithered black and white, 3x) plus the 4-grey picture, as PGM frames.
//   tools/run_eink_sim.sh [outdir]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include "api.h"
#include "battle.h"
#include "canvas.h"
#include "gsprites.h"
#include "host.h"
#include "history.h"
#include "pet.h"
#include "ui.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static Pet pet;
static World world;
static uint32_t rngState = 4242;
static int saves = 0, scans = 0, challenges = 0, answers = 0;
static uint32_t phoneTime = 0;
static int phoneWeather = -1;
void hostSave() { saves++; }
void hostApplySettings() {}
void hostWifiSetup() {}
void hostWifiSync() {}
void hostLinkScan(bool on) { scans += on; }
void hostLinkChallenge(uint32_t) { challenges++; }
void hostLinkAnswer(bool) { answers++; }
bool hostLinkGift(uint32_t, uint8_t) { return true; }
void hostSleepNow() {}
void hostNewEgg() { petNew(pet, world.now, pet.generation + 1, 77); }
uint32_t hostRandom() { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return rngState; }
Pet& hostPet() { return pet; }
const World& hostWorld() { return world; }
void hostSettingsChanged(bool) {}
void hostPetReplaced() { uiInit(&pet); }
void hostSetTime(uint32_t t, int32_t tz) { phoneTime = t; world.now = t; world.tz = tz; world.timeOk = true; }
void hostSetWeather(int code, float t, bool day, const char*) { phoneWeather = code; world.weatherCode = code; world.tempC = t; world.isDay = day; }
bool hostGsprLoad(const char*, const uint8_t**, size_t*) { return false; }
void hostInputDebug(char lines[][36], int& n) {
  n = 2;
  snprintf(lines[0], 36, "UP     EDGES 3     HIGH");
  snprintf(lines[1], 36, "LEFT   EDGES 0     LOW");
}

static std::string outDir;
static int frameNo = 0;
static uint32_t ms = 1000;

static void save(const char* tag) {
  char path[512];
  // the panel: 1 bit, shown 3x
  snprintf(path, sizeof path, "%s/%03d_%s.pgm", outDir.c_str(), frameNo, tag);
  FILE* f = fopen(path, "wb");
  const int S = 3;
  fprintf(f, "P5\n%d %d\n255\n", cv::W * S, cv::H * S * 2 + 6);
  for (int y = 0; y < cv::H * S; y++)
    for (int x = 0; x < cv::W * S; x++) fputc(cv::shownWhite(x / S, y / S) ? 235 : 25, f);
  for (int y = 0; y < 6 * cv::W * S; y++) fputc(128, f);
  static const uint8_t G[4] = {25, 95, 170, 235};
  for (int y = 0; y < cv::H * S; y++)
    for (int x = 0; x < cv::W * S; x++) fputc(G[cv::px[(y / S) * cv::W + x / S]], f);
  fclose(f);
  frameNo++;
}

static Input none() { Input in; memset(&in, 0, sizeof in); in.ms = ms; return in; }
static void run(int steps, int stepMs = 100) {
  for (int i = 0; i < steps; i++) { ms += stepMs; Input in = none(); uiFrame(in, world); }
}
static void press(const char* what) {
  Input in = none();
  if (!strcmp(what, "press")) in.press = true;
  else if (!strcmp(what, "back")) in.back = true;
  else if (!strcmp(what, "left")) in.left = true;
  else if (!strcmp(what, "right")) in.right = true;
  else if (!strcmp(what, "up")) in.up = true;
  else if (!strcmp(what, "down")) in.down = true;
  ms += 50;
  in.ms = ms;
  uiFrame(in, world);
  run(2);
}
int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : "/tmp/einksim";
  settingsDefaults(gSettings);
  const uint32_t T0 = 1764489600 + 8 * 3600 - 22 * 3600;   // so T0 + 22h is midnight local (tz -8)
  memset(&world, 0, sizeof world);
  world.now = T0 + 6 * 3600;        // 22:00 local at tz -8
  world.tz = -8 * 3600;
  world.timeOk = true;
  world.weatherCode = -1;
  world.battPct = 76;
  world.ble = true;

  // ---- assets ----
  for (const char* n : {"icons", "items", "bg_day", "bg_dawn", "bg_dusk", "bg_night"}) {
    const GSheet* s = gsheetBuiltin(n);
    CHECK(s && s->g, "built-in %s present", n);
  }
  for (int sp = 0; sp < SP_COUNT; sp++) {   // tinted Glytch and Bitrot use the plain art here
    const GSheet& s = gsheet(SPECIES[speciesBase(sp)].sheet);
    CHECK(s.w == 64 && s.h == 64 && s.n == 8, "%s is 64px x8", SPECIES[sp].sheet);
  }
  // upload checks
  {
    size_t n = gsprSize(64, 64, 8);
    uint8_t* d = (uint8_t*)calloc(1, n);
    memcpy(d, "GSPR", 4); d[4] = 1; d[5] = 64; d[6] = 64; d[7] = 8;
    CHECK(gsprWhyNot("mote", d, n) == nullptr, "a 64x64x8 upload for mote is fine");
    CHECK(gsprWhyNot("icons", d, n) != nullptr, "...but not for icons");
    CHECK(gsprWhyNot("mote", d, n - 1) != nullptr, "a truncated upload is refused");
    d[5] = 48;
    CHECK(gsprWhyNot("mote", d, gsprSize(48, 64, 8)) != nullptr, "wrong frame size refused");
    free(d);
  }
  // phone clock and weather commands
  {
    char out[256];
    apiCommand("time 1764600000 -28800", out, sizeof out);
    CHECK(phoneTime == 1764600000u && strstr(out, "true"), "time command: %s", out);
    apiCommand("weather 61 12.5 1 Springfield", out, sizeof out);
    CHECK(phoneWeather == 61 && strstr(out, "true"), "weather command: %s", out);
    apiCommand("time 5 0", out, sizeof out);
    CHECK(strstr(out, "false") != nullptr, "a silly time is refused");
    world.now = T0 + 6 * 3600;
    world.weatherCode = -1;
  }

  // ---- a pet, through the screens ----
  petNew(pet, world.now, 1, 99);
  uiInit(&pet);
  run(3);
  save("egg_night");
  // hatch and grow to a child
  Mods m;
  world.now += 3600 * 2;
  petTick(pet, world.now, world.tz, m);
  run(2);
  save("hatching");
  run(80);
  pet.species = SP_PRISMITE;
  pet.hunger = 2; pet.strength = 3; pet.energy = 3; pet.poop = 2;
  world.now = T0 + 20 * 3600;   // 12:00
  world.weatherCode = 0;
  world.tempC = 14;
  pet.asleep = 0;
  run(3);
  save("home_day");
  for (int i = 0; i < 4; i++) press("right");
  save("cursor_link");
  for (int i = 0; i < 3; i++) press("left");
  press("press");  // feed
  save("feed_menu");
  press("press");  // meat
  for (int i = 0; i < 6; i++) { ms += 520; Input in = none(); uiFrame(in, world); if (i == 1 || i == 3) save("eating"); }
  // status pages
  run(2);
  for (int i = 0; i < 12; i++) press("left");
  press("right"); press("left");  // slot 0 is status
  // walk to slot 0 explicitly
  {
    // cursor wraps over 10 slots; after the presses above we don't know, so go via status
  }
  press("press");
  save("status_or_menu");
  press("back");
  // training
  world.now = T0 + 22 * 3600;
  world.weatherCode = 61;   // rain
  run(2);
  save("home_rain");
  // battle vs wild: find the battle slot by scanning
  for (int k = 0; k < 10; k++) {
    press("right");
  }
  // (cursor back where it was) open battle via the menu id: press until a battle menu shows
  // simpler: call the CPU battle through the duel API, which uses the same screen
  {
    char out[512];
    apiCommand("duel 4 3 2 30 12345 RIVAL", out, sizeof out);
    CHECK(strstr(out, "true") != nullptr, "duel accepted: %s", out);
    run(1);
    save("battle_intro");
    for (int i = 0; i < 40; i++) { ms += 260; Input in = none(); uiFrame(in, world); if (i == 10 || i == 13 || i == 16) save("battle_round"); }
    run(20, 260);
    save("battle_after");
  }
  // night, lights off, asleep
  world.now = T0 + 7 * 3600;   // 23:00
  world.weatherCode = 0;
  pet.asleep = 1; pet.lightsOn = 0;
  run(40, 600);
  save("night_lights_off");
  pet.lightsOn = 1;
  run(2);
  save("night_asleep");
  // dawn, dusk, snow
  pet.asleep = 0;
  world.now = T0 + 14 * 3600; world.weatherCode = 73;   // 06:00 snow
  run(2); save("dawn_snow");
  world.now = T0 + 26 * 3600 + 1800; world.weatherCode = 45;   // 18:30 fog
  run(2); save("dusk_fog");
  // every creature on the day scene
  world.now = T0 + 20 * 3600; world.weatherCode = 2;
  for (int sp = 1; sp < SP_COUNT; sp++) {
    if (speciesBase(sp) != sp) continue;   // a tint: the same picture as its base here
    pet.species = sp;
    run(1);
    char tag[32];
    snprintf(tag, sizeof tag, "sp_%s", SPECIES[sp].sheet);
    save(tag);
  }
  // the input test screen, through the settings menu
  pet.species = SP_PRISMITE;
  press("left");   // the cursor was left on the call slot (9); settings is 8
  press("press");
  for (int i = 0; i < 13; i++) press("down");
  press("press");
  save("input_test");
  press("press"); press("press"); press("press");
  // past pets: back in the settings menu after the input test, one row up
  {
    memset(&gHistory, 0, sizeof gHistory);
    Pet q = {};
    uint32_t t0 = 1767225600;
    petNew(q, t0, 3, 1);
    const int path[] = {SP_MOTE, SP_NEBBIT, SP_PRISMITE, SP_HEXMOTH, SP_VOIDMANTIS, SP_ECLIPSAR};
    const uint32_t at[] = {600, 4200, 90000, 220000, 400000, 640000};
    for (int i = 0; i < 6; i++) { q.species = path[i]; q.lastTick = t0 + at[i]; historyEvolved(q); }
    q.lastTick = t0 + 800000; q.ageMin = 800000 / 60; q.totalMistakes = 3; q.totalBattles = 37; q.totalWins = 29;
    historyEnded(q, DEATH_OLD_AGE);
    press("up");
    press("press");
    save("history");
    CHECK(uiBusy(), "past pets open");
  }
  press("back");
  press("back");
  // death
  pet.alive = 0;
  gPetDied = true;
  run(3);
  save("death");

  printf("%s (%d failures), %d frames, saves %d\n", fails ? "FAILED" : "ok", fails, frameNo, saves);
  return fails ? 1 : 0;
}
