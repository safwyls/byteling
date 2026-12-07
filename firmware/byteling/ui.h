// Screens, menus, animations and minigames (platform independent).
#pragma once
#include <stdint.h>
#include "host.h"
#include "pet.h"

struct Input {
  bool press, dbl, triple, off;   // BOOT gestures (off = held 3 s)
  float hold;                     // 0..1 while BOOT is held
  bool clear;                     // held >= 1 s then released
  bool tiltL, tiltR;              // one step of sideways tilt (auto-repeats while held)
  float jolt;                     // size of this frame's shake, in g
  // Touch boards (after uiSetTouch(true)); the host turns raw touches into these.
  bool touching;                  // a finger is down at (cx, cy), screen pixels
  int16_t cx, cy;
  bool tap;                       // released quickly without moving: a tap at (tx, ty), where it started
  int16_t tx, ty;
  char swipe;                     // released after moving: 'L', 'R', 'U', 'D' = the way the finger went
  uint8_t scrubs;                 // turns made this frame while rubbing back and forth
  uint32_t ms;
};

// Care actions that can also come from the web page or phone app.
enum UiAct : uint8_t { UA_MEAT, UA_PROTEIN, UA_TREAT, UA_PILL, UA_CLEAN, UA_LIGHTS_ON, UA_LIGHTS_OFF, UA_MEDIC, UA_ENERGY };
constexpr int UA_COUNT = UA_ENERGY + 1;   // actions, in the API's "act" order (append only)

void uiInit(Pet* pet);
void uiSetTouch(bool on);                        // a touch screen: touch layouts and gestures
void uiFrame(const Input& in, const World& w);   // update and draw one frame
bool uiBusy();                                   // in a menu, minigame or animation
bool uiWantsRadio();                             // a screen that needs the Wi-Fi radio up (RADIO_ON_DEMAND)
void uiLeaveIdle();                              // close menus/pages left open, so it can sleep
void uiOfferRestore();                           // backups on the SD card and no saved pet: offer them
bool uiCallingAttention();                       // the pet is calling (LED, notifications)
ActResult uiDo(UiAct a);                         // run a care action with its animation
const char* uiActName(UiAct a);

// From the link layer
void uiLinkChallenged(const LinkPeer& from);
void uiLinkBattle(const Fighter& opponent, uint32_t seed, bool iAmChallenger);
void uiLinkDeclined();
void uiGiftReceived(const char* fromName, uint8_t item);
void uiGiftDelivered(bool ok);   // hostLinkGift's gift arrived, or didn't (when hostGiftConfirms())
