// Device-to-device link over ESP-NOW (device only): find nearby Bytelings, battle, send gifts.
//
// Everything is broadcast on the current WiFi channel with the target's id inside, so no
// pairing is needed. Two boards hear each other when they're on the same channel: both
// offline (channel 1), or both on the same WiFi network.
#pragma once
#include <stdint.h>
#include "host.h"

bool linkBegin();                         // after WiFi is started
void linkRadioDown();                     // net task: before the Wi-Fi radio goes off
void linkRadioUp();                       // net task: after it's back on
bool linkWantsRadio();                    // scanning, a challenge open, or a message just sent
void linkPoll(World& w, const Pet& pet);  // main loop: deliver messages to the UI, refresh peers
void linkScan(bool on);
void linkChallenge(uint32_t uid, const Pet& pet);
void linkAnswer(bool accept, const Pet& pet);
bool linkGift(uint32_t uid, uint8_t item, const Pet& pet);  // false: too soon since the last gift
uint32_t linkUid();
bool linkPhonePeer(uint32_t uid, const Fighter& f, uint8_t stage);   // the phone over BLE
bool linkPhoneAnswer(bool accept, uint32_t seed, const Fighter& f);
