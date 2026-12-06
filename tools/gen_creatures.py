#!/usr/bin/env python3
"""Draws Byteling's built-in creatures as pixel-art sprite sheets.

Every creature here is an original design, built from simple parts (ellipses and
polygons) with auto shading and outlines. Output: one PNG per species in
sprites/, 8 frames of 32x32 in a row, facing left:

    0 idle A   1 idle B   2 happy   3 refuse   4 eat A   5 eat B   6 sleep   7 attack

These PNGs are the same format you'd draw your own in; edit them or replace them,
then run convert_sprites.py (or upload through the pet's web page).

    python3 tools/gen_creatures.py [outdir]
"""
import math
import os
import sys

import numpy as np
from PIL import Image

S = 32  # frame size
FRAMES = ["idle_a", "idle_b", "happy", "no", "eat_a", "eat_b", "sleep", "attack"]

OUTLINE = (27, 24, 42)
EYE_W = (250, 250, 250)
PUPIL = (24, 20, 36)
MOUTH = (120, 24, 40)
TONGUE = (232, 90, 110)


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def mix(a, b, t):
    return tuple(int(round(a[i] * (1 - t) + b[i] * t)) for i in range(3))


def shade(c, k=0.62):
    return mix(c, (20, 14, 40), 1 - k)


def light(c, k=0.45):
    return mix(c, (255, 255, 240), k)


class Canvas:
    """Layered canvas: each pixel remembers which part (and z) painted it."""

    def __init__(self):
        self.col = np.zeros((S, S, 3), np.uint8)
        self.alpha = np.zeros((S, S), bool)
        self.part = np.full((S, S), -1, int)
        self.z = np.full((S, S), -99, int)
        self.nparts = 0
        self.flat = np.zeros((S, S), bool)  # pixels that skip auto-outline (face details)

    def new_part(self):
        self.nparts += 1
        return self.nparts

    def put(self, x, y, c, pid, z, flat=False):
        if 0 <= x < S and 0 <= y < S:
            self.col[y, x] = c
            self.alpha[y, x] = True
            self.part[y, x] = pid
            self.z[y, x] = z
            self.flat[y, x] = flat

    # -- shapes --------------------------------------------------------------
    def ellipse(self, cx, cy, rx, ry, base, z=0, shaded=True, hl=True, pid=None):
        pid = pid or self.new_part()
        sh, li = shade(base), light(base)
        for y in range(S):
            for x in range(S):
                dx, dy = (x + 0.5 - cx) / rx, (y + 0.5 - cy) / ry
                if dx * dx + dy * dy <= 1.0:
                    c = base
                    if shaded and (0.55 * dx + 0.85 * dy) > 0.42:
                        c = sh
                    if hl and ((dx + 0.42) ** 2 + (dy + 0.48) ** 2) < 0.07:
                        c = li
                    self.put(x, y, c, pid, z)
        return pid

    def poly(self, pts, base, z=0, shaded=True, pid=None):
        pid = pid or self.new_part()
        sh = shade(base)
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        cy = sum(ys) / len(ys)
        for y in range(max(0, int(min(ys))), min(S, int(max(ys)) + 1)):
            for x in range(max(0, int(min(xs))), min(S, int(max(xs)) + 1)):
                if inside(pts, x + 0.5, y + 0.5):
                    c = sh if (shaded and y + 0.5 > cy + (max(ys) - cy) * 0.35) else base
                    self.put(x, y, c, pid, z)
        return pid

    def rect(self, x0, y0, x1, y1, c, z=0, flat=True):
        pid = self.new_part()
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.put(x, y, c, pid, z, flat)

    # -- finishing -----------------------------------------------------------
    def outline(self):
        a = self.alpha
        out = self.col.copy()
        for y in range(S):
            for x in range(S):
                if not a[y, x] or self.flat[y, x]:
                    continue
                edge = False
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = x + dx, y + dy
                    if not (0 <= nx < S and 0 <= ny < S) or not a[ny, nx]:
                        edge = True
                        break
                    # seam: this pixel's part sits behind a neighbouring part
                    if self.part[ny, nx] != self.part[y, x] and self.z[ny, nx] > self.z[y, x] and not self.flat[ny, nx]:
                        edge = True
                        break
                if edge:
                    out[y, x] = OUTLINE
        self.col = out

    def image(self, flip=False):
        im = np.zeros((S, S, 4), np.uint8)
        im[..., :3] = self.col
        im[..., 3] = self.alpha * 255
        img = Image.fromarray(im, "RGBA")
        return img.transpose(Image.FLIP_LEFT_RIGHT) if flip else img


def tail(cv, pts, r0, r1, base, z=-2):
    """A tapering tube along a polyline, drawn as overlapping discs."""
    pid = cv.new_part()
    segs = list(zip(pts, pts[1:]))
    n = 12 * len(segs)
    for i in range(n + 1):
        t = i / n
        k = min(int(t * len(segs)), len(segs) - 1)
        u = t * len(segs) - k
        (x0, y0), (x1, y1) = segs[k]
        r = r0 + (r1 - r0) * t
        cv.ellipse(x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, r, r, base, z=z, hl=False, pid=pid)
    return pid


def inside(pts, x, y):
    n, c = len(pts), False
    j = n - 1
    for i in range(n):
        xi, yi = pts[i]
        xj, yj = pts[j]
        if ((yi > y) != (yj > y)) and x < (xj - xi) * (y - yi) / (yj - yi + 1e-9) + xi:
            c = not c
        j = i
    return c


# ---------------------------------------------------------------------------
# Faces. All creatures face left, so the eyes sit toward -x on the head.
def eyes(cv, ex, ey, gap, size, style, z=20, fierce=False):
    """ex,ey = left eye centre; second eye at ex+gap."""
    for i, x0 in enumerate((ex, ex + gap)):
        far = i == 1  # the far eye is a touch smaller (3/4 view)
        r = size - (1 if far and size > 2 else 0)
        if style in ("open", "fierce"):
            if r >= 2:
                for y in range(-r - 1, r + 2):          # dark rim so the eye reads on any body
                    for x in range(-r, r + 1):
                        if (x / (r + 0.2)) ** 2 + (y / (r + 1.2)) ** 2 <= 1:
                            cv.put(x0 + x, ey + y, OUTLINE, 0, z, True)
                for y in range(-r, r + 1):
                    for x in range(-r + 1, r):
                        if (x / (r - 0.6)) ** 2 + (y / (r + 0.1)) ** 2 <= 1:
                            cv.put(x0 + x, ey + y, EYE_W, 0, z + 1, True)
                for y in range(-r + 1, r + 1):          # pupil toward the front (left)
                    cv.put(x0 - 1, ey + y, PUPIL, 0, z + 2, True)
                    cv.put(x0, ey + y, PUPIL, 0, z + 2, True)
                cv.put(x0, ey - r + 1, EYE_W, 0, z + 3, True)  # glint
            else:
                cv.put(x0, ey, PUPIL, 0, z, True)
                cv.put(x0, ey - 1, PUPIL, 0, z, True)
            if style == "fierce" or fierce:  # brow slanting down toward the snout
                for x in range(-r - 1, r + 2):
                    yb = ey - r - 1 + (0 if (x < 0) == (i == 0) else 0) + (1 if x < 0 else 0)
                    cv.put(x0 + x, yb, OUTLINE, 0, z + 2, True)
        elif style == "closed":
            for x in range(-r, r + 1):
                cv.put(x0 + x, ey + (1 if abs(x) == r else 0), OUTLINE, 0, z, True)
        elif style == "happy":  # ^ ^
            for x in range(-r, r + 1):
                cv.put(x0 + x, ey - (r - abs(x)) // 1 + r // 2, OUTLINE, 0, z, True)
        elif style == "no":  # > <
            for k in range(-r, r + 1):
                cv.put(x0 + (abs(k) if i == 0 else -abs(k)), ey + k, OUTLINE, 0, z, True)


def mouth(cv, mx, my, w, style, z=21, fangs=False):
    if style == "line":
        for x in range(w):
            cv.put(mx + x, my, OUTLINE, 0, z, True)
    elif style in ("open", "big"):
        h = 2 if style == "open" else 3
        for y in range(h):
            for x in range(w):
                c = MOUTH if y < h - 1 else TONGUE
                cv.put(mx + x, my + y, c, 0, z, True)
        for x in range(-1, w + 1):
            cv.put(mx + x, my - 1, OUTLINE, 0, z, True)
            cv.put(mx + x, my + h, OUTLINE, 0, z, True)
        cv.put(mx - 1, my, OUTLINE, 0, z, True)
        cv.put(mx + w, my, OUTLINE, 0, z, True)
        if fangs:
            cv.put(mx, my, (250, 250, 250), 0, z + 1, True)
            cv.put(mx + w - 1, my, (250, 250, 250), 0, z + 1, True)
    elif style == "smile":
        for x in range(w):
            cv.put(mx + x, my + (0 if 0 < x < w - 1 else -1), OUTLINE, 0, z, True)
    elif style == "chew":
        for x in range(w):
            cv.put(mx + x, my + (x % 2), OUTLINE, 0, z, True)


def pose_for(frame):
    """Shared pose table: how each frame moves the parts."""
    p = dict(bob=0, sq=0, arm=0, eye="open", mouth="line", lean=0, tail=0)
    if frame == "idle_b":
        p.update(bob=1, sq=1, arm=1, tail=1)
    elif frame == "happy":
        p.update(bob=-2, arm=-2, eye="happy", mouth="open", tail=-1)
    elif frame == "no":
        p.update(lean=1, eye="no", mouth="line", arm=1)
    elif frame == "eat_a":
        p.update(mouth="big", lean=-1)
    elif frame == "eat_b":
        p.update(mouth="chew", bob=1, sq=1)
    elif frame == "sleep":
        p.update(bob=2, sq=2, eye="closed", mouth="line", arm=2, tail=1)
    elif frame == "attack":
        p.update(lean=-2, eye="fierce", mouth="big", arm=-1, tail=-1)
    return p


# ---------------------------------------------------------------------------
# Species: otherworldly beings. Each function draws one frame given a pose.
# Most of them float: frames bob, and the firmware draws their shadow on the ground.

def eye1(cv, x0, ey, r, style, z=20, iris=None, line=None):
    """One eye looking left. r=1 is a dot; iris colours the pupil ring."""
    if style in ("open", "fierce"):
        if r <= 1:
            cv.put(x0, ey, iris or PUPIL, 0, z, True)
            cv.put(x0, ey - 1, iris or PUPIL, 0, z, True)
            return
        for y in range(-r - 1, r + 2):
            for x in range(-r - 1, r + 2):
                if (x / (r + 0.7)) ** 2 + (y / (r + 0.9)) ** 2 <= 1:
                    cv.put(x0 + x, ey + y, OUTLINE, 0, z, True)
        for y in range(-r, r + 1):
            for x in range(-r, r + 1):
                if (x / (r - 0.1)) ** 2 + (y / (r + 0.1)) ** 2 <= 1:
                    cv.put(x0 + x, ey + y, EYE_W, 0, z + 1, True)
        pr = max(1, r - 1)
        for y in range(-pr, pr + 1):
            for x in range(-pr, pr):
                if (x + 0.5) ** 2 + y * y <= pr * pr + 0.3:
                    cv.put(x0 - 1 + x, ey + y, iris or PUPIL, 0, z + 2, True)
        cv.put(x0 - 1, ey, PUPIL, 0, z + 3, True)
        cv.put(x0 - 1, ey - pr, EYE_W, 0, z + 4, True)   # glint
        if style == "fierce":
            for x in range(-r - 1, r + 2):
                cv.put(x0 + x, ey - r - 1 + (1 if x < 0 else 0), OUTLINE, 0, z + 5, True)
    elif style == "closed":
        for x in range(-r, r + 1):
            cv.put(x0 + x, ey + (1 if abs(x) == r else 0), line or OUTLINE, 0, z, True)
    elif style == "happy":
        for x in range(-r, r + 1):
            cv.put(x0 + x, ey - (r - abs(x)) + r // 2, line or OUTLINE, 0, z, True)
    elif style == "no":
        for k in range(-r, r + 1):
            cv.put(x0 + abs(k) - r // 2, ey + k, line or OUTLINE, 0, z, True)


def glow(cv, x, y, c, z=30):
    cv.put(int(x), int(y), c, 0, z, True)


def ring(cv, cx, cy, rx, ry, w, c, z=-5, front=None):
    """An elliptical band (halo / orbit). front: only the lower half (drawn over the body)."""
    pid = cv.new_part()
    for y in range(S):
        for x in range(S):
            dx, dy = (x + 0.5 - cx), (y + 0.5 - cy)
            d = (dx / rx) ** 2 + (dy / ry) ** 2
            din = (dx / max(rx - w, 0.5)) ** 2 + (dy / max(ry - w, 0.5)) ** 2
            if d <= 1 and din > 1:
                if front is None or (dy > 0) == front:
                    cv.put(x, y, c, pid, z, True)   # glows: no outline


def tentacle(cv, x, y, length, r0, c, phase, sway=2.0, z=-2, down=True):
    pts = []
    for i in range(5):
        t = i / 4
        pts.append((x + sway * math.sin(phase + t * 3.2) * t, y + (length * t if down else -length * t)))
    tail(cv, pts, r0, 0.6, c, z=z)


def stars(cv, pts, c=(255, 255, 255)):
    for x, y in pts:
        glow(cv, x, y, c, z=15)


def egg(cv, p, f):  # an obsidian shard-egg with glowing runes
    shell, rune = rgb("#2e2848"), rgb("#5af0ff")
    tilt = {"idle_b": 1, "no": -1, "attack": 1}.get(f, 0)
    pid = cv.new_part()
    for y in range(S):
        for x in range(S):
            yy = y + 0.5 - 18
            xx = x + 0.5 - 16 - tilt * (yy / 12.0)
            ry = 12.5 if yy < 0 else 11
            rx = 9.5 * (1 - 0.15 * (yy / 12.0))
            if (xx / rx) ** 2 + (yy / ry) ** 2 <= 1:
                c = shell
                if 0.55 * xx / rx + 0.85 * yy / ry > 0.45:
                    c = shade(shell, 0.7)
                if ((xx + 4) / 3) ** 2 + ((yy + 6) / 2.5) ** 2 < 1:
                    c = light(shell, 0.25)
                cv.put(x, y, c, pid, 0)
    hot = f == "happy"
    rc = (255, 255, 255) if hot else rune
    for (x, y) in ((14, 12), (15, 13), (16, 12), (17, 13), (13, 18), (14, 19), (15, 18), (18, 17), (19, 18),
                   (18, 22), (17, 23), (15, 24), (20, 13), (12, 15)):
        glow(cv, x + tilt * ((y - 18) / 12.0), y, rc)
    if hot:  # hatching: light leaks through a crack
        for x, y in ((10, 15), (11, 16), (12, 15), (13, 16), (14, 15), (15, 16), (16, 15), (17, 16),
                     (18, 15), (19, 16), (20, 15), (21, 16)):
            glow(cv, x, y, rgb("#ffffa0"))


def mote(cv, p, f):  # Baby I: a floating orb with one curious eye
    core, aura = rgb("#bff6ff"), rgb("#4ac8f0")
    b = p["bob"] - 3
    k = FRAMES.index(f)
    for i in range(3):  # orbiting sparks
        a = k * 0.9 + i * 2.1
        glow(cv, 16 + 13 * math.cos(a), 20 + b + 5 * math.sin(a), rgb("#fff07a"))
    ring(cv, 16, 20 + b, 12, 11, 1.0, rgb("#2a8ab0"), z=-6)
    cv.ellipse(16, 20 + b, 9.5, 9 - p["sq"] * 0.4, aura)
    cv.ellipse(15.5, 19.5 + b, 6.5, 6, core, z=1, shaded=False)
    eye1(cv, 14, 19 + b, 3, p["eye"], iris=rgb("#2a6ad0"))
    if p["mouth"] in ("big", "open"):
        cv.rect(13, 24 + b, 15, 25 + b, MOUTH, z=25)


def nebbit(cv, p, f):  # Baby II: a little jellyfish wraith
    bell, glowc = rgb("#b06ae0"), rgb("#ff9ae8")
    b = p["bob"] - 2
    k = FRAMES.index(f)
    for i, tx in enumerate((11, 15, 19, 22)):
        tentacle(cv, tx, 21 + b, 9 - (i % 2) * 2, 1.4, shade(bell, 0.8), k * 0.8 + i * 1.3, sway=2.2)
    cv.ellipse(16, 17 + b, 9.5, 7.5 - p["sq"] * 0.4, bell)
    cv.rect(7, 19 + b, 25, 21 + b, bell, z=0, flat=False)  # flat skirt of the bell
    for x, y in ((12, 13), (19, 12), (22, 16), (9, 17)):
        glow(cv, x, y + b, glowc)
    eye1(cv, 12, 16 + b, 2, p["eye"])
    eye1(cv, 18, 16 + b, 2, p["eye"])
    if p["mouth"] in ("big", "open", "chew"):
        cv.rect(14, 19 + b, 15, 20 + b, MOUTH, z=25)


def prismite(cv, p, f):  # Child: a crystal imp with three eyes and orbiting shards
    cr, deep, hi = rgb("#4ae0d0"), rgb("#1e7a90"), rgb("#e8fffa")
    b, L, a = p["bob"] - 1, p["lean"], p["arm"]
    cv.poly([(8, 30), (11, 24 + b), (13, 30)], deep, z=-1)          # crystal legs
    cv.poly([(18, 30), (21, 24 + b), (23, 30)], deep, z=-1)
    cv.poly([(16 + L, 3 + b), (24 + L, 13 + b), (22, 27 + b), (10, 27 + b), (8 + L, 13 + b)], cr)
    cv.poly([(16 + L, 3 + b), (12 + L, 13 + b), (16 + L, 12 + b)], hi, z=1, shaded=False)   # facet
    cv.poly([(4 + L, 14 + b - a), (7 + L, 10 + b - a), (9 + L, 15 + b - a), (6 + L, 19 + b - a)], cr, z=2)  # arm shard
    cv.poly([(25, 9 + b + a), (28, 4 + b + a), (29, 10 + b + a)], cr, z=-2)                     # floating shard
    cv.poly([(26, 20 + b - a), (29, 17 + b - a), (30, 22 + b - a)], deep, z=-2)
    eye1(cv, 13 + L, 11 + b, 1 if p["eye"] in ("open", "fierce") else 1, p["eye"], iris=rgb("#ff3a8a"))
    eye1(cv, 12 + L, 15 + b, 2, p["eye"], iris=rgb("#ff3a8a"))
    eye1(cv, 18 + L, 15 + b, 2, p["eye"], iris=rgb("#ff3a8a"))
    if p["mouth"] in ("big", "open"):
        cv.rect(12 + L, 20 + b, 16 + L, 21 + b, MOUTH, z=25)
    elif p["mouth"] == "chew":
        mouth(cv, 12 + L, 20 + b, 4, "chew")


def glytch(cv, p, f):  # Child: a creature made of corrupted data
    body, cyan, mag = rgb("#3a3458"), rgb("#3af0ff"), rgb("#ff3ac8")
    b, sq = p["bob"], p["sq"]
    k = FRAMES.index(f)
    cv.ellipse(16, 21 + b + sq * 0.5, 11, 9 - sq * 0.5, body)
    cv.rect(9, 12 + b, 13, 14 + b, body, flat=False)
    for x, y in ((11, 17), (21, 23), (8, 24), (19, 16), (24, 20)):   # dead pixels
        glow(cv, x, y + b, cyan if (x + k) % 2 else mag)
    eye1(cv, 11, 19 + b, 3, p["eye"], iris=mag, line=mag)
    eye1(cv, 19, 20 + b, 1, p["eye"], iris=cyan, line=cyan)
    mouth(cv, 10, 25 + b, 6, {"line": "chew"}.get(p["mouth"], p["mouth"]))
    cv.outline()
    # scanline tearing: shift a few rows sideways, with colour fringes
    rows = {0: [(14, 2), (22, -2)], 1: [(18, 2), (25, -1)], 2: [(12, 3)], 3: [(16, -2), (20, 2)],
            4: [(21, 2)], 5: [(17, -2)], 6: [(23, 1)], 7: [(13, -3), (19, 2), (24, -2)]}[k]
    for y, dx in rows:
        y += b
        if 0 <= y < S:
            cv.col[y] = np.roll(cv.col[y], dx, axis=0)
            cv.alpha[y] = np.roll(cv.alpha[y], dx)
            xs = np.where(cv.alpha[y])[0]
            if len(xs):
                cv.col[y, xs[0]] = cyan
                cv.col[y, xs[-1]] = mag
    cv.flat[:] = True  # already outlined


def nebulisk(cv, p, f):  # Adult: a serpent made of night sky
    body, fin, glowc = rgb("#283a8a"), rgb("#7a4ae0"), rgb("#9af0ff")
    b, L, t = p["bob"], p["lean"], p["tail"]
    tail(cv, [(9 + L, 13 + b), (12, 21 + b), (20, 25 + b), (27, 20 + b + t), (25, 12 + b + t), (20, 13 + b)],
         3.6, 1.0, body, z=-1)
    cv.poly([(19, 21 + b), (23, 15 + b), (25, 22 + b)], fin, z=-2)
    stars(cv, [(13, 22 + b), (18, 24 + b), (24, 22 + b), (26, 17 + b), (22, 14 + b), (11, 18 + b)])
    hx = 9 + L
    cv.poly([(hx + 2, 6 + b), (hx + 8, 0 + b), (hx + 6, 7 + b)], fin, z=1)   # crest
    cv.poly([(hx + 5, 7 + b), (hx + 12, 3 + b), (hx + 9, 9 + b)], fin, z=1)
    cv.ellipse(hx + 3, 10 + b, 6.5, 5, body, z=2)
    cv.ellipse(hx - 2, 12 + b, 3.5, 2.5, body, z=3)
    eye1(cv, hx + 3, 9 + b, 2, p["eye"], iris=glowc)
    glow(cv, hx + 7, 8 + b, glowc)
    mouth(cv, hx - 5, 12 + b, 4, p["mouth"], fangs=True)


def hexmoth(cv, p, f):  # Adult: a moth with staring eyes on its wings
    wing, spot, body = rgb("#7a2a8a"), rgb("#ffcf3a"), rgb("#d8c0a0")
    b, a = p["bob"] - 1, p["arm"]
    for side, (x0, x1) in enumerate(((16, 30), (16, 2))):
        sgn = 1 if side == 0 else -1
        z = -3 if side == 0 else -4
        cv.poly([(16, 12 + b), (x1, 3 + b - a), (x1 - sgn * 1, 15 + b), (16, 18 + b)], wing if side == 0 else shade(wing, 0.8), z=z)
        cv.poly([(16, 18 + b), (x1 - sgn * 3, 26 + b + a), (16, 23 + b)], shade(wing, 0.9), z=z)
        ex = 16 + sgn * 8
        eye1(cv, ex, 10 + b - a // 2, 2, "open" if p["eye"] != "closed" else "closed", z=10, iris=spot)
    cv.ellipse(16, 17 + b, 3.5, 8, body, z=1)
    for y in (13, 16, 19, 22):
        cv.rect(13, y + b, 19, y + b, shade(body, 0.8), z=2, flat=True)
    cv.ellipse(15, 8 + b, 4, 3.5, body, z=3)
    for sx in (-1, 1):  # feathery antennae
        for i in range(5):
            glow(cv, 15 + sx * (1 + i), 4 + b - i // 2 - 1, rgb("#f0e0c0"))
    eye1(cv, 13, 8 + b, 1, p["eye"], iris=rgb("#ff3a3a"))
    eye1(cv, 16, 8 + b, 1, p["eye"], iris=rgb("#ff3a3a"))
    if p["mouth"] in ("big", "open", "chew"):
        cv.rect(13, 10 + b, 15, 11 + b, MOUTH, z=25)


def oculord(cv, p, f):  # Adult: a floating eye-lord trailing tendrils
    flesh, iris, ring_c = rgb("#e8d8e0"), rgb("#ff4a3a"), rgb("#ffcf3a")
    b = p["bob"] - 2
    k = FRAMES.index(f)
    for i, tx in enumerate((9, 13, 18, 22)):
        tentacle(cv, tx, 22 + b, 8, 1.6, rgb("#8a4a7a"), k * 0.7 + i * 1.7, sway=2.5)
    ring(cv, 16, 9 + b, 9, 2.5, 1.2, ring_c, z=-5)
    cv.ellipse(16, 17 + b, 10, 9.5 - p["sq"] * 0.3, flesh)
    st = p["eye"]
    if st in ("open", "fierce"):
        for y in range(-6, 7):
            for x in range(-6, 7):
                if x * x + y * y <= 36:
                    c = iris if x * x + y * y > 9 else PUPIL
                    cv.put(14 + x, 17 + b + y, c, 0, 20, True)
        cv.put(12, 14 + b, EYE_W, 0, 21, True)
        cv.put(13, 14 + b, EYE_W, 0, 21, True)
        if st == "fierce":
            cv.rect(7, 10 + b, 22, 11 + b, shade(flesh, 0.6), z=22)
        for vx, vy in ((24, 14), (25, 18), (23, 22)):  # veins
            glow(cv, vx, vy + b, rgb("#d04a5a"))
    else:
        eye1(cv, 15, 17 + b, 5, st, z=20)
    if p["mouth"] in ("big", "open", "chew"):  # a maw opens below the eye
        cv.rect(11, 24 + b, 18, 25 + b, MOUTH, z=25)


def mirebloat(cv, p, f):  # Adult: a bloated fungal thing covered in glowing caps
    skin, cap, sp = rgb("#5a7a3a"), rgb("#c83a5a"), rgb("#caff5a")
    b, sq = p["bob"], p["sq"]
    cv.ellipse(16, 21 + b + sq * 0.5, 13, 9.5 - sq * 0.4, skin)
    top = 12 + b + 1.5 * sq
    for cx, cy, r in ((22, top, 4), (15, top - 1, 3), (27, top + 5, 2.5), (9, top + 2, 2.2)):
        cv.rect(int(cx), int(cy), int(cx), int(cy + 3), rgb("#f0e0c0"), z=-1, flat=False)
        cv.ellipse(cx, cy, r, r * 0.65, cap, z=-1)
        glow(cv, cx - 1, cy - 1, rgb("#ffd0e0"))
    for x, y in ((6, 9), (12, 5), (26, 4), (30, 11)):
        glow(cv, x, y + b - (FRAMES.index(f) % 3), sp)
    eye1(cv, 8, 18 + b, 2, p["eye"], iris=sp)
    eye1(cv, 13, 17 + b, 1, p["eye"], iris=sp)
    eye1(cv, 17, 18 + b, 1, p["eye"], iris=sp)
    mouth(cv, 5, 23 + b, 10, {"line": "smile"}.get(p["mouth"], p["mouth"]), fangs=True)


def seraphex(cv, p, f):  # Perfect: a geometric angel of rings and wings
    gold, white, wing = rgb("#ffcf4a"), rgb("#fff8e8"), rgb("#e8e0ff")
    b, a = p["bob"] - 2, p["arm"]
    ring(cv, 16, 16 + b, 14, 14, 1.2, gold, z=-6)
    for side in (1, -1):
        for i in range(3):
            y0 = 8 + i * 5 + b
            cv.poly([(16, y0 + 3), (16 + side * (15 - i * 2), y0 - 4 - a + i), (16 + side * (12 - i * 2), y0 + 2)],
                    wing if side == 1 else shade(wing, 0.85), z=-4 - i)
    cv.poly([(16, 4 + b), (22, 16 + b), (16, 28 + b), (10, 16 + b)], white, z=1)
    cv.poly([(16, 4 + b), (13, 16 + b), (16, 16 + b)], gold, z=2, shaded=False)
    ring(cv, 16, 16 + b, 8, 3, 1.0, gold, z=3, front=True)
    st = p["eye"]
    if st in ("open", "fierce"):  # one vertical eye
        for y in range(-4, 5):
            for x in range(-2, 3):
                if (x / 2.3) ** 2 + (y / 4.3) ** 2 <= 1:
                    cv.put(16 + x, 15 + b + y, EYE_W, 0, 20, True)
        for y in range(-2, 3):
            cv.put(15, 15 + b + y, rgb("#3a8aff"), 0, 21, True)
            cv.put(16, 15 + b + y, PUPIL, 0, 21, True)
    else:
        eye1(cv, 16, 15 + b, 2, st, z=20)
    if p["mouth"] in ("big", "open", "chew"):
        cv.rect(14, 21 + b, 17, 22 + b, MOUTH, z=25)


def voidmantis(cv, p, f):  # Perfect: a mantis whose scythes cut holes in the air
    body, edge, eyec = rgb("#1e3a3a"), rgb("#c85aff"), rgb("#7aff5a")
    b, L, a = p["bob"], p["lean"], p["arm"]
    cv.poly([(18, 12 + b), (31, 6 + b), (29, 18 + b)], rgb("#3a2a5a"), z=-4)          # wings
    for lx in (14, 19, 24):
        cv.poly([(lx, 22 + b), (lx - 3, 31), (lx - 1, 31), (lx + 1, 22 + b)], body, z=-1)
    cv.ellipse(20, 19 + b, 8, 4.5, body)                                              # abdomen
    cv.ellipse(13 + L, 13 + b, 3, 5.5, body, z=1)                                     # thorax
    hx = 9 + L
    cv.poly([(hx - 5, 6 + b), (hx + 5, 3 + b), (hx + 2, 10 + b)], body, z=3)          # triangle head
    for sx in (0, 1):                                                                 # scythes
        x0, y0 = 11 + L - sx * 2, 14 + b
        cv.poly([(x0, y0), (x0 - 6, y0 - 7 + a * 2), (x0 - 8, y0 - 3 + a * 2), (x0 - 3, y0 + 2)], body, z=4 - sx)
        for i in range(5):
            glow(cv, x0 - 6 - i * 0.4, y0 - 7 + a * 2 + i, edge, z=40)
    st = p["eye"]
    for ex in (hx - 3, hx + 2):
        if st in ("open", "fierce"):
            cv.rect(ex, 5 + b, ex + 1, 6 + b, eyec, z=30)
        else:
            cv.rect(ex, 6 + b, ex + 1, 6 + b, OUTLINE, z=30)
    if p["mouth"] in ("big", "open", "chew"):
        cv.rect(hx - 1, 8 + b, hx + 1, 9 + b, MOUTH, z=31)


def abyssmaw(cv, p, f):  # Perfect: a hungry dark with too many eyes
    dark, gum, eyec = rgb("#2a1a3a"), rgb("#8a1a3a"), rgb("#ffe04a")
    b, sq = p["bob"], p["sq"]
    k = FRAMES.index(f)
    for i, (tx, ty) in enumerate(((5, 22), (27, 20), (10, 27), (23, 27))):
        tentacle(cv, tx, ty + b, 7, 2.0, shade(dark, 0.9), k * 0.6 + i, sway=3)
    cv.ellipse(16, 17 + b + sq * 0.5, 13, 11.5 - sq * 0.5, dark)
    m = p["mouth"]
    h = 5 if m in ("big", "open") else (3 if m == "chew" else 2)
    cv.rect(6, 19 + b, 25, 19 + b + h, gum, z=20)
    for x in range(6, 26, 3):  # teeth
        cv.put(x, 19 + b, EYE_W, 0, 21, True)
        cv.put(x + 1, 19 + b + h, EYE_W, 0, 21, True)
    st = p["eye"]
    for i, (ex, ey, r) in enumerate(((11, 12, 2), (18, 10, 1), (22, 14, 1), (8, 16, 1), (15, 15, 1))):
        eye1(cv, ex, ey + b, r, st, z=22, iris=eyec, line=eyec)


def empyrean(cv, p, f):  # Ultimate: a crowned star-dragon with a third eye
    body, gold, mem, starc = rgb("#f4f0ff"), rgb("#ffc83a"), rgb("#3a1a7a"), rgb("#ffffff")
    b, L, t, a = p["bob"] - 1, p["lean"], p["tail"], p["arm"]
    ring(cv, 21, 10 + b, 9, 9, 1.0, gold, z=-7)
    cv.poly([(17, 12 + b), (24, 0 + b - a), (31, 1 + b), (31, 13 + b), (23, 17 + b)], mem, z=-5)   # cosmic wing
    stars(cv, [(26, 4 + b), (29, 9 + b), (24, 11 + b), (28, 6 + b)])
    tail(cv, [(21, 25 + b), (27, 25 + b + t), (30, 19 + b + t)], 3.0, 1.0, body, z=-2)
    cv.ellipse(12, 29.5, 4, 2.2, shade(body, 0.8), z=-1)
    cv.ellipse(21, 29.5, 4, 2.2, shade(body, 0.8), z=-1)
    cv.ellipse(17, 21 + b + p["sq"] * 0.5, 8.5, 8.5 - p["sq"] * 0.4, body)
    cv.ellipse(15, 22 + b, 3.5, 5, mem, z=1, shaded=False, hl=False)                        # cosmic chest
    stars(cv, [(14, 20 + b), (16, 24 + b)])
    hx = 9 + L
    for i, (x0, y0) in enumerate(((hx + 3, 6), (hx + 6, 4), (hx + 9, 5))):                   # crown
        cv.poly([(x0 - 1, y0 + 2 + b), (x0, y0 - 3 + b), (x0 + 1, y0 + 2 + b)], gold, z=1)
    cv.ellipse(hx + 4, 10 + b, 6.5, 5, body, z=2)
    cv.ellipse(hx - 1, 12 + b, 4.5, 3, body, z=3)
    cv.ellipse(8 + L, 21 + b + a, 2.6, 2.6, body, z=4)
    eye1(cv, hx + 3, 10 + b, 2, p["eye"], iris=gold)
    glow(cv, hx + 4, 7 + b, rgb("#ff3a8a"))                                                  # third eye
    mouth(cv, hx - 4, 13 + b, 4, p["mouth"], fangs=True)


def eclipsar(cv, p, f):  # Ultimate: a black sun ringed with fire, full of eyes
    core, corona, inner = rgb("#0e0a1a"), rgb("#ff7a2a"), rgb("#ff3a8a")
    b, sq = p["bob"] - 1, p["sq"]
    k = FRAMES.index(f)
    for i in range(12):  # corona flares
        ang = i * math.pi / 6 + k * 0.13
        r = 13 + (1.5 if i % 2 else 0)
        x, y = 16 + r * math.cos(ang), 16 + b + r * math.sin(ang)
        pid = cv.poly([(16 + 9 * math.cos(ang - 0.25), 16 + b + 9 * math.sin(ang - 0.25)), (x, y),
                       (16 + 9 * math.cos(ang + 0.25), 16 + b + 9 * math.sin(ang + 0.25))],
                      corona if i % 2 else inner, z=-3, shaded=False)
        cv.flat[cv.part == pid] = True   # flames glow: no outline
    cv.ellipse(16, 16 + b, 10.5, 10.5 - sq * 0.3, core, hl=False)
    st = p["eye"]
    for ex, ey, r in ((11, 12, 2), (17, 10, 1), (21, 14, 1), (13, 17, 1), (19, 18, 2)):
        eye1(cv, ex, ey + b, r, st, z=22, iris=corona, line=corona)
    m = p["mouth"]
    if m in ("big", "open", "chew"):
        h = 3 if m != "chew" else 1
        cv.rect(9, 22 + b, 20, 22 + b + h, inner, z=24)
        for x in range(9, 21, 2):
            cv.put(x, 22 + b, EYE_W, 0, 25, True)
    else:
        for x in range(10, 20):
            cv.put(x, 23 + b + (x % 2), inner, 0, 24, True)


SPECIES = [
    ("egg", egg), ("mote", mote), ("nebbit", nebbit), ("prismite", prismite), ("glytch", glytch),
    ("nebulisk", nebulisk), ("hexmoth", hexmoth), ("oculord", oculord), ("mirebloat", mirebloat),
    ("seraphex", seraphex), ("voidmantis", voidmantis), ("abyssmaw", abyssmaw),
    ("empyrean", empyrean), ("eclipsar", eclipsar),
]


def sheet(fn):
    out = Image.new("RGBA", (S * len(FRAMES), S), (0, 0, 0, 0))
    for i, f in enumerate(FRAMES):
        cv = Canvas()
        fn(cv, pose_for(f), f)
        cv.outline()
        out.paste(cv.image(), (i * S, 0))
    return out


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "sprites")
    os.makedirs(outdir, exist_ok=True)
    for name, fn in SPECIES:
        sheet(fn).save(os.path.join(outdir, name + ".png"))
    print(f"wrote {len(SPECIES)} sheets to {outdir}")


if __name__ == "__main__":
    main()
