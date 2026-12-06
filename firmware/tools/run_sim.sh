#!/bin/sh
# Build the desktop harness, run the rule tests and render the UI script to PNGs.
set -e
cd "$(dirname "$0")/.."
out=${1:-/tmp/simout}
g++ -O1 $SIM_FLAGS -g -std=c++17 -Wall -Wno-comment -Wno-format-truncation -fsanitize=address,undefined -fno-sanitize-recover=all \
  -Ibyteling tools/sim.cpp byteling/pet.cpp byteling/species.cpp byteling/battle.cpp byteling/gfx.cpp \
  byteling/sprites.cpp byteling/scene.cpp byteling/ui.cpp byteling/settings.cpp byteling/api.cpp byteling/battery.cpp byteling/history.cpp byteling/sprite_data.cpp byteling/sprite_data_hd.cpp -o /tmp/byteling_sim
rm -rf "$out" && mkdir -p "$out"
ASAN_OPTIONS=detect_leaks=0 /tmp/byteling_sim "$out" $2
python3 -c "
import glob,sys
from PIL import Image
for f in glob.glob('$out/*.ppm'):
    Image.open(f).save(f[:-4]+'.png')
"
rm -f "$out"/*.ppm
