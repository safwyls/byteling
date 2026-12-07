// 4-grey sprite sheets for the e-ink build. Frames are stacked: frame f, pixel (x, y) is index
// (f * h + y) * w + x. g: 2 bits per pixel (0 black .. 3 white), high bits first.
// k: 1 bit per pixel transparency mask (1 = opaque), or nullptr when fully opaque.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct GSheet {
  const char* name;
  uint16_t w, h;
  uint8_t n;
  const uint8_t* g;
  const uint8_t* k;
};

enum CreatureFrame { F_IDLE_A, F_IDLE_B, F_HAPPY, F_NO, F_EAT_A, F_EAT_B, F_SLEEP, F_ATTACK, F_COUNT };
enum IconFrame { I_STATUS, I_FEED, I_TRAIN, I_BATTLE, I_LINK, I_CLEAN, I_LIGHTS, I_MEDIC, I_SETTINGS, I_CALL,
                 I_SUN, I_MOON, I_CLOUD, I_RAIN, I_SNOW, I_STORM, I_FOG, I_COUNT };
enum ItemFrame { T_MEAT, T_MEAT1, T_MEAT2, T_PROTEIN, T_PROTEIN1, T_PROTEIN2, T_POOP_A, T_POOP_B, T_PILL, T_HEART,
                 T_HEART_EMPTY, T_SHOT_A, T_SHOT_B, T_ZZZ, T_SICK, T_BANDAGE, T_GRAVE, T_GIFT, T_ENERGY,
                 T_JAR, T_JAR1, T_JAR2,   // the energy treat: full, half, empty (sheets from before it have 19 frames)
                 T_COUNT };

extern const GSheet BUILTIN_GSHEETS[];
extern const int BUILTIN_GSHEET_COUNT;

// The sheet to draw for `name`: a valid uploaded one if there is one, else the built-in.
const GSheet& gsheet(const char* name);
const GSheet* gsheetBuiltin(const char* name);
// Pixel lookup: returns the grey level, or -1 where transparent.
int gpx(const GSheet& s, int frame, int x, int y);
int gframe(const GSheet& s, int pose);   // a pose the sheet may not have -> the closest it has

// ---- uploads (".gspr": "GSPR", version 1, w, h, n, then g bytes, then k bytes) ----
size_t gsprSize(int w, int h, int n);
// Checks an upload for `name`. Returns nullptr if usable, else why not.
const char* gsprWhyNot(const char* name, const uint8_t* data, size_t len);
// The host stores uploads; this is how the sprite code finds them (data stays valid until
// gsheetForget(name)).
bool hostGsprLoad(const char* name, const uint8_t** data, size_t* len);
void gsheetForget(const char* name);
