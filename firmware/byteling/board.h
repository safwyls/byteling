// Board-level parts that only some boards have: the ESP32-S3-Touch-AMOLED-1.8's IO expander
// (panel and touch resets, panel power, the card's D3) and its AXP2101 power manager.
#pragma once
#include <stdint.h>
#include "config.h"
#include "gfx.h"

#if BOARD_AMOLED18
// The game frame on the 448x368 (sideways) panel, scaled 7/5 (320 -> 448). This board builds with
// GFX_H 263 (board_variant.h), which fills it top to bottom; a 172-row frame would sit centred
// between black bands.
static_assert(gfx::W * 7 / 5 == 448, "the frame fills the panel's long side");
constexpr int AMO_SCREEN_W = AMO_NATIVE_H;               // 448
constexpr int AMO_SCREEN_H = AMO_NATIVE_W;               // 368
constexpr int AMO_IMG_H_RAW = (gfx::H * 7 + 4) / 5;
constexpr int AMO_IMG_H = AMO_IMG_H_RAW > AMO_SCREEN_H ? AMO_SCREEN_H : AMO_IMG_H_RAW;  // 368
constexpr int AMO_BAND = (AMO_SCREEN_H - AMO_IMG_H) / 2; // black rows above and below (0)

void boardBegin();      // I2C, expander (resets, panel power), touch version, PMU set-up. First in setup().
bool boardIsV2();       // CO5300 panel + CST816 touch (else SH8601 + FT3168)
uint8_t boardTouchAddr();
float pmuBatteryV();    // 0 when no battery is connected
bool pmuCharging();     // the charger is putting current in
bool pmuUsb();          // USB power present
// PWR button events since the last call: bit 0 a short press, bit 1 a long press (~1.5 s).
enum : uint8_t { PMU_KEY_SHORT = 1, PMU_KEY_LONG = 2 };
uint8_t pmuKeys();
void boardSleep();      // before deep sleep: touch controller and panel power off
// Speaker (audio.cpp): codec, I2S and the mixer; silent if the sounds image isn't flashed.
void audioBegin();
void audioOff();        // amplifier off at once (before deep sleep)
#endif
