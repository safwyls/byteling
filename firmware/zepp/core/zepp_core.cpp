// The Byteling rules core for Zepp OS (Amazfit watches): pet.cpp, species.cpp, battle.cpp,
// history.cpp and settings.cpp, compiled to wasm and then to plain JavaScript (wasm2js), because a
// Zepp OS mini program can only run JS. This file is the C API the watch app calls.
//
// The watch draws its own screens with Zepp widgets (ui.cpp draws into a framebuffer, and Zepp's
// canvas can't show one), so only the rules come from the shared core. Saved bytes are the same
// Pet, Settings and History structs as every other target.
#include <stdint.h>
#include <string.h>
#include "battle.h"
#include "history.h"
#include "host.h"
#include "pet.h"
#include "species.h"

#define API extern "C" __attribute__((visibility("default")))

namespace {
Pet gPet;
bool gSteps = false;  // the watch counts steps and the app may read them
BattleResult gBattle;
Fighter gMe, gOpp;
uint8_t gBuf[512];    // byte transfers (save files) and strings go through here
}  // namespace

// ---- what the rules ask of a host ----
bool hostCountsSteps() { return gSteps; }

// ---- setup and saves ----
// The app copies a saved file into the pointer it gets, then calls bl_load_* with the length.
API uint8_t* bl_buf() { return gBuf; }
API int bl_buf_size() { return (int)sizeof gBuf; }

API uint8_t* bl_pet_ptr() { return (uint8_t*)&gPet; }
API int bl_pet_size() { return (int)sizeof(Pet); }
API uint8_t* bl_settings_ptr() { return (uint8_t*)&gSettings; }
API int bl_settings_size() { return (int)sizeof(Settings); }
API uint8_t* bl_history_ptr() { return (uint8_t*)&gHistory; }
API int bl_history_size() { return (int)sizeof(History); }
API int bl_history_dirty() { return gHistoryDirty; }
API void bl_history_saved() { gHistoryDirty = false; }

API void bl_settings_defaults() { settingsDefaults(gSettings); }
// n bytes of a saved settings file sit in bl_buf(): an older, shorter save gets defaults for the rest.
API int bl_settings_load(int n) {
  settingsDefaults(gSettings);
  if (n <= 0 || n > (int)sizeof gBuf) return 0;
  bool ok = settingsFromBytes(gSettings, gBuf, (size_t)n);
  gSettings.nick[sizeof gSettings.nick - 1] = 0;
  gSettings.speed = 1;   // the watch only runs the real clock
  return ok;
}

// After the pet (and history) bytes were copied in, or nothing was there: makes a new egg if the
// pet isn't valid. Returns 1 if it did (the app saves then).
API int bl_start(uint32_t now, uint32_t seed, int stepSensor) {
  gSteps = stepSensor != 0;
  int fresh = 0;
  if (!petValid(gPet)) {
    memset(&gPet, 0, sizeof gPet);
    petNew(gPet, now, 1, seed);
    fresh = 1;
  }
  if (!historyValid(gHistory)) { memset(&gHistory, 0, sizeof gHistory); gHistory.magic = HISTORY_MAGIC; }
  historyAdopt(gPet);
  return fresh;
}

API void bl_new_egg(uint32_t now, uint32_t seed) {
  petNew(gPet, now, gPet.generation + 1, seed);
  gPetEvolvedFrom = -1;
  gPetDied = false;
}

// ---- time ----
// Catches the pet up to `now` (unix seconds; the watch's clock). Returns minutes simulated.
API uint32_t bl_tick(uint32_t now, int32_t tz) {
  if (gPet.lastTick > now) gPet.lastTick = now;
  if (now - gPet.lastTick < 60) return 0;
  Mods m;
  m.mortal = gSettings.mortal;
  m.difficulty = gSettings.difficulty;
  return petTick(gPet, now, tz, m);
}
// What petTick reported since the last call: the form it evolved from (-1 = none), and a death.
API int bl_take_evolved() { int f = gPetEvolvedFrom; gPetEvolvedFrom = -1; return f; }
API int bl_take_died() { bool d = gPetDied; gPetDied = false; return d; }

// ---- care (results are ActResult) ----
API int bl_feed_meat() { return petFeedMeat(gPet); }
API int bl_feed_protein() { return petFeedProtein(gPet); }
API int bl_use_item(int it) { return petUseItem(gPet, (Item)it); }
API int bl_clean() { return petClean(gPet); }
API int bl_medic() { return petMedic(gPet); }
API void bl_lights(int on) { petSetLights(gPet, on != 0); }
API void bl_trained(int ok) { petTrained(gPet, ok != 0); }
API int bl_add_steps(uint32_t steps) { return stepsActive() ? petAddSteps(gPet, steps) : 0; }

// ---- battles against the computer ----
// Sets up and resolves a fight. bonus: 0..15 from the charge timing. Returns the rounds.
API int bl_cpu_battle(uint32_t seed, int bonus) {
  memset(&gMe, 0, sizeof gMe);
  gMe.species = gPet.species;
  gMe.strength = gPet.strength;
  gMe.effort = (uint8_t)petEffort(gPet);
  gMe.power = (uint16_t)petPower(gPet);
  const Species& s = petSpecies(gPet);
  strncpy(gMe.name, gSettings.nick[0] ? gSettings.nick : s.name, sizeof gMe.name - 1);
  gOpp = battleCpu(s.stage, seed);
  gBattle = battleRun(gMe, gOpp, seed, bonus, 0);
  return gBattle.rounds;
}
API int bl_battle_opp() { return gOpp.species; }
API int bl_battle_my_hit(int r) { return r >= 0 && r < gBattle.rounds ? gBattle.aHit[r] : 0; }
API int bl_battle_opp_hit(int r) { return r >= 0 && r < gBattle.rounds ? gBattle.bHit[r] : 0; }
API int bl_battle_won() { return gBattle.aWins; }
// Applies the finished fight to the pet. Returns 1 if it got hurt.
API int bl_battle_apply(uint32_t seed) { return petBattled(gPet, gBattle.aWins, seed ^ 0xA5A5u); }
API int bl_can_battle() { return petCanBattle(gPet); }

// ---- reading the pet ----
API int bl_species() { return gPet.species; }
API int bl_stage() { return petSpecies(gPet).stage; }
API int bl_alive() { return gPet.alive; }
API int bl_death() { return gPet.death; }
API int bl_hunger() { return gPet.hunger; }
API int bl_strength() { return gPet.strength; }
API int bl_energy() { return gPet.energy; }
API int bl_max_energy() { return petMaxEnergy(gPet); }
API int bl_effort() { return petEffort(gPet); }
API int bl_power() { return petPower(gPet); }
API int bl_weight() { return gPet.weight; }
API int bl_age_days() { return petAgeDays(gPet); }
API int bl_generation() { return gPet.generation; }
API int bl_mistakes() { return gPet.mistakes; }
API int bl_poop() { return gPet.poop; }
API int bl_sick() { return gPet.sick; }
API int bl_injured() { return gPet.injured; }
API int bl_asleep() { return gPet.asleep; }
API int bl_lights_on() { return gPet.lightsOn; }
API int bl_calling() { return petCalling(gPet); }
API int bl_trainings() { return gPet.totalTrainings; }
API int bl_battles() { return gPet.totalBattles; }
API int bl_wins() { return gPet.totalWins; }
API int bl_steps_active() { return stepsActive(); }
API int bl_step_energy() { return gPet.stepEnergy; }
API int bl_step_cap() { return petStepCap(gPet); }
API int bl_item_count(int it) { return petItemCount(gPet, (uint8_t)it); }
API int bl_species_count() { return SP_COUNT; }
API int bl_species_stage(int sp) { return sp >= 0 && sp < SP_COUNT ? SPECIES[sp].stage : 0; }
API int bl_species_floats(int sp) { return sp >= 0 && sp < SP_COUNT ? SPECIES[sp].floats : 0; }

static const char* copyOut(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  if (n >= sizeof gBuf) n = sizeof gBuf - 1;
  memcpy(gBuf, s, n);
  gBuf[n] = 0;
  return (const char*)gBuf;
}
// Strings come back in bl_buf() (NUL-terminated); the app decodes them straight away.
API const char* bl_name() { return copyOut(gSettings.nick[0] ? gSettings.nick : petSpecies(gPet).name); }
API const char* bl_species_name(int sp) { return copyOut(sp >= 0 && sp < SP_COUNT ? SPECIES[sp].name : ""); }
API const char* bl_stage_name(int st) { return copyOut(stageName((Stage)st)); }
API const char* bl_tint_name(int sp) { return copyOut(speciesTintName(sp)); }
API const char* bl_end_name(int death) { return copyOut(historyEndName((uint8_t)death)); }
API const char* bl_difficulty_name() { return copyOut(difficultyName(gSettings.difficulty)); }

// ---- settings the watch can change ----
API int bl_get_mortal() { return gSettings.mortal; }
API void bl_set_mortal(int v) { gSettings.mortal = v != 0; }
API int bl_get_difficulty() { return gSettings.difficulty; }
API void bl_set_difficulty(int v) { gSettings.difficulty = (uint8_t)(v >= 0 && v < DIFF_COUNT ? v : 0); }
API int bl_get_steps_off() { return gSettings.stepsOff; }
API void bl_set_steps_off(int v) { gSettings.stepsOff = v != 0; }
