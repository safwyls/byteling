#include "gsprites.h"
#include <stdio.h>
#include <string.h>

namespace {
struct Custom {
  char name[16];
  GSheet s;
  bool tried;
};
Custom gCustom[24];
int gCustomN = 0;
const GSheet EMPTY = {"", 1, 1, 0, nullptr, nullptr};
}  // namespace

const GSheet* gsheetBuiltin(const char* name) {
  for (int i = 0; i < BUILTIN_GSHEET_COUNT; i++)
    if (!strcmp(BUILTIN_GSHEETS[i].name, name)) return &BUILTIN_GSHEETS[i];
  return nullptr;
}

size_t gsprSize(int w, int h, int n) {
  size_t px = (size_t)w * h * n;
  return 8 + (px + 3) / 4 + (px + 7) / 8;
}

const char* gsprWhyNot(const char* name, const uint8_t* d, size_t len) {
  static char why[80];
  const GSheet* b = gsheetBuiltin(name);
  if (!b) return "unknown sheet name";
  if (len < 8 || memcmp(d, "GSPR", 4) || d[4] != 1) return "not an e-ink sprite sheet";
  int w = d[5], h = d[6], n = d[7];
  if (!w || !h || !n || len != gsprSize(w, h, n)) return "sheet is the wrong size for its header";
  if (w != b->w || h != b->h) {
    snprintf(why, sizeof why, "%s frames are %dx%d; this is %dx%d", name, b->w, b->h, w, h);
    return why;
  }
  // item sheets made before the energy treat's jar (19 frames) still load; the bolt stands in for it
  int need = strcmp(name, "items") ? b->n : T_JAR;
  if (b->n == 8 ? (n < 1 || n > 8) : n < need) {
    snprintf(why, sizeof why, "%s needs %d frames; this has %d", name, need, n);
    return why;
  }
  return nullptr;
}

const GSheet& gsheet(const char* name) {
  for (int i = 0; i < gCustomN; i++)
    if (!strcmp(gCustom[i].name, name)) {
      if (gCustom[i].s.n) return gCustom[i].s;
      const GSheet* b = gsheetBuiltin(name);
      return b ? *b : EMPTY;
    }
  // first use of this name: look for an upload once
  if (gCustomN < (int)(sizeof gCustom / sizeof gCustom[0])) {
    Custom& c = gCustom[gCustomN++];
    memset(&c, 0, sizeof c);
    strncpy(c.name, name, sizeof c.name - 1);
    const uint8_t* d;
    size_t len;
    if (hostGsprLoad(name, &d, &len) && !gsprWhyNot(name, d, len)) {
      int w = d[5], h = d[6], n = d[7];
      size_t px = (size_t)w * h * n;
      c.s = {c.name, (uint16_t)w, (uint16_t)h, (uint8_t)n, d + 8, d + 8 + (px + 3) / 4};
      return c.s;
    }
  }
  const GSheet* b = gsheetBuiltin(name);
  return b ? *b : EMPTY;
}

void gsheetForget(const char* name) {
  for (int i = 0; i < gCustomN; i++)
    if (!strcmp(gCustom[i].name, name)) {
      gCustom[i] = gCustom[--gCustomN];
      return;
    }
}

int gpx(const GSheet& s, int f, int x, int y) {
  if (!s.g || f < 0 || f >= s.n || x < 0 || y < 0 || x >= s.w || y >= s.h) return -1;
  size_t i = ((size_t)f * s.h + y) * s.w + x;
  if (s.k && !(s.k[i >> 3] & (0x80 >> (i & 7)))) return -1;
  return (s.g[i >> 2] >> (6 - 2 * (i & 3))) & 3;
}

int gframe(const GSheet& s, int pose) {
  if (pose < s.n) return pose;
  static const uint8_t FB[F_COUNT] = {F_IDLE_A, F_IDLE_A, F_IDLE_A, F_IDLE_B, F_IDLE_A, F_IDLE_B, F_IDLE_A, F_IDLE_A};
  int f = FB[pose < F_COUNT ? pose : 0];
  return f < s.n ? f : 0;
}
