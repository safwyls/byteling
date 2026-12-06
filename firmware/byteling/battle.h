// Battles: both sides fire each round; first to land 3 hits wins. Deterministic for a
// given seed, so two boards linked over ESP-NOW compute the same fight.
#pragma once
#include <stdint.h>

struct Fighter {
  uint8_t species;
  uint8_t strength, effort;
  uint8_t _pad;
  uint16_t power;
  char name[12];
};

constexpr int BATTLE_HITS = 3;
constexpr int BATTLE_MAX_ROUNDS = 12;

struct BattleResult {
  uint8_t rounds;
  uint8_t aHit[BATTLE_MAX_ROUNDS];   // A's shot hit B this round
  uint8_t bHit[BATTLE_MAX_ROUNDS];
  bool aWins;
};

// bonusA/B: extra hit chance in percent (from the charge timing minigame).
BattleResult battleRun(const Fighter& a, const Fighter& b, uint32_t seed, int bonusA, int bonusB);
// A computer opponent for a pet of this stage.
Fighter battleCpu(uint8_t stage, uint32_t seed);
