// The world behind the pet: an alien horizon that follows the real clock and weather.
#pragma once
#include <stdint.h>
#include "host.h"

constexpr int SCENE_Y0 = 28, SCENE_Y1 = 144;  // between the icon bars
constexpr int GROUND_Y = 138;                 // where feet touch

enum WeatherKind : uint8_t { WX_CLEAR, WX_CLOUDS, WX_RAIN, WX_SNOW, WX_FOG, WX_STORM };
WeatherKind weatherKind(int wmoCode);
int weatherIcon(int wmoCode, bool night);  // IconFrame

// localHour: 0..23 (fractional ok). Draws rows SCENE_Y0..SCENE_Y1-1.
void sceneDraw(const World& w, float localHour, uint32_t ms);
