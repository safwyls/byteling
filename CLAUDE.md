# Byteling: notes for working on it

One game core (`firmware/byteling/`: pet rules, UI, sprites, API) runs on every target:
ESP32-S3-LCD-1.47B, ESP32-C6-Touch-LCD-1.47 and ESP32-S3-Touch-AMOLED-1.8 (Arduino,
`firmware/byteling/`), the Android app (NDK, `android/`) and the Miyoo Mini (Onion OS,
`firmware/miyoo/`). A change to the core changes all of them. (The Wio Tracker L1 E-Ink port was
dropped in Dec 2026; it's in git history before that.)

## Hard constraints

- **C6 RAM.** No PSRAM, 512 KB SRAM, WiFi and BLE always up. Idle free heap with a phone connected
  has been ~17 KB. Every permanent buffer (static, global, larger stacks) comes out of what the
  radios and the SD mount need. Prefer heap buffers held only for the job. The SD mount needs one
  contiguous ~9 KB block; `card.cpp` keeps a reserve for it. Check `.dram0.bss` with
  `riscv32-esp-elf-size -A firmware/build_c6/byteling.ino.elf` before and after a change.
- **C6 sleep.** Deep-sleep wake only from GPIO0-7 or the timer. Light-sleep wake config survives
  `esp_restart`, so restarts go through `c6Reboot()`.
- **Game clock.** Game time = system time + offset. Gaps while the board was off must never be
  replayed as neglect (`coldGap`, `petPause`).
- **Saved structs** (`Pet`, `Settings`, `History`) are shared byte-for-byte between boards, the app
  and the Miyoo. Only append fields; never reorder.
- Original creatures only. No third-party characters or art.

## Version and release

- `firmware/byteling/version.h` is the single firmware version (all boards); the app's
  `versionName`/`versionCode` are in `android/app/build.gradle.kts`. Bump both for a release.
- Binaries go on GitHub releases, not in git.

## Before shipping a change

    sh firmware/tools/run_card_test.sh      # SD card logic (host)
    bash firmware/tools/run_sim.sh          # colour UI, 130 frames (SIM_FLAGS="-DGFX_H=263 -DSPRITES_HD=1": tall)
    sh firmware/tools/run_miyoo_test.sh     # Miyoo build under qemu-arm
    sh android/tools/jni-test/run.sh        # app's native core

Then build all targets (`firmware/tools/build.sh`, `build_c6.sh`, `build_amoled.sh`, `build_miyoo.sh`,
`./gradlew assembleRelease` in `android/`). Read the diff before calling it done.

The desktop tests can't see sleep, heap fragmentation or radio behaviour. Changes in those areas
need the board's serial log before they're called fixed.
