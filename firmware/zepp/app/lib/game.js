// The watch's side of the rules core (core/core.js, the shared C++ compiled to JS): loading and
// saving the same Pet, Settings and History bytes as every other Byteling, the clock, and steps.
// The page (page/index.page.js) draws; this file knows nothing about widgets, so the Node test
// (tools/app_test.mjs) can drive it with a fake file system.
import * as core from "../core/core.js";

export const ACT = { OK: 0, REFUSED: 1, ASLEEP: 2, NOT_NEEDED: 3, OVERFED: 4, DEAD: 5, NO_ENERGY: 6, SICK: 7 };
export const ITEM = { TREAT: 0, PILL: 1, ENERGY: 2 };
export const STAGE = { EGG: 0, BABY1: 1, BABY2: 2, CHILD: 3, ADULT: 4, PERFECT: 5, ULTIMATE: 6 };
// Creature frames (sprites.h CreatureFrame), item frames (ItemFrame) and icon frames (IconFrame).
export const F = { IDLE_A: 0, IDLE_B: 1, HAPPY: 2, NO: 3, EAT_A: 4, EAT_B: 5, SLEEP: 6, ATTACK: 7 };
export const T = {
  MEAT: 0, MEAT1: 1, MEAT2: 2, PROTEIN: 3, PROTEIN1: 4, PROTEIN2: 5, POOP_A: 6, POOP_B: 7, PILL: 8,
  HEART: 9, HEART_EMPTY: 10, SHOT_A: 11, SHOT_B: 12, ZZZ: 13, SICK: 14, BANDAGE: 15, GRAVE: 16,
  GIFT: 17, ENERGY: 18, JAR: 19, JAR1: 20, JAR2: 21,
};
export const I = {
  STATUS: 0, FEED: 1, TRAIN: 2, BATTLE: 3, LINK: 4, CLEAN: 5, LIGHTS: 6, MEDIC: 7, SETTINGS: 8, CALL: 9,
  SUN: 10, MOON: 11,
};

let coreReady = false;   // the core's start-up (static data) may run only once per load

const FILES = { pet: "pet.bin", settings: "settings.bin", history: "hist.bin", steps: "steps.json" };

function bytes(ptr, n) {
  return new Uint8Array(core.memory.buffer, ptr, n);
}

// A NUL-terminated string the core left at `ptr` (ASCII only: names and words from the rules).
export function cstr(ptr) {
  const m = new Uint8Array(core.memory.buffer);
  let s = "";
  for (let i = ptr; m[i]; i++) s += String.fromCharCode(m[i]);
  return s;
}

export class Game {
  // io: { read(path) -> ArrayBuffer | undefined, write(path, ArrayBuffer), now() -> Date-like clock,
  //       steps() -> today's step count or -1 when the watch can't say }
  constructor(io) {
    this.io = io;
    this.core = core;
    if (!coreReady) { core._initialize(); coreReady = true; }
    const settings = this.readBytes(FILES.settings, core.bl_buf_size());
    if (settings) {
      bytes(core.bl_buf(), settings.length).set(settings);
      core.bl_settings_load(settings.length);
    } else {
      core.bl_settings_defaults();
    }
    // Pet and history are taken only at their exact size: anything else isn't one of ours.
    const hist = this.readBytes(FILES.history, core.bl_history_size());
    if (hist && hist.length === core.bl_history_size()) bytes(core.bl_history_ptr(), hist.length).set(hist);
    const pet = this.readBytes(FILES.pet, core.bl_pet_size());
    if (pet && pet.length === core.bl_pet_size()) bytes(core.bl_pet_ptr(), pet.length).set(pet);
    const t = this.clock();
    const fresh = core.bl_start(t.unix, this.seed(), io.steps() >= 0 ? 1 : 0);
    if (fresh) this.save();
    this.stepState = this.readSteps();
  }

  // A saved file's bytes, or null if it's missing, empty or longer than `max`.
  readBytes(path, max) {
    let raw;
    try { raw = this.io.read(path); } catch (e) { raw = undefined; }
    if (!raw || raw.byteLength === 0 || raw.byteLength > max) return null;
    return new Uint8Array(raw);
  }

  seed() {
    return (Math.random() * 4294967296) >>> 0;
  }

  // The watch's clock: unix seconds, the local time zone's offset, and the local hour.
  clock() {
    const c = this.io.now();
    const ms = c.getTime();
    const unix = Math.floor(ms / 1000);
    const localSec = c.getHours() * 3600 + c.getMinutes() * 60 + c.getSeconds();
    let tz = localSec - (unix % 86400);
    if (tz > 14 * 3600) tz -= 86400;
    if (tz < -12 * 3600) tz += 86400;
    tz = Math.round(tz / 900) * 900;   // zones are whole quarter hours
    return { unix, tz, hour: c.getHours(), minute: c.getMinutes(), day: Math.floor((unix + tz) / 86400) };
  }

  save() {
    const w = (path, ptr, n) => this.io.write(path, core.memory.buffer.slice(ptr, ptr + n));
    w(FILES.pet, core.bl_pet_ptr(), core.bl_pet_size());
    w(FILES.settings, core.bl_settings_ptr(), core.bl_settings_size());
    if (core.bl_history_dirty()) {
      w(FILES.history, core.bl_history_ptr(), core.bl_history_size());
      core.bl_history_saved();
    }
  }

  // Catches the pet up to now. Returns { evolvedFrom (-1 none), died }.
  tick() {
    const t = this.clock();
    const mins = core.bl_tick(t.unix, t.tz) >>> 0;
    const evolvedFrom = core.bl_take_evolved();
    const died = core.bl_take_died() !== 0;
    if (mins || evolvedFrom >= 0 || died) this.save();
    return { evolvedFrom, died };
  }

  // Steps walked since the app last looked (today's count from the watch, minus what was already
  // given). A new day starts the count again from zero. Returns the energy points they gave.
  readSteps() {
    let st = { day: -1, seen: 0 };
    try {
      const raw = this.io.read(FILES.steps);
      if (raw) st = JSON.parse(String.fromCharCode(...new Uint8Array(raw)));
    } catch (e) { /* first run */ }
    return st;
  }

  walk() {
    const today = this.io.steps();
    if (today < 0) return 0;
    const day = this.clock().day;
    const seen = this.stepState.day === day ? this.stepState.seen : 0;
    const walked = today > seen ? today - seen : 0;
    let gained = 0;
    if (walked > 0) gained = core.bl_add_steps(walked);
    const next = { day, seen: Math.max(today, seen) };
    if (next.day === this.stepState.day && next.seen === this.stepState.seen) return 0;   // nothing new to write
    this.stepState = next;
    const json = JSON.stringify(this.stepState);
    const buf = new Uint8Array(json.length);
    for (let i = 0; i < json.length; i++) buf[i] = json.charCodeAt(i);
    this.io.write(FILES.steps, buf.buffer);
    if (gained) this.save();
    return gained;
  }

  // ---- care: each returns an ACT result and saves ----
  act(fn) {
    const r = fn();
    this.save();
    return r;
  }
  feedMeat() { return this.act(() => core.bl_feed_meat()); }
  feedProtein() { return this.act(() => core.bl_feed_protein()); }
  useItem(it) { return this.act(() => core.bl_use_item(it)); }
  clean() { return this.act(() => core.bl_clean()); }
  medic() { return this.act(() => core.bl_medic()); }
  lights(on) { core.bl_lights(on ? 1 : 0); this.save(); }
  trained(ok) { core.bl_trained(ok ? 1 : 0); this.save(); }
  newEgg() { core.bl_new_egg(this.clock().unix, this.seed()); this.save(); }

  // A fight with a computer opponent, worked out but not yet applied. bonus 0..15 from the charge.
  // The seed picks the opponent and the shots: pass the same one again for the same opponent.
  battle(bonus, seed) {
    if (seed === undefined) seed = this.seed();
    const rounds = core.bl_cpu_battle(seed, bonus);
    const out = { seed, rounds, opp: core.bl_battle_opp(), won: core.bl_battle_won() !== 0, mine: [], theirs: [] };
    for (let r = 0; r < rounds; r++) {
      out.mine.push(core.bl_battle_my_hit(r) !== 0);
      out.theirs.push(core.bl_battle_opp_hit(r) !== 0);
    }
    return out;
  }
  battleApply(b) {
    const hurt = core.bl_battle_apply(b.seed) !== 0;
    this.save();
    return hurt;
  }

  // ---- reading the pet ----
  get pet() {
    const c = core;
    return {
      species: c.bl_species(), stage: c.bl_stage(), alive: c.bl_alive() !== 0, death: c.bl_death(),
      name: cstr(c.bl_name()), hunger: c.bl_hunger(), strength: c.bl_strength(), energy: c.bl_energy(),
      maxEnergy: c.bl_max_energy(), effort: c.bl_effort(), power: c.bl_power(), weight: c.bl_weight(),
      ageDays: c.bl_age_days(), generation: c.bl_generation(), mistakes: c.bl_mistakes(), poop: c.bl_poop(),
      sick: c.bl_sick() !== 0, injured: c.bl_injured() !== 0, asleep: c.bl_asleep(), lightsOn: c.bl_lights_on() !== 0,
      calling: c.bl_calling() !== 0, trainings: c.bl_trainings(), battles: c.bl_battles(), wins: c.bl_wins(),
      treats: c.bl_item_count(ITEM.TREAT), pills: c.bl_item_count(ITEM.PILL), energyTreats: c.bl_item_count(ITEM.ENERGY),
      canBattle: c.bl_can_battle() !== 0, stepsActive: c.bl_steps_active() !== 0,
      stepEnergy: c.bl_step_energy(), stepCap: c.bl_step_cap(),
    };
  }
  speciesName(sp) { return cstr(core.bl_species_name(sp)); }
  speciesFloats(sp) { return core.bl_species_floats(sp) !== 0; }
  tintName(sp) { return cstr(core.bl_tint_name(sp)); }
  stageName(st) { return cstr(core.bl_stage_name(st)); }
  endName(death) { return cstr(core.bl_end_name(death)); }

  // ---- settings ----
  get settings() {
    return {
      mortal: core.bl_get_mortal() !== 0, difficulty: core.bl_get_difficulty(),
      difficultyName: cstr(core.bl_difficulty_name()), stepsOff: core.bl_get_steps_off() !== 0,
    };
  }
  // EASY -> NORMAL -> HARD -> EASY, as on the boards (0 NORMAL, 1 EASY, 2 HARD).
  nextDifficulty() {
    const next = [2, 0, 1];
    const d = core.bl_get_difficulty();
    core.bl_set_difficulty(d >= 0 && d < 3 ? next[d] : 0);
    this.save();
  }
  toggleMortal() { core.bl_set_mortal(core.bl_get_mortal() ? 0 : 1); this.save(); }
  toggleSteps() { core.bl_set_steps_off(core.bl_get_steps_off() ? 0 : 1); this.save(); }
}
