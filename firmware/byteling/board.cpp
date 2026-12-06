// ESP32-S3-Touch-AMOLED-1.8: TCA9554 IO expander and AXP2101 PMU, over the shared I2C bus.
// Register use follows Waveshare's examples and Lewis He's XPowersLib (AXP2101).
#include "board.h"

#if BOARD_AMOLED18
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>

namespace {
bool sV2 = false;
uint8_t sTpAddr = TP_ADDR;
bool sPmuOk = false;

bool wr(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

int rd(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(addr, (size_t)1, true) != 1) return -1;
  return Wire.read();
}

bool probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// Read-modify-write: clear `mask`, then set `bits`.
bool rmw(uint8_t addr, uint8_t reg, uint8_t mask, uint8_t bits) {
  int v = rd(addr, reg);
  if (v < 0) return false;
  return wr(addr, reg, (uint8_t)((v & ~mask) | bits));
}

// AXP2101 registers
enum : uint8_t {
  AXP_STATUS1 = 0x00,      // bit 5 VBUS good, bit 3 battery present
  AXP_STATUS2 = 0x01,      // bits 6:5 = 01 charging
  AXP_DCDC_EN = 0x80,      // bits 0-4: DCDC1-5 on
  AXP_LDO_EN0 = 0x90,      // bit 0 ALDO1 ... 3 ALDO4, 4 BLDO1, 5 BLDO2, 6 CPUSLDO, 7 DLDO1
  AXP_LDO_EN1 = 0x91,      // bit 0 DLDO2
  AXP_KEY_TIME = 0x27,     // bits 5:4 long-press IRQ time, bits 3:2 power-off time
  AXP_ADC_CTRL = 0x30,     // bit 0 battery voltage, bit 1 TS pin
  AXP_VBAT_H = 0x34,
  AXP_VBAT_L = 0x35,
  AXP_INTEN1 = 0x40,
  AXP_INTEN2 = 0x41,       // bit 3 PWR short press, bit 2 long press
  AXP_INTEN3 = 0x42,
  AXP_INTSTS1 = 0x48,
  AXP_INTSTS2 = 0x49,
  AXP_INTSTS3 = 0x4A,
  AXP_ICC = 0x62,          // constant-current charge setting, bits 4:0
  AXP_CV = 0x64,           // charge voltage, bits 2:0 (3 = 4.20 V)
};
constexpr uint8_t KEY_SHORT_BIT = 0x08, KEY_LONG_BIT = 0x04;

// 25 mA steps up to 200 mA, then 100 mA steps up to 1000 mA.
constexpr uint8_t iccCode(int ma) {
  return ma <= 0 ? 0 : ma <= 200 ? (uint8_t)(ma / 25) : ma >= 1000 ? 16 : (uint8_t)(8 + (ma - 200) / 100);
}
static_assert(iccCode(400) == 10 && iccCode(100) == 4 && iccCode(1000) == 16, "AXP2101 ICC codes");

// Outputs with nothing on them, off. On this board everything runs from DCDC1 (VCC3V3) except the
// codec's analog supply and the microphone, which are on ALDO1 (A3V3): that one is switched with
// the sound (boardAudioRail). DCDC5 and the RTC's own LDO are left as they are. The map is
// pocket-tank's (github.com/mediacutlet/pocket-tank, battery_port_trim_rails), which runs the same
// board this way; each idle LDO costs its quiescent current, ALDO1 also the codec's analog bias.
void trimRails() {
#if AMO_TRIM_RAILS
  int d0 = rd(PMU_ADDR, AXP_DCDC_EN), l0 = rd(PMU_ADDR, AXP_LDO_EN0), l1 = rd(PMU_ADDR, AXP_LDO_EN1);
  rmw(PMU_ADDR, AXP_DCDC_EN, 0x0E, 0x00);   // DCDC2-4 off (DCDC1 = VCC3V3 stays)
  rmw(PMU_ADDR, AXP_LDO_EN0, 0xFF, 0x00);   // ALDO1-4, BLDO1-2, CPUSLDO, DLDO1 off
  rmw(PMU_ADDR, AXP_LDO_EN1, 0x01, 0x00);   // DLDO2 off
  Serial.printf("board: rails trimmed: DCDC %02x->%02x, LDO %02x->%02x, %02x->%02x\n", d0 & 0xFF,
                rd(PMU_ADDR, AXP_DCDC_EN) & 0xFF, l0 & 0xFF, rd(PMU_ADDR, AXP_LDO_EN0) & 0xFF, l1 & 0xFF,
                rd(PMU_ADDR, AXP_LDO_EN1) & 0xFF);
#endif
}

void pmuBegin() {
  sPmuOk = probe(PMU_ADDR);
  if (!sPmuOk) { Serial.println("board: AXP2101 MISSING"); return; }
  // ADC: the battery voltage only. TS (no NTC fitted), VBUS, VSYS and the die temperature off; the
  // charging and USB flags come from the status registers, not the ADC.
  rmw(PMU_ADDR, AXP_ADC_CTRL, 0x3F, 0x01);
  trimRails();
  rmw(PMU_ADDR, AXP_CV, 0x07, 0x03);                    // charge to 4.20 V
  rmw(PMU_ADDR, AXP_ICC, 0x1F, iccCode(PMU_CHARGE_MA));
  rmw(PMU_ADDR, AXP_KEY_TIME, 0x3C, (1 << 4) | (1 << 2));  // long press 1.5 s, power cut at 6 s
  wr(PMU_ADDR, AXP_INTEN1, 0x00);
  wr(PMU_ADDR, AXP_INTEN2, KEY_SHORT_BIT | KEY_LONG_BIT);
  wr(PMU_ADDR, AXP_INTEN3, 0x00);
  for (uint8_t r = AXP_INTSTS1; r <= AXP_INTSTS3; r++) wr(PMU_ADDR, r, 0xFF);  // clear
  Serial.printf("board: AXP2101 ok, charge %d mA (code %d), battery %.2f V\n", PMU_CHARGE_MA,
                rd(PMU_ADDR, AXP_ICC) & 0x1F, pmuBatteryV());
}

void expWrite(uint8_t out) { wr(EXP_ADDR, 0x01, out); }

constexpr uint8_t EXP_OUTS = EXP_LCD_RST | EXP_LCD_PWR | EXP_TP_RST | EXP_SD_D3;
bool sExpOk = false, sDisplayOn = false;

// The pins held through deep sleep (boardSleepPins), released at the next start (boardWakePins).
const gpio_num_t HELD[] = {(gpio_num_t)PIN_SPK_EN, (gpio_num_t)PIN_I2S_MCK, (gpio_num_t)PIN_I2S_BCK,
                           (gpio_num_t)PIN_I2S_WS, (gpio_num_t)PIN_I2S_DO,
#ifdef PIN_STATUS_LED
                           (gpio_num_t)PIN_STATUS_LED,
#endif
};
}  // namespace

void boardWakePins() {
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t p : HELD) gpio_hold_dis(p);
}

// Last thing before esp_deep_sleep_start. The amplifier's enable, the I2S lines and the LED are
// driven low and held; gpio_deep_sleep_hold_en() then makes the sleep isolate every other digital
// pad (no input, output or pull). Without it the pads stay as they were and the board around the
// chip keeps drawing: pocket-tank measured ~15 mA asleep on this board that way, more than light
// sleep. BOOT (GPIO0) is an RTC pad set up for the ext0 wake, which the isolation leaves alone.
void boardSleepPins() {
  for (gpio_num_t p : HELD) {
    gpio_reset_pin(p);
    gpio_set_direction(p, GPIO_MODE_OUTPUT);
    gpio_set_level(p, 0);
    gpio_hold_en(p);
  }
  gpio_deep_sleep_hold_en();
}

// I2C, the expander and the PMU. The panel and the touch controller stay unpowered (and in reset)
// until boardDisplayOn(), so a timer wake that only updates the pet never powers them.
void boardBegin() {
  pinMode(PIN_SPK_EN, OUTPUT);
  digitalWrite(PIN_SPK_EN, LOW);
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL, 400000);
  sExpOk = wr(EXP_ADDR, 0x03, (uint8_t)~EXP_OUTS);   // 0 = output
  expWrite(EXP_SD_D3);                                // panel power and resets low, the card's D3 high
  sDisplayOn = false;
  pmuBegin();
}

// Panel supply and resets up (low first, then high), then the hardware version from which touch
// controller answers.
void boardDisplayOn() {
  if (sDisplayOn) return;
  expWrite(EXP_SD_D3);
  delay(20);
  expWrite(EXP_OUTS);
  delay(150);
  if (probe(TP_ADDR_V2)) { sV2 = true; sTpAddr = TP_ADDR_V2; }
  else { sV2 = false; sTpAddr = TP_ADDR; }
  sDisplayOn = true;
  Serial.printf("board: AMOLED-1.8 %s (%s), expander %s\n", sV2 ? "V2" : "V1",
                sV2 ? "CO5300 + CST816" : "SH8601 + FT3168", sExpOk ? "ok" : "MISSING");
}

void boardAudioRail(bool on) {
#if AMO_TRIM_RAILS
  if (sPmuOk) rmw(PMU_ADDR, AXP_LDO_EN0, 0x01, on ? 0x01 : 0x00);
#else
  (void)on;
#endif
}

bool boardIsV2() { return sV2; }
uint8_t boardTouchAddr() { return sTpAddr; }

float pmuBatteryV() {
  if (!sPmuOk) return 0;
  int s = rd(PMU_ADDR, AXP_STATUS1);
  if (s < 0 || !(s & 0x08)) return 0;
  int h = rd(PMU_ADDR, AXP_VBAT_H), l = rd(PMU_ADDR, AXP_VBAT_L);
  if (h < 0 || l < 0) return 0;
  return (((h & 0x1F) << 8) | l) / 1000.f;
}

bool pmuCharging() {
  int s = sPmuOk ? rd(PMU_ADDR, AXP_STATUS2) : -1;
  return s >= 0 && ((s >> 5) & 0x03) == 0x01;
}

bool pmuUsb() {
  int s = sPmuOk ? rd(PMU_ADDR, AXP_STATUS1) : -1;
  return s >= 0 && (s & 0x20);
}

uint8_t pmuKeys() {
  if (!sPmuOk) return 0;
  int s = rd(PMU_ADDR, AXP_INTSTS2);
  if (s <= 0) return 0;
  uint8_t k = 0;
  if (s & KEY_SHORT_BIT) k |= PMU_KEY_SHORT;
  if (s & KEY_LONG_BIT) k |= PMU_KEY_LONG;
  if (k) wr(PMU_ADDR, AXP_INTSTS2, (uint8_t)(s & (KEY_SHORT_BIT | KEY_LONG_BIT)));  // write 1 to clear
  return k;
}

void boardSleep() {
  // Touch: hibernate (left by a reset, which boardDisplayOn does on every start).
  if (sDisplayOn) {
    if (sV2) wr(sTpAddr, 0xE5, 0x03);
    else wr(sTpAddr, 0xA5, 0x03);
  }
  sDisplayOn = false;
  // Panel: it's had DISPOFF and SLPIN (lcdSleep); now its supply and reset go low too.
  expWrite(EXP_SD_D3);
  digitalWrite(PIN_SPK_EN, LOW);
}
#endif
