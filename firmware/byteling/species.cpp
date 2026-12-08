#include "species.h"
#include "pet.h"

// Timings follow the classic virtual-pet rhythm: babies need attention every few
// minutes, grown forms every hour or so. Evolution windows: 10 min, 1 h, 1 day,
// 1.5 days, then battle-gated steps every 2-3 days.
// Bedtimes follow the line: meteor is up early and early to bed, aurora rises at dawn, gravity and
// moth keep later hours the further they grow, and the glitch line is restless (pet.cpp).
//                             sheet              name          stage        pow  hun  str  poop bed wake  evolve life wt  float shot   restless
const Species SPECIES[SP_COUNT] = {
    /* 0 */ {"egg",             "DATA EGG",   ST_EGG,      0,   0,   0,   0,   0, 0,   10,   0,  0,  false, 0xFFFF},
    /* 1 */ {"mote",            "MOTE",       ST_BABY1,    0,   4,   5,   9,   0, 0,   60,   0,  5,  true,  0x7FFF},
    /* 2 */ {"nebbit",          "NEBBIT",     ST_BABY2,    0,  30,  30,  60, 20, 9,  1440,  0, 10,  true,  0xF6DF},
    /* 3 */ {"prismite",        "PRISMITE",   ST_CHILD,   20,  60,  50, 120, 21, 8,  2160,  0, 20,  false, 0x4F1A},
    /* 4 */ {"glytch",          "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0xF9F9, true},
    /* 5 */ {"nebulisk",        "NEBULISK",   ST_ADULT,   50,  80,  70, 150, 22, 8,  2880, 16, 30,  true,  0x9F9F},
    /* 6 */ {"hexmoth",         "HEXMOTH",    ST_ADULT,   44,  75,  70, 150,  0, 10,  2880, 16, 25,  true,  0xFE67},
    /* 7 */ {"oculord",         "OCULORD",    ST_ADULT,   40,  70,  65, 140, 22, 7,  2880, 15, 30,  true,  0xF9E7},
    /* 8 */ {"bitrot",          "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0xCFEB, true},
    /* 9 */ {"seraphex",        "SERAPHEX",   ST_PERFECT, 80,  90,  80, 180, 22, 6,  4320, 20, 40,  true,  0xFE69},
    /*10 */ {"voidmantis",      "VOIDMANTIS", ST_PERFECT, 76,  90,  80, 180,  1, 11,  4320, 20, 35,  false, 0xC2DF},
    /*11 */ {"abyssmaw",        "ABYSSMAW",   ST_PERFECT, 70,  85,  80, 170,  0, 8,  4320, 20, 45,  true,  0xFF09, true},
    /*12 */ {"empyrean",        "EMPYREAN",   ST_ULTIMATE,120, 100, 90, 200, 22, 5,     0, 25, 50,  false, 0xFFF9},
    /*13 */ {"eclipsar",        "ECLIPSAR",   ST_ULTIMATE,115, 100, 90, 200,  0, 8,     0, 25, 50,  true,  0xFBC5},
    /*14 */ {"grit",            "GRIT",       ST_BABY1,    0,   4,   5,   9,   0, 0,   60,   0,  5,  true,  0xFD88},
    /*15 */ {"wickit",          "WICKIT",     ST_BABY1,    0,   4,   5,   9,   0, 0,   60,   0,  5,  true,  0xF609},
    /*16 */ {"lumiveil",        "LUMIVEIL",   ST_BABY2,    0,  30,  30,  60, 20, 7,  1440,  0, 10,  true,  0x7F59},
    /*17 */ {"spinnet",         "SPINNET",    ST_BABY2,    0,  30,  30,  60, 21, 10,  1440,  0, 10,  false, 0xF690},
    /*18 */ {"smoglet",         "SMOGLET",    ST_BABY2,    0,  25,  28,  50, 21, 8,  1440,  0, 10,  true,  0xB558, true},
    /*19 */ {"kindlet",         "KINDLET",    ST_BABY2,    0,  28,  30,  60, 19, 7,  1440,  0, 10,  false, 0xFC46},
    /*20 */ {"gravlet",         "GRAVLET",    ST_BABY2,    0,  30,  32,  60, 21, 9,  1440,  0, 10,  true,  0xAD9F},
    /*21 */ {"halomir",         "HALOMIR",    ST_CHILD,   19,  60,  50, 120, 21, 6,  2160,  0, 20,  true,  0xA7FB},
    /*22 */ {"chrysalix",       "CHRYSALIX",  ST_CHILD,   18,  60,  55, 120, 23, 10,  2160,  0, 20,  true,  0xFF14},
    /*23 */ {"comette",         "COMETTE",    ST_CHILD,   21,  55,  50, 120, 20, 6,  2160,  0, 20,  true,  0xCF5F},
    /*24 */ {"ringlet",         "RINGLET",    ST_CHILD,   19,  60,  50, 120, 22, 9,  2160,  0, 20,  true,  0xC65D},
    /*25 */ {"borealyx",        "BOREALYX",   ST_ADULT,   48,  80,  70, 150, 21, 5,  2880, 16, 28,  true,  0xFC1A},
    /*26 */ {"bolidax",         "BOLIDAX",    ST_ADULT,   52,  70,  65, 140, 20, 5,  2880, 16, 35,  false, 0xFB44},
    /*27 */ {"pulsyx",          "PULSYX",     ST_ADULT,   47,  80,  70, 150, 23, 9,  2880, 16, 30,  true,  0xD75F},
    /*28 */ {"novarex",         "NOVAREX",    ST_PERFECT, 82,  85,  80, 180, 21, 4,  4320, 20, 40,  true,  0xFF94},
    /*29 */ {"binaryx",         "BINARYX",    ST_PERFECT, 78,  90,  80, 180,  0, 9,  4320, 20, 40,  true,  0xFD8C},
    /*30 */ {"singulon",        "SINGULON",   ST_ULTIMATE,118, 100, 90, 200,  1, 10,     0, 25, 50,  true,  0xFCC8},
    /*31 */ {"noctarch",        "NOCTARCH",   ST_ULTIMATE,117, 100, 90, 200,  2, 11,     0, 25, 45,  true,  0xCFE8},
    /*32 */ {"glytch_aurora",   "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0x7F59, true},
    /*33 */ {"glytch_stardust", "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0x4D5F, true},
    /*34 */ {"glytch_moth",     "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0xF609, true},
    /*35 */ {"glytch_meteor",   "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0xFC46, true},
    /*36 */ {"glytch_gravity",  "GLYTCH",     ST_CHILD,   16,  55,  50, 110, 22, 8,  2160,  0, 20,  false, 0xAD9F, true},
    /*37 */ {"bitrot_aurora",   "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0x7F59, true},
    /*38 */ {"bitrot_stardust", "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0x4D5F, true},
    /*39 */ {"bitrot_moth",     "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0xF609, true},
    /*40 */ {"bitrot_meteor",   "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0xFC46, true},
    /*41 */ {"bitrot_gravity",  "BITROT",     ST_ADULT,   34,  65,  60, 120, 23, 8,  2880, 15, 40,  false, 0xAD9F, true},
};
static_assert(sizeof(SPECIES) / sizeof(SPECIES[0]) == SP_COUNT, "one row per species");

const char* stageName(Stage s) {
  static const char* N[] = {"EGG", "BABY I", "BABY II", "CHILD", "ADULT", "PERFECT", "ULTIMATE"};
  return N[s];
}

int speciesBase(int sp) {
  if (sp >= SP_GLYTCH_AURORA && sp <= SP_GLYTCH_GRAVITY) return SP_GLYTCH;
  if (sp >= SP_BITROT_AURORA && sp <= SP_BITROT_GRAVITY) return SP_BITROT;
  return sp;
}

static const char* const LINE_NAME[LINE_COUNT] = {"aurora", "stardust", "moth", "meteor", "gravity"};

const char* speciesTintName(int sp) {
  if (sp >= SP_GLYTCH_AURORA && sp <= SP_GLYTCH_GRAVITY) return LINE_NAME[sp - SP_GLYTCH_AURORA];
  if (sp >= SP_BITROT_AURORA && sp <= SP_BITROT_GRAVITY) return LINE_NAME[sp - SP_BITROT_AURORA];
  return nullptr;
}

static int winPct(const Pet& p) { return p.battles ? p.wins * 100 / p.battles : 0; }

// The line a Baby II or Child belongs to, for the colour of the Glytch or Bitrot it can turn into.
static PetLine lineOf(int sp) {
  switch (sp) {
    case SP_LUMIVEIL: case SP_HALOMIR: return LINE_AURORA;
    case SP_NEBBIT: case SP_PRISMITE: return LINE_STARDUST;
    case SP_SPINNET: case SP_CHRYSALIX: return LINE_MOTH;
    case SP_KINDLET: case SP_COMETTE: return LINE_METEOR;
    case SP_GRAVLET: case SP_RINGLET: return LINE_GRAVITY;
    default: return LINE_NONE;
  }
}
static int glytchFor(int sp) { PetLine l = lineOf(sp); return l == LINE_NONE ? SP_GLYTCH : SP_GLYTCH_AURORA + l; }
static int bitrotFor(int sp) {
  if (sp >= SP_GLYTCH_AURORA && sp <= SP_GLYTCH_GRAVITY) return SP_BITROT_AURORA + (sp - SP_GLYTCH_AURORA);
  PetLine l = lineOf(sp);
  return l == LINE_NONE ? SP_BITROT : SP_BITROT_AURORA + l;
}

// Keep these in step with evolveTarget below. The counts (mistakes, trainings, overfeeding,
// battles) are what happened in the form it evolves from; they reset at each evolution. Weight
// is the pet's weight when it evolves, as the status screen shows it.
const char* evolveHow(int species) {
  switch (species) {
    case SP_EGG: return "Every Byteling starts as an egg.";
    case SP_MOTE: return "Hatches from the egg at night (20:00-05:00) with the lights off.";
    case SP_WICKIT: return "Hatches from the egg at night (20:00-05:00) with the lights on.";
    case SP_GRIT: return "Hatches from the egg by day (05:00-20:00).";
    case SP_NEBBIT: return "From Mote after 1 hour, weighing 50 g or more, with 0-1 care mistakes.";
    case SP_LUMIVEIL: return "From Mote after 1 hour, weighing under 50 g, with 0-1 care mistakes.";
    case SP_GRAVLET: return "From Grit after 1 hour, weighing 50 g or more, with 0-1 care mistakes.";
    case SP_KINDLET: return "From Grit after 1 hour, weighing under 50 g, with 0-1 care mistakes.";
    case SP_SPINNET: return "From Wickit after 1 hour, with 0-1 care mistakes.";
    case SP_SMOGLET: return "From any Baby I after 1 hour with 2 or more care mistakes.";
    case SP_HALOMIR: return "From Lumiveil after 1 day, with 3 or fewer care mistakes.";
    case SP_PRISMITE: return "From Nebbit after 1 day, with 3 or fewer care mistakes.";
    case SP_CHRYSALIX: return "From Spinnet after 1 day, with 3 or fewer care mistakes.";
    case SP_COMETTE: return "From Kindlet after 1 day, with 3 or fewer care mistakes.";
    case SP_RINGLET: return "From Gravlet after 1 day, with 3 or fewer care mistakes.";
    case SP_GLYTCH: return "From Smoglet after 1 day.";
    case SP_GLYTCH_AURORA: return "From Lumiveil after 1 day, with 4 or more care mistakes.";
    case SP_GLYTCH_STARDUST: return "From Nebbit after 1 day, with 4 or more care mistakes.";
    case SP_GLYTCH_MOTH: return "From Spinnet after 1 day, with 4 or more care mistakes.";
    case SP_GLYTCH_METEOR: return "From Kindlet after 1 day, with 4 or more care mistakes.";
    case SP_GLYTCH_GRAVITY: return "From Gravlet after 1 day, with 4 or more care mistakes.";
    case SP_BOREALYX:
      return "After 1.5 days, well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): from Halomir "
             "weighing under 70 g, or from Chrysalix weighing 30 g or less.";
    case SP_NEBULISK:
      return "After 1.5 days, well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): from Prismite "
             "with fewer than 5 battles, or from Halomir weighing 70 g or more.";
    case SP_HEXMOTH:
      return "After 1.5 days, well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): from Chrysalix "
             "weighing over 30 g, or from Prismite after 5+ battles.";
    case SP_BOLIDAX:
      return "After 1.5 days, well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): from Comette "
             "weighing under 70 g, or from Ringlet after 5+ battles.";
    case SP_PULSYX:
      return "After 1.5 days, well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): from Ringlet "
             "with fewer than 5 battles, or from Comette weighing 70 g or more.";
    case SP_OCULORD: return "From any Glytch after 1.5 days: 12+ trainings, 3 or fewer mistakes, overfed under 8 times.";
    case SP_BITROT: return "From Glytch after 1.5 days, if it isn't raised well enough for Oculord.";
    case SP_BITROT_AURORA: return "After 1.5 days from Halomir, or an aurora Glytch, not raised well enough for an Adult.";
    case SP_BITROT_STARDUST: return "After 1.5 days from Prismite, or a stardust Glytch, not raised well enough for an Adult.";
    case SP_BITROT_MOTH: return "After 1.5 days from Chrysalix, or a moth Glytch, not raised well enough for an Adult.";
    case SP_BITROT_METEOR: return "After 1.5 days from Comette, or a meteor Glytch, not raised well enough for an Adult.";
    case SP_BITROT_GRAVITY: return "After 1.5 days from Ringlet, or a gravity Glytch, not raised well enough for an Adult.";
    case SP_SERAPHEX: return "From Nebulisk or Borealyx after 2 days: 15+ battles, 70% or more won.";
    case SP_VOIDMANTIS: return "After 2 days with 15+ battles: from Hexmoth with 60% or more won, or from Oculord with 70% or more.";
    case SP_ABYSSMAW: return "From Oculord or any Bitrot after 2 days: 15+ battles, 50% or more won.";
    case SP_NOVAREX: return "From Bolidax after 2 days: 15+ battles, 60% or more won, weighing under 80 g.";
    case SP_BINARYX:
      return "After 2 days with 15+ battles and 60% or more won: from Pulsyx, or from Bolidax weighing 80 g or more.";
    case SP_EMPYREAN:
      return "After 3 days with 20+ battles and 70% or more won: from Seraphex, or from Novarex weighing under 90 g.";
    case SP_SINGULON:
      return "After 3 days with 20+ battles and 70% or more won: from Binaryx, or from Novarex weighing 90 g or more.";
    case SP_NOCTARCH: return "From Voidmantis after 3 days: 20+ battles, 60% or more won.";
    case SP_ECLIPSAR:
      return "After 3 days with 20+ battles: from Novarex or Binaryx with 50-69% won, from Voidmantis with 50-59%, or "
             "from Abyssmaw with 60% or more.";
    default: return "";
  }
}

int evolveTarget(const Pet& p, int localHour) {
  const bool heavyBaby = p.weight >= HEAVY_BABY;
  const bool wellRaised = p.trainings >= 12 && p.mistakes <= 3 && p.overfeed < 8;
  const bool fought = p.battles >= CHILD_BATTLES;
  switch (p.species) {
    case SP_EGG:
      if (localHour < 0) return SP_MOTE;
      if (localHour >= 5 && localHour < 20) return SP_GRIT;
      return p.lightsOn ? SP_WICKIT : SP_MOTE;
    // Baby I -> Baby II: mistakes, then weight
    case SP_MOTE: return p.mistakes >= 2 ? SP_SMOGLET : heavyBaby ? SP_NEBBIT : SP_LUMIVEIL;
    case SP_GRIT: return p.mistakes >= 2 ? SP_SMOGLET : heavyBaby ? SP_GRAVLET : SP_KINDLET;
    case SP_WICKIT: return p.mistakes >= 2 ? SP_SMOGLET : SP_SPINNET;
    // Baby II -> Child: the line's own Child, or a Glytch in its colours
    case SP_LUMIVEIL: return p.mistakes <= 3 ? SP_HALOMIR : glytchFor(p.species);
    case SP_NEBBIT: return p.mistakes <= 3 ? SP_PRISMITE : glytchFor(p.species);
    case SP_SPINNET: return p.mistakes <= 3 ? SP_CHRYSALIX : glytchFor(p.species);
    case SP_KINDLET: return p.mistakes <= 3 ? SP_COMETTE : glytchFor(p.species);
    case SP_GRAVLET: return p.mistakes <= 3 ? SP_RINGLET : glytchFor(p.species);
    case SP_SMOGLET: return SP_GLYTCH;
    // Child -> Adult: well raised goes to its own Adult or across to a neighbour's
    case SP_HALOMIR:
      if (!wellRaised) return bitrotFor(p.species);
      return p.weight >= HEAVY_CHILD ? SP_NEBULISK : SP_BOREALYX;
    case SP_PRISMITE:
      if (!wellRaised) return bitrotFor(p.species);
      return fought ? SP_HEXMOTH : SP_NEBULISK;
    case SP_CHRYSALIX:
      if (!wellRaised) return bitrotFor(p.species);
      return p.weight <= LEAN_CHILD ? SP_BOREALYX : SP_HEXMOTH;
    case SP_COMETTE:
      if (!wellRaised) return bitrotFor(p.species);
      return p.weight >= HEAVY_CHILD ? SP_PULSYX : SP_BOLIDAX;
    case SP_RINGLET:
      if (!wellRaised) return bitrotFor(p.species);
      return fought ? SP_BOLIDAX : SP_PULSYX;
    case SP_GLYTCH:
    case SP_GLYTCH_AURORA: case SP_GLYTCH_STARDUST: case SP_GLYTCH_MOTH: case SP_GLYTCH_METEOR: case SP_GLYTCH_GRAVITY:
      return wellRaised ? SP_OCULORD : bitrotFor(p.species);
    // From here on, evolving takes a battle record in the current form.
    case SP_NEBULISK:
    case SP_BOREALYX: return (p.battles >= 15 && winPct(p) >= 70) ? SP_SERAPHEX : -1;
    case SP_HEXMOTH: return (p.battles >= 15 && winPct(p) >= 60) ? SP_VOIDMANTIS : -1;
    case SP_OCULORD:
      if (p.battles < 15) return -1;
      if (winPct(p) >= 70) return SP_VOIDMANTIS;   // the way back from neglect
      return winPct(p) >= 50 ? SP_ABYSSMAW : -1;
    case SP_BITROT:
    case SP_BITROT_AURORA: case SP_BITROT_STARDUST: case SP_BITROT_MOTH: case SP_BITROT_METEOR: case SP_BITROT_GRAVITY:
      return (p.battles >= 15 && winPct(p) >= 50) ? SP_ABYSSMAW : -1;
    case SP_BOLIDAX:
      if (p.battles < 15 || winPct(p) < 60) return -1;
      return p.weight >= HEAVY_ADULT ? SP_BINARYX : SP_NOVAREX;
    case SP_PULSYX: return (p.battles >= 15 && winPct(p) >= 60) ? SP_BINARYX : -1;
    case SP_SERAPHEX: return (p.battles >= 20 && winPct(p) >= 70) ? SP_EMPYREAN : -1;
    case SP_NOVAREX:
      if (p.battles < 20 || winPct(p) < 50) return -1;
      if (winPct(p) < 70) return SP_ECLIPSAR;
      return p.weight >= HEAVY_PERFECT ? SP_SINGULON : SP_EMPYREAN;
    case SP_BINARYX:
      if (p.battles < 20 || winPct(p) < 50) return -1;
      return winPct(p) >= 70 ? SP_SINGULON : SP_ECLIPSAR;
    case SP_VOIDMANTIS:
      if (p.battles < 20 || winPct(p) < 50) return -1;
      return winPct(p) >= 60 ? SP_NOCTARCH : SP_ECLIPSAR;
    case SP_ABYSSMAW: return (p.battles >= 20 && winPct(p) >= 60) ? SP_ECLIPSAR : -1;
    default: return -1;
  }
}
