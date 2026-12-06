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

void boardWakePins();   // release the pads boardSleepPins held (first thing in setup())
void boardBegin();      // I2C, expander (panel and touch kept off), PMU set-up. Early in setup().
void boardDisplayOn();  // panel supply and resets up, touch version probed (before lcdBegin/touchBegin)
bool boardIsV2();       // CO5300 panel + CST816 touch (else SH8601 + FT3168); after boardDisplayOn
void boardAudioRail(bool on);   // ALDO1: the codec's analog supply (audio.cpp switches it with the sound)
uint8_t boardTouchAddr();
float pmuBatteryV();    // 0 when no battery is connected
bool pmuCharging();     // the charger is putting current in
bool pmuUsb();          // USB power present
// PWR button events since the last call: bit 0 a short press, bit 1 a long press (~1.5 s).
enum : uint8_t { PMU_KEY_SHORT = 1, PMU_KEY_LONG = 2 };
uint8_t pmuKeys();
void boardSleep();      // before deep sleep: touch controller and panel power off
void boardSleepPins();  // the very last thing before esp_deep_sleep_start: pads held / isolated
// Speaker (audio.cpp): codec, I2S and the mixer; silent if the sounds image isn't flashed.
void audioBegin();
void audioOff();        // before deep sleep: amplifier off, codec powered down, ALDO1 off
#endif
