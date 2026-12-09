// Byteling on a Zepp OS watch (built for the 480x480 round Amazfit Balance 2 / 2 XT). The rules
// are the shared C++ core (lib/game.js -> core/core.js); this page draws it with Zepp widgets and
// turns taps into care. Screens: home, menus, status, charge training, battles, evolving, death.
import { createWidget, deleteWidget, widget, event, prop, align, text_style } from "@zos/ui";
import { readFileSync, writeFileSync } from "@zos/fs";
import { Time, Step, Vibrator, VIBRATOR_SCENE_SHORT_MIDDLE, VIBRATOR_SCENE_DURATION } from "@zos/sensor";
import { setPageBrightTime } from "@zos/display";
import { onGesture, offGesture, GESTURE_RIGHT } from "@zos/interaction";
import { Game, ACT, ITEM, STAGE, F, T, I } from "../lib/game.js";

const W = 480;
const C = {
  bg: 0x0a0614, panel: 0x241a40, press: 0x4b3a80, text: 0xf0eaff, dim: 0x8a80a8,
  gold: 0xffd060, good: 0x5ef08a, warn: 0xff6a6a, acc: 0x5af0ff,
};
const SCENE_Y = 148;   // the background band: 480x174
const SCENE_H = 174;
const PET = 180;       // creature frames are 60 px art at 3x

let game = null;
let time = null;
let stepSensor = null;
let vibrator = null;
let screen = "";
let widgets = [];
let timers = [];

// ---- small helpers ---------------------------------------------------------------
function add(type, opts) {
  const w = createWidget(type, opts);
  widgets.push(w);
  return w;
}
function every(ms, fn) {
  timers.push(setInterval(fn, ms));
}
function clearScreen() {
  for (const t of timers) clearInterval(t);
  timers = [];
  for (const w of widgets) deleteWidget(w);
  widgets = [];
}
function tap(w, fn) {
  try { w.addEventListener(event.CLICK_UP, fn); } catch (e) { /* not every widget takes taps */ }
  return w;
}
function nowMs() {
  return time.getTime();
}
function text(x, y, w, h, s, size, color, opts) {
  return add(widget.TEXT, Object.assign({
    x, y, w, h, text: s, text_size: size, color: color === undefined ? C.text : color,
    align_h: align.CENTER_H, align_v: align.CENTER_V, text_style: text_style.WRAP,
  }, opts || {}));
}
function img(x, y, src) {
  return add(widget.IMG, { x, y, src });
}
function rect(x, y, w, h, color, alpha) {
  const o = { x, y, w, h, color };
  if (alpha !== undefined) o.alpha = alpha;
  return add(widget.FILL_RECT, o);
}
function button(x, y, w, h, label, fn, color) {
  return add(widget.BUTTON, {
    x, y, w, h, text: label, text_size: 30, color: color || C.text, radius: h / 2,
    normal_color: C.panel, press_color: C.press, click_func: fn,
  });
}
function petSrc(sp, frame, right) {
  return `pets/${sp}_${right ? "r" : ""}${frame}.png`;
}
function buzz(long) {
  try { vibrator.start({ mode: long ? VIBRATOR_SCENE_DURATION : VIBRATOR_SCENE_SHORT_MIDDLE }); } catch (e) { /* no motor */ }
}
function bgName(hour) {
  if (hour >= 5 && hour < 8) return "dawn";
  if (hour >= 8 && hour < 17) return "day";
  if (hour >= 17 && hour < 20) return "dusk";
  return "night";
}
function go(fn) {
  clearScreen();
  fn();
}

// What petTick reported: show it before anything else.
function afterTick(r) {
  if (r.died) { buzz(true); go(() => deathScreen()); return true; }
  if (r.evolvedFrom >= 0) { buzz(true); go(() => evolveScreen(r.evolvedFrom)); return true; }
  return false;
}

// ---- home ------------------------------------------------------------------------
let toastUntil = 0;
let anim = null;   // { kind, item, until, text }

function home(toastText) {
  screen = "home";
  const p = game.pet;
  if (!p.alive) { deathScreen(); return; }
  const clock = game.clock();
  const floats = game.speciesFloats(p.species);

  rect(0, 0, W, W, C.bg);
  const clockText = text(140, 16, 200, 36, hhmm(clock), 26, C.dim);
  text(40, 52, 400, 44, `${p.name} - ${game.stageName(p.stage)}`, 30, C.gold);
  hearts(104, p);

  img(0, SCENE_Y, `bg/${p.lightsOn ? bgName(clock.hour) : "night"}.png`);
  const baseY = SCENE_Y + SCENE_H - PET - 6 - (floats ? 14 : 0);
  const pet = img(150, baseY, petSrc(p.species, F.IDLE_A));
  const side = img(40, SCENE_Y + 70, "items2/0.png");
  side.setProperty(prop.VISIBLE, false);
  const poops = [];
  const poopAt = [[360, SCENE_Y + 76], [24, SCENE_Y + 76], [372, SCENE_Y + 10], [12, SCENE_Y + 10]];
  for (let i = 0; i < Math.min(p.poop, 4); i++) poops.push(img(poopAt[i][0], poopAt[i][1], `items2/${T.POOP_A}.png`));
  if (p.asleep) img(300, SCENE_Y - 8, `items2/${T.ZZZ}.png`);
  else if (p.sick) img(310, SCENE_Y, `items2/${T.SICK}.png`);
  if (p.injured) img(96, SCENE_Y + 8, `items2/${T.BANDAGE}.png`);
  if (!p.lightsOn) rect(0, SCENE_Y, W, SCENE_H, 0x000000, 150);
  const call = p.calling ? img(84, SCENE_Y + 4, `icons/${I.CALL}.png`) : null;
  const toast = text(40, SCENE_Y + SCENE_H - 52, 400, 48, toastText || "", 28, C.gold);
  if (toastText) toastUntil = nowMs() + 1800;
  statesChanged(p);   // what this drawing shows

  // The action ring: two rows inside the circle.
  const row1 = [[I.FEED, feedMenu], [I.TRAIN, startTraining], [I.BATTLE, startBattle], [I.CLEAN, doClean], [I.LIGHTS, doLights]];
  const row2 = [[I.MEDIC, doMedic], [I.STATUS, statusScreen], [I.SETTINGS, settingsMenu]];
  row1.forEach(([icon, fn], i) => actionIcon(96 + i * 72, 362, icon, fn));
  row2.forEach(([icon, fn], i) => actionIcon(168 + i * 72, 426, icon, fn));

  let beat = 0;
  every(500, () => {
    beat++;
    const now = nowMs();
    const q = game.pet;
    let frame = (beat & 1) ? F.IDLE_B : F.IDLE_A;
    if (q.asleep) frame = F.SLEEP;
    let y = baseY;
    if (floats && !q.asleep) y += (beat & 1) ? -4 : 4;
    if (anim && now < anim.until) {
      if (anim.kind === "eat") {
        frame = (beat & 1) ? F.EAT_B : F.EAT_A;
        // Meat, protein and the energy jar have bitten-down frames; anything else stays whole.
        const left = (anim.until - now) / anim.len;   // 1 -> 0 as it eats
        const bites = anim.item === T.MEAT || anim.item === T.PROTEIN || anim.item === T.JAR;
        const item = anim.item + (bites ? (left > 0.66 ? 0 : left > 0.33 ? 1 : 2) : 0);
        side.setProperty(prop.VISIBLE, true);
        side.setProperty(prop.MORE, { src: `items2/${item}.png` });
      } else if (anim.kind === "happy") {
        frame = (beat & 1) ? F.HAPPY : F.IDLE_A;
      } else if (anim.kind === "no") {
        frame = F.NO;
      } else if (anim.kind === "heal") {
        frame = F.HAPPY;
        side.setProperty(prop.VISIBLE, true);
        side.setProperty(prop.MORE, { src: `items2/${anim.item}.png` });
      }
    } else if (anim) {
      anim = null;
      side.setProperty(prop.VISIBLE, false);
    }
    pet.setProperty(prop.MORE, { x: 150, y, src: petSrc(q.species, frame) });
    poops.forEach((w) => w.setProperty(prop.MORE, { src: `items2/${(beat & 1) ? T.POOP_B : T.POOP_A}.png` }));
    if (call) call.setProperty(prop.VISIBLE, (beat & 1) === 0);
    if (toastUntil && now > toastUntil) { toast.setProperty(prop.MORE, { text: "" }); toastUntil = 0; }
    if (beat % 20 === 0) {   // every 10 s: the clock, steps and the rules
      clockText.setProperty(prop.MORE, { text: hhmm(game.clock()) });
      const gained = game.walk();
      const r = game.tick();
      if (afterTick(r)) return;
      if (gained) refreshHome("+ENERGY FROM WALKING");
      else if (statesChanged(q)) refreshHome();
    }
  });
}

// The page widgets only change on a redraw; this keeps the last pet seen by the home screen.
let lastSeen = "";
function statesChanged(p) {
  const s = [p.species, p.hunger, p.strength, p.poop, p.sick, p.injured, p.asleep, p.lightsOn, p.calling, p.stage].join(",");
  const changed = s !== lastSeen;
  lastSeen = s;
  return changed;
}
function refreshHome(toastText) {
  go(() => home(toastText));
}

function hhmm(c) {
  return `${c.hour < 10 ? "0" : ""}${c.hour}:${c.minute < 10 ? "0" : ""}${c.minute}`;
}

function hearts(y, p) {
  const group = (x, icon, n) => {
    img(x, y, `items32/${icon}.png`);
    for (let i = 0; i < 4; i++) img(x + 38 + i * 34, y, `items32/${i < n ? T.HEART : T.HEART_EMPTY}.png`);
  };
  group(56, T.MEAT, p.hunger);
  group(252, T.PROTEIN, p.strength);
}

function actionIcon(cx, cy, icon, fn) {
  const hit = tap(rect(cx - 32, cy - 30, 64, 60, C.bg), fn);
  tap(img(cx - 24, cy - 24, `icons/${icon}.png`), fn);
  return hit;
}

// ---- care ------------------------------------------------------------------------
function play(kind, item, ms, toastText) {
  anim = { kind, item, until: nowMs() + ms, len: ms };
  refreshHome(toastText);
}

function refusal(r) {
  const p = game.pet;
  switch (r) {
    case ACT.ASLEEP: return refreshHome(`ZZZ... ${p.asleep === 2 ? "IT'S NAPPING" : "IT'S ASLEEP"}`);
    case ACT.NOT_NEEDED: return refreshHome("NOT NEEDED");
    case ACT.DEAD: return refreshHome();
    case ACT.NO_ENERGY: return refreshHome("TOO TIRED - LET IT SLEEP");
    case ACT.SICK: return play("no", 0, 1600, "IT FEELS SICK");
    default: return play("no", 0, 1600, "NO!");
  }
}

function feed(kind) {
  let r;
  if (kind === "meat") {
    r = game.feedMeat();
    if (r === ACT.OK || r === ACT.OVERFED) return play("eat", T.MEAT, 2400, r === ACT.OVERFED ? "SO FULL..." : "");
  } else if (kind === "protein") {
    r = game.feedProtein();
    if (r === ACT.OK || r === ACT.OVERFED) return play("eat", T.PROTEIN, 2400, r === ACT.OVERFED ? "TOO MUCH!" : "");
  } else if (kind === "treat") {
    r = game.useItem(ITEM.TREAT);
    if (r === ACT.OK) return play("eat", T.GIFT, 2400, "A TREAT!");
  } else if (kind === "energy") {
    r = game.useItem(ITEM.ENERGY);
    if (r === ACT.OK) return play("eat", T.JAR, 2400, "ENERGY UP!");
    if (r === ACT.NOT_NEEDED) return refreshHome("ENERGY'S ALREADY FULL");
  }
  refusal(r);
}

function doClean() {
  const p = game.pet;
  if (!p.alive) return;
  if (p.poop === 0) return refusal(ACT.NOT_NEEDED);
  const r = game.clean();
  if (r === ACT.OK) play("happy", 0, 1600, "ALL CLEAN!");
  else refusal(r);
}

function doMedic() {
  const r = game.medic();
  if (r === ACT.OK) play("heal", T.PILL, 1800, "FEELING BETTER");
  else refusal(r);
}

function doLights() {
  const p = game.pet;
  game.lights(!p.lightsOn);
  refreshHome(p.lightsOn ? "LIGHTS OFF" : "LIGHTS ON");
}

// ---- menus -----------------------------------------------------------------------
// A title and up to four choices, with BACK at the bottom of the circle.
function menu(title, items) {
  go(() => {
    screen = "menu";
    rect(0, 0, W, W, C.bg);
    text(60, 40, 360, 56, title, 34, C.gold);
    items.slice(0, 4).forEach((it, i) => button(70, 110 + i * 72, 340, 60, it.label, it.fn, it.color));
    button(140, 404, 200, 56, "BACK", () => refreshHome(), C.dim);
  });
}

function feedMenu() {
  const p = game.pet;
  if (!p.alive) return;
  const items = [
    { label: "MEAT", fn: () => feed("meat") },
    { label: "PROTEIN", fn: () => feed("protein") },
  ];
  if (p.treats) items.push({ label: `TREAT x${p.treats}`, fn: () => feed("treat") });
  if (p.energyTreats) items.push({ label: `ENERGY x${p.energyTreats}`, fn: () => feed("energy") });
  menu("FEED", items);
}

function settingsMenu() {
  const s = game.settings;
  menu("SETTINGS", [
    { label: `LEVEL: ${s.difficultyName}`, fn: () => { game.nextDifficulty(); settingsMenu(); } },
    { label: `DEATH: ${s.mortal ? "ON" : "OFF"}`, fn: () => { game.toggleMortal(); settingsMenu(); } },
    { label: `STEPS: ${s.stepsOff ? "OFF" : "ON"}`, fn: () => { game.toggleSteps(); settingsMenu(); } },
    { label: "NEW EGG", fn: confirmNewEgg, color: C.warn },
  ]);
}

function confirmNewEgg() {
  menu("START OVER?", [
    { label: "NO, KEEP IT", fn: () => refreshHome() },
    { label: "YES, NEW EGG", fn: () => { game.newEgg(); refreshHome("A NEW EGG!"); }, color: C.warn },
  ]);
}

function statusScreen() {
  go(() => {
    screen = "status";
    const p = game.pet;
    const tint = game.tintName(p.species);
    rect(0, 0, W, W, C.bg);
    const lines = [
      `${p.name}${tint ? ` (${tint.toUpperCase()})` : ""}`,
      `${game.stageName(p.stage)} - GEN ${p.generation}`,
      `AGE ${p.ageDays}d - ${p.weight}g`,
      `HUNGER ${p.hunger}/4 - STRENGTH ${p.strength}/4`,
      `ENERGY ${p.energy}/${p.maxEnergy} - EFFORT ${p.effort}/4`,
      `WON ${p.wins}/${p.battles} - TRAINED ${p.trainings}`,
      `MISTAKES ${p.mistakes} - ${game.settings.difficultyName}`,
    ];
    if (p.stepsActive) lines.push(`WALKING: ${p.stepEnergy}/${p.stepCap} ENERGY TODAY`);
    text(50, 60, 380, 330, lines.join("\n"), 26, C.text);
    button(140, 404, 200, 56, "BACK", () => refreshHome(), C.dim);
  });
}

// ---- training: the charge meter (as the boards' CHARGE) ------------------------------
// A vertical meter with the gold zone at the top. Returns its level bar; bar.parts is the lot.
function meterWidgets(x, y, h) {
  const parts = [
    rect(x - 2, y - 2, 48, h + 4, C.dim),
    rect(x, y, 44, h, 0x0a0614),
    rect(x, y, 44, Math.round(h * 0.22), C.gold, 70),
  ];
  const bar = rect(x, y + h, 44, 0, C.acc);
  parts.push(bar);
  bar.parts = parts;
  return bar;
}
function setMeter(bar, x, y, h, level, zone) {
  const f = Math.round(level * h);
  bar.setProperty(prop.MORE, { x, y: y + h - f, w: 44, h: f, color: level >= zone ? C.good : C.acc });
}

function startTraining() {
  const p = game.pet;
  if (!p.alive || p.stage < STAGE.BABY2) return refreshHome("TOO YOUNG TO TRAIN");
  if (p.asleep) return refusal(ACT.ASLEEP);
  go(() => {
    screen = "train";
    rect(0, 0, W, W, C.bg);
    const sp = p.species;
    const MX = 110, MY = 110, MH = 240, ZONE = 0.78;
    const title = text(60, 40, 360, 50, "TAP AT THE TOP!", 32, C.text);
    const bar = meterWidgets(MX, MY, MH);
    const me = img(220, 140, petSrc(sp, F.IDLE_A));
    const roundText = text(140, 380, 200, 40, "1/3", 30, C.dim);
    let round = 0, hits = 0, phase = 0, level = 0, t0 = nowMs(), done = false;
    const onTap = () => {
      if (phase !== 0 || done) return;
      const hit = level >= ZONE;
      hits += hit ? 1 : 0;
      phase = 1;
      t0 = nowMs();
      title.setProperty(prop.MORE, { text: hit ? "HIT!" : "MISS", color: hit ? C.good : C.warn });
      me.setProperty(prop.MORE, { src: petSrc(sp, F.ATTACK) });
      if (hit) buzz(false);
    };
    widgets.forEach((w) => tap(w, onTap));
    every(40, () => {
      if (done) return;
      const el = nowMs() - t0;
      if (phase === 0) {
        const speed = 0.9 + round * 0.35;
        level = 0.5 + 0.5 * Math.sin((el / 1000) * 6.2832 * speed - 1.57);
        setMeter(bar, MX, MY, MH, level, ZONE);
      } else if (el > 1100) {
        round++;
        phase = 0;
        t0 = nowMs();
        me.setProperty(prop.MORE, { src: petSrc(sp, F.IDLE_A) });
        title.setProperty(prop.MORE, { text: "TAP AT THE TOP!", color: C.text });
        if (round >= 3) {
          done = true;
          const ok = hits >= 2;
          game.trained(ok);
          play(ok ? "happy" : "no", 0, 1600, ok ? "STRONGER!" : "KEEP TRYING");
          return;
        }
        roundText.setProperty(prop.MORE, { text: `${round + 1}/3` });
      }
    });
  });
}

// ---- battles against the computer ---------------------------------------------------
function startBattle() {
  const p = game.pet;
  if (!p.alive) return;
  if (!p.canBattle) {
    if (p.stage < STAGE.CHILD) return refreshHome("TOO YOUNG TO BATTLE");
    if (p.sick || p.injured) return refreshHome("IT NEEDS MEDICINE FIRST");
    if (p.asleep) return refusal(ACT.ASLEEP);
    if (p.stepsActive && p.stepEnergy < p.stepCap) return refreshHome("NO ENERGY: WALK, SLEEP, PROTEIN");
    return refreshHome("NO ENERGY: SLEEP OR PROTEIN");
  }
  go(() => {
    screen = "battle";
    rect(0, 0, W, W, C.bg);
    img(0, SCENE_Y, `bg/${bgName(game.clock().hour)}.png`);
    const sp = p.species;
    // Pick the opponent now (the fight itself is worked out after the charge, with its bonus,
    // from the same seed: the same opponent).
    let b = null;
    const preview = game.battle(0);
    const opp = preview.opp;
    const title = text(40, 40, 400, 50, `VS ${game.speciesName(opp)}`, 32, C.gold);
    const oppImg = img(10, SCENE_Y + SCENE_H - PET - 6, petSrc(opp, F.IDLE_A, true));
    const meImg = img(290, SCENE_Y + SCENE_H - PET - 6, petSrc(sp, F.IDLE_A));
    const myShot = img(0, 0, `items2/${T.SHOT_A}.png`);
    const theirShot = img(0, 0, `items2/${T.SHOT_A}.png`);
    myShot.setProperty(prop.VISIBLE, false);
    theirShot.setProperty(prop.VISIBLE, false);
    // Each side's health under it: three hearts, one lost per hit taken (three hits win).
    const pipRow = (x) => [0, 1, 2].map((i) => img(x + i * 36, 336, `items32/${T.HEART_EMPTY}.png`));
    const oppPips = pipRow(46);
    const myPips = pipRow(326);
    oppPips.concat(myPips).forEach((w) => w.setProperty(prop.MORE, { src: `items32/${T.HEART}.png` }));
    const pips = (row, n) => row.forEach((w, i) => w.setProperty(prop.MORE, { src: `items32/${i < n ? T.HEART : T.HEART_EMPTY}.png` }));
    const MX = 218, MY = 100, MH = 200;
    let bar = null;
    let phase = 0, t0 = nowMs(), level = 0, bonus = 0, applied = false;
    const onTap = () => {
      if (phase !== 1) return;
      bonus = Math.floor(level * 15);
      phase = 2;
    };
    widgets.forEach((w) => tap(w, onTap));
    every(40, () => {
      const el = nowMs() - t0;
      if (phase === 0 && el > 1500) {
        phase = 1;
        t0 = nowMs();
        title.setProperty(prop.MORE, { text: "TAP TO CHARGE!", color: C.text });
        bar = meterWidgets(MX, MY, MH);
        tap(bar, onTap);
      } else if (phase === 1) {
        level = 0.5 + 0.5 * Math.sin((el / 1000) * 6.2832 * 1.1 - 1.57);
        setMeter(bar, MX, MY, MH, level, 0.78);
        if (el > 4000) { bonus = 0; phase = 2; }
      } else if (phase === 2) {
        b = game.battle(bonus, preview.seed);
        bar.parts.forEach((w) => w.setProperty(prop.VISIBLE, false));
        phase = 3;
        t0 = nowMs();
        title.setProperty(prop.MORE, { text: "FIGHT!", color: C.gold });
      } else if (phase === 3) {
        const round = Math.floor(el / 1300);
        if (round >= b.rounds) { phase = 4; t0 = nowMs(); return; }
        const rt = (el % 1300) / 1300;
        let mine = 0, theirs = 0;
        for (let i = 0; i < b.rounds; i++) {
          if (i < round || (i === round && rt > 0.55)) { mine += b.mine[i] ? 1 : 0; theirs += b.theirs[i] ? 1 : 0; }
        }
        pips(oppPips, 3 - mine);
        pips(myPips, 3 - theirs);
        const flying = rt < 0.55;
        const s = rt / 0.55;
        meImg.setProperty(prop.MORE, { src: petSrc(sp, flying ? F.ATTACK : F.IDLE_A) });
        oppImg.setProperty(prop.MORE, { src: petSrc(opp, flying ? F.ATTACK : F.IDLE_A, true) });
        myShot.setProperty(prop.VISIBLE, flying);
        theirShot.setProperty(prop.VISIBLE, flying);
        if (flying) {
          const yBase = SCENE_Y + 60;
          myShot.setProperty(prop.MORE, { x: Math.round(300 - s * 240), y: yBase - (b.mine[round] ? 0 : Math.round(s * 60)) });
          theirShot.setProperty(prop.MORE, { x: Math.round(80 + s * 240), y: yBase + 20 - (b.theirs[round] ? 0 : Math.round(s * 60)) });
        } else if (rt < 0.6 && b.theirs[round]) {
          buzz(false);
        }
      } else if (phase === 4) {
        if (!applied) {
          applied = true;
          const hurt = game.battleApply(b);
          meImg.setProperty(prop.MORE, { src: petSrc(sp, b.won ? F.HAPPY : F.NO) });
          title.setProperty(prop.MORE, { text: b.won ? "YOU WIN!" : "YOU LOSE", color: b.won ? C.good : C.warn });
          b.hurt = hurt;
        }
        if (el > 2800) {
          if (afterTick(game.tick())) return;
          refreshHome(b.hurt ? "OUCH! IT GOT HURT" : "");
        }
      }
    });
  });
}

// ---- evolving and dying ----------------------------------------------------------------
function evolveScreen(from) {
  screen = "evolve";
  const p = game.pet;
  rect(0, 0, W, W, C.bg);
  const hatching = from === 0;   // SP_EGG
  const title = text(40, 50, 400, 50, hatching ? "HATCHING!" : "EVOLVING!", 34, C.gold);
  const sprite = img(150, 140, petSrc(from, F.IDLE_A));
  const name = text(40, 340, 400, 80, "", 30, C.text);
  let beat = 0;
  const finish = () => { if (beat >= 8) refreshHome(); };
  widgets.forEach((w) => tap(w, finish));
  every(250, () => {
    beat++;
    if (beat < 8) sprite.setProperty(prop.MORE, { src: petSrc((beat & 1) ? p.species : from, F.IDLE_A) });
    else if (beat === 8) {
      sprite.setProperty(prop.MORE, { src: petSrc(p.species, F.HAPPY) });
      title.setProperty(prop.MORE, { text: hatching ? "IT HATCHED!" : "IT EVOLVED!" });
      name.setProperty(prop.MORE, { text: `${game.speciesName(p.species)}\n${game.stageName(p.stage)}` });
    } else if (beat > 24) refreshHome();
  });
}

function deathScreen() {
  screen = "death";
  const p = game.pet;
  rect(0, 0, W, W, C.bg);
  img(192, 110, `items2/${T.GRAVE}.png`);
  text(40, 220, 400, 120, `${p.name}\nIS GONE\n${game.endName(p.death)} - ${p.ageDays} DAYS`, 30, C.text);
  button(110, 350, 260, 60, "NEW EGG", () => { game.newEgg(); refreshHome("A NEW EGG!"); }, C.gold);
}

// ---- the page ------------------------------------------------------------------------
Page({
  onInit() {
    time = new Time();
    try { stepSensor = new Step(); } catch (e) { stepSensor = null; }
    try { vibrator = new Vibrator(); } catch (e) { vibrator = null; }
    game = new Game({
      read: (path) => readFileSync({ path }),
      write: (path, data) => writeFileSync({ path, data }),
      now: () => time,
      steps: () => (stepSensor ? stepSensor.getCurrent() : -1),
    });
  },
  build() {
    setPageBrightTime({ brightTime: 30000 });
    // Swiping right goes back to the pet; on the pet it leaves the app as usual. Not mid-fight.
    onGesture({
      callback: (e) => {
        if (e !== GESTURE_RIGHT || screen === "home" || screen === "death") return false;
        if (screen !== "battle") refreshHome();
        return true;
      },
    });
    game.walk();
    const r = game.tick();
    if (!afterTick(r)) home();
  },
  onDestroy() {
    offGesture();
    clearScreen();
    if (game) game.save();
  },
});
