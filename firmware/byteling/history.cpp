#include "history.h"
#include <string.h>
#include "host.h"
#include "species.h"

History gHistory = {HISTORY_MAGIC, 0, 0, {}, {}};
bool gHistoryDirty = false;

static void addForm(PastPet& r, uint8_t species, uint32_t t) {
  if (r.forms && r.species[r.forms - 1] == species) return;
  if (r.forms >= LIFE_FORMS) return;
  r.species[r.forms] = species;
  r.at[r.forms] = t;
  r.forms++;
}

void historyStart(const Pet& p) {
  PastPet& r = gHistory.cur;
  memset(&r, 0, sizeof r);
  r.born = p.born;
  r.generation = p.generation;
  addForm(r, (uint8_t)p.species, p.born);
  gHistory.magic = HISTORY_MAGIC;
  gHistoryDirty = true;
}

void historyEvolved(const Pet& p) {
  if (gHistory.cur.generation != p.generation) historyStart(p);
  addForm(gHistory.cur, (uint8_t)p.species, p.lastTick);
  gHistoryDirty = true;
}

void historyEnded(const Pet& p, uint8_t death) {
  if (gHistory.cur.generation != p.generation) historyAdopt(p);
  PastPet r = gHistory.cur;
  addForm(r, (uint8_t)p.species, p.lastTick);
  r.ended = p.lastTick ? p.lastTick : 1;
  r.ageMin = p.ageMin;
  r.death = death;
  r.mistakes = p.totalMistakes;
  r.trainings = p.totalTrainings;
  r.battles = p.totalBattles;
  r.wins = p.totalWins;
  r.difficulty = gPetDifficulty;
  memcpy(r.nick, gSettings.nick, sizeof r.nick);
  r.nick[sizeof r.nick - 1] = 0;
  memmove(&gHistory.past[1], &gHistory.past[0], sizeof(PastPet) * (HISTORY_MAX - 1));
  gHistory.past[0] = r;
  if (gHistory.count < HISTORY_MAX) gHistory.count++;
  memset(&gHistory.cur, 0, sizeof gHistory.cur);
  gHistoryDirty = true;
}

void historyAdopt(const Pet& p) {
  if (!historyValid(gHistory)) {
    memset(&gHistory, 0, sizeof gHistory);
    gHistory.magic = HISTORY_MAGIC;
  }
  if (!petValid(p) || (gHistory.cur.generation == p.generation && gHistory.cur.forms)) return;
  // Rebuild this life from the event log (oldest first). Forms from before the log's reach are
  // lost; the egg and the current form are always there.
  historyStart(p);
  for (int i = EVENT_LOG - 1; i >= 0; i--) {
    const Event* e = petLogAt(p, i);
    if (e && (e->type == EV_HATCH || e->type == EV_EVOLVE) && e->b < SP_COUNT && e->t >= p.born)
      addForm(gHistory.cur, e->b, e->t);
  }
  addForm(gHistory.cur, (uint8_t)p.species, p.lastTick);
  gHistoryDirty = true;
}

bool historyValid(const History& h) {
  return h.magic == HISTORY_MAGIC && h.count <= HISTORY_MAX && h.cur.forms <= LIFE_FORMS;
}

const char* historyEndName(uint8_t death) {
  switch (death) {
    case DEATH_NEGLECT: return "NEGLECT";
    case DEATH_SICKNESS: return "SICKNESS";
    case DEATH_INJURY: return "INJURY";
    case DEATH_OLD_AGE: return "OLD AGE";
    case END_STARTED_OVER: return "STARTED OVER";
    default: return "";
  }
}
