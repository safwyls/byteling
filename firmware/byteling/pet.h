// Pet state and the care simulation (platform independent, tested on the desktop).
//
// Time is simulated one game minute at a time from lastTick to "now", so the pet
// keeps living while the board is asleep or switched off (up to a week is caught up).
#pragma once
#include <stdint.h>
#include "species.h"

constexpr uint32_t PET_MAGIC = 0xB71E0001u;
constexpr uint16_t NEVER = 0xFFFF;

enum Death : uint8_t { DEATH_NONE, DEATH_NEGLECT, DEATH_SICKNESS, DEATH_INJURY, DEATH_OLD_AGE };

enum EventType : uint8_t {
  EV_NONE, EV_NEW_EGG, EV_HATCH, EV_EVOLVE, EV_WIN, EV_LOSS, EV_MISTAKE, EV_SICK, EV_INJURED,
  EV_HEALED, EV_DEATH, EV_GIFT_IN, EV_GIFT_OUT, EV_TRAIN_OK, EV_TRAIN_FAIL
};

struct Event {
  uint32_t t;      // unix time
  uint8_t type, a, b, _pad;
};
constexpr int EVENT_LOG = 24;

enum Item : uint8_t { ITEM_TREAT, ITEM_PILL, ITEM_COUNT };

struct Pet {
  uint32_t magic;
  uint16_t version, generation;
  uint8_t species, alive, death, _p0;
  uint32_t ageMin, stageMin;      // game minutes alive / in this form
  uint32_t born, lastTick;        // unix seconds (game clock)
  uint16_t weight;
  uint8_t hunger, strength;       // 0..4 hearts
  uint8_t energy, proteins;       // battles left; protein count toward the next energy point
  uint8_t mistakes, overfeed;     // this form
  uint16_t trainings, battles, wins;               // this form
  uint16_t totalMistakes, totalTrainings, totalBattles, totalWins;
  uint8_t poop, sick, injured, overdose;
  uint16_t sickMin, injuries;     // minutes sick or injured untreated; total injuries
  uint16_t hungerT, strengthT, poopT;   // quarter-minutes until the next drop / poop
  uint16_t hungerCall, strengthCall, lightsCall;   // minutes unanswered (NEVER = mistake already counted)
  uint16_t neglectMin;            // minutes with both hunger and strength empty
  uint16_t energyT;               // minutes of sleep until the next energy point
  uint8_t asleep, lightsOn;
  uint8_t items[ITEM_COUNT];      // gifts received
  uint32_t seed;
  Event log[EVENT_LOG];
  uint8_t logHead, _p1[3];
};

// The pet record travels between the board and the phone app as raw bytes, so its layout
// must not change by accident (bump PET_MAGIC/version if it changes on purpose).
static_assert(sizeof(Pet) == 280, "Pet layout changed: phone/board transfer depends on it");

// How forgiving the care rules are. 0 is Normal so settings saved before levels existed keep it.
enum Difficulty : uint8_t { DIFF_NORMAL = 0, DIFF_EASY = 1, DIFF_HARD = 2, DIFF_COUNT };

struct Rules {
  float drain;               // hunger/strength loss rate (x the species' rate)
  float poopEvery;           // time between poops (x the species' interval)
  uint16_t callMin;          // an empty heart unanswered this long is a care mistake
  uint16_t lightsMin;        // ...and lights left on at bedtime
  uint8_t sickPiles;         // this many piles makes it sick
  uint16_t randomSickOdds;   // with 4+ piles: 1 in N chance per minute of falling ill (0 = never)
  uint16_t sickMistakeMin;   // sick or injured untreated: a mistake every this many minutes
  uint16_t neglectDeathMin;  // both hearts empty this long: dies (with Mortal on)
  uint16_t illDeathMin;      // sick or injured untreated this long: dies
  uint8_t injuryDeath;       // lifetime injuries that kill it (0 = never)
  uint8_t hurtLossPct, hurtWinPct;  // chance of an injury after a battle
  uint8_t overdoseSick;      // protein past full this many times makes it sick
};
const Rules& petRules(uint8_t difficulty);
const char* difficultyName(uint8_t difficulty);   // "EASY", "NORMAL", "HARD"

// Things that tweak the care rates (weather, settings).
struct Mods {
  float hungerRate = 1.f, strengthRate = 1.f;
  bool mortal = true;
  uint8_t difficulty = DIFF_NORMAL;
};
// Feeding and battles use the difficulty of the last petTick (hosts tick before acting).
extern uint8_t gPetDifficulty;

enum ActResult : uint8_t { ACT_OK, ACT_REFUSED, ACT_ASLEEP, ACT_NOT_NEEDED, ACT_OVERFED, ACT_DEAD, ACT_NO_ENERGY, ACT_SICK };

void petNew(Pet& p, uint32_t now, uint16_t generation, uint32_t seed);
bool petValid(const Pet& p);
// Advance to `now`. tzOffset turns unix time into local time for bed/wake hours.
// Returns the number of minutes simulated. Calls onEvent for anything worth showing.
uint32_t petTick(Pet& p, uint32_t now, int32_t tzOffset, const Mods& m);

const Species& petSpecies(const Pet& p);
bool petCalling(const Pet& p);               // hunger/strength empty or lights left on at bedtime
bool petCanBattle(const Pet& p);
int petEffort(const Pet& p);                 // 0..4 hearts from training count
int petPower(const Pet& p);
uint16_t petAgeDays(const Pet& p);

ActResult petFeedMeat(Pet& p);
ActResult petFeedProtein(Pet& p);
ActResult petUseItem(Pet& p, Item it);
ActResult petClean(Pet& p);
ActResult petMedic(Pet& p);
void petSetLights(Pet& p, bool on);
void petTrained(Pet& p, bool success);
// Applies a finished battle. Returns true if the pet got injured.
bool petBattled(Pet& p, bool won, uint32_t seed);

void petLog(Pet& p, uint8_t type, uint8_t a = 0, uint8_t b = 0, uint32_t t = 0);
const Event* petLogAt(const Pet& p, int i);  // 0 = newest; nullptr past the end

// Set by petTick when the form changes (UI shows the animation). Cleared by the UI.
extern int gPetEvolvedFrom;
extern bool gPetDied;
