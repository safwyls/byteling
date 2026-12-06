#!/bin/sh
# Build and run the e-ink desktop harness; frames go to PNGs.
set -e
cd "$(dirname "$0")/.."
out=${1:-/tmp/einksim}
stage=/tmp/eink_stage
sh tools/eink_stage.sh $stage
g++ -O1 -g -std=c++17 -Wall -Wno-format-truncation -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I$stage tools/eink_sim.cpp $stage/pet.cpp $stage/history.cpp $stage/species.cpp $stage/battle.cpp $stage/settings.cpp \
  $stage/api.cpp $stage/canvas.cpp $stage/gsprites.cpp $stage/eui.cpp $stage/gsprite_data.cpp -o /tmp/byteling_eink_sim
rm -rf "$out" && mkdir -p "$out"
ASAN_OPTIONS=detect_leaks=0 /tmp/byteling_eink_sim "$out"
python3 -c "
import glob
from PIL import Image
for f in glob.glob('$out/*.pgm'):
    Image.open(f).save(f[:-4]+'.png')
"
rm -f "$out"/*.pgm
