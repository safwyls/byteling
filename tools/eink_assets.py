"""Builds the e-ink art for the Wio Tracker L1 version: every sheet in 4 greys (2 bits) plus a
transparency mask, written as firmware/byteling_eink/gsprite_data.cpp, and a preview PNG of how the
dithered result looks on the panel.

The creatures are re-made from the original generated strips (sprites/source/) at 64 px, so they
keep their detail instead of being blown up from the 48 px colour sheets.

Usage: eink_assets.py [preview.png]
"""
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from import_sheet import build                      # noqa: E402

ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "sprites", "source")
OUT = os.path.join(ROOT, "firmware", "byteling_eink", "gsprite_data.cpp")

SIZE = 64          # creature frame size on the e-ink screen (drawn 1:1)
# name, fill, flip, ref, lines, keep  (rims are a colour-night fix; e-ink doesn't need them)
CREATURES = [
    ("egg", 0.55, "", "0,1", 0, None),
    ("mote", 0.55, "", "", 0, None),
    ("nebbit", 0.62, "", "", 0.2, None),
    ("prismite", 0.72, "all", "", 0, None),
    ("glytch", 0.72, "", "", 0, None),
    ("nebulisk", 0.84, "", "", 0, None),
    ("hexmoth", 0.84, "", "", 0, "de6ca9"),
    ("oculord", 0.84, "", "", 0, None),
    ("bitrot", 0.84, "", "", 0, None),
    ("seraphex", 0.92, "", "0,1,2,3,4,5,6", 0, None),
    ("voidmantis", 0.92, "", "0,1,3,4,5,6", 0, None),
    ("abyssmaw", 0.92, "", "", 0, None),
    ("empyrean", 0.98, "", "", 0, None),
    ("eclipsar", 0.98, "all", "", 0, None),
    ("grit", 0.55, "", "", 0, None),
    ("wickit", 0.55, "", "", 0, None),
    ("lumiveil", 0.62, "", "", 0, None),
    ("spinnet", 0.62, "", "", 0, None),
    ("smoglet", 0.62, "", "", 0, None),
    ("kindlet", 0.68, "", "", 0, None),
    ("gravlet", 0.62, "", "", 0, None),
    ("halomir", 0.72, "", "", 0, "dbf78b"),
    ("chrysalix", 0.72, "", "", 0, None),
    ("comette", 0.72, "", "0,1,3,4,5,6", 0, None),
    ("ringlet", 0.72, "", "", 0, None),
    ("borealyx", 0.84, "", "", 0, None),
    ("bolidax", 0.84, "", "", 0, None),
    ("pulsyx", 0.92, "", "0,1,3,4,5,6,7", 0, None),
    ("novarex", 0.92, "", "", 0, None),
    ("binaryx", 0.92, "", "", 0, None),
    ("singulon", 0.97, "", "", 0, None),
    ("noctarch", 0.97, "", "", 0, None),
]
# The tinted Glytch and Bitrot (species.cpp) draw as plain Glytch and Bitrot here: 4 greys have no hue.

# 4x4 Bayer: a grey level is drawn as this fraction of white dots (out of 16)
WHITE16 = [0, 5, 11, 16]
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])


def lum(rgb):
    rgb = rgb.astype(float)
    return 0.299 * rgb[..., 0] + 0.587 * rgb[..., 1] + 0.114 * rgb[..., 2]


def to_levels(l, cuts):
    """Luminance -> 0..3 (0 = black)."""
    return np.digitize(l, cuts).astype(np.uint8)


def creature_levels(img):
    """A creature sheet's colours -> 4 greys. The cut points come from the sheet's own spread of
    tones, so a mostly dark creature still gets all four levels; outlines stay black."""
    a = np.array(img)
    solid = a[..., 3] > 0
    l = lum(a[..., :3])
    v = l[solid]
    lo, hi = np.percentile(v, 8), np.percentile(v, 90)
    span = max(hi - lo, 40)
    cuts = [lo + span * 0.22, lo + span * 0.5, lo + span * 0.8]
    g = to_levels(l, cuts)
    g[~solid] = 0
    return g, solid


def dither(levels, mask, bg=3):
    """Levels -> what the panel shows (1 = white), with a screen-space Bayer pattern."""
    h, w = levels.shape
    th = np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w]
    full = np.where(mask, levels, bg)
    white = th < np.take(WHITE16, full)
    return white


def pack(levels, mask):
    """2 bits per pixel (4 px per byte, high bits first) + 1 bit mask (8 px per byte)."""
    flat = levels.reshape(-1)
    m = mask.reshape(-1)
    g = bytearray((len(flat) + 3) // 4)
    for i, v in enumerate(flat):
        g[i >> 2] |= int(v) << (6 - 2 * (i & 3))
    k = bytearray((len(m) + 7) // 8)
    for i, v in enumerate(m):
        if v:
            k[i >> 3] |= 0x80 >> (i & 7)
    return bytes(g), bytes(k)


def sheet_frames(levels, mask, fw, n):
    """A strip (h x fw*n) -> frames stacked so each frame's pixels are contiguous."""
    h = levels.shape[0]
    L = np.concatenate([levels[:, i * fw:(i + 1) * fw] for i in range(n)], 0)
    M = np.concatenate([mask[:, i * fw:(i + 1) * fw] for i in range(n)], 0)
    return L, M, h


# ---------------------------------------------------------------- icons and items
def ui_sheets():
    from import_ui import cells_from, render_cells, render_items
    grid = os.path.join(SRC, "ui_icons.png")
    cells = cells_from(grid)
    icons = render_cells(cells, list(range(17)), 16)
    items = render_items(cells, 24)
    return icons, items


def flat_levels(img, cuts=(70, 130, 200)):
    a = np.array(img)
    solid = a[..., 3] > 0
    g = to_levels(lum(a[..., :3]), list(cuts))
    g[~solid] = 0
    return g, solid


# ---------------------------------------------------------------- scenes
SCENE_W, SCENE_H, HORIZON = 250, 90, 54


def scene_classes():
    """Every phase's picture has the same layout, so the day picture says what each pixel is:
    0 sky, 1 far spires, 2 near spires, 3 planet, 4 planet ring, 5 ground, 6 horizon line."""
    im = Image.open(os.path.join(SRC, "bg_day.png")).convert("RGB")
    a = np.array(im).astype(int)
    mint = (a[..., 1] > 180) & (a[..., 0] < 140) & (a[..., 2] > 120) & (a[..., 2] < 220)
    hz = int(np.argmax(mint.sum(1)))
    k = im.width / SCENE_W
    top = round(hz - HORIZON * k)
    strip = np.array(im.crop((0, top, im.width, top + round(SCENE_H * k))).resize((SCENE_W, SCENE_H), Image.BOX)).astype(int)
    r, g, b = strip[..., 0], strip[..., 1], strip[..., 2]
    l = lum(strip)
    cls = np.zeros((SCENE_H, SCENE_W), np.uint8)
    sky = np.broadcast_to(np.arange(SCENE_H)[:, None] < HORIZON, cls.shape)
    # sky is the light, smooth part; spires split into far (mid) and near (dark)
    cls[sky & (l < 150)] = 1
    cls[sky & (l < 95)] = 2
    teal = (g > r + 25) & (g > b - 25) & sky
    cls[teal] = 3
    cream = sky & (r > 200) & (g > 190) & (b < 200)
    cls[cream] = 4
    cls[~sky] = 5
    cls[HORIZON:HORIZON + 1] = 6
    return cls


# tone of each class per phase (0 black .. 3 white)
SCENE_TONES = {
    #        sky far near planet ring ground horizon
    "day":   (3, 2, 1, 2, 3, 2, 0),
    "dawn":  (3, 2, 1, 2, 3, 2, 0),
    "dusk":  (2, 1, 0, 1, 3, 1, 3),
    "night": (1, 0, 0, 1, 1, 1, 3),
}


def scene_levels(path, phase, cls):
    """The 250x90 scene strip in 4 greys, painted by class so the bands in the source sky don't
    turn into stripes. Dawn and dusk shade the top of the sky; night has stars."""
    tones = np.array(SCENE_TONES[phase], np.uint8)
    g = tones[cls]
    if phase == "dawn":
        g[:14][cls[:14] == 0] = 2
    if phase == "dusk":
        g[:20][cls[:20] == 0] = 1
    if phase == "night":
        im = Image.open(path).convert("RGB")
        a = np.array(im).astype(int)
        mint = (a[..., 1] > 180) & (a[..., 0] < 140) & (a[..., 2] > 120) & (a[..., 2] < 220)
        hz = int(np.argmax(mint.sum(1)))
        k = im.width / SCENE_W
        top = round(hz - HORIZON * k)
        rng = np.random.default_rng(7)
        for _ in range(40):            # stars: single white pixels in the open sky
            x, y = rng.integers(0, SCENE_W), rng.integers(0, HORIZON - 14)
            if cls[y, x] == 0:
                g[y, x] = 3
    return g


# ---------------------------------------------------------------- output
def c_array(name, data):
    out = [f"const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 24):
        out.append("  " + ", ".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
    out.append("};")
    return "\n".join(out)


def main():
    preview_path = sys.argv[1] if len(sys.argv) > 1 else None
    parts = ['// Generated by tools/eink_assets.py: 4-grey art for the e-ink build. Do not edit.',
             '#include "gsprites.h"', '']
    table = []
    previews = []

    for name, fill, flip, ref, lines, keep in CREATURES:
        img = build(os.path.join(SRC, name + ".png"), name, flip, SIZE, fill, 32, None, ref, lines, keep)
        lv, m = creature_levels(img)
        L, M, h = sheet_frames(lv, m, SIZE, 8)
        g, k = pack(L, M)
        parts.append(c_array(f"G_{name}", g))
        parts.append(c_array(f"K_{name}", k))
        table.append((name, SIZE, SIZE, 8, f"G_{name}", f"K_{name}"))
        previews.append((name, lv, m))

    icons, items = ui_sheets()
    for nm, img, fw, n in (("icons", icons, 16, 17), ("items", items, 24, items.width // 24)):
        # 16 px icons are too small for dither patterns to read: pure black and white
        lv, m = flat_levels(img, (150, 256, 256)) if nm == "icons" else flat_levels(img)
        if nm == "icons":
            lv = np.where(lv > 0, 3, 0).astype(np.uint8)
        L, M, h = sheet_frames(lv, m, fw, n)
        g, k = pack(L, M)
        parts.append(c_array(f"G_{nm}", g))
        parts.append(c_array(f"K_{nm}", k))
        table.append((nm, fw, fw, n, f"G_{nm}", f"K_{nm}"))
        previews.append((nm, lv, m))

    cls = scene_classes()
    for ph in ("dawn", "day", "dusk", "night"):
        lv = scene_levels(os.path.join(SRC, f"bg_{ph}.png"), ph, cls)
        m = np.ones(lv.shape, bool)
        g, _ = pack(lv, m)
        parts.append(c_array(f"G_bg_{ph}", g))
        table.append((f"bg_{ph}", SCENE_W, SCENE_H, 1, f"G_bg_{ph}", "nullptr"))
        previews.append((f"bg_{ph}", lv, m))

    parts.append("const GSheet BUILTIN_GSHEETS[] = {")
    for nm, w, h, n, g, k in table:
        parts.append(f'  {{"{nm}", {w}, {h}, {n}, {g}, {k}}},')
    parts.append("};")
    parts.append(f"const int BUILTIN_GSHEET_COUNT = {len(table)};")
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, "w").write("\n".join(parts) + "\n")
    total = sum(w * h * n // 4 + (w * h * n // 8 if k != "nullptr" else 0) for _, w, h, n, _, k in table)
    print(f"wrote {OUT}: {len(table)} sheets, {total // 1024} KB")

    if preview_path:
        rows = []
        for nm, lv, m in previews:
            white = dither(lv, m)
            im = Image.fromarray((white * 255).astype(np.uint8), "L")
            grey = Image.fromarray(np.where(m, np.take([0, 85, 170, 255], lv), 255).astype(np.uint8), "L")
            pair = Image.new("L", (im.width, im.height * 2 + 2), 128)
            pair.paste(grey, (0, 0))
            pair.paste(im, (0, im.height + 2))
            rows.append(pair)
        W = max(r.width for r in rows)
        H = sum(r.height + 6 for r in rows)
        sheet = Image.new("L", (W, H), 200)
        y = 0
        for r in rows:
            sheet.paste(r, (0, y))
            y += r.height + 6
        sheet.save(preview_path)


if __name__ == "__main__":
    main()
