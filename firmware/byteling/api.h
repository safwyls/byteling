// The remote interface shared by the web page, the BLE app and the webhook (platform
// independent, tested on the desktop).
//
// Text commands, one per line (BLE writes them; the web API maps onto them):
//   state                     -> state JSON
//   log                       -> event log JSON (newest first)
//   settings                  -> settings JSON (the WiFi password is never sent back)
//   act <meat|protein|treat|pill|clean|lights_on|lights_off|medic|energy>
//   set <key> <value>         keys: nick speed sleep bright flip mortal weatherfx steps tz lat lon webhook ssid pass
//   sync                      re-sync clock and weather
//   setup                     start the WiFi setup access point
//   newegg yes                start over with a new egg
//   ping                      -> {"ok":true,"fw":"1.0"}
//   time <unix> <tz seconds>  the phone's clock (boards without WiFi use it)
//   weather <wmo code> <temp C> <day 0/1> [place]   the phone's weather
//
// Phone app link (BLE):
//   petget                    -> {"ok":true,"size":280,"crc":N,"b64":"..."}  the whole pet record
//   petput <offset> <base64>  stage part of an incoming pet record (chunks of up to 120 chars)
//   petcommit <crc>           replace this pet with the staged record (CRC-32 of the 280 bytes)
//   duel <species> <strength> <effort> <power> <seed> <name>
//                             battle the phone's pet; replies with this pet's fighter, then both
//                             sides play the same fight (the phone is fighter A)
//   gift <treat|pill|energy> <name>  a gift from the phone's pet (energy: +1 energy when used)
// Replies are JSON: {"ok":true,...} or {"ok":false,"err":"..."}.
#pragma once
#include <stddef.h>
#include "host.h"
#include "pet.h"

// Provided by the host (main.cpp on the board, the harness on the desktop).
Pet& hostPet();
const World& hostWorld();
void hostSettingsChanged(bool wifi);   // save settings; reconnect if the WiFi details changed
void hostPetReplaced();                // a pet arrived from the phone: save it, reset the screen
// From the phone app, for boards without their own internet (the e-ink board). Boards that keep
// their own clock and weather may ignore these.
void hostSetTime(uint32_t unixUtc, int32_t tz);
void hostSetWeather(int code, float tempC, bool isDay, const char* place);

int apiState(char* out, size_t n);
int apiLog(char* out, size_t n);
int apiSettings(char* out, size_t n);
// Runs one command line. Returns the reply length.
int apiCommand(const char* line, char* out, size_t n);
// Changes one setting from text. Returns false for an unknown key or a bad value.
bool apiSet(const char* key, const char* value, bool& wifiChanged);
const char* apiEventName(uint8_t type);
uint32_t apiCrc32(const uint8_t* d, size_t n);
size_t apiB64Encode(const uint8_t* in, size_t n, char* out, size_t cap);
int apiB64Decode(const char* in, uint8_t* out, size_t cap);   // -1 on bad input
