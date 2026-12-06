#include "canvas.h"
#include <string.h>
#include "font5x7.h"

namespace cv {

uint8_t px[W * H];

namespace {
// white dots out of 16 for each grey level, and the 4x4 Bayer order they fill in
const uint8_t WHITE16[4] = {0, 5, 11, 16};
const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
}  // namespace

void clear(uint8_t v) { memset(px, v, sizeof px); }

void rect(int x, int y, int w, int h, uint8_t v) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  for (int j = 0; j < h; j++) memset(px + (y + j) * W + x, v, w > 0 ? w : 0);
}

void hline(int x, int y, int w, uint8_t v) { rect(x, y, w, 1, v); }
void vline(int x, int y, int h, uint8_t v) { rect(x, y, 1, h, v); }

void frame(int x, int y, int w, int h, uint8_t v) {
  hline(x, y, w, v);
  hline(x, y + h - 1, w, v);
  vline(x, y, h, v);
  vline(x + w - 1, y, h, v);
}

void panel(int x, int y, int w, int h) {
  rect(x, y, w, h, 3);
  frame(x, y, w, h, 0);
  frame(x + 1, y + 1, w - 2, h - 2, 0);
}

int textWidth(const char* s, int scale) {
  int n = (int)strlen(s);
  return n ? (n * 6 - 1) * scale : 0;
}

void text(int x, int y, const char* s, uint8_t v, int scale) {
  // Text is always solid black or white: a 1 px stroke in a dithered grey breaks up into dots.
  v = v >= 2 ? 3 : 0;
  for (; *s; s++, x += 6 * scale) {
    int c = (unsigned char)*s;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 32 || c > 126) c = '?';
    const uint8_t* g = FONT5X7[c - 32];
    for (int r = 0; r < 7; r++)
      for (int k = 0; k < 5; k++)
        if (g[r] & (0x10 >> k)) rect(x + k * scale, y + r * scale, scale, scale, v);
  }
}

void textCentered(int cx, int y, const char* s, uint8_t v, int scale) { text(cx - textWidth(s, scale) / 2, y, s, v, scale); }

void label(int cx, int y, const char* s, int scale) {
  int w = textWidth(s, scale);
  rect(cx - w / 2 - 3, y - 2, w + 6, 7 * scale + 4, 3);
  text(cx - w / 2, y, s, 0, scale);
}

void sprite(const GSheet& s, int f, int x, int y, bool flip, Mode m) {
  if (!s.g || f < 0 || f >= s.n) return;
  auto at = [&](int i, int j) { return gpx(s, f, flip ? s.w - 1 - i : i, j); };
  if (m == M_HALO || m == M_OUTLINE) {
    // white wherever a transparent pixel touches the shape
    for (int j = -1; j <= s.h; j++)
      for (int i = -1; i <= s.w; i++) {
        if (at(i, j) >= 0) continue;
        if (at(i - 1, j) >= 0 || at(i + 1, j) >= 0 || at(i, j - 1) >= 0 || at(i, j + 1) >= 0) put(x + i, y + j, 3);
      }
    if (m == M_OUTLINE) return;
  }
  for (int j = 0; j < s.h; j++)
    for (int i = 0; i < s.w; i++) {
      int v = at(i, j);
      if (v < 0) continue;
      if (m == M_WHITE) v = 3;
      else if (m == M_DARK) v = v > 0 ? v - 1 : 0;
      put(x + i, y + j, (uint8_t)v);
    }
}

bool shownWhite(int x, int y) { return BAYER[y & 3][x & 3] < WHITE16[px[y * W + x]]; }

void toPanel(uint8_t* out, bool flip) {
  memset(out, 0, PANEL_BYTES);
  for (int x = 0; x < W; x++)
    for (int y = 0; y < H; y++) {
      if (!shownWhite(x, y)) continue;
      // the panel's gate scan runs right to left in our landscape view, so x is reversed
      int row = flip ? x : W - 1 - x, col = flip ? H - 1 - y : y;
      out[row * 16 + (col >> 3)] |= 0x80 >> (col & 7);
    }
}

}  // namespace cv
