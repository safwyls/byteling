#pragma once
#include <stdint.h>

bool imuBegin();                          // false if the QMI8658 didn't answer
bool imuRead(float acc[3], float gyro[3]); // g and deg/s, sensor axes
uint8_t imuAddress();
void imuStandby();                        // sensors off (before deep sleep)
bool imuWakeOnMotion(uint8_t mg);   // low-power motion interrupt on INT1, for waking from deep sleep

// Step counting with the QMI8658's own pedometer (datasheet section 11). The count runs in the
// chip, so it carries on while the ESP32 sleeps. Any soft reset (imuBegin, imuWakeOnMotion) or
// switch between these modes starts it from 0 again: read imuSteps first.
bool imuPedometer();        // alongside the normal setup from imuBegin (accel + gyro, ~224 Hz)
bool imuPedometerSleep();   // accelerometer alone at 62.5 Hz, counting steps (~0.13 mA): for sleep
bool imuSteps(uint32_t& n); // the running count; also works straight after a wake, before imuBegin
