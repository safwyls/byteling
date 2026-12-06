// WiFi, clock, weather and webhook (device only). Runs on its own task on core 0, so slow
// network calls never stall the screen; the main loop copies the results into World.
#pragma once
#include <stdint.h>
#include "host.h"

void netBegin();                    // call after settings are loaded
void netPoll(World& w);             // copy clock/weather/wifi status into the world (main loop)
void netSync();                     // reconnect if needed, then re-sync time and weather now
void netReconnect();                // WiFi credentials changed
void netSetupAp();                  // start the "Byteling-XXXX" setup access point for 10 minutes
bool netApActive();
bool netHaveTz();                   // the weather/IP service has told us the UTC offset
void netWebhook(const char* json);  // queue a POST of this JSON to the webhook URL (if one is set)
void netShutdown();                 // before deep sleep
void netRadioWant(bool want);       // RADIO_ON_DEMAND: main loop, every pass: does anything need the radio now?
bool netRadioOn();
void netPhoneTime(uint32_t unixUtc, int32_t tz);
void netPhoneWeather(int code, float tempC, bool isDay, const char* place);
