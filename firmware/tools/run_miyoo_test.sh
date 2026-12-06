#!/bin/sh
# Runs the Miyoo build under qemu-arm with a file for a screen, a stand-in /sys and a scripted
# set of button presses, then checks it drew, saved, turned the screen off and on, and quit.
# Frames land in /tmp/miyoo-test/png. Needs arm-linux-gnueabihf-g++, qemu-arm-static, Pillow.
set -e
cd "$(dirname "$0")/.."
T=/tmp/miyoo-test
rm -rf $T; mkdir -p $T/dump $T/png $T/data
C=byteling
arm-linux-gnueabihf-g++ -std=c++17 -O2 -static -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -I$C -w \
  miyoo/host_miyoo.cpp $C/pet.cpp $C/history.cpp $C/species.cpp $C/battle.cpp $C/gfx.cpp $C/sprites.cpp \
  $C/scene.cpp $C/ui.cpp $C/settings.cpp $C/api.cpp $C/sprite_data.cpp -o $T/byteling
S=$T/sys
PWM=$S/sys/devices/soc0/soc/1f003400.pwm/pwm/pwmchip0/pwm0
mkdir -p $S/sys/class/gpio/gpio48 $S/sys/devices/gpiochip0/gpio/gpio4 $PWM $S/tmp
for f in $S/sys/class/gpio/export $S/sys/class/gpio/gpio48/direction $S/sys/class/gpio/gpio48/value \
         $S/sys/devices/gpiochip0/gpio/gpio4/direction $S/sys/devices/gpiochip0/gpio/gpio4/value $PWM/enable; do : > $f; done
echo 42 > $PWM/duty_cycle
: > $T/fb.raw
echo 87 > $S/tmp/percBat
# KEY_SPACE 57 (A), KEY_LEFTCTRL 29 (B), KEY_RIGHT 106, KEY_RIGHTCTRL 97 (SELECT), KEY_ESC 1 (MENU)
cat > $T/script <<'K'
40 57 1
42 57 0
70 106 1
71 106 0
90 106 1
91 106 0
110 57 1
112 57 0
170 29 1
171 29 0
200 97 1
201 97 0
230 106 1
231 106 0
260 1 1
261 1 0
K
BYTELING_FB=$T/fb.raw BYTELING_SYS=$S BYTELING_SCRIPT=$T/script BYTELING_FRAMES=400 BYTELING_DUMP=$T/dump \
  BYTELING_TIME=1796000000 qemu-arm-static $T/byteling $T/data > $T/log.txt 2>&1
cat $T/log.txt
python3 - "$T" <<'P'
import sys, os, struct
from PIL import Image
T = sys.argv[1]
fails = []
def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok: fails.append(what)
dumps = sorted(os.listdir(T + "/dump"))
for d in dumps:
    raw = open(f"{T}/dump/{d}", "rb").read()
    im = Image.frombuffer("RGBX", (640, 480), raw, "raw", "BGRX", 0, 1).convert("RGB")
    im.save(f"{T}/png/{d[:-4]}.png")
check(len(dumps) >= 25, f"{len(dumps)} frames dumped")
log = open(T + "/log.txt").read()
check("fb: 640x480" in log, "used the stand-in screen")
check("saved, bye" in log, "MENU saved and quit")
for f in ("pet.bin", "settings.bin"):
    check(os.path.getsize(f"{T}/data/{f}") > 0, f"wrote {f}")
check(os.path.getsize(f"{T}/data/pet.bin") == 280, "pet.bin is the phone app's size (280)")
gpio4 = open(T + "/sys/sys/devices/gpiochip0/gpio/gpio4/value").read()
duty = open(T + "/sys/sys/devices/soc0/soc/1f003400.pwm/pwm/pwmchip0/pwm0/duty_cycle").read().strip()
check(gpio4.strip() == "1", "screen back on at the end (gpio4=%r)" % gpio4)
check(duty == "42", "brightness restored (%s)" % duty)
# the screen file is the last picture turned 180 degrees: blank at exit
fb = open(T + "/fb.raw", "rb").read()
check(len(fb) == 640 * 480 * 4 and fb.count(0) == len(fb), "left a clear screen on exit")
# something actually drawn mid-run
a = Image.open(f"{T}/png/f0030.png"); b = Image.open(f"{T}/png/f0120.png")
check(a.getcolors(1 << 20) and len(a.getcolors(1 << 20)) > 4, "f0030 has a picture")
check(list(a.getdata()) != list(b.getdata()), "the picture changes with the buttons")
print("ALL OK" if not fails else f"{len(fails)} FAILED")
sys.exit(1 if fails else 0)
P
