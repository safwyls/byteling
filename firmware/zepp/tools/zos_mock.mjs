// A stand-in for the Zepp OS device APIs the watch app uses (@zos/ui, fs, sensor, display,
// interaction), so app_test.mjs can run the real page in Node: widgets are recorded (and drawn to
// PNGs by render_shots.py), files live in memory, and the clock and timers are under the test's
// control. It checks the shapes of calls, not how the watch draws them.
export const state = {
  widgets: [], nextId: 1, files: new Map(), now: 0, localOffset: -8 * 3600, steps: 0,
  timers: [], nextTimer: 1, gesture: null, page: null, vibrations: 0, errors: [],
};

// ---- @zos/ui ----
export const widget = { IMG: "IMG", TEXT: "TEXT", FILL_RECT: "FILL_RECT", BUTTON: "BUTTON" };
export const prop = { MORE: "MORE", VISIBLE: "VISIBLE" };
export const event = { CLICK_UP: "CLICK_UP", CLICK_DOWN: "CLICK_DOWN" };
export const align = { CENTER_H: "center_h", CENTER_V: "center_v", LEFT: "left" };
export const text_style = { WRAP: "wrap", NONE: "none" };

const REQUIRED = {
  IMG: ["x", "y", "src"], TEXT: ["x", "y", "w", "h"], FILL_RECT: ["x", "y", "w", "h", "color"],
  BUTTON: ["x", "y", "w", "h"],
};

export function createWidget(type, opts) {
  if (!REQUIRED[type]) throw new Error(`unknown widget ${type}`);
  for (const k of REQUIRED[type]) if (opts[k] === undefined) throw new Error(`${type} needs ${k}: ${JSON.stringify(opts)}`);
  const w = {
    id: state.nextId++, type, props: Object.assign({}, opts), visible: true, listeners: {},
    setProperty(id, val) {
      if (id === prop.VISIBLE) { this.visible = !!val; return; }
      if (id === prop.MORE) {
        if (type === "BUTTON") for (const k of ["x", "y", "w", "h"]) if (val[k] === undefined) throw new Error("BUTTON MORE needs x,y,w,h");
        Object.assign(this.props, val);
        return;
      }
      throw new Error(`setProperty: unknown id ${id}`);
    },
    getProperty(id) { return id === prop.VISIBLE ? this.visible : this.props; },
    addEventListener(ev, fn) { (this.listeners[ev] = this.listeners[ev] || []).push(fn); },
  };
  state.widgets.push(w);
  return w;
}
export function deleteWidget(w) {
  const i = state.widgets.indexOf(w);
  if (i < 0) throw new Error("deleteWidget: not a live widget");
  state.widgets.splice(i, 1);
}

// ---- @zos/fs ----
export function readFileSync({ path, options }) {
  const b = state.files.get(path);
  if (!b) return undefined;
  if (options && options.encoding) return Buffer.from(b).toString("utf8");
  return b.slice(0);
}
export function writeFileSync({ path, data }) {
  if (!(data instanceof ArrayBuffer)) throw new Error(`writeFileSync ${path}: data must be an ArrayBuffer here`);
  state.files.set(path, data.slice(0));
}

// ---- @zos/sensor ----
export class Time {
  getTime() { return state.now; }
  local() { return new Date(state.now + state.localOffset * 1000); }
  getHours() { return this.local().getUTCHours(); }
  getMinutes() { return this.local().getUTCMinutes(); }
  getSeconds() { return this.local().getUTCSeconds(); }
}
export class Step {
  getCurrent() { return state.steps; }
  getTarget() { return 8000; }
}
export const VIBRATOR_SCENE_SHORT_MIDDLE = 1;
export const VIBRATOR_SCENE_DURATION = 2;
export class Vibrator {
  start() { state.vibrations++; }
  stop() {}
}

// ---- @zos/display, @zos/interaction ----
export function setPageBrightTime() { return 0; }
export const GESTURE_RIGHT = 4;
export function onGesture({ callback }) { state.gesture = callback; }
export function offGesture() { state.gesture = null; }

// ---- globals the page expects ----
export function installGlobals() {
  globalThis.Page = (p) => { state.page = p; };
  globalThis.App = () => {};
  globalThis.setInterval = (fn, ms) => {
    const id = state.nextTimer++;
    state.timers.push({ id, fn, ms, due: state.now + ms });
    return id;
  };
  globalThis.clearInterval = (id) => { state.timers = state.timers.filter((t) => t.id !== id); };
}

// Runs the clock forward, firing timers in order (as the watch would, one at a time). The clock
// never runs backwards, even for a timer that was due before a jump.
export function advance(ms) {
  const end = state.now + ms;
  for (;;) {
    let next = null;
    for (const t of state.timers) if (t.due <= end && (!next || t.due < next.due)) next = t;
    if (!next) break;
    // A timer that fell behind (the test jumped the clock) fires once, now, and goes on from there.
    if (next.due > state.now) state.now = next.due;
    next.due = state.now + next.ms;
    try { next.fn(); } catch (e) { state.errors.push(e); throw e; }
  }
  state.now = end;
}
