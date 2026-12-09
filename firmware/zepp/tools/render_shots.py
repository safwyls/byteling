#!/usr/bin/env python3
"""Draws app_test.mjs's recorded screens as PNGs (a rough stand-in for the watch's own drawing:
the same images and boxes, a desktop font), plus one contact sheet of them all.

    python3 render_shots.py /tmp/zepp_shots ../app/assets/gt.r
"""
import glob
import json
import os
import sys
from PIL import Image, ImageDraw, ImageFont

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def rgb(c, a=255):
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255, a)


def font(size):
    try:
        return ImageFont.truetype(FONT, int(size * 0.8))
    except OSError:
        return ImageFont.load_default()


def text_box(draw, x, y, w, h, s, size, color):
    f = font(size)
    lines = str(s).split("\n")
    lh = int(size * 1.15)
    top = y + (h - lh * len(lines)) // 2
    for i, line in enumerate(lines):
        tw = draw.textlength(line, font=f)
        draw.text((x + (w - tw) / 2, top + i * lh), line, font=f, fill=rgb(color))


def render(ws, assets):
    im = Image.new("RGBA", (480, 480), (0, 0, 0, 255))
    for w in ws:
        t = w["type"]
        if t == "FILL_RECT":
            layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
            ImageDraw.Draw(layer).rounded_rectangle(
                (w["x"], w["y"], w["x"] + max(w["w"], 1) - 1, w["y"] + max(w["h"], 1) - 1),
                radius=w.get("radius", 0), fill=rgb(w["color"], w.get("alpha", 255)))
            if w["h"] > 0 and w["w"] > 0:
                im.alpha_composite(layer)
        elif t == "IMG":
            p = os.path.join(assets, w["src"])
            if not os.path.exists(p):
                raise SystemExit(f"missing image {w['src']}")
            src = Image.open(p).convert("RGBA")
            x, y = int(w["x"]), int(w["y"])
            # alpha_composite needs the image inside the canvas
            box = Image.new("RGBA", im.size, (0, 0, 0, 0))
            box.paste(src, (x, y))
            im.alpha_composite(box)
        elif t == "TEXT":
            text_box(ImageDraw.Draw(im), w["x"], w["y"], w["w"], w["h"], w.get("text", ""), w.get("text_size", 24),
                     w.get("color", 0xffffff))
        elif t == "BUTTON":
            d = ImageDraw.Draw(im)
            d.rounded_rectangle((w["x"], w["y"], w["x"] + w["w"] - 1, w["y"] + w["h"] - 1), radius=w.get("radius", 0),
                                fill=rgb(w.get("normal_color", 0x333333)))
            text_box(d, w["x"], w["y"], w["w"], w["h"], w.get("text", ""), w.get("text_size", 24), w.get("color", 0xffffff))
    mask = Image.new("L", im.size, 0)
    ImageDraw.Draw(mask).ellipse((0, 0, 479, 479), fill=255)
    outv = Image.new("RGBA", im.size, (40, 40, 40, 255))
    outv.paste(im, (0, 0), mask)
    return outv


def main():
    d, assets = sys.argv[1], sys.argv[2]
    shots = sorted(glob.glob(os.path.join(d, "*.json")))
    ims = []
    for s in shots:
        im = render(json.load(open(s)), assets)
        im.save(s[:-5] + ".png")
        ims.append((os.path.basename(s)[:-5], im))
    cols = 6
    rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGBA", (cols * 250, rows * 270), (40, 40, 40, 255))
    d2 = ImageDraw.Draw(sheet)
    for i, (name, im) in enumerate(ims):
        x, y = (i % cols) * 250, (i // cols) * 270
        sheet.paste(im.resize((240, 240), Image.LANCZOS), (x + 5, y + 5))
        d2.text((x + 8, y + 248), name, font=font(16), fill=(220, 220, 220, 255))
    sheet.save(os.path.join(d, "contact.png"))
    print(f"{len(ims)} screens -> {d}")


if __name__ == "__main__":
    main()
