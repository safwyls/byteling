// Drawing into the framebuffer (platform independent): 320x172 everywhere except boards whose
// board_variant.h sets GFX_H (the AMOLED-1.8: 320x263, which scales 7/5 to fill its 448x368).
// Everything below the top bar is laid out from H, so a taller frame gets a taller scene.
#pragma once
#include <stdint.h>
#if __has_include("board_variant.h")
#include "board_variant.h"
#endif
#ifndef GFX_H
#define GFX_H 172
#endif

struct Sheet;

namespace gfx {
constexpr int W = 320, H = GFX_H;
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
// The same, stretched to dw x dh (nearest neighbour), for sizes between whole steps.
void spriteSized(const Sheet& s, int frame, int x, int y, int dw, int dh, bool flip = false,
                 SpriteMode mode = SPR_NORMAL, uint16_t tint = 0);
}  // namespace gfx
