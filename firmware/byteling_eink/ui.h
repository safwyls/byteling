// The e-ink UI: screens, menus, animations and games for the Wio Tracker L1 (platform independent;
// the desktop harness drives it too). Same entry points as the colour UI, so the shared command
// API (api.cpp) works unchanged.
#pragma once
#include <stdint.h>
#include "host.h"
#include "pet.h"

struct Input {
  bool up, down, left, right;   // one trackball step each
  bool press;                   // trackball click
  bool back;                    // the user button
  float hold;                   // 0..1 while the trackball is held down
  bool clear;                   // trackball held >= 1.5 s
  uint32_t ms;
};

enum UiAct : uint8_t { UA_MEAT, UA_PROTEIN, UA_TREAT, UA_PILL, UA_CLEAN, UA_LIGHTS_ON, UA_LIGHTS_OFF, UA_MEDIC, UA_ENERGY };
constexpr int UA_COUNT = UA_ENERGY + 1;   // actions, in the API's "act" order (append only)

void uiInit(Pet* pet);
// Updates and draws into the canvas (canvas.h). Returns true if the picture may have changed.
bool uiFrame(const Input& in, const World& w);
bool uiBusy();                  // in a menu, game or animation
bool uiCallingAttention();      // the pet is calling (buzzer, LED, notifications)
bool uiAnimating();             // something is moving: refresh as often as the panel allows
bool uiWantsFull();             // a big change (new screen): use a full refresh to clear ghosting
ActResult uiDo(UiAct a);
const char* uiActName(UiAct a);

// Raw button and joystick state for the input test screen (host provides it).
void hostInputDebug(char lines[][36], int& n);

// From the link layer (LoRa) and the phone (duel/gift over BLE)
void uiLinkChallenged(const LinkPeer& from);
void uiLinkBattle(const Fighter& opponent, uint32_t seed, bool iAmChallenger);
void uiLinkDeclined();
void uiGiftReceived(const char* fromName, uint8_t item);
