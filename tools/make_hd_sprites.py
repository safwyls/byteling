#!/usr/bin/env python3
"""Makes the AMOLED-1.8 build's larger built-in sprites from the source art, into sprites/hd/:

    <creature>.png  60 px frames (drawn at 2x = 120 px), settings in sprites/source/SETTINGS_HD.txt
    icons36.png     the icon bar at its on-screen size
    icons48.png     icons for the menu tiles
    items48.png     items for the menu tiles

Then run tools/convert_sprites.py, which writes firmware/byteling/sprite_data_hd.cpp from them.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "sprites", "source")
OUT = os.path.join(ROOT, "sprites", "hd")


def run(*args):
    subprocess.run([sys.executable, *args], check=True, stdout=subprocess.DEVNULL)


def main():
    os.makedirs(OUT, exist_ok=True)
    for line in open(os.path.join(SRC, "SETTINGS_HD.txt")):
        line = line.split("#")[0].split()
        if not line:
            continue
        name, opts = line[0], line[1:]
        run(os.path.join(HERE, "import_sheet.py"), os.path.join(SRC, name + ".png"), name, "--size", "60",
            "--out", OUT, *opts)
        os.remove(os.path.join(OUT, name + ".spr"))
        print(name)
    grid = os.path.join(SRC, "ui_icons.png")
    with tempfile.TemporaryDirectory() as t:
        run(os.path.join(HERE, "import_ui.py"), grid, "36", "48", t)
        shutil.copy(os.path.join(t, "icons.png"), os.path.join(OUT, "icons36.png"))
        shutil.copy(os.path.join(t, "items.png"), os.path.join(OUT, "items48.png"))
    with tempfile.TemporaryDirectory() as t:
        run(os.path.join(HERE, "import_ui.py"), grid, "48", "48", t)
        shutil.copy(os.path.join(t, "icons.png"), os.path.join(OUT, "icons48.png"))
    print("icons36 icons48 items48 ->", OUT)


if __name__ == "__main__":
    main()
