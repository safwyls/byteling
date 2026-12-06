// BOOT button gestures, sampled once per frame (platform independent, tested on the desktop).
//   short presses close together form one gesture, decided once the gap has passed:
//     1 = press, 2 = dbl, 3 = triple (4+ = nothing, so mashing doesn't sleep the board)
//   hold >= clearMs = clear (on release), hold > offMs = off (while still held)
#pragma once
#include <stdint.h>

struct ButtonEvents {
  bool press, dbl, triple, clear, off;
  float hold;  // 0..1 progress toward off (sleep), for the bar
};

class ButtonGestures {
 public:
  ButtonGestures(uint32_t gapMs, uint32_t clearMs, uint32_t offMs) : gap_(gapMs), clear_(clearMs), off_(offMs) {}

  ButtonEvents update(bool down, uint32_t now) {
    ButtonEvents e = {};
    if (first_) {  // still holding BOOT from waking up: that press isn't a gesture
      first_ = false;
      if (down) { pressed_ = true; pressMs_ = now; ignore_ = true; }
    }
    if (down && !pressed_) { pressed_ = true; pressMs_ = now; }
    if (pressed_ && down) {
      uint32_t held = now - pressMs_;
      if (held > off_ && !ignore_) e.off = true;
      if (held > 350 && !ignore_) {
        float h = (float)(held - 350) / (float)(off_ - 350);
        e.hold = h > 1.f ? 1.f : h;
      }
    }
    if (!down && pressed_) {
      pressed_ = false;
      uint32_t held = now - pressMs_;
      if (ignore_) {
        ignore_ = false;
      } else if (held >= clear_) {
        e.clear = true;
        burst_ = 0;
      } else if (held > 25 && held < 600) {
        burst_++;
        releaseMs_ = now;
      } else {
        burst_ = 0;  // a half-hold: not a tap, not a clear
      }
    }
    if (burst_ && !down && now - releaseMs_ >= gap_) {
      if (burst_ == 1) e.press = true;
      else if (burst_ == 2) e.dbl = true;
      else if (burst_ == 3) e.triple = true;
      burst_ = 0;
    }
    return e;
  }

 private:
  uint32_t gap_, clear_, off_;
  bool first_ = true, pressed_ = false, ignore_ = false;
  int burst_ = 0;
  uint32_t pressMs_ = 0, releaseMs_ = 0;
};
