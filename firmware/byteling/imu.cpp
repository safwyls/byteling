// Minimal QMI8658 driver: accelerometer +/-8 g at ~250 Hz. The gyro is configured but left off:
// nothing reads it, and accelerometer-only mode draws roughly a third of what both do.
#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "imu.h"

static uint8_t sAddr = IMU_ADDR;

enum : uint8_t {
  REG_WHO_AM_I = 0x00,
  REG_CTRL1 = 0x02,
  REG_CTRL2 = 0x03,  // accel full scale (6:4) + ODR (3:0)
  REG_CTRL3 = 0x04,  // gyro full scale (6:4) + ODR (3:0)
  REG_CTRL5 = 0x06,  // low-pass filters
  REG_CTRL7 = 0x08,  // sensor enable
  REG_CTRL9 = 0x0A,  // host commands
  REG_CAL1_L = 0x0B,
  REG_CAL1_H = 0x0C,
  REG_STATUS_INT = 0x2D,
  REG_AX_L = 0x35,   // AX..AZ then GX..GZ, little-endian
  REG_RESET = 0x60,
};

static constexpr float ACC_LSB = 1.f / 4096.f;  // +/-8 g
static constexpr float GYR_LSB = 1.f / 64.f;    // +/-512 dps

static bool wr(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(sAddr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool rd(uint8_t reg, uint8_t* buf, size_t n) {
  Wire.beginTransmission(sAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(sAddr, n, true) != n) return false;  // this overload exists in cores 2.x and 3.x
  for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

static bool probe(uint8_t addr) {
  sAddr = addr;
  uint8_t who = 0;
  return rd(REG_WHO_AM_I, &who, 1) && who == 0x05;
}

bool imuBegin() {
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL, 400000);
  // After imuStandby the chip's oscillator is off and the first access can be NACKed: turn it back on
  // (blind, both addresses) and try a few times.
  bool found = false;
  for (int attempt = 0; attempt < 3 && !found; attempt++) {
    const uint8_t addrs[2] = {IMU_ADDR, IMU_ADDR_ALT};
    for (uint8_t a : addrs) { sAddr = a; wr(REG_CTRL1, 0x40); }
    delay(attempt ? 10 : 2);
    found = probe(IMU_ADDR) || probe(IMU_ADDR_ALT);
  }
  if (!found) return false;

  wr(REG_RESET, 0xB0);  // soft reset
  delay(20);

  uint8_t ctrl1 = 0;
  rd(REG_CTRL1, &ctrl1, 1);
  wr(REG_CTRL1, (uint8_t)((ctrl1 & 0xFE) | 0x40));  // oscillator on, address auto-increment
  wr(REG_CTRL2, (0x02 << 4) | 0x05);                // +/-8 g, ~250 Hz
  wr(REG_CTRL3, (0x05 << 4) | 0x05);                // +/-512 dps, ~250 Hz
  wr(REG_CTRL5, 0x00);                              // filtering is done in software
  wr(REG_CTRL7, 0x01);                              // accelerometer only (0x43 would add the gyro)
  delay(20);
  return true;
}

bool imuRead(float acc[3], float gyro[3]) {
  uint8_t b[12];
  if (!rd(REG_AX_L, b, sizeof b)) return false;
  for (int i = 0; i < 3; i++) {
    acc[i] = (int16_t)((b[2 * i + 1] << 8) | b[2 * i]) * ACC_LSB;
    gyro[i] = (int16_t)((b[6 + 2 * i + 1] << 8) | b[6 + 2 * i]) * GYR_LSB;
  }
  return true;
}

uint8_t imuAddress() { return sAddr; }

// Sensors off, then the oscillator too (CTRL1 bit 0, "sensor disable"): about 20 uA instead of ~50.
void imuStandby() {
  wr(REG_CTRL7, 0x00);
  uint8_t ctrl1 = 0x40;
  rd(REG_CTRL1, &ctrl1, 1);
  wr(REG_CTRL1, (uint8_t)(ctrl1 | 0x01));
}

// Wake-on-motion: accelerometer only, in low-power mode, and INT1 goes high (from low) when it
// moves more than `mg` on any axis. Afterwards the IMU gives no data until imuBegin again.
// Register sequence as in Lewis He's SensorLib (configWakeOnMotion).
bool imuWakeOnMotion(uint8_t mg) {
  wr(REG_RESET, 0xB0);
  delay(20);
  uint8_t ctrl1 = 0;
  rd(REG_CTRL1, &ctrl1, 1);
  wr(REG_CTRL1, (uint8_t)((ctrl1 & 0xFE) | 0x40));  // address auto-increment
  wr(REG_CTRL7, 0x00);                              // sensors off while it's set up
  wr(REG_CTRL2, (0x02 << 4) | 0x0D);                // +/-8 g, low-power 21 Hz
  wr(REG_CAL1_L, mg);                               // threshold, 1 mg per count
  wr(REG_CAL1_H, (0x00 << 6) | 0x10);               // INT1, starting low; ignore the first 16 samples
  wr(REG_CTRL9, 0x08);                              // CTRL_CMD_WRITE_WOM_SETTING
  uint32_t t = millis();
  uint8_t st = 0;
  do { delay(1); rd(REG_STATUS_INT, &st, 1); } while (!(st & 0x80) && millis() - t < 200);
  wr(REG_CTRL9, 0x00);                              // acknowledge
  t = millis();
  do { delay(1); rd(REG_STATUS_INT, &st, 1); } while ((st & 0x80) && millis() - t < 200);
  wr(REG_CTRL7, 0x01);                              // accelerometer on
  rd(REG_CTRL1, &ctrl1, 1);
  return wr(REG_CTRL1, (uint8_t)(ctrl1 | 0x08));    // INT1 enabled
}
