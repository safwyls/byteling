#!/usr/bin/env python3
"""Turn an AI/illustrated 8-pose strip into a clean Byteling creature sheet.

    import_sheet.py <strip.png> <name> [--flip all|0,3,4] [--size 48] [--fill 0.9] [--colors 32]
                    [--rim 6a5acd] [--out dir]

1. Finds the eight poses (connected pieces clustered left to right, so detached bits like
   crowns, sparks and food stay with their pose, even when poses aren't evenly spaced).
2. Mirrors whole sheets or single frames so everything faces left, as the game expects.
3. Puts every pose on one shared baseline and one shared scale (no per-frame zoom pumping),
   scaled so the creature's tallest/widest pose fills `fill` of the frame.
4. Resamples with premultiplied alpha (no dark/pink fringes), makes edges hard (the board
   has no partial transparency), and reduces the sheet to a small shared palette so the
   result reads as real pixel art instead of smudged downscaling.

Writes <name>.png (frames side by side, size x size each), ready for the web page or the
phone app, and <name>.spr for the board's /sprites folder.
"""
import argparse
import os
import struct

import numpy as np
from PIL import Image
from scipy import ndimage

KEY = 0xF81F


def poses(rgba, n=8, alpha_cut=128, min_px=6):
    a = rgba[:, :, 3] >= alpha_cut
    lab, k = ndimage.label(a, structure=np.ones((3, 3)))
    objs = ndimage.find_objects(lab)
    comps = []
    for i, sl in enumerate(objs, 1):
        area = int((lab[sl] == i).sum())
        if area < min_px:
            continue
        ys, xs = np.nonzero(lab[sl] == i)
        comps.append(dict(id=i, area=area, cx=xs.mean() + sl[1].start, sl=sl))
    # 1-D k-means on x, weighted by area, seeded at even slots
    W = rgba.shape[1]
    centers = np.array([(j + 0.5) * W / n for j in range(n)], float)
    for _ in range(30):
        groups = [[] for _ in range(n)]
        for c in comps:
            groups[int(np.argmin(abs(centers - c["cx"])))].append(c)
        new = centers.copy()
        for j, g in enumerate(groups):
            if g:
                w = np.array([c["area"] for c in g], float)
                new[j] = (np.array([c["cx"] for c in g]) * w).sum() / w.sum()
        if np.allclose(new, centers):
            break
        centers = new
    # k-means goes by centroid, so a detached effect between two poses (an attack swoosh, a
    # floating halo) can land in the wrong one. Give each small piece to the pose whose main
    # body it is closest to, edge to edge.
    dist = {}
    def gap(c, j):                       # pixel distance from piece c to pose j's main body
        if j not in dist:
            dist[j] = ndimage.distance_transform_edt(lab != bodies[j]["id"])
        return dist[j][c["sl"]][lab[c["sl"]] == c["id"]].min()
    bodies = [max(g, key=lambda c: c["area"]) if g else None for g in groups]
    regroup = [[] for _ in range(n)]
    loose = []
    for j, g in enumerate(groups):
        for c in g:
            if bodies[j] is None or c is bodies[j] or c["area"] >= 0.2 * bodies[j]["area"]:
                regroup[j].append(c)
            else:
                loose.append(c)
    # Pieces of one effect (three speed lines, a ring of sparkles) sit close together and
    # belong to the same pose, so they move as a cluster: pieces within `near` px of each
    # other join up, and a cluster goes to the pose with the smallest mean gap to its members.
    near = 0.02 * a.shape[0]
    def bbox_gap(c, d):
        (y0, x0), (y1, x1) = [(s.start, s.stop) for s in c["sl"]], [(s.start, s.stop) for s in d["sl"]]
        dy = max(0, max(y0[0], y1[0]) - min(y0[1], y1[1]))
        dx = max(0, max(x0[0], x1[0]) - min(x0[1], x1[1]))
        return (dx * dx + dy * dy) ** 0.5
    root = list(range(len(loose)))
    def find(i):
        while root[i] != i:
            i = root[i]
        return i
    for i in range(len(loose)):
        for j in range(i + 1, len(loose)):
            if bbox_gap(loose[i], loose[j]) <= near:
                root[find(i)] = find(j)
    clusters = {}
    for i, c in enumerate(loose):
        clusters.setdefault(find(i), []).append(c)
    live = [i for i in range(n) if bodies[i] is not None]
    for cl in clusters.values():
        k = min(live, key=lambda i: sum(gap(c, i) for c in cl) / len(cl))
        regroup[k].extend(cl)
    groups = regroup
    frames = []
    for g in groups:
        m = np.zeros(a.shape, bool)
        for c in g:
            m[c["sl"]] |= lab[c["sl"]] == c["id"]
        frames.append(m)
    return frames


def premul_resize(img, size):
    return img.convert("RGBa").resize(size, Image.BOX).convert("RGBA")


def _mediancut(px, k):
    img = Image.fromarray(px.reshape(1, -1, 3).astype(np.uint8), "RGB")
    pal = img.quantize(colors=k, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    return np.array(pal.getpalette()[: 3 * k], int).reshape(-1, 3)


def quantize(px, colors, accents=6, far=48):
    """Median cut weights colours by pixel count, so a small bright accent (an eye, a gem) gets
    merged into the body colour. Reserve a few slots for pixels the main palette can't match."""
    px = px.astype(int)
    pal = _mediancut(px, colors - accents)
    d = ((px[:, None, :] - pal[None]) ** 2).sum(2)
    off = np.sqrt(d.min(1)) > far
    if off.sum() >= 2:
        pal = np.vstack([pal, _mediancut(px[off], min(accents, int(off.sum())))])
        d = ((px[:, None, :] - pal[None]) ** 2).sum(2)
    return pal[d.argmin(1)].astype(np.uint8)


def build(path, name, flip="", size=48, fill=0.9, colors=32, rim=None, ref="", lines=0.0, keep=None):
    src = np.array(Image.open(path).convert("RGBA"))
    masks = poses(src)
    # union vertical extent = the shared baseline/top; each pose centred on its own x extent
    rows = np.nonzero(np.any([m.any(1) for m in masks], 0))[0]
    top, bot = rows[0], rows[-1] + 1
    crops = []
    for m in masks:
        cols = np.nonzero(m.any(0))[0]
        x0, x1 = cols[0], cols[-1] + 1
        rgba = src[top:bot, x0:x1].copy()
        rgba[~m[top:bot, x0:x1]] = 0          # drop stray haze and neighbours' bits
        crops.append(Image.fromarray(rgba, "RGBA"))
    flips = set(range(8)) if flip == "all" else {int(i) for i in flip.split(",") if i != ""}
    crops = [c.transpose(Image.FLIP_LEFT_RIGHT) if i in flips else c for i, c in enumerate(crops)]
    # --ref: size from these frames only; the rest may clip at the frame edge (beams, raised wings)
    refs = [int(i) for i in ref.split(",") if i != ""] or list(range(len(crops)))
    H = max(int(masks[i][top:bot].any(1).nonzero()[0].size and bot - top - masks[i][top:bot].any(1).nonzero()[0][0]) for i in refs)
    maxw = max(crops[i].width for i in refs)
    s = min(size * fill / H, (size - 2) / maxw)
    frames = []
    linemap = np.zeros((size, size * 8), float)
    keepmap = np.zeros((size, size * 8), float)
    if keep:
        kc = np.array([int(keep[i:i + 2], 16) for i in (0, 2, 4)])
    for i, c in enumerate(crops):
        w, h = max(1, round(c.width * s)), max(1, round(c.height * s))
        small = premul_resize(c, (w, h))
        f = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        cx, cy = (size - w) // 2, size - 1 - h            # 1 px above the frame bottom
        box = (max(0, -cx), max(0, -cy), min(w, size - cx), h)
        small = small.crop(box)
        f.alpha_composite(small, (max(0, cx), max(0, cy)))
        frames.append(f)
        if keep:
            # a tiny bright detail (pupils on a dark face) is under a pixel wide at game size and
            # averages into its surroundings; keep the pixels it covers enough of, in its colour
            ca = np.array(c)
            near = (np.abs(ca[:, :, :3].astype(int) - kc).sum(2) < 60) & (ca[:, :, 3] >= 128)
            # only where the detail sits in something dark (a face), not similar tones elsewhere
            dark = ca[:, :, :3].astype(int).sum(2) < 180
            sur = ndimage.uniform_filter(dark.astype(float), size=max(5, int(4 / s)))
            hit = (near & (sur > 0.6)).astype(np.uint8) * 255
            cov = np.array(Image.fromarray(hit).resize((w, h), Image.BOX), float) / 255
            cov = cov[box[1]:box[3], box[0]:box[2]]
            y0, x0 = max(0, cy), i * size + max(0, cx)
            keepmap[y0:y0 + cov.shape[0], x0:x0 + cov.shape[1]] = cov
        if lines:
            # thin dark strokes inside the body (closed eyes, >< faces) average away in the
            # downscale; keep any output pixel a stroke covers enough of
            ca = np.array(c)
            inner = ndimage.binary_erosion(ca[:, :, 3] >= 128, iterations=max(2, int(1.5 / s)))
            lum = ca[:, :, :3].astype(int).sum(2) / 3
            stroke = (inner & (lum < 70)).astype(np.uint8) * 255
            cov = np.array(Image.fromarray(stroke).resize((w, h), Image.BOX), float) / 255
            cov = cov[box[1]:box[3], box[0]:box[2]]
            y0, x0 = max(0, cy), i * size + max(0, cx)
            linemap[y0:y0 + cov.shape[0], x0:x0 + cov.shape[1]] = cov
    sheet = Image.new("RGBA", (size * 8, size), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        sheet.alpha_composite(f, (i * size, 0))
    arr = np.array(sheet)
    solid = arr[:, :, 3] >= 110
    # shared palette over the opaque pixels of all frames
    q = quantize(arr[:, :, :3][solid], colors)
    out = np.zeros_like(arr)
    out[:, :, :3][solid] = q
    out[:, :, 3][solid] = 255
    # isolated single pixels left by the resample (not sparkles: those are 2+ px) go
    nb = ndimage.convolve(solid.astype(int), np.ones((3, 3), int), mode="constant") - solid
    out[(nb == 0) & solid] = 0
    if lines:
        ink = (linemap >= lines) & (out[:, :, 3] > 0)
        lumo = out[:, :, :3].astype(int).sum(2)
        dark = out[:, :, :3][out[:, :, 3] > 0][lumo[out[:, :, 3] > 0].argmin()]
        out[ink, :3] = dark
    if keep:
        out[(keepmap >= 0.2) & (out[:, :, 3] > 0), :3] = kc
    if rim:
        # a 1 px rim outside the silhouette, so dark creatures still read against a night sky
        solid = out[:, :, 3] > 0
        ring = ndimage.binary_dilation(solid, structure=np.array([[0, 1, 0], [1, 1, 1], [0, 1, 0]])) & ~solid
        for f in range(8):                       # never bleed into the next frame
            ring[:, f * size] &= solid[:, f * size + 1]
            ring[:, f * size + size - 1] &= solid[:, f * size + size - 2]
        r, g, b = int(rim[0:2], 16), int(rim[2:4], 16), int(rim[4:6], 16)
        out[ring] = (r, g, b, 255)
    return Image.fromarray(out, "RGBA")


def to_spr(img, n=8):
    w, h = img.size
    fw = w // n
    a = np.array(img)
    data = bytearray(b"BSPR" + bytes([1, fw, h, n]))
    for f in range(n):
        for y in range(h):
            for x in range(fw):
                r, g, b, al = a[y, f * fw + x]
                v = KEY if al < 128 else ((int(r) >> 3) << 11) | ((int(g) >> 2) << 5) | (int(b) >> 3)
                if al >= 128 and v == KEY:
                    v = 0xF81E
                data += struct.pack("<H", v)
    return bytes(data)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("strip")
    ap.add_argument("name")
    ap.add_argument("--flip", default="")
    ap.add_argument("--size", type=int, default=48)
    ap.add_argument("--fill", type=float, default=0.9)
    ap.add_argument("--colors", type=int, default=32)
    ap.add_argument("--rim", default=None, help="hex colour for a 1 px outer rim, e.g. 6a5acd")
    ap.add_argument("--ref", default="", help="frames that set the scale, e.g. 0,1; others may clip")
    ap.add_argument("--lines", type=float, default=0.0, help="keep thin dark strokes covering >= this fraction of a pixel, e.g. 0.15")
    ap.add_argument("--keep", default=None, help="hex colour of a tiny detail to keep, e.g. de6ca9")
    ap.add_argument("--out", default=".")
    a = ap.parse_args()
    img = build(a.strip, a.name, a.flip, a.size, a.fill, a.colors, a.rim, a.ref, a.lines, a.keep)
    os.makedirs(a.out, exist_ok=True)
    img.save(os.path.join(a.out, a.name + ".png"))
    open(os.path.join(a.out, a.name + ".spr"), "wb").write(to_spr(img))
    print(a.name, img.size)
