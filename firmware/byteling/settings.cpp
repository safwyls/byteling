#include <stddef.h>
#include <string.h>
#include "host.h"

static_assert(offsetof(Settings, bootScreen) == SETTINGS_V1_SIZE, "older saves must still line up");
static_assert(offsetof(Settings, battCal) == 266, "battCal took the spare bytes");
static_assert(offsetof(Settings, music) == 268 && sizeof(Settings) == 272, "music: the first field past 268");
static_assert(offsetof(Settings, stepsOff) == 269, "stepsOff: in music's word (still zero in older saves)");

Settings gSettings;

void settingsDefaults(Settings& s) {
  memset(&s, 0, sizeof s);
  s.magic = SETTINGS_MAGIC;
  s.speed = 1;
  s.sleepMin = 10;
  s.bright = 200;
  s.flip = 0;
  s.mortal = 1;
  s.weatherFx = 1;
  s.sound = 1;
  s.tempF = 0;
  s.difficulty = 0;  // DIFF_NORMAL
  s.tzManual = -8 * 3600;  // until the weather service reports the real offset
  s.bootScreen = 0;
  s.tiltOff = 0;
  s.battCal = 0;
  s.music = 0;
  s.stepsOff = 0;
}

bool settingsFromBytes(Settings& out, const void* data, size_t n) {
  if (n < SETTINGS_V1_SIZE || n > sizeof(Settings)) return false;
  Settings s;
  settingsDefaults(s);
  memcpy(&s, data, n);
  if (s.magic != SETTINGS_MAGIC) return false;
  out = s;
  return true;
}
