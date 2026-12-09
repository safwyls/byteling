#!/bin/sh
# Runs the Zepp watch app's page in Node against a mock of the @zos APIs (zepp/tools/zos_mock.mjs):
# egg to battles to death and a new egg, every screen. With Pillow it also draws the screens to
# PNGs (and contact.png) in the output folder. Run build_zepp.sh (NO_ZEUS=1 is enough) first.
set -e
cd "$(dirname "$0")/.."
out=${1:-${TMPDIR:-/tmp}/zepp_shots}
rm -rf "$out"
node --no-warnings zepp/tools/app_test.mjs "$out"
if python3 -c "import PIL" 2>/dev/null; then
  python3 zepp/tools/render_shots.py "$out" zepp/app/assets/gt.r
fi
