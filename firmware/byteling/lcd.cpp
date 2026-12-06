// ST7789-style driver for the 172x320 panels of both boards (the C6 board's JD9853 takes the same
// commands after its own init). ST7789 driver for the 1.47B's 172x320 panel, used in landscape. The init sequence is
// Waveshare's (as in SkullDice); RAMCTRL makes the panel read little-endian RGB565 so the
// framebuffer goes out as-is.
//
// Landscape: MADCTL sets MV (swap rows/columns), so CASET spans the long 320-px side and
// RASET the 172-px side, which starts at panel RAM row 34 of 240. 240 - 172 - 34 = 34, so
// the same window works for both orientations; flipping only changes MX/MY.
#include "config.h"
#if !BOARD_AMOLED18   // that board: lcd_amoled.cpp
#include <Arduino.h>
#include <esp_arduino_version.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "config.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "gfx.h"
#include "lcd.h"

namespace {

struct InitCmd {
  uint8_t cmd, len;
  uint8_t data[32];
  uint16_t delayMs;
};

constexpr uint8_t MADCTL_NORMAL = 0x60;   // MV | MX
constexpr uint8_t MADCTL_FLIPPED = 0xA0;  // MV | MY  (= normal rotated 180 degrees)

#if LCD_JD9853
// JD9853 (ESP32-C6-Touch-LCD-1.47): Waveshare's sequence, as used by Arduino_GFX projects on this
// board. The panel takes ST7789 commands for everything after it (MADCTL, CASET, RASET, RAMWR).
const InitCmd kInit[] = {
    {0x11, 0, {0}, 120},
    {0xDF, 2, {0x98, 0x53}, 0},
    {0xB2, 1, {0x23}, 0},
    {0xB7, 4, {0x00, 0x47, 0x00, 0x6F}, 0},
    {0xBB, 6, {0x1C, 0x1A, 0x55, 0x73, 0x63, 0xF0}, 0},
    {0xC0, 2, {0x44, 0xA4}, 0},
    {0xC1, 1, {0x16}, 0},
    {0xC3, 8, {0x7D, 0x07, 0x14, 0x06, 0xCF, 0x71, 0x72, 0x77}, 0},
    {0xC4, 12, {0x00, 0x00, 0xA0, 0x79, 0x0B, 0x0A, 0x16, 0x79, 0x0B, 0x0A, 0x16, 0x82}, 0},
    {0xC8, 32, {0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00,
                0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00}, 0},
    {0xD0, 5, {0x04, 0x06, 0x6B, 0x0F, 0x00}, 0},
    {0xD7, 2, {0x00, 0x30}, 0},
    {0xE6, 1, {0x14}, 0},
    {0xDE, 1, {0x01}, 0},
    {0xB7, 5, {0x03, 0x13, 0xEF, 0x35, 0x35}, 0},
    {0xC1, 3, {0x14, 0x15, 0xC0}, 0},
    {0xC2, 2, {0x06, 0x3A}, 0},
    {0xC4, 2, {0x72, 0x12}, 0},
    {0xBE, 1, {0x00}, 0},
    {0xDE, 1, {0x02}, 0},
    {0xE5, 3, {0x00, 0x02, 0x00}, 0},
    {0xE5, 3, {0x01, 0x02, 0x00}, 0},
    {0xDE, 1, {0x00}, 0},
    {0x35, 1, {0x00}, 0},                                    // tearing-effect line on
    {0x3A, 1, {0x05}, 0},                                    // 16 bpp
    {0xDE, 1, {0x02}, 0},
    {0xE5, 3, {0x00, 0x02, 0x00}, 0},
    {0xDE, 1, {0x00}, 0},
    {0x21, 0, {0}, 10},                                      // INVON (IPS panel)
};
#else
const InitCmd kInit[] = {
    {0x11, 0, {0}, 120},                                     // SLPOUT
    {0x3A, 1, {0x05}, 0},                                    // COLMOD: 16 bpp
    {0xB0, 2, {0x00, 0xE8}, 0},                              // RAMCTRL: little-endian pixels
    {0xB2, 5, {0x0C, 0x0C, 0x00, 0x33, 0x33}, 0},            // porch
    {0xB7, 1, {0x35}, 0},                                    // gate control
    {0xBB, 1, {0x35}, 0},                                    // VCOM
    {0xC0, 1, {0x2C}, 0},                                    // LCM control
    {0xC2, 1, {0x01}, 0},                                    // VDV/VRH enable
    {0xC3, 1, {0x13}, 0},                                    // VRH
    {0xC4, 1, {0x20}, 0},                                    // VDV
    {0xC6, 1, {0x0F}, 0},                                    // 60 Hz
    {0xD0, 2, {0xA4, 0xA1}, 0},                              // power control
    {0xD6, 1, {0xA1}, 0},
    {0xE0, 14, {0xF0, 0x00, 0x04, 0x04, 0x04, 0x05, 0x29, 0x33, 0x3E, 0x38, 0x12, 0x12, 0x28, 0x30}, 0},
    {0xE1, 14, {0xF0, 0x07, 0x0A, 0x0D, 0x0B, 0x07, 0x28, 0x33, 0x3E, 0x36, 0x14, 0x14, 0x29, 0x32}, 0},
    {0x21, 0, {0}, 0},                                       // INVON (IPS panel)
    {0x13, 0, {0}, 0},                                       // NORON
};
#endif

#if BOARD_C6
constexpr int STRIP_ROWS = 8;    // internal RAM is scarce: 2 x 5 KB bounce buffers
#else
constexpr int STRIP_ROWS = 16;
#endif
constexpr int STRIP_PX = gfx::W * STRIP_ROWS;
constexpr int NSTRIP = (gfx::H + STRIP_ROWS - 1) / STRIP_ROWS;
spi_device_handle_t sDev = nullptr;
uint16_t* sBounce[2] = {nullptr, nullptr};
spi_transaction_t sTrans[2];
bool sBusy[2] = {false, false};
#ifndef LCD_PARTIAL
#define LCD_PARTIAL 0
#endif
#ifndef LCD_PANEL_SLEEP
#define LCD_PANEL_SLEEP 0
#endif
#if LCD_PARTIAL
// What each strip of rows last sent: a frame only sends the strips that changed, as one window.
uint32_t sStripHash[NSTRIP];
bool sForceFull = true;
#endif
#if LCD_PANEL_SLEEP
bool sAsleep = false;              // backlight 0: the panel's in SLPIN too
const uint16_t* sLastFb = nullptr;
#endif

void IRAM_ATTR preCb(spi_transaction_t* t) { gpio_set_level((gpio_num_t)PIN_LCD_DC, (int)(intptr_t)t->user); }

void xfer(const void* data, size_t n, int dc) {
  spi_transaction_t t;
  memset(&t, 0, sizeof t);
  t.length = n * 8;
  t.tx_buffer = data;
  t.user = (void*)(intptr_t)dc;
  spi_device_polling_transmit(sDev, &t);
}

void cmd(uint8_t c, const uint8_t* d = nullptr, size_t n = 0) {
  xfer(&c, 1, 0);
  if (n) xfer(d, n, 1);
}

void waitAll() {
  spi_transaction_t* r;
  for (int i = 0; i < 2; i++)
    if (sBusy[i]) {
      spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
      sBusy[i] = false;
    }
}

// Rows [r0, r1] of the frame as the window (all 320 columns).
void rowWindow(int r0, int r1) {
  uint16_t a = LCD_PANEL_OFS + r0, b = LCD_PANEL_OFS + r1;
  uint8_t ra[4] = {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b};
  cmd(0x2B, ra, 4);
}

}  // namespace

void lcdBacklight(uint8_t level) {
#if LCD_PANEL_SLEEP
  // (lcdBegin sets 0 before the bus is up: no sleep then.)
  if (level == 0 && !sAsleep && sDev) {   // the backlight off, then the panel to sleep (it stops driving)
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(PIN_LCD_BL, 0);
#else
    ledcWrite(0, 0);
#endif
    waitAll();
    cmd(0x28);   // DISPOFF
    cmd(0x10);   // SLPIN
    sAsleep = true;
    return;
  }
  if (level == 0 && sAsleep) return;
  if (level && sAsleep) {   // awake, the newest frame in, then the picture and the light
    cmd(0x11);   // SLPOUT
    delay(120);
    sAsleep = false;
#if LCD_PARTIAL
    sForceFull = true;
#endif
    if (sLastFb) { lcdPush(sLastFb); waitAll(); }
    cmd(0x29);   // DISPON
  }
#endif
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_LCD_BL, level);
#else
  ledcWrite(0, level);
#endif
}

void lcdSetFlip(bool flip) {
  waitAll();
  uint8_t m = flip ? MADCTL_FLIPPED : MADCTL_NORMAL;
  cmd(0x36, &m, 1);
#if LCD_PARTIAL
  sForceFull = true;
#endif
}

void lcdBegin(bool flip) {
#ifdef PIN_SD_CS
  pinMode(PIN_SD_CS, OUTPUT);   // the TF card shares the bus: keep it deselected
  digitalWrite(PIN_SD_CS, HIGH);
#endif
  pinMode(PIN_LCD_RST, OUTPUT);
  pinMode(PIN_LCD_DC, OUTPUT);
  digitalWrite(PIN_LCD_DC, HIGH);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_LCD_BL, 4000, 8);
#else
  ledcSetup(0, 4000, 8);
  ledcAttachPin(PIN_LCD_BL, 0);
#endif
  lcdBacklight(0);
  digitalWrite(PIN_LCD_RST, LOW);
  delay(20);
  digitalWrite(PIN_LCD_RST, HIGH);
  delay(120);

  for (int i = 0; i < 2; i++) sBounce[i] = (uint16_t*)heap_caps_malloc(STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

  spi_bus_config_t bus;
  memset(&bus, 0, sizeof bus);
  bus.mosi_io_num = PIN_LCD_MOSI;
#ifdef PIN_SD_MISO
  bus.miso_io_num = PIN_SD_MISO;   // the SD card shares this bus (card.cpp)
#else
  bus.miso_io_num = -1;
#endif
  bus.sclk_io_num = PIN_LCD_SCLK;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = STRIP_PX * 2;
  spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);

  spi_device_interface_config_t dev;
  memset(&dev, 0, sizeof dev);
  dev.clock_speed_hz = LCD_SPI_HZ;
  dev.mode = 0;
  dev.spics_io_num = PIN_LCD_CS;
  dev.queue_size = 4;
  dev.pre_cb = preCb;
  spi_bus_add_device(SPI2_HOST, &dev, &sDev);

  for (const auto& c : kInit) {
    cmd(c.cmd, c.data, c.len);
    if (c.delayMs) delay(c.delayMs);
  }
  lcdSetFlip(flip);
  // The whole frame, every time: columns 0..319, rows 34..205.
  const uint16_t r0 = LCD_PANEL_OFS, r1 = LCD_PANEL_OFS + gfx::H - 1;
  uint8_t ca[4] = {0, 0, (uint8_t)((gfx::W - 1) >> 8), (uint8_t)(gfx::W - 1)};
  uint8_t ra[4] = {(uint8_t)(r0 >> 8), (uint8_t)r0, (uint8_t)(r1 >> 8), (uint8_t)r1};
  cmd(0x2A, ca, 4);
  cmd(0x2B, ra, 4);
  // Clear the panel before the backlight comes on.
  memset(sBounce[0], 0, STRIP_PX * 2);
  cmd(0x2C);
  for (int i = 0; i < NSTRIP; i++) xfer(sBounce[0], STRIP_PX * 2, 1);
  cmd(0x29);  // DISPON
  delay(20);
}

void lcdPush(const uint16_t* fb) {
  if (!sBounce[0] || !sBounce[1]) return;
  int s0 = 0, s1 = NSTRIP - 1;
#if LCD_PANEL_SLEEP
  sLastFb = fb;
  if (sAsleep) return;   // lcdBacklight sends the newest frame as it wakes
#endif
#if LCD_PARTIAL
  // Only the strips that changed since the last frame, from the first to the last of them.
  s0 = NSTRIP;
  s1 = -1;
  for (int i = 0; i < NSTRIP; i++) {
    int rows = gfx::H - i * STRIP_ROWS < STRIP_ROWS ? gfx::H - i * STRIP_ROWS : STRIP_ROWS;
    const uint32_t* w = (const uint32_t*)(fb + (size_t)i * STRIP_PX);
    uint32_t h = 2166136261u;
    for (int k = 0; k < rows * gfx::W / 2; k++) h = (h ^ w[k]) * 16777619u;
    if (sForceFull || h != sStripHash[i]) {
      sStripHash[i] = h;
      if (i < s0) s0 = i;
      s1 = i;
    }
  }
  sForceFull = false;
  if (s1 < 0) return;   // nothing changed
  waitAll();
  int lastRow = (s1 + 1) * STRIP_ROWS - 1;
  rowWindow(s0 * STRIP_ROWS, lastRow < gfx::H ? lastRow : gfx::H - 1);
#else
  waitAll();
#endif
  cmd(0x2C);  // RAMWR restarts at the window origin
  spi_transaction_t* r;
  for (int i = s0; i <= s1; i++) {
    int b = i & 1;
    if (sBusy[b]) {  // the buffer we're about to refill must be out first (results come in order)
      spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
      sBusy[r == &sTrans[0] ? 0 : 1] = false;
      if (sBusy[b]) {
        spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
        sBusy[r == &sTrans[0] ? 0 : 1] = false;
      }
    }
    int rows = gfx::H - i * STRIP_ROWS < STRIP_ROWS ? gfx::H - i * STRIP_ROWS : STRIP_ROWS;
    size_t n = (size_t)rows * gfx::W * 2;
#if LCD_JD9853
    // No little-endian mode on this controller: swap each pixel's bytes on the way out.
    const uint32_t* src = (const uint32_t*)(fb + (size_t)i * STRIP_PX);
    uint32_t* dst = (uint32_t*)sBounce[b];
    for (size_t k = 0; k < n / 4; k++) {
      uint32_t v = src[k];
      dst[k] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    }
#else
    memcpy(sBounce[b], fb + (size_t)i * STRIP_PX, n);
#endif
    memset(&sTrans[b], 0, sizeof sTrans[b]);
    sTrans[b].length = n * 8;
    sTrans[b].tx_buffer = sBounce[b];
    sTrans[b].user = (void*)1;
    if (spi_device_queue_trans(sDev, &sTrans[b], portMAX_DELAY) == ESP_OK) sBusy[b] = true;
  }
}

void lcdSleep() {
  lcdBacklight(0);
  waitAll();
#if LCD_PANEL_SLEEP
  if (sAsleep) return;   // lcdBacklight(0) has put it to sleep
#endif
  cmd(0x28);  // DISPOFF
  cmd(0x10);  // SLPIN
  delay(10);
}
#endif  // !BOARD_AMOLED18
