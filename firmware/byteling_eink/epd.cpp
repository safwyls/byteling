// SSD1680 driver for the Wio Tracker L1's 2.13" 122x250 panel (the same controller family as
// GxEPD2's 213_B74). Black and white; full refreshes use the panel's built-in waveform and fast
// (partial) refreshes its built-in differential mode, which needs the previous picture in the
// second RAM. The panel is put into deep sleep after every update and woken with a reset.
#include "epd.h"
#include <Arduino.h>
#include <string.h>

namespace {
// Arduino pin numbers from the Wio Tracker L1 E-Ink variant
constexpr int P_CS = 36, P_BUSY = 35, P_DC = 34, P_RST = 32, P_SCK = 31, P_MOSI = 33;
constexpr int COLS = 16, ROWS = 250;   // 128 bits of RAM per row (122 used), 250 rows

uint8_t gPrev[COLS * ROWS];
bool gHavePrev = false;
bool gUp = false;

void spiByte(uint8_t b) {
  for (int i = 0; i < 8; i++) {
    digitalWrite(P_MOSI, (b & 0x80) ? HIGH : LOW);
    digitalWrite(P_SCK, HIGH);
    b <<= 1;
    digitalWrite(P_SCK, LOW);
  }
}

void cmd(uint8_t c) {
  digitalWrite(P_DC, LOW);
  digitalWrite(P_CS, LOW);
  spiByte(c);
  digitalWrite(P_CS, HIGH);
}

void data(uint8_t d) {
  digitalWrite(P_DC, HIGH);
  digitalWrite(P_CS, LOW);
  spiByte(d);
  digitalWrite(P_CS, HIGH);
}

void dataBlock(const uint8_t* d, size_t n) {
  digitalWrite(P_DC, HIGH);
  digitalWrite(P_CS, LOW);
  for (size_t i = 0; i < n; i++) spiByte(d[i]);
  digitalWrite(P_CS, HIGH);
}

bool waitBusy(uint32_t maxMs) {
  uint32_t t = millis();
  while (digitalRead(P_BUSY) == HIGH) {
    if (millis() - t > maxMs) return false;
    delay(2);
  }
  return true;
}

void wake() {
  digitalWrite(P_RST, LOW);
  delay(10);
  digitalWrite(P_RST, HIGH);
  delay(10);
  waitBusy(200);
  cmd(0x12);            // software reset
  waitBusy(200);
  cmd(0x01);            // driver output: 250 gate lines
  data((ROWS - 1) & 0xFF);
  data((ROWS - 1) >> 8);
  data(0x00);
  cmd(0x11);            // data entry: x then y, both increasing
  data(0x03);
  cmd(0x44);            // RAM x window, in bytes
  data(0x00);
  data(COLS - 1);
  cmd(0x45);            // RAM y window
  data(0x00);
  data(0x00);
  data((ROWS - 1) & 0xFF);
  data((ROWS - 1) >> 8);
  cmd(0x3C);            // border: follow white
  data(0x05);
  cmd(0x21);            // display update control
  data(0x00);
  data(0x80);
  cmd(0x18);            // internal temperature sensor
  data(0x80);
  gUp = true;
}

void writeRam(uint8_t which, const uint8_t* img) {
  cmd(0x4E);
  data(0x00);
  cmd(0x4F);
  data(0x00);
  data(0x00);
  cmd(which);
  dataBlock(img, COLS * ROWS);
}

void sleepPanel() {
  cmd(0x10);            // deep sleep mode 1 (keeps RAM); a reset wakes it
  data(0x01);
  gUp = false;
}
}  // namespace

void epdBegin() {
  pinMode(P_CS, OUTPUT);
  pinMode(P_DC, OUTPUT);
  pinMode(P_RST, OUTPUT);
  pinMode(P_SCK, OUTPUT);
  pinMode(P_MOSI, OUTPUT);
  pinMode(P_BUSY, INPUT);
  digitalWrite(P_CS, HIGH);
  digitalWrite(P_SCK, LOW);
  digitalWrite(P_RST, HIGH);
}

bool epdShow(const uint8_t* img, bool full) {
  if (!gUp) wake();
  if (full || !gHavePrev) {
    writeRam(0x24, img);
    writeRam(0x26, img);
    cmd(0x22);
    data(0xF7);         // full update with the panel's own waveform
    cmd(0x20);
  } else {
    writeRam(0x26, gPrev);   // what's on the glass now
    writeRam(0x24, img);     // what it should become
    cmd(0x22);
    data(0xFC);         // fast differential update
    cmd(0x20);
  }
  bool ok = waitBusy(full ? 6000 : 2500);
  memcpy(gPrev, img, sizeof gPrev);
  gHavePrev = true;
  sleepPanel();
  return ok;
}
