// Byteling for the Seeed Wio Tracker L1 E-Ink (nRF52840, 2.13" 250x122 e-ink, trackball, SX1262).
#pragma once

#define FW_NAME    "Byteling"
#include "version.h"   // FW_VERSION, shared with the other boards
#define BOARD_ID   "wio-eink"

// Screen, used sideways
#define EW 250
#define EH 122

// Layout
#define BAR_H      14          // status bar at the top
#define SCENE_Y0   14          // the scene strip (250 x 90)
#define SCENE_H    90
#define HORIZON_Y  (SCENE_Y0 + 54)
#define FEET_Y     (SCENE_Y0 + 87)
#define MENU_Y     106         // the icon bar at the bottom

// Refresh policy
#define FULL_EVERY_PARTIALS 20       // a full refresh after this many fast ones (clears ghosting)
#define IDLE_STEP_MS        20000    // home screen: the pet moves this often while awake
#define LORA_PEER_TIMEOUT   12000    // forget a nearby Byteling after this long without a beacon
