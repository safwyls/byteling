// A 250x122 drawing surface in 4 greys (0 black .. 3 white), turned into black and white for
// the panel with a fixed 4x4 dither pattern (so moving sprites don't make the dots crawl).
#pragma once
#include <stdint.h>
#include "config.h"
#include "gsprites.h"

namespace cv {

constexpr int W = EW, H = EH;
extern uint8_t px[W * H];

enum Mode : uint8_t {
  M_NORMAL,    // the sprite as drawn
  M_HALO,      // the sprite with a 1 px white ring around it (reads on any background)
  M_WHITE,     // a solid white silhouette (flash on a hit, evolution)
  M_OUTLINE,   // just the white ring: a ghost of the shape on a dark background
  M_DARK,      // every pixel one step darker (inactive icons)
};

void clear(uint8_t v);
inline void put(int x, int y, uint8_t v) {
  if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) px[y * W + x] = v;
}
void rect(int x, int y, int w, int h, uint8_t v);
void frame(int x, int y, int w, int h, uint8_t v);
void hline(int x, int y, int w, uint8_t v);
void vline(int x, int y, int h, uint8_t v);
// A bordered box: white inside, black edge (menus, messages).
void panel(int x, int y, int w, int h);

int textWidth(const char* s, int scale = 1);
void text(int x, int y, const char* s, uint8_t v, int scale = 1);
void textCentered(int cx, int y, const char* s, uint8_t v, int scale = 1);
// Text on a small white plate, readable over any part of the scene.
void label(int cx, int y, const char* s, int scale = 1);

void sprite(const GSheet& s, int frame, int x, int y, bool flip = false, Mode m = M_NORMAL);

// To the panel's memory: 1 bit per pixel, 1 = white. The panel is 122 x 250 and used sideways:
// byte (row * 16 + col / 8) holds panel column col of panel row row, where panel row = our x
// and panel column = our y (or the other way round when flipped 180 degrees).
constexpr int PANEL_BYTES = 16 * W;
void toPanel(uint8_t* out, bool flip);
// The dithered result as 0/1 per pixel in screen layout (for the desktop preview).
bool shownWhite(int x, int y);

}  // namespace cv
