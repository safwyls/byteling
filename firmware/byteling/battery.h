// Li-ion state of charge from the cell voltage, for the on-screen vial and the app.
#pragma once
#include <stdint.h>

// 0..1 along a typical single-cell Li-ion discharge curve at light load. Approximate: the
// real curve shifts with the cell, its age, temperature and load (and reads high while charging).
float battLevelFromVolts(float v);

// Smooths the 2-second ADC readings so the shown level doesn't wander: a ~20 s low-pass on the
// voltage, then the level only moves in steps of 2% or more.
//
// Charging is worked out from the voltage, since the charger's status pin only drives its LED.
// Charge current through the cell's internal resistance (and leads, connector, protection
// circuit) lifts the reading by a step when the charger starts: 0.1-0.2 V on these boards. That
// step marks charging, and is taken off the reading while it lasts, so the level shows the
// cell's real progress instead of jumping 20%. A step back down ends it: near the top and
// smaller than the first step, it's the charger finishing (the current tapers to ~130 mA before
// it stops); otherwise it was unplugged. A board plugged in before it started can't be seen.
struct BattGauge {
  float volts = 0;       // filtered; 0 = no battery seen
  float level = -1;      // shown, 0..1; -1 = unknown (no battery or no reading)
  bool charging = false;
  bool full = false;     // the charger finished (shown as 100% until it settles below 4.08 V)
  float offset = 0;      // how much charging lifts the reading
  uint8_t up = 0, down = 0;  // readings in a row past the step thresholds
  void update(float v, float dt);
  int percent() const { return level < 0 ? -1 : (int)(level * 100.f + 0.5f); }
};
