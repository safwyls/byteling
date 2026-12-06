#include "gfx.h"
#include <string.h>
#include "font5x7.h"
#include "sprites.h"

namespace gfx {
uint16_t* fb = nullptr;

uint16_t blend(uint16_t a, uint16_t b, uint8_t t) {
  uint32_t ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  uint32_t br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  uint32_t r = ar + (((int32_t)br - (int32_t)ar) * t >> 8);
  uint32_t g = ag + (((int32_t)bg - (int32_t)ag) * t >> 8);
  uint32_t bl = ab + (((int32_t)bb - (int32_t)ab) * t >> 8);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

static inline bool clip(int& x, int& y, int& w, int& h) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  return w > 0 && h > 0;
}

void fill(uint16_t c) {
  for (int i = 0; i < W * H; i++) fb[i] = c;
}

void rect(int x, int y, int w, int h, uint16_t c) {
  if (!clip(x, y, w, h)) return;
  for (int j = 0; j < h; j++) {
    uint16_t* p = fb + (y + j) * W + x;
    for (int i = 0; i < w; i++) p[i] = c;
  }
}

void rectBlend(int x, int y, int w, int h, uint16_t c, uint8_t t) {
  if (!clip(x, y, w, h)) return;
  for (int j = 0; j < h; j++) {
    uint16_t* p = fb + (y + j) * W + x;
    for (int i = 0; i < w; i++) p[i] = blend(p[i], c, t);
  }
}

void pixel(int x, int y, uint16_t c) {
  if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) fb[y * W + x] = c;
}
void hline(int x, int y, int w, uint16_t c) { rect(x, y, w, 1, c); }
void vline(int x, int y, int h, uint16_t c) { rect(x, y, 1, h, c); }

void frame(int x, int y, int w, int h, uint16_t c) {
  hline(x, y, w, c);
  hline(x, y + h - 1, w, c);
  vline(x, y, h, c);
  vline(x + w - 1, y, h, c);
}

void disc(int cx, int cy, int r, uint16_t c) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++)
      if (x * x + y * y <= r * r) pixel(cx + x, cy + y, c);
}

void ellipseBlend(int cx, int cy, int rx, int ry, uint16_t c, uint8_t t) {
  if (rx <= 0 || ry <= 0) return;
  for (int y = -ry; y <= ry; y++)
    for (int x = -rx; x <= rx; x++) {
      int px = cx + x, py = cy + y;
      if ((unsigned)px >= (unsigned)W || (unsigned)py >= (unsigned)H) continue;
      if (x * x * ry * ry + y * y * rx * rx <= rx * rx * ry * ry) fb[py * W + px] = blend(fb[py * W + px], c, t);
    }
}

int text(int x, int y, const char* s, uint16_t c, int scale) {
  int x0 = x;
  for (; *s; s++) {
    unsigned ch = (unsigned char)*s;
    if (ch < 32 || ch > 126) ch = '?';
    const uint8_t* g = FONT5X7[ch - 32];
    for (int row = 0; row < 7; row++)
      for (int col = 0; col < 5; col++)
        if (g[row] & (1 << (4 - col))) rect(x + col * scale, y + row * scale, scale, scale, c);
    x += 6 * scale;
  }
  return x - x0 - scale;
}

int textWidth(const char* s, int scale) {
  int n = (int)strlen(s);
  return n ? n * 6 * scale - scale : 0;
}

void textCentered(int cx, int y, const char* s, uint16_t c, int scale) { text(cx - textWidth(s, scale) / 2, y, s, c, scale); }

void textShadow(int x, int y, const char* s, uint16_t c, int scale) {
  text(x + scale / 2 + 1, y + scale / 2 + 1, s, hex(0x0a0614), scale);
  text(x, y, s, c, scale);
}

void textCenteredShadow(int cx, int y, const char* s, uint16_t c, int scale) {
  textShadow(cx - textWidth(s, scale) / 2, y, s, c, scale);
}

void sprite(const Sheet& s, int frame, int x, int y, int scale, bool flip, SpriteMode mode, uint16_t tint) {
  if (!s.px || frame < 0 || frame >= s.n) return;
  const uint16_t* src = s.px + (size_t)frame * s.w * s.h;
  const uint16_t white = rgb(255, 255, 255), dark = hex(0x0a0614);
  for (int sy = 0; sy < s.h; sy++) {
    int py = y + sy * scale;
    if (py + scale <= 0 || py >= H) continue;
    for (int sx = 0; sx < s.w; sx++) {
      uint16_t c = src[sy * s.w + (flip ? s.w - 1 - sx : sx)];
      if (c == SPR_KEY) continue;
      if (mode == SPR_WHITE) c = white;
      else if (mode == SPR_DARK) c = dark;
      else if (mode == SPR_TINT) c = blend(c, tint, 140);
      int px = x + sx * scale;
      if (px + scale <= 0 || px >= W) continue;
      if (scale == 1) pixel(px, py, c);
      else rect(px, py, scale, scale, c);
    }
  }
}
void spriteSized(const Sheet& s, int frame, int x, int y, int dw, int dh, bool flip, SpriteMode mode, uint16_t tint) {
  if (!s.px || frame < 0 || frame >= s.n || dw <= 0 || dh <= 0) return;
  const uint16_t* src = s.px + (size_t)frame * s.w * s.h;
  const uint16_t white = rgb(255, 255, 255), dark = hex(0x0a0614);
  for (int dy = 0; dy < dh; dy++) {
    int py = y + dy;
    if (py < 0 || py >= H) continue;
    const uint16_t* row = src + (dy * s.h / dh) * s.w;
    for (int dx = 0; dx < dw; dx++) {
      int px = x + dx;
      if (px < 0 || px >= W) continue;
      int sx = dx * s.w / dw;
      uint16_t c = row[flip ? s.w - 1 - sx : sx];
      if (c == SPR_KEY) continue;
      if (mode == SPR_WHITE) c = white;
      else if (mode == SPR_DARK) c = dark;
      else if (mode == SPR_TINT) c = blend(c, tint, 140);
      fb[py * W + px] = c;
    }
  }
}
}  // namespace gfx
