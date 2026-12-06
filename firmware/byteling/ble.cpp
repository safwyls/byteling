#include "ble.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <esp_heap_caps.h>
#include "mem.h"
#include <freertos/queue.h>
#include <string.h>
#include "api.h"

namespace {
uint32_t gLastCmd = 0;   // when the phone last sent a command

constexpr int LINE_LEN = 256;   // libput lines (128 bytes of base64) fit one 247-byte MTU write
struct Line { char s[LINE_LEN]; };

QueueHandle_t gLines = nullptr;
BLEServer* gServer = nullptr;
BLECharacteristic* gOut = nullptr;
BLECharacteristic* gState = nullptr;
volatile bool gConnected = false, gJustConnected = false;
bool gUp = false;
uint32_t gLastPush = 0;
uint32_t gLastHash = 0;
char* gBuf = nullptr;   // 3 KB reply buffer (PSRAM)
char* gMsg = nullptr;   // wrapped message

class ServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { gConnected = true; gJustConnected = true; gLastCmd = millis() | 1; }
  void onDisconnect(BLEServer* s) override {
    gConnected = false;
    s->startAdvertising();
  }
};

// Runs on the BLE host task: only queue the lines; the main loop runs them.
class CmdCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    const char* p = v.c_str();
    while (*p) {
      Line l;
      int n = 0;
      while (*p && *p != '\n' && n < LINE_LEN - 1) l.s[n++] = *p++;
      l.s[n] = 0;
      while (n && l.s[n - 1] == '\r') l.s[--n] = 0;
      while (*p && *p != '\n') p++;  // overlong: drop the rest
      while (*p == '\n' || *p == '\r') p++;
      if (n && gLines) xQueueSend(gLines, &l, 0);
    }
  }
};

// Sends one JSON message as MTU-sized notifications, ending with '\n'.
void sendMsg(const char* re, const char* data, size_t len) {
  if (!gConnected || !gMsg) return;
  int n = snprintf(gMsg, 3300, "{\"re\":\"%s\",\"data\":%.*s}\n", re, (int)len, data);
  if (n <= 0) return;
  if (n >= 3300) n = 3299;
  uint16_t mtu = gServer->getPeerMTU(gServer->getConnId());
  int chunk = (mtu > 23 ? mtu : 23) - 3;
  for (int off = 0; off < n; off += chunk) {
    int k = n - off < chunk ? n - off : chunk;
    gOut->setValue((uint8_t*)gMsg + off, k);
    gOut->notify();
    if (n > chunk) delay(4);  // let the stack drain between pieces
  }
}

}  // namespace

bool bleBegin() {
  size_t freeInt = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (freeInt < 50000) {
    Serial.printf("ble: only %u bytes of internal RAM, running without BLE\n", (unsigned)freeInt);
    return false;
  }
  gBuf = (char*)bigAlloc(3072);
  gMsg = (char*)bigAlloc(3300);
  gLines = xQueueCreate(8, sizeof(Line));
  if (!gBuf || !gMsg || !gLines) return false;
  if (!BLEDevice::init("Byteling")) return false;
  BLEDevice::setMTU(247);
  gServer = BLEDevice::createServer();
  gServer->setCallbacks(new ServerCb());
  BLEService* svc = gServer->createService(BLE_SERVICE_UUID);
  BLECharacteristic* cmd =
      svc->createCharacteristic(BLE_CMD_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  cmd->setCallbacks(new CmdCb());
  gOut = svc->createCharacteristic(BLE_OUT_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  gState = svc->createCharacteristic(BLE_STATE_UUID, BLECharacteristic::PROPERTY_READ);
  svc->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(BLE_SERVICE_UUID);
  adv->setScanResponse(true);
  adv->setMinInterval(480);
  adv->setMaxInterval(800);
  BLEDevice::startAdvertising();
  gUp = true;
  Serial.printf("ble: advertising as Byteling, internal heap free %u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

bool bleConnected() { return gUp && gConnected; }
bool bleRecentlyUsed(uint32_t ms) { return gUp && gConnected && gLastCmd && millis() - gLastCmd < ms; }

void blePoll() {
  if (!gUp) return;
  uint32_t now = millis();
  Line l;
  for (int i = 0; i < 4 && xQueueReceive(gLines, &l, 0) == pdTRUE; i++) {
    char re[12] = "";
    int j = 0;
    while (l.s[j] && l.s[j] != ' ' && j < 11) { re[j] = l.s[j]; j++; }
    re[j] = 0;
    gLastCmd = now ? now : 1;
    int n = apiCommand(l.s, gBuf, 3072);
    sendMsg(re, gBuf, n);
    gLastHash = 0;  // a command usually changes something: push the new state next
  }
  if (now - gLastPush < 2000 && !gJustConnected && gLastHash) return;
  int n = apiState(gBuf, 3072);
  // Hash everything but the clock to decide whether anything changed.
  const char* t = strstr(gBuf, "\"time\":");
  const char* te = t ? strchr(t, ',') : nullptr;
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++) {
    const char* c = gBuf + i;
    if (t && te && c >= t && c < te) continue;
    h = (h ^ (uint8_t)*c) * 16777619u;
  }
  gState->setValue((uint8_t*)gBuf, n);
  if (gConnected && (h != gLastHash || gJustConnected)) {
    sendMsg("state", gBuf, n);
    gJustConnected = false;
  }
  gLastHash = h ? h : 1;
  gLastPush = now;
}

void bleAnnounceSleep() {
  if (!bleConnected()) return;
  sendMsg("sleep", "{}", 2);
  delay(150);
}

void bleEvent(const char* re, const char* json) {
  if (bleConnected()) sendMsg(re, json, strlen(json));
}

void bleShutdown() {
  if (!gUp) return;
  BLEDevice::deinit(false);
  gUp = false;
}
