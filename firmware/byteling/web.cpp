#include "web.h"
#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "mem.h"
#include <string.h>
#include "api.h"
#include "card.h"
#include "net.h"
#include "species.h"
#include "sprites.h"
#include "sprstore.h"
#include "web_page.h"

namespace {

WebServer gServer(80);
char* gBuf = nullptr;                 // reply buffer (PSRAM if there is any)
constexpr size_t BUF = 4096;
bool gUpOk = false;                   // an upload is being stored (sprstore.cpp)
uint32_t gLastUse = 0;

void json(int code, const char* body) {
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.send(code, "application/json", body);
}

void err(int code, const char* msg) {
  snprintf(gBuf, BUF, "{\"ok\":false,\"err\":\"%s\"}", msg);
  json(code, gBuf);
}

void touch() { gLastUse = millis(); }

void handleCmd() {
  touch();
  String body = gServer.arg("plain");
  if (body.length() > 2000) { err(413, "too long"); return; }
  int n = 0;
  const char* p = body.c_str();
  char line[300];
  bool any = false;
  while (*p) {
    size_t k = 0;
    while (*p && *p != '\n' && k + 1 < sizeof line) line[k++] = *p++;
    line[k] = 0;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
    if (!k) continue;
    n = apiCommand(line, gBuf, BUF);
    any = true;
  }
  if (!any) { err(400, "no command"); return; }
  (void)n;
  json(200, gBuf);
}

bool customExists(const char* name) { return storeHas(name); }

// The upload passes if it parses and fits what draws that sheet.
const char* checkSheet(const char* name, const uint8_t* data, size_t len) {
  Sheet s;
  if (!sprParse(data, len, s)) return "not a valid .spr file";
  return sprWhyNot(name, s);
}

// The sheet list is longer than gBuf (41 sheets on the AMOLED-1.8), so it goes out a sheet at a time.
void handleSprites() {
  touch();
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.setContentLength(CONTENT_LENGTH_UNKNOWN);
  gServer.send(200, "application/json", "");
  char e[256];
  gServer.sendContent("{\"sheets\":[");
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++) {
    const BuiltinSheet& b = BUILTIN_SHEETS[i];
    const char* label = b.name;
    char tinted[32];
    for (int s = 0; s < SP_COUNT; s++)
      if (!strcmp(SPECIES[s].sheet, b.name)) {
        label = SPECIES[s].name;
        if (const char* t = speciesTintName(s)) {   // "GLYTCH (AURORA)"
          snprintf(tinted, sizeof tinted, "%s (%s)", SPECIES[s].name, t);
          for (char* c = tinted; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
          label = tinted;
        }
      }
    if (!strcmp(b.name, "bg_dawn")) label = "SCENE: DAWN";
    if (!strcmp(b.name, "bg_day")) label = "SCENE: DAY";
    if (!strcmp(b.name, "bg_dusk")) label = "SCENE: DUSK";
    if (!strcmp(b.name, "bg_night")) label = "SCENE: NIGHT";
    if (!strcmp(b.name, "icons36")) label = "ICONS: BARS (36 PX)";     // the AMOLED-1.8 build's extra sizes
    if (!strcmp(b.name, "icons48")) label = "ICONS: MENU TILES (48 PX)";
    if (!strcmp(b.name, "items48")) label = "ITEMS: MENU TILES (48 PX)";
    // Only an uploaded sheet needs loading to see whether it's in use; the rest are built in.
    // (Looking up every sheet would churn the sprite cache, which holds 24.)
    bool custom = customExists(b.name);
    Sheet cur;
    if (custom) cur = sheetGet(b.name);
    else { cur.w = b.w; cur.n = b.n; }
    snprintf(e, sizeof e,
             "%s{\"name\":\"%s\",\"label\":\"%s\",\"w\":%u,\"h\":%u,\"n\":%u,\"custom\":%d,\"inUse\":%d,\"curW\":%u,\"curN\":%u}",
             i ? "," : "", b.name, label, b.w, b.h, b.n, custom ? 1 : 0, cur.custom ? 1 : 0, cur.w, cur.n);
    gServer.sendContent(e);
  }
  snprintf(e, sizeof e, "],\"fsFree\":%u}", (unsigned)storeFree());
  gServer.sendContent(e);
  gServer.sendContent("");   // end of the chunked reply
}

void handleSheet() {
  touch();
  String name = gServer.arg("name");
  if (!sprNameOk(name.c_str()) || !builtinFrameCount(name.c_str())) { err(404, "no such sheet"); return; }
  const Sheet& s = sheetGet(name.c_str());
  size_t px = (size_t)s.w * s.h * s.n * 2;
  uint8_t hdr[8] = {'B', 'S', 'P', 'R', 1, s.w, s.h, s.n};
  gServer.setContentLength(8 + px);
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.send(200, "application/octet-stream", "");
  gServer.sendContent((const char*)hdr, 8);
  if (s.px) {
    const char* p = (const char*)s.px;
    for (size_t off = 0; off < px; off += 4096) gServer.sendContent(p + off, px - off < 4096 ? px - off : 4096);
    return;
  }
  // A built-in sheet is stored packed: unpack it to RGB565 a piece at a time.
  uint16_t buf[256];
  int k = 0;
  for (int f = 0; f < s.n; f++) {
    FrameReader fr(s, f);
    for (int y = 0; y < s.h; y++)
      for (int x = 0; x < s.w; x++) {
        buf[k++] = fr.at(x, y);
        if (k == 256) { gServer.sendContent((const char*)buf, sizeof buf); k = 0; }
      }
  }
  if (k) gServer.sendContent((const char*)buf, k * 2);
}

void handleUploadData() {
  HTTPUpload& u = gServer.upload();
  if (u.status == UPLOAD_FILE_START) {
    String name = gServer.arg("name");
    gUpOk = sprNameOk(name.c_str()) && builtinFrameCount(name.c_str()) && storeWriteBegin(name.c_str());
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (gUpOk) storeWrite(u.buf, u.currentSize);
  }
}

void handleUploadDone() {
  touch();
  String name = gServer.arg("name");
  if (!sprNameOk(name.c_str()) || !builtinFrameCount(name.c_str())) { err(400, "unknown sheet name"); return; }
  if (!gUpOk) { err(500, "sprite storage isn't available"); return; }
  gUpOk = false;
  const char* why = nullptr;
  int code = storeWriteEnd(checkSheet, &why);
  if (code != 200) { err(code, why); return; }
  json(200, "{\"ok\":true}");
}

void handleDelete() {
  touch();
  String name = gServer.arg("name");
  if (!sprNameOk(name.c_str())) { err(400, "bad name"); return; }
  storeDelete(name.c_str());
  sheetForget(name.c_str());
  json(200, "{\"ok\":true}");
}

// The card, for the phone app on the same network (faster than BLE for big files).
void handleCardFile() {
  touch();
  FILE* f = (FILE*)cardOpen(gServer.arg("path").c_str(), "rb");
  if (!f) { err(404, "no such file"); return; }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  gServer.setContentLength(sz);
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.send(200, "application/octet-stream", "");
  char* b = (char*)malloc(2048);
  size_t k;
  while (b && (k = fread(b, 1, 2048, f)) > 0) gServer.sendContent(b, k);
  free(b);
  fclose(f);
}

bool gLibOk = false;
void handleLibData() {
  HTTPUpload& u = gServer.upload();
  if (u.status == UPLOAD_FILE_START) {
    gLibOk = cardLibUploadBegin(gServer.arg("sheet").c_str(), gServer.arg("label").c_str());
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (gLibOk) cardLibUploadWrite(u.buf, u.currentSize);
  }
}
void handleLibDone() {
  touch();
  if (!gLibOk) { err(400, "no card, or a bad sheet or label"); return; }
  gLibOk = false;
  if (const char* why = cardLibUploadEnd()) { err(400, why); return; }
  json(200, "{\"ok\":true}");
}

void handlePage() {
  touch();
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.send_P(200, "text/html", WEB_PAGE);
}

void handleNotFound() {
  if (netApActive()) {  // captive portal: send every stray request (phone OS checks) to the page
    gServer.sendHeader("Location", "http://192.168.4.1/", true);
    gServer.send(302, "text/plain", "");
    return;
  }
  gServer.send(404, "text/plain", "not found");
}

}  // namespace

void webBegin() {
  gBuf = (char*)bigAlloc(BUF);
  if (!gBuf) return;
  gServer.on("/", HTTP_GET, handlePage);
  gServer.on("/api/state", HTTP_GET, [] { touch(); apiState(gBuf, BUF); json(200, gBuf); });
  gServer.on("/api/log", HTTP_GET, [] { touch(); apiLog(gBuf, BUF); json(200, gBuf); });
  gServer.on("/api/settings", HTTP_GET, [] { touch(); apiSettings(gBuf, BUF); json(200, gBuf); });
  gServer.on("/api/cmd", HTTP_POST, handleCmd);
  gServer.on("/api/sprites", HTTP_GET, handleSprites);
  gServer.on("/api/sheet", HTTP_GET, handleSheet);
  gServer.on("/api/sprite", HTTP_POST, handleUploadDone, handleUploadData);
  gServer.on("/api/sprite", HTTP_DELETE, handleDelete);
  gServer.on("/api/card/file", HTTP_GET, handleCardFile);
  gServer.on("/api/card/lib", HTTP_POST, handleLibDone, handleLibData);
  gServer.onNotFound(handleNotFound);
  gServer.begin();
}

void webPoll() {
  if (gBuf) gServer.handleClient();
}

bool webRecentlyUsed(uint32_t withinMs) { return gLastUse && millis() - gLastUse < withinMs; }
