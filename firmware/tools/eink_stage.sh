#!/bin/sh
# Puts the shared game core next to the e-ink sources in one folder (so includes like "ui.h" and
# "config.h" resolve to the e-ink versions), for the desktop harness and the board build.
set -e
cd "$(dirname "$0")/.."
dst=$1
rm -rf "$dst" && mkdir -p "$dst"
for f in pet.cpp pet.h history.cpp history.h species.cpp species.h battle.cpp battle.h settings.cpp api.cpp api.h battery.cpp battery.h \
         host.h font5x7.h version.h; do
  cp byteling/$f "$dst/"
done
cp byteling_eink/*.cpp byteling_eink/*.h "$dst/"
[ -f byteling_eink/byteling_eink.ino ] && cp byteling_eink/byteling_eink.ino "$dst/$(basename "$dst").ino" || true
