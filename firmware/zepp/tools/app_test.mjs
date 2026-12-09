// Runs the watch app's real page (app/page/index.page.js) against zos_mock.mjs: a pet from egg to
// battles, every screen and button, with the clock driven by the test. Writes the widget tree of
// each screen to <out>/NN_name.json for render_shots.py, and fails on any exception or on a pet
// that doesn't get where the care should take it.
//
//   node app_test.mjs /tmp/zepp_shots
import { register } from "node:module";
import { mkdirSync, writeFileSync } from "node:fs";
import { fileURLToPath, pathToFileURL } from "node:url";
import path from "node:path";

const here = path.dirname(fileURLToPath(import.meta.url));
const mockUrl = pathToFileURL(path.join(here, "zos_mock.mjs")).href;
register("data:text/javascript," + encodeURIComponent(
  `export async function resolve(s, c, n) { return s.startsWith("@zos/") ? { url: ${JSON.stringify(mockUrl)}, shortCircuit: true } : n(s, c); }`));

const out = process.argv[2] || "/tmp/zepp_shots";
mkdirSync(out, { recursive: true });
const mock = await import(mockUrl);
const { state, advance } = mock;
mock.installGlobals();
// 2026-12-09 08:30 in Salem (UTC-8)
state.now = Date.UTC(2026, 11, 9, 16, 30, 0);
const core = await import(pathToFileURL(path.join(here, "../app/core/core.js")).href);
await import(pathToFileURL(path.join(here, "../app/page/index.page.js")).href);
const page = state.page;

let shotNo = 0;
function shot(name) {
  const ws = state.widgets.filter((w) => w.visible).map((w) => ({ type: w.type, ...w.props, click_func: undefined }));
  const file = `${out}/${String(++shotNo).padStart(2, "0")}_${name}.json`;
  writeFileSync(file, JSON.stringify(ws));
}
function find(pred) {
  const w = state.widgets.find((x) => x.visible && pred(x));
  if (!w) throw new Error("no such widget on screen: " + pred.toString());
  return w;
}
function tapImg(src) {
  const w = find((x) => x.type === "IMG" && x.props.src === src);
  for (const fn of w.listeners.CLICK_UP || []) fn({ x: w.props.x, y: w.props.y });
}
function tapAny() {
  const w = state.widgets.find((x) => x.listeners.CLICK_UP);
  for (const fn of w.listeners.CLICK_UP) fn({});
}
function press(label) {
  const w = find((x) => x.type === "BUTTON" && x.props.text.startsWith(label));
  w.props.click_func(w);
}
function texts() {
  return state.widgets.filter((w) => w.visible && (w.type === "TEXT" || w.type === "BUTTON")).map((w) => w.props.text).join(" | ");
}
function expect(cond, what) {
  if (!cond) throw new Error(`expected ${what}; screen: ${texts()}`);
}
const MIN = 60000, HOUR = 60 * MIN;
const reopen = () => { page.onDestroy(); state.widgets.length = 0; state.timers.length = 0; page.onInit(); page.build(); };
const lead = (n) => String(n).padStart(2, "0");

// Look after the pet through the core directly, as a careful owner would between visits.
function careFor(ms) {
  const end = state.now + ms;
  while (state.now < end) {
    state.now += 20 * MIN;
    core.bl_tick(Math.floor(state.now / 1000), state.localOffset);
    core.bl_take_evolved(); core.bl_take_died();
    if (!core.bl_alive()) throw new Error("the pet died under good care");
    if (core.bl_sick() || core.bl_injured()) core.bl_medic();
    if (core.bl_poop()) core.bl_clean();
    if (!core.bl_asleep()) {
      while (core.bl_hunger() < 4 && core.bl_feed_meat() === 0) {}
      if (core.bl_strength() < 4) core.bl_feed_protein();
      core.bl_lights(1);
    } else {
      core.bl_lights(0);
    }
  }
  // Leave it as the app would find it, saved.
  const save = (p, ptr, n) => state.files.set(p, core.memory.buffer.slice(ptr, ptr + n));
  save("pet.bin", core.bl_pet_ptr(), core.bl_pet_size());
  save("settings.bin", core.bl_settings_ptr(), core.bl_settings_size());
  save("hist.bin", core.bl_history_ptr(), core.bl_history_size());
}

// ---- first run: a new egg ----
page.onInit();
page.build();
expect(state.files.has("pet.bin"), "a saved pet on first run");
expect(new Uint8Array(state.files.get("pet.bin")).length === 280, "a 280-byte Pet, as on every board");
shot("egg");
advance(1200);
shot("egg_idle");

// The lights decide the egg: left on, Grit. Hatches within its time.
state.now += 11 * MIN;
advance(10000);
expect(texts().includes("HATCHING!"), "the hatching screen");
shot("hatching");
advance(2500);
expect(texts().includes("IT HATCHED!"), "a hatched pet");
shot("hatched");
advance(5000);
expect(texts().includes("GRIT"), "Grit (lights on at hatching)");
shot("home_grit");

// ---- feeding ----
tapImg("icons/1.png");
expect(texts().includes("MEAT"), "the feed menu");
shot("feed_menu");
press("MEAT");
advance(1000);
shot("eating");
advance(3000);

// ---- training is for Baby II and up ----
tapImg("icons/2.png");
expect(texts().includes("TOO YOUNG TO TRAIN"), "too young to train");
shot("too_young");

// ---- a day later: grown, with a mess ----
careFor(26 * HOUR);
state.now += 3 * HOUR;   // left alone a while: hungry, maybe poop
reopen();
advance(600);
shot("home_later");
const sp1 = core.bl_species();
expect(core.bl_stage() >= 2, `Baby II by now (stage ${core.bl_stage()}, ${texts()})`);

tapImg("icons/0.png");
shot("status");
expect(texts().includes("AGE"), "the status page");
press("BACK");

// ---- training: three charges, all hit at the top ----
if (core.bl_asleep()) { state.now += 10 * HOUR; reopen(); }
tapImg("icons/2.png");
expect(texts().includes("TAP AT THE TOP!"), "the charge game");
shot("train");
const trainedBefore = core.bl_trainings();
for (let r = 0; r < 3; r++) {
  // Wait for the meter's top: level = 0.5 + 0.5 sin(...) >= 0.78; poll the bar's height.
  let guard = 0;
  for (;;) {
    advance(40);
    const bar = state.widgets.filter((w) => w.type === "FILL_RECT" && w.props.w === 44).pop();
    if (bar.props.h >= 240 * 0.9) break;
    if (++guard > 200) throw new Error("the meter never reached the top");
  }
  tapAny();
  if (r === 0) shot("train_hit");
  advance(1200);
}
advance(400);
expect(core.bl_trainings() === trainedBefore + 1, "one training counted");
shot("trained");
advance(2000);

// ---- grow up to a child and battle ----
careFor(3 * 24 * HOUR);
reopen();
advance(600);
expect(core.bl_stage() >= 3, `a child by now (stage ${core.bl_stage()})`);
shot("home_child");
if (!core.bl_can_battle()) {
  // Make sure there's energy: a night's sleep fills it.
  careFor(14 * HOUR);
  reopen();
}
if (core.bl_asleep()) { careFor(10 * HOUR); reopen(); }
expect(core.bl_can_battle(), `a pet that can battle (energy ${core.bl_energy()}, asleep ${core.bl_asleep()})`);
const battlesBefore = core.bl_battles();
tapImg("icons/3.png");
expect(texts().includes("VS "), "the battle intro");
shot("battle_intro");
advance(1600);
expect(texts().includes("TAP TO CHARGE!"), "the battle charge");
advance(700);
tapAny();
advance(1200);
shot("battle_shots");
for (let guard = 0; !/YOU (WIN|LOSE)/.test(texts()); guard++) {
  advance(100);
  if (guard > 300) throw new Error("the battle never ended");
}
shot("battle_end");
advance(3200);
expect(core.bl_battles() === battlesBefore + 1, "the battle counted");
shot("after_battle");

// ---- lights and settings ----
tapImg("icons/6.png");
shot("lights_toggled");
tapImg("icons/8.png");
shot("settings");
press("LEVEL");
expect(texts().includes("LEVEL: HARD"), "NORMAL -> HARD");
press("LEVEL");
press("LEVEL");
expect(texts().includes("LEVEL: NORMAL"), "back to NORMAL");
// Swipe right goes back to the pet.
expect(state.gesture(mock.GESTURE_RIGHT) === true, "a swipe handled in a menu");
expect(texts().includes(" - "), "home after the swipe");

// ---- a night view ----
state.now = Date.UTC(2026, 11, 14, 6, 30, 0);   // 22:30 local
careFor(HOUR);
reopen();
advance(600);
shot("night");

// ---- neglect: gone for days with Death on ----
state.now += 6 * 24 * HOUR;
reopen();
advance(600);
if (core.bl_alive()) { state.now += 7 * 24 * HOUR; reopen(); advance(600); }
expect(!core.bl_alive() && texts().includes("IS GONE"), "the death screen after a week alone");
shot("death");
press("NEW EGG");
expect(core.bl_alive() && core.bl_species() === 0 && core.bl_generation() === 2, "generation 2 egg");
shot("new_egg");

expect(new Uint8Array(state.files.get("hist.bin")).length === core.bl_history_size(), "history saved");

page.onDestroy();
console.log(`app test: ok, ${shotNo} screens (first pet grew into species ${sp1}), ${state.vibrations} buzzes`);
