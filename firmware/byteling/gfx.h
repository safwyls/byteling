// Drawing into the 320x172 framebuffer (platform independent).
#pragma once
#include <stdint.h>

struct Sheet;

namespace gfx {
constexpr int W = 320, H = 172;
extern uint16_t* fb;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t hex(uint32_t c) { return rgb((c >> 16) & 255, (c >> 8) & 255, c & 255); }
uint16_t blend(uint16_t a, uint16_t b, uint8_t t);  // t=0 -> a, 255 -> b

void fill(uint16_t c);
void rect(int x, int y, int w, int h, uint16_t c);
void rectBlend(int x, int y, int w, int h, uint16_t c, uint8_t t);
void frame(int x, int y, int w, int h, uint16_t c);
void pixel(int x, int y, uint16_t c);
void hline(int x, int y, int w, uint16_t c);
void vline(int x, int y, int h, uint16_t c);
void disc(int cx, int cy, int r, uint16_t c);
void ellipseBlend(int cx, int cy, int rx, int ry, uint16_t c, uint8_t t);

// Text: 5x7 font, scaled. Returns the width drawn.
int text(int x, int y, const char* s, uint16_t c, int scale = 2);
int textWidth(const char* s, int scale = 2);
void textCentered(int cx, int y, const char* s, uint16_t c, int scale = 2);
void textShadow(int x, int y, const char* s, uint16_t c, int scale = 2);
void textCenteredShadow(int cx, int y, const char* s, uint16_t c, int scale = 2);

enum SpriteMode : uint8_t { SPR_NORMAL, SPR_WHITE, SPR_DARK, SPR_TINT };
// Draws frame `frame` of a sheet with its top-left at (x, y), each sprite pixel as a
// scale x scale block. flip mirrors it horizontally.
void sprite(const Sheet& s, int frame, int x, int y, int scale, bool flip = false, SpriteMode mode = SPR_NORMAL,
            uint16_t tint = 0);
}  // namespace gfx
