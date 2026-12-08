#!/usr/bin/env python3
"""Remakes the README pictures in docs/ from the current code and art.

    python3 tools/make_doc_images.py

screens.png and screens_tall.png are frames from the simulator (firmware/tools/run_sim.sh, normal
and tall), roster.png is every form cut from its frames, and web_pet.png / web_sprites.png are the
board's real web page (web_page.h) in headless Chromium, answered with the simulator's JSON and the
built-in sheets. Needs g++, Pillow, numpy and Playwright with Chromium.
"""
import glob, json, os, re, subprocess, sys
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = os.path.join(ROOT, "firmware", "byteling")
DOCS = os.path.join(ROOT, "docs")
WORK = "/tmp/byteling_docimg"
BG = (10, 8, 20)

SCREENS = ["home_day", "feed_menu", "status_2", "charge_shot", "battle_shots", "battle_end",
           "night_rain_lights_on", "snow_dusk", "evolved", "status_big_glytch", "peer_menu", "gift"]
SCREENS_TALL = ["home_day", "touch_feed_tiles", "battle_shots", "status_big_glytch", "evolved",
                "night_rain_lights_on"]
ROSTER = [["egg", "mote", "grit", "wickit"],
          ["nebbit", "lumiveil", "spinnet", "smoglet", "kindlet", "gravlet"],
          ["prismite", "halomir", "chrysalix", "comette", "ringlet", "glytch"],
          ["nebulisk", "hexmoth", "oculord", "borealyx", "bolidax", "pulsyx", "bitrot"],
          ["seraphex", "voidmantis", "abyssmaw", "novarex", "binaryx"],
          ["empyrean", "eclipsar", "singulon", "noctarch"],
          ["glytch_aurora", "glytch_stardust", "glytch_moth", "glytch_meteor", "glytch_gravity"],
          ["bitrot_aurora", "bitrot_stardust", "bitrot_moth", "bitrot_meteor", "bitrot_gravity"]]


def frames(d):
    """Simulator frames by tag (the part after NNN_)."""
    return {os.path.basename(p)[4:-4]: p for p in glob.glob(d + "/*.png")}


def grid(fr, names, cols, out, s=2, gap=16):
    ims = [Image.open(fr[n]).convert("RGB") for n in names]
    w, h = ims[0].size
    rows = (len(ims) + cols - 1) // cols
    im = Image.new("RGB", (cols * w * s + (cols - 1) * gap, rows * h * s + (rows - 1) * gap), BG)
    for i, f in enumerate(ims):
        im.paste(f.resize((w * s, h * s), Image.NEAREST), ((i % cols) * (w * s + gap), (i // cols) * (h * s + gap)))
    im.save(out)


def roster(fr, out, s=2, cols=7):
    x0, x1, y0, y1 = 96, 220, 86, 223        # the pet's box in a 320x263 frame
    cw, ch = (x1 - x0) * s, (y1 - y0) * s
    egg = Image.open(fr["sp_egg"]).convert("RGB")   # scenery either side of the pet, tiled behind each row
    strip = Image.new("RGB", (96 + 95, y1 - y0))
    strip.paste(egg.crop((0, y0, 96, y1)), (0, 0))
    strip.paste(egg.crop((225, y0, 320, y1)), (96, 0))
    strip = strip.resize((strip.width * s, ch), Image.NEAREST)
    im = Image.new("RGB", (cols * cw, len(ROSTER) * ch), BG)
    for r, row in enumerate(ROSTER):
        for k in range(0, cols * cw, strip.width):
            im.paste(strip, (k, r * ch))
        off = (cols - len(row)) * cw // 2
        for c, n in enumerate(row):
            f = Image.open(fr["sp_" + n]).convert("RGB").crop((x0, y0, x1, y1)).resize((cw, ch), Image.NEAREST)
            im.paste(f, (off + c * cw, r * ch))
    im.save(out)


DUMP = r'''
#include "sprites.h"
#include <stdio.h>
int main(int, char** argv) {
  char p[512]; snprintf(p, sizeof p, "%s/list.txt", argv[1]); FILE* L = fopen(p, "w");
  for (int i = 0; i < BUILTIN_SHEET_COUNT; i++) {
    const BuiltinSheet& b = BUILTIN_SHEETS[i];
    Sheet s; s.w = b.w; s.h = b.h; s.n = b.n; s.pk = b.pk;
    snprintf(p, sizeof p, "%s/%s.spr", argv[1], b.name); FILE* f = fopen(p, "wb");
    unsigned char hd[8] = {'B','S','P','R',1,b.w,b.h,b.n}; fwrite(hd, 1, 8, f);
    for (int k = 0; k < b.n; k++) { FrameReader r(s, k);
      for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) { uint16_t c = r.at(x, y); fwrite(&c, 2, 1, f); } }
    fclose(f); fprintf(L, "%s %d %d %d\n", b.name, b.w, b.h, b.n);
  }
  fclose(L);
}
'''


def web(simdir):
    from playwright.sync_api import sync_playwright
    spr = WORK + "/spr"
    os.makedirs(spr, exist_ok=True)
    open(WORK + "/dump.cpp", "w").write(DUMP)
    subprocess.check_call(["g++", "-O1", "-std=c++17", "-I" + CORE, WORK + "/dump.cpp",
                           os.path.join(CORE, "sprite_data.cpp"), "-o", WORK + "/dump"])
    subprocess.check_call([WORK + "/dump", spr])

    src = open(os.path.join(CORE, "web_page.h")).read()
    page = src[src.index('R"HTML(') + 7:src.index(')HTML"')]
    txt, dec, i, species = open(simdir + "/species.json").read(), json.JSONDecoder(), 0, []
    while True:                              # the roster comes in pages, one JSON object each
        while i < len(txt) and txt[i].isspace(): i += 1
        if i >= len(txt): break
        o, i = dec.raw_decode(txt, i)
        species += o["species"]
    by = {x["sheet"]: x for x in species}
    sheets = []
    for line in open(spr + "/list.txt"):
        n, w, h, c = line.split()
        label = {"bg_dawn": "SCENE: DAWN", "bg_day": "SCENE: DAY", "bg_dusk": "SCENE: DUSK",
                 "bg_night": "SCENE: NIGHT"}.get(n, n)
        if n in by:
            m = re.match(r"(glytch|bitrot)_(\w+)", n)
            label = by[n]["name"] + (" (%s)" % m.group(2).upper() if m else "")
        sheets.append(dict(name=n, label=label, w=int(w), h=int(h), n=int(c), custom=0, inUse=0, curW=int(w), curN=int(c)))

    st = json.load(open(simdir + "/state.json"))
    st.update(name="ZORP", species="borealyx", speciesName="BOREALYX", stage="ADULT", ageMin=4 * 1440 + 300,
              weight=34, hunger=3, strength=2, effort=2, energy=5, poop=1, sick=0, injured=0, asleep=0, lights=1,
              calling=0, mistakes=1, battles=9, wins=6, totalBattles=9, totalWins=6, generation=2,
              evolveInMin=26 * 60 + 15, batt=71, time=st["time"] + 20 * 3600 + 12 * 60, timeOk=1, speed=1,
              wifi=2, alive=1)
    st["weather"] = dict(st.get("weather", {}), code=61, temp=8.5, place="Salem")

    def route(r):
        u = r.request.url
        if u.endswith("/"): return r.fulfill(body=page, content_type="text/html")
        if "/api/state" in u: return r.fulfill(json=st)
        if "/api/sprites" in u: return r.fulfill(json=dict(sheets=sheets, fsFree=8_700_000))
        if "/api/sheet" in u: return r.fulfill(body=open("%s/%s.spr" % (spr, u.split("name=")[1]), "rb").read())
        if "/api/settings" in u: return r.fulfill(json=json.load(open(simdir + "/settings.json")))
        if "/api/log" in u: return r.fulfill(json=json.load(open(simdir + "/log.json")))
        if "/api/cmd" in u:
            if (r.request.post_data or "").startswith("species"): return r.fulfill(json=dict(species=species))
            return r.fulfill(json=dict(ok=True))
        r.fulfill(status=404)

    with sync_playwright() as p:
        b = p.chromium.launch()
        pg = b.new_page(viewport=dict(width=900, height=900))
        pg.route("http://byteling.local/**", route)
        pg.goto("http://byteling.local/")
        pg.wait_for_timeout(1500)
        pg.screenshot(path=DOCS + "/web_pet.png")
        pg.click("#nav button[data-s=sprites]")
        pg.wait_for_timeout(250)                 # while the cards are still on their first (idle) frame
        pg.screenshot(path=DOCS + "/web_sprites.png")
        b.close()


def main():
    sim = os.path.join(ROOT, "firmware", "tools", "run_sim.sh")
    norm, tall = WORK + "/sim", WORK + "/sim_tall"
    subprocess.check_call(["bash", sim, norm])
    subprocess.check_call(["bash", sim, tall], env=dict(os.environ, SIM_FLAGS="-DGFX_H=263 -DSPRITES_HD=1"))
    fn, ft = frames(norm), frames(tall)
    grid(fn, SCREENS, 3, DOCS + "/screens.png")
    grid(ft, SCREENS_TALL, 3, DOCS + "/screens_tall.png")
    roster(ft, DOCS + "/roster.png")
    web(norm)
    print("docs/: screens.png screens_tall.png roster.png web_pet.png web_sprites.png")


if __name__ == "__main__":
    sys.exit(main())
