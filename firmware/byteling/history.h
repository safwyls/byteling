// Past pets: each life's forms (and when it reached them), how it ended, and its lifetime record.
// pet.cpp keeps it up to date (evolving, dying, starting a new egg); hosts save and load it as one
// blob, like the pet, and save it when gHistoryDirty is set.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "pet.h"

constexpr int LIFE_FORMS = 8;     // egg, baby I, baby II, child, adult, perfect, ultimate (+1 spare)
constexpr int HISTORY_MAX = 12;   // past lives kept; the oldest drops off
constexpr uint8_t END_STARTED_OVER = 0xFE;   // `death` for a pet replaced by NEW EGG while alive

struct PastPet {
  uint32_t born, ended;           // game clock (unix seconds); ended 0 = still alive
  uint32_t ageMin;                // age when it ended
  uint32_t at[LIFE_FORMS];        // when it reached each form (game clock)
  uint8_t species[LIFE_FORMS];
  uint16_t generation;
  uint8_t forms, death;           // forms filled in; Death or END_STARTED_OVER
  uint16_t mistakes, trainings, battles, wins;   // lifetime totals
  uint8_t difficulty, _p[3];
  char nick[12];                  // its nickname, if it had one
};
static_assert(sizeof(PastPet) == 80, "saved layout");

struct History {
  uint32_t magic;
  uint16_t count, _p;
  PastPet cur;                    // the pet alive now (generation 0 = none)
  PastPet past[HISTORY_MAX];      // newest first
};
constexpr uint32_t HISTORY_MAGIC = 0xB7415701u;

extern History gHistory;
extern bool gHistoryDirty;

// Starts the record for a new egg (pet.cpp calls these).
void historyStart(const Pet& p);
void historyEvolved(const Pet& p);
// The pet died (death set) or is being replaced (death = END_STARTED_OVER).
void historyEnded(const Pet& p, uint8_t death);
// After loading: no saved history (first run with this firmware) or one for another pet. Rebuilds
// the current life from the pet's event log, as far back as the log goes.
void historyAdopt(const Pet& p);
bool historyValid(const History& h);
// Names for the end of a life: "NEGLECT", "SICKNESS", "INJURY", "OLD AGE", "STARTED OVER".
const char* historyEndName(uint8_t death);
