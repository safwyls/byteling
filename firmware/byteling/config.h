// Byteling configuration. One source tree builds for two boards, picked by the chip:
//   ESP32-S3: Waveshare ESP32-S3-LCD-1.47B (ESP32-S3R8, 8 MB PSRAM). Pins as in SkullDice.
//   ESP32-C6: Waveshare ESP32-C6-Touch-LCD-1.47 (ESP32-C6FH8, 8 MB flash, no PSRAM, touch).
#pragma once
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>   // CONFIG_IDF_TARGET_*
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
#define SCREEN_OFF_S    45         // idle seconds before the backlight goes off (radios stay on)
#define LOW_BATT_V      3.40f      // below this (not charging) it sleeps: the 3.3 V regulator runs out of headroom
#define WAKE_CHECK_MIN  10         // in deep sleep, wake this often to update the pet and blink if it calls
