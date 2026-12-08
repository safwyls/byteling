// The creature roster and how each form behaves (platform independent).
#pragma once
#include <stdint.h>

enum Stage : uint8_t { ST_EGG, ST_BABY1, ST_BABY2, ST_CHILD, ST_ADULT, ST_PERFECT, ST_ULTIMATE };

// Saved pets store these numbers: only ever add to the end. (Slot 8 was Mirebloat; Bitrot took it.)
enum SpeciesId : uint8_t {
  SP_EGG, SP_MOTE, SP_NEBBIT, SP_PRISMITE, SP_GLYTCH, SP_NEBULISK, SP_HEXMOTH, SP_OCULORD, SP_BITROT,
  SP_SERAPHEX, SP_VOIDMANTIS, SP_ABYSSMAW, SP_EMPYREAN, SP_ECLIPSAR,
  // the expanded tree (Dec 2026)
  SP_GRIT, SP_WICKIT, SP_LUMIVEIL, SP_SPINNET, SP_SMOGLET, SP_KINDLET, SP_GRAVLET, SP_HALOMIR, SP_CHRYSALIX,
  SP_COMETTE, SP_RINGLET, SP_BOREALYX, SP_BOLIDAX, SP_PULSYX, SP_NOVAREX, SP_BINARYX, SP_SINGULON, SP_NOCTARCH,
  // Glytch and Bitrot in the colours of the line they fell from (same art, another palette)
  SP_GLYTCH_AURORA, SP_GLYTCH_STARDUST, SP_GLYTCH_MOTH, SP_GLYTCH_METEOR, SP_GLYTCH_GRAVITY,
  SP_BITROT_AURORA, SP_BITROT_STARDUST, SP_BITROT_MOTH, SP_BITROT_METEOR, SP_BITROT_GRAVITY,
  SP_COUNT
};

// The five lines a tinted Glytch or Bitrot can come from, in the tint slots' order.
enum PetLine : uint8_t { LINE_AURORA, LINE_STARDUST, LINE_MOTH, LINE_METEOR, LINE_GRAVITY, LINE_COUNT, LINE_NONE = 0xFF };

struct Species {
  const char* sheet;      // sprite sheet name (sprites/<sheet>.png, or an upload)
  const char* name;       // shown on screen
  Stage stage;
  uint8_t power;          // base battle power
  uint16_t hungerMin;     // minutes per hunger heart lost (awake)
  uint16_t strengthMin;   // minutes per strength heart lost (awake)
  uint16_t poopMin;       // minutes between poops (awake)
  uint8_t bedHour, wakeHour;  // local time; bed == wake means it never sleeps (restless: the middle of its range)
  uint16_t evolveMin;     // minutes in this form before it can evolve (0 = final form)
  uint8_t lifeDays;       // dies of old age at this total age (0 = no old age at this stage)
  uint8_t minWeight;
  bool floats;            // hovers (shadow drawn on the ground)
  uint16_t shotColor;     // RGB565 tint for its projectile
  bool restless = false;  // the glitch line: bedtime and wake-up wander, naps by day, up for a while some nights
};

extern const Species SPECIES[SP_COUNT];
const char* stageName(Stage s);

// A tinted Glytch or Bitrot: the form it's a colour of (SP_GLYTCH or SP_BITROT), else itself.
int speciesBase(int species);
// The line a tint is coloured for ("aurora" ...), or nullptr for every other form.
const char* speciesTintName(int species);

// Weights (grams, as the status screen shows) that steer the forks. A Baby I can only eat in its
// hour, so its weight is how generously it was fed; later, training (-2) and battles (-4) bring
// it down again. Tuned against simulated care (see firmware/tools/sim.cpp, "weight forks").
constexpr int HEAVY_BABY = 50;     // Mote -> Nebbit, Grit -> Gravlet (otherwise Lumiveil, Kindlet)
constexpr int HEAVY_CHILD = 70;    // Halomir -> Nebulisk, Comette -> Pulsyx
constexpr int LEAN_CHILD = 30;     // Prismite -> Borealyx (and retired Chrysalix)
constexpr int HEAVY_ADULT = 80;    // Bolidax -> Binaryx
constexpr int HEAVY_PERFECT = 90;  // Novarex -> Singulon
constexpr int CHILD_BATTLES = 5;   // Ringlet -> Bolidax

struct Pet;
// What the pet becomes now (or -1 to stay), given its record in the current form. An egg hatches
// by the lights: on, Grit; off, Mote.
int evolveTarget(const Pet& p);
// Forms no new pet can reach: the moth line and the insect forms (Wickit, Spinnet, Chrysalix,
// Hexmoth, Voidmantis, Noctarch, and the moth Glytch and Bitrot), kept for a later roster. Their art
// and slots stay, and a pet already in one keeps evolving by the old rules.
bool speciesRetired(int sp);
// How a form is reached, in words, for the spoiler view in the app and on the web page.
const char* evolveHow(int species);
