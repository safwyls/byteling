// Writes every built-in HD sheet (sprite_data_hd.cpp, the AMOLED-1.8's art) as raw RGBA for
// make_assets.py, which cuts and scales the watch app's images from it. Each sheet:
//   "<name>\n<w> <h> <n>\n" then w*h*n*4 bytes (frame after frame, row after row).
// After the sheets, a "species" block maps every species number to its sheet:
//   "species <count>\n" then one "<number> <sheet>\n" line each.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "species.h"
#include "sprites.h"

int main(int argc, char** argv) {
  FILE* f = fopen(argc > 1 ? argv[1] : "sheets.bin", "wb");
  if (!f) return 1;
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++) {
    const BuiltinSheet& b = BUILTIN_SHEETS[i];
    Sheet s;
    s.w = b.w; s.h = b.h; s.n = b.n; s.pk = b.pk;
    fprintf(f, "%s\n%d %d %d\n", b.name, b.w, b.h, b.n);
    for (int fr = 0; fr < b.n; fr++) {
      FrameReader rd(s, fr);
      for (int y = 0; y < b.h; y++)
        for (int x = 0; x < b.w; x++) {
          uint16_t c = rd.at(x, y);
          uint8_t px[4] = {0, 0, 0, 0};
          if (c != SPR_KEY) {
            px[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
            px[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
            px[2] = (uint8_t)((c & 31) * 255 / 31);
            px[3] = 255;
          }
          fwrite(px, 1, 4, f);
        }
    }
  }
  fprintf(f, "species %d\n", SP_COUNT);
  for (int i = 0; i < SP_COUNT; i++) fprintf(f, "%d %s\n", i, SPECIES[i].sheet);
  fclose(f);
  return 0;
}
