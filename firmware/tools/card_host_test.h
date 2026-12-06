// Desktop stand-ins for card.cpp's ESP-IDF/Arduino calls (tools/card_test.cpp).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <sys/statvfs.h>
#define RTC_DATA_ATTR
#define HIGH 1
#define OUTPUT 1
#define ESP_OK 0
#define ESP_MAC_WIFI_STA 0
typedef int esp_err_t;
extern uint32_t hostTestMs;
inline uint32_t millis() { return hostTestMs; }
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
struct HostSerial {
  template <typename... A> void printf(const char* f, A... a) { ::printf(f, a...); }
  void println(const char* s) { ::puts(s); }
};
static HostSerial Serial;
bool hostTestMount();
inline void esp_read_mac(uint8_t* m, int) { const uint8_t mac[6] = {1, 2, 0xa1, 0xb2, 0xc3, 0xd4}; for (int i = 0; i < 6; i++) m[i] = mac[i]; }
inline esp_err_t esp_vfs_fat_info(const char* p, uint64_t* t, uint64_t* f) {
  struct statvfs s;
  if (statvfs(p, &s)) return -1;
  *t = (uint64_t)s.f_blocks * s.f_frsize;
  *f = (uint64_t)s.f_bavail * s.f_frsize;
  return ESP_OK;
}
