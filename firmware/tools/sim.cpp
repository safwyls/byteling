// Desktop harness: game-rule tests plus scripted UI runs rendered to PNG frames.
//   build: g++ -O1 -g -std=c++17 -fsanitize=address,undefined -Ibyteling tools/sim.cpp 
//       byteling/{pet,species,battle,gfx,sprites,scene,ui,settings,sprite_data}.cpp -o /tmp/sim
//   /tmp/sim <outdir>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "battle.h"
#include "gfx.h"
#include "logo.h"
#include "host.h"
#include "pet.h"
#include "scene.h"
#include "sprites.h"
#include "ui.h"
#include "api.h"
#include "battery.h"
#include "history.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---- host stubs ----
static Pet pet;
static World world;
static int saves = 0, scans = 0, sleeps = 0;
static uint32_t rngState = 12345;
static std::string customDir;
void hostSave() { saves++; }
// Sound: counted, so the run can check the game asked for them. The tall layout stands in for the
// AMOLED-1.8, the board with a speaker (so the 172-row screens stay as they are).
int soundCount[SND_COUNT];
int musicFrames[MUS_COUNT];
void hostSound(uint8_t id) { if (id < SND_COUNT) soundCount[id]++; }
void hostMusic(uint8_t id) { if (id < MUS_COUNT) musicFrames[id]++; }
bool hostHasSpeaker() { return UI_TALL; }
void hostApplySettings() {}
void hostWifiSetup() { world.wifi = NET_SETUP_AP; world.apState = 2; strcpy(world.apName, "BYTELING-1A2B"); }
void hostWifiSync() {}
void hostLinkScan(bool on) { scans += on; }
void hostLinkChallenge(uint32_t) {}
void hostLinkAnswer(bool) {}
static int giftsOut = 0, lastGiftItem = -1;
bool hostLinkGift(uint32_t, uint8_t item) { giftsOut++; lastGiftItem = item; return true; }
void hostSleepNow() { sleeps++; }
void hostNewEgg() { petNew(pet, world.now, pet.generation + 1, 77); }
Pet& hostPet() { return pet; }
const World& hostWorld() { return world; }
static int settingsChanges = 0;
void hostSettingsChanged(bool) { settingsChanges++; }
static int petReplaced = 0;
void hostPetReplaced() { petReplaced++; uiInit(&pet); }
uint32_t phoneTime = 0;
int phoneWeather = -1;
void hostSetTime(uint32_t t, int32_t) { phoneTime = t; }
void hostSetWeather(int code, float, bool, const char*) { phoneWeather = code; }
uint32_t hostRandom() { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return rngState; }
bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  if (customDir.empty()) return false;
  std::string p = customDir + "/" + name + ".spr";
  FILE* f = fopen(p.c_str(), "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  *data = (uint8_t*)malloc(n);
  *len = fread(*data, 1, n, f);
  fclose(f);
  return true;
}

// ---- frame capture (PPM; converted to PNG by the script) ----
static std::string outDir;
static int frameNo = 0;
static void save(const char* tag) {
  char path[512];
  snprintf(path, sizeof path, "%s/%03d_%s.ppm", outDir.c_str(), frameNo++, tag);
  FILE* f = fopen(path, "wb");
  fprintf(f, "P6 %d %d 255\n", gfx::W, gfx::H);
  for (int i = 0; i < gfx::W * gfx::H; i++) {
    uint16_t c = gfx::fb[i];
    uint8_t rgb[3] = {(uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

static uint32_t ms = 1000;
static void frame(Input in = Input()) {
  in.ms = ms;
  uiFrame(in, world);
  ms += 33;
}
static void run(int n) { for (int i = 0; i < n; i++) frame(); }
static void press() { Input i = {}; i.press = true; frame(i); }
static void dbl() { Input i = {}; i.dbl = true; frame(i); }
static void tiltR(int k = 1) { for (int j = 0; j < k; j++) { Input i = {}; i.tiltR = true; frame(i); } }

// A fake SD card for the UI (card.cpp itself is tested in tools/card_test.cpp).
static bool simCard = false;
static int simRestored = -1, simBackups = 0;
int hostCardStatus(char* l, size_t n) {
  if (!simCard) return -1;
  snprintf(l, n, "CARD 29 GB FREE");
  return 1;
}
bool hostCardMount() { return simCard; }
bool hostCardBackupNow() { simBackups++; return true; }
int hostCardBackups(char labels[][24], int max) {
  if (max < 2) return 0;
  strcpy(labels[0], "BYTE (HERE)");
  strcpy(labels[1], "MOTE (S3)");
  return 2;
}
bool hostCardRestore(int i, const char** err) { simRestored = i; *err = nullptr; return true; }
// Step counting: off unless a test turns it on (it adds a settings row the scripts would trip on).
static bool simSteps = false;
bool hostCountsSteps() { return simSteps; }

static void tap0(int x, int y) { Input i = {}; i.tap = true; i.tx = (int16_t)x; i.ty = (int16_t)y; frame(i); }
static void tiltL(int k = 1) { for (int j = 0; j < k; j++) { Input i = {}; i.tiltL = true; frame(i); } }

static void home() {
  run(300);
  dbl(); run(2); dbl(); run(2); dbl(); run(2);
}
// cursor -1 after home(); first press shows slot 0, then tilt right n times
static void slot(int n) { dbl(); run(2); press(); run(2); tiltR(n); run(2); }

static const char* apiBufSettings() { static char b[1024]; apiSettings(b, sizeof b); return b; }
static const char* apiBufState() { static char b[2048]; apiState(b, sizeof b); return b; }
static void tickTo(uint32_t t) {
  Mods m;
  world.now = t;
  petTick(pet, t, world.tz, m);
}

int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : "/tmp/simout";
  if (argc > 2) customDir = argv[2];
  static uint16_t fb[gfx::W * gfx::H];
  gfx::fb = fb;
  settingsDefaults(gSettings);
  memset(&world, 0, sizeof world);
  world.tz = -8 * 3600;
  world.timeOk = true;
  world.weatherCode = 0;
  world.tempC = 14;
  world.wifi = NET_ONLINE;
  strcpy(world.ip, "192.168.1.42");
  strcpy(world.host, "byteling-1a2b");
  world.battPct = 72;

  // ---------- rules ----------
  uint32_t T0 = 1767268800;  // 2026-01-01 12:00 UTC = 04:00 local
  petNew(pet, T0, 1, 99);
  CHECK(petValid(pet), "new pet invalid");
  CHECK(sizeof(Pet) < 1024, "pet blob is %zu bytes", sizeof(Pet));
  tickTo(T0 + 9 * 60);
  CHECK(pet.species == SP_EGG, "hatched too early");
  {  // what hatches: the lights decide, at any hour (04:10 local here)
    Pet g = pet;
    petTick(g, T0 + 10 * 60, world.tz, Mods());
    CHECK(g.species == SP_GRIT, "night, lights on: Grit (species %d)", g.species);
    Pet d = pet;
    d.lastTick += 8 * 3600; d.born += 8 * 3600;   // the same egg at 12:09 local, lights off
    petSetLights(d, false);
    petTick(d, d.lastTick + 60, world.tz, Mods());
    CHECK(d.species == SP_MOTE, "by day, lights off: Mote (species %d)", d.species);
    gPetEvolvedFrom = -1;
  }
  petSetLights(pet, false);
  tickTo(T0 + 10 * 60);
  CHECK(pet.species == SP_MOTE && gPetEvolvedFrom == SP_EGG, "night, lights off: Mote at 10 min (species %d)", pet.species);
  petSetLights(pet, true);
  gPetEvolvedFrom = -1;
  // feeding
  int h = pet.hunger;
  CHECK(petFeedMeat(pet) == ACT_OK && pet.hunger == h + 1, "meat");
  while (pet.hunger < 4) petFeedMeat(pet);
  CHECK(petFeedMeat(pet) == ACT_OVERFED && pet.overfeed == 1, "overfeed");
  // neglect makes a care mistake after 15 min of an empty heart
  Pet q = pet;
  q.hunger = 0; q.hungerCall = 0;
  Mods m;
  uint32_t t = q.lastTick;
  petTick(q, t + 16 * 60, world.tz, m);
  CHECK(q.mistakes >= 1, "hunger call should become a mistake (mistakes %d)", q.mistakes);
  // weight forks: a Baby I fed only when it calls ends lean; one kept full and given extra is heavy
  {
    auto babyHour = [&](int species, int extraEvery) {
      Pet b = pet;
      b.species = (uint8_t)species; b.stageMin = 0; b.mistakes = 0; b.overfeed = 0; b.weight = 5;
      b.hunger = b.strength = 1; b.hungerT = 4 * 4; b.strengthT = 5 * 4; b.sick = 0; b.poop = 0;
      uint32_t tm = b.lastTick;
      for (int i = 0; i < 70 && b.species == species; i++) {
        tm += 60;
        petTick(b, tm, world.tz, Mods());
        if (b.species != species) break;
        if (extraEvery < 0) {   // only when it calls
          if (!b.hunger) petFeedMeat(b);
          if (!b.strength) petFeedProtein(b);
        } else {                // kept full, and a snack past full every extraEvery minutes
          while (b.hunger < 4) petFeedMeat(b);
          while (b.strength < 4) petFeedProtein(b);
          if (extraEvery && i % extraEvery == 0) petFeedMeat(b);
        }
      }
      return b;
    };
    Pet lean = babyHour(SP_MOTE, -1), full = babyHour(SP_MOTE, 0), extra = babyHour(SP_MOTE, 10);
    CHECK(lean.species == SP_LUMIVEIL, "Mote fed only on call -> Lumiveil (species %d, %d g)", lean.species, lean.weight);
    CHECK(full.species == SP_NEBBIT || full.species == SP_LUMIVEIL, "Mote kept full: either way (%d g)", full.weight);
    CHECK(extra.species == SP_NEBBIT, "Mote kept full + extra -> Nebbit (species %d, %d g)", extra.species, extra.weight);
    Pet g1 = babyHour(SP_GRIT, -1), g2 = babyHour(SP_GRIT, 10);
    CHECK(g1.species == SP_KINDLET && g2.species == SP_GRAVLET, "Grit: lean Kindlet, heavy Gravlet (%d, %d)", g1.species, g2.species);
    Pet w = babyHour(SP_WICKIT, 10);
    CHECK(w.species == SP_SPINNET, "a Wickit from before the moth line was retired still -> Spinnet (species %d)", w.species);
    Pet n = pet;
    n.species = SP_MOTE; n.stageMin = 0; n.mistakes = 0; n.hunger = n.strength = 0; n.hungerCall = n.strengthCall = 0;
    petTick(n, n.lastTick + 61 * 60, world.tz, Mods());
    CHECK(n.species == SP_SMOGLET, "a neglected Baby I -> Smoglet (species %d, %d mistakes)", n.species, n.mistakes);
  }
  // mote -> nebbit after an hour: kept full with a snack past full now and then
  for (uint32_t tm = T0 + 11 * 60; tm <= T0 + 70 * 60 + 60 && pet.species == SP_MOTE; tm += 60) {
    tickTo(tm);
    if (pet.species != SP_MOTE) break;
    while (pet.hunger < 4) petFeedMeat(pet);
    while (pet.strength < 4) petFeedProtein(pet);
    if ((tm / 60) % 10 == 0) petFeedMeat(pet);
  }
  tickTo(T0 + 70 * 60 + 60);
  CHECK(pet.species == SP_NEBBIT, "a well-fed mote should become nebbit (species %d, %d g)", pet.species, pet.weight);
  gPetEvolvedFrom = -1;
  // sleep window and lights call (Nebbit sleeps 20:00 - 9:00 local)
  Pet s2 = pet;
  uint32_t evening = T0 + (20 - 4) * 3600 + 120;  // 20:02 local
  s2.hunger = s2.strength = 4;
  petTick(s2, evening, world.tz, m);
  CHECK(s2.asleep, "should be asleep at 20:02 (asleep %d)", s2.asleep);
  int before = s2.mistakes;
  petTick(s2, evening + 61 * 60, world.tz, m);
  CHECK(s2.mistakes == before + 1, "lights left on an hour = 1 mistake (%d -> %d)", before, s2.mistakes);
  // sleep schedules: each line keeps its own hours; the glitch line is restless
  {
    // every form that sleeps on a schedule has hours of its own
    bool unique = true;
    for (int a = 0; a < SP_COUNT; a++)
      for (int b2 = a + 1; b2 < SP_COUNT; b2++) {
        const Species &x = SPECIES[a], &y = SPECIES[b2];
        if (x.restless || y.restless || x.bedHour == x.wakeHour || y.bedHour == y.wakeHour) continue;
        if (x.bedHour == y.bedHour && x.wakeHour == y.wakeHour) unique = false;
      }
    CHECK(unique, "every scheduled form has its own bed and wake hours");
    Pet z = pet;
    auto sleeps = [&](int sp, int hh, int mm) { z.species = (uint8_t)sp; return petSleepAt(z, hh * 60 + mm, 20000); };
    CHECK(sleeps(SP_KINDLET, 19, 30) == SS_SLEEP && sleeps(SP_SPINNET, 20, 30) == SS_AWAKE, "meteor to bed before moth");
    CHECK(sleeps(SP_BOLIDAX, 5, 30) == SS_AWAKE && sleeps(SP_HEXMOTH, 9, 30) == SS_SLEEP, "meteor up early, moth late");
    CHECK(sleeps(SP_HEXMOTH, 23, 30) == SS_AWAKE && sleeps(SP_HEXMOTH, 0, 30) == SS_SLEEP, "hexmoth up until midnight");
    CHECK(sleeps(SP_NOCTARCH, 1, 30) == SS_AWAKE && sleeps(SP_NOCTARCH, 10, 30) == SS_SLEEP, "noctarch keeps the latest hours");
    CHECK(sleeps(SP_MOTE, 3, 0) == SS_AWAKE, "a Baby I never sleeps");
    // a restless Glytch over two weeks: naps by day, a wandering night, sometimes up in it
    int naps = 0, upNights = 0, napsOutOfHours = 0, nightsAsleep = 0;
    z.species = SP_GLYTCH_MOTH;
    for (int d = 0; d < 14; d++) {
      bool up = false, nap = false, slept = false;
      for (int mm = 0; mm < 1440; mm++) {
        SleepState st = petSleepAt(z, mm, 20000 + d);
        if (st == SS_NAP) { nap = true; if (mm < 10 * 60 || mm >= 22 * 60) napsOutOfHours++; }
        if (st == SS_UP_AT_NIGHT) up = true;
        if (st == SS_SLEEP && mm == 4 * 60) slept = true;
      }
      naps += nap; upNights += up; nightsAsleep += slept || up;
    }
    CHECK(naps >= 10 && upNights >= 3 && upNights <= 11 && napsOutOfHours == 0 && nightsAsleep == 14,
          "restless: naps on %d of 14 days, up at night on %d, asleep every night", naps, upNights);
    Pet other = z;
    other.born += 86400 * 3 + 777;
    int differ = 0;
    for (int mm = 0; mm < 1440; mm += 5) differ += petSleepAt(z, mm, 20000) != petSleepAt(other, mm, 20000);
    CHECK(differ > 0, "two restless pets don't share a schedule");
    // living through a restless day: naps don't call for the lights or start a new walking day, and a
    // wakeful spell at night leaves the lights off
    Pet r = pet;
    r.species = SP_GLYTCH; r.alive = 1; r.asleep = 0; r.hunger = r.strength = 4; r.sick = r.injured = 0; r.poop = 0;
    r.mistakes = 0; r.lightsOn = 1; r.stepEnergy = 1;
    int64_t localNow = (int64_t)r.lastTick + world.tz;
    int32_t today = (int32_t)((localNow - (((localNow / 60) % 1440) * 60)) / 86400);
    uint32_t midnight = (uint32_t)((int64_t)today * 86400 - world.tz);
    int napStart = -1;
    for (int mm = 10 * 60; mm < 22 * 60 && napStart < 0; mm++)
      if (petSleepAt(r, mm, today) == SS_NAP) napStart = mm;
    CHECK(napStart >= 0, "a restless Glytch naps on its first day");
    if (napStart >= 0) {
      r.lastTick = midnight + (uint32_t)(napStart - 5) * 60;
      Mods calm; calm.mortal = false;
      petTick(r, r.lastTick + 10 * 60, world.tz, calm);
      CHECK(r.asleep == 2 && !petCalling(r) && r.lightsOn, "napping with the lights on, not calling (asleep %d)", r.asleep);
      int napEnd = napStart;
      while (petSleepAt(r, napEnd, today) == SS_NAP) napEnd++;
      petTick(r, midnight + (uint32_t)(napEnd + 2) * 60, world.tz, calm);
      CHECK(r.asleep == 0 && r.mistakes == 0 && r.stepEnergy == 1, "woke from a nap: no mistake, same walking day");
    }
    int up = -1, upDay = today;
    for (int d = 0; d < 7 && up < 0; d++)
      for (int mm = 0; mm < 6 * 60 && up < 0; mm++)
        if (petSleepAt(r, mm, today + d) == SS_UP_AT_NIGHT) { up = mm; upDay = today + d; }
    CHECK(up >= 0, "up at night within a week");
    if (up >= 0) {
      uint32_t night = (uint32_t)((int64_t)upDay * 86400 - world.tz);
      r.asleep = 1; r.lightsOn = 0; r.mistakes = 0; r.hunger = r.strength = 4;
      r.lastTick = night + (uint32_t)(up - 30) * 60;
      Mods calm; calm.mortal = false;
      petTick(r, night + (uint32_t)(up + 2) * 60, world.tz, calm);
      CHECK(r.asleep == 0 && !r.lightsOn, "up in the night with the lights still off");
      petTick(r, night + (uint32_t)(up + 50) * 60, world.tz, calm);
      CHECK(r.asleep == 1 && !r.lightsOn && r.mistakes == 0, "back to sleep in the dark, no mistake");
    }
  }
  // walking: 1000 steps per point, at most half the full energy a day, reset when it wakes
  {
    Pet w = pet;
    w.species = SP_NEBULISK;  // adult: 4 energy, walking gives up to 2 (sleeps 22:00 - 8:00)
    w.energy = 1; w.stepEnergy = 0; w.stepCount = 0;
    CHECK(petMaxEnergy(w) == 4 && petStepCap(w) == 2, "adult energy %d, walk cap %d", petMaxEnergy(w), petStepCap(w));
    CHECK(petAddSteps(w, 999) == 0 && w.stepCount == 999 && w.energy == 1, "999 steps: nothing yet (%u)", w.stepCount);
    CHECK(petAddSteps(w, 1) == 1 && w.energy == 2 && w.stepEnergy == 1 && w.stepCount == 0, "1000 steps: one point");
    CHECK(petAddSteps(w, 5400) == 1 && w.energy == 3 && w.stepEnergy == 2, "the day's cap holds (energy %d)", w.energy);
    CHECK(w.stepCount == 0 && petAddSteps(w, 3000) == 0 && w.stepCount == 0, "nothing banks past the cap");
    Pet f = w;
    f.energy = 4; f.stepEnergy = 0;
    CHECK(petAddSteps(f, 3000) == 0 && f.stepCount == 0 && f.stepEnergy == 0, "nothing banks with energy full");
    f.energy = 3;
    CHECK(petAddSteps(f, 2500) == 1 && f.energy == 4 && f.stepCount == 0, "stops at full energy");
    Pet c = w;
    c.species = SP_PRISMITE;  // child: 3 energy, walking gives 1
    c.energy = 0; c.stepEnergy = 0;
    CHECK(petStepCap(c) == 1 && petAddSteps(c, 4000) == 1 && c.energy == 1, "child: one point a day");
    Pet b = w;
    b.species = SP_NEBBIT;
    b.energy = 0; b.stepEnergy = 0;
    CHECK(petStepCap(b) == 0 && petAddSteps(b, 4000) == 0, "babies have no energy to walk for");
    Pet d = w;
    d.alive = 0; d.energy = 0; d.stepEnergy = 0;
    CHECK(petAddSteps(d, 4000) == 0, "the dead don't walk");
    // waking up resets the day's allowance
    Mods calm; calm.mortal = false;
    w.asleep = 1; w.hunger = w.strength = 4; w.lightsOn = 0;
    w.stepCount = 400;
    w.lastTick = T0 + 3 * 3600 + 58 * 60;          // 07:58 local
    petTick(w, w.lastTick + 4 * 60, world.tz, calm); // 08:02
    CHECK(!w.asleep && w.stepEnergy == 0 && w.stepCount == 0, "woke with a fresh allowance (asleep %d, earned %d)",
          w.asleep, w.stepEnergy);
    Pet w2 = w;
    w2.stepEnergy = 1;
    petTick(w2, w2.lastTick + 3600, world.tz, calm);  // awake all the while: the allowance stays
    CHECK(w2.stepEnergy == 1, "the allowance lasts the day");
  }
  // energy treats: a gift that gives one energy point when used
  {
    CHECK(offsetof(Pet, energyTreats) == 11 && sizeof(Pet) == 280, "energy treats sit in the old padding");
    CHECK(itemFromName("energy") == ITEM_ENERGY && itemFromName("pill") == ITEM_PILL && itemFromName("cake") < 0, "item names");
    Pet e = pet;
    e.species = SP_NEBULISK; e.alive = 1; e.asleep = 0; e.sick = e.injured = 0;
    e.energy = 2; e.energyTreats = 1;
    CHECK(petUseItem(e, ITEM_ENERGY) == ACT_OK && e.energy == 3 && e.energyTreats == 0, "an energy treat: +1 energy");
    CHECK(petUseItem(e, ITEM_ENERGY) == ACT_NOT_NEEDED && e.energy == 3, "none left");
    e.energyTreats = 1; e.energy = 4;
    CHECK(petUseItem(e, ITEM_ENERGY) == ACT_NOT_NEEDED && e.energyTreats == 1, "kept while energy is full");
    e.energy = 0; e.asleep = 1;
    CHECK(petUseItem(e, ITEM_ENERGY) == ACT_ASLEEP && e.energyTreats == 1 && e.energy == 0, "not while asleep");
    Pet b = e;
    b.species = SP_NEBBIT; b.asleep = 0;
    CHECK(petUseItem(b, ITEM_ENERGY) == ACT_NOT_NEEDED && b.energyTreats == 1, "a baby has no energy to fill");
    CHECK(petItems(e, 7) == nullptr && petItemCount(e, ITEM_ENERGY) == 1, "unknown items have no slot");
  }
  // poop -> sickness -> medic
  Pet s3 = pet;
  s3.asleep = 0;
  s3.lastTick = T0 + 8 * 3600;  // 12:00 local, awake
  s3.poop = 7; s3.poopT = 4;
  s3.hunger = s3.strength = 4;
  petTick(s3, s3.lastTick + 60, world.tz, m);
  CHECK(s3.poop == 8 && s3.sick, "8 poops makes it sick");
  CHECK(petMedic(s3) == ACT_OK && !s3.sick, "medic heals");
  // evolution branches
  {
    Pet e = pet;
    auto at = [&](int sp, int mistakes, int trainings, int overfeed, int weight, int battles, int wins) {
      e.species = (uint8_t)sp; e.mistakes = (uint8_t)mistakes; e.trainings = (uint16_t)trainings;
      e.overfeed = (uint8_t)overfeed; e.weight = (uint16_t)weight; e.battles = (uint16_t)battles; e.wins = (uint16_t)wins;
      return evolveTarget(e);
    };
    // Baby II -> Child, and the Glytch in the colours of its line
    CHECK(at(SP_NEBBIT, 2, 0, 0, 30, 0, 0) == SP_PRISMITE, "nebbit good -> prismite");
    CHECK(at(SP_NEBBIT, 6, 0, 0, 30, 0, 0) == SP_GLYTCH_STARDUST, "nebbit poor -> stardust glytch");
    CHECK(at(SP_LUMIVEIL, 1, 0, 0, 30, 0, 0) == SP_HALOMIR && at(SP_LUMIVEIL, 4, 0, 0, 30, 0, 0) == SP_GLYTCH_AURORA, "lumiveil");
    CHECK(at(SP_SPINNET, 3, 0, 0, 30, 0, 0) == SP_CHRYSALIX && at(SP_SPINNET, 4, 0, 0, 30, 0, 0) == SP_GLYTCH_MOTH, "a retired spinnet keeps its rules");
    CHECK(at(SP_KINDLET, 0, 0, 0, 30, 0, 0) == SP_COMETTE && at(SP_KINDLET, 9, 0, 0, 30, 0, 0) == SP_GLYTCH_METEOR, "kindlet");
    CHECK(at(SP_GRAVLET, 0, 0, 0, 30, 0, 0) == SP_RINGLET && at(SP_GRAVLET, 9, 0, 0, 30, 0, 0) == SP_GLYTCH_GRAVITY, "gravlet");
    CHECK(at(SP_SMOGLET, 0, 0, 0, 30, 0, 0) == SP_GLYTCH, "smoglet -> glytch in its own colours");
    // Child -> Adult: well raised = 12+ trainings, 3 or fewer mistakes, overfed under 8 times
    CHECK(at(SP_PRISMITE, 0, 12, 0, 31, 0, 0) == SP_NEBULISK && at(SP_PRISMITE, 0, 12, 0, 30, 0, 0) == SP_BOREALYX,
          "prismite by weight: over 30 g nebulisk, else borealyx");
    CHECK(at(SP_PRISMITE, 0, 12, 0, 50, 5, 3) == SP_NEBULISK, "battles don't send prismite anywhere now");
    CHECK(at(SP_PRISMITE, 0, 11, 0, 50, 0, 0) == SP_BITROT_STARDUST, "prismite undertrained -> stardust bitrot");
    CHECK(at(SP_PRISMITE, 4, 20, 0, 50, 0, 0) == SP_BITROT_STARDUST, "prismite with 4 mistakes -> bitrot");
    CHECK(at(SP_PRISMITE, 0, 20, 8, 50, 0, 0) == SP_BITROT_STARDUST, "prismite overfed 8 times -> bitrot");
    CHECK(at(SP_HALOMIR, 0, 12, 0, 69, 0, 0) == SP_BOREALYX && at(SP_HALOMIR, 0, 12, 0, 70, 0, 0) == SP_NEBULISK, "halomir by weight");
    CHECK(at(SP_CHRYSALIX, 0, 12, 0, 31, 0, 0) == SP_HEXMOTH && at(SP_CHRYSALIX, 0, 12, 0, 30, 0, 0) == SP_BOREALYX, "a retired chrysalix keeps its rules");
    CHECK(at(SP_COMETTE, 0, 12, 0, 69, 0, 0) == SP_BOLIDAX && at(SP_COMETTE, 0, 12, 0, 70, 0, 0) == SP_PULSYX, "comette by weight");
    CHECK(at(SP_COMETTE, 5, 12, 0, 50, 0, 0) == SP_BITROT_METEOR, "comette poorly raised -> meteor bitrot");
    CHECK(at(SP_RINGLET, 0, 12, 0, 50, 4, 4) == SP_PULSYX && at(SP_RINGLET, 0, 12, 0, 50, 5, 0) == SP_BOLIDAX, "ringlet by battles");
    CHECK(at(SP_GLYTCH, 0, 12, 0, 50, 0, 0) == SP_OCULORD && at(SP_GLYTCH, 0, 5, 0, 50, 0, 0) == SP_BITROT, "glytch");
    CHECK(at(SP_GLYTCH_MOTH, 0, 12, 0, 50, 0, 0) == SP_OCULORD && at(SP_GLYTCH_MOTH, 0, 5, 0, 50, 0, 0) == SP_BITROT_MOTH,
          "a moth glytch keeps its colour as a bitrot");
    // Adult -> Perfect -> Ultimate: battle records, and weight twice
    CHECK(at(SP_NEBULISK, 0, 0, 0, 50, 15, 11) == SP_SERAPHEX, "nebulisk 73%% -> seraphex");
    CHECK(at(SP_NEBULISK, 0, 0, 0, 50, 15, 9) == -1, "nebulisk 60%% stays");
    CHECK(at(SP_BOREALYX, 0, 0, 0, 50, 15, 11) == SP_SERAPHEX, "borealyx -> seraphex");
    CHECK(at(SP_HEXMOTH, 0, 0, 0, 50, 15, 9) == SP_VOIDMANTIS, "a retired hexmoth 60%% -> voidmantis");
    CHECK(at(SP_OCULORD, 0, 0, 0, 50, 15, 11) == SP_SERAPHEX && at(SP_OCULORD, 0, 0, 0, 50, 15, 8) == SP_ABYSSMAW &&
              at(SP_OCULORD, 0, 0, 0, 50, 15, 7) == -1, "oculord: seraphex at 70%%, abyssmaw at 50%%");
    CHECK(at(SP_BITROT_AURORA, 0, 0, 0, 50, 15, 8) == SP_ABYSSMAW, "a tinted bitrot -> abyssmaw");
    CHECK(at(SP_BOLIDAX, 0, 0, 0, 79, 15, 9) == SP_NOVAREX && at(SP_BOLIDAX, 0, 0, 0, 80, 15, 9) == SP_BINARYX, "bolidax by weight");
    CHECK(at(SP_PULSYX, 0, 0, 0, 50, 15, 9) == SP_BINARYX && at(SP_PULSYX, 0, 0, 0, 50, 15, 8) == -1, "pulsyx -> binaryx at 60%%");
    CHECK(at(SP_NOVAREX, 0, 0, 0, 89, 20, 14) == SP_EMPYREAN && at(SP_NOVAREX, 0, 0, 0, 90, 20, 14) == SP_SINGULON &&
              at(SP_NOVAREX, 0, 0, 0, 50, 20, 10) == SP_ECLIPSAR && at(SP_NOVAREX, 0, 0, 0, 50, 20, 9) == -1, "novarex");
    CHECK(at(SP_BINARYX, 0, 0, 0, 50, 20, 14) == SP_SINGULON && at(SP_BINARYX, 0, 0, 0, 50, 20, 13) == SP_ECLIPSAR, "binaryx");
    CHECK(at(SP_VOIDMANTIS, 0, 0, 0, 50, 20, 12) == SP_NOCTARCH && at(SP_VOIDMANTIS, 0, 0, 0, 50, 20, 11) == SP_ECLIPSAR, "a retired voidmantis");
    CHECK(at(SP_SERAPHEX, 0, 0, 0, 50, 20, 14) == SP_EMPYREAN && at(SP_SERAPHEX, 0, 0, 0, 50, 20, 11) == SP_ECLIPSAR &&
              at(SP_SERAPHEX, 0, 0, 0, 50, 20, 10) == SP_ECLIPSAR && at(SP_SERAPHEX, 0, 0, 0, 50, 20, 12) == -1 &&
              at(SP_SERAPHEX, 0, 0, 0, 50, 20, 9) == -1, "seraphex: empyrean at 70%%, eclipsar at 50-59%%");
    CHECK(at(SP_ABYSSMAW, 0, 0, 0, 50, 20, 12) == SP_ECLIPSAR, "abyssmaw");
    CHECK(at(SP_EMPYREAN, 0, 0, 0, 50, 40, 40) == -1 && at(SP_SINGULON, 0, 0, 0, 50, 40, 40) == -1, "ultimates stay");
    // Every form but the retired ones can be reached from the egg, and every evolution lands one stage up.
    bool seen[SP_COUNT] = {};
    seen[SP_EGG] = true;
    bool stageOk = true;
    for (int pass = 0; pass < 8; pass++)
      for (int sp = 0; sp < SP_COUNT; sp++) {
        if (!seen[sp]) continue;
        for (int lights : {0, 1}) for (int mi : {0, 2, 5}) for (int tr : {0, 12})
          for (int of : {0, 9}) for (int wt : {20, 40, 75, 100}) for (int ba : {0, 5, 20}) for (int pct : {0, 55, 65, 75}) {
            e.species = (uint8_t)sp; e.lightsOn = (uint8_t)lights; e.mistakes = (uint8_t)mi; e.trainings = (uint16_t)tr;
            e.overfeed = (uint8_t)of; e.weight = (uint16_t)wt; e.battles = (uint16_t)ba; e.wins = (uint16_t)(ba * pct / 100);
            int to = evolveTarget(e);
            if (to < 0) continue;
            if (to >= SP_COUNT || SPECIES[to].stage != SPECIES[sp].stage + 1) stageOk = false;
            else seen[to] = true;
          }
      }
    int missing = -1, retired = -1;
    for (int sp = 0; sp < SP_COUNT; sp++) {
      if (!seen[sp] && !speciesRetired(sp)) missing = sp;
      if (seen[sp] && speciesRetired(sp)) retired = sp;
    }
    CHECK(missing < 0, "every form is reachable (missing %s)", missing < 0 ? "-" : SPECIES[missing].sheet);
    CHECK(retired < 0, "no new pet reaches a retired form (%s)", retired < 0 ? "-" : SPECIES[retired].sheet);
    bool cpuRetired = false;
    for (uint32_t seed = 1; seed < 400; seed++)
      for (int st = ST_BABY1; st <= ST_ULTIMATE; st++) cpuRetired |= speciesRetired(battleCpu((uint8_t)st, seed).species);
    CHECK(!cpuRetired, "no CPU opponent is a retired form");
    CHECK(stageOk, "every evolution goes one stage up");
    int noArt = -1, noHow = -1;
    for (int sp = 0; sp < SP_COUNT; sp++) {
      if (!sheetGet(SPECIES[sp].sheet).ok()) noArt = sp;
      if (!evolveHow(sp)[0]) noHow = sp;
    }
    CHECK(noArt < 0, "every form has built-in art (%s)", noArt < 0 ? "-" : SPECIES[noArt].sheet);
    CHECK(noHow < 0, "every form says how it's reached (%s)", noHow < 0 ? "-" : SPECIES[noHow].sheet);
    CHECK(speciesBase(SP_GLYTCH_GRAVITY) == SP_GLYTCH && speciesBase(SP_BITROT_MOTH) == SP_BITROT &&
              speciesBase(SP_NOCTARCH) == SP_NOCTARCH && !strcmp(speciesTintName(SP_BITROT_METEOR), "meteor"),
          "tints know their base form");
  }
  // neglect death and the mortal switch
  Pet d = pet;
  d.species = SP_PRISMITE; d.hunger = d.strength = 0; d.neglectMin = 0;
  Mods im; im.mortal = false;
  Pet d2 = d;
  petTick(d2, d2.lastTick + 13 * 3600, world.tz, im);
  CHECK(d2.alive, "immortal pets don't die");
  // difficulty levels: how long a starving pet lasts, and how long a call waits
  {
    int64_t day = ((int64_t)T0 + world.tz) / 86400 * 86400 - world.tz;   // local midnight
    uint32_t eight = (uint32_t)(day + 8 * 3600 + 86400);                 // 08:00 local, awake
    auto starve = [&](uint8_t diff, uint32_t mins) {
      Pet q = pet;
      q.species = SP_PRISMITE; q.alive = 1; q.asleep = 0; q.hunger = q.strength = 0; q.neglectMin = 0;
      q.sick = q.injured = 0; q.poop = 0; q.lastTick = eight;
      Mods md; md.difficulty = diff;
      petTick(q, eight + mins * 60, world.tz, md);
      return q;
    };
    CHECK(!starve(DIFF_NORMAL, 725).alive, "normal: 12 h starving kills");
    CHECK(starve(DIFF_EASY, 725).alive, "easy: 12 h starving doesn't kill");
    CHECK(!starve(DIFF_HARD, 485).alive && starve(DIFF_NORMAL, 485).alive, "hard: 8 h kills, normal survives it");
    auto callTest = [&](uint8_t diff, uint32_t mins) {
      Pet q = pet;
      q.species = SP_PRISMITE; q.alive = 1; q.asleep = 0; q.hunger = 0; q.strength = 4; q.mistakes = 0;
      q.hungerCall = 0; q.sick = q.injured = 0; q.poop = 0; q.lastTick = eight;
      Mods md; md.difficulty = diff;
      petTick(q, eight + mins * 60, world.tz, md);
      return (int)q.mistakes;
    };
    CHECK(callTest(DIFF_NORMAL, 20) == 1 && callTest(DIFF_EASY, 20) == 0 && callTest(DIFF_EASY, 50) == 1 &&
              callTest(DIFF_HARD, 12) == 1 && callTest(DIFF_NORMAL, 12) == 0,
          "call windows: normal 15, easy 45, hard 10 min");
    auto hearts = [&](uint8_t diff) {
      Pet q = pet;
      q.species = SP_PRISMITE; q.alive = 1; q.asleep = 0; q.hunger = q.strength = 4; q.lastTick = eight;
      q.hungerT = 60 * 4; q.strengthT = 50 * 4;
      Mods md; md.difficulty = diff;
      petTick(q, eight + 2 * 3600, world.tz, md);
      return q.hunger + q.strength;
    };
    CHECK(hearts(DIFF_EASY) > hearts(DIFF_NORMAL) && hearts(DIFF_NORMAL) > hearts(DIFF_HARD),
          "hearts drain slower on easy (%d easy, %d normal, %d hard)", hearts(DIFF_EASY), hearts(DIFF_NORMAL), hearts(DIFF_HARD));
    bool w = false;
    CHECK(apiSet("difficulty", "easy", w) && gSettings.difficulty == DIFF_EASY && apiSet("difficulty", "2", w) &&
              gSettings.difficulty == DIFF_HARD && !apiSet("difficulty", "nightmare", w),
          "set difficulty by name or number");
    gSettings.difficulty = DIFF_NORMAL;
    petTick(pet, pet.lastTick, world.tz, Mods());   // back to normal rules for the rest of the run
  }
  // battles are deterministic
  Fighter a = battleCpu(ST_ADULT, 5), b = battleCpu(ST_ADULT, 6);
  BattleResult r1 = battleRun(a, b, 4242, 0, 0), r2 = battleRun(a, b, 4242, 0, 0);
  CHECK(memcmp(&r1, &r2, sizeof r1) == 0, "battle not deterministic");
  int aw = 0;
  Fighter strong = a, weak = b;
  strong.power = 140; weak.power = 40;
  for (uint32_t sd = 1; sd < 400; sd++) aw += battleRun(strong, weak, sd, 0, 0).aWins;
  CHECK(aw > 300, "stronger side should usually win (%d/399)", aw);
  // a week away is caught up, a year away is capped
  Pet lw = pet;
  uint32_t mins = petTick(lw, lw.lastTick + 365u * 86400u, world.tz, im);
  CHECK(mins == 7 * 1440, "catch-up capped at a week (%u)", mins);
  // sprites: built-ins and a custom override
  const Sheet& sh = sheetGet("nebulisk");
#if SPRITES_HD
  constexpr int CREATURE_PX = 60;   // the AMOLED-1.8 build's own sheets
  CHECK(sheetGet("icons36").w == 36 && sheetGet("icons48").w == 48 && sheetGet("items48").w == 48, "HD icon and item sheets");
  { Sheet t; t.n = 8; t.w = t.h = 60; CHECK(sprAcceptable("mote", t), "60 px creature accepted where it's the built-in size"); }
#else
  constexpr int CREATURE_PX = 48;
#endif
  CHECK(!customDir.empty() || (sh.w == CREATURE_PX && sh.n == 8 && !sh.custom), "built-in sheet");
  for (const char* bg : {"bg_dawn", "bg_day", "bg_dusk", "bg_night"}) {
    const Sheet& b = sheetGet(bg);
    CHECK(b.w == 160 && b.h == 58 && b.n == 1, "background %s is 160x58 (%dx%d)", bg, b.w, b.h);
  }
  {  // shape rules for uploads
    Sheet t;
    t.n = 17; t.w = t.h = 12; CHECK(sprAcceptable("icons", t), "12 px icons still accepted");
    t.w = t.h = 24; CHECK(sprAcceptable("icons", t), "24 px icons accepted");
    t.w = t.h = 48; CHECK(!sprAcceptable("icons", t), "48 px icons rejected");
    t.n = 1; t.w = 160; t.h = 58; CHECK(sprAcceptable("bg_day", t), "160x58 scene accepted");
    t.h = 60; CHECK(!sprAcceptable("bg_day", t), "wrong-size scene rejected");
    t.n = 8; t.w = 48; t.h = 40; CHECK(!sprAcceptable("mote", t), "non-square creature rejected");
    t.w = t.h = 64; const char* why = sprWhyNot("mote", t);
    CHECK(why && strstr(why, "64 px"), "64 px creature rejected with its size named (%s)", why ? why : "-");
    t.w = t.h = 96; CHECK(sprWhyNot("mote", t) == nullptr, "96 px creature has no complaint");
  }
  CHECK(sheetGet("icons").n == I_COUNT, "icons frame count");
  CHECK(sheetGet("items").n == T_COUNT, "items frame count");
  uint8_t bad[12] = {'B', 'S', 'P', 'R', 1, 32, 32, 8};
  Sheet tmp;
  CHECK(!sprParse(bad, sizeof bad, tmp), "short .spr must be rejected");
  CHECK(!sprNameOk("../x") && sprNameOk("mote"), "sprite names");
  if (!customDir.empty()) {
    sheetForget("mote");
    CHECK(sheetGet("mote").custom, "custom override for mote should load from %s", customDir.c_str());
  }

  // ---------- scripted UI ----------
  gPetEvolvedFrom = -1;
  gPetDied = false;
  petNew(pet, T0, 1, 99);
  world.now = T0 + 3600 * 10;  // 14:00 local
  pet.lastTick = world.now;
  pet.species = SP_PRISMITE; pet.hunger = 2; pet.strength = 1; pet.energy = 3; pet.weight = 22; pet.poop = 2;
  pet.trainings = 9; pet.battles = 4; pet.wins = 3; pet.stageMin = 600;
  pet.items[ITEM_TREAT] = 1;
  uiInit(&pet);
  run(30); save("home_day");
  slot(2); run(3); save("cursor_train");
  slot(1); press(); run(3); save("feed_menu");
  press(); run(20); save("eating");
  home();
  slot(0); press(); run(2);
  for (int k = 0; k < 5; k++) { char tag[16]; snprintf(tag, sizeof tag, "status_%d", k + 1); save(tag); press(); run(2); }
  home();
  {  // walking shown on the energy page, and offered when it's out of energy
    simSteps = true;
    uint8_t keepE = pet.energy;
    pet.energy = 1; pet.stepEnergy = 0; pet.stepCount = 620;
    slot(0); press(); run(2); press(); run(2); press(); run(2); save("status_walk"); home();
    uiSetTouch(true); tap0(32, 12); run(2); tap0(160, 80); run(2); tap0(160, 80); run(2); save("status_walk_touch"); home(); uiSetTouch(false);
    char sb[1600];
    int sn = apiState(sb, sizeof sb);
    CHECK(strstr(sb, "\"steps\":{\"on\":1,\"earned\":0,\"cap\":1,\"count\":620,\"per\":1000}") != nullptr, "state carries steps: %s", sb);
    CHECK(sn < 1400, "state JSON still fits the webhook buffer (%d)", sn);
    { bool wifi = false; CHECK(apiSet("steps", "off", wifi) && gSettings.stepsOff == 1, "set steps off"); }
    CHECK(strstr(apiBufSettings(), "\"steps\":0,\"canSteps\":1") != nullptr, "settings json carries steps");
    { bool wifi = false; CHECK(apiSet("steps", "on", wifi) && gSettings.stepsOff == 0, "set steps on"); }
    pet.energy = 0;
    slot(3); press(); run(2); press(); run(4); save("no_energy_walk"); home();
    pet.energy = keepE; pet.stepCount = 0;
    simSteps = false;
  }
  // training: charge, pressing as the meter peaks
  slot(2); press(); run(2); save("train_menu"); press(); run(1);
  for (int k = 0; k < 3; k++) {
    float speed = 0.9f + k * 0.35f;
    uint32_t start = ms;
    // level peaks when phase = 0.5 cycles
    uint32_t peak = start + (uint32_t)(500.f / speed);
    while (ms + 33 < peak) frame();
    if (k == 0) save("charge");
    press(); run(12); if (k == 0) save("charge_shot"); run(30);
  }
  run(30); save("train_result");
  home();
  CHECK(pet.trainings == 10, "charge training should count (%d)", pet.trainings);
  // CPU battle
  slot(3); press(); run(2); save("battle_menu"); press(); run(20); save("battle_intro"); run(40);
  run(8); save("battle_charge"); press(); run(14); save("battle_shots"); run(10); save("battle_hit");
  run(220); save("battle_end");
  home();
  CHECK(pet.battles == 5, "battle should count (%d)", pet.battles);
  // shake training
  slot(2); press(); run(2); tiltR(); press();
  run(40);
  for (int k = 0; k < 14; k++) { Input i = {}; i.jolt = 1.6f; frame(i); run(5); }
  save("shake"); run(100); home();
  CHECK(pet.trainings == 11, "shake training should count (%d)", pet.trainings);
  // night with rain, lights on then off
  world.weatherCode = 63;
  world.now = T0 + 3600 * 18;  // 22:00 local
  pet.asleep = 1;
  run(5); save("night_rain_lights_on");
  pet.lightsOn = 0; run(5); save("night_lights_off");
  pet.asleep = 0; pet.lightsOn = 1;
  world.weatherCode = 95; world.now = T0 + 3600 * 3; run(10); save("storm_dawn");
  world.weatherCode = 73; world.now = T0 + 3600 * 14; run(10); save("snow_dusk");
  world.weatherCode = 2; world.now = T0 + 3600 * 9; pet.poop = 5; pet.sick = 1; run(10); save("sick_poop_clouds");
  // clean with a shake
  { Input i = {}; i.jolt = 2.5f; frame(i); } run(25); save("cleaning"); run(40);
  CHECK(pet.poop == 0, "shake should clean (%d left)", pet.poop);
  home();
  slot(7); press(); run(40); save("medic"); home();
  CHECK(!pet.sick, "medic should heal");
  // settings
  {  // settings saved before bootScreen existed still load
    Settings old; settingsDefaults(old); old.difficulty = DIFF_HARD; old.bootScreen = 1;
    Settings got; settingsDefaults(got);
    CHECK(settingsFromBytes(got, &old, SETTINGS_V1_SIZE) && got.difficulty == DIFF_HARD && got.bootScreen == 0,
          "a 264-byte save loads, new fields default");
    CHECK(settingsFromBytes(got, &old, sizeof old) && got.bootScreen == 1, "a full save loads");
    CHECK(!settingsFromBytes(got, &old, 200), "a truncated save is refused");
    old.stepsOff = 1;
    CHECK(settingsFromBytes(got, &old, 268) && got.stepsOff == 0, "a 268-byte save loads with walking on");
    CHECK(settingsFromBytes(got, &old, sizeof old) && got.stepsOff == 1, "stepsOff round-trips");
  }
  {  // charging worked out from the voltage
    BattGauge g;
    auto feed = [&](float v, int n) { for (int i = 0; i < n; i++) g.update(v, 2.f); };
    feed(3.85f, 30);
    int before = g.percent();
    g.update(3.76f, 2); g.update(3.85f, 2); g.update(3.94f, 2); g.update(3.85f, 2);  // WiFi dip, bump
    CHECK(!g.charging && abs(g.percent() - before) <= 2, "single dips and bumps don't count");
    feed(4.02f, 3);                                       // plugged in: +0.17 V
    CHECK(g.charging && g.percent() <= before + 2, "plug-in seen, no fake jump (%d -> %d)", before, g.percent());
    int last = g.percent();
    bool mono = true;
    for (float ocv = 3.85f; ocv < 4.03f; ocv += 0.002f) {  // charging: the cell rises, the reading with it
      g.update(fminf(ocv + 0.17f, 4.20f), 2.f);
      if (g.percent() < last) mono = false;
      last = g.percent();
    }
    feed(4.20f, 200);                                     // the taper at 4.2 V
    CHECK(g.charging && mono && g.percent() > before + 10 && g.percent() < 100,
          "climbs while charging (%d%%)", g.percent());
    feed(4.165f, 3);                                      // charger stops: a small drop near the top
    CHECK(!g.charging && g.full && g.percent() == 100, "finished reads full");
    BattGauge h;
    for (int i = 0; i < 30; i++) h.update(3.75f, 2.f);
    for (int i = 0; i < 20; i++) h.update(3.92f + i * 0.001f, 2.f);
    for (int i = 0; i < 3; i++) h.update(3.77f, 2.f);    // unplugged halfway
    CHECK(!h.charging && !h.full && h.percent() < 50, "unplugged mid-charge (%d%%)", h.percent());
  }
  slot(8); press(); run(2);
  CHECK(uiBusy(), "settings open");
  uiLeaveIdle();
  CHECK(!uiBusy(), "an idle menu is closed so the board can sleep");
  {  // the status card's pet, big, for a few shapes
    int keep = pet.species;
    const int sp[] = {SP_EGG, SP_MOTE, SP_GLYTCH, SP_EMPYREAN};
    for (int k : sp) {
      pet.species = k;
      slot(0); press(); run(2);
      char tag[32]; snprintf(tag, sizeof tag, "status_big_%s", SPECIES[k].sheet); save(tag);
      home();
    }
    uiSetTouch(true); pet.species = SP_BOREALYX; tap0(32, 12); run(2); save("status_big_touch"); home(); uiSetTouch(false);
    pet.species = keep;
  }
  {  // past pets: two lives, then the screen
    History saved = gHistory;
    memset(&gHistory, 0, sizeof gHistory);
    Pet q = {};
    uint32_t t0 = pet.lastTick - 9 * 86400;
    petNew(q, t0, 3, 1);
    CHECK(gHistory.cur.generation == 3 && gHistory.cur.forms == 1, "a new egg starts a record");
    const int path[] = {SP_MOTE, SP_NEBBIT, SP_PRISMITE, SP_NEBULISK, SP_SERAPHEX, SP_ECLIPSAR};
    const uint32_t at[] = {600, 4200, 90000, 220000, 400000, 640000};
    for (int i = 0; i < 6; i++) { q.species = path[i]; q.lastTick = t0 + at[i]; historyEvolved(q); }
    q.lastTick = t0 + 800000; q.ageMin = 800000 / 60; q.totalMistakes = 3; q.totalTrainings = 41;
    q.totalBattles = 37; q.totalWins = 29;
    historyEnded(q, DEATH_OLD_AGE);
    Pet q2 = {};
    petNew(q2, t0 + 800100, 4, 2);
    q2.species = SP_MOTE; q2.lastTick = t0 + 800700; historyEvolved(q2);
    q2.species = SP_NEBBIT; q2.lastTick = t0 + 804300; historyEvolved(q2);
    q2.lastTick = t0 + 830000; q2.ageMin = 29900 / 60; q2.totalMistakes = 6;
    petNew(q2, t0 + 830000, 5, 3);   // NEW EGG while it was alive
    CHECK(gHistory.count == 2 && gHistory.past[0].death == END_STARTED_OVER && gHistory.past[1].forms == 7 &&
              gHistory.past[1].death == DEATH_OLD_AGE,
          "lives are kept newest first (%d)", gHistory.count);
    slot(8); press(); run(2); tiltL(); tiltL(); press(); run(2);
    CHECK(uiBusy(), "PAST PETS opens");
    save("history_started_over");
    tiltR(); run(2);
    save("history_old_age");
    uiSetTouch(true); run(1); save("history_touch"); uiSetTouch(false);
    home();
    CHECK(!uiBusy(), "back out of past pets");
    gHistory = saved;
  }
  world.battV = 3.98f;
  world.battCharging = true; home(); save("home_charging");
  slot(8); press(); run(2); save("settings"); tiltR(); tiltR(); press(); run(2); save("wifi_online"); home();
  {  // each board names its own web page; a host with none (the app, the Miyoo) says how it's online instead
    static char sb[3072];
    apiState(sb, sizeof sb);
    CHECK(strstr(sb, "\"host\":\"byteling-1a2b\"") != nullptr, "state carries the board's web name");
    World keep = world;
    world.host[0] = 0;
    strcpy(world.ip, "VIA THE PHONE");
    slot(8); press(); run(2); tiltR(); tiltR(); press(); run(2); save("wifi_phone"); home();
    world = keep;
  }
  world.battCharging = false;
  {  // the roster comes in pages that fit the smallest reply buffer (BLE's 3 KB)
    static char sb[3072];
    FILE* f = fopen((outDir + "/species.json").c_str(), "w");
    int from = 0, pages = 0, entries = 0;
    bool ok = true;
    for (;;) {
      char line[24];
      snprintf(line, sizeof line, "species %d", from);
      int n = apiCommand(line, sb, sizeof sb);
      ok = ok && n > 0 && (size_t)n < sizeof sb - 1 && sb[n - 1] == '}';
      fwrite(sb, 1, n, f); fputc('\n', f);
      for (const char* c = sb; (c = strstr(c, "\"sheet\"")); c++) entries++;
      pages++;
      const char* nx = strstr(sb, "\"next\":");
      if (!nx || pages > 10) break;
      from = atoi(nx + 7);
    }
    fclose(f);
    CHECK(ok && entries == SP_COUNT && pages > 1, "species roster in %d pages, %d entries", pages, entries);
  }
  {  // SD card: the settings row, backup, restore, and the offer after a wipe
    simCard = true;
    home();
    slot(8); press(); run(2);
    tiltL(2); run(1); press(); run(2);
    save("card_menu");
    press(); run(1);
    CHECK(simBackups == 1, "BACKUP NOW");
    run(60);
    tiltR(1); press(); run(2);
    save("card_restore");
    tiltR(1); press(); run(2);
    CHECK(simRestored == 1, "restore the second backup (%d)", simRestored);
    run(80); home();
    uiOfferRestore(); run(2);
    save("card_offer");
    CHECK(uiBusy(), "the offer is on screen");
    tiltR(2); press(); run(2);
    CHECK(!uiBusy(), "START FRESH goes home");
    simCard = false;
    home();
  }
  {  // the boot splash (main.cpp bootSplash, which the sim doesn't run)
    gfx::fill(gfx::hex(0x0b0718));
    const int h = 84, dy = (gfx::H - 172) / 2;
    logo::draw((gfx::W - logo::width(h)) / 2, 18 + dy, h, gfx::hex(0x5af0ff));
    gfx::textCentered(gfx::W / 2, 122 + dy, "BYTELING", gfx::hex(0x5af0ff), 3);
    save("boot_splash");
  }
  {  // battery calibration: 3.92 V shown, a meter says 4.10
    world.battV = 3.92f; world.battPct = 70; gSettings.battCal = 0;
    slot(8); press(); run(2); press(); run(2); save("battcal");
    tiltR(2); press(); run(1);                    // +0.10
    CHECK(gSettings.battCal == 255, "+0.10 V from 3.92 is +2.55%% (%d)", gSettings.battCal);
    tiltL(2); press(); run(1);                    // +0.01 on top (same shown volts in the sim)
    CHECK(gSettings.battCal == 281, "+0.01 V more (%d)", gSettings.battCal);
    save("battcal_set");
    CHECK(strstr(apiBufSettings(), "\"battcal\":2.81") != nullptr, "settings json carries battcal");
    tiltR(4); press(); run(1);
    CHECK(gSettings.battCal == 0, "reset clears it (%d)", gSettings.battCal);
    dbl(); run(2);
    CHECK(uiBusy(), "back from calibration lands in settings");
    home();
    uiSetTouch(true); slot(8); press(); run(2); press(); run(2); save("battcal_touch"); home(); uiSetTouch(false);
    { bool wifi = false; CHECK(apiSet("battcal", "4.6", wifi) && gSettings.battCal == 460, "set battcal 4.6"); }
    { char r[128]; apiCommand("led 3", r, sizeof r); CHECK(strstr(r, "no led") != nullptr, "no LED in the sim: %s", r);
      apiCommand("peer 77 6 2 1 90 3 PHONE", r, sizeof r); CHECK(strstr(r, "no link") != nullptr, "peer without a bridge: %s", r);
      apiCommand("peer 0 6 2 1 90 3", r, sizeof r); CHECK(strstr(r, "bad peer") != nullptr, "peer uid 0 refused: %s", r);
      apiCommand("linkanswer 1 5 6 2 1 90 X", r, sizeof r); CHECK(strstr(r, "no challenge") != nullptr, "linkanswer: %s", r);
      apiCommand("led 99", r, sizeof r); CHECK(strstr(r, "1-20") != nullptr, "led count checked: %s", r);
      apiCommand("state", r, sizeof r); CHECK(strstr(r, "\"led\":false") != nullptr, "state says there's no LED"); }
    CHECK(!({ bool w = false; apiSet("battcal", "20", w); }), "battcal over 15%% refused");
    gSettings.battCal = 0;
  }
  gSettings.tempF = 1; home(); save("home_fahrenheit");
  CHECK(strstr(apiBufSettings(), "\"tempf\":1") != nullptr, "settings json carries tempf");
  { bool wifi = false; CHECK(apiSet("tempf", "0", wifi) && !gSettings.tempF, "set tempf 0"); }
  world.wifi = NET_OFF; world.apState = 0;
  slot(8); press(); run(2); tiltR(); tiltR(); press(); run(2); save("wifi_setup");
  CHECK(world.apState == 2, "WiFi setup should start the access point");
  world.apState = 3; run(2); save("wifi_failed");
  world.wifi = NET_ONLINE; world.apState = 0; home();
  // evolution animation
  pet.species = SP_BOREALYX; gPetEvolvedFrom = SP_PRISMITE; run(30); save("evolve_flash"); run(130); save("evolved"); run(60);
  home();
  // link screen with a peer and an incoming challenge
  world.peerCount = 2;
  world.peers[0].uid = 7; world.peers[0].f = battleCpu(ST_ADULT, 9); world.peers[0].stage = ST_ADULT;
  world.peers[1].uid = 8; world.peers[1].f = battleCpu(ST_CHILD, 3); world.peers[1].stage = ST_CHILD;
  slot(4); press(); run(10); save("link");
  press(); run(3); save("peer_menu");
  tiltR(3); run(3); save("peer_menu_energy");
  press(); run(3);
  CHECK(giftsOut == 1 && lastGiftItem == ITEM_ENERGY, "GIFT ENERGY sends an energy treat (%d, item %d)", giftsOut, lastGiftItem);
  home();
  world.peerCount = 0; slot(4); press(); run(20); save("link_search"); home();
  LinkPeer lp = world.peers[0];
  uiLinkChallenged(lp); run(5); save("challenge");
  dbl(); run(2);
  uiLinkBattle(lp.f, 777, false); run(60); save("link_battle"); run(300); home();
  uiGiftReceived("NEBULISK", ITEM_TREAT); run(30); save("gift"); run(60);
  home();
  {  // an energy treat arrives, shows in the feed menu, and gives a point of energy
    uint8_t keep = pet.energy;
    pet.energy = 1; pet.energyTreats = 0; pet.asleep = 0; pet.sick = pet.injured = 0;
    uiGiftReceived("NEBULISK", ITEM_ENERGY); run(30); save("gift_energy"); run(30); home();
    uiGiftReceived("NEBULISK", 9); home();   // from a newer version: ignored
    CHECK(pet.energyTreats == 1, "energy treat received (%d)", pet.energyTreats);
    slot(1); press(); run(2); tiltR(3); run(2); save("feed_energy");
    press(); run(20); save("energy_up");
    CHECK(pet.energy == 2 && pet.energyTreats == 0, "energy treat used (energy %d, left %d)", pet.energy, pet.energyTreats);
    home();
    pet.energy = keep;
  }
  // every creature on the ground, for a look
  for (int sp = 0; sp < SP_COUNT; sp++) {
    pet.species = SP_EGG; run(1);   // an egg sits in the middle: each form starts there, not wherever the last wandered
    pet.species = sp; pet.sick = 0; pet.poop = 0; pet.asleep = 0;
    world.weatherCode = 0; world.now = T0 + 3600 * 8;
    run(4);
    char tag[32];
    snprintf(tag, sizeof tag, "sp_%s", SPECIES[sp].sheet);
    save(tag);
  }
  // every painted scene, clear and overcast
  {
    const int hrs[4] = {2, 8, 15, 18};   // 06:00 dawn, 12:00 day, 19:00 dusk, 22:00 night
    const char* nm[4] = {"dawn", "day", "dusk", "night"};
    const int sps[4] = {SP_GLYTCH, SP_PRISMITE, SP_ECLIPSAR, SP_ABYSSMAW};
    for (int i = 0; i < 4; i++)
      for (int wx : {0, 3, 63}) {
        pet.species = sps[i]; world.weatherCode = wx; world.now = T0 + 3600 * hrs[i];
        run(6);
        char tag[32];
        snprintf(tag, sizeof tag, "scene_%s_%d", nm[i], wx);
        save(tag);
      }
  }
  // death
  pet.species = SP_OCULORD; pet.alive = 0; gPetDied = true; run(10); save("death");
  { Input i = {}; i.clear = true; frame(i); } run(5);
  CHECK(pet.alive && pet.species == SP_EGG && pet.generation == 2, "hold on the grave starts a new egg");
  run(30); save("new_egg");

  // touch layout: icons, the menu wheel, BACK, dragging, poop, petting, the death hold
  {
    uiSetTouch(true);
    auto tap = [](int x, int y) { Input i = {}; i.tap = true; i.tx = (int16_t)x; i.ty = (int16_t)y; frame(i); run(2); };
    auto drag = [](int x, int y0, int y1) {  // finger down, moved, released (no swipe/tap on release)
      for (int k = 0; k <= 8; k++) { Input i = {}; i.touching = true; i.cx = (int16_t)x; i.cy = (int16_t)(y0 + (y1 - y0) * k / 8); frame(i); }
      run(1);
    };
    auto swipe = [](char d) { Input i = {}; i.swipe = d; frame(i); run(2); };
    const int MID = (SCENE_Y0 + SCENE_Y1) / 2;
    // The tall layout shows TRAIN and FEED as tiles side by side: the middle of tile i of n.
    auto tileX = [](int i, int n) {
      int w = (gfx::W - 24 - (n - 1) * 8) / n;
      if (w > 120) w = 120;
      return (gfx::W - (n * w + (n - 1) * 8)) / 2 + i * (w + 8) + w / 2;
    };
    const int TILE_Y = SCENE_Y0 + 4 + 8 + 40;
    (void)tileX; (void)TILE_Y;
    home();
    int speciesBefore = pet.species, hungerBefore = pet.hunger;
    pet.species = SP_NEBBIT; pet.asleep = 0; pet.lightsOn = 1; pet.poop = 0; pet.sick = pet.injured = 0;
    CHECK(!uiBusy(), "home before taps");
    tap(160, 12);                    // TRAIN icon, top bar
    CHECK(uiBusy(), "tapping TRAIN opens its menu");
    save("touch_train_menu");
    tap(40, 12);                     // BACK
    CHECK(!uiBusy(), "BACK leaves a menu");
    if (UI_TALL) { tap(160, 12); tap(tileX(0, 2), TILE_Y); }   // TRAIN > CHARGE
    else { tap(160, 12); tap(160, MID); }
    run(20); save("touch_charge");
    tap(40, 12);
    CHECK(!uiBusy(), "BACK quits training");
    if (UI_TALL) { tap(160, 12); tap(tileX(1, 2), TILE_Y); }   // TRAIN > SHAKE
    else { tap(160, 12); tap(160, MID + 36); tap(160, MID); }
    run(50);
    { Input i = {}; i.touching = true; i.cx = 160; i.cy = 90;
      for (int k = 0; k < 14; k++) { i.scrubs = 1; frame(i); i.scrubs = 0; frame(i); frame(i); } }
    save("touch_shake");
    run(200);
    home();
    pet.hunger = 0;
    tap(96, 12);                     // FEED
    if (UI_TALL) {
      save("touch_feed_tiles");
      tiltR(); run(2);                 // buttons on a touch board: the picked tile shows
      save("touch_feed_tiles_keys");
      tap(tileX(0, pet.items[ITEM_TREAT] ? 3 : 2), TILE_Y);   // the MEAT tile picks it at once
      run(120);
      CHECK(pet.hunger == 1, "tapping the meat tile feeds it (hunger %d)", pet.hunger);
    } else {
      tap(160, MID + 36);              // the row under the middle moves up into it (protein), no pick
      CHECK(uiBusy() && pet.hunger == 0, "tapping a neighbour row only scrolls");
      tap(160, MID - 36);              // back to meat
      tap(160, MID);                   // the middle row picks it
      run(120);
      CHECK(pet.hunger == 1, "tapping the middle row picks it (hunger %d)", pet.hunger);
    }
    home();
    tap(288, SCENE_Y1 + 6);                // SETTINGS is the 4th bottom icon? no: the call light
    CHECK(!uiBusy(), "the call light isn't a button");
    tap(224, SCENE_Y1 + 6);                // SETTINGS
    CHECK(uiBusy(), "settings open");
    drag(160, MID + 40, MID - 40);   // drag up 80 px: three rows on
    save("touch_settings_dragged");
    drag(160, MID + 50, MID - 50);
    drag(160, MID + 50, MID - 50);
    drag(160, MID + 50, MID - 50);   // near the end: BOOT row
    save("touch_settings_boot");
    for (int k = 0; k < 3; k++) tap(160, MID - 36);
    swipe('R');                      // swipe right: back
    CHECK(!uiBusy(), "swiping right leaves a menu");
    tap(32, 12);                     // STATUS
    CHECK(uiBusy(), "tapping STATUS opens it");
    tap(160, 80);                    // next page
    save("touch_status_page2");
    swipe('L');                      // and the next
    CHECK(uiBusy(), "swiping turns the status pages");
    tap(40, 12);
    CHECK(!uiBusy(), "BACK leaves the status pages");
    // a tap on a poop cleans it up
    pet.poop = 2;
    run(2);
    tap(gfx::W - 36 + 14, GROUND_Y - 14);
    run(80);
    CHECK(pet.poop == 0, "tapping a poop cleans (poop %d)", pet.poop);
    // rubbing the pet
    run(200);
    {
      Input i = {};
      i.touching = true; i.cx = 160; i.cy = GROUND_Y - 20;
      for (int k = 0; k < 4; k++) { i.scrubs = 1; frame(i); i.scrubs = 0; frame(i); }
      save("touch_petting");
      CHECK(uiBusy(), "rubbing the pet starts the petting animation");
      run(80);
    }
    // the challenge prompt: two buttons
    LinkPeer lp = {};
    lp.uid = 7; strcpy(lp.f.name, "RIVAL"); lp.f.species = SP_GLYTCH;
    uiLinkChallenged(lp);
    run(2);
    save("touch_prompt");
    tap(240, SCENE_Y0 + 80);         // NO
    CHECK(!uiBusy(), "NO declines");
    pet.species = speciesBefore;
    pet.hunger = hungerBefore;
    // death: hold the screen for a new egg
    pet.alive = 0;
    run(2);
    {
      Input i = {};
      i.touching = true; i.cx = 160; i.cy = 90;
      for (int k = 0; k < 30; k++) frame(i);
      save("touch_death_hold");
      for (int k = 0; k < 30; k++) frame(i);
      run(2);
    }
    CHECK(pet.alive, "holding the screen on the death screen hatches a new egg");
    uiSetTouch(false);
    home();
  }

  // ---------- remote API ----------
  {
    static char buf[4096];
    int n = apiState(buf, sizeof buf);
    CHECK(n > 100 && buf[0] == '{' && buf[n - 1] == '}', "state json");
    FILE* f = fopen((outDir + "/state.json").c_str(), "w"); fwrite(buf, 1, n, f); fclose(f);
    n = apiLog(buf, sizeof buf);
    f = fopen((outDir + "/log.json").c_str(), "w"); fwrite(buf, 1, n, f); fclose(f);
    strcpy(gSettings.nick, "QU\"OTE");
    n = apiSettings(buf, sizeof buf);
    f = fopen((outDir + "/settings.json").c_str(), "w"); fwrite(buf, 1, n, f); fclose(f);
    CHECK(!strstr(buf, "pass\":\""), "password must never be sent");
    pet.hunger = 0; pet.asleep = 0; pet.alive = 1; pet.species = SP_NEBULISK;
    apiCommand("act meat", buf, sizeof buf);
    CHECK(strstr(buf, "\"ok\":true") && pet.hunger == 1, "act meat: %s", buf);
    apiCommand("act dance", buf, sizeof buf);
    CHECK(strstr(buf, "unknown action"), "unknown action");
    apiCommand("set speed 10", buf, sizeof buf);
    CHECK(gSettings.speed == 10 && strstr(buf, "true"), "set speed");
    apiCommand("set speed 7", buf, sizeof buf);
    CHECK(gSettings.speed == 10 && strstr(buf, "bad setting"), "reject speed 7");
    apiCommand("set nick Zorp the 3rd", buf, sizeof buf);
    CHECK(!strcmp(gSettings.nick, "ZORP THE 3R"), "nick uppercased and cut to 11: '%s'", gSettings.nick);
    apiCommand("set ssid My Home Net", buf, sizeof buf);
    CHECK(!strcmp(gSettings.ssid, "My Home Net"), "ssid with spaces");
    apiCommand("set webhook ftp://x", buf, sizeof buf);
    CHECK(strstr(buf, "bad setting"), "webhook must be http(s)");
    apiCommand("set tz -25200", buf, sizeof buf);
    CHECK(gSettings.tzManual == -25200, "tz");
    apiCommand("set lat 51.50", buf, sizeof buf);
    CHECK(fabsf(gSettings.lat - 51.50f) < 0.001f, "lat");
    int gen = pet.generation;
    apiCommand("newegg", buf, sizeof buf);
    CHECK(pet.generation == gen, "newegg needs yes");
    apiCommand("newegg yes", buf, sizeof buf);
    CHECK(pet.generation == gen + 1 && pet.species == SP_EGG, "newegg yes");
  }

  // ---------- phone link: pet transfer, duel, gift ----------
  {
    static char buf[4096];
    petNew(pet, world.now, 3, 4242);
    pet.species = SP_NEBULISK; pet.weight = 33; pet.trainings = 7; pet.energy = 2; pet.hunger = pet.strength = 3;
    pet.lastTick = world.now; pet.asleep = 0; pet.alive = 1;
    Pet original = pet;
    apiCommand("petget", buf, sizeof buf);
    const char* b = strstr(buf, "\"b64\":\"");
    CHECK(b != nullptr, "petget: %s", buf);
    std::string b64(b + 7, strchr(b + 7, '"'));
    unsigned long crc = strtoul(strstr(buf, "\"crc\":") + 6, nullptr, 10);
    uint8_t raw[400];
    CHECK(apiB64Decode(b64.c_str(), raw, sizeof raw) == (int)sizeof(Pet) && !memcmp(raw, &original, sizeof(Pet)), "b64 round trip");
    // a different pet on this side, then the phone sends the original back in 90-byte chunks
    petNew(pet, world.now, 1, 1);
    for (size_t off = 0; off < sizeof(Pet); off += 90) {
      char chunk[200], line[260];
      apiB64Encode(raw + off, sizeof(Pet) - off < 90 ? sizeof(Pet) - off : 90, chunk, sizeof chunk);
      snprintf(line, sizeof line, "petput %zu %s", off, chunk);
      CHECK(strlen(line) < 192, "petput line fits a BLE line (%zu)", strlen(line));
      apiCommand(line, buf, sizeof buf);
      CHECK(strstr(buf, "\"ok\":true"), "petput %zu: %s", off, buf);
    }
    apiCommand("petcommit 12345", buf, sizeof buf);
    CHECK(strstr(buf, "crc mismatch") && pet.species == SP_EGG, "wrong crc must not replace the pet");
    char line[64];
    snprintf(line, sizeof line, "petcommit %lu", crc);
    apiCommand(line, buf, sizeof buf);
    CHECK(strstr(buf, "\"ok\":true") && !memcmp(&pet, &original, sizeof(Pet)) && petReplaced == 1, "petcommit: %s", buf);
    apiCommand("petput 0 !!!", buf, sizeof buf);
    CHECK(strstr(buf, "bad data"), "garbage base64 rejected");
    // duel: the phone challenges; this side answers with its fighter and starts the same fight
    run(300); dbl(); run(2);
    apiCommand("duel 9 4 3 120 777 ZORP", buf, sizeof buf);
    CHECK(strstr(buf, "\"ok\":true") && strstr(buf, "\"species\":5"), "duel: %s", buf);   // SP_NEBULISK
    run(20); save("phone_duel");
    int before = pet.battles;
    run(400);
    CHECK(pet.battles == before + 1, "duel counted (%d -> %d)", before, pet.battles);
    home();
    pet.energy = 0;
    apiCommand("duel 9 4 3 120 778 ZORP", buf, sizeof buf);
    CHECK(strstr(buf, "no_energy"), "duel refused without energy: %s", buf);
    int et = pet.energyTreats;
    apiCommand("gift energy ZORP", buf, sizeof buf);
    CHECK(strstr(buf, "\"ok\":true") && pet.energyTreats == et + 1, "energy treat from the phone: %s", buf);
    apiCommand("gift cake ZORP", buf, sizeof buf);
    CHECK(strstr(buf, "bad gift"), "unknown gift refused: %s", buf);
    CHECK(strstr(apiBufState(), "\"energyTreats\":") != nullptr, "state lists energy treats");
    apiCommand("act energy", buf, sizeof buf);
    CHECK(strstr(buf, "ok") || strstr(buf, "not_needed") || strstr(buf, "asleep"), "act energy: %s", buf);
    int treats = pet.items[ITEM_TREAT];
    apiCommand("gift treat ZORP", buf, sizeof buf);
    CHECK(pet.items[ITEM_TREAT] == treats + 1, "gift from the phone");
    run(30); save("phone_gift"); home();
  }

  {   // hatching gets its own jingle (the real hatch earlier happens off screen; this runs last so the frames above stay put)
    int before = soundCount[SND_HATCH];
    gPetEvolvedFrom = SP_EGG; run(200);
    CHECK(soundCount[SND_HATCH] == before + 1, "a hatch on screen plays the hatch jingle");
  }
  {
    // The game asked for the sounds of what happened above (the device plays them if it can).
    const int want[] = {SND_MOVE, SND_SELECT, SND_BACK, SND_EAT, SND_EAT2, SND_CLEAN, SND_HEAL, SND_SHOT,
                        SND_TRAIN_HIT, SND_SHAKE, SND_EVOLVE, SND_DEATH, SND_GIFT, SND_POOP, SND_CALL,
                        SND_VS, SND_CHARGE, SND_BSHOT, SND_KO};
    for (int id : want) CHECK(soundCount[id] > 0, "sound %d was never asked for", id);
    CHECK(soundCount[SND_BHIT] + soundCount[SND_HURT] + soundCount[SND_BMISS] > 0, "battle rounds land with a sound");
    CHECK(soundCount[SND_WIN] + soundCount[SND_LOSE] > 0, "battles end with a jingle");
    CHECK(musicFrames[MUS_NONE] > 0 && musicFrames[MUS_HOME] == 0, "music stays off until it's turned on");
    printf("sounds:");
    for (int i = 0; i < SND_COUNT; i++) printf(" %d", soundCount[i]);
    printf("\n");
  }
  {   // Music: battles only plays the battle track in a battle, and nothing on the home screen
    uint8_t music = gSettings.music, sound = gSettings.sound;
    gSettings.music = MUSIC_BATTLES;
    gSettings.sound = 1;
    home();
    memset(musicFrames, 0, sizeof musicFrames);
    run(30);
    CHECK(musicFrames[MUS_HOME] == 0 && musicFrames[MUS_BATTLE] == 0, "battles only: no music at home");
    uiLinkBattle(battleCpu(ST_ADULT, 9), 4321, false);
    run(60);
    CHECK(musicFrames[MUS_BATTLE] > 0 && musicFrames[MUS_HOME] == 0 && musicFrames[MUS_GAME] == 0,
          "battles only: the battle track in a battle (%d)", musicFrames[MUS_BATTLE]);
    run(400);
    home();
    gSettings.music = MUSIC_ON;
    memset(musicFrames, 0, sizeof musicFrames);
    run(30);
    CHECK(musicFrames[MUS_HOME] > 0, "music on: the home track at home");
    gSettings.music = music;
    gSettings.sound = sound;
  }
  printf("%s (%d failures), %d frames, saves %d\n", fails ? "FAILED" : "ok", fails, frameNo, saves);
  return fails ? 1 : 0;
}
