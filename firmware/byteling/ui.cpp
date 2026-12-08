#include <ctype.h>
#include "ui.h"
#include "history.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle.h"
#include "config.h"
#include "gfx.h"
#include "scene.h"
#include "sprites.h"

using namespace gfx;

namespace {

// ---- palette ------------------------------------------------------------------
const uint16_t C_BAR = hex(0x120a24), C_EDGE = hex(0x5af0ff), C_TEXT = hex(0xf0eaff), C_DIM = hex(0x9088c0),
               C_ACC = hex(0x5af0ff), C_GOLD = hex(0xffd84a), C_WARN = hex(0xff5a8a), C_GOOD = hex(0x7aff9a),
               C_PANEL = hex(0x0e0820);

enum Scr { S_HOME, S_STATUS, S_MENU, S_INFO, S_ANIM, S_CHARGE, S_SHAKE, S_BATTLE, S_LINK, S_EVOLVE, S_DEATH, S_MSG,
           S_PROMPT, S_HISTORY };
enum MenuId { M_FEED, M_TRAIN, M_BATTLE, M_SETTINGS, M_PEER, M_NEWEGG, M_BATTCAL, M_CARD, M_RESTORE };
enum AnimKind { A_EAT, A_REFUSE, A_CLEAN, A_HEAL, A_HAPPY, A_SAD, A_GIFT, A_PET };

Pet* P = nullptr;
const World* Wd = nullptr;

// "BYTELING-3F2A.LOCAL": this board's web page (the font has no lower case; the name doesn't care). No
// "WEB:" in front: 24 characters don't fit the panel.
void webName(char* b, size_t n) {
  snprintf(b, n, "%s.LOCAL", Wd->host);
  for (char* c = b; *c; c++) *c = (char)toupper((unsigned char)*c);
}

Scr scr = S_HOME, prevScr = S_HOME;
uint32_t now = 0, t0 = 0;
int cursor = -1;
int linkSel = 0;  // the highlighted name on LINK (cursor stays on the home icon)
float petX = 150, petTarget = 150;
bool petRight = false;
uint32_t nextWander = 0, shakeCool = 0;

// menu
MenuId menuId;
const char* menuTitle = "";
constexpr int MENU_MAX = 21;
char menuItems[MENU_MAX][24];
int menuCount = 0, menuSel = 0, menuTop = 0;
uint32_t peerUid = 0;
char peerName[12] = "";

// info / message / prompt
char infoLines[7][28];
int infoCount = 0;
char msg1[28], msg2[28];
uint32_t msgUntil = 0;
Scr msgReturn = S_HOME;
LinkPeer prompter;
uint32_t promptAt = 0;

// status pages
int statusPage = 0;
bool wifiInfo = false;  // the info screen is the live WiFi status

// animation
AnimKind anim;
int animItem = 0;
uint32_t animDur = 0;
char animText[28] = "";

// training
int trRound = 0, trHits = 0, trPhase = 0;
bool trLastHit = false;
float trLevel = 0;
int shakes = 0;
uint32_t lastShake = 0;

// battle
struct Bt {
  Fighter me, opp;
  BattleResult r;
  bool link, iAmA, applied, hurt;
  uint32_t seed;
  int phase;
  int bonus;
  float level;
} bt;

// evolution
int evoFrom = -1, evoTo = -1;

// link
uint32_t waitUntil = 0;
bool waiting = false;
bool giftSending = false;   // a gift is on its way and the board will say whether it arrived
uint8_t giftOutItem = 0;
char giftFrom[24] = "";     // a gift that came in away from the home screen, shown back there
uint8_t giftFromItem = 0;   // and the item frame it shows as

// past pets
int histPage = 0;
Scr histReturn = S_MENU;

// touch
bool touchUi = false;      // the board has a touch screen
bool keyNav = false;       // on a touch screen, the last input was a button or tilt (so show the selection)
struct Touch {
  bool down;               // a finger is down
  int16_t x0, y0;          // where it went down
  uint32_t at;             // when
  bool moved;              // it has moved far enough to be a drag
  int16_t cx, cy;          // where it is now
  int sel0;                // menu selection when the drag started
  int scrubs;              // back-and-forth turns in this touch
  bool used;               // this touch already did something (long press, scrub)
} tc;
uint32_t pokeCool = 0;
constexpr int WHEEL_ROW = UI_TALL ? 44 : 36, DRAG_STEP = UI_TALL ? 32 : 26;
constexpr int BAR_ICON = UI_TALL ? 36 : 24;     // icons in the top and bottom bars
constexpr int BACK_W = UI_TALL ? 130 : 100;     // the touch BACK button
constexpr int BACK_X = 2 + UI_INSET, BACK_Y = UI_TALL ? 3 : 2;
// Rows shown above and below the touch wheel's middle row: 1 on the 172-row boards, more when the
// scene is taller.
constexpr int WHEEL_SIDE = ((SCENE_Y1 - SCENE_Y0 - 4) / 2 - 18) / WHEEL_ROW;

float sinT(float hz, float ph = 0) { return sinf((now / 1000.f) * 6.2832f * hz + ph); }

// ---- drawing helpers ---------------------------------------------------------------
const Sheet& icons() { return sheetGet("icons"); }
const Sheet& items() { return sheetGet("items"); }

// The tall layout's builds carry the icons and items drawn again at the sizes it shows them at
// ("icons36", "icons48", "items48", from the same source art). Used unless the sheet has been
// replaced with an upload, which is then scaled as before.
const Sheet& sizedSheet(const Sheet& base, const char* name, int px) {
  if (base.custom || px == base.w) return base;
  const Sheet& hd = sheetGet(name);
  return hd.ok() && hd.w == px ? hd : base;
}

void drawIcon(int f, int cx, int y, SpriteMode m = SPR_NORMAL, int px = 24) {
  const Sheet& s = px == 36 ? sizedSheet(icons(), "icons36", 36) : icons();
  int k = sheetScale(s, px);
  if (s.w && k * s.w != px && px > s.w) {   // between whole steps (the tall bars' 1.5x)
    spriteSized(s, f, cx - px / 2, y, px, px * s.h / s.w, false, m);
    return;
  }
  sprite(s, f, cx - s.w * k / 2, y, k, false, m);
}

// An item sheet uploaded before the energy treat's jar has 19 frames: the bolt stands in for it.
int itemFrame(const Sheet& s, int f) { return f >= T_JAR && f >= s.n ? T_ENERGY : f; }

// The item a gift shows as when it arrives.
int giftFrame(uint8_t item) { return item == ITEM_PILL ? T_PILL : item == ITEM_ENERGY ? T_JAR : T_GIFT; }

void drawItem(int f, int x, int y, bool flip = false, SpriteMode m = SPR_NORMAL, uint16_t tint = 0) {
  const Sheet& s = items();
  sprite(s, itemFrame(s, f), x, y, sheetScale(s, 32), flip, m, tint);
}

// Where the pet's drawn pixels are on screen (idle frame, so it doesn't jitter between poses).
// Small creatures don't fill their frame, so status icons and food go by this, not the frame.
struct Box { int l, t, r; };
// A creature's drawn size: about 96 px (whole steps of its sheet), a quarter more on the tall
// layout: 120 px, which its built-in 60-px sheets make in whole steps; other sheets (uploads) are
// stretched to it with nearest-neighbour.
int creatureSize(const Sheet& s) {
  if (UI_TALL && s.w && 120 % s.w == 0) return 120;
  int base = s.w * sheetScale(s, 96);
  return UI_TALL ? base * 5 / 4 : base;
}

Box petBox(int cx) {
  const Sheet& s = sheetGet(petSpecies(*P).sheet);
  int size = creatureSize(s);
  int x0, y0, x1, y1;
  if (!s.w || !sheetContent(s, creatureFrame(s, F_IDLE_A), x0, y0, x1, y1)) return {cx - size / 2, GROUND_Y - size, cx + size / 2};
  int left = cx - size / 2, top = GROUND_Y - size;
  return {left + x0 * size / s.w, top + y0 * size / s.w, left + (x1 + 1) * size / s.w};
}

int petSize() { return creatureSize(sheetGet(petSpecies(*P).sheet)); }

// Draws a creature with its feet (or shadow) on the ground at centre x.
void drawCreature(int species, int cx, int pose, bool flipRight, SpriteMode m = SPR_NORMAL, int dy = 0) {
  const Species& sp = SPECIES[species];
  const Sheet& s = sheetGet(sp.sheet);
  int size = creatureSize(s);
  int lift = sp.floats ? 6 + (int)(3 * sinT(0.6f)) : 0;
  if (m == SPR_NORMAL && species != SP_EGG) ellipseBlend(cx, GROUND_Y + 1, size / 3 - lift, 4, hex(0x05030c), 120);
  if (!s.w) return;
  if (size % s.w == 0) sprite(s, creatureFrame(s, pose), cx - size / 2, GROUND_Y - size - lift + dy, size / s.w, flipRight, m);
  else spriteSized(s, creatureFrame(s, pose), cx - size / 2, GROUND_Y - size - lift + dy, size, size * s.h / s.w, flipRight, m);
}

void panel(int x, int y, int w, int h) {
  rectBlend(x, y, w, h, C_PANEL, 215);
  frame(x, y, w, h, blend(C_PANEL, C_EDGE, 150));
}

void hearts(int x, int y, int full, int max, int frameFull = T_HEART, int frameEmpty = T_HEART_EMPTY) {
  for (int i = 0; i < max; i++) drawItem(i < full ? frameFull : frameEmpty, x + i * 30, y);
}

float localHour() {
  int64_t t = (int64_t)Wd->now + Wd->tz;
  return (float)(((t % 86400) + 86400) % 86400) / 3600.f;
}

const char* petName() { return gSettings.nick[0] ? gSettings.nick : petSpecies(*P).name; }

// ---- icon tiles (the tall layout's short menus) -----------------------------------
// FEED, TRAIN, BATTLE, a peer's menu and START OVER? show their choices side by side as big
// icons with a label, instead of a list. Tilt (or a tap on touch boards) picks between them.
UiAct feedActs[4];   // the feed menu's rows (treats and energy only show when it has some)
enum TileSrc : uint8_t { TS_NONE, TS_ICON, TS_ITEM, TS_EGG };
struct Tile { TileSrc src; uint8_t frame; };

bool menuTiles() {
  return UI_TALL && (menuId == M_FEED || menuId == M_TRAIN || menuId == M_BATTLE || menuId == M_PEER || menuId == M_NEWEGG);
}

Tile tileFor(int i) {
  switch (menuId) {
    case M_FEED: return i == 0 ? Tile{TS_ITEM, T_MEAT} : i == 1 ? Tile{TS_ITEM, T_PROTEIN}
                      : Tile{TS_ITEM, (uint8_t)(i < 4 && feedActs[i] == UA_ENERGY ? T_JAR : T_GIFT)};
    case M_TRAIN: return i == 0 ? Tile{TS_ITEM, T_ENERGY} : Tile{TS_ICON, I_TRAIN};
    case M_BATTLE: return i == 0 ? Tile{TS_ICON, I_BATTLE} : Tile{TS_ICON, I_LINK};
    case M_PEER: return i == 0 ? Tile{TS_ICON, I_BATTLE} : i == 1 ? Tile{TS_ITEM, T_GIFT}
                      : i == 2 ? Tile{TS_ITEM, T_PILL} : Tile{TS_ITEM, T_JAR};
    case M_NEWEGG: return i == 0 ? Tile{TS_ITEM, T_HEART} : Tile{TS_EGG, 0};
    default: return Tile{TS_NONE, 0};
  }
}

// A tile's label: the menu row without its "(...)" note or "YES, "/"NO, " lead-in. A count at the
// end ("TREAT X2") goes in `badge`, shown in the tile's corner.
void tileLabel(int i, char* out, size_t n, char* badge, size_t bn) {
  const char* t = menuItems[i];
  const char* comma = strstr(t, ", ");
  if (comma) t = comma + 2;
  size_t k = 0;
  while (t[k] && k + 1 < n && !(t[k] == ' ' && t[k + 1] == '(')) { out[k] = t[k]; k++; }
  out[k] = 0;
  badge[0] = 0;
  char* x = strrchr(out, ' ');
  if (x && x[1] == 'X' && isdigit((unsigned char)x[2])) {
    snprintf(badge, bn, "%s", x + 1);
    *x = 0;
  }
}

// Where the tiles go: a panel at the top of the scene (the title is in the top bar on touch boards).
constexpr int TILE_H = 92, TILE_ART = 48;
int tilePanelY() { return SCENE_Y0 + 4; }
int tileTop() { return tilePanelY() + (touchUi ? 8 : 26); }
void tileRect(int i, int& x, int& w) {
  int n = menuCount < 1 ? 1 : menuCount;
  w = (W - 24 - (n - 1) * 8) / n;
  if (w > 104) w = 104;
  int total = n * w + (n - 1) * 8;
  x = (W - total) / 2 + i * (w + 8);
}
int tileAt(int x, int y) {
  if (y < tileTop() - 6 || y >= tileTop() + TILE_H + 6) return -1;
  for (int i = 0; i < menuCount; i++) {
    int tx, tw;
    tileRect(i, tx, tw);
    if (x >= tx - 4 && x < tx + tw + 4) return i;
  }
  return -1;
}

void drawTileArt(const Tile& t, int cx, int cy, SpriteMode m) {
  const Sheet* sh = nullptr;
  int f = t.frame;
  if (t.src == TS_ICON) sh = &sizedSheet(icons(), "icons48", TILE_ART);
  else if (t.src == TS_ITEM) { sh = &sizedSheet(items(), "items48", TILE_ART); f = itemFrame(*sh, f); }
  else if (t.src == TS_EGG) { sh = &sheetGet(SPECIES[SP_EGG].sheet); f = creatureFrame(*sh, F_IDLE_A); }
  if (!sh || !sh->ok()) return;
  int dh = TILE_ART * sh->h / sh->w;
  if (TILE_ART % sh->w == 0) sprite(*sh, f, cx - TILE_ART / 2, cy - dh / 2, TILE_ART / sh->w, false, m);
  else spriteSized(*sh, f, cx - TILE_ART / 2, cy - dh / 2, TILE_ART, dh, false, m);
}

void drawMenuTiles() {
  int py = tilePanelY(), ty = tileTop();
  panel(8, py, W - 16, ty - py + TILE_H + 8);
  if (!touchUi) text(18, py + 6, menuTitle, C_GOLD);
  for (int i = 0; i < menuCount; i++) {
    int tx, tw;
    tileRect(i, tx, tw);
    bool sel = (!touchUi || keyNav) && i == menuSel;   // touch: only once buttons are moving it
    bool held = touchUi && tc.down && !tc.moved && tileAt(tc.cx, tc.cy) == i;
    rectBlend(tx, ty, tw, TILE_H, sel || held ? C_ACC : C_PANEL, held ? 130 : sel ? 60 : 160);
    frame(tx, ty, tw, TILE_H, sel || held ? C_ACC : blend(C_PANEL, C_EDGE, 110));
    int bob = sel && ((now / 300) & 1) ? 1 : 0;
    drawTileArt(tileFor(i), tx + tw / 2, ty + 32 - bob, SPR_NORMAL);
    char lb[24], badge[8];
    tileLabel(i, lb, sizeof lb, badge, sizeof badge);
    uint16_t lc = sel || held ? C_TEXT : C_DIM;
    char* sp = strchr(lb, ' ');
    if (textWidth(lb, 2) <= tw - 6) {
      textCentered(tx + tw / 2, ty + 68, lb, lc, 2);
    } else if (sp && textWidth(sp + 1, 2) <= tw - 6) {   // two lines: "GIFT" over "TREAT"
      *sp = 0;
      textCentered(tx + tw / 2, ty + 60, lb, lc, 2);
      textCentered(tx + tw / 2, ty + 75, sp + 1, lc, 2);
    } else {
      textCentered(tx + tw / 2, ty + 72, lb, lc, 1);
    }
    if (badge[0]) {   // a count, on a dark tab so the icon doesn't swallow it
      int bw = textWidth(badge, 2) + 6, bx = tx + tw - 3 - bw;
      rectBlend(bx, ty + 3, bw, 19, C_PANEL, 220);
      text(bx + 3, ty + 6, badge, C_GOLD, 2);
    }
  }
}

// ---- bars ---------------------------------------------------------------------
// Five slots across the bar, kept UI_INSET in from each end ({32, 96, 160, 224, 288} without it).
constexpr int slotX(int i) { return UI_INSET + (W - 2 * UI_INSET) * (2 * i + 1) / 10; }
const int SLOT_X[5] = {slotX(0), slotX(1), slotX(2), slotX(3), slotX(4)};
const int TOP_ICONS[5] = {I_STATUS, I_FEED, I_TRAIN, I_BATTLE, I_LINK};
const int BOT_ICONS[4] = {I_CLEAN, I_LIGHTS, I_MEDIC, I_SETTINGS};

// Which home-bar slot a touch at (x, y) means: the bars, plus a little of the scene next to them
// (the bars are only 3 mm tall). -1 if none; the call light isn't a button.
int barSlotAt(int x, int y) {
  int col = (x - UI_INSET) * 5 / (W - 2 * UI_INSET);
  if (col < 0) col = 0;
  if (col > 4) col = 4;
  if (y < SCENE_Y0 + 8) return col;
  if (y >= SCENE_Y1 - 8) return col == 4 ? -1 : col + 5;
  return -1;
}

// On a touch screen, these screens get a BACK button in place of the top icons.
bool backScreen() {
  return touchUi && (scr == S_STATUS || scr == S_MENU || scr == S_INFO || scr == S_LINK || scr == S_CHARGE || scr == S_SHAKE ||
                     scr == S_HISTORY);
}
bool onBack(int x, int y) { return y < SCENE_Y0 + 8 && x < BACK_X + BACK_W + 18; }

constexpr int STATUS_PAGES = 5;
const char* const STATUS_NAMES[STATUS_PAGES] = {"PROFILE", "CARE", "POWER", "RECORD", "GROWTH"};

void drawTouchBars() {
  rect(0, 0, W, SCENE_Y0, C_BAR);
  rect(0, SCENE_Y1, W, H - SCENE_Y1, C_BAR);
  hline(0, SCENE_Y0 - 1, W, blend(C_BAR, C_EDGE, 110));
  hline(0, SCENE_Y1, W, blend(C_BAR, C_EDGE, 110));
  int backH = SCENE_Y0 - 3 - BACK_Y;
  if (tc.down && onBack(tc.cx, tc.cy)) rectBlend(BACK_X, BACK_Y, BACK_W, backH, C_EDGE, 80);
  frame(BACK_X, BACK_Y, BACK_W, backH, blend(C_BAR, C_EDGE, 160));
  if (UI_TALL) textCentered(BACK_X + BACK_W / 2, BACK_Y + (backH - 21) / 2, "< BACK", C_ACC, 3);
  else text(14, 7, "< BACK", C_ACC);
  const char* title = "";
  const char* hint = "";
  switch (scr) {
    case S_MENU: title = menuTitle; hint = menuTiles() ? (keyNav ? "PRESS TO PICK" : "TAP ONE TO PICK") : "DRAG TO SCROLL - TAP THE MIDDLE TO PICK"; break;
    case S_STATUS: title = STATUS_NAMES[statusPage]; hint = "SWIPE OR TAP FOR THE NEXT PAGE"; break;
    case S_INFO:
      title = wifiInfo ? "WIFI" : "ABOUT";
      if (wifiInfo && (Wd->apState == 3 || (Wd->apState == 0 && (Wd->wifi == NET_ONLINE || Wd->wifi == NET_FAILED)))) hint = "TAP TO SET UP AGAIN";
      break;
    case S_LINK: title = "LINK"; hint = waiting ? "BACK TO STOP WAITING" : "TAP A NAME"; break;
    case S_CHARGE: title = "CHARGE"; break;
    case S_HISTORY: {
      static char t[20];
      if (gHistory.count) snprintf(t, sizeof t, "PAST PETS %d/%d", histPage + 1, gHistory.count);
      else snprintf(t, sizeof t, "PAST PETS");
      title = t;
      hint = gHistory.count > 1 ? "SWIPE OR TAP FOR THE NEXT ONE" : "";
      break;
    }
    case S_SHAKE: title = "SHAKE"; break;
    default: break;
  }
  if (UI_TALL) {
    int room = W - (BACK_X + BACK_W) - 10 - UI_INSET;
    int ts = textWidth(title, 3) <= room ? 3 : 2;
    textShadow(W - 8 - UI_INSET - textWidth(title, ts), (SCENE_Y0 - 7 * ts) / 2, title, C_GOLD, ts);
  } else {
    textShadow(W - 10 - textWidth(title), 7, title, C_GOLD);
  }
  // The bottom bar: page dots and a hint, centred in it.
  int hs = UI_TALL && textWidth(hint, 2) <= W - 8 ? 2 : 1;
  int bh = H - SCENE_Y1, dot = UI_TALL ? 10 : 7, gap = UI_TALL ? 20 : 14;
  int dotY = UI_TALL ? SCENE_Y1 + (bh - dot - 6 - 7 * hs) / 2 : SCENE_Y1 + 5;
  if (scr == S_STATUS) {
    for (int i = 0; i < STATUS_PAGES; i++) {
      int x = W / 2 - (STATUS_PAGES - 1) * gap / 2 + i * gap;
      if (i == statusPage) rect(x - dot / 2, dotY, dot, dot, C_ACC);
      else frame(x - dot / 2, dotY, dot, dot, C_DIM);
    }
    textCentered(W / 2, UI_TALL ? dotY + dot + 6 : SCENE_Y1 + 16, hint, C_DIM, hs);
  } else {
    textCentered(W / 2, UI_TALL ? SCENE_Y1 + (bh - 7 * hs) / 2 : SCENE_Y1 + 11, hint, C_DIM, hs);
  }
}

void drawBars() {
  if (backScreen()) { drawTouchBars(); return; }
  int touched = touchUi && scr == S_HOME && tc.down ? barSlotAt(tc.cx, tc.cy) : -1;
  rect(0, 0, W, SCENE_Y0, C_BAR);
  rect(0, SCENE_Y1, W, H - SCENE_Y1, C_BAR);
  hline(0, SCENE_Y0 - 1, W, blend(C_BAR, C_EDGE, 110));
  hline(0, SCENE_Y1, W, blend(C_BAR, C_EDGE, 110));
  for (int i = 0; i < 9; i++) {
    bool top = i < 5;
    int cx = SLOT_X[top ? i : i - 5], y = top ? 2 : SCENE_Y1 + 3;
    if ((cursor == i && scr == S_HOME) || touched == i) {
      int hw = BAR_ICON + (UI_TALL ? 10 : 8);
      rectBlend(cx - hw / 2, y - 2, hw, BAR_ICON + 2, C_EDGE, 70);
      frame(cx - hw / 2, y - 2, hw, BAR_ICON + 2, C_EDGE);
    }
    drawIcon(top ? TOP_ICONS[i] : BOT_ICONS[i - 5], cx, y - (cursor == i && ((now / 300) & 1) ? 1 : 0), SPR_NORMAL, BAR_ICON);
  }
  bool calling = petCalling(*P);
  drawIcon(I_CALL, SLOT_X[4], SCENE_Y1 + 3, calling && ((now / 400) & 1) ? SPR_NORMAL : SPR_DARK, BAR_ICON);
}

// A 5x7 lightning bolt for "charging".
const char* const BOLT[7] = {"...##", "..##.", ".##..", "#####", "..##.", ".##..", "##..."};

void drawHud() {
  char buf[16];
  float h = localHour();
  snprintf(buf, sizeof buf, "%02d:%02d", (int)h, (int)(h * 60) % 60);
  textShadow(6, SCENE_Y0 + 4, buf, Wd->timeOk ? C_TEXT : C_DIM);
  int x = W - 28;
  if (Wd->weatherCode >= 0) {
    bool night = h < 6.f || h >= 19.f;
    drawIcon(weatherIcon(Wd->weatherCode, night), x + 12, SCENE_Y0 + 2);
    if (gSettings.tempF) snprintf(buf, sizeof buf, "%dF", (int)lroundf(Wd->tempC * 1.8f + 32.f));
    else snprintf(buf, sizeof buf, "%dC", (int)lroundf(Wd->tempC));
    textShadow(x - textWidth(buf) - 4, SCENE_Y0 + 6, buf, C_TEXT);
  }
  // radios + battery, small marks under the clock
  int y = SCENE_Y0 + 22;
  if (Wd->wifi == NET_ONLINE) for (int i = 0; i < 3; i++) rect(6 + i * 4, y + 6 - i * 3, 3, 3 + i * 3, C_ACC);
  else if (Wd->wifi == NET_SETUP_AP) text(6, y, "AP", C_GOLD, 1);
  if (Wd->ble) text(20, y, "BT", C_ACC, 1);
  if (Wd->battPct >= 0) {
    frame(34, y, 14, 8, C_DIM);
    rect(48, y + 2, 2, 4, C_DIM);
    int f = Wd->battPct * 12 / 100;
    rect(35, y + 1, f, 6, Wd->battPct < 15 && !Wd->battCharging ? C_WARN : C_GOOD);
    if (Wd->battCharging)
      for (int r = 0; r < 7; r++)
        for (int c = 0; c < 5; c++)
          if (BOLT[r][c] == '#') rect(53 + c, y + r, 1, 1, C_GOLD);
  }
}

// ---- the home scene --------------------------------------------------------------
int poseNow() {
  if (P->asleep) return F_SLEEP;
  return ((now / 600) & 1) ? F_IDLE_B : F_IDLE_A;
}

void wander() {
  if (P->species == SP_EGG || P->asleep || !P->alive) { petX = 160; return; }
  int size = petSize();
  float maxX = W - 40 - P->poop * 26 - size / 2.f;
  if (maxX < size / 2.f + 8) maxX = size / 2.f + 8;
  float minX = size / 2.f + 8;
  if (now > nextWander) {
    uint32_t r = hostRandom();
    petTarget = minX + (float)(r % 1000) / 1000.f * (maxX - minX);
    nextWander = now + 2500 + (r >> 12) % 4000;
  }
  if (petTarget > maxX) petTarget = maxX;
  float d = petTarget - petX;
  if (fabsf(d) > 1.5f) {
    petX += (d > 0 ? 1 : -1) * 0.7f;
    petRight = d > 0;
  } else {
    petRight = false;  // settle facing the viewer's left, like a vpet
  }
}

void drawWorld(bool withPet = true) {
  sceneDraw(*Wd, localHour(), now);
  for (int i = 0; i < P->poop && i < 8; i++)
    drawItem(((now / 600) + i) & 1 ? T_POOP_B : T_POOP_A, W - 36 - i * 26, GROUND_Y - 30);
  if (withPet && P->alive) {
    int size = petSize();
    if (P->species == SP_EGG) {
      bool soon = P->stageMin + 2 >= petSpecies(*P).evolveMin;
      int f = ((now / (soon ? 160 : 700)) & 1) ? F_IDLE_B : F_IDLE_A;
      drawCreature(SP_EGG, (int)petX, f, false);
    } else {
      drawCreature(P->species, (int)petX, poseNow(), petRight);
    }
    (void)size;
    Box b = petBox((int)petX);
    int ix = b.r - 12 > W - 34 ? W - 34 : b.r - 12;
    int iy = b.t - 28 < SCENE_Y0 + 2 ? SCENE_Y0 + 2 : b.t - 28;
    if (P->sick) drawItem(T_SICK, ix, iy + (int)(3 * sinT(1.2f)));
    else if (P->injured) drawItem(T_BANDAGE, ix, iy);
    if (P->asleep) drawItem(T_ZZZ, ix + 4, iy - 4 + (int)(4 * sinT(0.5f)));
  }
  if (!P->lightsOn) rectBlend(0, SCENE_Y0, W, SCENE_Y1 - SCENE_Y0, hex(0x020108), P->asleep ? 175 : 140);
}

// ---- screens -------------------------------------------------------------------
void go(Scr s) {
  if (scr == S_LINK && s != S_LINK && s != S_MSG && s != S_BATTLE && s != S_MENU && s != S_PROMPT) hostLinkScan(false);
  prevScr = scr;
  scr = s;
  t0 = now;
}

const char* sleepWords() { return P->asleep == 2 ? "IT'S NAPPING" : "IT'S ASLEEP"; }

void message(const char* a, const char* b = "", uint32_t ms = 1500, Scr back = S_HOME) {
  strncpy(msg1, a, sizeof msg1 - 1);
  msg1[sizeof msg1 - 1] = 0;
  strncpy(msg2, b, sizeof msg2 - 1);
  msg2[sizeof msg2 - 1] = 0;
  msgUntil = now + ms;
  msgReturn = back;
  go(S_MSG);
}

void startAnim(AnimKind k, int item = 0, uint32_t dur = 2400, const char* txt = "") {
  anim = k;
  animItem = item;
  animDur = dur;
  strncpy(animText, txt, sizeof animText - 1);
  animText[sizeof animText - 1] = 0;
  go(S_ANIM);
}

void openMenu(MenuId id, const char* title);

void refusal(ActResult r) {
  switch (r) {
    case ACT_ASLEEP: message("ZZZ...", sleepWords()); break;
    case ACT_NOT_NEEDED: message("NOT NEEDED"); break;
    case ACT_DEAD: break;
    case ACT_NO_ENERGY: message("TOO TIRED", "LET IT SLEEP"); break;
    case ACT_SICK: startAnim(A_REFUSE, 0, 1600, "IT FEELS SICK"); break;
    default: startAnim(A_REFUSE, 0, 1600); break;
  }
}

void info(const char* const* lines, int n) {
  infoCount = n < 7 ? n : 7;
  for (int i = 0; i < infoCount; i++) {
    strncpy(infoLines[i], lines[i], sizeof infoLines[i] - 1);
    infoLines[i][sizeof infoLines[i] - 1] = 0;
  }
  go(S_INFO);
}

// ---- care -------------------------------------------------------------------
ActResult doAct(UiAct a) {
  ActResult r = ACT_OK;
  switch (a) {
    case UA_MEAT:
      r = petFeedMeat(*P);
      if (r == ACT_OK || r == ACT_OVERFED) startAnim(A_EAT, T_MEAT, 2400, r == ACT_OVERFED ? "SO FULL..." : "");
      else refusal(r);
      break;
    case UA_PROTEIN:
      r = petFeedProtein(*P);
      if (r == ACT_OK || r == ACT_OVERFED) startAnim(A_EAT, T_PROTEIN, 2400, r == ACT_OVERFED ? "TOO MUCH!" : "");
      else refusal(r);
      break;
    case UA_TREAT:
      r = petUseItem(*P, ITEM_TREAT);
      if (r == ACT_OK) startAnim(A_EAT, T_GIFT, 2400, "A TREAT!");
      else refusal(r);
      break;
    case UA_PILL:
      r = petUseItem(*P, ITEM_PILL);
      if (r == ACT_OK) startAnim(A_HEAL, T_PILL, 1800);
      else refusal(r);
      break;
    case UA_ENERGY:
      r = petUseItem(*P, ITEM_ENERGY);
      if (r == ACT_OK) startAnim(A_EAT, T_JAR, 2400, "ENERGY UP!");
      else if (r == ACT_NOT_NEEDED) message("ENERGY'S", "ALREADY FULL");
      else refusal(r);
      break;
    case UA_MEDIC:
      r = petMedic(*P);
      if (r == ACT_OK) startAnim(A_HEAL, T_PILL, 1800);
      else refusal(r);
      break;
    case UA_CLEAN:
      if (P->poop == 0) { r = ACT_NOT_NEEDED; refusal(r); break; }
      startAnim(A_CLEAN, 0, 1600);  // poop is removed when the wave passes
      break;
    case UA_LIGHTS_ON: petSetLights(*P, true); break;
    case UA_LIGHTS_OFF: petSetLights(*P, false); break;
  }
  hostSave();
  return r;
}

// ---- menus --------------------------------------------------------------------
void addItem(const char* s) {
  if (menuCount < MENU_MAX) {
    strncpy(menuItems[menuCount], s, 23);
    menuItems[menuCount][23] = 0;
    menuCount++;
  }
}

// EASY -> NORMAL -> HARD -> EASY
uint8_t nextDifficulty(uint8_t d) {
  static const uint8_t NEXT[DIFF_COUNT] = {DIFF_HARD, DIFF_NORMAL, DIFF_EASY};
  return NEXT[d < DIFF_COUNT ? d : DIFF_NORMAL];
}

// Settings rows, by what they do (the list changes with the board).
enum SetId : uint8_t {
  SET_BATTERY, SET_CLOCK, SET_WIFI, SET_SPEED, SET_SLEEP, SET_BRIGHT, SET_FLIP, SET_WEATHER, SET_TEMP,
  SET_LEVEL, SET_MORTAL, SET_BOOT, SET_TILT, SET_NEWEGG, SET_HISTORY, SET_CARD, SET_ABOUT, SET_SOUND, SET_MUSIC, SET_TEST_LED, SET_STEPS
};
uint8_t setIds[MENU_MAX];
void addSet(SetId id, const char* s) {
  if (menuCount < MENU_MAX) setIds[menuCount] = id;
  addItem(s);
}

void batteryText(char* b, size_t n) {
  if (Wd->battV < 2.5f) snprintf(b, n, "BATTERY: NONE");
  else if (Wd->battPct < 0) snprintf(b, n, "BATT %.2fV", Wd->battV);
  else if (Wd->battCharging) snprintf(b, n, "BATT %d%% CHG %.2fV", Wd->battPct, Wd->battV);
  else snprintf(b, n, "BATT %d%% %.2fV", Wd->battPct, Wd->battV);
}

void buildSettings() {
  char b[24];
  menuCount = 0;
  batteryText(b, sizeof b);
  addSet(SET_BATTERY, b);
  float h = localHour();
  snprintf(b, sizeof b, "CLOCK %02d:%02d%s", (int)h, (int)(h * 60) % 60, Wd->timeOk ? "" : "?");
  addSet(SET_CLOCK, b);
  const char* ws[] = {"OFF", "...", "ONLINE", "SETUP", "FAILED"};
  snprintf(b, sizeof b, "WIFI %s", ws[Wd->wifi < 5 ? Wd->wifi : 0]);
  addSet(SET_WIFI, b);
  snprintf(b, sizeof b, "SPEED X%d", gSettings.speed);
  addSet(SET_SPEED, b);
  if (gSettings.sleepMin) snprintf(b, sizeof b, "SLEEP %d MIN", gSettings.sleepMin);
  else snprintf(b, sizeof b, "SLEEP NEVER");
  addSet(SET_SLEEP, b);
  snprintf(b, sizeof b, "BRIGHT %d%%", (gSettings.bright * 100 + 128) / 255);
  addSet(SET_BRIGHT, b);
  if (hostHasSpeaker()) {
    static const char* const SL[] = {"SOUND OFF", "SOUND QUIET", "SOUND MEDIUM", "SOUND LOUD"};
    addSet(SET_SOUND, SL[gSettings.sound > 3 ? 3 : gSettings.sound]);
    addSet(SET_MUSIC, gSettings.music == MUSIC_BATTLES ? "MUSIC: BATTLES" : gSettings.music ? "MUSIC ON" : "MUSIC OFF");
  }
  if (hostHasLed()) addSet(SET_TEST_LED, "TEST LED");
  addSet(SET_FLIP, "FLIP SCREEN");
  snprintf(b, sizeof b, "WEATHER FX %s", gSettings.weatherFx ? "ON" : "OFF");
  addSet(SET_WEATHER, b);
  addSet(SET_TEMP, gSettings.tempF ? "TEMP IN F" : "TEMP IN C");
  snprintf(b, sizeof b, "LEVEL %s", difficultyName(gSettings.difficulty));
  addSet(SET_LEVEL, b);
  snprintf(b, sizeof b, "MORTAL %s", gSettings.mortal ? "ON" : "OFF");
  addSet(SET_MORTAL, b);
  if (hostCountsSteps()) addSet(SET_STEPS, gSettings.stepsOff ? "STEPS OFF" : "STEPS ON");
  if (touchUi) {
    addSet(SET_BOOT, gSettings.bootScreen ? "BOOT: SCREEN" : "BOOT: MENUS");
    addSet(SET_TILT, gSettings.tiltOff ? "TILT OFF" : "TILT ON");
  }
  addSet(SET_NEWEGG, "NEW EGG");
  addSet(SET_HISTORY, "PAST PETS");
  if (hostCardStatus(b, sizeof b) >= 0) addSet(SET_CARD, "SD CARD");
  addSet(SET_ABOUT, "ABOUT");
}

// Battery calibration: nudge the shown voltage until it matches a meter on the battery. It's
// stored as a gain, so it holds across the range (the error is mostly the ADC's reference and
// the divider's resistors, both proportional).
char calTitle[24];
const float CAL_STEPS[] = {0.01f, -0.01f, 0.10f, -0.10f};
constexpr int CAL_MAX = 1500;  // +-15%

void buildBattCal() {
  snprintf(calTitle, sizeof calTitle, "BATTERY %.2fV", Wd->battV);
  menuTitle = calTitle;
  menuCount = 0;
  addItem("+0.01V");
  addItem("-0.01V");
  addItem("+0.10V");
  addItem("-0.10V");
  char b[24];
  if (gSettings.battCal) snprintf(b, sizeof b, "RESET (%+.1f%%)", gSettings.battCal / 100.f);
  else snprintf(b, sizeof b, "RESET (NONE)");
  addItem(b);
  addItem("DONE");
}

// ---- SD card: backups to restore (the board's own files; the app shows the rest) ----
// Hosts without a card (the sim, the phone) keep these defaults: no SD CARD row.
}  // namespace
__attribute__((weak)) int hostCardStatus(char*, size_t) { return -1; }
__attribute__((weak)) bool hostCardMount() { return false; }
__attribute__((weak)) bool hostCardBackupNow() { return false; }
__attribute__((weak)) int hostCardBackups(char (*)[24], int) { return 0; }
__attribute__((weak)) bool hostCardRestore(int, const char** err) { *err = "no card"; return false; }
namespace {

char cardTitle[24];
bool restoreOffer = false;   // offered at boot (no pet was saved): "START FRESH" ends the list
int restoreCount = 0;

void buildCard() {
  int st = hostCardStatus(cardTitle, sizeof cardTitle);
  menuTitle = cardTitle;
  menuCount = 0;
  if (st > 0) {
    addItem("BACKUP NOW");
    addItem("RESTORE A PET");
  } else {
    addItem("LOOK AGAIN");
  }
}

void buildRestore() {
  char labels[6][24];
  restoreCount = hostCardBackups(labels, 6);
  menuCount = 0;
  for (int i = 0; i < restoreCount; i++) addItem(labels[i]);
  if (restoreOffer) addItem("START FRESH");
  else if (!restoreCount) addItem("NO BACKUPS");
}

// The battery row is kept current while the menu is open.
void refreshSettings() {
  if (menuId == M_BATTCAL) snprintf(calTitle, sizeof calTitle, "BATTERY %.2fV", Wd->battV);
  if (menuId != M_SETTINGS) return;
  for (int i = 0; i < menuCount; i++)
    if (setIds[i] == SET_BATTERY) batteryText(menuItems[i], sizeof menuItems[i]);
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
    case M_TRAIN: addItem(touchUi ? "CHARGE" : "CHARGE (BOOT)"); addItem("SHAKE"); break;
    case M_BATTLE: addItem("VS WILD"); addItem("VS FRIEND (LINK)"); break;
    case M_SETTINGS: buildSettings(); break;
    case M_PEER: addItem("BATTLE"); addItem("GIFT TREAT"); addItem("GIFT PILL"); addItem("GIFT ENERGY"); break;
    case M_NEWEGG: addItem("NO, KEEP IT"); addItem("YES, START OVER"); break;
    case M_BATTCAL: buildBattCal(); break;
    case M_CARD: buildCard(); break;
    case M_RESTORE: buildRestore(); break;
  }
  go(S_MENU);
}

void startCharge() {
  trRound = trHits = trPhase = 0;
  go(S_CHARGE);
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
  bt.phase = 0;
  go(S_BATTLE);
}

void cpuBattle() {
  if (!petCanBattle(*P)) {
    if (petSpecies(*P).stage < ST_CHILD) message("TOO YOUNG", "TO BATTLE");
    else if (P->sick || P->injured) message("IT NEEDS", "MEDICINE FIRST");
    else if (P->asleep) message("ZZZ...", sleepWords());
    else if (stepsActive() && P->stepEnergy < petStepCap(*P)) message("NO ENERGY", "WALK, SLEEP, PROTEIN");
    else message("NO ENERGY", "SLEEP OR PROTEIN");
    return;
  }
  uint32_t seed = hostRandom();
  startBattle(battleCpu(petSpecies(*P).stage, seed), seed, false, true);
}

void menuSelect() {
  int i = menuSel;
  switch (menuId) {
    case M_FEED:
      if (i < 4) doAct(feedActs[i]);
      break;
    case M_TRAIN: {
      if (!P->alive || petSpecies(*P).stage < ST_BABY2) { message("TOO YOUNG", "TO TRAIN"); break; }
      if (P->asleep) { message("ZZZ...", sleepWords()); break; }
      if (i == 0) startCharge();
      else { shakes = 0; go(S_SHAKE); }
      break;
    }
    case M_BATTLE:
      if (i == 0) cpuBattle();
      else { hostLinkScan(true); linkSel = 0; go(S_LINK); }
      break;
    case M_PEER:
      if (i == 0) {
        if (!petCanBattle(*P)) { cpuBattle(); break; }  // explains why not
        hostLinkChallenge(peerUid);
        waiting = true;
        waitUntil = now + 15000;
        go(S_LINK);
      } else {
        uint8_t item = (uint8_t)(i - 1);   // GIFT TREAT, GIFT PILL, GIFT ENERGY
        if (giftSending || !hostLinkGift(peerUid, item)) {
          message(giftSending ? "STILL SENDING" : "ONE GIFT EVERY", giftSending ? "THE LAST ONE" : "20 MINUTES", 1600, S_LINK);
          break;
        }
        if (hostGiftConfirms()) {   // uiGiftDelivered says how it went
          giftSending = true;
          giftOutItem = item;
          message("SENDING GIFT", peerName, 6000, S_LINK);
          break;
        }
        petLog(*P, EV_GIFT_OUT, item);
        hostSave();
        message("GIFT SENT!", peerName, 1500, S_LINK);
      }
      break;
    case M_CARD:
      if (menuCount == 1) {  // LOOK AGAIN
        if (!hostCardMount()) { message("NO CARD", "", 1200, S_MENU); return; }
        openMenu(M_CARD, "SD CARD");
        return;
      }
      if (i == 0) message(hostCardBackupNow() ? "BACKED UP" : "CAN'T WRITE", "TO THE CARD", 1400, S_MENU);
      else { restoreOffer = false; openMenu(M_RESTORE, "RESTORE (REPLACES)"); }
      return;
    case M_RESTORE: {
      if (i >= restoreCount) {   // START FRESH (or NO BACKUPS)
        bool offer = restoreOffer;
        restoreOffer = false;
        if (offer) go(S_HOME);
        else openMenu(M_CARD, "SD CARD");
        return;
      }
      char name[24];
      strncpy(name, menuItems[i], sizeof name - 1);
      name[sizeof name - 1] = 0;
      const char* err = nullptr;
      restoreOffer = false;
      if (hostCardRestore(i, &err)) message("RESTORED", name, 1800, S_HOME);
      else message("CAN'T RESTORE", err ? err : "", 2000, S_HOME);
      return;
    }
    case M_BATTCAL: {
      if (i == 5) { openMenu(M_SETTINGS, "SETTINGS"); return; }
      int c = 0;
      if (i < 4 && Wd->battV > 2.5f) {
        float g = battCalGain(gSettings) * (Wd->battV + CAL_STEPS[i]) / Wd->battV;
        c = (int)lroundf((g - 1.f) * 10000.f);
        c = c < -CAL_MAX ? -CAL_MAX : c > CAL_MAX ? CAL_MAX : c;
      }
      gSettings.battCal = (int16_t)c;
      hostApplySettings();
      hostSave();
      int keep = menuSel;
      buildBattCal();
      menuSel = keep;
      break;
    }
    case M_NEWEGG:
      if (i == 1) { hostNewEgg(); cursor = -1; go(S_HOME); }
      else go(S_HOME);
      break;
    case M_SETTINGS:
      switch (setIds[i]) {
        case SET_BATTERY:
          if (Wd->battV < 2.5f) return;
          openMenu(M_BATTCAL, calTitle);
          return;
        case SET_CLOCK:
          if (Wd->wifi != NET_ONLINE) { message("NOT ONLINE", "SET UP WIFI FIRST", 1800, S_MENU); break; }
          hostWifiSync();
          message("SYNCING CLOCK", "AND WEATHER", 1500, S_MENU);
          break;
        case SET_WIFI:
          if (Wd->wifi != NET_ONLINE) hostWifiSetup();
          wifiInfo = true;
          infoCount = 0;
          go(S_INFO);
          return;
        case SET_SPEED: gSettings.speed = gSettings.speed == 1 ? 10 : (gSettings.speed == 10 ? 60 : 1); break;
        case SET_SLEEP: {
          static const uint8_t opts[] = {0, 5, 10, 30, 60};
          int k = 0;
          while (k < 5 && opts[k] != gSettings.sleepMin) k++;
          gSettings.sleepMin = opts[(k + 1) % 5];
          break;
        }
        case SET_BRIGHT: gSettings.bright = gSettings.bright >= 250 ? 64 : (uint8_t)(gSettings.bright + 64 > 255 ? 255 : gSettings.bright + 64); break;
        case SET_FLIP: gSettings.flip ^= 1; break;
        case SET_SOUND:
          gSettings.sound = (uint8_t)((gSettings.sound + 1) % 4);
          hostSound(SND_HAPPY);   // a sample at the new level
          break;
        case SET_MUSIC:   // off -> on -> battles only -> off
          gSettings.music = gSettings.music == MUSIC_OFF ? MUSIC_ON : gSettings.music == MUSIC_ON ? MUSIC_BATTLES : MUSIC_OFF;
          hostSound(SND_SELECT);
          break;
        case SET_TEST_LED: hostLedFlash(5); return;   // 5 flashes, 150 ms on and off
        case SET_WEATHER: gSettings.weatherFx ^= 1; break;
        case SET_TEMP: gSettings.tempF ^= 1; break;
        case SET_LEVEL: gSettings.difficulty = nextDifficulty(gSettings.difficulty); break;
        case SET_MORTAL: gSettings.mortal ^= 1; break;
        case SET_STEPS: gSettings.stepsOff ^= 1; break;
        case SET_BOOT: gSettings.bootScreen ^= 1; break;
        case SET_TILT: gSettings.tiltOff ^= 1; break;
        case SET_HISTORY: histPage = 0; histReturn = S_MENU; go(S_HISTORY); return;
        case SET_CARD: openMenu(M_CARD, "SD CARD"); return;
        case SET_NEWEGG: openMenu(M_NEWEGG, "START OVER?"); return;
        case SET_ABOUT: {
          char a[28], b[28];
          snprintf(a, sizeof a, "BYTELING %s", FW_VERSION);
          snprintf(b, sizeof b, "GEN %d  AGE %dD", P->generation, (int)petAgeDays(*P));
          char web[28];
          webName(web, sizeof web);
          const char* L[] = {a, b, web, "BLE: BYTELING", "SPRITES: WEB PAGE"};
          wifiInfo = false;
          info(L, Wd->host[0] ? 5 : 2);   // the app and the Miyoo have no web page or BLE of their own
          return;
        }
      }
      hostApplySettings();
      hostSave();
      { int keep = menuSel; buildSettings(); menuSel = keep; }
      break;
  }
}

// Touch layout: a wheel of three big rows (the screen is 17 mm tall, so the list's 2 mm rows
// can't be hit with a finger). The middle row is the one a tap picks; the title is in the top bar.
void drawMenuWheel() {
  refreshSettings();
  drawWorld();
  int top = SCENE_Y0 + 2, h = SCENE_Y1 - SCENE_Y0 - 4, mid = (SCENE_Y0 + SCENE_Y1) / 2;
  panel(14, top, W - 28, h);
  for (int d = -WHEEL_SIDE; d <= WHEEL_SIDE; d++) {
    int i = menuSel + d;
    if (i < 0 || i >= menuCount) continue;
    int ry = mid + d * WHEEL_ROW;
    if (d == 0) {
      bool held = tc.down && !tc.moved && tc.cy >= mid - WHEEL_ROW / 2 && tc.cy <= mid + WHEEL_ROW / 2;
      int rh = WHEEL_ROW - 4;
      rectBlend(22, ry - rh / 2, W - 44, rh, C_ACC, held ? 130 : 60);
      frame(22, ry - rh / 2, W - 44, rh, C_ACC);
    }
    int ts = UI_TALL && textWidth(menuItems[i], 3) <= W - 52 ? 3 : 2;
    textCentered(W / 2, ry - 7 * ts / 2, menuItems[i], d == 0 ? C_TEXT : C_DIM, ts);
  }
  if (menuSel > WHEEL_SIDE) textCentered(W - 30, top + 4, "^", C_DIM);
  if (menuSel < menuCount - 1 - WHEEL_SIDE) textCentered(W - 30, top + h - 18, "V", C_DIM);
  char b[8];
  snprintf(b, sizeof b, "%d/%d", menuSel + 1, menuCount);
  text(22, top + 4, b, C_DIM, 1);
}

void drawMenu() {
  if (menuTiles()) { refreshSettings(); drawWorld(); drawMenuTiles(); return; }
  if (touchUi) { drawMenuWheel(); return; }
  refreshSettings();
  drawWorld();
  // As many rows as the scene has room for (5 on the 172-row boards, where the panel stays that
  // size; on a taller scene it fits a short list, so the pet still shows under it).
  constexpr int rows = (SCENE_Y1 - SCENE_Y0 - 26) / 18;
  int x = 28, y = SCENE_Y0 + 3, w = W - 56;
  int shown = SCENE_EXTRA && menuCount < rows ? menuCount : rows;
  panel(x, y, w, 18 + shown * 18 + 4);
  text(x + 8, y + 4, menuTitle, C_GOLD);
  if (menuSel < menuTop) menuTop = menuSel;
  if (menuSel >= menuTop + rows) menuTop = menuSel - rows + 1;
  for (int r = 0; r < rows && menuTop + r < menuCount; r++) {
    int i = menuTop + r, yy = y + 22 + r * 18;
    bool sel = i == menuSel;
    if (sel) rectBlend(x + 4, yy - 2, w - 8, 18, C_ACC, 60);
    text(x + 10, yy, sel ? ">" : " ", C_ACC);
    text(x + 24, yy, menuItems[i], sel ? C_TEXT : C_DIM);
  }
  if (menuTop > 0) text(x + w - 14, y + 4, "^", C_DIM);
  if (menuTop + rows < menuCount) text(x + w - 14, y + 22 + rows * 18 - 14, "V", C_DIM);
}

// ---- status pages --------------------------------------------------------------
void drawStatus() {
  drawWorld(false);
  panel(8, SCENE_Y0 + 3, W - 16, SCENE_Y1 - SCENE_Y0 - 6);
  int x = 18, y = SCENE_Y0 + 9;
  char b[32];
  const Species& s = petSpecies(*P);
  switch (statusPage) {
    case 0: {
      text(x, y, petName(), C_GOLD);
      text(x, y + 20, stageName(s.stage), C_ACC);
      snprintf(b, sizeof b, "AGE %dD  %dG", petAgeDays(*P), P->weight);
      text(x, y + 40, b, C_TEXT);
      snprintf(b, sizeof b, "GENERATION %d", P->generation);
      text(x, y + 60, b, C_DIM);
      // when it sleeps: its own hours, or restless for the glitch line
      if (P->asleep == 2) snprintf(b, sizeof b, "NAPPING");
      else if (s.restless) snprintf(b, sizeof b, "RESTLESS");
      else if (s.bedHour == s.wakeHour) snprintf(b, sizeof b, "NO BEDTIME");
      else snprintf(b, sizeof b, "SLEEPS %02d-%02d", s.bedHour, s.wakeHour);
      text(x, y + 80, b, C_DIM);
      // The pet fills the right of the card: its drawn pixels (not the whole frame, which has
      // empty margins), scaled up by the largest whole step that fits.
      const Sheet& sh = sheetGet(s.sheet);
      int f = creatureFrame(sh, F_IDLE_A), cx0, cy0, cx1, cy1;
      if (!sh.ok() || !sheetContent(sh, f, cx0, cy0, cx1, cy1)) break;
      int ax0 = 176, ax1 = W - 14, ay0 = SCENE_Y0 + 6, ay1 = SCENE_Y1 - (touchUi ? 6 : 26);
      int cw = cx1 - cx0 + 1, ch = cy1 - cy0 + 1;
      int k = (ax1 - ax0) / cw < (ay1 - ay0) / ch ? (ax1 - ax0) / cw : (ay1 - ay0) / ch;
      if (k < 1) k = 1;
      int ox = (ax0 + ax1 - cw * k) / 2, oy = (ay0 + ay1 - ch * k) / 2;
      FrameReader src(sh, f);
      for (int py = cy0; py <= cy1; py++)
        for (int px = cx0; px <= cx1; px++) {
          uint16_t c = src.at(px, py);
          if (c != SPR_KEY) rect(ox + (px - cx0) * k, oy + (py - cy0) * k, k, k, c);
        }
      break;
    }
    case 1:
      text(x, y, "HUNGER", C_TEXT);
      hearts(x + 4, y + 16, P->hunger, 4);
      text(x, y + 54, "STRENGTH", C_TEXT);
      hearts(x + 4, y + 70, P->strength, 4);
      break;
    case 2:
      text(x, y, "EFFORT", C_TEXT);
      hearts(x + 4, y + 16, petEffort(*P), 4);
      text(x, y + 54, "ENERGY", C_TEXT);
      for (int i = 0; i < P->energy && i < 8; i++) drawItem(T_ENERGY, x + 4 + i * 30, y + 70);
      if (!P->energy) text(x + 4, y + 76, "EMPTY", C_DIM);
      if (stepsActive() && petStepCap(*P)) {
        // Walking: points earned today of the day's allowance, and a bar toward the next one
        // (only while one can still be earned: steps don't count with energy full).
        int cap = petStepCap(*P), rx = W - 26;
        snprintf(b, sizeof b, "WALK %d/%d", P->stepEnergy, cap);
        text(rx - textWidth(b), y + 54, b, P->stepEnergy >= cap ? C_GOOD : C_DIM);
        if (P->stepEnergy < cap && P->energy < petMaxEnergy(*P)) {
          int bw = textWidth(b), bx = rx - bw, fill = bw * P->stepCount / STEPS_PER_ENERGY;
          rectBlend(bx, y + 72, bw, 6, C_DIM, 70);
          rect(bx, y + 72, fill, 6, C_ACC);
        }
      }
      break;
    case 3: {
      int pct = P->battles ? P->wins * 100 / P->battles : 0;
      snprintf(b, sizeof b, "BATTLES %d  WON %d", P->battles, P->wins);
      text(x, y, b, C_TEXT);
      snprintf(b, sizeof b, "WIN RATE %d%%", pct);
      text(x, y + 20, b, pct >= 60 ? C_GOOD : C_TEXT);
      snprintf(b, sizeof b, "TRAINED %d", P->trainings);
      text(x, y + 40, b, C_TEXT);
      snprintf(b, sizeof b, "CARE MISSES %d", P->mistakes);
      text(x, y + 60, b, P->mistakes ? C_WARN : C_GOOD);
      snprintf(b, sizeof b, "LIFETIME %dW/%dB", P->totalWins, P->totalBattles);
      text(x, y + 80, b, C_DIM);
      break;
    }
    case 4: {
      text(x, y, "NEXT FORM", C_TEXT);
      if (s.evolveMin) {
        if (P->stageMin < s.evolveMin) {
          uint32_t left = s.evolveMin - P->stageMin;
          if (left >= 1440) snprintf(b, sizeof b, "IN %luD %luH", (unsigned long)(left / 1440), (unsigned long)(left % 1440 / 60));
          else if (left >= 60) snprintf(b, sizeof b, "IN %luH %luM", (unsigned long)(left / 60), (unsigned long)(left % 60));
          else snprintf(b, sizeof b, "IN %lu MIN", (unsigned long)left);
          text(x, y + 20, b, C_ACC);
        } else {
          text(x, y + 20, "WHEN IT'S READY", C_ACC);
          text(x, y + 40, "(WIN MORE BATTLES)", C_DIM);
        }
      } else {
        text(x, y + 20, "FINAL FORM", C_GOLD);
      }
      snprintf(b, sizeof b, "TREAT %d PILL %d ENERGY %d", P->items[ITEM_TREAT], P->items[ITEM_PILL], P->energyTreats);
      text(x, y + 60, b, C_TEXT);
      break;
    }
  }
  if (!touchUi) {  // the touch layout shows page dots in the bottom bar
    snprintf(b, sizeof b, "%d/%d", statusPage + 1, STATUS_PAGES);
    text(W - 20 - textWidth(b), SCENE_Y1 - 22, b, C_DIM);
  }
}

// ---- animations ----------------------------------------------------------------
void drawAnim() {
  float t = (float)(now - t0) / animDur;
  if (t > 1) t = 1;
  if (anim != A_CLEAN) drawWorld(false);
  int cx = (int)petX, size = petSize();
  switch (anim) {
    case A_EAT: {
      int stage = (int)(t * 3.2f);
      int base = animItem;
      int f = base == T_GIFT ? T_GIFT : base + (stage > 2 ? 2 : stage);
      Box b = petBox(cx);
      if (stage < 3) drawItem(f, b.l - 30, (b.t + GROUND_Y) / 2 - 18);
      int pose = stage >= 3 ? F_HAPPY : (((now / 280) & 1) ? F_EAT_A : F_EAT_B);
      drawCreature(P->species, cx, pose, false);
      break;
    }
    case A_REFUSE: {
      Box b = petBox(cx);
      drawItem(T_MEAT, b.l - 30, (b.t + GROUND_Y) / 2 - 18, false, SPR_NORMAL);
      int dx = (int)(6 * sinT(3.f));
      drawCreature(P->species, cx + dx, F_NO, dx > 0);
      break;
    }
    case A_CLEAN: {
      int waveX = (int)(t * (W + 80)) - 40;
      sceneDraw(*Wd, localHour(), now);  // redraw without the poops the wave has passed
      for (int i = 0; i < P->poop && i < 8; i++) {
        int x = W - 36 - i * 26;
        if (x + 16 > waveX) drawItem(T_POOP_A, x, GROUND_Y - 30);
      }
      drawCreature(P->species, cx, t > 0.6f ? F_HAPPY : F_IDLE_A, false);
      rectBlend(waveX - 30, SCENE_Y0 + 20, 60, SCENE_Y1 - SCENE_Y0 - 20, hex(0x5ad0ff), 120);
      rectBlend(waveX - 10, SCENE_Y0 + 20, 20, SCENE_Y1 - SCENE_Y0 - 20, 0xFFFF, 90);
      if (t >= 0.98f && P->poop) { petClean(*P); hostSave(); }
      break;
    }
    case A_HEAL: {
      int y = SCENE_Y0 + (int)(t * 1.6f * (GROUND_Y - size - SCENE_Y0));
      if (t < 0.6f) drawItem(T_PILL, cx - 16, y);
      drawCreature(P->species, cx, t < 0.6f ? F_IDLE_A : F_HAPPY, false);
      if (t >= 0.6f)
        for (int i = 0; i < 6; i++) {
          float a = i * 1.047f + t * 6;
          rect(cx + (int)(40 * cosf(a)), GROUND_Y - size / 2 + (int)(30 * sinf(a)), 3, 3, C_GOOD);
        }
      break;
    }
    case A_HAPPY:
    case A_SAD: {
      int hop = anim == A_HAPPY ? (int)(-8 * fabsf(sinT(1.6f))) : 0;
      drawCreature(P->species, cx, anim == A_HAPPY ? F_HAPPY : F_NO, false, SPR_NORMAL, hop);
      break;
    }
    case A_PET: {  // a poke or a rub: a hop and some hearts
      int hop = (int)(-6 * fabsf(sinT(2.f)));
      drawCreature(P->species, cx, F_HAPPY, false, SPR_NORMAL, hop);
      Box b = petBox(cx);
      for (int i = 0; i < 3; i++) {
        float tt = t * 1.3f - i * 0.18f;
        if (tt < 0 || tt > 1) continue;
        drawItem(T_HEART, b.l + (b.r - b.l) * i / 2 - 16, b.t - 12 - (int)(tt * 36));
      }
      break;
    }
    case A_GIFT: {
      drawCreature(P->species, cx, t > 0.5f ? F_HAPPY : F_IDLE_A, false);
      drawItem(animItem ? animItem : T_GIFT, petBox(cx).l - 34, GROUND_Y - 32 - (t > 0.5f ? (int)((t - 0.5f) * 60) : 0));
      break;
    }
  }
  if (animText[0]) textCenteredShadow(W / 2, SCENE_Y0 + 8, animText, C_GOLD);
  if (now - t0 >= animDur) go(S_HOME);
}

// ---- training ------------------------------------------------------------------
void drawTarget(int cx, bool shattered) {
  int y = GROUND_Y - 40;
  uint16_t c = hex(0x5af0ff), d = hex(0x1e7a90);
  if (!shattered) {
    for (int i = 0; i < 20; i++) hline(cx - i / 2 - 4, y + i, i + 8, i < 10 ? c : d);
    for (int i = 0; i < 20; i++) hline(cx - (20 - i) / 2 - 4, y + 20 + i, (20 - i) + 8, d);
  } else {
    for (int i = 0; i < 10; i++) {
      float a = i * 0.63f;
      int r = 10 + (now - t0) % 1000 / 25;
      rect(cx + (int)(r * cosf(a)), y + 20 + (int)(r * sinf(a)), 4, 4, (i & 1) ? c : d);
    }
  }
}

void meter(int x, float level, float zone) {
  int y = SCENE_Y0 + 8, h = SCENE_Y1 - SCENE_Y0 - 16;
  rect(x, y, 18, h, hex(0x0a0614));
  frame(x - 1, y - 1, 20, h + 2, C_DIM);
  rect(x + 1, y + 1, 16, (int)(h * (1 - zone)) > 0 ? 3 : 0, C_GOLD);
  rectBlend(x + 1, y + 1, 16, (int)(h * (1 - zone)), C_GOLD, 60);
  int f = (int)(level * (h - 2));
  rect(x + 1, y + h - 1 - f, 16, f, level >= zone ? C_GOOD : C_ACC);
}

void updateCharge(const Input& in) {
  float speed = 0.9f + trRound * 0.35f;
  if (trPhase == 0) {
    trLevel = 0.5f + 0.5f * sinf((now - t0) / 1000.f * 6.2832f * speed - 1.57f);
    if (in.press) {
      trLastHit = trLevel >= 0.78f;
      trHits += trLastHit;
      trPhase = 1;
      t0 = now;
    }
    if (in.dbl) go(S_HOME);
  } else if (now - t0 > 1100) {
    trRound++;
    trPhase = 0;
    t0 = now;
    if (trRound >= 3) {
      bool ok = trHits >= 2;
      petTrained(*P, ok);
      hostSave();
      startAnim(ok ? A_HAPPY : A_SAD, 0, 1600, ok ? "STRONGER!" : "KEEP TRYING");
    }
  }
}

void drawCharge() {
  drawWorld(false);
  int me = 236, tx = 64;
  bool shot = trPhase == 1;
  float st = shot ? (now - t0) / 700.f : 0;
  drawTarget(tx, shot && trLastHit && st > 0.95f);
  drawCreature(P->species, me, shot ? F_ATTACK : F_IDLE_A, false);
  if (shot && st < 1.f) {
    int x = me - 60 - (int)(st * (me - 60 - tx)), y = GROUND_Y - 50 - (trLastHit ? 0 : (int)(st * 40));
    drawItem(((now / 90) & 1) ? T_SHOT_A : T_SHOT_B, x - 16, y, false, SPR_TINT, petSpecies(*P).shotColor);
  }
  meter(146, trPhase == 0 ? trLevel : trLevel, 0.78f);
  char b[20];
  snprintf(b, sizeof b, "%d/3", trRound + (trPhase == 1 ? 1 : 0) > 3 ? 3 : trRound + 1);
  textShadow(8, SCENE_Y0 + 4, b, C_TEXT);
  textCenteredShadow(W / 2, SCENE_Y1 - 18, trPhase == 0 ? (touchUi ? "TAP AT THE TOP!" : "PRESS AT THE TOP!") : (trLastHit ? "HIT!" : "MISS"),
                     trPhase == 0 ? C_TEXT : (trLastHit ? C_GOOD : C_WARN));
}

void updateShake(const Input& in) {
  uint32_t el = now - t0;
  if (el > 1200 && el < 6200 && in.jolt > SHAKE_G && now - lastShake > 110) { shakes++; lastShake = now; }
  if (el > 1200 && el < 6200 && (in.scrubs || in.swipe)) { shakes += in.scrubs ? in.scrubs : 1; lastShake = now; }  // touch: rubbing counts
  if (in.dbl) { go(S_HOME); return; }
  if (el >= 6200) {
    bool ok = shakes >= 12;
    petTrained(*P, ok);
    hostSave();
    startAnim(ok ? A_HAPPY : A_SAD, 0, 1600, ok ? "STRONGER!" : "SHAKE HARDER");
  }
}

void drawShake() {
  drawWorld(false);
  uint32_t el = now - t0;
  int j = (now - lastShake < 120) ? (int)(4 * sinT(30.f)) : 0;
  drawCreature(P->species, 200 + j, (now - lastShake < 200) ? F_ATTACK : F_IDLE_A, false);
  meter(60, shakes / 12.f > 1.f ? 1.f : shakes / 12.f, 1.0f);
  char b[24];
  if (el < 1200) {
    textCenteredShadow(W / 2, SCENE_Y0 + 30, "GET READY...", C_TEXT);
  } else if (el < 6200) {
    snprintf(b, sizeof b, touchUi ? "SHAKE OR RUB! %d" : "SHAKE! %d", (int)((6200 - el) / 1000) + 1);
    textCenteredShadow(W / 2, SCENE_Y0 + 8, b, C_GOLD);
  }
  snprintf(b, sizeof b, "%d", shakes);
  textShadow(92, SCENE_Y0 + 50, b, C_TEXT, 3);
}
}  // namespace

namespace {
// ---- battle --------------------------------------------------------------------
void updateBattle(const Input& in) {
  uint32_t el = now - t0;
  switch (bt.phase) {
    case 0:  // intro
      if (el > 1500) { bt.phase = bt.link ? 2 : 1; t0 = now; }
      break;
    case 1:  // charge (computer battles only)
      bt.level = 0.5f + 0.5f * sinf(el / 1000.f * 6.2832f * 1.1f - 1.57f);
      if (in.press || el > 4000) {
        bt.bonus = in.press ? (int)(bt.level * 15) : 0;
        bt.phase = 2;
        t0 = now;
      }
      break;
    case 2:  // resolve, then play the rounds
      bt.r = battleRun(bt.iAmA ? bt.me : bt.opp, bt.iAmA ? bt.opp : bt.me, bt.seed,
                       bt.iAmA ? bt.bonus : 0, bt.iAmA ? 0 : bt.bonus);
      bt.phase = 3;
      t0 = now;
      break;
    case 3:
      if (el > (uint32_t)bt.r.rounds * 1300 + 300) { bt.phase = 4; t0 = now; }
      break;
    case 4:
      if (!bt.applied) {
        bool won = bt.iAmA ? bt.r.aWins : !bt.r.aWins;
        bt.hurt = petBattled(*P, won, bt.seed ^ 0xA5A5u);
        bt.applied = true;
        hostSave();
      }
      if (el > 2800) {
        if (bt.hurt) message("OUCH!", "IT GOT HURT", 1600);
        else go(S_HOME);
      }
      break;
  }
}

void drawBattle() {
  drawWorld(false);
  const int meX = 236, opX = 84;
  uint32_t el = now - t0;
  bool iA = bt.iAmA;
  int myHits = 0, opHits = 0, round = -1;
  float rt = 0;
  if (bt.phase >= 3) {
    round = bt.phase == 3 ? (int)(el / 1300) : bt.r.rounds;
    rt = bt.phase == 3 ? (el % 1300) / 1300.f : 1;
    for (int i = 0; i < bt.r.rounds; i++) {
      bool done = i < round || (i == round && rt > 0.55f);
      if (!done) continue;
      myHits += iA ? bt.r.aHit[i] : bt.r.bHit[i];
      opHits += iA ? bt.r.bHit[i] : bt.r.aHit[i];
    }
  }
  bool won = bt.iAmA ? bt.r.aWins : !bt.r.aWins;
  int mePose = F_IDLE_A, opPose = F_IDLE_A;
  bool meFlash = false, opFlash = false;
  if (bt.phase == 3 && round < bt.r.rounds) {
    bool myShotHits = iA ? bt.r.aHit[round] : bt.r.bHit[round];
    bool opShotHits = iA ? bt.r.bHit[round] : bt.r.aHit[round];
    if (rt < 0.55f) {
      mePose = opPose = F_ATTACK;
      float s = rt / 0.55f;
      int y1 = GROUND_Y - 54 - (myShotHits ? 0 : (int)(s * 30));
      int y2 = GROUND_Y - 54 - (opShotHits ? 0 : (int)(s * 30));
      drawItem(((now / 90) & 1) ? T_SHOT_A : T_SHOT_B, meX - 60 - (int)(s * (meX - opX - 60)) - 16, y1, false, SPR_TINT,
               SPECIES[bt.me.species].shotColor);
      drawItem(((now / 90) & 1) ? T_SHOT_A : T_SHOT_B, opX + 44 + (int)(s * (meX - opX - 60)) - 16, y2, true, SPR_TINT,
               SPECIES[bt.opp.species].shotColor);
    } else if (rt < 0.8f) {
      opFlash = myShotHits && ((now / 60) & 1);
      meFlash = opShotHits && ((now / 60) & 1);
      if (myShotHits) opPose = F_NO;
      if (opShotHits) mePose = F_NO;
    }
  } else if (bt.phase == 4) {
    mePose = won ? F_HAPPY : F_NO;
    opPose = won ? F_NO : F_HAPPY;
  }
  drawCreature(bt.opp.species, opX + (opFlash ? -4 : 0), opPose, true, opFlash ? SPR_WHITE : SPR_NORMAL);
  drawCreature(bt.me.species, meX + (meFlash ? 4 : 0), mePose, false, meFlash ? SPR_WHITE : SPR_NORMAL);

  // hit pips: each side's remaining "life"
  for (int i = 0; i < BATTLE_HITS; i++) {
    drawItem(i < BATTLE_HITS - myHits ? T_HEART : T_HEART_EMPTY, opX - 46 + i * 30, SCENE_Y0 + 4);
    drawItem(i < BATTLE_HITS - opHits ? T_HEART : T_HEART_EMPTY, meX - 46 + i * 30, SCENE_Y0 + 4);
  }
  if (bt.phase == 0) {
    textCenteredShadow(W / 2, SCENE_Y0 + 44, "VS", C_GOLD, 3);
    textCenteredShadow(opX, SCENE_Y1 - 18, bt.opp.name, C_WARN);
    textCenteredShadow(meX, SCENE_Y1 - 18, bt.me.name, C_ACC);
  } else if (bt.phase == 1) {
    meter(W / 2 - 9, bt.level, 0.8f);
    textCenteredShadow(W / 2, SCENE_Y1 - 18, touchUi ? "CHARGE! TAP" : "CHARGE! PRESS", C_TEXT);
  } else if (bt.phase == 4) {
    textCenteredShadow(W / 2, SCENE_Y0 + 44, won ? "WIN!" : "LOSE...", won ? C_GOLD : C_WARN, 3);
  }
}

// ---- link ----------------------------------------------------------------------
void drawLink() {
  drawWorld();
  panel(28, SCENE_Y0 + 3, W - 56, SCENE_Y1 - SCENE_Y0 - 6);
  int x = 40, y = SCENE_Y0 + 9;
  if (waiting) {
    text(x, y, "WAITING FOR", C_TEXT);
    text(x, y + 20, peerName, C_GOLD);
    int dots = (now / 300) % 4;
    char b[8] = "";
    for (int i = 0; i < dots; i++) strcat(b, ".");
    text(x, y + 40, b, C_ACC);
    if (!touchUi) text(x, y + 76, "DBL: CANCEL", C_DIM);
    return;
  }
  text(x, y, "NEARBY BYTELINGS", C_GOLD);
  if (Wd->peerCount == 0) {
    int r = (now / 20) % 40;
    for (int k = 0; k < 3; k++) {
      int rr = (r + k * 13) % 40;
      frame(W / 2 - rr, SCENE_Y0 + 70 - rr / 2, rr * 2, rr, blend(C_PANEL, C_ACC, (uint8_t)(255 - rr * 6)));
    }
    textCentered(W / 2, SCENE_Y1 - 26, "SEARCHING...", C_DIM);
    return;
  }
  if (linkSel >= Wd->peerCount) linkSel = Wd->peerCount - 1;
  if (linkSel < 0) linkSel = 0;
  for (int i = 0; i < Wd->peerCount; i++) {
    const LinkPeer& p = Wd->peers[i];
    int yy = y + 22 + i * 20;
    if (i == linkSel) rectBlend(x - 4, yy - 2, W - 72, 18, C_ACC, 60);
    char b[28];
    snprintf(b, sizeof b, "%s %s", i == linkSel ? ">" : " ", p.f.name);
    text(x, yy, b, i == linkSel ? C_TEXT : C_DIM);
    text(W - 64 - textWidth(stageName((Stage)p.stage), 1), yy + 4, stageName((Stage)p.stage), C_DIM, 1);
  }
}

// The WiFi screen is rebuilt every frame, so it shows the access point once it's really up.
void wifiLines() {
  static char l[7][28];
  const char* L[7];
  int n = 0;
  auto add = [&](const char* t) { strncpy(l[n], t, 27); l[n][27] = 0; L[n] = l[n]; n++; };
  char b[28];
  if (Wd->apState == 2) {
    add("WIFI SETUP");
    add("ON YOUR PHONE, JOIN:");
    add(Wd->apName);
    add("THEN OPEN 192.168.4.1");
    if (Wd->wifi == NET_ONLINE) { snprintf(b, sizeof b, "CONNECTED: %s", Wd->ip); add(b); }
    else if (Wd->wifi == NET_FAILED || Wd->wifi == NET_CONNECTING) add(Wd->wifi == NET_FAILED ? "LAST TRY FAILED" : "CONNECTING...");
  } else if (Wd->apState == 3) {
    add("WIFI SETUP");
    add("COULDN'T START THE");
    add("SETUP NETWORK");
    add("");
    add(touchUi ? "" : "PRESS: TRY AGAIN");
  } else if (Wd->wifi == NET_ONLINE && !Wd->host[0]) {   // the app or the Miyoo: no web page to point at
    add("WIFI");
    add(Wd->ip);    // how this host is connected, in its own words
    add(Wd->place);
  } else if (Wd->wifi == NET_ONLINE) {
    add("WIFI ONLINE");
    snprintf(b, sizeof b, "IP %s", Wd->ip);
    add(b);
    webName(b, sizeof b);
    add(b);
    add(Wd->place);
    add("");
    add(touchUi ? "" : "PRESS: SETUP AGAIN");
  } else if (Wd->wifi == NET_CONNECTING) {
    add("WIFI");
    add("JOINING...");
  } else if (Wd->wifi == NET_FAILED) {
    add("WIFI");
    add("COULDN'T JOIN:");
    // the reason, upper case to suit the font, over two lines if it needs them
    char u[40];
    size_t k = 0;
    for (; Wd->netErr[k] && k + 1 < sizeof u; k++) u[k] = (char)toupper((unsigned char)Wd->netErr[k]);
    u[k] = 0;
    if (k <= 26) add(u);
    else {
      int cut = 26;
      while (cut > 0 && u[cut] != ' ') cut--;
      if (cut == 0) cut = 26;
      char rest[40];
      snprintf(rest, sizeof rest, "%s", u + cut + (u[cut] == ' ' ? 1 : 0));
      u[cut] = 0;
      add(u);
      add(rest);
    }
    add("");
    add(touchUi ? "" : "PRESS: SETUP AGAIN");
  } else {
    add("WIFI SETUP");
    add("STARTING...");
  }
  info(L, n);
  scr = S_INFO;  // info() goes to S_INFO; don't restart the screen timer
}

void drawInfo() {
  if (wifiInfo) wifiLines();
  drawWorld(false);
  panel(16, SCENE_Y0 + 3, W - 32, SCENE_Y1 - SCENE_Y0 - 6);
  for (int i = 0; i < infoCount; i++) text(26, SCENE_Y0 + 9 + i * 17, infoLines[i], i == 0 ? C_GOLD : C_TEXT);
}

void drawMsg() {
  drawWorld();
  panel(30, SCENE_Y0 + 28, W - 60, 60);
  textCentered(W / 2, SCENE_Y0 + 38, msg1, C_GOLD);
  textCentered(W / 2, SCENE_Y0 + 60, msg2, C_TEXT);
}

void touchButton(int x, int y, int w, int h, const char* label, uint16_t c) {
  bool held = tc.down && tc.cx >= x && tc.cx < x + w && tc.cy >= y && tc.cy < y + h;
  rectBlend(x, y, w, h, c, held ? 150 : 60);
  frame(x, y, w, h, c);
  int ts = UI_TALL && textWidth(label, 3) <= w - 8 ? 3 : 2;
  textCentered(x + w / 2, y + h / 2 - 7 * ts / 2, label, C_TEXT, ts);
}

void drawPrompt() {
  drawWorld();
  if (touchUi) {
    panel(16, SCENE_Y0 + 4, W - 32, SCENE_Y1 - SCENE_Y0 - 8);
    textCentered(W / 2, SCENE_Y0 + 12, "CHALLENGE FROM", C_TEXT);
    textCentered(W / 2, SCENE_Y0 + 32, prompter.f.name, C_GOLD);
    constexpr int bh = UI_TALL ? 64 : 50;   // the tall layout: bigger targets
    touchButton(26, SCENE_Y0 + 56, 128, bh, "FIGHT", C_GOOD);
    touchButton(166, SCENE_Y0 + 56, 128, bh, "NO", C_WARN);
    return;
  }
  panel(20, SCENE_Y0 + 14, W - 40, 88);
  textCentered(W / 2, SCENE_Y0 + 22, "CHALLENGE FROM", C_TEXT);
  textCentered(W / 2, SCENE_Y0 + 42, prompter.f.name, C_GOLD);
  textCentered(W / 2, SCENE_Y0 + 66, "PRESS: FIGHT", C_GOOD);
  textCentered(W / 2, SCENE_Y0 + 84, "DOUBLE: NO", C_WARN);
}

// ---- evolution / hatching / death ----------------------------------------------------
void drawEvolve() {
  uint32_t el = now - t0;
  drawWorld(false);
  rectBlend(0, SCENE_Y0, W, SCENE_Y1 - SCENE_Y0, hex(0x0a0614), 120);
  if (el < 3200) {
    uint32_t period = 260 - el / 16;
    bool showNew = ((el / (period > 40 ? period : 40)) & 1);
    drawCreature(showNew ? evoTo : evoFrom, W / 2, F_IDLE_A, false, SPR_WHITE);
    for (int i = 0; i < 10; i++) {
      float a = i * 0.628f + el / 300.f;
      int r = 70 - (int)(el / 60) % 50;
      rect(W / 2 + (int)(r * cosf(a)), GROUND_Y - 48 + (int)(r * 0.6f * sinf(a)), 3, 3, C_GOLD);
    }
  } else {
    drawCreature(evoTo, W / 2, F_HAPPY, false);
    char b[28];
    snprintf(b, sizeof b, "%s!", SPECIES[evoTo].name);
    textCenteredShadow(W / 2, SCENE_Y0 + 6, evoFrom == SP_EGG ? "IT HATCHED!" : "EVOLVED INTO", C_TEXT);
    textCenteredShadow(W / 2, SCENE_Y0 + 24, b, C_GOLD);
  }
  if (el > 5600) { petX = W / 2; go(S_HOME); }
}

void drawDeath() {
  sceneDraw(*Wd, localHour(), now);
  rectBlend(0, SCENE_Y0, W, SCENE_Y1 - SCENE_Y0, hex(0x0a0614), 110);
  drawItem(T_GRAVE, W / 2 - 16, GROUND_Y - 32);
  for (int i = 0; i < 8; i++) {  // motes drifting up
    int x = W / 2 - 40 + (i * 37) % 80, y = GROUND_Y - 20 - (int)((now / 30 + i * 23) % 90);
    rect(x, y, 2, 2, blend(C_ACC, 0xFFFF, (uint8_t)(i * 30)));
  }
  char b[28];
  snprintf(b, sizeof b, "%s", SPECIES[P->species].name);
  textCenteredShadow(W / 2, SCENE_Y0 + 6, b, C_GOLD);
  textCenteredShadow(W / 2, SCENE_Y0 + 24, "RETURNED TO THE STARS", C_TEXT);
  if (!touchUi) {
    textCenteredShadow(W / 2, SCENE_Y0 + 44, "HOLD BOOT: NEW EGG", C_DIM);
    if (gHistory.count) textCenteredShadow(W / 2, SCENE_Y0 + 62, "PRESS: ITS LIFE", C_DIM, 1);
  } else {
    textCenteredShadow(W / 2, SCENE_Y0 + 44, "HOLD THE SCREEN FOR A NEW EGG", C_DIM, 1);
    if (gHistory.count) textCenteredShadow(W / 2, SCENE_Y0 + 70, "TAP TO SEE ITS LIFE", C_DIM, 1);
    if (tc.down && !tc.moved) {
      float f = (now - tc.at) / 1500.f;
      if (f > 1) f = 1;
      rect(60, SCENE_Y0 + 58, (int)(f * (W - 120)), 4, C_GOLD);
    }
  }
}

// ---- past pets ------------------------------------------------------------------------
// A creature frame no wider than maxPx (whole-pixel steps down for big custom sheets), standing
// on `bottom`, centred on cx.
void miniCreature(int species, int cx, int bottom, int maxPx) {
  const Sheet& s = sheetGet(SPECIES[species].sheet);
  if (!s.ok()) return;
  if (s.w > maxPx && s.w % maxPx) {   // e.g. the tall layout's 60-px sheets into a 48-px slot
    int f = creatureFrame(s, F_IDLE_A), h = maxPx * s.h / s.w;
    spriteSized(s, f, cx - maxPx / 2, bottom - h, maxPx, h);
    return;
  }
  int step = (s.w + maxPx - 1) / maxPx;
  if (step < 1) step = 1;
  int f = creatureFrame(s, F_IDLE_A);
  FrameReader src(s, f);
  int w = s.w / step, h = s.h / step, x0 = cx - w / 2, y0 = bottom - h;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint16_t c = src.at(x * step, y * step);
      if (c != SPR_KEY) pixel(x0 + x, y0 + y, c);
    }
}

// "45M", "6H", "3D" for how far into its life something happened.
void lifeSpan(char* b, size_t n, uint32_t minutes) {
  if (minutes < 60) snprintf(b, n, "%uM", (unsigned)minutes);
  else if (minutes < 48 * 60) snprintf(b, n, "%uH", (unsigned)(minutes / 60));
  else snprintf(b, n, "%uD", (unsigned)(minutes / 1440));
}

void drawHistory() {
  drawWorld();
  int x = 8, y = SCENE_Y0 + 2, w = W - 16, h = SCENE_Y1 - SCENE_Y0 - 4;
  rectBlend(x, y, w, h, C_PANEL, 250);   // nearly solid: the pet shouldn't show through
  frame(x, y, w, h, blend(C_PANEL, C_EDGE, 150));
  if (!gHistory.count) {
    textCentered(W / 2, y + 40, "NO PAST PETS YET", C_DIM);
    textCentered(W / 2, y + 60, "EACH LIFE IS KEPT HERE WHEN IT ENDS", C_DIM, 1);
    return;
  }
  if (histPage >= gHistory.count) histPage = 0;
  const PastPet& r = gHistory.past[histPage];
  char b[64];
  int last = r.forms ? r.species[r.forms - 1] : SP_EGG;
  snprintf(b, sizeof b, "GEN %u  %s", r.generation, r.nick[0] ? r.nick : SPECIES[last].name);
  text(x + 8, y + 6, b, C_GOLD);
  if (!touchUi) {  // the touch layout has the count in the top bar
    snprintf(b, sizeof b, "%d/%d", histPage + 1, gHistory.count);
    text(x + w - 8 - textWidth(b), y + 6, b, C_DIM);
  }
  char span[12];
  lifeSpan(span, sizeof span, r.ageMin);
  snprintf(b, sizeof b, "LIVED %s  ", span);
  text(x + 8, y + 24, b, C_TEXT);
  uint16_t endC = r.death == DEATH_OLD_AGE ? C_GOOD : r.death == END_STARTED_OVER ? C_DIM : C_WARN;
  text(x + 8 + textWidth(b), y + 24, historyEndName(r.death), endC);
  // the forms it went through, egg left out when it grew past it (every life starts there)
  int first = (r.forms > 1 && r.species[0] == SP_EGG) ? 1 : 0, n = r.forms - first;
  if (n > 0) {
    int slot = (w - 16) / n;
    if (slot > 56) slot = 56;
    int left = W / 2 - slot * n / 2;
    for (int i = 0; i < n; i++) {
      int k = first + i, cx = left + slot * i + slot / 2;
      miniCreature(r.species[k], cx, y + 90, slot < 48 ? slot : 48);
      lifeSpan(b, sizeof b, r.at[k] > r.born ? (r.at[k] - r.born) / 60 : 0);
      textCentered(cx, y + 92, b, C_DIM, 1);
    }
  }
  snprintf(b, sizeof b, "MISTAKES %u  TRAINED %u  WON %u/%u  %s", r.mistakes, r.trainings, r.wins, r.battles,
           difficultyName(r.difficulty));
  textCentered(W / 2, y + h - 10, b, C_DIM, 1);
}

// ---- input on the home screen ------------------------------------------------------
void homeInput(const Input& in) {
  if (in.tiltR) cursor = cursor < 0 ? 0 : (cursor + 1) % 9;
  if (in.tiltL) cursor = cursor < 0 ? 8 : (cursor + 8) % 9;
  if (in.dbl) cursor = -1;
  if (in.off) { hostSleepNow(); return; }
  if (in.jolt > SHAKE_G * 1.4f && P->poop && now > shakeCool && P->alive) {
    shakeCool = now + 3000;
    doAct(UA_CLEAN);
    return;
  }
  if (!in.press) return;
  if (cursor < 0) { cursor = 0; return; }  // first press shows the cursor
  if (!P->alive) return;
  switch (cursor) {
    case 0: statusPage = 0; go(S_STATUS); break;
    case 1: openMenu(M_FEED, "FEED"); break;
    case 2: openMenu(M_TRAIN, "TRAIN"); break;
    case 3: openMenu(M_BATTLE, "BATTLE"); break;
    case 4: hostLinkScan(true); waiting = false; cursor = 4; linkSel = 0; go(S_LINK); break;
    case 5: doAct(UA_CLEAN); break;
    case 6: doAct(P->lightsOn ? UA_LIGHTS_OFF : UA_LIGHTS_ON); break;
    case 7: doAct(UA_MEDIC); break;
    case 8: openMenu(M_SETTINGS, "SETTINGS"); break;
  }
}
}  // namespace

// ---- public ------------------------------------------------------------------------
void uiInit(Pet* pet) {
  P = pet;
  scr = S_HOME;
  cursor = -1;
}

bool uiBusy() { return scr != S_HOME && scr != S_DEATH; }
bool uiWantsRadio() { return scr == S_INFO && wifiInfo; }   // the Wi-Fi screen shows it live

// Nobody's touched it in a while: close screens that would otherwise wait forever (menus, pages,
// a training meter waiting for a press). Animations, battles and evolving finish on their own.
void uiLeaveIdle() {
  switch (scr) {
    case S_MENU: case S_STATUS: case S_INFO: case S_MSG: case S_CHARGE: case S_SHAKE: case S_HISTORY: go(S_HOME); break;
    case S_LINK: if (!waiting) go(S_HOME); break;
    default: break;
  }
}
bool uiCallingAttention() { return P && petCalling(*P); }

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
  if (scr == S_BATTLE || scr == S_CHARGE || scr == S_SHAKE || scr == S_EVOLVE || scr == S_DEATH || !P->alive) {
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
  message("NO ANSWER", "MAYBE LATER", 1600, S_LINK);
}

void uiGiftReceived(const char* fromName, uint8_t item) {
  uint8_t* n = petItems(*P, item);
  if (!n) return;   // a gift this version doesn't know
  if (*n < 99) (*n)++;
  petLog(*P, EV_GIFT_IN, item);
  hostSave();
  char b[28];
  snprintf(b, sizeof b, "GIFT FROM %s", fromName);
  if (scr == S_HOME) startAnim(A_GIFT, giftFrame(item), 2200, b);
  else if (scr == S_LINK && !waiting) message(item == ITEM_PILL ? "A PILL FROM" : item == ITEM_ENERGY ? "ENERGY FROM" : "A TREAT FROM", fromName, 1800, S_LINK);
  else {   // shown back home
    strncpy(giftFrom, b, sizeof giftFrom - 1);
    giftFrom[sizeof giftFrom - 1] = 0;
    giftFromItem = giftFrame(item);
  }
}

// The link's answer for a gift hostLinkGift took (boards whose hostGiftConfirms is true).
void uiGiftDelivered(bool ok) {
  if (!giftSending) return;
  giftSending = false;
  if (ok) {
    petLog(*P, EV_GIFT_OUT, giftOutItem);
    hostSave();
  }
  if (scr == S_MSG && msgReturn == S_LINK)   // still showing "SENDING GIFT"
    message(ok ? "GIFT SENT!" : "NO ANSWER", ok ? peerName : "TRY AGAIN", ok ? 1500 : 1800, S_LINK);
}

void uiSetTouch(bool on) { touchUi = on; }

namespace {
bool canPet() { return P->alive && P->species != SP_EGG && !P->asleep; }

bool onPet(int x, int y) {
  if (P->species == SP_EGG) return false;
  Box b = petBox((int)petX);
  return x >= b.l - 10 && x <= b.r + 10 && y >= b.t - 10 && y <= GROUND_Y + 6;
}

bool onPoop(int x, int y) {
  for (int i = 0; i < P->poop && i < 8; i++) {
    int px = W - 36 - i * 26;
    if (x >= px - 6 && x < px + 32 && y >= GROUND_Y - 38 && y <= GROUND_Y + 6) return true;
  }
  return false;
}

// Home: tap an icon to open it, tap a poop to clean up, tap the pet to poke it, rub the screen
// to clean (or, with nothing to clean, to pet it).
bool touchHome(Input& in, bool tap, int x, int y) {
  if (!P->alive) return false;
  if (tc.down && !tc.used && tc.scrubs >= 3) {
    tc.used = true;
    if (P->poop) { doAct(UA_CLEAN); return true; }
    if (tc.y0 >= SCENE_Y0 && tc.y0 < SCENE_Y1 && canPet()) { startAnim(A_PET, 0, 1800); return true; }
  }
  if (!tap) return false;
  int slot = barSlotAt(x, y);
  if (slot >= 0) { cursor = slot; in.press = true; return false; }  // homeInput opens it
  cursor = -1;                                                    // a tilt cursor goes away
  if (onPoop(x, y)) { doAct(UA_CLEAN); return true; }
  if (onPet(x, y) && canPet() && now > pokeCool) {
    pokeCool = now + 900;
    startAnim(A_PET, 0, 1000);
    return true;
  }
  return false;
}

// Turns this frame's touch into what the button and tilt would do on the current screen, or acts
// on it directly. Returns true when it has dealt with the frame's input.
bool touchInput(Input& in) {
  bool downEdge = in.touching && !tc.down;
  if (downEdge) {
    tc = Touch{};
    tc.down = true;
    tc.x0 = tc.cx = in.cx;
    tc.y0 = tc.cy = in.cy;
    tc.at = now;
    tc.sel0 = menuSel;
  }
  if (in.touching) {
    tc.cx = in.cx;
    tc.cy = in.cy;
    if (abs(in.cx - tc.x0) > 12 || abs(in.cy - tc.y0) > 12) tc.moved = true;
    tc.scrubs += in.scrubs;
  } else {
    if (!tc.down) tc.used = false;  // a frame after the release: that touch is over
    tc.down = false;
  }
  bool tap = in.tap && !tc.used;
  int x = in.tx, y = in.ty;
  if (tap && backScreen() && onBack(x, y)) { in.dbl = true; return false; }
  bool inScene = y >= SCENE_Y0 && y < SCENE_Y1 + 8;
  switch (scr) {
    case S_HOME: return touchHome(in, tap, x, y);
    case S_STATUS:
      if (tap && inScene) in.press = true;
      else if (in.swipe == 'L') in.tiltR = true;
      else if (in.swipe == 'R') in.tiltL = true;
      break;
    case S_MENU: {
      if (menuTiles()) {
        int i = tap ? tileAt(x, y) : -1;
        if (i >= 0) { menuSel = i; in.press = true; }
        else if (in.swipe == 'R') in.dbl = true;
        break;
      }
      if (tc.down && tc.moved && tc.y0 >= SCENE_Y0) {  // drag to scroll: finger up shows later items
        int sel = tc.sel0 + (tc.y0 - tc.cy) / DRAG_STEP;
        menuSel = sel < 0 ? 0 : sel >= menuCount ? menuCount - 1 : sel;
      }
      int mid = (SCENE_Y0 + SCENE_Y1) / 2;
      if (tap && inScene) {
        // A row above or below moves it to the middle; the middle row picks.
        int d = (y - mid + (y >= mid ? WHEEL_ROW / 2 : -WHEEL_ROW / 2)) / WHEEL_ROW;
        d = d < -WHEEL_SIDE ? -WHEEL_SIDE : d > WHEEL_SIDE ? WHEEL_SIDE : d;
        if (d == 0) in.press = true;
        else {
          int sel = menuSel + d;
          menuSel = sel < 0 ? 0 : sel >= menuCount ? menuCount - 1 : sel;
        }
      } else if (in.swipe == 'R') {
        in.dbl = true;
      }
      break;
    }
    case S_INFO:
      if (tap && inScene) in.press = true;
      else if (in.swipe == 'R') in.dbl = true;
      break;
    case S_LINK:
      if (waiting) break;  // BACK cancels
      if (tap && inScene && Wd->peerCount) {
        int row = (y - (SCENE_Y0 + 29)) / 20;
        if (row >= 0 && row < Wd->peerCount) { linkSel = row; in.press = true; }
      } else if (in.swipe == 'R') {
        in.dbl = true;
      }
      break;
    case S_PROMPT:
      if (tap && y >= SCENE_Y0 + 50) {
        if (x < W / 2) in.press = true;
        else in.dbl = true;
      }
      break;
    case S_CHARGE:
    case S_BATTLE:  // timing games go on the touch, not the release
      if (downEdge && !(backScreen() && onBack(in.cx, in.cy))) in.press = true;
      break;
    case S_MSG:
      if (tap) in.press = true;
      break;
    case S_DEATH:
      if (tc.down && !tc.moved && !tc.used && now - tc.at >= 1500) { tc.used = true; in.clear = true; }
      else if (tap) in.press = true;
      break;
    case S_HISTORY:
      if (tap && inScene) in.press = true;
      else if (in.swipe == 'L') in.tiltR = true;
      else if (in.swipe == 'R') in.tiltL = true;
      break;
    default: break;
  }
  return false;
}
}  // namespace

namespace { void soundFrame(); }

void uiFrame(const Input& inRaw, const World& w) {
  Wd = &w;
  now = inRaw.ms;
  if (!P) return;
  Input in = inRaw;
  if (inRaw.touching || inRaw.tap || inRaw.swipe) keyNav = false;
  else if (inRaw.press || inRaw.dbl || inRaw.tiltL || inRaw.tiltR) keyNav = true;
  bool handled = touchUi && touchInput(in);

  if (gPetEvolvedFrom >= 0 && scr != S_BATTLE) {
    evoFrom = gPetEvolvedFrom;
    evoTo = P->species;
    gPetEvolvedFrom = -1;
    go(S_EVOLVE);
  }
  if (gPetDied) { gPetDied = false; go(S_DEATH); }
  if (giftFrom[0] && scr == S_HOME) { startAnim(A_GIFT, giftFromItem, 2200, giftFrom); giftFrom[0] = 0; }
  if (!P->alive && scr != S_DEATH && scr != S_MENU && scr != S_INFO && scr != S_MSG && scr != S_HISTORY) go(S_DEATH);

  // input
  switch (handled ? S_ANIM : scr) {  // S_ANIM: nothing more to do this frame
    case S_HOME: homeInput(in); break;
    case S_STATUS:
      if (in.dbl) go(S_HOME);
      else if (in.press || in.tiltR) statusPage = (statusPage + 1) % STATUS_PAGES;
      else if (in.tiltL) statusPage = (statusPage + STATUS_PAGES - 1) % STATUS_PAGES;
      break;
    case S_MENU:
      if (in.dbl && (menuId == M_BATTCAL || menuId == M_CARD)) openMenu(M_SETTINGS, "SETTINGS");
      else if (in.dbl && menuId == M_RESTORE) {
        if (restoreOffer) { restoreOffer = false; go(S_HOME); }
        else openMenu(M_CARD, "SD CARD");
      }
      else if (in.dbl) go(menuId == M_PEER ? S_LINK : S_HOME);
      else if (in.tiltR) menuSel = (menuSel + 1) % menuCount;
      else if (in.tiltL) menuSel = (menuSel + menuCount - 1) % menuCount;
      else if (in.press) menuSelect();
      break;
    case S_INFO:
      if (in.dbl) { wifiInfo = false; go(S_MENU); }
      else if (in.press && wifiInfo && (Wd->apState == 3 || (Wd->apState == 0 && (Wd->wifi == NET_ONLINE || Wd->wifi == NET_FAILED)))) hostWifiSetup();
      break;
    case S_CHARGE: updateCharge(in); break;
    case S_SHAKE: updateShake(in); break;
    case S_BATTLE: updateBattle(in); break;
    case S_LINK:
      if (waiting) {
        if (in.dbl || now > waitUntil) { waiting = false; if (now > waitUntil) message("NO ANSWER", "", 1400, S_LINK); }
        break;
      }
      if (in.dbl) { hostLinkScan(false); go(S_HOME); break; }
      if (in.tiltR && w.peerCount) linkSel = (linkSel + 1) % w.peerCount;
      if (in.tiltL && w.peerCount) linkSel = (linkSel + w.peerCount - 1) % w.peerCount;
      if (in.press && w.peerCount) {
        const LinkPeer& p = w.peers[linkSel < 0 ? 0 : linkSel >= w.peerCount ? w.peerCount - 1 : linkSel];
        peerUid = p.uid;
        strncpy(peerName, p.f.name, sizeof peerName - 1);
        openMenu(M_PEER, peerName);
      }
      break;
    case S_PROMPT:
      if (in.press) {
        if (!petCanBattle(*P)) { hostLinkAnswer(false); cpuBattle(); }  // shows why
        else hostLinkAnswer(true);                                       // battle starts when the host says so
        if (scr == S_PROMPT) go(S_HOME);
      } else if (in.dbl || now - promptAt > 15000) {
        hostLinkAnswer(false);
        go(S_HOME);
      }
      break;
    case S_MSG:
      if (now > msgUntil || in.press || in.dbl) {
        if (msgReturn == S_MENU && menuId == M_SETTINGS) { buildSettings(); scr = S_MENU; }
        else go(msgReturn);
      }
      break;
    case S_DEATH:
      if (in.clear || in.off) hostNewEgg();
      else if (in.press && gHistory.count) { histPage = 0; histReturn = S_DEATH; go(S_HISTORY); break; }
      if (P->alive) go(S_HOME);
      break;
    case S_HISTORY:
      if (in.dbl) go(histReturn == S_DEATH && !P->alive ? S_DEATH : histReturn == S_MENU ? S_MENU : S_HOME);
      else if (gHistory.count && (in.press || in.tiltR)) histPage = (histPage + 1) % gHistory.count;
      else if (gHistory.count && in.tiltL) histPage = (histPage + gHistory.count - 1) % gHistory.count;
      break;
    default: break;
  }
  if (scr == S_HOME) wander();
  soundFrame();

  // draw
  switch (scr) {
    case S_HOME: drawWorld(); drawHud(); break;
    case S_STATUS: drawStatus(); break;
    case S_MENU: drawMenu(); break;
    case S_INFO: drawInfo(); break;
    case S_ANIM: drawAnim(); break;
    case S_CHARGE: drawCharge(); break;
    case S_SHAKE: drawShake(); break;
    case S_BATTLE: drawBattle(); break;
    case S_LINK: drawLink(); break;
    case S_EVOLVE: drawEvolve(); break;
    case S_DEATH: drawDeath(); break;
    case S_HISTORY: drawHistory(); break;
    case S_MSG: drawMsg(); break;
    case S_PROMPT: drawPrompt(); break;
  }
  drawBars();
  if (in.hold > 0.05f && scr == S_HOME) {  // hold-to-sleep feedback
    int w2 = (int)(in.hold * (W - 40));
    rect(20, SCENE_Y1 - 6, w2, 3, C_GOLD);
  }
}

// ---- sound ---------------------------------------------------------------------
// Sounds are worked out from what changed since the last frame, so the game code doesn't have
// to call them. Boards without a speaker ignore all of it (api.cpp).
namespace {
struct Heard {   // last frame's state, kept small (it's permanent RAM on the C6, which has no speaker)
  bool init, calling, lightsOn, trResult, btHit;
  uint8_t scr, menu, poop, peers;
  int8_t cursor, menuSel, statusPage, histPage, linkSel, chew, trPhase, btPhase, btRound;
  int16_t shakes;
} heard;

void soundFrame() {
  Heard& h = heard;
  bool calling = petCalling(*P);
  if (!h.init) {   // first frame: nothing has "changed" yet
    h.init = true;
    h.scr = (uint8_t)scr;
    h.menu = (uint8_t)menuId;
    h.cursor = (int8_t)cursor;
    h.menuSel = (int8_t)menuSel;
    h.btPhase = h.btRound = h.chew = -1;
    h.calling = calling;
    h.lightsOn = P->lightsOn;
    h.poop = P->poop;
  }
  if (calling && !h.calling) hostSound(SND_CALL);
  h.calling = calling;
  if (P->poop > h.poop) hostSound(SND_POOP);
  h.poop = P->poop;
  if (P->lightsOn != h.lightsOn && P->alive) hostSound(P->lightsOn ? SND_LIGHTS_ON : SND_LIGHTS_OFF);
  h.lightsOn = P->lightsOn;

  if (scr != h.scr) {
    switch (scr) {
      case S_MENU:
      case S_STATUS:
      case S_HISTORY:
      case S_LINK:
      case S_INFO:
      case S_CHARGE:
      case S_SHAKE: hostSound(SND_SELECT); break;
      case S_HOME:
        if (h.scr != S_ANIM && h.scr != S_MSG && h.scr != S_BATTLE && h.scr != S_EVOLVE && h.scr != S_DEATH) hostSound(SND_BACK);
        break;
      case S_ANIM: {
        static const int8_t BY_ANIM[] = {-1, SND_REFUSE, SND_CLEAN, SND_HEAL, SND_HAPPY, SND_SAD, SND_GIFT, SND_PET};
        if (BY_ANIM[anim] >= 0) hostSound((uint8_t)BY_ANIM[anim]);
        break;
      }
      case S_EVOLVE: hostSound(evoFrom == SP_EGG ? SND_HATCH : SND_EVOLVE); break;
      case S_DEATH: hostSound(SND_DEATH); break;
      case S_PROMPT: hostSound(SND_LINK); break;
      case S_BATTLE: hostSound(SND_VS); break;
      default: break;
    }
    h.chew = -1;
    h.trPhase = (int8_t)trPhase;
    h.shakes = (int16_t)shakes;
    h.btPhase = -1;
    h.btRound = -1;
  } else {
    switch (scr) {
      case S_HOME:
        if (cursor != h.cursor && cursor >= 0) hostSound(SND_MOVE);
        break;
      case S_MENU:
        if (menuId != h.menu) hostSound(SND_SELECT);
        else if (menuSel != h.menuSel) hostSound(SND_MOVE);
        break;
      case S_STATUS: if (statusPage != h.statusPage) hostSound(SND_MOVE); break;
      case S_HISTORY: if (histPage != h.histPage) hostSound(SND_MOVE); break;
      case S_LINK:
        if (linkSel != h.linkSel) hostSound(SND_MOVE);
        if (Wd && Wd->peerCount > h.peers) hostSound(SND_LINK);
        break;
      case S_ANIM:
        if (anim == A_EAT && (now - t0) * 3.2f < animDur * 3.f) {   // a chew on each mouth frame
          int c = (int)((now / 280) & 1);
          if (c != h.chew && h.chew >= 0) hostSound(c ? SND_EAT : SND_EAT2);
          h.chew = (int8_t)c;
        }
        break;
      case S_CHARGE:
        if (trPhase == 1 && h.trPhase == 0) { hostSound(SND_SHOT); h.trResult = false; }
        if (trPhase == 1 && !h.trResult && now - t0 >= 700) {   // the shot lands
          hostSound(trLastHit ? SND_TRAIN_HIT : SND_MISS);
          h.trResult = true;
        }
        break;
      case S_SHAKE: if (shakes > h.shakes) hostSound(SND_SHAKE); break;
      case S_BATTLE:
        if (h.btPhase == 1 && bt.phase != 1 && bt.bonus > 0) hostSound(SND_CHARGE);   // charged and let go
        if (bt.phase == 3) {
          uint32_t el = now - t0;
          int round = (int)(el / 1300);
          float rt = (el % 1300) / 1300.f;
          if (round < bt.r.rounds) {
            if (round != h.btRound) { hostSound(SND_BSHOT); h.btRound = (int8_t)round; h.btHit = false; }
            if (rt >= 0.55f && !h.btHit) {   // the shots land: which way did it go?
              h.btHit = true;
              bool mine = bt.iAmA ? bt.r.aHit[round] : bt.r.bHit[round];
              bool theirs = bt.iAmA ? bt.r.bHit[round] : bt.r.aHit[round];
              if ((mine || theirs) && round == bt.r.rounds - 1) hostSound(SND_KO);   // the last blow
              else {
                if (mine) hostSound(SND_BHIT);
                if (theirs) hostSound(SND_HURT);
                if (!mine && !theirs) hostSound(SND_BMISS);
              }
            }
          }
        } else if (bt.phase == 4 && h.btPhase != 4) {
          hostSound((bt.iAmA ? bt.r.aWins : !bt.r.aWins) ? SND_WIN : SND_LOSE);
        }
        h.btPhase = (int8_t)bt.phase;
        break;
      default: break;
    }
    h.trPhase = (int8_t)trPhase;
    h.shakes = (int16_t)shakes;
  }
  h.scr = (uint8_t)scr;
  h.menu = (uint8_t)menuId;
  h.cursor = (int8_t)cursor;
  h.menuSel = (int8_t)menuSel;
  h.statusPage = (int8_t)statusPage;
  h.histPage = (int8_t)histPage;
  h.linkSel = (int8_t)linkSel;
  h.peers = (uint8_t)(Wd ? Wd->peerCount : 0);

  // Music, if it's on: none while it sleeps, at the big moments or once it's gone. "Battles"
  // plays the battle track in battles and nothing anywhere else.
  uint8_t m = MUS_NONE;
  if (gSettings.music == MUSIC_BATTLES && gSettings.sound) {
    if (scr == S_BATTLE) m = MUS_BATTLE;
  } else if (gSettings.music && gSettings.sound && P->alive && !P->asleep) {
    switch (scr) {
      case S_BATTLE: m = MUS_BATTLE; break;
      case S_CHARGE:
      case S_SHAKE: m = MUS_GAME; break;
      case S_EVOLVE:
      case S_DEATH:
      case S_PROMPT: m = MUS_NONE; break;
      default: m = MUS_HOME; break;
    }
  }
  hostMusic(m);
}
}  // namespace

// After a wipe (no pet was saved) with backups on the card: offer them before a new egg hatches.
void uiOfferRestore() {
  restoreOffer = true;
  openMenu(M_RESTORE, "RESTORE FROM CARD?");
}
