#include "touch.h"
#include "config.h"

#ifdef TP_ADDR
#include <Arduino.h>
#include <Wire.h>
#include "gfx.h"

namespace {
volatile bool gInt = false;
void IRAM_ATTR onInt() { gInt = true; }

// The controller doesn't do repeated starts: write the register, stop, wait, then read.
bool readReg(uint8_t reg, uint8_t* buf, size_t n) {
  Wire.beginTransmission(TP_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(true) != 0) return false;
  delayMicroseconds(50);
  if (Wire.requestFrom((uint8_t)TP_ADDR, (size_t)n, true) != n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
}  // namespace

bool touchBegin() {
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL, 400000);   // harmless if the IMU already started it
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  pinMode(PIN_TP_RST, OUTPUT);
  digitalWrite(PIN_TP_RST, LOW);
  delay(200);
  digitalWrite(PIN_TP_RST, HIGH);
  delay(300);
  uint8_t id[3] = {0, 0, 0};
  bool ok = readReg(0x08, id, 3);   // chip ID
  Serial.printf("touch: AXS5106L %s, id %02x %02x %02x\n", ok ? "answered" : "MISSING", id[0], id[1], id[2]);
  if (ok) attachInterrupt(PIN_TP_INT, onInt, FALLING);
  return ok;
}

bool touchPending() {
  bool p = gInt;
  gInt = false;
  return p;
}

bool touchRead(bool flip, int16_t& x, int16_t& y) {
  uint8_t b[14];
  if (!readReg(0x01, b, sizeof b)) return false;
  if ((b[1] & 0x0F) == 0) return false;
  // Raw coordinates are portrait: rx across the 172-px side, ry along the 320-px side. The display
  // runs landscape with MADCTL MV|MX (Arduino_GFX rotation 1), where screen x = ry, y = rx.
  int rx = ((b[2] & 0x0F) << 8) | b[3];
  int ry = ((b[4] & 0x0F) << 8) | b[5];
  int sx = ry, sy = rx;
#if TP_MIRROR_X
  sx = gfx::W - 1 - sx;
#endif
#if TP_MIRROR_Y
  sy = gfx::H - 1 - sy;
#endif
  if (flip) { sx = gfx::W - 1 - sx; sy = gfx::H - 1 - sy; }
  x = (int16_t)(sx < 0 ? 0 : sx >= gfx::W ? gfx::W - 1 : sx);
  y = (int16_t)(sy < 0 ? 0 : sy >= gfx::H ? gfx::H - 1 : sy);
  return true;
}

#else
bool touchBegin() { return false; }
bool touchPending() { return false; }
bool touchRead(bool, int16_t&, int16_t&) { return false; }
#endif
