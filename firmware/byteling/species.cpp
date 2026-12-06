#include "species.h"
#include "pet.h"

// Timings follow the classic virtual-pet rhythm: babies need attention every few
// minutes, grown forms every hour or so. Evolution windows: 10 min, 1 h, 1 day,
// 1.5 days, then battle-gated steps every 2-3 days.
//                    sheet         name          stage        pow  hun  str  poop bed wake  evolve life wt  float shot
const Species SPECIES[SP_COUNT] = {
    {"egg",        "DATA EGG",   ST_EGG,      0,   0,   0,   0,   0, 0,   10,   0,  0,  false, 0xFFFF},
    {"mote",       "MOTE",       ST_BABY1,    0,   4,   5,   9,   0, 0,   60,   0,  5,  true,  0x7FFF},
    {"nebbit",     "NEBBIT",     ST_BABY2,    0,  30,  30,  60,  20, 9,  1440,  0, 10,  true,  0xF6DF},
    {"prismite",   "PRISMITE",   ST_CHILD,   20,  60,  50, 120,  21, 8,  2160,  0, 20,  false, 0x4F1A},
    {"glytch",     "GLYTCH",     ST_CHILD,   16,  55,  50, 110,  21, 8,  2160,  0, 20,  false, 0xF9F9},
    {"nebulisk",   "NEBULISK",   ST_ADULT,   50,  80,  70, 150,  22, 8,  2880, 16, 30,  true,  0x9F9F},
    {"hexmoth",    "HEXMOTH",    ST_ADULT,   44,  75,  70, 150,  22, 8,  2880, 16, 25,  true,  0xFE67},
    {"oculord",    "OCULORD",    ST_ADULT,   40,  70,  65, 140,  22, 8,  2880, 15, 30,  true,  0xF9E7},
    {"mirebloat",  "MIREBLOAT",  ST_ADULT,   34,  65,  60, 120,  22, 8,  2880, 15, 40,  false, 0xCFEB},
    {"seraphex",   "SERAPHEX",   ST_PERFECT, 80,  90,  80, 180,  23, 9,  4320, 20, 40,  true,  0xFE69},
    {"voidmantis", "VOIDMANTIS", ST_PERFECT, 76,  90,  80, 180,  23, 9,  4320, 20, 35,  false, 0xC2DF},
    {"abyssmaw",   "ABYSSMAW",   ST_PERFECT, 70,  85,  80, 170,  23, 9,  4320, 20, 45,  true,  0xFF09},
    {"empyrean",   "EMPYREAN",   ST_ULTIMATE,120, 100, 90, 200,  23, 9,     0, 25, 50,  false, 0xFFF9},
    {"eclipsar",   "ECLIPSAR",   ST_ULTIMATE,115, 100, 90, 200,  23, 9,     0, 25, 50,  true,  0xFBC5},
};

const char* stageName(Stage s) {
  static const char* N[] = {"EGG", "BABY I", "BABY II", "CHILD", "ADULT", "PERFECT", "ULTIMATE"};
  return N[s];
}

static int winPct(const Pet& p) { return p.battles ? p.wins * 100 / p.battles : 0; }

// Keep these in step with evolveTarget below. The counts (mistakes, trainings, overfeeding,
// battles) are what happened in the form it evolves from; they reset at each evolution.
const char* evolveHow(int species) {
  switch (species) {
    case SP_EGG: return "Every Byteling starts as an egg.";
    case SP_MOTE: return "Hatches from the egg after 10 minutes.";
    case SP_NEBBIT: return "From Mote, after 1 hour.";
    case SP_PRISMITE: return "From Nebbit after 1 day, with 3 or fewer care mistakes.";
    case SP_GLYTCH: return "From Nebbit after 1 day, with 4 or more care mistakes.";
    case SP_NEBULISK: return "From Prismite after 1.5 days: 16+ trainings, 2 or fewer mistakes, overfed under 8 times.";
    case SP_HEXMOTH:
      return "From Prismite after 1.5 days: 8+ trainings, 5 or fewer mistakes, overfed under 8 times (if it misses "
             "Nebulisk). From Glytch: 12+ trainings, 3 or fewer mistakes.";
    case SP_OCULORD:
      return "From Prismite after 1.5 days if overfed 8+ times or it misses Nebulisk and Hexmoth. From Glytch if "
             "overfed 6+ times and it misses Hexmoth.";
    case SP_MIREBLOAT: return "From Glytch after 1.5 days, if it misses Hexmoth and Oculord.";
    case SP_SERAPHEX: return "From Nebulisk after 2 days: 15+ battles, 70% or more won.";
    case SP_VOIDMANTIS: return "From Hexmoth after 2 days: 15+ battles, 60% or more won.";
    case SP_ABYSSMAW: return "From Oculord or Mirebloat after 2 days: 15+ battles, 50% or more won.";
    case SP_EMPYREAN: return "From Seraphex after 3 days: 20+ battles, 70% or more won.";
    case SP_ECLIPSAR: return "From Voidmantis or Abyssmaw after 3 days: 20+ battles, 60% or more won.";
    default: return "";
  }
}

int evolveTarget(const Pet& p) {
  switch (p.species) {
    case SP_EGG: return SP_MOTE;
    case SP_MOTE: return SP_NEBBIT;
    case SP_NEBBIT: return p.mistakes <= 3 ? SP_PRISMITE : SP_GLYTCH;
    case SP_PRISMITE:
      if (p.overfeed >= 8) return SP_OCULORD;
      if (p.mistakes <= 2 && p.trainings >= 16) return SP_NEBULISK;
      if (p.mistakes <= 5 && p.trainings >= 8) return SP_HEXMOTH;
      return SP_OCULORD;
    case SP_GLYTCH:
      if (p.mistakes <= 3 && p.trainings >= 12) return SP_HEXMOTH;
      if (p.overfeed >= 6) return SP_OCULORD;
      return SP_MIREBLOAT;
    // From here on, evolving takes a battle record in the current form.
    case SP_NEBULISK: return (p.battles >= 15 && winPct(p) >= 70) ? SP_SERAPHEX : -1;
    case SP_HEXMOTH: return (p.battles >= 15 && winPct(p) >= 60) ? SP_VOIDMANTIS : -1;
    case SP_OCULORD:
    case SP_MIREBLOAT: return (p.battles >= 15 && winPct(p) >= 50) ? SP_ABYSSMAW : -1;
    case SP_SERAPHEX: return (p.battles >= 20 && winPct(p) >= 70) ? SP_EMPYREAN : -1;
    case SP_VOIDMANTIS:
    case SP_ABYSSMAW: return (p.battles >= 20 && winPct(p) >= 60) ? SP_ECLIPSAR : -1;
    default: return -1;
  }
}
