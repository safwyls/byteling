#!/bin/sh
# Build for the Waveshare ESP32-C6-Touch-LCD-1.47 and merge into one image for 0x0.
#   tools/build_c6.sh [arduino-cli] [esptool]
# The sketch is copied next to this board's partitions.csv (Arduino uses a partitions.csv found in
# the sketch folder), so the S3 build keeps its own scheme.
set -e
cd "$(dirname "$0")/.."
CLI=${1:-arduino-cli}
ESPTOOL=${2:-esptool}
stage=/tmp/byteling_c6/byteling
rm -rf /tmp/byteling_c6 && mkdir -p $stage
cp byteling/* $stage/
cp boards/esp32c6-touch-lcd-1.47/partitions.csv $stage/
FQBN="esp32:esp32:esp32c6:FlashSize=8M,PartitionScheme=custom,CDCOnBoot=cdc,FlashMode=qio,CPUFreq=160"
$CLI compile --fqbn "$FQBN" --build-path build_c6 $EXTRA $stage
mkdir -p ../release
tools/merge.sh build_c6 "$(pwd)/../release/byteling-c6-merged.bin" "$ESPTOOL" esp32c6
cp build_c6/byteling.ino.bin ../release/byteling-c6-app.bin
echo "release/byteling-c6-merged.bin: flash at 0x0"
