// Byteling: a virtual pet for the Waveshare ESP32-S3-LCD-1.47B (ESP32-S3R8, 8 MB PSRAM), the
// ESP32-S3-Touch-AMOLED-1.8 (tools/build_amoled.sh) and the
// ESP32-C6-Touch-LCD-1.47 (no PSRAM; touch; see README for its build settings and controls).
//
// Controls
//   Tilt left/right   move the cursor along the icon bars (hold the tilt to keep moving)
//   BOOT press        select (the first press just shows the cursor)
//   BOOT double       back / hide the cursor
//   Shake             clean up after it (and the SHAKE training game)
//   BOOT hold 3 s     sleep; BOOT wakes it. While asleep it wakes every few minutes to keep
//                     the pet's time going, and blinks the LED amber if the pet is calling.
//
// Top bar:    status, feed, train, battle, link (nearby Bytelings)
// Bottom bar: clean, lights, medicine, settings, and the call light
//
// Board settings (Arduino IDE): "ESP32S3 Dev Module", USB CDC On Boot: Enabled,
// Flash Size: 16MB, Partition Scheme: "16M Flash (3MB APP/9.9MB FATFS)", PSRAM: "OPI PSRAM".
// The code lives in main.cpp and friends; this file only names the sketch.
