#!/bin/sh
# Builds the Wio Tracker L1 E-Ink firmware into a UF2 (double-tap reset, drag onto TRACKER L1).
#   tools/build_eink.sh <arduino-cli> [config.yaml] [out.uf2]
set -e
cd "$(dirname "$0")/.."
cli=$1
cfg=${2:-}
out=${3:-../release/byteling-wio-eink.uf2}
stage=/tmp/byteling_eink_build/byteling_eink
sh tools/eink_stage.sh $stage
$cli ${cfg:+--config-file $cfg} compile -b adafruit:nrf52:wiol1 --build-path /tmp/byteling_eink_out \
  ${EXTRA:-} $stage
hex=/tmp/byteling_eink_out/byteling_eink.ino.hex
uf2conv=$($cli ${cfg:+--config-file $cfg} config get directories.user 2>/dev/null)/hardware/adafruit/nrf52/tools/uf2conv/uf2conv.py
python3 "$uf2conv" -f 0xADA52840 -c -o "$out" "$hex"
echo "$out"
