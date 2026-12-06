// Capacitive touch: AXS5106L (ESP32-C6-Touch-LCD-1.47), FT3168/CST816 (ESP32-S3-Touch-AMOLED-1.8).
// Shares the I2C bus with the IMU, so it's read from the same task. On boards without touch these do nothing.
#pragma once
#include <stdint.h>

bool touchBegin();                               // reset and probe; false if it didn't answer
// One reading. True while a finger is down; x, y in landscape screen pixels (flip applied).
bool touchRead(bool flip, int16_t& x, int16_t& y);
bool touchPending();                             // the controller signalled new data
