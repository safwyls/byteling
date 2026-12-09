// Runs script.txt against the JS build of the core (zepp/app/core/core.js) and prints the same
// lines as core_native.cpp. Node only stands in for the watch's JS engine here.
import { readFileSync } from "node:fs";
import * as core from "../app/core/core.js";

const mem = () => new Uint8Array(core.memory.buffer);
const cstr = (p) => { const m = mem(); let e = p; while (m[e]) e++; return String.fromCharCode(...m.subarray(p, e)); };
const sum = (p, n) => {
  const m = mem();
  let h = 2166136261;
  for (let i = 0; i < n; i++) h = Math.imul(h ^ m[p + i], 16777619) >>> 0;
  return h.toString(16).padStart(8, "0");
};

core._initialize();
const tz = -8 * 3600;
let now = 0;
core.bl_settings_defaults();
for (const raw of readFileSync(process.argv[2], "utf8").split("\n")) {
  if (!raw || raw[0] === "#") continue;
  const [cmd, as, bs] = raw.trim().split(/\s+/);
  const a = Number(as || 0), b = Number(bs || 0);
  let r = 0;
  switch (cmd) {
    case "start": now = a; r = core.bl_start(now, b, 1); break;
    case "tick": now += a; r = core.bl_tick(now, tz) >>> 0; r = r * 1000 + (core.bl_take_evolved() + 1) * 10 + core.bl_take_died(); break;
    case "meat": r = core.bl_feed_meat(); break;
    case "protein": r = core.bl_feed_protein(); break;
    case "clean": r = core.bl_clean(); break;
    case "medic": r = core.bl_medic(); break;
    case "lights": core.bl_lights(a); break;
    case "train": core.bl_trained(a); break;
    case "steps": r = core.bl_add_steps(a); break;
    case "item": r = core.bl_use_item(a); break;
    case "battle": r = core.bl_cpu_battle(a, b); r = r * 1000 + core.bl_battle_opp() * 10 + core.bl_battle_won(); r = r * 10 + core.bl_battle_apply(a); break;
    case "newegg": core.bl_new_egg(now, a); break;
  }
  const P = core.bl_pet_ptr(), H = core.bl_history_ptr();
  console.log(`${cmd} ${r} | ${cstr(core.bl_species_name(core.bl_species()))} alive${core.bl_alive()} gen${core.bl_generation()} ` +
    `age${core.bl_age_days()} hu${core.bl_hunger()} st${core.bl_strength()} en${core.bl_energy()} w${core.bl_weight()} ` +
    `mis${core.bl_mistakes()} poop${core.bl_poop()} sick${core.bl_sick()} inj${core.bl_injured()} sleep${core.bl_asleep()} ` +
    `tr${core.bl_trainings()} ${core.bl_wins()}/${core.bl_battles()} | ${sum(P, core.bl_pet_size())} ${sum(H, core.bl_history_size())}`);
}
