// ESP32-S3-Touch-AMOLED-1.8: TCA9554 IO expander and AXP2101 PMU, over the shared I2C bus.
// Register use follows Waveshare's examples and Lewis He's XPowersLib (AXP2101).
#include "board.h"

#if BOARD_AMOLED18
#include <Arduino.h>
#include <Wire.h>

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

void pmuBegin() {
  sPmuOk = probe(PMU_ADDR);
  if (!sPmuOk) { Serial.println("board: AXP2101 MISSING"); return; }
  rmw(PMU_ADDR, AXP_ADC_CTRL, 0x02, 0x01);              // battery voltage on; TS pin off (no NTC fitted)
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
}  // namespace

void boardBegin() {
  pinMode(PIN_SPK_EN, OUTPUT);
  digitalWrite(PIN_SPK_EN, LOW);
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL, 400000);
  // Expander: resets and panel power low (the card's D3 high), then everything high.
  constexpr uint8_t OUTS = EXP_LCD_RST | EXP_LCD_PWR | EXP_TP_RST | EXP_SD_D3;
  bool exp = wr(EXP_ADDR, 0x03, (uint8_t)~OUTS);   // 0 = output
  expWrite(EXP_SD_D3);
  delay(20);
  expWrite(OUTS);
  delay(150);
  if (probe(TP_ADDR_V2)) { sV2 = true; sTpAddr = TP_ADDR_V2; }
  else { sV2 = false; sTpAddr = TP_ADDR; }
  Serial.printf("board: AMOLED-1.8 %s (%s), expander %s\n", sV2 ? "V2" : "V1",
                sV2 ? "CO5300 + CST816" : "SH8601 + FT3168", exp ? "ok" : "MISSING");
  pmuBegin();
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
  // Touch: hibernate (left by a reset, which boardBegin does on every start).
  if (sV2) wr(sTpAddr, 0xE5, 0x03);
  else wr(sTpAddr, 0xA5, 0x03);
  // Panel: it's had DISPOFF and SLPIN (lcdSleep); now its supply and reset go low too.
  expWrite(EXP_SD_D3);
  digitalWrite(PIN_SPK_EN, LOW);
}
#endif
