#pragma once
#include <stdint.h>

bool imuBegin();                          // false if the QMI8658 didn't answer
bool imuRead(float acc[3], float gyro[3]); // g and deg/s, sensor axes
uint8_t imuAddress();
void imuStandby();                        // sensors off (before deep sleep)
bool imuWakeOnMotion(uint8_t mg);   // low-power motion interrupt on INT1, for waking from deep sleep
