#!/bin/sh
# Builds the Android host (host_android.cpp + the game core) for this machine and drives it
# through real JNI from a small Java program: saving, ticking, events, pet transfer, sprites,
# the tall touch layout and sounds. Built like the app (GFX_H 263, the 60-px sprites).
set -e
cd "$(dirname "$0")"
C=../../../firmware/byteling
JI=$(dirname "$(dirname "$(readlink -f "$(which javac)")")")/include
g++ -std=c++17 -O1 -fPIC -shared -DGFX_H=263 -DSPRITES_HD=1 -Istub -I"$JI" -I"$JI/linux" -I$C ../../app/src/main/cpp/host_android.cpp \
  $C/pet.cpp $C/history.cpp $C/species.cpp $C/battle.cpp $C/gfx.cpp $C/sprites.cpp $C/scene.cpp $C/ui.cpp $C/settings.cpp \
  $C/api.cpp $C/sprite_data.cpp $C/sprite_data_hd.cpp -o /tmp/libbyteling_jni.so
rm -rf /tmp/byteling_jni_out /tmp/byteling_jni_data && mkdir -p /tmp/byteling_jni_data
javac -d /tmp/byteling_jni_out src/T.java src/dev/byteling/app/nativecore/Core.java
java -cp /tmp/byteling_jni_out T /tmp/libbyteling_jni.so /tmp/byteling_jni_data ../../../sprites/spr/mote.spr
