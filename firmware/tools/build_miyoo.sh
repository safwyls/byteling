#!/bin/sh
# Builds Byteling for the Miyoo Mini / Mini+ (Onion OS) and packs it for the SD card:
#   App/Byteling/{byteling, launch.sh, config.json, icon.png}
# usage: sh tools/build_miyoo.sh [out.zip]     (needs arm-linux-gnueabihf-g++; Python with Pillow for the icon)
set -e
cd "$(dirname "$0")/.."
OUT=$(realpath -m "${1:-../release/byteling-miyoo.zip}")
CXX=${CXX:-arm-linux-gnueabihf-g++}
STRIP=${STRIP:-arm-linux-gnueabihf-strip}
C=byteling
CORE="$C/pet.cpp $C/history.cpp $C/species.cpp $C/battle.cpp $C/gfx.cpp $C/sprites.cpp $C/scene.cpp $C/ui.cpp
      $C/settings.cpp $C/api.cpp $C/sprite_data.cpp"
B=$(mktemp -d)
A=$B/App/Byteling
mkdir -p $A
# Static: no dependence on the libraries of whichever OS is on the card. Cortex-A7, hard float.
$CXX -std=c++17 -O2 -static -march=armv7-a -mtune=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
  -I$C -Wall -Wno-format-truncation -Wno-unused-function -Wno-stringop-truncation \
  miyoo/host_miyoo.cpp $CORE -o $A/byteling
$STRIP $A/byteling
cp miyoo/app/launch.sh miyoo/app/config.json $A/
chmod +x $A/byteling $A/launch.sh
g++ -std=c++17 -O1 -I$C miyoo/icon.cpp $C/gfx.cpp $C/sprites.cpp $C/sprite_data.cpp -o $B/icon 2>/dev/null \
  || g++ -std=c++17 -O1 -I$C miyoo/icon.cpp $C/gfx.cpp -o $B/icon
$B/icon $B/icon.ppm
python3 -c "from PIL import Image; Image.open('$B/icon.ppm').save('$A/icon.png')"
rm -f "$OUT"
(cd $B && zip -qr "$OUT" App)
ls -l $A/byteling "$OUT"
rm -rf $B
