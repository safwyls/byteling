#include "link.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/queue.h>
#include <string.h>
#include "ble.h"
#include "ui.h"

namespace {

constexpr uint32_t LINK_MAGIC = 0x4C4E4B31u;  // "LNK1"
enum MsgType : uint8_t { M_HELLO = 1, M_CHALLENGE, M_ACCEPT, M_DECLINE, M_GIFT };

struct __attribute__((packed)) Msg {
  uint32_t magic;
  uint8_t type, stage, item, _pad;
  uint32_t from, to;
  uint32_t seed;
  Fighter f;
};

const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
QueueHandle_t gRx = nullptr;
uint32_t gUid = 0;
bool gOk = false, gScan = false;
uint32_t gLastHello = 0;
LinkPeer gPeers[LINK_PEERS];
int gPeerCount = 0;
// A challenge we sent (waiting for an answer) or received (waiting for the player).
uint32_t gOutTo = 0, gOutSeed = 0, gOutAt = 0;
Msg gIn;
bool gInPending = false;
uint32_t gPhoneUid = 0;  // the phone on BLE, while it's listed (challenges and gifts go to it there)

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t*, const uint8_t* data, int len) {
#else
void onRecv(const uint8_t*, const uint8_t* data, int len) {
#endif
  if (len != (int)sizeof(Msg) || !gRx) return;
  Msg m;
  memcpy(&m, data, sizeof m);
  if (m.magic != LINK_MAGIC || m.from == gUid) return;
  if (m.to && m.to != gUid) return;
  xQueueSend(gRx, &m, 0);  // runs on the WiFi task: just hand it to the main loop
}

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
  esp_now_send(BCAST, (const uint8_t*)&m, sizeof m);
}

// To the phone over BLE instead of ESP-NOW. Names are plain (nick or species), but escape anyway.
void sendPhone(const char* type, const Pet& p, uint32_t seed, uint8_t item) {
  Fighter f = me(p);
  char nm[2 * sizeof f.name + 1];
  int k = 0;
  for (const char* c = f.name; *c && k < (int)sizeof nm - 2; c++) {
    if (*c == '"' || *c == '\\') nm[k++] = '\\';
    nm[k++] = (*c >= 32 && *c < 127) ? *c : '?';
  }
  nm[k] = 0;
  char j[224];
  snprintf(j, sizeof j,
           "{\"type\":\"%s\",\"seed\":%lu,\"item\":%u,\"species\":%u,\"strength\":%u,\"effort\":%u,"
           "\"power\":%u,\"stage\":%u,\"name\":\"%s\"}",
           type, (unsigned long)seed, item, f.species, f.strength, f.effort, f.power, petSpecies(p).stage, nm);
  bleEvent("link", j);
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

uint32_t linkUid() { return gUid; }

bool linkBegin() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  gUid = ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) | ((uint32_t)mac[4] << 8) | mac[5];
  gRx = xQueueCreate(8, sizeof(Msg));
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer;
  memset(&peer, 0, sizeof peer);
  memcpy(peer.peer_addr, BCAST, 6);
  peer.channel = 0;  // whatever channel the radio is on
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  gOk = esp_now_add_peer(&peer) == ESP_OK;
  return gOk;
}

void linkScan(bool on) {
  gScan = on;
  if (on) { gPeerCount = 0; gLastHello = 0; }
}

void linkChallenge(uint32_t uid, const Pet& pet) {
  gOutTo = uid;
  gOutSeed = esp_random();
  gOutAt = millis();
  if (uid && uid == gPhoneUid) sendPhone("challenge", pet, gOutSeed, 0);
  else send(M_CHALLENGE, uid, pet, gOutSeed);
}

bool linkPhonePeer(uint32_t uid, const Fighter& f, uint8_t stage) {
  if (!uid) return false;
  gPhoneUid = uid;
  if (!gScan) return true;  // heard, but we aren't looking
  int i = 0;
  while (i < gPeerCount && gPeers[i].uid != uid) i++;
  if (i == gPeerCount) {
    if (gPeerCount == LINK_PEERS) return true;
    gPeerCount++;
  }
  gPeers[i].uid = uid;
  gPeers[i].f = f;
  gPeers[i].f.name[sizeof gPeers[i].f.name - 1] = 0;
  gPeers[i].stage = stage;
  gPeers[i].seenMs = millis();
  return true;
}

bool linkPhoneAnswer(bool accept, uint32_t seed, const Fighter& f) {
  if (!gOutTo || gOutTo != gPhoneUid || seed != gOutSeed) return false;
  gOutTo = 0;
  if (accept) uiLinkBattle(f, seed, true);  // we challenged: fighter "A" on both
  else uiLinkDeclined();
  return true;
}

void linkAnswer(bool accept, const Pet& pet) {
  if (!gInPending) return;
  gInPending = false;
  if (!accept) { send(M_DECLINE, gIn.from, pet); return; }
  send(M_ACCEPT, gIn.from, pet, gIn.seed);
  uiLinkBattle(gIn.f, gIn.seed, false);  // the challenger is fighter "A" on both boards
}

bool linkGift(uint32_t uid, uint8_t item, const Pet& pet) {
  // Gifts are free to give, one every 20 minutes, so friends can always help each other
  // out without it becoming an endless supply of pills.
  static uint32_t last = 0;
  static bool any = false;
  if (any && millis() - last < 20 * 60000UL) return false;
  any = true;
  last = millis();
  if (uid && uid == gPhoneUid) sendPhone("gift", pet, 0, item);
  else send(M_GIFT, uid, pet, 0, item);
  return true;
}

void linkPoll(World& w, const Pet& pet) {
  uint32_t now = millis();
  if (gOk && gScan && now - gLastHello > 1000) {
    send(M_HELLO, 0, pet);
    gLastHello = now;
  }
  Msg m;
  while (gRx && xQueueReceive(gRx, &m, 0) == pdTRUE) {
    m.f.name[sizeof m.f.name - 1] = 0;
    if (m.f.species >= SP_COUNT) continue;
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
        uiLinkChallenged(p);  // the UI answers through hostLinkAnswer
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
  if (gOutTo && now - gOutAt > 16000) gOutTo = 0;  // the UI has its own timeout
  // Forget peers we haven't heard from in a while.
  for (int i = 0; i < gPeerCount;)
    if (now - gPeers[i].seenMs > 6000) gPeers[i] = gPeers[--gPeerCount];
    else i++;
  w.peerCount = gPeerCount;
  memcpy(w.peers, gPeers, sizeof gPeers);
}
