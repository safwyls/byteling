#!/bin/sh
# Merge an arduino-cli build into one image for 0x0, using the build's own flash_args
# (flash mode, frequency, size and offsets), so the bootloader header matches what the
# build expects. Usage: tools/merge.sh <build dir with flash_args> <out.bin> [esptool] [chip]
set -e
dir=$1; out=$2; esptool=${3:-esptool}; chip=${4:-esp32s3}
cd "$dir"
"$esptool" --chip "$chip" merge-bin -o "$out" $(tr '\n' ' ' < flash_args)
