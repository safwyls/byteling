// The pet's web page and JSON API on port 80 (device only), at http://byteling-XXXX.local/ (the last
// two bytes of its MAC, shown on Settings > WiFi)
// (or the IP shown in Settings > WiFi). In setup-AP mode the same page is the captive portal.
//
//   GET  /                       the page
//   GET  /api/state | /api/log | /api/settings
//   POST /api/cmd                body: command lines (see api.h); replies with the last reply
//   GET  /api/sprites            the sheets that can be replaced, and which are custom
//   GET  /api/sheet?name=N       the sheet in use, as a .spr file
//   POST /api/sprite?name=N      multipart upload of a .spr file (field "file")
//   DELETE /api/sprite?name=N    back to the built-in art
#pragma once
#include <stdint.h>

void webBegin();
void webPoll();     // main loop
bool webRecentlyUsed(uint32_t withinMs);
