#!/bin/sh
# Build for the Waveshare ESP32-S3-Touch-AMOLED-1.8 (V1 or V2: picked at boot) and merge into one
# image for 0x0.
#   tools/build_amoled.sh [arduino-cli] [esptool]
# The S3 boards share a chip, so the sketch is copied with a board_variant.h that selects this one
# (config.h includes it when it's there); the 1.47B build is untouched.
set -e
cd "$(dirname "$0")/.."
CLI=${1:-arduino-cli}
ESPTOOL=${2:-esptool}
stage=/tmp/byteling_amoled/byteling
rm -rf /tmp/byteling_amoled && mkdir -p $stage
cp byteling/* $stage/
# GFX_H 263: the game frame is 320x263, which scaled 7/5 fills the panel's 448x368 exactly.
# SPRITES_HD: the larger built-in sprites (sprite_data_hd.cpp) instead of sprite_data.cpp.
printf '#pragma once\n#define BOARD_AMOLED18 1\n#define GFX_H 263\n#define SPRITES_HD 1\n' > $stage/board_variant.h
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,CDCOnBoot=cdc,USBMode=hwcdc,FlashMode=qio,PSRAM=opi,CPUFreq=240"
$CLI compile --fqbn "$FQBN" --build-path build_amoled $EXTRA $stage
mkdir -p ../release
tools/merge.sh build_amoled "$(pwd)/../release/byteling-amoled18-merged.bin" "$ESPTOOL"
cp build_amoled/byteling.ino.bin ../release/byteling-amoled18-app.bin
# The sounds image (tools/make_sounds.py, from sounds/src) goes in the unused second app slot.
python3 ../tools/make_sounds.py --image ../release/byteling-amoled18-sounds.bin
echo "release/byteling-amoled18-merged.bin: flash at 0x0"
echo "release/byteling-amoled18-app.bin: flash at 0x10000 (keeps the pet)"
echo "release/byteling-amoled18-sounds.bin: flash at 0x310000"
