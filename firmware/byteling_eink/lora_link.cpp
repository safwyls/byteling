// The colour board's ESP-NOW link protocol, carried over LoRa instead. Same messages: HELLO
// beacons while scanning, CHALLENGE / ACCEPT / DECLINE, and GIFT. Both sides run the same
// deterministic battle from the challenger's seed.
#include "lora_link.h"
#include <Arduino.h>
#include <RadioLib.h>
#include <string.h>
#include "config.h"
#include "ui.h"

namespace {
// Wio Tracker L1 radio wiring (Arduino pin numbers from the variant)
constexpr int P_CS = 4, P_DIO1 = 1, P_RST = 2, P_BUSY = 3, P_RXEN = 5;

SX1262 radio = new Module(P_CS, P_DIO1, P_RST, P_BUSY);

constexpr uint32_t LINK_MAGIC = 0x4C4E4B32u;  // "LNK2": not compatible with the ESP-NOW one
enum MsgType : uint8_t { M_HELLO = 1, M_CHALLENGE, M_ACCEPT, M_DECLINE, M_GIFT };
struct __attribute__((packed)) Msg {
  uint32_t magic;
  uint8_t type, stage, item, _pad;
  uint32_t from, to;
  uint32_t seed;
  Fighter f;
};

uint32_t gUid = 0;
bool gOk = false, gScan = false, gListening = false;
uint8_t gBand = 0;
volatile bool gRxFlag = false;
uint32_t gLastHello = 0, gHelloEvery = 3000;
LinkPeer gPeers[LINK_PEERS];
int gPeerCount = 0;
uint32_t gOutTo = 0, gOutSeed = 0, gOutAt = 0;
Msg gIn;
bool gInPending = false;

void onRx() { gRxFlag = true; }

uint32_t bandHz(uint8_t b) { return b ? 869525000UL : 915000000UL; }

Fighter me(const Pet& p) {
  Fighter f;
  memset(&f, 0, sizeof f);
  f.species = p.species;
  f.strength = p.strength;
  f.effort = (uint8_t)petEffort(p);
  f.power = (uint16_t)petPower(p);
  strncpy(f.name, gSettings.nick[0] ? gSettings.nick : petSpecies(p).name, sizeof f.name - 1);
  return f;
}

void listen(bool on) {
  if (!gOk) return;
  if (on) {
    gRxFlag = false;
    radio.startReceive();
  } else {
    radio.sleep();
  }
  gListening = on;
}

void send(MsgType t, uint32_t to, const Pet& p, uint32_t seed = 0, uint8_t item = 0) {
  if (!gOk) return;
  Msg m;
  memset(&m, 0, sizeof m);
  m.magic = LINK_MAGIC;
  m.type = t;
  m.stage = petSpecies(p).stage;
  m.item = item;
  m.from = gUid;
  m.to = to;
  m.seed = seed;
  m.f = me(p);
  radio.transmit((uint8_t*)&m, sizeof m);
  if (gListening) { gRxFlag = false; radio.startReceive(); }
  else radio.sleep();
}

void notePeer(const Msg& m) {
  int i = 0;
  while (i < gPeerCount && gPeers[i].uid != m.from) i++;
  if (i == gPeerCount) {
    if (gPeerCount == LINK_PEERS) return;
    gPeerCount++;
  }
  gPeers[i].uid = m.from;
  gPeers[i].f = m.f;
  gPeers[i].f.name[sizeof gPeers[i].f.name - 1] = 0;
  gPeers[i].stage = m.stage;
  gPeers[i].seenMs = millis();
}
}  // namespace

bool loraBegin(uint32_t uid, uint8_t band) {
  gUid = uid ? uid : 1;
  gBand = band;
  // SF9 / 125 kHz: roughly 200 ms on air for a message, and good range between two pockets
  radio.tcxoVoltage = Voltage1V8;
  ConfigLoRa_t cfg;
  cfg.frequency = bandHz(band);
  cfg.bandwidth = RADIOLIB_UNIT_KILO(125);
  cfg.spreadingFactor = 9;
  cfg.codingRate = 7;
  cfg.syncWord = 0x2B;     // not Meshtastic's, so the two never see each other's packets
  cfg.power = 14;
  cfg.preambleLength = 16;
  int st = radio.begin(cfg);
  if (st != RADIOLIB_ERR_NONE) return false;
  radio.setDio2AsRfSwitch(true);
  radio.setRfSwitchPins(P_RXEN, RADIOLIB_NC);
  radio.setCRC(2);
  radio.setDio1Action(onRx);
  radio.sleep();
  gOk = true;
  return true;
}

void loraSetBand(uint8_t band) {
  if (!gOk || band == gBand) return;
  gBand = band;
  radio.setFrequency(bandHz(band));
  if (gListening) radio.startReceive();
}

void loraScan(bool on) {
  if (on == gScan) return;
  gScan = on;
  if (on) { gPeerCount = 0; gLastHello = 0; }
  listen(on);
}

void loraChallenge(uint32_t uid, const Pet& pet) {
  gOutTo = uid;
  gOutSeed = (uint32_t)random(0x7fffffff) ^ micros();
  gOutAt = millis();
  send(M_CHALLENGE, uid, pet, gOutSeed);
}

void loraAnswer(bool accept, const Pet& pet) {
  if (!gInPending) return;
  gInPending = false;
  if (!accept) { send(M_DECLINE, gIn.from, pet); return; }
  send(M_ACCEPT, gIn.from, pet, gIn.seed);
  uiLinkBattle(gIn.f, gIn.seed, false);  // the challenger is fighter "A" on both boards
}

bool loraGift(uint32_t uid, uint8_t item, const Pet& pet) {
  static uint32_t last = 0;
  static bool any = false;
  if (any && millis() - last < 20 * 60000UL) return false;
  any = true;
  last = millis();
  send(M_GIFT, uid, pet, 0, item);
  return true;
}

void loraPoll(World& w, const Pet& pet) {
  uint32_t now = millis();
  // beacons: a little random spacing so two boards don't keep talking over each other
  if (gOk && gScan && now - gLastHello > gHelloEvery) {
    send(M_HELLO, 0, pet);
    gLastHello = now;
    gHelloEvery = 2500 + random(1500);
  }
  if (gOk && gRxFlag) {
    gRxFlag = false;
    Msg m;
    size_t len = radio.getPacketLength();
    int st = len == sizeof m ? radio.readData((uint8_t*)&m, sizeof m) : RADIOLIB_ERR_PACKET_TOO_LONG;
    if (gListening) radio.startReceive();
    if (st == RADIOLIB_ERR_NONE && m.magic == LINK_MAGIC && m.from != gUid && (!m.to || m.to == gUid) &&
        m.f.species < SP_COUNT) {
      m.f.name[sizeof m.f.name - 1] = 0;
      switch (m.type) {
        case M_HELLO:
          if (gScan) notePeer(m);
          break;
        case M_CHALLENGE: {
          notePeer(m);
          gIn = m;
          gInPending = true;
          LinkPeer p;
          p.uid = m.from;
          p.f = m.f;
          p.stage = m.stage;
          p.seenMs = now;
          uiLinkChallenged(p);
          break;
        }
        case M_ACCEPT:
          if (m.from == gOutTo && m.seed == gOutSeed) {
            gOutTo = 0;
            uiLinkBattle(m.f, m.seed, true);
          }
          break;
        case M_DECLINE:
          if (m.from == gOutTo) { gOutTo = 0; uiLinkDeclined(); }
          break;
        case M_GIFT:
          if (m.item < ITEM_COUNT) uiGiftReceived(m.f.name, m.item);
          break;
      }
    }
  }
  if (gOutTo && now - gOutAt > 22000) gOutTo = 0;
  for (int i = 0; i < gPeerCount;)
    if (now - gPeers[i].seenMs > LORA_PEER_TIMEOUT) gPeers[i] = gPeers[--gPeerCount];
    else i++;
  w.peerCount = gPeerCount;
  memcpy(w.peers, gPeers, sizeof(LinkPeer) * gPeerCount);
}
