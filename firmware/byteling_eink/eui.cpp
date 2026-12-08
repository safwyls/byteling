// The e-ink UI. Everything is drawn into the 4-grey canvas; the host decides when to push it to
// the panel. E-ink can't animate smoothly, so motion is a few deliberate steps (about half a
// second each), and the games are turn based instead of timing based.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "battle.h"
#include "canvas.h"
#include "config.h"
#include "gsprites.h"
#include "ui.h"
#include "history.h"

using namespace cv;

namespace {

enum Scr { S_HOME, S_STATUS, S_MENU, S_INFO, S_ANIM, S_TRAIN, S_BATTLE, S_LINK, S_EVOLVE, S_DEATH, S_MSG, S_PROMPT,
           S_INPUT, S_HISTORY };
int histPage = 0;
bool histFromDeath = false;
enum MenuId { M_FEED, M_BATTLE, M_SETTINGS, M_PEER, M_NEWEGG };
enum AnimKind { A_EAT, A_REFUSE, A_CLEAN, A_HEAL, A_HAPPY, A_SAD, A_GIFT };
enum Phase { PH_NIGHT, PH_DAWN, PH_DAY, PH_DUSK };
enum Wx { WX_CLEAR, WX_CLOUDS, WX_RAIN, WX_SNOW, WX_FOG, WX_STORM };

constexpr int SLOTS = 10;               // 9 actions + the call light
constexpr int STEP_MS = 520;            // one animation step
constexpr int STATUS_PAGES = 5;

Pet* P = nullptr;
const World* Wd = nullptr;
Scr scr = S_HOME;
uint32_t now = 0, t0 = 0;
int cursor = 0;
bool bigChange = true;

// home
int petX = EW / 2;
bool petRight = false;
uint32_t nextStep = 0;
bool idleB = false;

// menu
MenuId menuId;
const char* menuTitle = "";
char menuItems[16][24];
int menuCount = 0, menuSel = 0, menuTop = 0;
UiAct feedActs[4];   // the feed menu's rows (treats and energy only show when it has some)
uint32_t peerUid = 0;
char peerName[12] = "";

// info / message / prompt
char infoLines[6][36];
int infoCount = 0;
char msg1[32], msg2[32];
uint32_t msgUntil = 0;
Scr msgReturn = S_HOME;
LinkPeer prompter;
uint32_t promptAt = 0;
int statusPage = 0;

// animation
AnimKind anim;
int animItem = 0, animSteps = 4;
char animText[32] = "";

// training: pick high or low; the dummy guards one side at random
int trRound = 0, trHits = 0, trPick = -1, trGuard = 0;
uint32_t trAt = 0;

// battle
struct Bt {
  Fighter me, opp;
  BattleResult r;
  bool link, iAmA, applied, hurt;
  uint32_t seed;
  int phase;   // 0 intro, 1 aim (computer battles), 2 rounds, 3 result
  int bonus, pick, guard;
} bt;

// evolution
int evoFrom = -1, evoTo = -1;

// link
uint32_t waitUntil = 0;
bool waiting = false;

const char* const ICON_TITLES[SLOTS] = {"STATUS", "FEED", "TRAIN", "BATTLE", "LINK", "CLEAN", "LIGHTS", "MEDIC",
                                        "SETTINGS", "CALL"};

// ---- helpers ---------------------------------------------------------------------
const GSheet& icons() { return gsheet("icons"); }
const GSheet& items() { return gsheet("items"); }
// Tinted Glytch and Bitrot draw as the plain ones: four greys have no hue to change.
const GSheet& creature(int species) { return gsheet(SPECIES[speciesBase(species)].sheet); }

const char* petName() { return gSettings.nick[0] ? gSettings.nick : petSpecies(*P).name; }

float localHour() {
  int64_t t = (int64_t)Wd->now + Wd->tz;
  int64_t d = t % 86400;
  if (d < 0) d += 86400;
  return d / 3600.f;
}

Phase phaseOf(float h) {
  if (h >= 5.f && h < 7.f) return PH_DAWN;
  if (h >= 7.f && h < 18.f) return PH_DAY;
  if (h >= 18.f && h < 20.f) return PH_DUSK;
  return PH_NIGHT;
}

Wx wxOf(int c) {
  if (c <= 0) return WX_CLEAR;
  if (c <= 3) return WX_CLOUDS;
  if (c == 45 || c == 48) return WX_FOG;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return WX_SNOW;
  if (c >= 95) return WX_STORM;
  return WX_RAIN;
}

int weatherIcon(int c, bool night) {
  switch (wxOf(c)) {
    case WX_CLOUDS: return c == 1 ? (night ? I_MOON : I_SUN) : I_CLOUD;
    case WX_RAIN: return I_RAIN;
    case WX_SNOW: return I_SNOW;
    case WX_FOG: return I_FOG;
    case WX_STORM: return I_STORM;
    default: return night ? I_MOON : I_SUN;
  }
}

uint32_t hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352d;
  x ^= x >> 15;
  x *= 0x846ca68b;
  x ^= x >> 16;
  return x;
}

int step() { return (int)((now - t0) / STEP_MS); }

// Draw a creature standing on the ground, centred on cx.
void drawCreature(int species, int cx, int pose, bool faceRight, Mode m = M_HALO, int dy = 0) {
  const GSheet& s = creature(species);
  sprite(s, gframe(s, pose), cx - s.w / 2, FEET_Y - s.h + 1 + dy, faceRight, m);
}

// The top of the creature's drawn pixels (for icons above its head).
int creatureTop(int species, int pose) {
  const GSheet& s = creature(species);
  int f = gframe(s, pose);
  for (int y = 0; y < s.h; y++)
    for (int x = 0; x < s.w; x++)
      if (gpx(s, f, x, y) >= 0) return FEET_Y - s.h + 1 + y;
  return FEET_Y - s.h;
}

// An item sheet uploaded before the energy treat's jar has 19 frames: the bolt stands in for it.
void drawItem(int f, int x, int y, bool flip = false, Mode m = M_HALO) {
  const GSheet& s = items();
  sprite(s, f >= T_JAR && f >= s.n ? T_ENERGY : f, x, y, flip, m);
}

void hearts(int x, int y, int full, int max) {
  for (int i = 0; i < max; i++) drawItem(i < full ? T_HEART : T_HEART_EMPTY, x + i * 26, y, false, M_NORMAL);
}

// ---- the scene ------------------------------------------------------------------
void drawScene(bool lightsOut) {
  float h = localHour();
  Phase ph = phaseOf(h);
  static const char* BG[4] = {"bg_night", "bg_dawn", "bg_day", "bg_dusk"};
  const GSheet& bg = gsheet(BG[ph]);
  if (bg.g) sprite(bg, 0, 0, SCENE_Y0);
  else rect(0, SCENE_Y0, EW, SCENE_H, 3);
  if (lightsOut) {
    rect(0, SCENE_Y0, EW, SCENE_H, 0);
    return;
  }
  Wx wx = wxOf(Wd->weatherCode);
  int skyH = HORIZON_Y - SCENE_Y0;
  uint8_t ink = ph == PH_NIGHT ? 3 : 0;
  if (wx == WX_CLOUDS || wx == WX_RAIN || wx == WX_STORM || wx == WX_SNOW) {
    // a few flat clouds across the top of the sky
    for (int i = 0; i < 4; i++) {
      int cx = 30 + i * 62 + (int)(hash(i + 7) % 20), cy = SCENE_Y0 + 6 + (int)(hash(i + 3) % 10);
      rect(cx - 18, cy + 4, 36, 7, 2);
      rect(cx - 10, cy, 20, 5, 2);
      hline(cx - 18, cy + 11, 36, 1);
    }
  }
  if (wx == WX_RAIN || wx == WX_STORM) {
    for (int i = 0; i < 70; i++) {
      uint32_t r = hash(i * 31 + (now / 60000));
      int x = (int)(r % EW), y = SCENE_Y0 + 20 + (int)((r >> 8) % (SCENE_H - 24));
      put(x, y, ink);
      put(x - 1, y + 1, ink);
      put(x - 2, y + 2, ink);
    }
  }
  if (wx == WX_STORM) {
    int x = 180, y = SCENE_Y0 + 14;
    for (int i = 0; i < 6; i++) { rect(x, y, 2, 6, ink); x += (i & 1) ? 3 : -4; y += 6; }
  }
  if (wx == WX_SNOW) {
    for (int i = 0; i < 50; i++) {
      uint32_t r = hash(i * 17 + 99);
      int x = (int)(r % EW), y = SCENE_Y0 + 18 + (int)((r >> 8) % (SCENE_H - 22));
      rect(x, y, 2, 2, 3);
      put(x + 2, y + 1, 1);
    }
  }
  if (wx == WX_FOG) {
    for (int b = 0; b < 3; b++) rect(0, SCENE_Y0 + skyH - 14 + b * 9, EW, 4, 2);
  }
}

void drawStatusBar() {
  rect(0, 0, EW, BAR_H, 3);
  hline(0, BAR_H - 1, EW, 0);
  char b[16];
  float h = localHour();
  // Sped up, the minutes would change every second and force a panel refresh each time;
  // show them in 10-minute steps instead.
  int mins = (int)(h * 60) % 60;
  if (gSettings.speed > 1) mins -= mins % 10;
  snprintf(b, sizeof b, "%02d:%02d%s", (int)h, mins, Wd->timeOk ? "" : "?");
  text(3, 3, b, 0);
  int x = 52;
  if (Wd->weatherCode >= 0) {
    sprite(icons(), weatherIcon(Wd->weatherCode, h < 6.f || h >= 19.f), x, -1);
    if (gSettings.tempF) snprintf(b, sizeof b, "%dF", (int)lroundf(Wd->tempC * 1.8f + 32.f));
    else snprintf(b, sizeof b, "%dC", (int)lroundf(Wd->tempC));
    text(x + 18, 3, b, 0);
  }
  // middle: the pet's name, or that it's calling
  if (P->alive) textCentered(EW / 2 + 14, 3, petCalling(*P) ? "! CALLING !" : petName(), 0);
  // right: radios and battery
  int r = EW - 3;
  if (Wd->battPct >= 0) {
    r -= 16;
    frame(r, 3, 13, 7, 0);
    rect(r + 13, 5, 2, 3, 0);
    rect(r + 2, 5, Wd->battPct * 9 / 100, 3, 0);
    r -= 4;
    if (Wd->battCharging) {  // a small bolt
      static const char* const B[7] = {"...##", "..##.", ".##..", "#####", "..##.", ".##..", "##..."};
      r -= 5;
      for (int y = 0; y < 7; y++)
        for (int x = 0; x < 5; x++)
          if (B[y][x] == '#') rect(r + x, 3 + y, 1, 1, 0);
      r -= 3;
    }
  }
  if (Wd->ble) { r -= textWidth("BT"); text(r, 3, "BT", 0); r -= 4; }
  if (Wd->peerCount) { r -= textWidth("LR"); text(r, 3, "LR", 0); }
}

void drawMenuBar() {
  rect(0, MENU_Y - 2, EW, EH - MENU_Y + 2, 3);
  hline(0, MENU_Y - 2, EW, 0);
  for (int i = 0; i < SLOTS; i++) {
    int cx = 12 + i * 25;
    bool sel = scr == S_HOME && cursor == i;
    bool calling = i == 9 && P && petCalling(*P);
    if (sel) { rect(cx - 11, MENU_Y - 1, 23, 17, 0); rect(cx - 9, MENU_Y + 1, 19, 13, 3); }
    sprite(icons(), i == 9 ? I_CALL : i, cx - 8, MENU_Y, false, (i == 9 && !calling) ? M_DARK : M_NORMAL);
  }
}

// ---- screens -------------------------------------------------------------------
void go(Scr s) {
  if (scr == S_LINK && s != S_LINK && s != S_MSG && s != S_BATTLE && s != S_MENU && s != S_PROMPT) hostLinkScan(false);
  if (s != scr && (s == S_HOME || scr == S_HOME || s == S_EVOLVE || s == S_DEATH || s == S_BATTLE)) bigChange = true;
  scr = s;
  t0 = now;
}

void message(const char* a, const char* b = "", uint32_t ms = 1800, Scr back = S_HOME) {
  snprintf(msg1, sizeof msg1, "%s", a);
  snprintf(msg2, sizeof msg2, "%s", b);
  msgUntil = now + ms;
  msgReturn = back;
  go(S_MSG);
}

void startAnim(AnimKind k, int item = 0, int steps = 4, const char* txt = "") {
  anim = k;
  animItem = item;
  animSteps = steps;
  snprintf(animText, sizeof animText, "%s", txt);
  go(S_ANIM);
}

void openMenu(MenuId id, const char* title);

void refusal(ActResult r) {
  switch (r) {
    case ACT_ASLEEP: message("ZZZ...", "IT'S ASLEEP"); break;
    case ACT_NOT_NEEDED: message("NOT NEEDED"); break;
    case ACT_DEAD: break;
    case ACT_NO_ENERGY: message("TOO TIRED", "LET IT SLEEP"); break;
    case ACT_SICK: startAnim(A_REFUSE, 0, 3, "IT FEELS SICK"); break;
    default: startAnim(A_REFUSE, 0, 3); break;
  }
}

void info(const char* const* lines, int n) {
  infoCount = n < 6 ? n : 6;
  for (int i = 0; i < infoCount; i++) snprintf(infoLines[i], sizeof infoLines[i], "%s", lines[i]);
  go(S_INFO);
}

// ---- care ----------------------------------------------------------------------
ActResult doAct(UiAct a) {
  ActResult r = ACT_OK;
  switch (a) {
    case UA_MEAT:
      r = petFeedMeat(*P);
      if (r == ACT_OK || r == ACT_OVERFED) startAnim(A_EAT, T_MEAT, 5, r == ACT_OVERFED ? "SO FULL..." : "");
      else refusal(r);
      break;
    case UA_PROTEIN:
      r = petFeedProtein(*P);
      if (r == ACT_OK || r == ACT_OVERFED) startAnim(A_EAT, T_PROTEIN, 5, r == ACT_OVERFED ? "TOO MUCH!" : "");
      else refusal(r);
      break;
    case UA_TREAT:
      r = petUseItem(*P, ITEM_TREAT);
      if (r == ACT_OK) startAnim(A_EAT, T_GIFT, 5, "A TREAT!");
      else refusal(r);
      break;
    case UA_PILL:
      r = petUseItem(*P, ITEM_PILL);
      if (r == ACT_OK) startAnim(A_HEAL, T_PILL, 4);
      else refusal(r);
      break;
    case UA_ENERGY:
      r = petUseItem(*P, ITEM_ENERGY);
      if (r == ACT_OK) startAnim(A_EAT, T_JAR, 5, "ENERGY UP!");
      else if (r == ACT_NOT_NEEDED) message("ENERGY'S", "ALREADY FULL");
      else refusal(r);
      break;
    case UA_MEDIC:
      r = petMedic(*P);
      if (r == ACT_OK) startAnim(A_HEAL, T_PILL, 4);
      else refusal(r);
      break;
    case UA_CLEAN:
      if (P->poop == 0) { r = ACT_NOT_NEEDED; refusal(r); break; }
      startAnim(A_CLEAN, 0, 4);
      break;
    case UA_LIGHTS_ON: petSetLights(*P, true); break;
    case UA_LIGHTS_OFF: petSetLights(*P, false); break;
  }
  hostSave();
  return r;
}

// ---- menus ---------------------------------------------------------------------
void addItem(const char* s) {
  if (menuCount < 16) snprintf(menuItems[menuCount++], sizeof menuItems[0], "%s", s);
}

void buildSettings() {
  char b[24];
  menuCount = 0;
  // read when the menu opens (a live reading would redraw the panel every few seconds)
  if (Wd->battV < 2.5f) snprintf(b, sizeof b, "BATTERY: NONE");
  else if (Wd->battPct < 0) snprintf(b, sizeof b, "BATT %.2fV", Wd->battV);
  else if (Wd->battCharging) snprintf(b, sizeof b, "BATT %d%% CHG %.2fV", Wd->battPct, Wd->battV);
  else snprintf(b, sizeof b, "BATT %d%% %.2fV", Wd->battPct, Wd->battV);
  addItem(b);
  float h = localHour();
  snprintf(b, sizeof b, "CLOCK %02d:%02d%s", (int)h, (int)(h * 60) % 60, Wd->timeOk ? "" : "?");
  addItem(b);
  snprintf(b, sizeof b, "SPEED X%d", gSettings.speed);
  addItem(b);
  snprintf(b, sizeof b, "SOUND %s", gSettings.sound ? "ON" : "OFF");
  addItem(b);
  snprintf(b, sizeof b, "LORA %s", gSettings.loraBand ? "EU 869" : "US 915");
  addItem(b);
  snprintf(b, sizeof b, "WEATHER FX %s", gSettings.weatherFx ? "ON" : "OFF");
  addItem(b);
  addItem(gSettings.tempF ? "TEMP IN F" : "TEMP IN C");
  snprintf(b, sizeof b, "LEVEL %s", difficultyName(gSettings.difficulty));
  addItem(b);
  snprintf(b, sizeof b, "MORTAL %s", gSettings.mortal ? "ON" : "OFF");
  addItem(b);
  addItem("FLIP SCREEN");
  addItem("NEW EGG");
  addItem("ABOUT");
  addItem("PAST PETS");
  addItem("INPUT TEST");
}

void openMenu(MenuId id, const char* title) {
  menuId = id;
  menuTitle = title;
  menuCount = 0;
  menuSel = menuTop = 0;
  char b[24];
  switch (id) {
    case M_FEED:
      addItem("MEAT");
      addItem("PROTEIN");
      feedActs[0] = UA_MEAT;
      feedActs[1] = UA_PROTEIN;
      if (P->items[ITEM_TREAT]) { feedActs[menuCount] = UA_TREAT; snprintf(b, sizeof b, "TREAT X%d", P->items[ITEM_TREAT]); addItem(b); }
      if (P->energyTreats) { feedActs[menuCount] = UA_ENERGY; snprintf(b, sizeof b, "ENERGY X%d", P->energyTreats); addItem(b); }
      break;
    case M_BATTLE: addItem("VS WILD"); addItem("VS FRIEND (LORA)"); break;
    case M_SETTINGS: buildSettings(); break;
    case M_PEER: addItem("BATTLE"); addItem("GIFT TREAT"); addItem("GIFT PILL"); addItem("GIFT ENERGY"); break;
    case M_NEWEGG: addItem("NO, KEEP IT"); addItem("YES, START OVER"); break;
  }
  go(S_MENU);
}

void startBattle(const Fighter& opp, uint32_t seed, bool link, bool iAmA) {
  memset(&bt, 0, sizeof bt);
  bt.me.species = P->species;
  bt.me.strength = P->strength;
  bt.me.effort = (uint8_t)petEffort(*P);
  bt.me.power = (uint16_t)petPower(*P);
  strncpy(bt.me.name, petName(), sizeof bt.me.name - 1);
  bt.opp = opp;
  bt.link = link;
  bt.iAmA = iAmA;
  bt.seed = seed;
  bt.pick = -1;
  bt.guard = (int)(hash(seed) & 1);
  go(S_BATTLE);
}

bool explainNoBattle() {
  if (petCanBattle(*P)) return false;
  if (petSpecies(*P).stage < ST_CHILD) message("TOO YOUNG", "TO BATTLE");
  else if (P->sick || P->injured) message("IT NEEDS", "MEDICINE FIRST");
  else if (P->asleep) message("ZZZ...", "IT'S ASLEEP");
  else message("NO ENERGY", "SLEEP OR PROTEIN");
  return true;
}

void cpuBattle() {
  if (explainNoBattle()) return;
  uint32_t seed = hostRandom();
  startBattle(battleCpu(petSpecies(*P).stage, seed), seed, false, true);
}

void startTraining() {
  if (!P->alive || petSpecies(*P).stage < ST_BABY2) { message("TOO YOUNG", "TO TRAIN"); return; }
  if (P->asleep) { message("ZZZ...", "IT'S ASLEEP"); return; }
  trRound = trHits = 0;
  trPick = -1;
  trGuard = (int)(hostRandom() & 1);
  go(S_TRAIN);
}

void menuSelect() {
  int i = menuSel;
  switch (menuId) {
    case M_FEED:
      if (i < 4) doAct(feedActs[i]);
      break;
    case M_BATTLE:
      if (i == 0) cpuBattle();
      else { hostLinkScan(true); waiting = false; cursor = 4; go(S_LINK); }
      break;
    case M_PEER:
      if (i == 0) {
        if (explainNoBattle()) break;
        hostLinkChallenge(peerUid);
        waiting = true;
        waitUntil = now + 20000;
        go(S_LINK);
      } else {
        uint8_t item = (uint8_t)(i - 1);   // GIFT TREAT, GIFT PILL, GIFT ENERGY
        if (!hostLinkGift(peerUid, item)) {
          message("ONE GIFT EVERY", "20 MINUTES", 1800, S_LINK);
          break;
        }
        petLog(*P, EV_GIFT_OUT, item);
        hostSave();
        message("GIFT SENT!", peerName, 1800, S_LINK);
      }
      break;
    case M_NEWEGG:
      if (i == 1) { hostNewEgg(); cursor = 0; }
      go(S_HOME);
      break;
    case M_SETTINGS:
      switch (i) {
        case 0: { int keep = menuSel; buildSettings(); menuSel = keep; return; }  // battery: read it again
        case 1:
          hostWifiSync();   // e-ink board: ask the phone app and the GPS for the time
          message(Wd->timeOk ? "CLOCK IS SET" : "SETTING CLOCK", Wd->ble ? "FROM THE PHONE" : "OPEN THE APP OR WAIT FOR GPS",
                  2200, S_MENU);
          break;
        case 2: gSettings.speed = gSettings.speed == 1 ? 10 : (gSettings.speed == 10 ? 60 : 1); break;
        case 3: gSettings.sound ^= 1; break;
        case 4: gSettings.loraBand ^= 1; break;
        case 5: gSettings.weatherFx ^= 1; break;
        case 6: gSettings.tempF ^= 1; break;
        case 7: { static const uint8_t NX[DIFF_COUNT] = {DIFF_HARD, DIFF_NORMAL, DIFF_EASY};
                  gSettings.difficulty = NX[gSettings.difficulty < DIFF_COUNT ? gSettings.difficulty : 0]; break; }
        case 8: gSettings.mortal ^= 1; break;
        case 9: gSettings.flip ^= 1; bigChange = true; break;
        case 10: openMenu(M_NEWEGG, "START OVER?"); return;
        case 11: {
          char a[36], b[36];
          snprintf(a, sizeof a, "%s %s  E-INK", FW_NAME, FW_VERSION);
          snprintf(b, sizeof b, "GENERATION %d", P->generation);
          // apName holds the Bluetooth status on this board (it has no WiFi access point)
          const char* L[] = {a, b, Wd->apName[0] ? Wd->apName : "BLUETOOTH: NOT STARTED", Wd->ble ? "PHONE CONNECTED" : "NO PHONE CONNECTED",
                             "FRIENDS: LORA RADIO"};
          info(L, 5);
          return;
        }
        case 12: histPage = 0; histFromDeath = false; go(S_HISTORY); return;
        case 13: go(S_INPUT); return;
      }
      hostApplySettings();
      hostSave();
      { int keep = menuSel; buildSettings(); menuSel = keep; }
      break;
  }
}

void drawMenu() {
  int x = 30, y = SCENE_Y0 + 2, w = EW - 60, rows = 5;
  panel(x, y, w, 86);
  text(x + 8, y + 5, menuTitle, 0);
  hline(x + 4, y + 14, w - 8, 0);
  if (menuSel < menuTop) menuTop = menuSel;
  if (menuSel >= menuTop + rows) menuTop = menuSel - rows + 1;
  for (int r = 0; r < rows && menuTop + r < menuCount; r++) {
    int i = menuTop + r, yy = y + 19 + r * 13;
    bool sel = i == menuSel;
    if (sel) rect(x + 4, yy - 2, w - 8, 11, 0);
    text(x + 10, yy, menuItems[i], sel ? 3 : 0);
  }
  if (menuTop > 0) text(x + w - 12, y + 5, "^", 0);
  if (menuTop + rows < menuCount) text(x + w - 12, y + 76, "V", 0);
}

// ---- status pages --------------------------------------------------------------
void drawStatus() {
  panel(4, SCENE_Y0 + 1, EW - 8, SCENE_H - 2);
  int x = 12, y = SCENE_Y0 + 7;
  char b[36];
  const Species& s = petSpecies(*P);
  switch (statusPage) {
    case 0: {
      text(x, y, petName(), 0, 2);
      text(x, y + 20, stageName(s.stage), 0);
      snprintf(b, sizeof b, "AGE %dD   %dG", petAgeDays(*P), P->weight);
      text(x, y + 34, b, 0);
      snprintf(b, sizeof b, "GENERATION %d", P->generation);
      text(x, y + 48, b, 1);
      const GSheet& sh = creature(P->species);
      sprite(sh, gframe(sh, F_IDLE_A), EW - 16 - sh.w, SCENE_Y0 + 8);
      break;
    }
    case 1:
      text(x, y, "HUNGER", 0);
      hearts(x, y + 10, P->hunger, 4);
      text(x, y + 40, "STRENGTH", 0);
      hearts(x, y + 50, P->strength, 4);
      break;
    case 2:
      text(x, y, "EFFORT", 0);
      hearts(x, y + 10, petEffort(*P), 4);
      text(x, y + 40, "ENERGY", 0);
      for (int i = 0; i < P->energy && i < 8; i++) drawItem(T_ENERGY, x + i * 26, y + 50, false, M_NORMAL);
      if (!P->energy) text(x, y + 56, "EMPTY", 1);
      break;
    case 3: {
      int pct = P->battles ? P->wins * 100 / P->battles : 0;
      snprintf(b, sizeof b, "BATTLES %d  WON %d", P->battles, P->wins);
      text(x, y, b, 0);
      snprintf(b, sizeof b, "WIN RATE %d%%", pct);
      text(x, y + 14, b, 0);
      snprintf(b, sizeof b, "TRAINED %d", P->trainings);
      text(x, y + 28, b, 0);
      snprintf(b, sizeof b, "CARE MISSES %d", P->mistakes);
      text(x, y + 42, b, 0);
      snprintf(b, sizeof b, "LIFETIME %dW / %dB", P->totalWins, P->totalBattles);
      text(x, y + 56, b, 1);
      break;
    }
    case 4: {
      text(x, y, "NEXT FORM", 0);
      if (s.evolveMin) {
        if (P->stageMin < s.evolveMin) {
          uint32_t left = s.evolveMin - P->stageMin;
          if (left >= 1440) snprintf(b, sizeof b, "IN %luD %luH", (unsigned long)(left / 1440), (unsigned long)(left % 1440 / 60));
          else if (left >= 60) snprintf(b, sizeof b, "IN %luH %luM", (unsigned long)(left / 60), (unsigned long)(left % 60));
          else snprintf(b, sizeof b, "IN %lu MIN", (unsigned long)left);
          text(x, y + 14, b, 0, 2);
        } else {
          text(x, y + 14, "WHEN IT'S READY", 0);
          text(x, y + 28, "(WIN MORE BATTLES)", 1);
        }
      } else {
        text(x, y + 14, "FINAL FORM", 0, 2);
      }
      snprintf(b, sizeof b, "TREAT %d  PILL %d  ENERGY %d", P->items[ITEM_TREAT], P->items[ITEM_PILL], P->energyTreats);
      text(x, y + 56, b, 0);
      break;
    }
  }
  snprintf(b, sizeof b, "%d/%d", statusPage + 1, STATUS_PAGES);
  text(EW - 12 - textWidth(b), SCENE_Y0 + SCENE_H - 12, b, 1);
}

// ---- home ----------------------------------------------------------------------
void drawPoops() {
  for (int i = 0; i < P->poop && i < 4; i++) drawItem(((now / 20000 + i) & 1) ? T_POOP_B : T_POOP_A, EW - 30 - i * 24, FEET_Y - 22);
}

void drawWorld(bool withPet = true) {
  bool dark = !P->lightsOn && P->asleep;
  drawScene(dark);
  if (!P->alive) return;
  if (!dark) drawPoops();
  if (!withPet) return;
  int pose = P->asleep ? F_SLEEP : (idleB ? F_IDLE_B : F_IDLE_A);
  drawCreature(P->species, petX, pose, petRight, dark ? M_OUTLINE : M_HALO);
  int top = creatureTop(P->species, pose);
  int ix = petX + 14, iy = top - 26 < SCENE_Y0 + 1 ? SCENE_Y0 + 1 : top - 26;
  if (P->asleep) drawItem(T_ZZZ, ix, iy, false, dark ? M_OUTLINE : M_HALO);
  else if (P->sick) drawItem(T_SICK, ix, iy);
  else if (P->injured) drawItem(T_BANDAGE, ix, iy);
}

void homeStep() {
  if (now < nextStep || P->asleep || !P->alive) return;
  nextStep = now + IDLE_STEP_MS;
  idleB = !idleB;
  uint32_t r = hostRandom();
  if ((r & 3) == 0) return;  // sometimes it just stands there
  int target = 50 + (int)((r >> 4) % (EW - 100));
  if (P->poop && target > EW - 40 - P->poop * 24) target = EW - 60 - P->poop * 24;  // stays off its mess
  petRight = target > petX;
  petX = target;
}

void homeInput(const Input& in) {
  if (in.right) cursor = (cursor + 1) % SLOTS;
  if (in.left) cursor = (cursor + SLOTS - 1) % SLOTS;
  if (!in.press || !P->alive) return;
  switch (cursor) {
    case 0: statusPage = 0; go(S_STATUS); break;
    case 1: openMenu(M_FEED, "FEED"); break;
    case 2: startTraining(); break;
    case 3: openMenu(M_BATTLE, "BATTLE"); break;
    case 4: hostLinkScan(true); waiting = false; go(S_LINK); break;
    case 5: doAct(UA_CLEAN); break;
    case 6: doAct(P->lightsOn ? UA_LIGHTS_OFF : UA_LIGHTS_ON); bigChange = true; break;
    case 7: doAct(UA_MEDIC); break;
    case 8: openMenu(M_SETTINGS, "SETTINGS"); break;
    case 9:
      if (petCalling(*P)) {
        const char* why = P->hunger == 0 ? "IT'S HUNGRY" : P->strength == 0 ? "IT WANTS TO PLAY"
                          : (P->asleep && P->lightsOn) ? "TURN THE LIGHTS OFF" : "IT NEEDS YOU";
        message("CALLING:", why, 2200);
      } else {
        message("ALL GOOD", "NOTHING NEEDED", 1600);
      }
      break;
  }
}

// ---- animations ----------------------------------------------------------------
void drawAnim() {
  int st = step();
  drawWorld(false);
  int cx = petX;
  int top = creatureTop(P->species, F_IDLE_A);
  int sideX = cx - 66, sideY = (top + FEET_Y) / 2 - 12;
  switch (anim) {
    case A_EAT: {
      int bite = st > 2 ? 2 : st;
      if (st < 3) drawItem(animItem == T_GIFT ? T_GIFT : animItem + bite, sideX, sideY);
      int pose = st >= 3 ? F_HAPPY : ((st & 1) ? F_EAT_B : F_EAT_A);
      drawCreature(P->species, cx, pose, false);
      break;
    }
    case A_REFUSE:
      drawItem(T_MEAT, sideX, sideY);
      drawCreature(P->species, cx + ((st & 1) ? 4 : -4), F_NO, st & 1);
      break;
    case A_CLEAN: {
      int waveX = EW - (st + 1) * EW / 3;
      for (int i = 0; i < P->poop && i < 4; i++) {
        int x = EW - 30 - i * 24;
        if (x < waveX) drawItem(T_POOP_A, x, FEET_Y - 22);
      }
      drawCreature(P->species, cx, st >= 2 ? F_HAPPY : F_IDLE_A, false);
      for (int k = 0; k < 6; k++) rect(waveX + k * 4, SCENE_Y0 + 10, 2, SCENE_H - 12, k & 1 ? 2 : 0);
      if (st >= 3 && P->poop) { petClean(*P); hostSave(); }
      break;
    }
    case A_HEAL: {
      if (st < 2) drawItem(T_PILL, cx - 12, SCENE_Y0 + 4 + st * 24);
      drawCreature(P->species, cx, st < 2 ? F_IDLE_A : F_HAPPY, false);
      if (st >= 2)
        for (int i = 0; i < 6; i++) {
          float a = i * 1.047f + st;
          rect(cx + (int)(42 * cosf(a)), FEET_Y - 32 + (int)(26 * sinf(a)), 3, 3, 0);
        }
      break;
    }
    case A_HAPPY:
    case A_SAD:
      drawCreature(P->species, cx, anim == A_HAPPY ? F_HAPPY : F_NO, false, M_HALO, anim == A_HAPPY && (st & 1) ? -6 : 0);
      break;
    case A_GIFT:
      drawCreature(P->species, cx, st >= 2 ? F_HAPPY : F_IDLE_A, false);
      drawItem(animItem ? animItem : T_GIFT, sideX, FEET_Y - 24 - (st >= 2 ? (st - 1) * 12 : 0));
      break;
  }
  if (animText[0]) label(EW / 2, SCENE_Y0 + 5, animText);
  if (st >= animSteps) go(S_HOME);
}

// ---- training ------------------------------------------------------------------
// The pet attacks high or low; the dummy guards one side. Three rounds, two hits to pass.
void drawDummy(int cx, int guard, bool shown, bool hit) {
  int y0 = FEET_Y - 52;
  rect(cx - 2, y0 + 10, 4, 42, 1);              // post
  rect(cx - 9, y0, 18, 22, 2);                  // head target
  frame(cx - 9, y0, 18, 22, 0);
  rect(cx - 9, y0 + 26, 18, 18, 2);             // body target
  frame(cx - 9, y0 + 26, 18, 18, 0);
  if (shown) {
    int gy = guard == 0 ? y0 - 2 : y0 + 24;     // the shield
    rect(cx + 10, gy, 6, 24, 0);
  }
  if (hit) for (int i = 0; i < 8; i++) rect(cx - 16 + (int)(hash(i) % 32), y0 + (int)(hash(i + 9) % 44), 3, 3, 0);
}

void updateTrain(const Input& in) {
  if (in.back) { go(S_HOME); return; }
  if (trPick < 0) {
    if (in.up) trPick = 0;
    else if (in.down) trPick = 1;
    if (trPick >= 0) { trAt = now; if (trPick != trGuard) trHits++; }
    return;
  }
  if (now - trAt > 1600) {
    trRound++;
    trPick = -1;
    trGuard = (int)(hostRandom() & 1);
    if (trRound >= 3) {
      bool ok = trHits >= 2;
      petTrained(*P, ok);
      hostSave();
      startAnim(ok ? A_HAPPY : A_SAD, 0, 3, ok ? "STRONGER!" : "KEEP TRYING");
    }
  }
}

void drawTrain() {
  drawScene(false);
  int me = 186, dx = 60;
  bool shot = trPick >= 0;
  bool hit = shot && trPick != trGuard;
  drawDummy(dx, trGuard, shot, hit && now - trAt > 700);
  drawCreature(P->species, me, shot ? F_ATTACK : F_IDLE_A, false);
  if (shot && now - trAt < 700) drawItem(T_SHOT_B, (me + dx) / 2 - 12, FEET_Y - 52 + (trPick ? 26 : 0) - 6);
  char b[24];
  snprintf(b, sizeof b, "ROUND %d/3  HITS %d", trRound + 1 > 3 ? 3 : trRound + 1, trHits);
  label(EW / 2, SCENE_Y0 + 4, b);
  if (!shot) label(EW / 2, FEET_Y - 4, "UP: HIGH   DOWN: LOW");
  else label(EW / 2, FEET_Y - 4, hit ? "HIT!" : "BLOCKED");
}

// ---- battle --------------------------------------------------------------------
void updateBattle(const Input& in) {
  uint32_t el = now - t0;
  switch (bt.phase) {
    case 0:
      if (el > 1800) { bt.phase = bt.link ? 2 : 1; t0 = now; }
      break;
    case 1:  // aim: guess which side the wild one leaves open, for a better chance to hit
      if (in.up || in.down || el > 8000) {
        bt.pick = in.up ? 0 : in.down ? 1 : -1;
        bt.bonus = bt.pick >= 0 && bt.pick != bt.guard ? 15 : 0;
        bt.phase = 2;
        t0 = now;
      }
      break;
    case 2:
      if (el == 0 || !bt.r.rounds)
        bt.r = battleRun(bt.iAmA ? bt.me : bt.opp, bt.iAmA ? bt.opp : bt.me, bt.seed, bt.iAmA ? bt.bonus : 0,
                         bt.iAmA ? 0 : bt.bonus);
      if (el > (uint32_t)bt.r.rounds * 2 * STEP_MS + 200) { bt.phase = 3; t0 = now; }
      break;
    case 3:
      if (!bt.applied) {
        bool won = bt.iAmA ? bt.r.aWins : !bt.r.aWins;
        bt.hurt = petBattled(*P, won, bt.seed ^ 0xA5A5u);
        bt.applied = true;
        hostSave();
      }
      if (el > 3000 || (el > 800 && (in.press || in.back))) {
        if (bt.hurt) message("OUCH!", "IT GOT HURT", 1800);
        else go(S_HOME);
      }
      break;
  }
}

void drawBattle() {
  drawScene(false);
  const int meX = 190, opX = 60;
  bool iA = bt.iAmA;
  int myHits = 0, opHits = 0, round = -1, half = 0;
  if (bt.phase >= 2 && bt.r.rounds) {
    int st = (int)((now - t0) / STEP_MS);
    round = bt.phase == 2 ? st / 2 : bt.r.rounds;
    half = st & 1;
    for (int i = 0; i < bt.r.rounds; i++) {
      bool done = i < round || (i == round && half == 1);
      if (!done) continue;
      myHits += iA ? bt.r.aHit[i] : bt.r.bHit[i];
      opHits += iA ? bt.r.bHit[i] : bt.r.aHit[i];
    }
  }
  bool won = bt.iAmA ? bt.r.aWins : !bt.r.aWins;
  int mePose = F_IDLE_A, opPose = F_IDLE_A;
  Mode meM = M_HALO, opM = M_HALO;
  if (bt.phase == 2 && round >= 0 && round < bt.r.rounds) {
    bool myShotHits = iA ? bt.r.aHit[round] : bt.r.bHit[round];
    bool opShotHits = iA ? bt.r.bHit[round] : bt.r.aHit[round];
    if (half == 0) {
      mePose = opPose = F_ATTACK;
      drawItem(T_SHOT_B, (meX + opX) / 2 + 6, FEET_Y - 52 - (myShotHits ? 0 : 14));
      drawItem(T_SHOT_B, (meX + opX) / 2 - 30, FEET_Y - 40 - (opShotHits ? 0 : 14), true);
    } else {
      if (myShotHits) { opPose = F_NO; opM = M_OUTLINE; }
      if (opShotHits) { mePose = F_NO; meM = M_OUTLINE; }
    }
  } else if (bt.phase == 3) {
    mePose = won ? F_HAPPY : F_NO;
    opPose = won ? F_NO : F_HAPPY;
  }
  if (opM == M_OUTLINE) rect(opX - 34, FEET_Y - 66, 68, 66, 0);   // a hit: the shape flashes dark
  if (meM == M_OUTLINE) rect(meX - 34, FEET_Y - 66, 68, 66, 0);
  drawCreature(bt.opp.species, opX, opPose, true, opM);
  drawCreature(bt.me.species, meX, mePose, false, meM);
  // life pips
  for (int i = 0; i < BATTLE_HITS; i++) {
    int x1 = opX - 36 + i * 24, x2 = meX - 36 + i * 24, y = SCENE_Y0 + 1;
    sprite(items(), i < BATTLE_HITS - myHits ? T_HEART : T_HEART_EMPTY, x1, y, false, M_HALO);
    sprite(items(), i < BATTLE_HITS - opHits ? T_HEART : T_HEART_EMPTY, x2, y, false, M_HALO);
  }
  if (bt.phase == 0) {
    label(EW / 2, SCENE_Y0 + 36, "VS", 2);
    label(opX, FEET_Y - 4, bt.opp.name);
    label(meX, FEET_Y - 4, bt.me.name);
  } else if (bt.phase == 1) {
    label(EW / 2, SCENE_Y0 + 30, "AIM!");
    label(EW / 2, SCENE_Y0 + 44, "UP: HIGH");
    label(EW / 2, SCENE_Y0 + 56, "DOWN: LOW");
  } else if (bt.phase == 3) {
    label(EW / 2, SCENE_Y0 + 34, won ? "WIN!" : "LOSE...", 2);
  }
}

// ---- link ----------------------------------------------------------------------
void drawLink() {
  panel(20, SCENE_Y0 + 2, EW - 40, SCENE_H - 4);
  int x = 30, y = SCENE_Y0 + 8;
  if (waiting) {
    text(x, y, "WAITING FOR", 0);
    text(x, y + 14, peerName, 0, 2);
    text(x, y + 40, "(UP TO 20 SECONDS)", 1);
    text(x, y + 62, "BUTTON: CANCEL", 1);
    return;
  }
  text(x, y, "BYTELINGS IN RANGE (LORA)", 0);
  hline(x - 4, y + 10, EW - 52, 0);
  if (Wd->peerCount == 0) {
    textCentered(EW / 2, y + 34, "SEARCHING...", 1);
    textCentered(EW / 2, y + 48, "THEY NEED LINK OPEN TOO", 1);
    return;
  }
  if (cursor >= Wd->peerCount) cursor = Wd->peerCount - 1;
  if (cursor < 0) cursor = 0;
  for (int i = 0; i < Wd->peerCount && i < 4; i++) {
    const LinkPeer& p = Wd->peers[i];
    int yy = y + 16 + i * 14;
    bool sel = i == cursor;
    if (sel) rect(x - 4, yy - 2, EW - 52, 11, 0);
    text(x, yy, p.f.name, sel ? 3 : 0);
    const char* st = stageName((Stage)p.stage);
    text(EW - 34 - textWidth(st), yy, st, sel ? 3 : 0);
  }
}

void drawInfo() {
  panel(10, SCENE_Y0 + 2, EW - 20, SCENE_H - 4);
  for (int i = 0; i < infoCount; i++) text(20, SCENE_Y0 + 9 + i * 13, infoLines[i], i == 0 ? 0 : 0, 1);
}

// Live counts of every edge on each input line, and whether it's held now. Three quick clicks
// leave (so every other control can be pressed freely).
void drawInput() {
  panel(6, SCENE_Y0 + 1, EW - 12, SCENE_H - 2);
  text(14, SCENE_Y0 + 5, "INPUT TEST  (CLICK 3X FAST: EXIT)", 0);
  char lines[6][36];
  int n = 0;
  hostInputDebug(lines, n);
  for (int i = 0; i < n; i++) text(14, SCENE_Y0 + 18 + i * 11, lines[i], 0);
}

void drawMsg() {
  panel(24, SCENE_Y0 + 20, EW - 48, 46);
  textCentered(EW / 2, SCENE_Y0 + 28, msg1, 0, 2);
  textCentered(EW / 2, SCENE_Y0 + 50, msg2, 0);
}

void drawPrompt() {
  panel(20, SCENE_Y0 + 8, EW - 40, 74);
  textCentered(EW / 2, SCENE_Y0 + 16, "CHALLENGE FROM", 0);
  textCentered(EW / 2, SCENE_Y0 + 30, prompter.f.name, 0, 2);
  textCentered(EW / 2, SCENE_Y0 + 54, "PRESS: FIGHT", 0);
  textCentered(EW / 2, SCENE_Y0 + 66, "BUTTON: NO", 0);
}

// ---- evolution / hatching / death ----------------------------------------------------
void drawEvolve() {
  int st = step();
  drawScene(false);
  if (st < 8) {
    rect(0, SCENE_Y0, EW, SCENE_H, 0);
    drawCreature((st & 1) ? evoTo : evoFrom, EW / 2, F_IDLE_A, false, M_WHITE);
  } else {
    drawCreature(evoTo, EW / 2, F_HAPPY, false);
    char b[28];
    snprintf(b, sizeof b, "%s!", SPECIES[evoTo].name);
    label(EW / 2, SCENE_Y0 + 4, evoFrom == SP_EGG ? "IT HATCHED!" : "EVOLVED INTO");
    label(EW / 2, SCENE_Y0 + 16, b);
  }
  if (st > 13) { petX = EW / 2; go(S_HOME); }
}

void drawDeath() {
  drawScene(false);
  drawItem(T_GRAVE, EW / 2 - 12, FEET_Y - 24);
  label(EW / 2, SCENE_Y0 + 4, SPECIES[P->species].name);
  label(EW / 2, SCENE_Y0 + 16, "RETURNED TO THE STARS");
  label(EW / 2, SCENE_Y0 + 30, "HOLD PRESS: NEW EGG");
  if (gHistory.count) label(EW / 2, SCENE_Y0 + 42, "RIGHT: ITS LIFE");
}

// ---- past pets ----
// A creature at half size (the e-ink sheets are 64 px), standing on `bottom`.
void halfCreature(int species, int cx, int bottom) {
  const GSheet& s = creature(species);
  int f = gframe(s, F_IDLE_A), w = s.w / 2, h = s.h / 2, x0 = cx - w / 2, y0 = bottom - h;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int v = gpx(s, f, x * 2, y * 2);
      if (v >= 0) put(x0 + x, y0 + y, (uint8_t)v);
    }
}

void lifeSpan(char* b, size_t n, uint32_t minutes) {
  if (minutes < 60) snprintf(b, n, "%uM", (unsigned)minutes);
  else if (minutes < 48 * 60) snprintf(b, n, "%uH", (unsigned)(minutes / 60));
  else snprintf(b, n, "%uD", (unsigned)(minutes / 1440));
}

void drawHistory() {
  int x = 3, y = SCENE_Y0 + 1, w = EW - 6, h = SCENE_H - 2;
  panel(x, y, w, h);
  if (!gHistory.count) {
    textCentered(EW / 2, y + 30, "NO PAST PETS YET", 0);
    textCentered(EW / 2, y + 44, "EACH LIFE IS KEPT HERE", 0);
    return;
  }
  if (histPage >= gHistory.count) histPage = 0;
  const PastPet& r = gHistory.past[histPage];
  char b[48], span[12];
  int last = r.forms ? r.species[r.forms - 1] : SP_EGG;
  snprintf(b, sizeof b, "GEN %u  %s", r.generation, r.nick[0] ? r.nick : SPECIES[last].name);
  text(x + 4, y + 4, b, 0);
  snprintf(b, sizeof b, "%d/%d", histPage + 1, gHistory.count);
  text(x + w - 4 - textWidth(b), y + 4, b, 0);
  lifeSpan(span, sizeof span, r.ageMin);
  snprintf(b, sizeof b, "LIVED %s - %s", span, historyEndName(r.death));
  text(x + 4, y + 14, b, 0);
  int first = (r.forms > 1 && r.species[0] == SP_EGG) ? 1 : 0, n = r.forms - first;
  if (n > 0) {
    int slot = (w - 8) / n;
    if (slot > 40) slot = 40;
    int left = EW / 2 - slot * n / 2;
    for (int i = 0; i < n; i++) {
      int k = first + i, cx = left + slot * i + slot / 2;
      halfCreature(r.species[k], cx, y + 62);
      lifeSpan(b, sizeof b, r.at[k] > r.born ? (r.at[k] - r.born) / 60 : 0);
      textCentered(cx, y + 64, b, 0);
    }
  }
  snprintf(b, sizeof b, "MISTAKES %u WON %u/%u %s", r.mistakes, r.wins, r.battles, difficultyName(r.difficulty));
  textCentered(EW / 2, y + h - 10, b, 0);
}

}  // namespace

// ---- public --------------------------------------------------------------------------
void uiInit(Pet* pet) {
  P = pet;
  scr = S_HOME;
  cursor = 0;
  bigChange = true;
}

bool uiBusy() { return scr != S_HOME && scr != S_DEATH; }
bool uiCallingAttention() { return P && petCalling(*P); }
bool uiAnimating() {
  return scr == S_ANIM || scr == S_EVOLVE || scr == S_TRAIN || (scr == S_BATTLE && bt.phase != 1) || scr == S_MSG ||
         scr == S_INPUT;
}
bool uiWantsFull() {
  bool b = bigChange;
  bigChange = false;
  return b;
}

ActResult uiDo(UiAct a) {
  if (scr != S_HOME && scr != S_MENU) {  // mid-game: just apply it
    ActResult r = ACT_OK;
    switch (a) {
      case UA_MEAT: r = petFeedMeat(*P); break;
      case UA_PROTEIN: r = petFeedProtein(*P); break;
      case UA_TREAT: r = petUseItem(*P, ITEM_TREAT); break;
      case UA_PILL: r = petUseItem(*P, ITEM_PILL); break;
      case UA_ENERGY: r = petUseItem(*P, ITEM_ENERGY); break;
      case UA_CLEAN: r = petClean(*P); break;
      case UA_LIGHTS_ON: petSetLights(*P, true); break;
      case UA_LIGHTS_OFF: petSetLights(*P, false); break;
      case UA_MEDIC: r = petMedic(*P); break;
    }
    hostSave();
    return r;
  }
  return doAct(a);
}

const char* uiActName(UiAct a) {
  static const char* N[UA_COUNT] = {"meat", "protein", "treat", "pill", "clean", "lights_on", "lights_off", "medic", "energy"};
  return a < UA_COUNT ? N[a] : "?";
}

void uiLinkChallenged(const LinkPeer& from) {
  if (scr == S_BATTLE || scr == S_TRAIN || scr == S_EVOLVE || scr == S_DEATH || !P->alive) {
    hostLinkAnswer(false);
    return;
  }
  prompter = from;
  promptAt = now;
  go(S_PROMPT);
}

void uiLinkBattle(const Fighter& opp, uint32_t seed, bool iAmA) {
  waiting = false;
  startBattle(opp, seed, true, iAmA);
}

void uiLinkDeclined() {
  waiting = false;
  message("NO ANSWER", "MAYBE LATER", 1800, S_LINK);
}

void uiGiftReceived(const char* fromName, uint8_t item) {
  uint8_t* n = petItems(*P, item);
  if (!n) return;   // a gift this version doesn't know
  if (*n < 99) (*n)++;
  petLog(*P, EV_GIFT_IN, item);
  hostSave();
  if (scr == S_HOME) {
    char b[32];
    snprintf(b, sizeof b, "GIFT FROM %s", fromName);
    startAnim(A_GIFT, item == ITEM_PILL ? T_PILL : item == ITEM_ENERGY ? T_JAR : T_GIFT, 4, b);
  }
}

bool uiFrame(const Input& in, const World& w) {
  Wd = &w;
  now = in.ms;
  if (!P) return false;

  if (gPetEvolvedFrom >= 0 && scr != S_BATTLE) {
    evoFrom = gPetEvolvedFrom;
    evoTo = P->species;
    gPetEvolvedFrom = -1;
    go(S_EVOLVE);
  }
  if (gPetDied) { gPetDied = false; go(S_DEATH); }
  if (!P->alive && scr != S_DEATH && scr != S_MENU && scr != S_INFO && scr != S_MSG && scr != S_HISTORY) go(S_DEATH);

  switch (scr) {
    case S_HOME: homeInput(in); break;
    case S_STATUS:
      if (in.back) go(S_HOME);
      else if (in.press || in.right || in.down) statusPage = (statusPage + 1) % STATUS_PAGES;
      else if (in.left || in.up) statusPage = (statusPage + STATUS_PAGES - 1) % STATUS_PAGES;
      break;
    case S_MENU:   // up/down choose, click or right selects, left or the button goes back
      if (in.back || in.left) {
        if (menuId == M_PEER) go(S_LINK);
        else if (menuId == M_NEWEGG) openMenu(M_SETTINGS, "SETTINGS");
        else go(S_HOME);
      } else if (in.down) menuSel = (menuSel + 1) % menuCount;
      else if (in.up) menuSel = (menuSel + menuCount - 1) % menuCount;
      else if (in.press || in.right) menuSelect();
      break;
    case S_INFO:
      if (in.back || in.press) go(S_MENU);
      break;
    case S_HISTORY:   // left/right (or click) page through; the button goes back
      if (in.back) {
        if (histFromDeath && !P->alive) go(S_DEATH);
        else openMenu(M_SETTINGS, "SETTINGS");
      } else if (gHistory.count && (in.right || in.down || in.press)) histPage = (histPage + 1) % gHistory.count;
      else if (gHistory.count && (in.left || in.up)) histPage = (histPage + gHistory.count - 1) % gHistory.count;
      break;
    case S_INPUT: {
      // leave with three clicks inside a second
      static uint32_t clicks[3] = {0, 0, 0};
      if (in.press) {
        clicks[0] = clicks[1];
        clicks[1] = clicks[2];
        clicks[2] = now;
        if (clicks[0] && now - clicks[0] < 1000) { clicks[0] = clicks[1] = clicks[2] = 0; go(S_MENU); }
      }
      break;
    }
    case S_TRAIN: updateTrain(in); break;
    case S_BATTLE: updateBattle(in); break;
    case S_LINK:
      if (waiting) {
        if (in.back || now > waitUntil) { waiting = false; if (now > waitUntil) message("NO ANSWER", "", 1600, S_LINK); }
        break;
      }
      if (in.back || in.left) { hostLinkScan(false); go(S_HOME); break; }
      if (in.down && w.peerCount) cursor = (cursor + 1) % w.peerCount;
      if (in.up && w.peerCount) cursor = (cursor + w.peerCount - 1) % w.peerCount;
      if ((in.press || in.right) && w.peerCount) {
        const LinkPeer& p = w.peers[cursor < 0 ? 0 : cursor];
        peerUid = p.uid;
        snprintf(peerName, sizeof peerName, "%s", p.f.name);
        openMenu(M_PEER, peerName);
      }
      break;
    case S_PROMPT:
      if (in.press) {
        if (explainNoBattle()) hostLinkAnswer(false);
        else hostLinkAnswer(true);   // the battle starts when the link layer says so
        if (scr == S_PROMPT) go(S_HOME);
      } else if (in.back || now - promptAt > 20000) {
        hostLinkAnswer(false);
        go(S_HOME);
      }
      break;
    case S_MSG:
      if (now > msgUntil || in.press || in.back) {
        if (msgReturn == S_MENU && menuId == M_SETTINGS) { buildSettings(); scr = S_MENU; t0 = now; }
        else go(msgReturn);
      }
      break;
    case S_DEATH:
      if (in.clear) hostNewEgg();
      else if (in.right && gHistory.count) { histPage = 0; histFromDeath = true; go(S_HISTORY); break; }
      if (P->alive) { cursor = 0; go(S_HOME); }
      break;
    default: break;
  }
  if (scr == S_HOME) homeStep();

  // draw
  switch (scr) {
    case S_HOME: drawWorld(); break;
    case S_STATUS: drawWorld(false); drawStatus(); break;
    case S_MENU:
      drawWorld();
      drawMenu();
      break;
    case S_INFO: drawWorld(false); drawInfo(); break;
    case S_ANIM: drawAnim(); break;
    case S_TRAIN: drawTrain(); break;
    case S_BATTLE: drawBattle(); break;
    case S_LINK: drawWorld(false); drawLink(); break;
    case S_EVOLVE: drawEvolve(); break;
    case S_DEATH: drawDeath(); break;
    case S_MSG: drawWorld(); drawMsg(); break;
    case S_PROMPT: drawWorld(); drawPrompt(); break;
    case S_INPUT: drawWorld(false); drawInput(); break;
    case S_HISTORY: drawWorld(false); drawHistory(); break;
  }
  drawStatusBar();
  drawMenuBar();
  if (scr == S_HOME && cursor >= 0) {
    // the selected action's name, just above the bar
    const char* t = ICON_TITLES[cursor];
    int w2 = textWidth(t) + 6, x = 12 + cursor * 25 - w2 / 2;
    if (x < 1) x = 1;
    if (x + w2 > EW - 1) x = EW - 1 - w2;
    rect(x, MENU_Y - 12, w2, 10, 0);
    text(x + 3, MENU_Y - 10, t, 3);
  }
  if (in.hold > 0.05f && scr == S_DEATH) rect(20, MENU_Y - 6, (int)(in.hold * (EW - 40)), 3, 0);
  return true;
}
