#!/usr/bin/env python3
"""Cuts the watch app's images from the built-in HD sheets (export_sprites.cpp's sheets.bin).

    python3 make_assets.py sheets.bin ../app/assets/gt.r

Pixel art is scaled with nearest-neighbour here rather than on the watch, so it stays crisp:
  pets/<species>_<frame>.png   creature frames, 60 px art at 3x (180 px), facing left
  pets/<species>_r<frame>.png  idle and attack frames facing right (battle opponents)
  items32/<frame>.png          the 32 px items sheet: hearts in the status row
  items/<frame>.png            items48 frames at 1x (48 px): menus and hearts
  items2/<frame>.png           items48 frames at 2x (96 px): poop, zzz and the like in the scene
  icons/<frame>.png            icons48 frames (48 px): the action ring
  bg/<name>.png                bg_dawn/day/dusk/night, 160x58 at 3x (480x174)
  icon.png                     the app icon (248 px)
"""
import os
import sys
from PIL import Image

PET_SCALE = 3


def read_sheets(path):
    sheets, species = {}, {}
    with open(path, "rb") as f:
        while True:
            name = f.readline().decode().strip()
            if not name:
                break
            if name.startswith("species "):
                for _ in range(int(name.split()[1])):
                    num, sheet = f.readline().decode().split()
                    species[int(num)] = sheet
                break
            w, h, n = map(int, f.readline().split())
            data = f.read(w * h * n * 4)
            frames = [Image.frombytes("RGBA", (w, h), data[i * w * h * 4:(i + 1) * w * h * 4]) for i in range(n)]
            sheets[name] = frames
    return sheets, species


def save(im, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path, optimize=True)


def scaled(im, s):
    return im.resize((im.width * s, im.height * s), Image.NEAREST)


def main():
    src, out = sys.argv[1], sys.argv[2]
    sheets, species = read_sheets(src)
    for sp, sheet in species.items():
        for i, fr in enumerate(sheets[sheet]):
            save(scaled(fr, PET_SCALE), f"{out}/pets/{sp}_{i}.png")
            if i in (0, 1, 7):   # F_IDLE_A, F_IDLE_B, F_ATTACK
                save(scaled(fr, PET_SCALE).transpose(Image.FLIP_LEFT_RIGHT), f"{out}/pets/{sp}_r{i}.png")
    for i, fr in enumerate(sheets["items48"]):
        save(fr, f"{out}/items/{i}.png")
        save(scaled(fr, 2), f"{out}/items2/{i}.png")
    for i, fr in enumerate(sheets["items"]):
        save(fr, f"{out}/items32/{i}.png")
    for i, fr in enumerate(sheets["icons48"]):
        save(fr, f"{out}/icons/{i}.png")
    for name in ("bg_dawn", "bg_day", "bg_dusk", "bg_night"):
        save(scaled(sheets[name][0].convert("RGB"), 3), f"{out}/bg/{name[3:]}.png")
    # App icon: the egg's idle frame on the night sky, in a circle.
    icon = Image.new("RGBA", (248, 248), (0, 0, 0, 0))
    disc = Image.new("L", (248, 248), 0)
    from PIL import ImageDraw
    ImageDraw.Draw(disc).ellipse((0, 0, 247, 247), fill=255)
    sky = Image.new("RGBA", (248, 248), (16, 10, 34, 255))
    icon.paste(sky, (0, 0), disc)
    egg = scaled(sheets["egg"][0], 3)
    icon.alpha_composite(egg, (34, 34))
    save(icon, f"{out}/icon.png")
    print(f"{len(species)} species, {sum(len(v) for v in sheets.values())} frames -> {out}")


if __name__ == "__main__":
    main()
