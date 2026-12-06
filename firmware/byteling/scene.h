// The world behind the pet: an alien horizon that follows the real clock and weather.
#pragma once
#include <stdint.h>
#include "host.h"

#include "gfx.h"

// A tall frame (the AMOLED-1.8's 263 rows) gets the big layout: icon bars 1.5x the size (40 rows,
// 36-px icons), icon tiles for the short menus, larger touch targets.
constexpr bool UI_TALL = gfx::H >= 240;
// How far bar content keeps in from the left and right edges. The AMOLED's corners are rounded,
// so the end icons and the BACK button move in from them; widen this if anything is still clipped.
constexpr int UI_INSET = UI_TALL ? 16 : 0;
// Between the icon bars: 28..144 on 172 rows. The scene is an even number of rows (it's drawn in
// 2x2 blocks); an odd frame height gives the bottom bar the spare row.
constexpr int SCENE_Y0 = UI_TALL ? 40 : 28;
constexpr int SCENE_Y1 = SCENE_Y0 + ((gfx::H - 2 * SCENE_Y0) & ~1);
constexpr int GROUND_Y = SCENE_Y1 - 6;                // where feet touch
// Rows of scene above the standard 116 (0 on the 172-row boards). The painted backgrounds are 116
// rows tall and sit at the bottom; on a taller frame the sky above them is extended.
constexpr int SCENE_EXTRA = SCENE_Y1 - SCENE_Y0 - 116;
static_assert(SCENE_EXTRA >= 0 && SCENE_EXTRA % 2 == 0, "scene is drawn in 2x2 blocks");

enum WeatherKind : uint8_t { WX_CLEAR, WX_CLOUDS, WX_RAIN, WX_SNOW, WX_FOG, WX_STORM };
WeatherKind weatherKind(int wmoCode);
int weatherIcon(int wmoCode, bool night);  // IconFrame

// localHour: 0..23 (fractional ok). Draws rows SCENE_Y0..SCENE_Y1-1.
void sceneDraw(const World& w, float localHour, uint32_t ms);
