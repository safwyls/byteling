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

// Gifts. Their numbers travel between boards and phones (ESP-NOW, BLE): only append.
enum Item : uint8_t { ITEM_TREAT, ITEM_PILL, ITEM_ENERGY, ITEM_COUNT };

struct Pet {
  uint32_t magic;
  uint16_t version, generation;
  uint8_t species, alive, death;
  uint8_t energyTreats;           // ITEM_ENERGY gifts held (in what was padding: older saves read 0)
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
  uint8_t asleep, lightsOn;       // asleep: 1 its night's sleep, 2 a nap (restless forms)
  uint8_t items[2];               // treats and pills held (energy treats: energyTreats; see petItems)
  uint32_t seed;
  Event log[EVENT_LOG];
  uint8_t logHead;
  // Walking (in what was padding, so older saves read zero and the layout stays the same):
  uint8_t stepEnergy;             // energy points earned from steps since the pet last woke
  uint16_t stepCount;             // steps toward the next one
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

// Whether a form is asleep at a local minute of the day (0-1439) on local day `day` (days since
// 1970). Most keep their species' bed and wake hours; restless ones (the glitch line) wander.
enum SleepState : uint8_t { SS_AWAKE, SS_SLEEP, SS_NAP, SS_UP_AT_NIGHT };
SleepState petSleepAt(const Pet& p, int localMin, int32_t day);
SleepState petRestlessAt(const Pet& p, const Species& s, int localMin, int32_t day);
bool petCanBattle(const Pet& p);
int petEffort(const Pet& p);                 // 0..4 hearts from training count
int petPower(const Pet& p);
uint16_t petAgeDays(const Pet& p);

ActResult petFeedMeat(Pet& p);
ActResult petFeedProtein(Pet& p);
ActResult petUseItem(Pet& p, Item it);       // an energy treat gives one energy point
uint8_t* petItems(Pet& p, uint8_t it);       // how many of a gift it holds (nullptr: no such item)
uint8_t petItemCount(const Pet& p, uint8_t it);
const char* itemName(uint8_t it);            // "treat", "pill", "energy" (API and app words)
int itemFromName(const char* s);             // -1 if unknown
ActResult petClean(Pet& p);
ActResult petMedic(Pet& p);

// Walking tops energy up between sleeps: one point per STEPS_PER_ENERGY steps, at most half the
// form's full energy per day (the allowance resets when the pet wakes). Steps don't bank: none
// count while energy is full or the day's allowance is used up. Returns the points gained.
constexpr uint16_t STEPS_PER_ENERGY = 1000;
int petAddSteps(Pet& p, uint32_t steps);
uint8_t petMaxEnergy(const Pet& p);
uint8_t petStepCap(const Pet& p);            // energy points walking can give per day
void petSetLights(Pet& p, bool on);
void petTrained(Pet& p, bool success);
// Applies a finished battle. Returns true if the pet got injured.
bool petBattled(Pet& p, bool won, uint32_t seed);

void petLog(Pet& p, uint8_t type, uint8_t a = 0, uint8_t b = 0, uint32_t t = 0);
const Event* petLogAt(const Pet& p, int i);  // 0 = newest; nullptr past the end

// Set by petTick when the form changes (UI shows the animation). Cleared by the UI.
extern int gPetEvolvedFrom;
extern bool gPetDied;
