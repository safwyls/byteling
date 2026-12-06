// The e-ink panel (SSD1680, 122x250). Images are in the panel layout from cv::toPanel.
#pragma once
#include <stdint.h>

void epdBegin();
// Shows an image. full = a complete refresh (slow, flashes, clears ghosting); otherwise a fast one.
bool epdShow(const uint8_t* img, bool full);
