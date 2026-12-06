#include "battery.h"
#include <math.h>

namespace {
// Volts -> charge, a commonly used resting curve for LiCoO2/NMC cells (approximate).
constexpr float V[] = {3.30f, 3.50f, 3.62f, 3.67f, 3.71f, 3.75f, 3.80f, 3.85f, 3.92f, 4.00f, 4.10f, 4.20f};
constexpr float P[] = {0.00f, 0.05f, 0.10f, 0.20f, 0.30f, 0.40f, 0.50f, 0.60f, 0.70f, 0.80f, 0.90f, 1.00f};
constexpr int N = sizeof V / sizeof V[0];
}  // namespace

float battLevelFromVolts(float v) {
  if (!(v > V[0])) return 0.f;
  if (v >= V[N - 1]) return 1.f;
  int i = 1;
  while (v > V[i]) i++;
  return P[i - 1] + (P[i] - P[i - 1]) * (v - V[i - 1]) / (V[i] - V[i - 1]);
}

void BattGauge::update(float v, float dt) {
  // Below 2.5 V nothing is connected (or the reading failed); above 4.6 V isn't a cell.
  if (!(v > 2.5f && v < 4.6f)) { *this = BattGauge(); return; }
  if (volts == 0) { volts = v; level = battLevelFromVolts(v); return; }

  // Steps need two readings in a row (4 s), so a single dip or bump from WiFi transmitting or
  // the backlight changing doesn't count.
  constexpr float STEP_ON = 0.08f, STEP_OFF = 0.025f;
  float d = v - volts;
  up = (!charging && d >= STEP_ON) ? up + 1 : 0;
  down = (charging && -d >= STEP_OFF) ? down + 1 : 0;
  if (up >= 2) {                      // the charger started
    charging = true;
    full = false;
    offset = d;
    volts = v;
    up = 0;
  } else if (down >= 2) {             // it stopped: finished, or unplugged
    bool finished = v >= 4.10f && -d < 0.6f * offset;
    charging = false;
    offset = 0;
    volts = v;
    down = 0;
    if (finished) { full = true; level = 1.f; return; }
  } else if (up == 0 && down == 0) {  // nothing pending: smooth as usual
    volts += d * fminf(1.f, dt / 20.f);
  }

  float l = battLevelFromVolts(charging ? volts - offset : volts);
  if (full) {
    if (volts >= 4.08f) { level = 1.f; return; }
    full = false;
  }
  if (charging) {                     // only climbs while charging
    if (level < 0 || l > level) level = l;
    return;
  }
  if (level < 0 || fabsf(l - level) >= 0.02f || l == 0.f || l == 1.f) level = l;
}
