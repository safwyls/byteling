// The Byteling mark: three pixels trailing into a "b". Drawn from rectangles, so it scales to any
// height. Source units (the artwork is 271 x 223): two squares on a diagonal, one below, and the
// b's stem and bowl with its counter left open.
#pragma once
#include "gfx.h"

namespace logo {

constexpr int SRC_W = 271, SRC_H = 223;

// Width for a given height, so callers can centre it.
inline int width(int h) { return (SRC_W * h + SRC_H / 2) / SRC_H; }

inline void draw(int x, int y, int h, uint16_t c) {
  // {x0, y0, x1, y1} in source units
  static const int16_t R[][4] = {
      {0, 82, 46, 127},     // pixel, lower left
      {46, 36, 92, 82},     // pixel, upper right of it
      {91, 127, 137, 173},  // pixel, below
      {167, 0, 192, 223},   // b: stem and left of the bowl
      {192, 74, 271, 97},   // bowl top
      {192, 198, 271, 223}, // bowl bottom
      {245, 97, 271, 198},  // bowl right
  };
  auto sx = [&](int v) { return x + (v * h + SRC_H / 2) / SRC_H; };
  auto sy = [&](int v) { return y + (v * h + SRC_H / 2) / SRC_H; };
  for (const auto& r : R) gfx::rect(sx(r[0]), sy(r[1]), sx(r[2]) - sx(r[0]), sy(r[3]) - sy(r[1]), c);
}

}  // namespace logo
