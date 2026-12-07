"""Slices a 6x6 GPT icon grid (17 menu/weather icons, then 19 items, in the firmware's frame order)
into icons.png and items.png, and appends the items drawn on their own (EXTRA_ITEMS).
Usage: import_ui.py grid.png 24 32 outdir"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_sheet import quantize, premul_resize  # noqa: E402

SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "sprites", "source")

# Items after the grid's 19, in frame order (sprites.h). Each file is a strip of frames on a
# transparent background, split at the gaps between them; a strip's frames share one crop box so
# they line up as an animation.
EXTRA_ITEMS = [
    "item_energy_jar.png",   # T_JAR, T_JAR1, T_JAR2: the energy treat, full (lidded), half, empty
]

# groups share one crop box so animation frames line up
GROUPS = {17: [17, 18, 19], 20: [20, 21, 22], 23: [23, 24], 28: [28, 29]}
MEMBER = {i: g for g, m in GROUPS.items() for i in m}


def bbox(a):
    ys, xs = np.nonzero(a[..., 3] >= 128)
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1


def cells_from(path):
    src = np.array(Image.open(path).convert('RGBA'))
    H, W = src.shape[:2]
    cw, ch = W / 6, H / 6
    cells = [src[round(r * ch):round((r + 1) * ch), round(c * cw):round((c + 1) * cw)]
             for r in range(6) for c in range(6)]
    # shots fly left from the player's pet and alternate A/B every 90 ms: make A the same comet
    # with a short trail (so the pair flickers like a burning tail) and point both left
    fb = cells[29].copy()
    bx0, _, bx1, _ = bbox(fb)
    short = fb.copy()
    short[:, :bx0 + int((bx1 - bx0) * 0.45)] = 0
    cells[28] = short[:, ::-1].copy()
    cells[29] = fb[:, ::-1].copy()
    return cells


def render_cells(cells, idx, size, colors=40):
    out = []
    for i in idx:
        m = GROUPS.get(MEMBER.get(i, -1), [i])
        bs = [bbox(cells[j]) for j in m]
        x0, y0 = min(b[0] for b in bs), min(b[1] for b in bs)
        x1, y1 = max(b[2] for b in bs), max(b[3] for b in bs)
        crop = Image.fromarray(cells[i][y0:y1, x0:x1].copy())
        s = (size - 1) / max(crop.width, crop.height)
        w, h = max(1, round(crop.width * s)), max(1, round(crop.height * s))
        f = Image.new('RGBA', (size, size))
        f.alpha_composite(premul_resize(crop, (w, h)), ((size - w) // 2, (size - h) // 2))
        out.append(f)
    sheet = Image.new('RGBA', (size * len(out), size))
    for k, f in enumerate(out):
        sheet.alpha_composite(f, (k * size, 0))
    a = np.array(sheet)
    solid = a[..., 3] >= 110
    o = np.zeros_like(a)
    o[..., :3][solid] = quantize(a[..., :3][solid], colors)
    o[..., 3][solid] = 255
    return Image.fromarray(o)


def strip_frames(path):
    a = np.array(Image.open(path).convert('RGBA'))
    used = (a[..., 3] >= 128).any(0)
    frames, x = [], 0
    while x < a.shape[1]:
        if not used[x]:
            x += 1
            continue
        e = x
        while e < a.shape[1] and used[e:e + 8].any():   # a gap of 8+ empty columns ends a frame
            e += 1
        frames.append(a[:, x:e])
        x = e
    return frames


def render_extras(size, colors=24):
    """The EXTRA_ITEMS frames as a sheet, quantized on their own so the grid's items stay exact."""
    out = []
    for name in EXTRA_ITEMS:
        frames = strip_frames(os.path.join(SRC, name))
        bs = [bbox(f) for f in frames]
        y0, y1 = min(b[1] for b in bs), max(b[3] for b in bs)
        w = max(b[2] - b[0] for b in bs)
        s = (size - 1) / max(w, y1 - y0)
        tw, th = max(1, round(w * s)), max(1, round((y1 - y0) * s))
        for f, b in zip(frames, bs):
            crop = Image.fromarray(f[y0:y1, b[0]:b[0] + w].copy())
            fr = Image.new('RGBA', (size, size))
            fr.alpha_composite(premul_resize(crop, (tw, th)), ((size - tw) // 2, (size - th) // 2))
            out.append(fr)
    sheet = Image.new('RGBA', (size * len(out), size))
    for k, f in enumerate(out):
        sheet.alpha_composite(f, (k * size, 0))
    a = np.array(sheet)
    solid = a[..., 3] >= 110
    o = np.zeros_like(a)
    o[..., :3][solid] = quantize(a[..., :3][solid], colors)
    o[..., 3][solid] = 255
    return Image.fromarray(o)


def render_items(cells, size):
    """All the items: the grid's 19, then EXTRA_ITEMS."""
    grid = render_cells(cells, list(range(17, 36)), size)
    extra = render_extras(size)
    sheet = Image.new('RGBA', (grid.width + extra.width, size))
    sheet.paste(grid, (0, 0))
    sheet.paste(extra, (grid.width, 0))
    return sheet


if __name__ == '__main__':
    cells = cells_from(sys.argv[1])
    isz, tsz = int(sys.argv[2]), int(sys.argv[3])
    out = sys.argv[4] if len(sys.argv) > 4 else '.'
    render_cells(cells, list(range(17)), isz).save(os.path.join(out, 'icons.png'))
    render_items(cells, tsz).save(os.path.join(out, 'items.png'))
