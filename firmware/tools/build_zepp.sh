#!/bin/sh
# Prepares the Zepp OS watch app (firmware/zepp/app) and, if the Zeus CLI is installed, builds it:
#   1. the rules core, C++ -> JS (build_zepp_core.sh)
#   2. the images, cut from the built-in HD sheets (export_sprites.cpp + make_assets.py)
#   3. app.json's version from version.h
#   4. zeus build -> firmware/zepp/app/dist/*.zab   (skip with NO_ZEUS=1)
#
# Needs: g++, Python with Pillow, zig (pip install ziglang), wasm2js (npm i -g binaryen), and for
# step 4 the Zeus CLI (npm i -g @zeppos/zeus-cli). To put it on the watch: cd firmware/zepp/app
# and run `zeus preview` (Zepp app developer mode, scan the QR code).
set -e
cd "$(dirname "$0")/.."
build=${TMPDIR:-/tmp}/byteling_zepp
mkdir -p "$build"

sh tools/build_zepp_core.sh

g++ -O1 -std=c++17 -DSPRITES_HD=1 -Ibyteling zepp/tools/export_sprites.cpp byteling/sprite_data_hd.cpp \
  byteling/species.cpp byteling/pet.cpp byteling/history.cpp byteling/settings.cpp -o "$build/export_sprites"
"$build/export_sprites" "$build/sheets.bin"
rm -rf zepp/app/assets
python3 zepp/tools/make_assets.py "$build/sheets.bin" zepp/app/assets/gt.r

version=$(sed -n 's/.*FW_VERSION "\(.*\)".*/\1/p' byteling/version.h)
python3 - "$version" <<'EOF'
import json, sys
p = "zepp/app/app.json"
app = json.load(open(p))
v = sys.argv[1]
major, minor, patch = (int(x) for x in v.split("."))
app["app"]["version"] = {"code": major * 10000 + minor * 100 + patch, "name": v}
json.dump(app, open(p, "w"), indent=2)
open(p, "a").write("\n")
EOF

if [ -z "$NO_ZEUS" ] && command -v zeus >/dev/null 2>&1; then
  (cd zepp/app && zeus build)
  ls -l zepp/app/dist/
else
  echo "zepp app ready in firmware/zepp/app (run 'zeus build' or 'zeus preview' there)"
fi
