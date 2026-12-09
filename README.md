# Byteling

A virtual pet in the spirit of the classic battle vpets, with full-colour pixel art and the ESP32's
radios put to work: device-to-device battles over ESP-NOW, a web page on your network, a BLE protocol
for a phone app, the real clock and your local weather.

One game core runs on every target: the Waveshare **ESP32-S3-LCD-1.47B**, **ESP32-C6-Touch-LCD-1.47**
and **ESP32-S3-Touch-AMOLED-1.8**, an **Android app** (phones and Android handhelds), Amazfit **Zepp OS watches** (the rules only), and the **Miyoo
Mini / Mini+**. Pets, settings and history are the same bytes everywhere, so a pet can move between them.

All creatures are original designs: things from the void between stars, not animals. There are 26
forms across seven stages, and Glytch and Bitrot each come in four more colourings, one per line.

![screens](docs/screens.png)

*The 1.47B and C6 boards (320×172).*

![tall screens](docs/screens_tall.png)

*The AMOLED-1.8 and the Android app (320×263, with tile menus on touch and the 60 px art).*

![roster](docs/roster.png)

*Every form, a stage per row: egg and Baby I, Baby II, Child, Adult, Perfect, Ultimate, then the
tinted Glytch and Bitrot.*

The moth line and the insect forms (Wickit, Spinnet, Chrysalix, Hexmoth, Voidmantis, Noctarch and the
moth Glytch and Bitrot) are retired for now: they don't fit the rest of the roster and may come back
with an egg of their own. Their art stays in the firmware, and a pet that's already one keeps growing
by the old rules, but no new pet can become one.

## Flashing

Built firmware and the app are attached to the [GitHub releases](../../releases), not kept in the
repository; `firmware/tools/` and `android/` build them. `byteling-merged.bin` is a complete image
for offset 0x0:

    esptool --chip esp32s3 write-flash 0x0 byteling-merged.bin

The first boot formats the 9 MB sprite partition, which takes a few seconds on a black screen.

To build it yourself: Arduino IDE with esp32 core 3.x, board **ESP32S3 Dev Module**, USB CDC On Boot:
Enabled, Flash Size 16MB, Partition Scheme **16M Flash (3MB APP/9.9MB FATFS)**, PSRAM **OPI PSRAM**.
Open `firmware/byteling/byteling.ino`. Or `firmware/tools/build.sh` with arduino-cli. No libraries beyond
the core are needed.

### Waveshare ESP32-C6-Touch-LCD-1.47

The same source builds for the touch board (picked by the chip at compile time):

    esptool --chip esp32c6 write-flash 0x0 byteling-c6-merged.bin

Build with `firmware/tools/build_c6.sh`, or in the Arduino IDE: board **ESP32C6 Dev Module**, Flash Size
8MB, Partition Scheme **Custom**, USB CDC On Boot: Enabled, with
`firmware/boards/esp32c6-touch-lcd-1.47/partitions.csv` copied next to `byteling.ino`.

What's different on this board:

- **Touch.** Tap an icon to open it, tap a menu row to pick it, tap outside a menu (or on the icon bars
  on any other screen) to go back, and tap anywhere else to do what a BOOT press would. Swipe left or up
  to step forward, right or down to step back. BOOT and tilt still work as on the S3.
- **Waking.** The C6 can't wake from deep sleep on BOOT, so it wakes when it's moved (the IMU's
  motion interrupt), or on RESET. While asleep it still checks on the pet every few minutes; there's no
  LED, so a new call wakes the whole thing and turns the screen on.
- **Memory.** There's no PSRAM, so uploaded sprite sheets are drawn straight from flash: each sheet
  has its own fixed slot in a raw partition, so uploads don't share a free-space pool.
- **Battery life** (as on the AMOLED-1.8; the settings are in this board's part of `config.h`): Wi-Fi
  runs only while something needs it (LINK, the Wi-Fi screen, the web page in use, sync windows, or
  while it's charging), switched with `esp_wifi_stop`/`start` so the driver keeps its memory. The
  backlight dims to 30% after 12 s untouched and goes off at 30 s, when the panel sleeps too. A
  frame only sends the strips of rows that changed, idle frames run at 15 fps, and the CPU drops
  to 80 MHz with the screen off. Asleep, the touch controller is held in reset.

### Waveshare ESP32-S3-Touch-AMOLED-1.8

Also sold under other names (Meshnology's "ESP32-S3 1.8inch AMOLED Development Board" is this
board). Same chip and flash layout as the 1.47B, so it needs its own build:

    esptool --chip esp32s3 write-flash 0x0 byteling-amoled18-merged.bin

Build with `firmware/tools/build_amoled.sh` (it stages the sketch with a `board_variant.h` that
selects this board). In the Arduino IDE: the 1.47B's settings, plus a `board_variant.h` next to
`byteling.ino` containing `#define BOARD_AMOLED18 1` and `#define GFX_H 263`. To see its layout on
the desktop: `SIM_FLAGS="-DGFX_H=263 -DSPRITES_HD=1" bash firmware/tools/run_sim.sh`.

What's different on this board:

- **Screen.** The 368x448 AMOLED runs sideways and the whole of it is used: on this board the game
  frame is 320x263 instead of 320x172, scaled 1.4x to 448x368. The extra rows go to the scene (a
  taller sky above the same ground; painted backgrounds sit at the bottom and their sky is carried
  on above). Both hardware versions work: V1 (SH8601 + FT3168) and V2 (CO5300 + CST816, shipping
  since May 2026). Which one it is gets detected at boot and printed on the serial log. Brightness
  is the panel's own register, since an AMOLED has no backlight.
- **Layout.** Scaled up to match: the icon bars are 1.5x the size (36-px icons in 40-row bars,
  kept `UI_INSET` in from the rounded corners) and creatures are a quarter bigger (120 px instead
  of 96). FEED, TRAIN, BATTLE, a nearby Byteling's menu and START OVER? show their choices side by
  side as icon tiles (tilt to move, or tap one to pick it). On touch, the menu wheel has bigger rows
  and text, and the BACK button, page dots, hints and FIGHT/NO buttons are larger.
- **Sprites.** This build has its own built-in art (`sprite_data_hd.cpp`, from `sprites/hd/`):
  the creatures at 60 px, drawn at exactly 2x, and the icons and items again at 36 and 48 px for
  the bars and menu tiles. All of it is cut from the same source art as the 48 px sheets
  (`tools/make_hd_sprites.py`, settings in `sprites/source/SETTINGS_HD.txt`), then
  `tools/convert_sprites.py` writes both data files. Uploads work as on the other boards (a 48 px
  creature is stretched to 120 px), and the web page lists the extra icon and item sizes so they can
  be replaced too.
- **Touch** works as on the C6 board.
- **PWR button** (through the AXP2101): a short press turns the screen off or on. A long press
  (1.5 s) puts it to sleep, and BOOT wakes it. Holding it 6 s makes the PMU cut power completely.
- **Battery.** The AXP2101 reads the cell and reports charging, so there's no ADC calibration to
  do. It charges at `PMU_CHARGE_MA` (`config.h`, written at every boot): 200 mA, which suits the
  ~3.85 x 24 x 28 mm cell that fits inside the stock case. Raise it for a bigger cell, keeping it at
  or under 1C. The connector is MX1.25 2-pin: check the polarity of any cell from elsewhere.
- **Battery life** (the settings are under "Battery" in `config.h`, this board only):
  - *Asleep:* the board sleeps with every pad isolated except the held amplifier, I2S and LED lines.
    The panel, touch, codec (and its ALDO1 rail) and IMU are all powered down; unused PMU rails are
    off from boot. A timer wake to update the pet doesn't power the panel at all.
  - *Wi-Fi:* the radio only runs while something needs it: the LINK screen or a challenge, the Wi-Fi
    screen, the web page in use, USB power, or a short window every 30 min (with a saved network)
    for the clock and weather. A webhook waits for the next window. On USB it stays on, as before.
  - *Screen:* it dims to 30% after 12 s untouched on the home screen and turns off at 30 s, where the
    panel sleeps rather than showing black. Idle, the pet runs at 15 fps, and a frame only sends the
    panel columns that changed. The CPU drops to 80 MHz between frames.
  - *Sound:* the codec and its rail power down 10 s after the last sound; music keeps them up.
  - *Your settings:* brightness, music, and *Settings > Sleep* (how long it stays awake with the
    screen off) are the biggest knobs left. A card in the slot draws a little even while unused.
- **Speaker.** Sound effects for the game's events (menus, eating, cleaning, training, battles,
  calls, hatching, evolving) and optional looping chiptunes on the home screen, in training and in
  battles. *Settings > Sound* is off, quiet (the default), medium or loud; *Settings > Music* is off
  (the default), on, or battles (the battle track in battles only). The sounds aren't in the app:
  they're a separate 2.6 MB image in the second app slot, which this firmware doesn't use because it
  has no OTA updates. Flash it once (and again when the sounds change; an older image just leaves
  the newer sounds silent):

      esptool --chip esp32s3 write-flash 0x310000 byteling-amoled18-sounds.bin

  Firmware updates (the app at 0x10000, or the merged image) leave it alone; an erase-flash or an
  OTA scheme that writes the second slot would remove it. Without it the game runs silent and the
  Sound and Music rows stay hidden. The amplifier is only switched on while something plays.
  Sources, licences and the conversion are in `sounds/SOURCES.md`.
- **microSD** runs in 1-bit mode (the card's D3 is on the IO expander).
- **No wake on motion** (the IMU's interrupt pin isn't known to reach the ESP32).
- **LED (optional add-on).** The board has none, but an LED from GPIO17 to GND works as the call
  light: it blips every 1.5 s while the pet calls, three blinks on each 2-minute check while it
  sleeps, and flashes when the app asks. Put a series resistor in (100-330 ohms for a blue LED);
  the pin's drive is kept at its weakest in case there isn't one. Remove `PIN_STATUS_LED` from
  `config.h` if you have no LED there. To check it: *Settings > Test LED* flashes it five times
  (so does `curl -d 'led 5' http://byteling-XXXX.local/api/cmd` over Wi-Fi).

Not checked on hardware yet: which way round the picture is (*Settings > Flip* turns it), the tilt
direction, the V2 panel's 16-column offset (`AMO_V2_XGAP`), and whether touch lands where the picture
is (`TP_MIRROR_X/Y`).

## Controls

The screen is used sideways (320 x 172). Two icon bars frame the scene.

| Input | Does |
|---|---|
| Tilt left / right | Move the cursor along the icons (hold the tilt to keep going) |
| BOOT press | Select. The first press just shows the cursor |
| BOOT double press | Back, or hide the cursor |
| Shake | Clean up the mess; also the SHAKE training game |
| BOOT hold 3 s | Sleep. BOOT wakes it |

Top bar: **status, feed, train, battle, link**. Bottom bar: **clean, lights, medicine, settings**,
and the call light, which flashes when the pet needs you.

If tilting right moves the cursor left on your board, flip `TILT_SIGN` in `config.h`. *Settings > Flip
screen* turns the picture and the tilt around together.

## Care

The pet runs on game minutes. It keeps living while the board sleeps or is switched off, and up to
a week is caught up when it wakes.

- **Hunger and strength:** four hearts each, which drain over time. Meat fills hunger; protein fills
  strength (and builds battle energy). Feeding a full pet counts as overfeeding.
- **Calls:** an empty heart, or lights left on at bedtime. Leaving a call unanswered for 15 minutes
  (lights: 60) is a care mistake.
- **Mess:** it poops. Eight piles make it sick. Shake the board or use clean.
- **Sickness and injury:** medicine fixes both. Losing a battle can injure it.
- **Sleep:** each species keeps its own hours (shown on the first status page): the meteor line is up early and early to bed, aurora rises at dawn, and gravity keeps later hours the more it grows. The glitch line (Smoglet, Glytch, Bitrot, Abyssmaw) is restless: its bedtime wanders, it naps by day and is sometimes up for a while at night. Turn the lights off when it sleeps (naps don't need it). Sleep, naps included, restores energy.
- **Walking:** on boards with an IMU (S3 and C6) and phones with a step counter, every 1000 steps
  gives a point of energy, up to half its full energy a day (the allowance starts over when it wakes).
  Steps don't bank: none count while energy is full. The board counts in sleep too, through the IMU's
  own pedometer (about 0.13 mA more; the C6 only when put to sleep with the button, since motion wake
  resets the IMU). *Settings > Steps* turns it off.
- **Training:** CHARGE (stop the meter at the top; 2 of 3 hits) or SHAKE (12 shakes in 5 seconds).
  Trainings raise effort, which adds to battle power.
- **Death:** only with *Mortal* on. Causes are 12 hours of total neglect, 24 hours sick or injured
  untreated, 20 injuries in a lifetime, or old age.

The numbers above are for **Normal**. *Settings > Level* (or the web page or app) picks how forgiving
the rules are. Evolution requirements are the same on every level; what changes is how easily mistakes,
sickness and death happen:

| | Easy | Normal | Hard |
|---|---|---|---|
| Hunger and strength drain | 0.6x | 1x | 1.3x |
| Time between poops | 1.5x | 1x | 0.8x |
| Call becomes a mistake after | 45 min (lights 2 h) | 15 min (lights 1 h) | 10 min (lights 30 min) |
| Piles that make it sick | 8, never at random | 8, or by chance from 4 | 6, or by chance from 4 (twice as likely) |
| Untreated illness: a mistake every | 12 h | 6 h | 4 h |
| Dies of neglect after | 2 days | 12 h | 8 h |
| Dies sick or injured after | 3 days | 24 h | 12 h |
| Injuries that kill | never | 20 | 15 |
| Injury after a lost / won battle | 10% / 2% | 25% / 5% | 35% / 8% |
| Protein overdoses before it's sick | 6 | 4 | 3 |

Old age is the same on every level. Changing the level applies from that moment on.

### Evolution

The egg hatches into one of two babies, and you choose which: the lights decide. From there the lines fork and cross: no pet's
ending is fixed when it hatches. Weight (shown on the status screen) steers several forks; a baby
can only eat, so its weight is how generously it was fed, and later training (-2 g) and battles
(-4 g) bring it down again.

| Stage | Forms |
|---|---|
| Egg → Baby I | Lights on: **Grit**. Lights off: **Mote**. Any hour |
| Baby II (1 h) | Mote → **Nebbit** (50 g or more) or **Lumiveil**; Grit → **Gravlet** (50 g or more) or **Kindlet**. 2+ care mistakes: **Smoglet** |
| Child (1 day) | Each line's own: **Halomir**, **Prismite**, **Comette**, **Ringlet**. 4+ mistakes (or Smoglet): **Glytch** |
| Adult (1.5 days) | Well raised (12+ trainings, 3 or fewer mistakes, overfed under 8 times): **Borealyx**, **Nebulisk**, **Bolidax** or **Pulsyx**, by line, weight or battles fought as a Child; Glytch → **Oculord**. Otherwise **Bitrot** |
| Perfect (2 days, 15+ battles) | **Seraphex**, **Novarex**, **Binaryx** or **Abyssmaw**, by line, win rate and (Bolidax) weight. Oculord with 70%+ won turns back to Seraphex |
| Ultimate (3 days, 20+ battles) | **Empyrean**, **Singulon**, or **Eclipsar** for a weaker record (Seraphex at 50-59% won) |

Glytch and Bitrot take the colours of the line they fell from (same art, another palette). The exact
rules are in `firmware/byteling/species.cpp` (`evolveTarget`, with the weights in `species.h`), along
with each form's timings; the app and the web page show them per form under "how to evolve".

## Wireless

### WiFi, clock and weather
*Settings > WiFi* starts an access point called `Byteling-XXXX`. Join it with your phone; the setup
page opens by itself (or go to 192.168.4.1). Enter your network, and the board connects.

When it's online:
- The clock comes from NTP.
- Your location comes from your IP address (or set latitude/longitude on the web page).
- Weather comes from Open-Meteo every 30 minutes, with no account or key. The scene shows rain,
  snow, fog, storms and day/night, and the UTC offset comes with it.
- With *Weather FX* on, heat makes the pet hungrier, cold makes it weaker, and storms do both.

### Web page
Each board has its own address, `byteling-` and the last four hex digits of its MAC (the same as
its `BYTELING-XXXX` setup network), so several Bytelings can share a network. *Settings > WiFi* shows it
with the IP: open `http://byteling-3f2a.local/`, say, or the IP. An mDNS service browser
(`avahi-browse -a`, or a Bonjour/zeroconf browser app) lists it under the pet's nickname. The phone app and the Miyoo serve no web page, so their
WiFi screen just says how they're online. The page has:
- Stats, plus remote feeding, cleaning, lights and medicine.
- The event history.
- All settings, including the webhook.
- The sprite manager.

It has no password, so anyone on your network can feed your pet. The WiFi password is never sent back
to the page.

![web page: pet](docs/web_pet.png) ![web page: sprites](docs/web_sprites.png)

### Webhook
Set a URL and the board POSTs its state JSON there every 15 minutes and whenever something happens:
evolution, a care mistake, sickness, battles, death. A Home Assistant webhook trigger works as-is.

### Link battles and gifts (ESP-NOW)
Open **link** on two boards. They find each other within a second or two:
- **Battle:** the other board gets a challenge prompt.
- **Gift:** send a treat, a pill or an energy treat, one gift every 20 minutes. An energy treat waits
  in the feed menu and gives one point of energy when used (not while energy is full). Older firmware
  ignores energy treats.

Battles are deterministic from a shared seed, so both boards play out the same fight.

The two boards must be on the same WiFi channel. That's automatic when both are offline, or both on
the same network. A board on a different network's channel won't see the other one.

### Phone app (BLE)
The board advertises as **Byteling**. The protocol is in `firmware/byteling/ble.h`:
- Write command lines (`act meat`, `set speed 10`, `state`, …; full list in `api.h`) to one
  characteristic.
- Receive newline-terminated JSON notifications on another.

The web page and the webhook use the same commands and JSON.

## Android app

The APK (source in `android/`) is a Byteling on your phone and a hub for the board.

- **Pet:** the board's own game code, compiled into the app with the NDK, so the rules, screens, sprites and
  evolutions are identical. It uses the AMOLED-1.8's layout: a 320×263 screen with a taller scene and the
  60-px creatures, and the same touch controls (tap the bar icons and the pet, swipe, rub to clean). ◀ ▶
  (the board's tilt), ● (BOOT press; hold 1 s on the grave for a new egg) and BACK (double press) work too.
  Optionally, tilt the phone to move and shake it to clean or for the SHAKE training. It plays the
  AMOLED-1.8's sounds and music (`sounds/src`, packed into the APK); volume and music are in the game's
  Settings. Weather and the clock come from the phone. While the app is closed, a background check every
  15 minutes keeps the pet living and notifies you when it calls.
- **Board:** connect over Bluetooth for the board pet's live stats, care buttons, all settings, WiFi setup
  (no setup network needed), clock/weather sync and its history.
- **Phone ⇄ board:** battle the board (the fight plays on both screens with the same result), send gifts,
  and copy a pet either way. The pet record is the same 280 bytes on both, sent in chunks with a CRC check.
  The game's own LINK screen also lists a connected board.
- **Sprites:** import the same PNG sheets as the web page for the phone's pet, or save any sheet as a template.
- **Backup files:** Settings → *Back up to a file* saves the phone's pet (with its name, rules and history)
  as a `.bkp`, the same format boards keep on their SD card; *Restore from a file* brings one back, the
  phone's own or a board's. To restore a phone backup on a board, copy it onto the card as
  `byteling/<any 8 letters>/backup.bkp` (`byteling/phonepet/backup.bkp`, say); it shows up in the board's
  RESTORE A PET list as from the PHONE.

Build: `cd android && ./gradlew assembleRelease` (needs the Android SDK with NDK 29 and CMake 3.31; the app
compiles `firmware/byteling/*.cpp` directly). `android/tools/jni-test/run.sh` tests the app's native host
through real JNI on a desktop.

Signing: release builds need the release key, which is never in the repo. GitHub Actions builds the signed
APK (`.github/workflows/android.yml`, run by hand or by pushing a `v*` tag, which attaches the APK to that
release) from four repository secrets: `BYTELING_KEYSTORE_B64` (the keystore, base64), `BYTELING_KEYSTORE_PASSWORD`,
`BYTELING_KEY_ALIAS` and `BYTELING_KEY_PASSWORD`. To build signed locally, set `BYTELING_KEYSTORE` (the
keystore's path) and the other three as environment variables or in a gitignored `android/keystore.properties`.
Without them the release build stops instead of signing with some other key, because an APK signed with a
different key won't install over the existing app.

The phone commands the board understands (`petget`, `petput`, `petcommit`, `duel`, `gift`) are listed in
`firmware/byteling/api.h`.

## Handhelds

**Android handhelds (RG Rotate and the like).** The Android app runs as is. With a gamepad present
the Pet tab drops its touch buttons: the D-pad moves, A selects (hold 1 s on the grave for a new
egg), B goes back, X shakes, L1/R1 switch tabs. Settings → Handheld can offer Byteling as the home
screen, so the device starts in the pet. Square screens keep their natural orientation.

**Miyoo Mini / Mini+ (Onion OS).** `sh tools/build_miyoo.sh` builds a static ARM binary of the same
game code and packs `release/byteling-miyoo.zip`; unzip it at the root of the SD card so it lands in
`App/Byteling`. It draws straight to the framebuffer and reads the buttons from the input device,
so it needs no libraries. D-pad, A, B and X as above; SELECT turns the screen off (any button turns
it back on); MENU saves and quits. The screen also goes off after 45 s idle, and the Mini+ buzzes
when the pet calls. The pet lives in `App/Byteling/data` in the same files the Android app keeps
(`pet.bin`, `settings.bin`, `hist.bin`). No radios: no LINK, weather or time sync. The original
Mini has no clock, so time there only moves while it's on. `tools/run_miyoo_test.sh` runs the ARM
build under qemu with a file for a screen and scripted buttons.

## Amazfit watches (Zepp OS)

`firmware/zepp/app` is a Zepp OS mini program for round 480×480 watches with API level 4.0 or
later. It's built for the Amazfit Balance 2 / Balance 2 XT. A Zepp mini program can only run
JavaScript, so `tools/build_zepp_core.sh` compiles the rules (`pet`, `species`, `battle`,
`history`, `settings`) to wasm with zig and then to plain JS with binaryen's `wasm2js`. The pet
lives by the same code as every other target and saves the same `pet.bin`, `settings.bin` and
`hist.bin`. `ui.cpp` doesn't come along: it draws into a framebuffer, and Zepp's canvas can't show
one. The watch draws its own screens with Zepp widgets and the 60 px art at 3x.

    pip install ziglang && npm i -g binaryen @zeppos/zeus-cli
    sh firmware/tools/build_zepp.sh          # core, images, version, then zeus build
    cd firmware/zepp/app && zeus preview     # scan the QR code in the Zepp app (developer mode)

`build_zepp.sh` with `NO_ZEUS=1` stops before `zeus build`. Set your own `appId` in
`firmware/zepp/app/app.json` (from the Zepp developer console) before you publish it.

On the watch you get the home scene with both hearts rows, feed (meat, protein, treats, energy
jars), charge training, battles against the computer, clean, lights, medicine, the status page,
settings (level, death, steps, new egg), hatching, evolving and death. Swipe right to go back. The
watch's step count gives energy, as on the boards that count steps.

What it can't do: LINK battles and gifts, the web page, Wi-Fi time and weather, sound, and shake
training. The pet is caught up from the clock each time the app opens, so it can't buzz you while
the app is closed. `tools/run_zepp_core_test.sh` checks that the JS rules match the C++ byte for
byte. `tools/run_zepp_app_test.sh` runs the page in Node against a mock of the `@zos` APIs and
draws every screen to PNGs.

## Your own sprites

Every piece of art can be replaced without rebuilding the firmware: all 32 creatures (retired
ones included) and the ten tinted Glytch and Bitrot sheets (each its own sheet, so one colouring can be redrawn alone), the icon
bar, the items and the four scenes.

1. On the web page's **Sprites** tab, press **PNG** on any sheet to download it as a template.
2. Draw over it. Keep the frames side by side and square: frame size = image height, frame count =
   width / height. Transparent pixels (alpha below 50%) stay transparent.
3. Press **Upload PNG**. The page converts it to the board's `.spr` format in the browser and uploads
   it. The board uses it straight away. **Revert** goes back to the built-in art.

| Sheet | Frames | Sizes |
|---|---|---|
| Creatures | up to 8, in this order: idle A, idle B, happy, refuse, eat A, eat B, sleep, attack. Missing frames fall back to the nearest one | 16, 24, 32, 48 or 96 px (scaled to 96 on screen) |
| `icons` | 17: status, feed, train, battle, link, clean, lights, medic, settings, call, sun, moon, cloud, rain, snow, storm, fog | 12 or 24 px |
| `items` | 22: meat ×3 bites, protein ×3 bites, poop ×2, pill, heart, empty heart, shot ×2, zzz, sick, bandage, grave, gift, energy, energy jar ×3 (full, half, empty). Sheets with the first 19 still load; the bolt stands in for the jar | 16 or 32 px |
| `bg_dawn`, `bg_day`, `bg_dusk`, `bg_night` | 1 picture, no transparency. The horizon is row 42 and feet land on row 55; keep the middle third plain so the pet reads. Weather, the sun, moons and twinkling stars are drawn on top | 160 x 58 (or 320 x 116, halved) |

Creatures face **left**; the game mirrors them when they walk right. Files the board can't use are
ignored and the built-in art is shown, marked "rejected" on the page.

Offline, `tools/convert_sprites.py my_art.png mote` makes `mote.spr`. To bake new art into the
firmware, put PNGs in `sprites/` and run `tools/convert_sprites.py` with no arguments; it regenerates
`firmware/byteling/sprite_data.cpp`. Built-in sheets are stored packed (each frame cropped to its
drawn pixels, one palette index per pixel, up to 255 colours), about a third of the RGB565 size;
the converter checks every pixel unpacks unchanged. Uploaded `.spr` files stay RGB565.

The built-in art started as generated images, kept in `sprites/source/` with the settings each used
(`SETTINGS.txt`), and was converted with:
- `tools/import_sheet.py strip.png name --fill F [--ref frames] [--rim hex] [--lines 0.2] [--keep hex]`:
  an 8-pose strip to a 48 px sheet, sharing one baseline and scale, with a 32-colour palette that keeps
  small accents, optional night rim, and passes that keep thin face strokes or tiny bright details.
- `tools/import_background.py picture.png out.png [--stars]`: crops a scene to the strip by its
  horizon line and maps it to the 160 x 58 grid, keeping the moss line, sprouts and (at night) stars.
- `tools/import_ui.py grid.png 24 32 outdir`: slices a 6 x 6 icon grid into `icons.png` and `items.png`.

The first, procedural art is in `sprites/legacy-v1/` (from `tools/gen_creatures.py` and
`tools/gen_ui.py`). Without a scene picture the game still draws its own sky.

## Power

The screen turns off after 45 s idle (30 s on the C6 and the AMOLED-1.8, which dim first); a press
or a jolt brings it back. With WiFi and BLE both on, the
board draws far more than SkullDice. After *Settings > Sleep* minutes idle (default 10; never while
the web page or phone app is in use) it deep-sleeps. While asleep:
- It wakes every 10 minutes for a fraction of a second, with no screen or radio, to keep the pet's
  time going.
- If the pet is calling, it wakes every 2 minutes instead and blinks the LED amber.

Set Sleep to *never* for a desk pet on USB.

## Testing

`firmware/tools/run_sim.sh` builds the game rules, battle code, UI and API on the desktop with
AddressSanitizer. It then:
- Runs the rule tests: hatching, care mistakes, sleep and lights, sickness, every evolution branch,
  deterministic battles, catch-up limits, sprite validation, the command API.
- Renders a scripted play session to PNGs, which is where the screenshots above come from. With
  `SIM_FLAGS="-DGFX_H=263 -DSPRITES_HD=1"` it renders the tall layout and the 60 px art instead.

Pass a folder of `.spr` files as a second argument to test custom sprites.

`python3 tools/make_doc_images.py` remakes every picture in `docs/` from the current code and art:
the screen grids and the roster from both simulator runs, and the web page screenshots from the real
page (`web_page.h`) in headless Chromium, fed the simulator's JSON and the built-in sheets.

## Not yet verified on hardware

This build compiles and passes the desktop tests, but hasn't run on a board yet. Things to check
first:
- The landscape orientation (`MADCTL` in `lcd.cpp`; the *Flip* setting swaps the two rotations).
- The Zepp OS watch app: it has run only against the mock APIs in Node (`run_zepp_app_test.sh`),
  not in the Zepp simulator or on a watch.
- The tilt direction (`TILT_SIGN`).
- The shake thresholds (`SHAKE_G`).
- WiFi, BLE and ESP-NOW running together on one radio.
