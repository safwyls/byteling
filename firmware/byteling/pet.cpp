#include "pet.h"
#include "history.h"
#include <string.h>

int gPetEvolvedFrom = -1;
bool gPetDied = false;
uint8_t gPetDifficulty = DIFF_NORMAL;

//                          drain poop  call lights piles odds  sickMs neglect ill   inj  hurt L/W od
static const Rules RULES[DIFF_COUNT] = {
    /* NORMAL */ {1.0f, 1.0f, 15,  60,   8,   600,  360,   720,   1440, 20,  25, 5,  4},
    /* EASY   */ {0.6f, 1.5f, 45,  120,  8,   0,    720,   2880,  4320, 0,   10, 2,  6},
    /* HARD   */ {1.3f, 0.8f, 10,  30,   6,   300,  240,   480,   720,  15,  35, 8,  3},
};

const Rules& petRules(uint8_t d) { return RULES[d < DIFF_COUNT ? d : DIFF_NORMAL]; }
const char* difficultyName(uint8_t d) {
  static const char* N[] = {"NORMAL", "EASY", "HARD"};
  return N[d < DIFF_COUNT ? d : DIFF_NORMAL];
}

static uint32_t rnd(Pet& p) {  // xorshift32, kept in the save so the pet replays the same way
  uint32_t x = p.seed ? p.seed : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  p.seed = x;
  return x;
}

static uint8_t maxEnergy(Stage s) {
  static const uint8_t E[] = {0, 0, 0, 3, 4, 5, 6};
  return E[s];
}

const Species& petSpecies(const Pet& p) { return SPECIES[p.species < SP_COUNT ? p.species : 0]; }

static uint16_t poopPeriod(const Species& s) { return (uint16_t)(s.poopMin * 4 * petRules(gPetDifficulty).poopEvery + 0.5f); }

static void resetTimers(Pet& p) {
  const Species& s = petSpecies(p);
  p.hungerT = s.hungerMin * 4;
  p.strengthT = s.strengthMin * 4;
  p.poopT = poopPeriod(s);
}

void petNew(Pet& p, uint32_t now, uint16_t generation, uint32_t seed) {
  if (petValid(p) && p.alive) historyEnded(p, END_STARTED_OVER);  // replaced while alive
  memset(&p, 0, sizeof p);
  p.magic = PET_MAGIC;
  p.version = 1;
  p.generation = generation;
  p.species = SP_EGG;
  p.alive = 1;
  p.born = p.lastTick = now;
  p.lightsOn = 1;
  p.seed = seed | 1;
  petLog(p, EV_NEW_EGG, 0, 0, now);
  historyStart(p);
}

bool petValid(const Pet& p) { return p.magic == PET_MAGIC && p.version == 1 && p.species < SP_COUNT; }

void petLog(Pet& p, uint8_t type, uint8_t a, uint8_t b, uint32_t t) {
  Event& e = p.log[p.logHead % EVENT_LOG];
  e.t = t ? t : p.lastTick;
  e.type = type;
  e.a = a;
  e.b = b;
  p.logHead = (p.logHead + 1) % EVENT_LOG;
}

const Event* petLogAt(const Pet& p, int i) {
  if (i < 0 || i >= EVENT_LOG) return nullptr;
  const Event& e = p.log[(p.logHead + EVENT_LOG - 1 - i) % EVENT_LOG];
  return e.type == EV_NONE ? nullptr : &e;
}

static void mistake(Pet& p) {
  if (p.mistakes < 255) p.mistakes++;
  p.totalMistakes++;
  petLog(p, EV_MISTAKE, p.mistakes);
}

static void die(Pet& p, Death why) {
  p.alive = 0;
  p.death = why;
  p.asleep = 0;
  petLog(p, EV_DEATH, why, p.species);
  gPetDied = true;
  historyEnded(p, why);
}

static void evolve(Pet& p, int to) {
  int from = p.species;
  p.species = (uint8_t)to;
  p.stageMin = 0;
  p.mistakes = p.overfeed = 0;
  p.trainings = p.battles = p.wins = 0;
  const Species& s = petSpecies(p);
  if (p.weight < s.minWeight) p.weight = s.minWeight;
  if (from == SP_EGG) { p.hunger = 1; p.strength = 1; }
  p.energy = maxEnergy(s.stage);
  p.hungerCall = p.strengthCall = 0;
  resetTimers(p);
  petLog(p, from == SP_EGG ? EV_HATCH : EV_EVOLVE, (uint8_t)from, (uint8_t)to);
  gPetEvolvedFrom = from;
  historyEvolved(p);
}

static bool inSleepWindow(const Species& s, int hour) {
  if (s.bedHour == s.wakeHour) return false;
  if (s.bedHour > s.wakeHour) return hour >= s.bedHour || hour < s.wakeHour;
  return hour >= s.bedHour && hour < s.wakeHour;
}

static uint32_t mix32(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
  return x;
}

// A restless form's day, worked out from when the pet was born and the date, so it's the same
// every time it's asked and differs between pets. Its bedtime and wake-up each wander up to an
// hour either way; about half the nights it's up for 20-45 minutes in the small hours; and it
// takes up to three naps of 45-90 minutes by day. Naps never call for the lights, and being up
// at night doesn't turn them back on, so going to bed with full hearts keeps it safe.
SleepState petRestlessAt(const Pet& p, const Species& s, int m, int32_t day) {
  uint32_t h = mix32((uint32_t)p.born ^ mix32((uint32_t)day * 0x9E3779B9u));
  int bed = (s.bedHour * 60 + (int)(h % 5) * 30 - 60 + 1440) % 1440;
  int wake = (s.wakeHour * 60 + (int)((h >> 3) % 5) * 30 - 60 + 1440) % 1440;
  bool night = bed > wake ? (m >= bed || m < wake) : (m >= bed && m < wake);
  if (night) {
    if ((h >> 6) & 1) {   // up for a while, somewhere between 01:00 and 04:00
      int up = 60 + (int)((h >> 7) % 180), len = 20 + (int)((h >> 15) % 26);
      if (m >= up && m < up + len) return SS_UP_AT_NIGHT;
    }
    return SS_SLEEP;
  }
  for (int i = 0; i < 3; i++) {   // naps from about 10:00, 14:00 and 18:00, each skipped now and then
    uint32_t n = mix32(h + (uint32_t)i * 0x632BE5ABu);
    if (n % 4 == 0) continue;
    int start = (10 + 4 * i) * 60 + (int)((n >> 2) % 120), len = 45 + (int)((n >> 9) % 46);
    if (m >= start && m < start + len) return SS_NAP;
  }
  return SS_AWAKE;
}

SleepState petSleepAt(const Pet& p, int localMin, int32_t day) {
  const Species& s = petSpecies(p);
  if (s.restless) return petRestlessAt(p, s, localMin, day);
  return inSleepWindow(s, localMin / 60) ? SS_SLEEP : SS_AWAKE;
}

// Count a call down: after `limit` unanswered minutes it becomes one care mistake.
static void call(Pet& p, bool calling, uint16_t& minutes, uint16_t limit) {
  if (!calling) { minutes = 0; return; }
  if (minutes == NEVER) return;
  if (++minutes >= limit) { mistake(p); minutes = NEVER; }
}

static void drain(uint16_t& t, uint8_t& hearts, uint16_t periodMin, float rate) {
  uint16_t dec = (uint16_t)(rate * 4.f + 0.5f);
  if (dec < 1) dec = 1;
  if (t <= dec) {
    if (hearts) hearts--;
    t = periodMin * 4;
  } else {
    t -= dec;
  }
}

static void step(Pet& p, int localMin, int32_t day, const Mods& m) {
  const Species& s = petSpecies(p);
  p.ageMin++;
  p.stageMin++;
  if (p.species == SP_EGG) {
    if (p.stageMin >= s.evolveMin) evolve(p, evolveTarget(p, localMin / 60));
    return;
  }

  // asleep: 1 = its night's sleep, 2 = a nap (restless forms only)
  SleepState ss = petSleepAt(p, localMin, day);
  uint8_t want = ss == SS_SLEEP ? 1 : ss == SS_NAP ? 2 : 0;
  if (want && !p.asleep) { p.asleep = want; p.lightsCall = 0; p.energyT = 0; }
  else if (want && p.asleep != want) { p.asleep = want; p.lightsCall = 0; }   // a nap ran into bedtime
  else if (!want && p.asleep) {
    // Morning: the lights come on and the day's walking allowance starts over. The end of a nap
    // or a wakeful spell in the night changes neither.
    bool morning = p.asleep == 1 && ss == SS_AWAKE;
    p.asleep = 0;
    p.lightsCall = 0;
    if (morning) { p.lightsOn = 1; p.stepEnergy = 0; p.stepCount = 0; }
  }
  if (s.bedHour == s.wakeHour && localMin == 0) { p.stepEnergy = 0; p.stepCount = 0; }  // never sleeps: new day at midnight

  const Rules& R = petRules(m.difficulty);
  if (p.asleep) {
    if (p.asleep == 1) call(p, p.lightsOn, p.lightsCall, R.lightsMin);   // naps don't need the lights off
    if (++p.energyT >= 60) {
      p.energyT = 0;
      if (p.energy < maxEnergy(s.stage)) p.energy++;
    }
  } else {
    drain(p.hungerT, p.hunger, s.hungerMin, m.hungerRate * R.drain);
    drain(p.strengthT, p.strength, s.strengthMin, m.strengthRate * R.drain);
    if (p.poopT <= 4) {
      p.poopT = poopPeriod(s);
      if (p.poop < 8) p.poop++;
      if (p.poop >= R.sickPiles && !p.sick) { p.sick = 1; p.sickMin = 0; petLog(p, EV_SICK); }
    } else {
      p.poopT -= 4;
    }
    if (R.randomSickOdds && p.poop >= 4 && !p.sick && rnd(p) % R.randomSickOdds == 0) { p.sick = 1; p.sickMin = 0; petLog(p, EV_SICK); }
    call(p, p.hunger == 0, p.hungerCall, R.callMin);
    call(p, p.strength == 0, p.strengthCall, R.callMin);
    p.neglectMin = (p.hunger == 0 && p.strength == 0) ? p.neglectMin + 1 : 0;
    if (m.mortal && p.neglectMin >= R.neglectDeathMin) { die(p, DEATH_NEGLECT); return; }
  }

  if (p.sick || p.injured) {
    p.sickMin++;
    if (p.sickMin % R.sickMistakeMin == 0) mistake(p);
    if (m.mortal && p.sickMin >= R.illDeathMin) { die(p, p.sick ? DEATH_SICKNESS : DEATH_INJURY); return; }
  }
  if (m.mortal && R.injuryDeath && p.injuries >= R.injuryDeath) { die(p, DEATH_INJURY); return; }
  if (m.mortal && s.lifeDays && p.ageMin >= (uint32_t)s.lifeDays * 1440u) { die(p, DEATH_OLD_AGE); return; }

  // Evolution: when the window opens, then once an hour until the conditions are met.
  if (s.evolveMin && p.stageMin >= s.evolveMin && (p.stageMin - s.evolveMin) % 60 == 0) {
    int to = evolveTarget(p);
    if (to >= 0) evolve(p, to);
  }
}

uint32_t petTick(Pet& p, uint32_t now, int32_t tzOffset, const Mods& m) {
  gPetDifficulty = m.difficulty < DIFF_COUNT ? m.difficulty : DIFF_NORMAL;
  if (!p.alive || now <= p.lastTick) return 0;
  uint32_t mins = (now - p.lastTick) / 60;
  const uint32_t cap = 7u * 1440u;
  if (mins > cap) {  // gone longer than a week: catch up the last week only
    p.lastTick = now - cap * 60;
    mins = cap;
  }
  for (uint32_t i = 0; i < mins && p.alive; i++) {
    p.lastTick += 60;
    int64_t local = (int64_t)p.lastTick + tzOffset;
    int lm = (int)(((local / 60) % 1440 + 1440) % 1440);
    int32_t day = (int32_t)((local - (int64_t)lm * 60) / 86400);   // local days since 1970
    step(p, lm, day, m);
  }
  return mins;
}

bool petCalling(const Pet& p) {
  if (!p.alive || p.species == SP_EGG) return false;
  if (p.asleep) return p.asleep == 1 && p.lightsOn;   // a nap doesn't ask for the lights
  return p.hunger == 0 || p.strength == 0;
}

bool petCanBattle(const Pet& p) {
  return p.alive && petSpecies(p).stage >= ST_CHILD && p.energy > 0 && !p.sick && !p.injured && !p.asleep;
}

int petEffort(const Pet& p) { return p.trainings / 4 > 4 ? 4 : p.trainings / 4; }

int petPower(const Pet& p) {
  int veteran = p.totalWins / 10;
  if (veteran > 10) veteran = 10;
  return petSpecies(p).power + p.strength * 6 + petEffort(p) * 4 + veteran;
}

uint16_t petAgeDays(const Pet& p) { return (uint16_t)(p.ageMin / 1440); }

static ActResult careGate(const Pet& p) {
  if (!p.alive) return ACT_DEAD;
  if (p.species == SP_EGG) return ACT_NOT_NEEDED;
  if (p.asleep) return ACT_ASLEEP;
  return ACT_OK;
}

ActResult petFeedMeat(Pet& p) {
  ActResult g = careGate(p);
  if (g != ACT_OK) return g;
  p.weight++;
  p.hungerCall = 0;
  if (p.hunger >= 4) {
    if (p.overfeed < 255) p.overfeed++;
    return ACT_OVERFED;
  }
  p.hunger++;
  return ACT_OK;
}

ActResult petFeedProtein(Pet& p) {
  ActResult g = careGate(p);
  if (g != ACT_OK) return g;
  if (p.sick) return ACT_SICK;
  p.weight += 2;
  p.strengthCall = 0;
  if (++p.proteins >= 4) {
    p.proteins = 0;
    if (p.energy < maxEnergy(petSpecies(p).stage)) p.energy++;
  }
  if (p.strength >= 4) {
    if (++p.overdose >= petRules(gPetDifficulty).overdoseSick) { p.overdose = 0; p.sick = 1; p.sickMin = 0; petLog(p, EV_SICK); }
    return ACT_OVERFED;
  }
  p.strength++;
  return ACT_OK;
}

uint8_t petMaxEnergy(const Pet& p) { return maxEnergy(petSpecies(p).stage); }
uint8_t petStepCap(const Pet& p) { return petMaxEnergy(p) / 2; }

int petAddSteps(Pet& p, uint32_t steps) {
  if (!p.alive || !steps) return 0;
  const uint8_t full = petMaxEnergy(p), cap = petStepCap(p);
  int gained = 0;
  uint32_t total = p.stepCount + steps;
  while (total >= STEPS_PER_ENERGY && p.stepEnergy < cap && p.energy < full) {
    total -= STEPS_PER_ENERGY;
    p.energy++;
    p.stepEnergy++;
    gained++;
  }
  // Only carry steps toward a point that can still be earned today.
  p.stepCount = (p.stepEnergy < cap && p.energy < full) ? (uint16_t)total : 0;
  return gained;
}

ActResult petMedic(Pet& p) {
  if (!p.alive) return ACT_DEAD;
  if (!p.sick && !p.injured) return ACT_NOT_NEEDED;
  p.sick = p.injured = 0;
  p.sickMin = 0;
  petLog(p, EV_HEALED);
  return ACT_OK;
}

uint8_t* petItems(Pet& p, uint8_t it) {
  if (it == ITEM_TREAT || it == ITEM_PILL) return &p.items[it];
  if (it == ITEM_ENERGY) return &p.energyTreats;
  return nullptr;
}
uint8_t petItemCount(const Pet& p, uint8_t it) {
  const uint8_t* n = petItems(const_cast<Pet&>(p), it);
  return n ? *n : 0;
}

const char* itemName(uint8_t it) {
  static const char* N[ITEM_COUNT] = {"treat", "pill", "energy"};
  return it < ITEM_COUNT ? N[it] : "?";
}
int itemFromName(const char* s) {
  for (int i = 0; i < ITEM_COUNT; i++)
    if (!strcmp(s, itemName(i))) return i;
  return -1;
}

ActResult petUseItem(Pet& p, Item it) {
  uint8_t* have = petItems(p, it);
  if (!have || *have == 0) return ACT_NOT_NEEDED;
  ActResult r;
  if (it == ITEM_PILL) {
    r = petMedic(p);
  } else if (it == ITEM_ENERGY) {
    r = careGate(p);
    if (r == ACT_OK) {
      if (p.energy >= petMaxEnergy(p)) r = ACT_NOT_NEEDED;   // full, or too young to have any
      else p.energy++;
    }
  } else {
    r = careGate(p);
    if (r == ACT_OK) {
      p.hunger = p.hunger + 2 > 4 ? 4 : p.hunger + 2;
      p.strength = p.strength + 2 > 4 ? 4 : p.strength + 2;
      p.weight++;
      p.hungerCall = p.strengthCall = 0;
    }
  }
  if (r == ACT_OK) (*have)--;
  return r;
}

ActResult petClean(Pet& p) {
  if (!p.alive) return ACT_DEAD;
  if (!p.poop) return ACT_NOT_NEEDED;
  p.poop = 0;
  return ACT_OK;
}

void petSetLights(Pet& p, bool on) {
  p.lightsOn = on;
  if (!on && p.lightsCall != NEVER) p.lightsCall = 0;
}

void petTrained(Pet& p, bool success) {
  p.trainings++;
  p.totalTrainings++;
  const Species& s = petSpecies(p);
  if (success) {
    if (p.strength < 4) p.strength++;
    p.strengthCall = 0;
    p.weight = p.weight >= s.minWeight + 2 ? p.weight - 2 : s.minWeight;
  }
  petLog(p, success ? EV_TRAIN_OK : EV_TRAIN_FAIL);
}

bool petBattled(Pet& p, bool won, uint32_t seed) {
  const Species& s = petSpecies(p);
  if (p.energy) p.energy--;
  p.battles++;
  p.totalBattles++;
  p.weight = p.weight >= s.minWeight + 4 ? p.weight - 4 : s.minWeight;
  if (won) { p.wins++; p.totalWins++; }
  petLog(p, won ? EV_WIN : EV_LOSS);
  uint32_t r = seed * 2654435761u >> 16;
  const Rules& R = petRules(gPetDifficulty);
  bool hurt = (r % 100) < (won ? R.hurtWinPct : R.hurtLossPct);
  if (hurt) {
    p.injured = 1;
    p.sickMin = 0;
    p.injuries++;
    petLog(p, EV_INJURED);
  }
  return hurt;
}
