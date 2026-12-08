#include "scene.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "sprites.h"

using namespace gfx;

namespace {
constexpr int SH = SCENE_Y1 - SCENE_Y0;   // 116 rows (more on a taller frame: SCENE_EXTRA)
constexpr int HORIZON = SCENE_Y1 - 32;    // screen y of the horizon (112)
constexpr int ART_H = 116;
constexpr int DY = SCENE_Y0 - 28;         // sky bodies placed for a 28-row top bar move down with it                // painted backgrounds' height on screen (58 rows at 2x)
// The scene is drawn in 2x2 blocks, so it's cached at half resolution (18 KB instead of 74 KB,
// which matters on boards without PSRAM). The few single pixels (stars) are kept in a list
// and plotted on top when the cache is copied out.
constexpr int CW = W / 2, CH = SH / 2;
uint16_t cacheBuf[CW * CH];
uint16_t* cache = nullptr;
struct Dot { int16_t x, y; uint16_t c; };
constexpr int MAX_DOTS = 96;
Dot dots[MAX_DOTS];
int nDots = 0;
int cacheKey = -1;
const void* cacheArt = nullptr;   // the background image the cache was built from

enum Phase { PH_NIGHT, PH_DAWN, PH_DAY, PH_DUSK };

Phase phaseOf(float h) {
  if (h >= 5.f && h < 7.f) return PH_DAWN;
  if (h >= 7.f && h < 18.f) return PH_DAY;
  if (h >= 18.f && h < 20.f) return PH_DUSK;
  return PH_NIGHT;
}

uint32_t hash(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
  return x;
}

// One full-resolution pixel (y is a screen row).
inline void cput(int x, int y, uint16_t c) {
  if ((unsigned)x < (unsigned)W && y >= SCENE_Y0 && y < SCENE_Y1 && nDots < MAX_DOTS) dots[nDots++] = {(int16_t)x, (int16_t)y, c};
}
// One 2x2 "pixel" of the chunky background (x, y even). It covers any dot drawn there before.
void cblock(int x, int y, uint16_t c) {
  if ((unsigned)x >= (unsigned)W || y < SCENE_Y0 || y >= SCENE_Y1) return;
  for (int i = 0; i < nDots; i++)
    if ((dots[i].x >> 1) == (x >> 1) && (dots[i].y >> 1) == (y >> 1)) dots[i--] = dots[--nDots];
  cache[((y - SCENE_Y0) >> 1) * CW + (x >> 1)] = c;
}
void cdisc(int cx, int cy, int r, uint16_t c) {
  for (int y = -r; y <= r; y += 2)
    for (int x = -r; x <= r; x += 2)
      if (x * x + y * y <= r * r) cblock((cx + x) & ~1, (cy + y) & ~1, c);
}

void buildSky(Phase ph, WeatherKind wx) {
  static const uint32_t TOP[] = {0x070514, 0x2a1a5a, 0x3a4ad0, 0x2a0f4a};
  static const uint32_t BOT[] = {0x24144a, 0xff9a7a, 0xb8a0ff, 0xff5a8a};
  uint16_t top = hex(TOP[ph]), bot = hex(BOT[ph]);
  if (wx == WX_CLOUDS || wx == WX_RAIN || wx == WX_SNOW || wx == WX_FOG || wx == WX_STORM) {
    uint16_t gray = hex(wx == WX_STORM ? 0x2a2838 : 0x5a5878);
    top = blend(top, gray, wx == WX_CLOUDS ? 90 : 160);
    bot = blend(bot, gray, wx == WX_CLOUDS ? 70 : 150);
  }
  for (int y = SCENE_Y0; y < HORIZON; y += 2) {
    float t = (float)(y - SCENE_Y0) / (HORIZON - SCENE_Y0);
    float q = t * 7.f;
    int band = (int)q;
    float frac = q - band;
    for (int x = 0; x < W; x += 2) {
      // ordered dither between bands so the gradient stays chunky
      int bay = ((x >> 1) & 1) * 2 + ((y >> 1) & 1);
      static const float B[4] = {0.125f, 0.625f, 0.875f, 0.375f};
      int k = band + (frac > B[bay] ? 1 : 0);
      cblock(x, y, blend(top, bot, (uint8_t)(k * 255 / 8)));
    }
  }
}

// The painted background for a phase ("bg_night" ...), if there is one of the right size.
const Sheet* artFor(Phase ph) {
  static const char* N[] = {"bg_night", "bg_dawn", "bg_day", "bg_dusk"};
  const Sheet& s = sheetGet(N[ph]);
  return (s.ok() && s.n == 1 && s.w * 2 == W && s.h * 2 == ART_H) ? &s : nullptr;
}

// Copies the painted background into the cache at 2x, along the bottom of the scene. Overcast
// weather greys the sky the same way the drawn sky is greyed, more toward the top; the ground only
// dims a little in rain and storms. On a taller frame (SCENE_EXTRA) the sky above the painting is
// carried on: each column blends from the drawn sky's top colour down into the painting's top row.
void buildFromArt(const Sheet& a, WeatherKind wx, Phase ph) {
  bool grey = wx == WX_CLOUDS || wx == WX_RAIN || wx == WX_SNOW || wx == WX_FOG || wx == WX_STORM;
  FrameReader art(a, 0);
  uint16_t gray = hex(wx == WX_STORM ? 0x2a2838 : 0x5a5878);
  int skyRows = (HORIZON - SCENE_Y0 - SCENE_EXTRA) / 2;
  if (SCENE_EXTRA) {
    static const uint32_t TOP[] = {0x070514, 0x2a1a5a, 0x3a4ad0, 0x2a0f4a};
    uint16_t top = hex(TOP[ph]);
    if (grey) top = blend(top, gray, wx == WX_CLOUDS ? 90 : 160);
    constexpr int ER = SCENE_EXTRA / 2;
    // The painting's top edge, averaged over its top two rows (per column it would drag any star
    // painted there into a streak).
    uint32_t r = 0, g = 0, bl = 0, n = 0;
    for (int y = 0; y < 2 && y < a.h; y++)
      for (int x = 0; x < a.w; x++, n++) {
        uint16_t c = art.at(x, y);
        r += c >> 11; g += (c >> 5) & 63; bl += c & 31;
      }
    uint16_t edge = n ? (uint16_t)(((r / n) << 11) | ((g / n) << 5) | (bl / n)) : top;
    if (grey) edge = blend(edge, gray, wx == WX_CLOUDS ? 90 : 160);
    for (int x = 0; x < a.w; x++) {
      for (int y = 0; y < ER; y++) {
        // seven bands, ordered-dithered between them like the drawn sky
        float q = (y + 1) * 7.f / ER;
        int band = (int)q;
        static const float B[4] = {0.125f, 0.625f, 0.875f, 0.375f};
        int k = band + (q - band > B[(x & 1) * 2 + (y & 1)] ? 1 : 0);
        cblock(x * 2, SCENE_Y0 + y * 2, blend(top, edge, (uint8_t)(k >= 7 ? 255 : k * 255 / 7)));
      }
    }
  }
  for (int y = 0; y < a.h; y++) {
    int amt = 0;
    if (grey) {
      if (y < skyRows) {
        int top = wx == WX_CLOUDS ? 90 : 160, bot = wx == WX_CLOUDS ? 70 : 150;
        amt = top + (bot - top) * y / skyRows;
      } else if (wx == WX_RAIN || wx == WX_STORM) {
        amt = 50;
      }
    }
    for (int x = 0; x < a.w; x++) {
      uint16_t c = art.at(x, y);
      if (amt) c = blend(c, gray, (uint8_t)amt);
      cblock(x * 2, SCENE_Y0 + SCENE_EXTRA + y * 2, c);
    }
  }
}

// Stars and moons on top of a painted background: kept to the open sky in the middle,
// clear of the tall spires at the edges.
void artBodies(Phase ph, WeatherKind wx) {
  bool clear = wx == WX_CLEAR || wx == WX_CLOUDS;
  if (ph == PH_NIGHT) {
    for (int i = 0; i < 30; i++) {
      uint32_t h = hash(i * 7919 + 13);
      int x = 24 + (int)(h % (W - 48)), y = SCENE_Y0 + (int)((h >> 9) % (HORIZON - SCENE_Y0 - 44));
      if (clear || (h & 3) == 0) cput(x, y, blend(hex(0x6a6a90), hex(0xd0d0f0), (uint8_t)((h >> 20) & 255)));
    }
    if (clear) {
      cdisc(250, DY + 56, 14, hex(0xd8c8ff));      // big lilac moon
      cdisc(246, DY + 52, 4, hex(0xb0a0e0));
      cdisc(256, DY + 62, 3, hex(0xb0a0e0));
      cdisc(206, DY + 44, 5, hex(0x7af0ff));       // small cyan moon
    }
  } else if (ph == PH_DAY && clear) {
    cdisc(230, DY + 56, 8, hex(0xfffff0));         // clear of the clock and weather text; dawn and dusk glow is painted
  }
}

void buildBodies(Phase ph, WeatherKind wx) {
  bool clear = wx == WX_CLEAR || wx == WX_CLOUDS;
  if (ph == PH_NIGHT) {
    for (int i = 0; i < 70; i++) {  // stars
      uint32_t h = hash(i * 7919 + 13);
      int x = h % W, y = SCENE_Y0 + (h >> 9) % (HORIZON - SCENE_Y0 - 6);
      if (clear || (h & 3) == 0) cput(x, y, blend(hex(0x8888aa), hex(0xffffff), (uint8_t)((h >> 20) & 255)));
    }
    if (clear) {
      cdisc(250, DY + 56, 14, hex(0xd8c8ff));      // big lilac moon
      cdisc(246, DY + 52, 4, hex(0xb0a0e0));
      cdisc(256, DY + 62, 3, hex(0xb0a0e0));
      cdisc(206, DY + 44, 5, hex(0x7af0ff));       // small cyan moon
    }
  } else {
    // a ringed gas giant on the horizon
    uint16_t planet = ph == PH_DAY ? hex(0x5ad0c8) : hex(0xb05a9a);
    for (int y = -26; y <= 26; y += 2)
      for (int x = -26; x <= 26; x += 2)
        if (x * x + y * y <= 26 * 26 && HORIZON - 8 + y < HORIZON)
          cblock((64 + x) & ~1, (HORIZON - 8 + y) & ~1,
                 ((y / 6) & 1) ? planet : blend(planet, hex(0xffffff), 50));
    for (int a = 0; a < 360; a += 2) {
      float r = a * 3.14159f / 180.f;
      int x = 64 + (int)(44 * cosf(r)), y = HORIZON - 10 + (int)(7 * sinf(r));
      if (y < HORIZON && (sinf(r) > 0 || x < 38 || x > 90)) cblock(x & ~1, y & ~1, hex(0xf0e0b0));
    }
    if (clear) {
      int sx = ph == PH_DAY ? 270 : (ph == PH_DAWN ? 300 : 20), sy = ph == PH_DAY ? DY + 48 : HORIZON - 14;
      cdisc(sx, sy, ph == PH_DAY ? 8 : 12, ph == PH_DAY ? hex(0xfffff0) : hex(0xffb060));
    }
  }
}

void buildLand(Phase ph) {
  uint16_t far = hex(ph == PH_NIGHT ? 0x1a1036 : (ph == PH_DAY ? 0x5a4a9a : 0x4a2050));
  uint16_t nearc = hex(ph == PH_NIGHT ? 0x0e0820 : (ph == PH_DAY ? 0x2e2060 : 0x24102e));
  // crystal spires: jagged silhouettes in two layers
  for (int layer = 0; layer < 2; layer++) {
    uint16_t c = layer ? nearc : far;
    int base = HORIZON + 2;
    for (int i = 0; i < 9; i++) {
      uint32_t h = hash(i * 31 + layer * 977);
      int cx = (int)(h % W), hgt = 12 + (int)((h >> 8) % (layer ? 22 : 34)), wid = 6 + (int)((h >> 16) % 10);
      for (int y = 0; y < hgt; y += 2) {
        int half = wid * (hgt - y) / hgt;
        for (int x = -half; x <= half; x += 2) cblock((cx + x) & ~1, (base - y) & ~1, c);
      }
    }
  }
  uint16_t ground = hex(ph == PH_DAY ? 0x3a2a6a : 0x1e1238);
  uint16_t moss = hex(ph == PH_DAY ? 0x8af0b0 : 0x3ae0c0);
  for (int y = HORIZON; y < SCENE_Y1; y += 2)
    for (int x = 0; x < W; x += 2) {
      uint16_t c = ground;
      if (((x / 2 + y / 2 * 3) % 7) == 0) c = blend(ground, hex(0x000000), 60);
      cblock(x, y, c);
    }
  for (int x = 0; x < W; x += 2) cblock(x, HORIZON, moss);
  for (int i = 0; i < 18; i++) {  // glowing sprouts
    uint32_t h = hash(i * 131 + 7);
    int x = (int)(h % W) & ~1, y = (HORIZON + 6 + (int)((h >> 8) % 24)) & ~1;
    cblock(x, y, moss);
    cblock(x, y - 2, blend(moss, hex(0xffffff), 120));
  }
}

uint32_t lightningAt = 0;
}  // namespace

WeatherKind weatherKind(int c) {
  if (c < 0 || c == 0) return WX_CLEAR;
  if (c <= 3) return WX_CLOUDS;
  if (c == 45 || c == 48) return WX_FOG;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return WX_SNOW;
  if (c >= 95) return WX_STORM;
  return WX_RAIN;  // drizzle, rain, freezing rain, showers
}

int weatherIcon(int c, bool night) {
  switch (weatherKind(c)) {
    case WX_CLOUDS: return c == 1 ? (night ? I_MOON : I_SUN) : I_CLOUD;
    case WX_RAIN: return I_RAIN;
    case WX_SNOW: return I_SNOW;
    case WX_FOG: return I_FOG;
    case WX_STORM: return I_STORM;
    default: return night ? I_MOON : I_SUN;
  }
}

void sceneDraw(const World& w, float hour, uint32_t ms) {
  Phase ph = phaseOf(hour);
  WeatherKind wx = weatherKind(w.weatherCode);
  cache = cacheBuf;
  int key = ph * 16 + wx;
  const Sheet* art = artFor(ph);
  const void* artPx = art ? art->id() : nullptr;
  if (key != cacheKey || artPx != cacheArt) {
    nDots = 0;
    if (art) {
      buildFromArt(*art, wx, ph);
      artBodies(ph, wx);
    } else {               // no painted background: draw one
      buildSky(ph, wx);
      buildBodies(ph, wx);
      buildLand(ph);
    }
    cacheKey = key;
    cacheArt = artPx;
  }
  for (int r = 0; r < CH; r++) {  // 2x up into the framebuffer
    uint16_t* row = fb + (size_t)(SCENE_Y0 + 2 * r) * W;
    const uint16_t* src = cache + r * CW;
    for (int x = 0; x < CW; x++) row[2 * x] = row[2 * x + 1] = src[x];
    memcpy(row + W, row, W * 2);
  }
  for (int i = 0; i < nDots; i++) fb[dots[i].y * W + dots[i].x] = dots[i].c;

  float t = ms / 1000.f;
  if (ph == PH_NIGHT && (wx == WX_CLEAR || wx == WX_CLOUDS)) {  // a few stars twinkle
    for (int i = 0; i < 8; i++) {
      uint32_t h = hash(i * 7919 * 3 + 5 + (uint32_t)(t * 0.7f) * 101);
      int x = h % W, y = SCENE_Y0 + (h >> 9) % (HORIZON - SCENE_Y0 - 6);
      if (art) { x = 24 + (int)(h % (W - 50)); y = SCENE_Y0 + (int)((h >> 9) % (HORIZON - SCENE_Y0 - 44)); }
      pixel(x, y, 0xFFFF);
      pixel(x + 1, y, hex(0x8888ff));
    }
  }
  if (wx == WX_CLOUDS || wx == WX_RAIN || wx == WX_STORM || wx == WX_SNOW) {
    uint16_t cc = wx == WX_STORM ? hex(0x302c40) : hex(0xe8e0ff);
    for (int i = 0; i < 4; i++) {
      float x = fmodf(t * (4.f + i * 1.5f) + i * 97.f, W + 120.f) - 60.f;
      int y = SCENE_Y0 + 10 + i * 12;
      ellipseBlend((int)x, y, 34 + i * 6, 7, cc, 150);
      ellipseBlend((int)x + 20, y - 4, 20, 6, cc, 150);
    }
  }
  if (wx == WX_RAIN || wx == WX_STORM) {
    for (int i = 0; i < 46; i++) {
      uint32_t h = hash(i * 61 + 3);
      int x = (int)((h % (W + 40)) + (int)(t * 60)) % (W + 40) - 20;
      int y = SCENE_Y0 + (int)(fmodf((h >> 10) % SH + t * 220.f, (float)SH));
      for (int k = 0; k < 6; k++) pixel(x - k / 3, y + k, hex(0x9ad8ff));
    }
  }
  if (wx == WX_SNOW) {
    for (int i = 0; i < 40; i++) {
      uint32_t h = hash(i * 17 + 9);
      int x = (int)((h % W) + 6 * sinf(t + i)) % W;
      int y = SCENE_Y0 + (int)(fmodf((h >> 10) % SH + t * 18.f, (float)SH));
      rect(x, y, 2, 2, 0xFFFF);
    }
  }
  if (wx == WX_FOG) {
    for (int i = 0; i < 3; i++) {
      int y = SCENE_Y0 + SCENE_EXTRA + 40 + i * 24 + (int)(3 * sinf(t * 0.5f + i));
      rectBlend(0, y, W, 14, hex(0xd8d0e8), 90);
    }
  }
  if (wx == WX_STORM) {
    if (ms > lightningAt + 5000 && (hash(ms / 97) % 50) == 0) lightningAt = ms;
    if (ms - lightningAt < 140) {
      rectBlend(0, SCENE_Y0, W, SH, 0xFFFF, 120);
      int x = 40 + (int)(hash(lightningAt) % 240), y = SCENE_Y0;
      while (y < HORIZON) {
        int nx = x + (int)(hash(x * y) % 13) - 6;
        for (int k = 0; k < 8; k++) rect(x + (nx - x) * k / 8, y + k, 2, 1, hex(0xfff0a0));
        x = nx;
        y += 8;
      }
    }
  }
}
