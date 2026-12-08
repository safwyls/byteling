// Sprite sheets: built into the firmware, or replaced by .spr files uploaded to the board.
//
// A sheet is N frames of w x h pixels, RGB565 once drawn; 0xF81F is transparent.
// Creatures:  8 square frames, facing left, 16/24/32/48/96 px -> drawn at 96 px. (The AMOLED-1.8
//             build has its own 60-px built-ins, drawn at 120, plus "icons36", "icons48" and
//             "items48": sprite_data_hd.cpp.)
// "icons":    17 frames of 24 px (menu + weather; 12 px too)  -> drawn at 24 px.
// "items":    19 frames of 32 px (16 px too)                   -> drawn at 32 px.
// "bg_dawn", "bg_day", "bg_dusk", "bg_night": one 160x58 frame -> drawn at 2x as the scene.
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr uint16_t SPR_KEY = 0xF81F;

// Built-in sheets are stored packed: each frame keeps only the box around its drawn pixels, as
// one byte per pixel indexing the sheet's palette (pal[0] = SPR_KEY). Anything outside a frame's
// box is transparent. Uploaded sheets (.spr) stay plain RGB565.
struct PackedFrame {
  uint8_t x0, y0, w, h;   // the drawn box, in frame pixels (w = 0: an empty frame)
  uint32_t off;           // where its w*h indices start in PackedSheet::idx
};
struct PackedSheet {
  const uint16_t* pal;
  const uint8_t* idx;
  const PackedFrame* frames;
};

struct BuiltinSheet {
  const char* name;
  uint8_t w, h, n;
  const PackedSheet* pk;
};
extern const BuiltinSheet BUILTIN_SHEETS[];
extern const int BUILTIN_SHEET_COUNT;

struct Sheet {
  uint8_t w = 0, h = 0, n = 0;
  bool custom = false;
  const uint16_t* px = nullptr;    // an upload: w*h*n RGB565 pixels
  const PackedSheet* pk = nullptr; // built in
  bool ok() const { return (px || pk) && w && h && n; }
  const void* id() const { return px ? (const void*)px : (const void*)pk; }
};

// One frame's pixels, whichever way the sheet is stored. at() returns SPR_KEY for transparent.
struct FrameReader {
  const uint16_t* px = nullptr;   // plain: the frame's first pixel
  const uint8_t* idx = nullptr;   // packed: the box's first index
  const uint16_t* pal = nullptr;
  int w = 0, x0 = 0, y0 = 0, bw = 0, bh = 0;
  FrameReader(const Sheet& s, int frame) {
    if (!s.ok() || frame < 0 || frame >= s.n) return;
    w = s.w;
    if (s.px) {
      px = s.px + (size_t)frame * s.w * s.h;
      return;
    }
    const PackedFrame& f = s.pk->frames[frame];
    idx = s.pk->idx + f.off;
    pal = s.pk->pal;
    x0 = f.x0; y0 = f.y0; bw = f.w; bh = f.h;
  }
  uint16_t at(int x, int y) const {
    if (px) return px[y * w + x];
    unsigned dx = (unsigned)(x - x0), dy = (unsigned)(y - y0);
    if (dx >= (unsigned)bw || dy >= (unsigned)bh) return SPR_KEY;
    return pal[idx[dy * bw + dx]];
  }
};

enum CreatureFrame { F_IDLE_A, F_IDLE_B, F_HAPPY, F_NO, F_EAT_A, F_EAT_B, F_SLEEP, F_ATTACK, F_COUNT };
enum IconFrame { I_STATUS, I_FEED, I_TRAIN, I_BATTLE, I_LINK, I_CLEAN, I_LIGHTS, I_MEDIC, I_SETTINGS, I_CALL,
                 I_SUN, I_MOON, I_CLOUD, I_RAIN, I_SNOW, I_STORM, I_FOG, I_COUNT };
enum ItemFrame { T_MEAT, T_MEAT1, T_MEAT2, T_PROTEIN, T_PROTEIN1, T_PROTEIN2, T_POOP_A, T_POOP_B, T_PILL, T_HEART,
                 T_HEART_EMPTY, T_SHOT_A, T_SHOT_B, T_ZZZ, T_SICK, T_BANDAGE, T_GRAVE, T_GIFT, T_ENERGY,
                 T_JAR, T_JAR1, T_JAR2,   // the energy treat: full, half, empty (sheets from before it have 19 frames)
                 T_COUNT };

// The sheet to draw for `name`: an uploaded override if there is a valid one, else built in.
const Sheet& sheetGet(const char* name);
// Drop a cached override (after an upload or delete) so the next sheetGet reloads it.
void sheetForget(const char* name);
// The frame to draw for a creature pose, falling back for sheets with fewer frames.
int creatureFrame(const Sheet& s, int pose);
// Pixel scale that makes this sheet its intended on-screen size.
int sheetScale(const Sheet& s, int targetPx);
// Bounding box of a frame's drawn (non-transparent) pixels, in sheet pixels. False if empty.
bool sheetContent(const Sheet& s, int frame, int& x0, int& y0, int& x1, int& y1);

// Validates a .spr blob. Returns the expected frame count for known names (0 = any).
bool sprParse(const uint8_t* data, size_t len, Sheet& out);
bool sprNameOk(const char* name);
// Would this sheet be used for `name`? (frame count and size fit what draws it)
// Why `s` can't be used for `name`, in words; nullptr if it can.
const char* sprWhyNot(const char* name, const Sheet& s);
bool sprAcceptable(const char* name, const Sheet& s);
int builtinFrameCount(const char* name);   // 0 if not a built-in sheet
bool builtinSize(const char* name, int& w, int& n);
bool builtinDims(const char* name, int& w, int& h, int& n);

// Platform hook: read /sprites/<name>.spr into a malloc'd buffer (PSRAM on the board), or map it.
bool sprFsLoad(const char* name, uint8_t** data, size_t* len);
// Releases sprFsLoad's buffer. The default frees it; a host that maps flash overrides it.
void sprFsFree(uint8_t* data);
