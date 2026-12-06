// ST7789 on the 1.47B, driven sideways: 320 x 172 landscape.
#pragma once
#include <stdint.h>

void lcdBegin(bool flip);
void lcdSetFlip(bool flip);          // rotate 180 degrees
// Send a full 320x172 frame. The framebuffer can live in PSRAM: it's copied through two
// small internal DMA buffers, so it's free to draw into again as soon as this returns.
void lcdPush(const uint16_t* fb);
void lcdBacklight(uint8_t level);    // 0..255
void lcdSleep();                     // panel off, for deep sleep
