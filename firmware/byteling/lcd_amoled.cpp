// ESP32-S3-Touch-AMOLED-1.8: 368x448 AMOLED over QSPI, SH8601 (V1) or CO5300 (V2), run sideways.
//
// The game draws a 320x263 frame on this board (gfx.h, GFX_H from board_variant.h). Here it's
// scaled by 7/5 with nearest-neighbour to fill the 448x368 sideways screen. (A 172-row frame would
// be centred, with bands above and below cleared once and never sent again.) Neither controller can swap rows and columns (no MADCTL MV), so the
// turn is done here too: each panel row is one column of the game frame.
//
// QSPI framing (as Arduino_GFX's Arduino_ESP32QSPI): a register write is opcode 0x02, a 24-bit
// address 0x00 <reg> 0x00, then its parameters, all on one line. Pixels are opcode 0x32 with
// address 0x002C00 (RAMWR), then RGB565 big-endian on four lines. CS is driven by hand so one
// frame can be several DMA transactions under one CS.
#include "config.h"

#if BOARD_AMOLED18
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "gfx.h"
#include "lcd.h"

namespace {

constexpr int NW = AMO_NATIVE_W, NH = AMO_NATIVE_H;  // panel columns, rows (portrait)
// Panel columns that the picture can cover, in either orientation: an even start and an even
// width (these controllers want both).
constexpr int WIN_C0 = AMO_BAND ? (AMO_BAND - 1) & ~1 : 0;   // 0 (62 with bands)
constexpr int WIN_C1 = AMO_BAND ? (NW - AMO_BAND) | 1 : NW - 1;  // 367 (305 with bands)
constexpr int WIN_W = WIN_C1 - WIN_C0 + 1;                   // 368 (244 with bands)
static_assert(WIN_W % 2 == 0 && WIN_C0 % 2 == 0, "window must be even");
constexpr int STRIP_ROWS = 16;
constexpr int STRIP_PX = WIN_W * STRIP_ROWS;

spi_device_handle_t sDev = nullptr;
uint16_t* sBuf[2] = {nullptr, nullptr};
spi_transaction_ext_t sT[2];
bool sBusy[2] = {false, false};
bool sCsLow = false;
int sGap = 0;               // first visible panel column (V2: 16)
int32_t sRowSrc[WIN_W];     // per window column: offset of the game row it shows, or -1 (band)
uint16_t sColSrc[NH];       // per panel row: the game column it shows
uint8_t sBright = 0;
// Power: the panel sleeps (DISPOFF + SLPIN) whenever the brightness is 0, instead of driving a black
// picture, and a frame only sends the panel columns whose game rows changed since the last one.
bool sAsleep = false;
bool sForceFull = true;     // the next push sends everything (start, flip, wake)
uint32_t sRowHash[gfx::H];  // per game row, what was last sent
const uint16_t* sLastFb = nullptr;

void csLow() { gpio_set_level((gpio_num_t)PIN_LCD_CS, 0); sCsLow = true; }
void csHigh() { gpio_set_level((gpio_num_t)PIN_LCD_CS, 1); sCsLow = false; }

void waitAll() {
  spi_transaction_t* r;
  for (int i = 0; i < 2; i++)
    if (sBusy[i]) {
      spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
      sBusy[i] = false;
    }
  if (sCsLow) csHigh();
}

void cmd(uint8_t c, const uint8_t* d = nullptr, size_t n = 0) {
  spi_transaction_t t;
  memset(&t, 0, sizeof t);
  t.cmd = 0x02;
  t.addr = (uint32_t)c << 8;
  if (n && n <= 4) {
    t.flags = SPI_TRANS_USE_TXDATA;
    memcpy(t.tx_data, d, n);
  } else if (n) {
    t.tx_buffer = d;
  }
  t.length = n * 8;
  csLow();
  spi_device_polling_transmit(sDev, &t);
  csHigh();
}
void cmd1(uint8_t c, uint8_t v) { cmd(c, &v, 1); }

void window(int c0, int c1, int r0, int r1) {
  c0 += sGap;
  c1 += sGap;
  uint8_t ca[4] = {(uint8_t)(c0 >> 8), (uint8_t)c0, (uint8_t)(c1 >> 8), (uint8_t)c1};
  uint8_t ra[4] = {(uint8_t)(r0 >> 8), (uint8_t)r0, (uint8_t)(r1 >> 8), (uint8_t)r1};
  cmd(0x2A, ca, 4);
  cmd(0x2B, ra, 4);
}

// Queue one buffer of pixels. The first of a frame carries RAMWR; the rest continue it.
void queuePixels(int b, size_t px, bool first) {
  spi_transaction_ext_t& t = sT[b];
  memset(&t, 0, sizeof t);
  t.base.flags = SPI_TRANS_MODE_QIO;
  if (first) {
    t.base.cmd = 0x32;
    t.base.addr = 0x002C00;
  } else {
    t.base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
    t.command_bits = 0;
    t.address_bits = 0;
    t.dummy_bits = 0;
  }
  t.base.tx_buffer = sBuf[b];
  t.base.length = px * 16;
  if (spi_device_queue_trans(sDev, &t.base, portMAX_DELAY) == ESP_OK) sBusy[b] = true;
}

// Fill the panel with black: all of it, then leave the window on the picture.
void clearAll() {
  memset(sBuf[0], 0, STRIP_PX * 2);
  window(0, NW - 1, 0, NH - 1);
  csLow();
  size_t left = (size_t)NW * NH;
  bool first = true;
  while (left) {
    size_t n = left < (size_t)STRIP_PX ? left : (size_t)STRIP_PX;
    queuePixels(0, n, first);
    spi_transaction_t* r;
    spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
    sBusy[0] = false;
    first = false;
    left -= n;
  }
  csHigh();
  window(WIN_C0, WIN_C1, 0, NH - 1);
}

void buildMaps(bool flip) {
  // Normal: screen (sx, sy) is panel row sx, column NW-1-sy. Flipped (180 degrees): row NH-1-sx,
  // column sy.
  for (int k = 0; k < WIN_W; k++) {
    int c = WIN_C0 + k;
    int sy = flip ? c : NW - 1 - c;
    int j = sy - AMO_BAND;
    int fy = j * 5 / 7;
    sRowSrc[k] = (j >= 0 && j < AMO_IMG_H && fy < gfx::H) ? (int32_t)fy * gfx::W : -1;
  }
  for (int r = 0; r < NH; r++) {
    int sx = flip ? NH - 1 - r : r;
    sColSrc[r] = (uint16_t)(sx * 5 / 7);
  }
}

uint32_t rowHash(const uint16_t* row) {
  const uint32_t* w = (const uint32_t*)row;
  uint32_t h = 2166136261u;
  for (int i = 0; i < gfx::W / 2; i++) h = (h ^ w[i]) * 16777619u;
  return h;
}

// Send panel rows [0, NH) of window columns [k0, k1] (window-relative) from `fb`.
void sendWindow(const uint16_t* fb, int k0, int k1) {
  int w = k1 - k0 + 1;
  int rowsPer = STRIP_PX / w;
  if (rowsPer > NH) rowsPer = NH;
  window(WIN_C0 + k0, WIN_C0 + k1, 0, NH - 1);
  csLow();
  spi_transaction_t* r;
  int strip = 0;
  for (int r0 = 0; r0 < NH; r0 += rowsPer, strip++) {
    int b = strip & 1;
    if (sBusy[b]) {  // results come back in order: wait for this buffer's last send
      spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
      sBusy[r == &sT[0].base ? 0 : 1] = false;
      if (sBusy[b]) {
        spi_device_get_trans_result(sDev, &r, portMAX_DELAY);
        sBusy[r == &sT[0].base ? 0 : 1] = false;
      }
    }
    int rows = NH - r0 < rowsPer ? NH - r0 : rowsPer;
    uint16_t* d = sBuf[b];
    for (int rr = 0; rr < rows; rr++) {
      const uint16_t* col = fb + sColSrc[r0 + rr];
      for (int k = k0; k <= k1; k++) {
        int32_t o = sRowSrc[k];
        uint16_t v = o < 0 ? 0 : col[o];
        *d++ = (uint16_t)((v >> 8) | (v << 8));   // the panel wants the high byte first
      }
    }
    queuePixels(b, (size_t)rows * w, strip == 0);
  }
  // CS goes high once the last transaction is back (waitAll).
}

}  // namespace

void lcdBacklight(uint8_t level) {
  if (!sDev || level == sBright) return;
  waitAll();
  if (level == 0) {
    cmd1(0x51, 0x00);
    cmd(0x28);   // DISPOFF
    cmd(0x10);   // SLPIN: the driver stops scanning the panel
    sAsleep = true;
    sBright = 0;
    return;
  }
  if (sAsleep) {
    cmd(0x11);   // SLPOUT
    delay(120);
    sAsleep = false;
    sForceFull = true;
    if (sLastFb) {  // the newest frame in before the picture comes back, not the one it slept on
      lcdPush(sLastFb);
      waitAll();
    }
    cmd(0x29);   // DISPON
  }
  sBright = level;
  cmd1(0x51, level);   // AMOLED: brightness is a register (there's no backlight)
}

void lcdSetFlip(bool flip) {
  if (!sDev) return;
  waitAll();
  buildMaps(flip);
  sForceFull = true;
}

void lcdBegin(bool flip) {
  // boardBegin() has already reset the panel and turned its supply on (IO expander).
  for (int i = 0; i < 2; i++) sBuf[i] = (uint16_t*)heap_caps_malloc(STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  gpio_reset_pin((gpio_num_t)PIN_LCD_CS);
  gpio_set_direction((gpio_num_t)PIN_LCD_CS, GPIO_MODE_OUTPUT);
  csHigh();

  spi_bus_config_t bus;
  memset(&bus, 0, sizeof bus);
  bus.data0_io_num = PIN_LCD_D0;
  bus.data1_io_num = PIN_LCD_D1;
  bus.data2_io_num = PIN_LCD_D2;
  bus.data3_io_num = PIN_LCD_D3;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.sclk_io_num = PIN_LCD_SCLK;
  bus.max_transfer_sz = STRIP_PX * 2;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD;
  esp_err_t e = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);

  spi_device_interface_config_t dev;
  memset(&dev, 0, sizeof dev);
  dev.command_bits = 8;
  dev.address_bits = 24;
  dev.mode = 0;
  dev.clock_speed_hz = LCD_QSPI_HZ;
  dev.spics_io_num = -1;              // CS by hand (csLow/csHigh)
  dev.flags = SPI_DEVICE_HALFDUPLEX;
  dev.queue_size = 4;
  if (e == ESP_OK) e = spi_bus_add_device(SPI2_HOST, &dev, &sDev);
  if (e != ESP_OK || !sBuf[0] || !sBuf[1]) {
    Serial.printf("lcd: QSPI set-up failed: %s\n", esp_err_to_name(e));
    sDev = nullptr;
    return;
  }

  bool v2 = boardIsV2();
  sGap = v2 ? AMO_V2_XGAP : 0;
  if (v2) {
    // CO5300: Waveshare's esp-idf sequence (13_display_colorbar), brightness held at 0.
    cmd1(0xFE, 0x00);
    cmd1(0xC4, 0x80);   // SPI mode control: QSPI
    cmd1(0x3A, 0x55);   // 16 bpp
    cmd1(0x35, 0x00);   // tearing-effect line on
    cmd1(0x53, 0x20);   // brightness control on
    cmd1(0x51, 0x00);
    cmd1(0x63, 0xFF);   // HBM brightness
    cmd(0x11);          // SLPOUT
    delay(120);
  } else {
    // SH8601: as Arduino_GFX's Arduino_SH8601.
    cmd(0x11);          // SLPOUT
    delay(120);
    cmd(0x13);          // NORON
    cmd(0x20);          // INVOFF
    cmd1(0x3A, 0x05);   // 16 bpp
    cmd1(0x53, 0x28);   // brightness control on, dimming on
    cmd1(0x51, 0x00);
    cmd1(0x58, 0x00);   // sunlight enhancement off
  }
  cmd1(0x36, 0x00);     // MADCTL: plain RGB, no flips (the turn is done in software)
  sBright = 0;
  sAsleep = false;
  sForceFull = true;
  buildMaps(flip);
  clearAll();
  cmd(0x29);            // DISPON
  delay(20);
}

// Only the game rows that changed go out: each is a band of panel columns (the frame is turned),
// so the window narrows to the columns showing the first to the last changed row. A still frame
// sends nothing. Hashing the frame costs a couple of ms; sending all of it costs far more.
void lcdPush(const uint16_t* fb) {
  if (!sDev) return;
  sLastFb = fb;
  if (sAsleep) return;   // lcdBacklight sends the newest frame as it wakes
  int y0 = gfx::H, y1 = -1;
  for (int y = 0; y < gfx::H; y++) {
    uint32_t h = rowHash(fb + y * gfx::W);
    if (sForceFull || h != sRowHash[y]) {
      sRowHash[y] = h;
      if (y < y0) y0 = y;
      y1 = y;
    }
  }
  bool full = sForceFull;
  sForceFull = false;
  if (y1 < 0) return;
  int k0 = 0, k1 = WIN_W - 1;
  if (!full) {
    // window columns whose game row is in [y0, y1] (the map is monotonic, either way round)
    k0 = WIN_W;
    k1 = -1;
    for (int k = 0; k < WIN_W; k++) {
      if (sRowSrc[k] < 0) continue;
      int fy = sRowSrc[k] / gfx::W;
      if (fy < y0 || fy > y1) continue;
      if (k < k0) k0 = k;
      k1 = k;
    }
    if (k1 < 0) return;
    k0 &= ~1;   // these controllers want an even start column and an even width
    k1 |= 1;
  }
  waitAll();
  sendWindow(fb, k0, k1);
}

void lcdSleep() {
  if (!sDev) return;
  waitAll();
  cmd1(0x51, 0x00);
  sBright = 0;
  if (!sAsleep) {
    cmd(0x28);  // DISPOFF
    cmd(0x10);  // SLPIN
    delay(120);
  }
  sAsleep = true;
}
#endif
