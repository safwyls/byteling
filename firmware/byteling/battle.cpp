#include "battle.h"
#include <string.h>
#include "species.h"

static uint32_t next(uint32_t& x) {
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return x;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

BattleResult battleRun(const Fighter& a, const Fighter& b, uint32_t seed, int bonusA, int bonusB) {
  BattleResult r;
  memset(&r, 0, sizeof r);
  uint32_t x = seed | 1;
  int pa = a.power > 0 ? a.power : 1, pb = b.power > 0 ? b.power : 1;
  // hit chance: 50% at even power, swinging with the power ratio, 15..90%
  int chA = clampi(50 + (pa - pb) * 60 / (pa + pb) + bonusA, 15, 90);
  int chB = clampi(50 + (pb - pa) * 60 / (pa + pb) + bonusB, 15, 90);
  int ha = 0, hb = 0;
  for (int i = 0; i < BATTLE_MAX_ROUNDS; i++) {
    r.aHit[i] = (int)(next(x) % 100) < chA;
    r.bHit[i] = (int)(next(x) % 100) < chB;
    ha += r.aHit[i];
    hb += r.bHit[i];
    r.rounds = i + 1;
    if (ha >= BATTLE_HITS || hb >= BATTLE_HITS) break;
  }
  if (ha != hb) r.aWins = ha > hb;
  else r.aWins = (pa != pb) ? pa > pb : (next(x) & 1);  // a draw on hits goes to the stronger
  return r;
}

Fighter battleCpu(uint8_t stage, uint32_t seed) {
  uint32_t x = seed | 1;
  uint8_t pool[SP_COUNT];
  int n = 0;
  for (int i = 0; i < SP_COUNT; i++)   // tinted Glytch and Bitrot are colours, not more opponents
    if (SPECIES[i].stage == stage && speciesBase(i) == i && !speciesRetired(i)) pool[n++] = (uint8_t)i;
  Fighter f;
  memset(&f, 0, sizeof f);
  f.species = n ? pool[next(x) % n] : (uint8_t)SP_PRISMITE;
  f.strength = (uint8_t)(1 + next(x) % 4);
  f.effort = (uint8_t)(next(x) % 5);
  f.power = (uint16_t)(SPECIES[f.species].power + f.strength * 6 + f.effort * 4);
  strncpy(f.name, SPECIES[f.species].name, sizeof f.name - 1);
  return f;
}
