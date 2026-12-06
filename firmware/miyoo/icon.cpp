// Draws the app icon for Onion's App menu (the Byteling mark on a dark tile) as a PPM.
#include <stdio.h>
#include "gfx.h"
#include "logo.h"
static uint16_t px[gfx::W * gfx::H];
int main(int argc, char** argv) {
  const int S = 80;
  gfx::fb = px;
  gfx::fill(0);
  gfx::rect(0, 0, S, S, gfx::hex(0x161B26));
  gfx::frame(0, 0, S, S, gfx::hex(0x2A3142));
  int h = 46;
  logo::draw(S / 2 - logo::width(h) / 2, (S - h) / 2, h, gfx::hex(0x7CE0B4));
  FILE* f = fopen(argc > 1 ? argv[1] : "icon.ppm", "wb");
  fprintf(f, "P6 %d %d 255\n", S, S);
  for (int y = 0; y < S; y++)
    for (int x = 0; x < S; x++) {
      uint16_t c = px[y * gfx::W + x];
      unsigned char rgb[3] = {(unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                              (unsigned char)((c & 31) * 255 / 31)};
      fwrite(rgb, 1, 3, f);
    }
  fclose(f);
}
