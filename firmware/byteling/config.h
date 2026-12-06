// Byteling configuration. One source tree builds for three boards:
//   ESP32-S3: Waveshare ESP32-S3-LCD-1.47B (ESP32-S3R8, 8 MB PSRAM). Pins as in SkullDice.
//   ESP32-C6: Waveshare ESP32-C6-Touch-LCD-1.47 (ESP32-C6FH8, 8 MB flash, no PSRAM, touch).
//   ESP32-S3 + BOARD_AMOLED18: Waveshare ESP32-S3-Touch-AMOLED-1.8 (also sold under other brands,
//     e.g. Meshnology). The S3 boards share a chip, so this one is picked by board_variant.h,
//     which tools/build_amoled.sh writes into its staged copy of the sketch.
#pragma once
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>   // CONFIG_IDF_TARGET_*
#endif
#if __has_include("board_variant.h")
#include "board_variant.h"
#endif

#define FW_NAME     "Byteling"
// WiFi transmit power. Small ESP32-S3 boards with chip antennas (Waveshare's included) often
// can't be seen or can't connect at the default 19.5 dBm; 8.5 dBm is the usual fix and is
// plenty for a room or a house.
#define WIFI_TX_POWER WIFI_POWER_8_5dBm
#include "version.h"   // FW_VERSION

#if defined(CONFIG_IDF_TARGET_ESP32C6)
// ================================ ESP32-C6-Touch-LCD-1.47 ================================
// Pins from docs.waveshare.com/ESP32-C6-Touch-LCD-1.47. The panel is a JD9853 that takes the
// ST7789 command set; its init sequence is Waveshare's (lcd.cpp).
#define BOARD_C6       1
#define BOARD_ID       "esp32c6-touch"
#define PIN_LCD_SCLK   1           // shared with the TF card
#define PIN_LCD_MOSI   2           // shared with the TF card
#define PIN_LCD_CS     14
#define PIN_LCD_DC     15
#define PIN_LCD_RST    22
#define PIN_LCD_BL     23
#define PIN_SD_CS      4           // held high so the card ignores the display's traffic
#define PIN_SD_MISO    3           // the card's D0; SPI mode shares the display's CLK (1) and MOSI (2)
#define LCD_SPI_HZ     40000000    // the pins go through the GPIO matrix: 40 MHz is its limit
#define LCD_PANEL_OFS  34
#define LCD_JD9853     1           // vendor init; no RAMCTRL, so pixels are byte-swapped on the way out

// I2C bus shared by the IMU and the touch controller
#define PIN_IMU_SDA    18
#define PIN_IMU_SCL    19
#define PIN_IMU_INT1   5           // an LP pin: wake-on-motion can wake the chip from deep sleep
#define WAKE_MOTION_MG 180         // how hard a nudge wakes it from sleep (1 mg steps, up to 255)
#define IMU_ADDR       0x6B
#define IMU_ADDR_ALT   0x6A
// Same mapping as the S3 board until it's checked on hardware (the boot log prints gravity).
#define IMU_GX_SRC     0
#define IMU_GX_SIGN    (+1)
#define IMU_GY_SRC     1
#define IMU_GY_SIGN    (-1)
#define IMU_GZ_SRC     2
#define IMU_GZ_SIGN    (-1)
#define TILT_SIGN      (+1)

// Touch: AXS5106L at 0x63
#define PIN_TP_RST     20
#define PIN_TP_INT     21
#define TP_ADDR        0x63
#define TP_MIRROR_X    0           // set to 1 if taps land mirrored left-right
#define TP_MIRROR_Y    0           // ...or top-bottom
#define SWIPE_PX       28          // a touch that moves this far is a swipe, not a tap

// No status LED on this board. BOOT is GPIO9 (the schematic: Key2 with R10 10K pull-up; GPIO8
// only goes to header pin 20). It can't wake the chip from deep sleep: only GPIO0-7 can.
#define PIN_BOOT       9
// Optional mod: the power LED (LED2) rewired to GPIO7, header H1 pin 22. Off for now: the LED on
// this board is wired without a series resistor, so the pin is left floating (LED dark) instead.
// Put a resistor (470R-3.3K) in that wire, then switch PIN_STATUS_LED back on.
// #define PIN_STATUS_LED 7
#define PIN_LED_UNDRIVEN 7
#define PIN_BAT_ADC    0           // 200K/100K divider
#define BAT_DIVIDER    3.0f
#define BAT_ADC_SCALE  1.0f
// ---- Battery: what the firmware does to stretch the cell (as on the AMOLED-1.8; see there) -------
#define RADIO_ON_DEMAND 1          // Wi-Fi/ESP-NOW only while used, plus sync windows; on while charging
#define DIM_AFTER_S    12          // idle seconds before the backlight dims
#define DIM_PCT        30          // ...to this share of the brightness setting
#define IDLE_FRAME_MS  66          // frame time when nothing's being touched or played (15 fps)
#define CPU_IDLE_MHZ   80          // the CPU drops to this with the screen off (160 otherwise)
#define SCREEN_OFF_S   30          // (45 on the 1.47B) idle seconds before the screen goes off
#define LCD_PARTIAL    1           // a frame only sends the strips of rows that changed
#define LCD_PANEL_SLEEP 1          // the panel sleeps (not just the backlight) while the screen is off

#elif BOARD_AMOLED18
// ============================ ESP32-S3-Touch-AMOLED-1.8 ==================================
// Pins from Waveshare's examples (github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8). Two
// hardware versions, told apart at boot by which touch controller answers:
//   V1: SH8601 panel driver + FT3168 touch (0x38)
//   V2 (shipping from May 2026): CO5300 panel driver + CST816/CST820 touch (0x15); its panel RAM
//       starts 16 columns in.
// The 368x448 AMOLED runs sideways (448 x 368). The game frame here is 320x263 (GFX_H, set in
// board_variant.h with BOARD_AMOLED18), scaled 1.4x to fill it; the extra rows go to the scene.
#define BOARD_ID       "esp32s3-amoled18"
#define PIN_LCD_CS     12
#define PIN_LCD_SCLK   11
#define PIN_LCD_D0     4
#define PIN_LCD_D1     5
#define PIN_LCD_D2     6
#define PIN_LCD_D3     7
#define LCD_QSPI_HZ    40000000    // Waveshare's speed; the pins go through the GPIO matrix
#define AMO_NATIVE_W   368         // panel's own columns
#define AMO_NATIVE_H   448         // panel's own rows
#define AMO_V2_XGAP    16          // CO5300 panel: first visible column (Waveshare's esp-idf demo)

// One I2C bus for everything: IMU, touch, PMU (AXP2101 0x34), RTC, IO expander (TCA9554 0x20)
#define PIN_IMU_SDA    15
#define PIN_IMU_SCL    14
#define IMU_ADDR       0x6B
#define IMU_ADDR_ALT   0x6A
// Same mapping as the 1.47B until it's checked on hardware (the boot log prints gravity); if
// tilting right moves the cursor left, flip TILT_SIGN (or Settings > Flip, which flips both).
#define IMU_GX_SRC     0
#define IMU_GX_SIGN    (+1)
#define IMU_GY_SRC     1
#define IMU_GY_SIGN    (-1)
#define IMU_GZ_SRC     2
#define IMU_GZ_SIGN    (-1)
#define TILT_SIGN      (+1)

// Touch: FT3168 (V1) or CST816 (V2), same register layout for one finger. Reset is on the expander.
#define PIN_TP_INT     21
#define TP_ADDR        0x38        // V1; touch.cpp tries TP_ADDR_V2 if this one doesn't answer
#define TP_ADDR_V2     0x15
#define TP_MIRROR_X    0
#define TP_MIRROR_Y    0
#define SWIPE_PX       24          // in game pixels (a finger covers fewer of them on this screen)

// IO expander bits (Waveshare's board_variant.c)
#define EXP_ADDR       0x20
#define EXP_LCD_RST    0x01
#define EXP_LCD_PWR    0x02
#define EXP_TP_RST     0x04
#define EXP_SD_D3      0x80        // the card's D3/CS: held high so it stays in SD mode

// Power: AXP2101 does the charging and measures the battery (no ADC divider on this board).
#define HAS_PMU        1
#define PMU_ADDR       0x34
// Charge current, set at every boot. The AXP2101 takes 0-1000 mA in firmware; keep it at or under
// 1C of the cell (0.5C is kinder). 200 mA suits the cell that fits inside the stock case (3.85 x 24
// x 28 mm, ~250-300 mAh); raise it for a bigger one (e.g. 500 for a 1000 mAh cell).
#define PMU_CHARGE_MA  200
// Unused PMU outputs off at boot, and the codec's analog rail (ALDO1) only while sound plays. Set to 0
// if the panel or the speaker ever stays dead after flashing (then say so: it means a rail map
// that differs from the one pocket-tank found on this board).
#define AMO_TRIM_RAILS 1
// ---- Battery: what the firmware does to stretch a small cell (all on this board only) ------------
// The Wi-Fi radio is only on while something needs it: the LINK screen, a pending challenge or
// gift, the web page in use, the Wi-Fi screen, USB power, and short windows to sync the clock and
// weather (every 30 min while it has a network) or send the webhook. Without it the radio
// listens all the time for ESP-NOW (tens of mA). Set to 0 for the old always-on behaviour.
#define RADIO_ON_DEMAND 1
#define DIM_AFTER_S    12          // idle seconds before the screen dims (it goes off at SCREEN_OFF_S)
#define DIM_PCT        30          // ...to this share of the brightness setting
#define IDLE_FRAME_MS  66          // frame time when nothing's being touched or played (15 fps; 33 otherwise)
#define CPU_IDLE_MHZ   80          // the CPU drops to this between frames (dynamic frequency scaling)
#define SCREEN_OFF_S   30          // (45 on the other boards) idle seconds before the panel sleeps
// Speaker: ES8311 codec (I2C 0x18) over I2S, then an amplifier switched by PIN_SPK_EN (audio.cpp).
#define HAS_SPEAKER    1
#define ES8311_ADDR    0x18
#define PIN_I2S_MCK    16
#define PIN_I2S_BCK    9
#define PIN_I2S_WS     45
#define PIN_I2S_DO     8
#define PIN_SPK_EN     46          // amplifier enable, high = on (low whenever nothing plays)
// Added LED: GPIO17 (header) to GND. It blips while the pet calls (also from sleep, every 2 min)
// and flashes when the app asks. Drive is kept at its weakest; a series resistor is still wise.
#define PIN_STATUS_LED 17

#define PIN_BOOT       0           // BOOT button, active low; wakes it from deep sleep
// The PWR button goes to the AXP2101: a short press turns the screen on/off, a long press
// (~1.5 s) puts it to sleep. Held ~6 s the PMU cuts power outright (the pet is kept: see coldGap).
// ---- microSD (SD_MMC, 1-bit; D3 is on the expander) ---------------------------------------
#define PIN_SD_CLK     2
#define PIN_SD_CMD     1
#define PIN_SD_D0      3
#define SD_1BIT        1

#else
// ================================ ESP32-S3-LCD-1.47B =====================================
#define BOARD_ID       "esp32-lcd"
// ---- Display: ST7789 172x320, used sideways (320 x 172) ----------------------
#define PIN_LCD_SCLK   40
#define PIN_LCD_MOSI   45
#define PIN_LCD_CS     42
#define PIN_LCD_DC     41
#define PIN_LCD_RST    39
#define PIN_LCD_BL     46
#define LCD_SPI_HZ     80000000    // drop to 40000000 if you see corrupted pixels
#define LCD_PANEL_OFS  34          // the 172-px panel starts at RAM column 34 of 240

// ---- IMU: QMI8658 ---------------------------------------------------------------
#define PIN_IMU_SDA    48
#define PIN_IMU_SCL    47
#define IMU_ADDR       0x6B
#define IMU_ADDR_ALT   0x6A
// Portrait gravity mapping (same as SkullDice): gravity = (+ax, -ay, -az) in portrait
// screen coords. Kept so imu.cpp stays shared.
#define IMU_GX_SRC     0
#define IMU_GX_SIGN    (+1)
#define IMU_GY_SRC     1
#define IMU_GY_SIGN    (-1)
#define IMU_GZ_SRC     2
#define IMU_GZ_SIGN    (-1)
// Sideways, the screen's x axis is the portrait y axis. If tilting right moves the
// menu cursor left, flip this sign (or use Settings > Flip, which flips both).
#define TILT_SIGN      (+1)

// ---- Other board I/O ----------------------------------------------------------
#define HAS_RGB_LED    1
#define PIN_LED_RGB    38          // one WS2812B
#define LED_SWAP_RG    1
#define PIN_BOOT       0           // BOOT button, active low
#define PIN_BAT_ADC    1
#define BAT_DIVIDER    3.0f
#define BAT_ADC_SCALE  1.0072f
// ---- microSD (SD_MMC, 4-bit; Waveshare's examples) --------------------------------------
#define PIN_SD_CLK     14
#define PIN_SD_CMD     15
#define PIN_SD_D0      16
#define PIN_SD_D1      18
#define PIN_SD_D2      17
#define PIN_SD_D3      21

#endif

// ---- Input feel -------------------------------------------------------------------
#define TILT_ON_G       0.38f      // sideways tilt (g) that moves the cursor
#define TILT_OFF_G      0.22f      // ...and back below this to re-arm
#define TILT_REPEAT_MS  420        // hold the tilt to keep moving
#define SHAKE_G         1.15f      // jolt (g change between samples) that counts as a shake

// ---- Power --------------------------------------------------------------------
#ifndef SCREEN_OFF_S
#define SCREEN_OFF_S    45         // idle seconds before the backlight goes off (radios stay on)
#endif
#define LOW_BATT_V      3.40f      // below this (not charging) it sleeps: the 3.3 V regulator runs out of headroom
#define WAKE_CHECK_MIN  10         // in deep sleep, wake this often to update the pet and blink if it calls
