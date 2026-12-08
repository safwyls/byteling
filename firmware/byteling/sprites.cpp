#include <stdio.h>
#include "sprites.h"
#include <stdlib.h>
#include <string.h>

namespace {
struct Entry {
  char name[25];
  Sheet sheet;
  uint8_t* blob;   // owned buffer for an override
  bool tried;      // looked on the filesystem already
};
constexpr int CACHE = 24;
Entry cache[CACHE];
Sheet empty;

const BuiltinSheet* builtin(const char* name) {
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++)
    if (strcmp(BUILTIN_SHEETS[i].name, name) == 0) return &BUILTIN_SHEETS[i];
  return nullptr;
}
}  // namespace

// Releases what sprFsLoad returned. Hosts that map flash instead of copying override this.
__attribute__((weak)) void sprFsFree(uint8_t* data) { free(data); }

bool sprNameOk(const char* name) {
  size_t n = strlen(name);
  if (n == 0 || n > 24) return false;
  for (size_t i = 0; i < n; i++) {
    char c = name[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}

int builtinFrameCount(const char* name) {
  const BuiltinSheet* b = builtin(name);
  return b ? b->n : 0;
}

bool builtinSize(const char* name, int& w, int& n) {
  const BuiltinSheet* b = builtin(name);
  if (!b) return false;
  w = b->w;
  n = b->n;
  return true;
}

bool builtinDims(const char* name, int& w, int& h, int& n) {
  const BuiltinSheet* b = builtin(name);
  if (!b) return false;
  w = b->w;
  h = b->h;
  n = b->n;
  return true;
}

bool sprParse(const uint8_t* d, size_t len, Sheet& out) {
  if (len < 8 || memcmp(d, "BSPR", 4) != 0 || d[4] != 1) return false;
  int w = d[5], h = d[6], n = d[7];
  if (w == 0 || h == 0 || n == 0) return false;   // per-sheet shape rules are in sprAcceptable
  if (len != 8 + (size_t)w * h * n * 2) return false;
  if (((uintptr_t)(d + 8)) & 1) return false;
  out.w = (uint8_t)w;
  out.h = (uint8_t)h;
  out.n = (uint8_t)n;
  out.px = reinterpret_cast<const uint16_t*>(d + 8);
  out.custom = true;
  return true;
}

// Item sheets made before the energy treat's jar (19 frames) still load; the bolt stands in for it.
static int minFrames(const char* name, const BuiltinSheet& b) { return strcmp(name, "items") ? b.n : T_JAR; }

bool sprAcceptable(const char* name, const Sheet& s) {
  const BuiltinSheet* b = builtin(name);
  if (!b) return true;
  if (b->n == 1)                                                        // background: exact size
    return s.n == 1 && s.w == b->w && s.h == b->h;
  if (s.w != s.h) return false;
  if (b->n == 8) return s.n >= 1 && s.n <= 8 && (96 % s.w == 0 || s.w == b->w);  // creatures (or the build's own size)
  return s.n >= minFrames(name, *b) && (s.w == b->w || s.w * 2 == b->w);   // icons / items: 1x or half size
}

const char* sprWhyNot(const char* name, const Sheet& s) {
  static char why[96];
  if (sprAcceptable(name, s)) return nullptr;
  const BuiltinSheet* b = builtin(name);
  if (b->n == 1)
    snprintf(why, sizeof why, "scenes are one %dx%d picture; this is %dx%d", b->w, b->h, s.w, s.h);
  else if (s.w != s.h)
    snprintf(why, sizeof why, "frames must be square; these are %dx%d", s.w, s.h);
  else if (b->n == 8 && (s.n < 1 || s.n > 8))
    snprintf(why, sizeof why, "creatures have 1-8 frames; this has %d", s.n);
  else if (b->n == 8)
    snprintf(why, sizeof why, "creature frames are 16, 24, 32, 48 or 96 px; these are %d px", s.w);
  else if (s.n < minFrames(name, *b))
    snprintf(why, sizeof why, "%s needs %d frames; this has %d", name, minFrames(name, *b), s.n);
  else
    snprintf(why, sizeof why, "%s frames are %d or %d px; these are %d px", name, b->w, b->w / 2, s.w);
  return why;
}

const Sheet& sheetGet(const char* name) {
  int freeSlot = -1;
  for (int i = 0; i < CACHE; i++) {
    if (cache[i].name[0] && strcmp(cache[i].name, name) == 0) return cache[i].sheet;
    if (!cache[i].name[0] && freeSlot < 0) freeSlot = i;
  }
  if (freeSlot < 0) freeSlot = 0;  // cache full: reuse the first slot
  Entry& e = cache[freeSlot];
  if (e.blob) { sprFsFree(e.blob); e.blob = nullptr; }
  e = Entry();
  strncpy(e.name, name, sizeof e.name - 1);
  e.tried = true;

  uint8_t* data = nullptr;
  size_t len = 0;
  if (sprNameOk(name) && sprFsLoad(name, &data, &len)) {
    Sheet s;
    if (sprParse(data, len, s) && sprAcceptable(name, s)) {
      e.sheet = s;
      e.blob = data;
      return e.sheet;
    }
    sprFsFree(data);
  }
  const BuiltinSheet* b = builtin(name);
  if (b) {
    e.sheet.w = b->w;
    e.sheet.h = b->h;
    e.sheet.n = b->n;
    e.sheet.pk = b->pk;
    e.sheet.custom = false;
    return e.sheet;
  }
  return empty;
}

void sheetForget(const char* name) {
  for (int i = 0; i < CACHE; i++)
    if (cache[i].name[0] && strcmp(cache[i].name, name) == 0) {
      if (cache[i].blob) sprFsFree(cache[i].blob);
      cache[i] = Entry();
    }
}

int creatureFrame(const Sheet& s, int pose) {
  if (pose < s.n) return pose;
  // fewer frames than poses: fall back to the closest one we have
  static const uint8_t FB[F_COUNT] = {F_IDLE_A, F_IDLE_A, F_IDLE_A, F_IDLE_B, F_IDLE_A, F_IDLE_B, F_IDLE_A, F_IDLE_A};
  int f = FB[pose];
  return f < s.n ? f : 0;
}

bool sheetContent(const Sheet& s, int frame, int& x0, int& y0, int& x1, int& y1) {
  if (!s.ok() || frame < 0 || frame >= s.n) return false;
  if (s.pk) {   // packed frames already keep only their drawn box
    const PackedFrame& f = s.pk->frames[frame];
    if (!f.w) return false;
    x0 = f.x0; y0 = f.y0; x1 = f.x0 + f.w - 1; y1 = f.y0 + f.h - 1;
    return true;
  }
  const uint16_t* p = s.px + (size_t)frame * s.w * s.h;
  x0 = s.w; y0 = s.h; x1 = -1; y1 = -1;
  for (int y = 0; y < s.h; y++)
    for (int x = 0; x < s.w; x++)
      if (p[y * s.w + x] != SPR_KEY) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
  return x1 >= 0;
}

int sheetScale(const Sheet& s, int targetPx) {
  int k = s.w ? targetPx / s.w : 1;
  return k < 1 ? 1 : k;
}
