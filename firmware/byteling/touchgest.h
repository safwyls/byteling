// Raw touches -> the game's touch input (ui.h Input): the finger's position while it's down; on
// release, a tap (short, stayed put) where it started or a swipe the way it went; and turns while
// rubbing back and forth (cleaning, petting, the SHAKE game). A rub is neither a tap nor a swipe.
// Shared by the touch boards (main.cpp) and the Android app (host_android.cpp).
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include "ui.h"

struct TouchGestures {
  bool was = false;
  int16_t sx = 0, sy = 0, lx = 0, ly = 0, ex = 0;
  int8_t sdir = 0;
  uint32_t t0 = 0;
  int turns = 0;

  // One sample per frame: whether a finger is down and where (screen pixels).
  void feed(bool down, int16_t x, int16_t y, uint32_t now, int swipePx, Input& in) {
    if (down) {
      if (!was) { sx = lx = ex = x; sy = ly = y; t0 = now; sdir = 0; turns = 0; }
      in.touching = true;
      in.cx = x;
      in.cy = y;
      lx = x;
      ly = y;
      // ex is the far end of the current stroke; coming back 10 px from it is a turn
      if (sdir == 0) {
        if (abs(x - ex) >= 10) { sdir = x > ex ? 1 : -1; ex = x; }
      } else if ((sdir > 0 && x > ex) || (sdir < 0 && x < ex)) {
        ex = x;
      } else if (abs(x - ex) >= 10) {
        sdir = -sdir;
        ex = x;
        turns++;
        in.scrubs++;
      }
    } else if (was) {
      int dx = lx - sx, dy = ly - sy;
      if (turns >= 2) {
        // a rub: nothing on release
      } else if (abs(dx) >= swipePx || abs(dy) >= swipePx) {
        in.swipe = abs(dx) >= abs(dy) ? (dx < 0 ? 'L' : 'R') : (dy < 0 ? 'U' : 'D');
      } else if (now - t0 < 600) {
        in.tap = true;
        in.tx = sx;
        in.ty = sy;
      }
    }
    was = down;
  }
};
