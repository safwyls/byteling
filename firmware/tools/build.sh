#!/bin/sh
# Build with arduino-cli and merge into one image for 0x0.
#   tools/build.sh [arduino-cli] [esptool]
set -e
cd "$(dirname "$0")/.."
CLI=${1:-arduino-cli}
ESPTOOL=${2:-esptool}
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,CDCOnBoot=cdc,USBMode=hwcdc,FlashMode=qio,PSRAM=opi,CPUFreq=240"
$CLI compile --fqbn "$FQBN" --build-path build $EXTRA byteling
mkdir -p ../release
tools/merge.sh build "$(pwd)/../release/byteling-merged.bin" "$ESPTOOL"
cp build/byteling.ino.bin ../release/byteling-app.bin
echo "release/byteling-merged.bin: flash at 0x0"
