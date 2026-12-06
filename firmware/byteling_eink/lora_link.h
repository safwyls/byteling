// Battles and gifts between Bytelings over LoRa (SX1262). The radio only listens while the Link
// screen is open, so it costs nothing the rest of the time; both players open Link to meet.
#pragma once
#include <stdint.h>
#include "host.h"
#include "pet.h"

bool loraBegin(uint32_t uid, uint8_t band);   // band: 0 = US 915 MHz, 1 = EU 869.5 MHz
void loraSetBand(uint8_t band);
void loraScan(bool on);
void loraChallenge(uint32_t uid, const Pet& pet);
void loraAnswer(bool accept, const Pet& pet);
bool loraGift(uint32_t uid, uint8_t item, const Pet& pet);
void loraPoll(World& w, const Pet& pet);
