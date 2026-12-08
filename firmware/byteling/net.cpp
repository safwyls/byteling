#include "net.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <sys/time.h>
#include <freertos/semphr.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "config.h"
#include "link.h"

#ifndef RADIO_ON_DEMAND
#define RADIO_ON_DEMAND 0
#endif

namespace {

struct NetShared {
  uint8_t wifi = NET_OFF;
  bool timeOk = false;
  bool haveTz = false;
  int32_t tz = 0;
  int weatherCode = -1;
  float tempC = 0;
  bool isDay = true;
  char place[24] = "";
  char ip[16] = "";
  char apName[24] = "";
  char host[16] = "";    // this board's own name on the network, "byteling-3f2a" (from its MAC)
  uint8_t apState = 0;
  char err[40] = "";     // why the last try to join failed
};
NetShared gNet;
SemaphoreHandle_t gLock;

volatile bool reqSync = false, reqReconnect = false, reqAp = false, reqStop = false;
char* gHook = nullptr;  // pending webhook body (PSRAM), owned by the net task once queued
SemaphoreHandle_t gHookLock;
TaskHandle_t gTask = nullptr;
DNSServer gDns;
bool gAp = false;
uint32_t gApUntil = 0;
float gLat = 0, gLon = 0;

// RADIO_ON_DEMAND: the radio is switched off whenever nothing needs it (see config.h).
volatile bool gRadioWant = false;   // main loop: something on the board needs it now
bool gRadioOn = true;               // netBegin starts it
uint32_t gRadioSince = 0, gIdleSince = 0;
uint32_t gWindowFrom = 0;           // a sync window (clock, weather, webhook) began
uint32_t gWindowRetryAt = 0;        // a window that couldn't get online: not again before this

// Has to be set after the interface has started, and again after a mode change.
void applyTxPower(const char* why) {
  delay(100);
  bool ok = WiFi.setTxPower(WIFI_TX_POWER);
  Serial.printf("net: tx power %s (%s): %d quarter-dBm%s\n", why, ok ? "set" : "NOT set", (int)WiFi.getTxPower(),
                ok ? "" : " - setTxPower failed");
}

// The reason the station last dropped or was turned away, from the WiFi driver's events.
volatile uint8_t gReason = 0;

void onWifiEvent(arduino_event_id_t ev, arduino_event_info_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) gReason = info.wifi_sta_disconnected.reason;
}

void setErr(const char* e) {
  xSemaphoreTake(gLock, portMAX_DELAY);
  strncpy(gNet.err, e, sizeof gNet.err - 1);
  gNet.err[sizeof gNet.err - 1] = 0;
  xSemaphoreGive(gLock);
}

// What a failed join comes down to, in words (the codes are the driver's wifi_err_reason_t).
void explainFailure() {
  char b[40];
  uint8_t r = gReason;
  const char* what;
  switch (r) {
    case 0: what = "no answer from the network"; break;
    case WIFI_REASON_NO_AP_FOUND: what = "network not found (2.4 GHz only)"; break;
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: what = "its security type isn't supported"; break;
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: what = "signal too weak"; break;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: what = "wrong password?"; break;
    case WIFI_REASON_BEACON_TIMEOUT: what = "lost the signal"; break;
    default: what = nullptr;
  }
  if (what) snprintf(b, sizeof b, "%s", what);
  else snprintf(b, sizeof b, "turned away (reason %u)", r);
  size_t freeKb = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10;
  if (freeKb < 24) {
    size_t k = strlen(b);
    snprintf(b + k, sizeof b - k, ", RAM %uK", (unsigned)freeKb);
  }
  setErr(b);
  Serial.printf("net: couldn't join %s: %s (reason %u, %u KB free)\n", gSettings.ssid, b, r, (unsigned)freeKb);
}

void setState(uint8_t w) {
  xSemaphoreTake(gLock, portMAX_DELAY);
  gNet.wifi = w;
  xSemaphoreGive(gLock);
}

// Finds `"key":` at or after `from` and parses the number after it.
bool jsonNum(const char* s, const char* key, double& out) {
  char pat[40];
  snprintf(pat, sizeof pat, "\"%s\":", key);
  const char* p = strstr(s, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ') p++;
  char* end;
  out = strtod(p, &end);
  return end != p;
}

bool jsonStr(const char* s, const char* key, char* out, size_t n) {
  char pat[40];
  snprintf(pat, sizeof pat, "\"%s\":\"", key);
  const char* p = strstr(s, pat);
  if (!p) return false;
  p += strlen(pat);
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
  out[i] = 0;
  return true;
}

// ---- clock ----
// NTP is the main source. If it hasn't answered (blocked on the network, or not yet), the
// Date header of any HTTP reply we get sets the clock instead, to within a second or so.
volatile bool gNtpOk = false;
void onNtp(struct timeval*) {
  gNtpOk = true;
  Serial.println("net: clock set from NTP");
}

// days since 1970-01-01 for a civil date (Howard Hinnant's algorithm)
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

// "Sun, 29 Nov 2026 22:01:05 GMT" -> unix time, or 0
int64_t parseHttpDate(const char* s) {
  static const char* M = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = "";
  int d, y, hh, mm, ss;
  const char* c = strchr(s, ',');
  if (!c || sscanf(c + 1, " %d %3s %d %d:%d:%d", &d, mon, &y, &hh, &mm, &ss) != 6) return 0;
  const char* p = strstr(M, mon);
  if (!p || strlen(mon) != 3) return 0;
  unsigned m = (unsigned)((p - M) / 3 + 1);
  return daysFromCivil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss;
}

void clockFromHttp(const String& date) {
  if (gNtpOk || !date.length()) return;
  int64_t t = parseHttpDate(date.c_str());
  if (t < 1700000000) return;
  int64_t now = time(nullptr);
  if (llabs(now - t) <= 2) return;
  struct timeval tv = {(time_t)t, 0};
  settimeofday(&tv, nullptr);
  Serial.printf("net: clock set from HTTP Date (%s); NTP hasn't answered\n", date.c_str());
}

// GET a URL into `body` (http or https). Returns the HTTP status (or a negative error).
int httpGet(const char* url, String& body) {
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure tls;
  bool https = strncmp(url, "https:", 6) == 0;
  if (https) tls.setInsecure();  // public data only; no secrets go over this
  http.setTimeout(8000);
  http.setConnectTimeout(6000);
  if (!(https ? http.begin(tls, url) : http.begin(plain, url))) return -100;
  const char* keep[] = {"Date"};
  http.collectHeaders(keep, 1);
  int code = http.GET();
  if (code > 0) {
    clockFromHttp(http.header("Date"));
    body = http.getString();
  }
  http.end();
  return code;
}

void geolocate() {
  String body;
  // ip-api's free tier is plain HTTP only. It gives a rough location from the public IP.
  if (httpGet("http://ip-api.com/json/?fields=status,lat,lon,city,offset", body) != 200) return;
  double lat, lon, off;
  if (!jsonNum(body.c_str(), "lat", lat) || !jsonNum(body.c_str(), "lon", lon)) return;
  gLat = (float)lat;
  gLon = (float)lon;
  char city[24] = "";
  jsonStr(body.c_str(), "city", city, sizeof city);
  xSemaphoreTake(gLock, portMAX_DELAY);
  strncpy(gNet.place, city, sizeof gNet.place - 1);
  if (jsonNum(body.c_str(), "offset", off) && !gNet.haveTz) { gNet.tz = (int32_t)off; gNet.haveTz = true; }
  xSemaphoreGive(gLock);
  Serial.printf("net: located %s (%.2f, %.2f)\n", city, lat, lon);
}

bool fetchWeather() {
  if (gLat == 0 && gLon == 0) return false;
  char url[220];
  const char* fmt = "%s://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
                    "&current=temperature_2m,weather_code,is_day&timezone=auto";
  String body;
  snprintf(url, sizeof url, fmt, "http", gLat, gLon);
  int code = httpGet(url, body);
  if (code != 200) {
    snprintf(url, sizeof url, fmt, "https", gLat, gLon);
    code = httpGet(url, body);
  }
  if (code != 200) { Serial.printf("net: weather HTTP %d\n", code); return false; }
  const char* s = body.c_str();
  const char* cur = strstr(s, "\"current\":{");
  if (!cur) return false;
  double t, wc, day, off;
  if (!jsonNum(cur, "temperature_2m", t) || !jsonNum(cur, "weather_code", wc)) return false;
  xSemaphoreTake(gLock, portMAX_DELAY);
  gNet.tempC = (float)t;
  gNet.weatherCode = (int)wc;
  if (jsonNum(cur, "is_day", day)) gNet.isDay = day != 0;
  if (jsonNum(s, "utc_offset_seconds", off)) { gNet.tz = (int32_t)off; gNet.haveTz = true; }
  xSemaphoreGive(gLock);
  Serial.printf("net: weather %d, %.1f C\n", (int)wc, t);
  return true;
}

void postHook(const char* body) {
  if (!gSettings.webhook[0]) return;
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure tls;
  bool https = strncmp(gSettings.webhook, "https:", 6) == 0;
  if (https) tls.setInsecure();
  http.setTimeout(6000);
  if (!(https ? http.begin(tls, gSettings.webhook) : http.begin(plain, gSettings.webhook))) return;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST((uint8_t*)body, strlen(body));
  http.end();
  Serial.printf("net: webhook %d\n", code);
}

void startAp() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[24];
  // Upper case, so it reads the same as on the screen (the font has no lower case).
  snprintf(name, sizeof name, "BYTELING-%02X%02X", mac[4], mac[5]);
  bool ok = WiFi.mode(WIFI_AP_STA) && WiFi.softAP(name);  // open: it only carries the setup page
  if (!ok) {
    Serial.println("net: softAP failed, retrying on channel 1");
    WiFi.softAPdisconnect(true);
    delay(300);
    ok = WiFi.mode(WIFI_AP_STA) && WiFi.softAP(name, nullptr, 1);
  }
  if (!ok) {
    Serial.printf("net: couldn't start the setup AP (internal heap free %u)\n", (unsigned)ESP.getFreeHeap());
    xSemaphoreTake(gLock, portMAX_DELAY);
    gNet.apState = 3;
    xSemaphoreGive(gLock);
    return;
  }
  applyTxPower("setup AP");
  gDns.start(53, "*", WiFi.softAPIP());
  gAp = true;
  gApUntil = millis() + 10 * 60 * 1000;
  xSemaphoreTake(gLock, portMAX_DELAY);
  strncpy(gNet.apName, name, sizeof gNet.apName - 1);
  gNet.apState = 2;
  if (gNet.wifi != NET_ONLINE) gNet.wifi = NET_SETUP_AP;
  xSemaphoreGive(gLock);
  wifi_config_t cfg;
  uint8_t ch = 0;
  if (esp_wifi_get_config(WIFI_IF_AP, &cfg) == ESP_OK) ch = cfg.ap.channel;
  Serial.printf("net: setup AP %s up at %s, channel %u\n", name, WiFi.softAPIP().toString().c_str(), ch);
}

void stopAp() {
  gDns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  gAp = false;
  xSemaphoreTake(gLock, portMAX_DELAY);
  gNet.apName[0] = 0;
  gNet.apState = 0;
  if (gNet.wifi == NET_SETUP_AP) gNet.wifi = NET_OFF;
  xSemaphoreGive(gLock);
}

void netTask(void*) {
  enum { IDLE, CONNECTING, ONLINE, FAILED } st = IDLE;
  uint32_t since = 0, nextWeather = 0, retryAt = 0;
  bool ntpStarted = false, located = false, mdns = false;
  char inst[16] = "";   // the mDNS instance name in use
  for (;;) {
    uint32_t now = millis();
    if (reqStop) { vTaskDelay(1000); continue; }
#if RADIO_ON_DEMAND
    {
      // With a network saved, a window opens for the clock (until it's valid), the weather (every
      // 30 min), a webhook waiting to go, or a sync or new network asked for. Everything else that
      // needs the radio is in gRadioWant (main loop) or is the setup access point.
      if (reqSync || reqReconnect) { nextWeather = now; gWindowRetryAt = now; }
      bool creds = gSettings.ssid[0] != 0;
      bool needNet = creds && (!gNet.timeOk || (int32_t)(now - nextWeather) >= 0 || gHook != nullptr) &&
                     (int32_t)(now - gWindowRetryAt) >= 0;
      bool want = gRadioWant || gAp || reqAp || needNet || reqSync || reqReconnect;
      if (want) gIdleSince = now;
      if (needNet && !gWindowFrom) gWindowFrom = now;
      if (!needNet) gWindowFrom = 0;
      // A window that hasn't got what it came for in 60 s (no network, no NTP) waits 10 min.
      if (needNet && gWindowFrom && now - gWindowFrom > 60000) {
        Serial.println("net: sync window gave up; next try in 10 min");
        gWindowRetryAt = now + 10 * 60000UL;
        gWindowFrom = 0;
        if (gHook) {   // the webhook waits for the next window
          xSemaphoreTake(gHookLock, portMAX_DELAY);
          free(gHook);
          gHook = nullptr;
          xSemaphoreGive(gHookLock);
        }
      }
      // Off and on with esp_wifi_stop/start: the radio stops, but the driver keeps its memory.
      // (WiFi.mode(WIFI_OFF) frees it and has to allocate it all again, which on the C6's
      // fragmented heap may not succeed.) Arduino still thinks Wi-Fi is started, which it is again
      // before anything here asks it for anything.
      if (!gRadioOn && want) {
        esp_wifi_start();
        WiFi.setSleep(true);
        applyTxPower("radio on");
        linkRadioUp();
        gRadioOn = true;
        gRadioSince = now;
        st = IDLE;
        retryAt = 0;
        Serial.printf("net: radio on (%s)\n", gRadioWant ? "in use" : gAp || reqAp ? "setup" : "sync");
      } else if (gRadioOn && !want && now - gIdleSince > 5000 && now - gRadioSince > 8000) {
        if (mdns) { MDNS.end(); mdns = false; }
        linkRadioDown();
        esp_wifi_disconnect();
        esp_wifi_stop();
        gRadioOn = false;
        st = IDLE;
        xSemaphoreTake(gLock, portMAX_DELAY);
        if (gNet.wifi == NET_CONNECTING) gNet.wifi = creds ? NET_FAILED : NET_OFF;
        xSemaphoreGive(gLock);
        Serial.println("net: radio off");
      }
      if (!gRadioOn) { reqSync = false; vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    }
#endif
    if (reqAp) { reqAp = false; if (!gAp) startAp(); else gApUntil = now + 10 * 60 * 1000; }
    if (gAp) {
      gDns.processNextRequest();
      if ((int32_t)(now - gApUntil) > 0 && st == ONLINE) stopAp();
      if ((int32_t)(now - gApUntil) > 0 && st != ONLINE) gApUntil = now + 60000;  // keep it up until WiFi works
    }
    if (reqReconnect) {
      reqReconnect = false;
      WiFi.disconnect(false, false);
      st = IDLE;
      retryAt = 0;
    }
    bool haveCreds = gSettings.ssid[0] != 0;
    switch (st) {
      case IDLE:
        if (!haveCreds) { if (!gAp) setState(NET_OFF); setErr(""); break; }
        if ((int32_t)(now - retryAt) < 0) break;
        gReason = 0;
        WiFi.setHostname(gNet.host);
        WiFi.begin(gSettings.ssid, gSettings.pass);
        applyTxPower("joining");
        st = CONNECTING;
        since = now;
        if (!gAp) setState(NET_CONNECTING);
        break;
      case CONNECTING:
        if (WiFi.status() == WL_CONNECTED) {
          st = ONLINE;
          xSemaphoreTake(gLock, portMAX_DELAY);
          gNet.wifi = NET_ONLINE;
          gNet.err[0] = 0;
          strncpy(gNet.ip, WiFi.localIP().toString().c_str(), sizeof gNet.ip - 1);
          xSemaphoreGive(gLock);
          Serial.printf("net: online at %s\n", gNet.ip);
          if (!ntpStarted) { configTime(0, 0, "pool.ntp.org", "time.google.com"); ntpStarted = true; }
          // Each board has its own name: with one shared name, every Byteling on the network fights
          // over it, and the loser's new name (byteling-2) is shown nowhere.
          if (!mdns) {
            mdns = MDNS.begin(gNet.host);
            if (mdns) { inst[0] = 0; MDNS.addService("http", "tcp", 80); }
          }
          nextWeather = now;
          if (gAp) gApUntil = now + 60000;  // let the phone see it worked, then close the AP
        } else if (now - since > 20000) {
          st = FAILED;
          explainFailure();
          WiFi.disconnect(false, false);
          setState(gAp ? NET_SETUP_AP : NET_FAILED);
          retryAt = now + 60000;
          Serial.println("net: WiFi connect failed");
        }
        break;
      case FAILED:
        if ((int32_t)(now - retryAt) >= 0 || reqSync) { st = IDLE; retryAt = 0; }
        break;
      case ONLINE:
        if (WiFi.status() != WL_CONNECTED) {
          st = IDLE;
          retryAt = now + 5000;
          xSemaphoreTake(gLock, portMAX_DELAY);
          gNet.ip[0] = 0;
          gNet.wifi = gAp ? NET_SETUP_AP : NET_CONNECTING;
          xSemaphoreGive(gLock);
          break;
        }
        if (mdns) {   // the pet's nickname is what a browser listing the network's devices shows
          char want[sizeof inst];
          snprintf(want, sizeof want, "%s", gSettings.nick[0] ? gSettings.nick : gNet.host);
          if (strcmp(want, inst)) { strcpy(inst, want); MDNS.setInstanceName(inst); }
        }
        if (!gNet.timeOk && time(nullptr) > 1700000000) {
          xSemaphoreTake(gLock, portMAX_DELAY);
          gNet.timeOk = true;
          xSemaphoreGive(gLock);
          Serial.printf("net: clock valid (%s)\n", gNtpOk ? "NTP" : "HTTP Date");
        }
        if (reqSync) {
          reqSync = false;
          configTime(0, 0, "pool.ntp.org", "time.google.com");
          nextWeather = now;
        }
        if ((int32_t)(now - nextWeather) >= 0) {
          if (gSettings.lat != 0 || gSettings.lon != 0) { gLat = gSettings.lat; gLon = gSettings.lon; located = true; }
          if (!located) { geolocate(); located = gLat != 0 || gLon != 0; }
          nextWeather = now + (fetchWeather() ? 30 * 60000 : 5 * 60000);
        }
        if (gHook) {
          xSemaphoreTake(gHookLock, portMAX_DELAY);
          char* body = gHook;
          gHook = nullptr;
          xSemaphoreGive(gHookLock);
          postHook(body);
          free(body);
        }
        break;
    }
    if (st != ONLINE && reqSync) reqSync = false;
    vTaskDelay(pdMS_TO_TICKS(gAp ? 10 : 50));
  }
}

}  // namespace

void netBegin() {
  gLock = xSemaphoreCreateMutex();
  gHookLock = xSemaphoreCreateMutex();
  // WiFi stays in STA mode even without a network: ESP-NOW (the link battles) needs it.
  sntp_set_time_sync_notification_cb(onNtp);
  WiFi.persistent(false);
  WiFi.onEvent(onWifiEvent);
  WiFi.mode(WIFI_STA);
  uint8_t mac[6];
  WiFi.macAddress(mac);   // the same two bytes as the setup network's BYTELING-XXXX
  snprintf(gNet.host, sizeof gNet.host, "byteling-%02x%02x", mac[4], mac[5]);
  WiFi.setSleep(true);  // modem sleep between beacons; needed anyway with BLE running
  applyTxPower("start");
  gRadioOn = true;
  gRadioSince = gIdleSince = millis();
  xTaskCreatePinnedToCore(netTask, "net", 8192, nullptr, 1, &gTask, 0);
}

void netPoll(World& w) {
  if (!gLock) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  w.wifi = gNet.wifi;
  w.timeOk = gNet.timeOk;
  if (gNet.haveTz) w.tz = gNet.tz;  // else the caller keeps what it had (manual or last known)
  w.weatherCode = gNet.weatherCode;
  w.tempC = gNet.tempC;
  w.isDay = gNet.isDay;
  strncpy(w.place, gNet.place, sizeof w.place);
  strncpy(w.ip, gNet.ip, sizeof w.ip);
  strncpy(w.apName, gNet.apName, sizeof w.apName);
  strncpy(w.host, gNet.host, sizeof w.host);
  strncpy(w.netErr, gNet.err, sizeof w.netErr);
  w.apState = gNet.apState;
  xSemaphoreGive(gLock);
}

void netSync() { reqSync = true; }
void netReconnect() { reqReconnect = true; }
void netSetupAp() {
  if (gLock) {
    xSemaphoreTake(gLock, portMAX_DELAY);
    if (gNet.apState != 2) gNet.apState = 1;  // starting
    xSemaphoreGive(gLock);
  }
  reqAp = true;
}
bool netApActive() { return gAp; }
bool netHaveTz() { return gNet.haveTz; }

// The phone app's clock and weather: only used while this board has none of its own.
void netPhoneTime(uint32_t t, int32_t tz) {
  if (!gLock) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool use = !gNet.timeOk;
  if (!gNet.haveTz) { gNet.tz = tz; gNet.haveTz = true; }
  xSemaphoreGive(gLock);
  if (!use) return;
  struct timeval tv = {(time_t)t, 0};
  settimeofday(&tv, nullptr);
  Serial.println("net: clock set from the phone app");
}

void netPhoneWeather(int code, float tempC, bool isDay, const char* place) {
  if (!gLock) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  if (gNet.wifi != NET_ONLINE) {
    gNet.weatherCode = code;
    gNet.tempC = tempC;
    gNet.isDay = isDay;
    if (place && *place) { strncpy(gNet.place, place, sizeof gNet.place - 1); gNet.place[sizeof gNet.place - 1] = 0; }
  }
  xSemaphoreGive(gLock);
}

void netWebhook(const char* json) {
  if (!gSettings.webhook[0] || !gHookLock) return;
  size_t n = strlen(json) + 1;
  char* copy = (char*)malloc(n);
  if (!copy) return;
  memcpy(copy, json, n);
  xSemaphoreTake(gHookLock, portMAX_DELAY);
  free(gHook);  // only the newest state matters
  gHook = copy;
  xSemaphoreGive(gHookLock);
}

void netRadioWant(bool want) { gRadioWant = want; }
bool netRadioOn() { return gRadioOn; }

void netShutdown() {
  reqStop = true;
  delay(60);
  if (!gRadioOn) return;   // already stopped (RADIO_ON_DEMAND): nothing on the air
  if (gAp) { gDns.stop(); WiFi.softAPdisconnect(true); }
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
}
