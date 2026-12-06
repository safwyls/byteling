#!/usr/bin/env python3
"""Draws Byteling's UI sheets (menu/weather icons, items) and its pixel font.

Writes sprites/icons.png (12x12 frames), sprites/items.png (16x16 frames) and
firmware/byteling/font5x7.h. Icons and items are ordinary sprite sheets, so they
can be replaced the same way as creatures (same frame order, same frame count).

    python3 tools/gen_ui.py
"""
import os

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

PAL = {
    ".": None, "k": (27, 24, 42), "w": (244, 244, 244), "g": (184, 184, 200), "G": (110, 110, 128),
    "r": (232, 59, 59), "R": (154, 30, 46), "p": (245, 154, 176), "o": (245, 160, 59), "O": (163, 90, 30),
    "b": (122, 74, 42), "B": (74, 42, 22), "y": (255, 216, 74), "Y": (200, 154, 30), "e": (91, 209, 107),
    "E": (44, 138, 60), "c": (90, 208, 240), "C": (42, 106, 208), "n": (30, 58, 122), "v": (160, 90, 208),
    "V": (90, 42, 138), "t": (240, 208, 160),
}

ICON_ORDER = ["status", "feed", "train", "battle", "link", "clean", "lights", "medic", "settings", "call",
              "sun", "moon", "cloud", "rain", "snow", "storm", "fog"]

ICONS = {
"status": """
............
.kkk...kkk..
krrrk.krrrk.
krwrrkrrrrk.
krrrrrrrrrk.
krrrrrrrrrk.
.krrrrrrrk..
..krrrrrk...
...krrrk....
....krk.....
.....k......
............""",
"feed": """
......kkkk..
.....kooook.
....kowoooOk
....koooooOk
....kooooOOk
...kkoooOOk.
..ktkkOOOk..
.kttkkkkk...
.ktk........
ktttk.......
kttk........
.kk.........""",
"train": """
............
............
.kk......kk.
kgGk....kgGk
kgGkkkkkkgGk
kgGggggggggk
kgGkkkkkkgGk
kgGk....kgGk
.kk......kk.
............
............
............""",
"battle": """
kk........kk
kwk......kwk
.kwk....kwk.
..kwk..kwk..
...kwkkwk...
....kwwk....
....kwwk....
...kokkok...
..kok..kok..
.kbk....kbk.
kbk......kbk
.k........k.""",
"link": """
.......k....
.......kk...
.kkkkkkkck..
.kccccccccck
.kkkkkkkck..
.......kk...
....kk......
...kek......
..kekkkkkkk.
.keeeeeeeek.
..kekkkkkkk.
...kk.......""",
"clean": """
.....k......
....kck.....
....kck.....
...kccck....
..kccccck...
.kcwccccck..
.kcwccccck..
.kccccccck..
.kccccccCk..
..kccccCk...
...kkkkk....
............""",
"lights": """
....kkkk....
...kyyyyk...
..kywyyyyk..
..kwyyyyyk..
..kyyyyyyk..
..kyyyyyyk..
...kyyyyk...
....kYYk....
....kggk....
....kGGk....
....kggk....
.....kk.....""",
"medic": """
...kkkkkk...
..kwwwwwwk..
.kwwwrrwwwk.
kwwwwrrwwwwk
kwwrrrrrrwwk
kwwrrrrrrwwk
kwwwwrrwwwwk
.kwwwrrwwwk.
..kwwwwwwk..
...kkkkkk...
............
............""",
"settings": """
....kkkk....
.kk.kggk.kk.
.kgkkggkkgk.
..kggggggk..
kkggkkkkggkk
kgggk..kgggk
kgggk..kgggk
kkggkkkkggkk
..kggggggk..
.kgkkggkkgk.
.kk.kggk.kk.
....kkkk....""",
"call": """
..kkkkkkk...
.kyyyyyyyk..
kyyyykyyyyk.
kyyykkkyyyk.
kyyykkkyyyk.
kyyyykyyyyk.
kyyyykyyyyk.
kyyyyyyyyyk.
kyyyykyyyyk.
.kyyyyyyyk..
..kkyyykk...
....kyk.....""",
"sun": """
.....y......
.y...y...y..
..y.kkk.y...
...kyyyk....
..kyyyyyk...
yykyyyyykyy.
..kyyyyyk...
...kyyyk....
..y.kkk.y...
.y...y...y..
.....y......
............""",
"moon": """
............
....kkkk....
...kyyyk....
..kyyyk.....
..kyyk......
..kyyk......
..kyyk......
..kyyyk.....
...kyyykkk..
....kkkkk...
............
............""",
"cloud": """
............
............
............
....kkk.....
..kkwwwkk...
.kwwwwwwwk..
kwwwwwwwwwk.
kgwwwwwwwgk.
.kgggggggk..
..kkkkkkk...
............
............""",
"rain": """
............
....kkk.....
..kkgggkk...
.kgggggggk..
kgggggggggk.
.kkkkkkkkk..
..c..c..c...
.c..c..c....
....c..c..c.
...c..c..c..
............
............""",
"snow": """
............
....kkk.....
..kkgggkk...
.kgggggggk..
kgggggggggk.
.kkkkkkkkk..
..w...w.....
.www.www..w.
..w...w..www
.....w....w.
....www.....
.....w......""",
"storm": """
............
....kkk.....
..kkGGGkk...
.kGGGGGGGk..
kGGGGGGGGGk.
.kkkkykkkk..
....yy......
...yyyy.....
.....yy.....
.....y......
....y.......
............""",
"fog": """
............
............
.gggggggg...
............
...ggggggggg
............
.gggggggg...
............
...ggggggggg
............
.gggggggg...
............""",
}

ITEM_ORDER = ["meat", "meat_1", "meat_2", "protein", "protein_1", "protein_2", "poop_a", "poop_b", "pill",
              "heart", "heart_empty", "shot_a", "shot_b", "zzz", "sick", "bandage", "grave", "gift", "energy"]

MEAT = """
................
........kkkkk...
.......kooooOk..
......koooooOOk.
......kowoooOOk.
.....koooooooOk.
.....koooooooOk.
....kkoooooOOk..
...kttkOOOOOk...
..kttk.kkkkk....
.kttk...........
kttk............
ktttk...........
.kktk...........
...k............
................"""

PROTEIN = """
.....kkkkkk.....
.....kGGGGk.....
.....kkkkkk.....
....kccccccK....
...kcwccccccK...
...kwcccccccK...
...kkkkkkkkkk...
...kwwwwwwwwk...
...kwrrrwwwwk...
...kwrwrwwwwk...
...kwrrrwwwwk...
...kwrwwwwwwk...
...kwwwwwwwwk...
...kccccccccK...
...kkkkkkkkkk...
................""".replace("K", "k")

POOP = """
................
................
................
................
................
................
.......kk.......
......kbbk......
.....kbbbbk.....
.....kkbbbk.....
....kbbbbbbk....
...kbbBbbbbbk...
..kbbbbbbbBbbk..
..kbbbbbbbbbbk..
...kkkkkkkkkk...
................"""


def from_ascii(art, size):
    rows = [r for r in art.strip("\n").split("\n")]
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    for y, row in enumerate(rows[:size]):
        for x, ch in enumerate(row[:size]):
            c = PAL[ch]
            if c:
                im.putpixel((x, y), c + (255,))
    return im


def outline(im):
    a = np.array(im)
    alpha = a[..., 3] > 0
    out = a.copy()
    h, w = alpha.shape
    for y in range(h):
        for x in range(w):
            if alpha[y, x]:
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = x + dx, y + dy
                    if not (0 <= nx < w and 0 <= ny < h) or not alpha[ny, nx]:
                        out[y, x, :3] = PAL["k"]
                        break
    return Image.fromarray(out, "RGBA")


def bite(im, circles):
    a = np.array(im)
    h, w = a.shape[:2]
    for cx, cy, r in circles:
        for y in range(h):
            for x in range(w):
                if (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
                    a[y, x] = 0
    return outline(Image.fromarray(a, "RGBA"))


def drawn(fn, size=16):
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    fn(ImageDraw.Draw(im))
    return outline(im)


def items():
    meat = from_ascii(MEAT, 16)
    prot = from_ascii(PROTEIN, 16)
    poop = from_ascii(POOP, 16)
    poop_b = poop.copy()
    d = ImageDraw.Draw(poop_b)
    for x0 in (4, 8, 12):  # stink wiggles
        for i, y in enumerate(range(0, 5)):
            d.point((x0 + (i % 2), y), fill=PAL["e"] + (255,))
    out = {
        "meat": meat,
        "meat_1": bite(meat, [(12, 2, 3)]),
        "meat_2": bite(meat, [(12, 2, 3), (9, 5, 3.5), (13, 7, 2.5)]),
        "protein": prot,
        "protein_1": bite(prot, [(12, 4, 3)]),
        "protein_2": bite(prot, [(12, 4, 3), (8, 7, 3.5)]),
        "poop_a": poop,
        "poop_b": poop_b,
        "pill": drawn(lambda d: (d.rounded_rectangle((2, 5, 13, 10), 3, fill=PAL["w"] + (255,)),
                                 d.rounded_rectangle((2, 5, 7, 10), 3, fill=PAL["r"] + (255,)),
                                 d.rectangle((5, 5, 7, 10), fill=PAL["r"] + (255,)),
                                 d.point((4, 6), fill=PAL["p"] + (255,)))),
        "heart": drawn(lambda d: (d.ellipse((1, 2, 8, 9), fill=PAL["r"] + (255,)),
                                  d.ellipse((7, 2, 14, 9), fill=PAL["r"] + (255,)),
                                  d.polygon([(1, 6), (14, 6), (7.5, 14)], fill=PAL["r"] + (255,)),
                                  d.point((4, 4), fill=PAL["w"] + (255,)))),
        "heart_empty": drawn(lambda d: (d.ellipse((1, 2, 8, 9), fill=PAL["G"] + (255,)),
                                        d.ellipse((7, 2, 14, 9), fill=PAL["G"] + (255,)),
                                        d.polygon([(1, 6), (14, 6), (7.5, 14)], fill=PAL["G"] + (255,)))),
        "shot_a": drawn(lambda d: (d.ellipse((3, 3, 12, 12), fill=PAL["o"] + (255,)),
                                   d.ellipse((5, 5, 10, 10), fill=PAL["y"] + (255,)),
                                   d.point((7, 6), fill=PAL["w"] + (255,)))),
        "shot_b": drawn(lambda d: (d.ellipse((1, 4, 14, 11), fill=PAL["o"] + (255,)),
                                   d.ellipse((3, 5, 11, 10), fill=PAL["y"] + (255,)),
                                   d.point((5, 6), fill=PAL["w"] + (255,)))),
        "zzz": from_ascii("""
................
.......kkkkkk...
.......kwwwwk...
.......kkkwkk...
.........kwk....
........kwkkk...
........kwwwwk..
........kkkkkk..
..kkkkk.........
..kwwwk.........
..kkwkk.........
...kwk..........
..kwkkk.........
..kwwwk.........
..kkkkk.........
................""", 16),
        "sick": drawn(lambda d: (d.ellipse((1, 3, 14, 13), fill=PAL["e"] + (255,)),
                                 d.ellipse((3, 1, 9, 7), fill=PAL["e"] + (255,)),
                                 d.line((4, 6, 6, 8), fill=PAL["k"] + (255,)), d.line((6, 6, 4, 8), fill=PAL["k"] + (255,)),
                                 d.line((9, 6, 11, 8), fill=PAL["k"] + (255,)), d.line((11, 6, 9, 8), fill=PAL["k"] + (255,)),
                                 d.line((5, 11, 10, 10), fill=PAL["E"] + (255,)))),
        "bandage": drawn(lambda d: (d.polygon([(1, 11), (11, 1), (14, 4), (4, 14)], fill=PAL["t"] + (255,)),
                                    d.rectangle((6, 6, 9, 9), fill=PAL["w"] + (255,)),
                                    d.point((7, 7), fill=PAL["g"] + (255,)))),
        "grave": drawn(lambda d: (d.rounded_rectangle((3, 2, 12, 15), 4, fill=PAL["g"] + (255,)),
                                  d.rectangle((7, 4, 8, 11), fill=PAL["G"] + (255,)),
                                  d.rectangle((5, 6, 10, 7), fill=PAL["G"] + (255,)))),
        "gift": drawn(lambda d: (d.rectangle((2, 6, 13, 14), fill=PAL["r"] + (255,)),
                                 d.rectangle((1, 4, 14, 7), fill=PAL["R"] + (255,)),
                                 d.rectangle((7, 4, 8, 14), fill=PAL["y"] + (255,)),
                                 d.ellipse((3, 1, 7, 5), outline=PAL["y"] + (255,)),
                                 d.ellipse((8, 1, 12, 5), outline=PAL["y"] + (255,)))),
        "energy": drawn(lambda d: (d.polygon([(9, 0), (3, 9), (7, 9), (5, 15), (12, 6), (8, 6), (11, 0)],
                                             fill=PAL["y"] + (255,)))),
    }
    return out


# ---------------------------------------------------------------------------
# 5x7 pixel font: digits, capitals and a little punctuation. Lowercase maps to capitals.
FONT = {
"A": ".###.|#...#|#...#|#####|#...#|#...#|#...#", "B": "####.|#...#|#...#|####.|#...#|#...#|####.",
"C": ".###.|#...#|#....|#....|#....|#...#|.###.", "D": "####.|#...#|#...#|#...#|#...#|#...#|####.",
"E": "#####|#....|#....|####.|#....|#....|#####", "F": "#####|#....|#....|####.|#....|#....|#....",
"G": ".###.|#...#|#....|#.###|#...#|#...#|.####", "H": "#...#|#...#|#...#|#####|#...#|#...#|#...#",
"I": ".###.|..#..|..#..|..#..|..#..|..#..|.###.", "J": "..###|...#.|...#.|...#.|...#.|#..#.|.##..",
"K": "#...#|#..#.|#.#..|##...|#.#..|#..#.|#...#", "L": "#....|#....|#....|#....|#....|#....|#####",
"M": "#...#|##.##|#.#.#|#.#.#|#...#|#...#|#...#", "N": "#...#|##..#|#.#.#|#..##|#...#|#...#|#...#",
"O": ".###.|#...#|#...#|#...#|#...#|#...#|.###.", "P": "####.|#...#|#...#|####.|#....|#....|#....",
"Q": ".###.|#...#|#...#|#...#|#.#.#|#..#.|.##.#", "R": "####.|#...#|#...#|####.|#.#..|#..#.|#...#",
"S": ".####|#....|#....|.###.|....#|....#|####.", "T": "#####|..#..|..#..|..#..|..#..|..#..|..#..",
"U": "#...#|#...#|#...#|#...#|#...#|#...#|.###.", "V": "#...#|#...#|#...#|#...#|#...#|.#.#.|..#..",
"W": "#...#|#...#|#...#|#.#.#|#.#.#|#.#.#|.#.#.", "X": "#...#|#...#|.#.#.|..#..|.#.#.|#...#|#...#",
"Y": "#...#|#...#|.#.#.|..#..|..#..|..#..|..#..", "Z": "#####|....#|...#.|..#..|.#...|#....|#####",
"0": ".###.|#...#|#..##|#.#.#|##..#|#...#|.###.", "1": "..#..|.##..|..#..|..#..|..#..|..#..|.###.",
"2": ".###.|#...#|....#|...#.|..#..|.#...|#####", "3": "#####|...#.|..#..|...#.|....#|#...#|.###.",
"4": "...#.|..##.|.#.#.|#..#.|#####|...#.|...#.", "5": "#####|#....|####.|....#|....#|#...#|.###.",
"6": "..##.|.#...|#....|####.|#...#|#...#|.###.", "7": "#####|....#|...#.|..#..|.#...|.#...|.#...",
"8": ".###.|#...#|#...#|.###.|#...#|#...#|.###.", "9": ".###.|#...#|#...#|.####|....#|...#.|.##..",
" ": ".....|.....|.....|.....|.....|.....|.....", ".": ".....|.....|.....|.....|.....|.##..|.##..",
",": ".....|.....|.....|.....|.##..|..#..|.#...", ":": ".....|.##..|.##..|.....|.##..|.##..|.....",
"!": "..#..|..#..|..#..|..#..|..#..|.....|..#..", "?": ".###.|#...#|....#|...#.|..#..|.....|..#..",
"-": ".....|.....|.....|.###.|.....|.....|.....", "+": ".....|..#..|..#..|#####|..#..|..#..|.....",
"/": "....#|....#|...#.|..#..|.#...|#....|#....", "%": "##..#|##..#|...#.|..#..|.#...|#..##|#..##",
"(": "...#.|..#..|.#...|.#...|.#...|..#..|...#.", ")": ".#...|..#..|...#.|...#.|...#.|..#..|.#...",
"'": "..#..|..#..|.#...|.....|.....|.....|.....", "\"": ".#.#.|.#.#.|.....|.....|.....|.....|.....",
"#": ".#.#.|#####|.#.#.|.#.#.|#####|.#.#.|.....", "=": ".....|.....|#####|.....|#####|.....|.....",
"<": "...#.|..#..|.#...|#....|.#...|..#..|...#.", ">": ".#...|..#..|...#.|....#|...#.|..#..|.#...",
"_": ".....|.....|.....|.....|.....|.....|#####", "*": ".....|#.#.#|.###.|#####|.###.|#.#.#|.....",
"@": ".###.|#...#|#.###|#.#.#|#.###|#....|.###.", "&": ".##..|#..#.|#.#..|.#...|#.#.#|#..#.|.##.#",
"[": ".###.|.#...|.#...|.#...|.#...|.#...|.###.", "]": ".###.|...#.|...#.|...#.|...#.|...#.|.###.",
"^": "..#..|.#.#.|#...#|.....|.....|.....|.....", "~": ".....|.....|.#...|#.#.#|...#.|.....|.....",
}


def write_font(path):
    lines = ["// 5x7 pixel font for ASCII 32..126 (generated by tools/gen_ui.py). Lowercase draws as capitals.",
             "#pragma once", "#include <stdint.h>", "// one byte per row, bit 4 = leftmost column",
             "static const uint8_t FONT5X7[95][7] = {"]
    for code in range(32, 127):
        ch = chr(code)
        g = FONT.get(ch.upper()) or FONT.get(ch) or FONT["?"]
        rows = g.split("|")
        bytes_ = []
        for r in rows:
            v = 0
            for i, c in enumerate(r):
                if c == "#":
                    v |= 1 << (4 - i)
            bytes_.append(f"0x{v:02X}")
        lines.append("  {" + ", ".join(bytes_) + "},  // " + repr(ch))
    lines.append("};")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def strip(frames, size):
    out = Image.new("RGBA", (size * len(frames), size), (0, 0, 0, 0))
    for i, im in enumerate(frames):
        out.paste(im, (i * size, 0))
    return out


def main():
    os.makedirs(os.path.join(ROOT, "sprites"), exist_ok=True)
    icons = [outline(from_ascii(ICONS[n], 12)) if n in ("fog",) else from_ascii(ICONS[n], 12) for n in ICON_ORDER]
    strip(icons, 12).save(os.path.join(ROOT, "sprites", "icons.png"))
    it = items()
    strip([it[n] for n in ITEM_ORDER], 16).save(os.path.join(ROOT, "sprites", "items.png"))
    write_font(os.path.join(ROOT, "firmware", "byteling", "font5x7.h"))
    print("icons:", len(icons), "items:", len(ITEM_ORDER))


if __name__ == "__main__":
    main()
