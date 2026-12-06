// The creature roster and how each form behaves (platform independent).
#pragma once
#include <stdint.h>

enum Stage : uint8_t { ST_EGG, ST_BABY1, ST_BABY2, ST_CHILD, ST_ADULT, ST_PERFECT, ST_ULTIMATE };

enum SpeciesId : uint8_t {
  SP_EGG, SP_MOTE, SP_NEBBIT, SP_PRISMITE, SP_GLYTCH, SP_NEBULISK, SP_HEXMOTH, SP_OCULORD, SP_MIREBLOAT,
  SP_SERAPHEX, SP_VOIDMANTIS, SP_ABYSSMAW, SP_EMPYREAN, SP_ECLIPSAR, SP_COUNT
};

struct Species {
  const char* sheet;      // sprite sheet name (sprites/<sheet>.png, or an upload)
  const char* name;       // shown on screen
  Stage stage;
  uint8_t power;          // base battle power
  uint16_t hungerMin;     // minutes per hunger heart lost (awake)
  uint16_t strengthMin;   // minutes per strength heart lost (awake)
  uint16_t poopMin;       // minutes between poops (awake)
  uint8_t bedHour, wakeHour;  // local time; bed == wake means it never sleeps
  uint16_t evolveMin;     // minutes in this form before it can evolve (0 = final form)
  uint8_t lifeDays;       // dies of old age at this total age (0 = no old age at this stage)
  uint8_t minWeight;
  bool floats;            // hovers (shadow drawn on the ground)
  uint16_t shotColor;     // RGB565 tint for its projectile
};

extern const Species SPECIES[SP_COUNT];
const char* stageName(Stage s);

struct Pet;
// What the pet becomes now (or -1 to stay), given its record in the current form.
int evolveTarget(const Pet& p);
// How a form is reached, in words, for the spoiler view in the app and on the web page.
const char* evolveHow(int species);
