// Byteling (main loop) for the Waveshare ESP32-S3-LCD-1.47B and ESP32-C6-Touch-LCD-1.47.
// See byteling.ino for controls.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_pm.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <math.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "api.h"
#include "battery.h"
#include "board.h"
#include "ble.h"
#include "buttons.h"
#include "config.h"
#include "gfx.h"
#include "logo.h"
#include "card.h"
#include "host.h"
#include "imu.h"
#include "lcd.h"
#include "mem.h"
#include "link.h"
#include "net.h"
#include "pet.h"
#include "sprites.h"
#include "history.h"
#include "sprstore.h"
#include "touch.h"
#include "ui.h"
#include "web.h"

// The loop task's stack: 8 KB by default, and an SD card restore (BLE command -> card code ->
// FATFS -> SD driver) runs right through it.
SET_LOOP_TASK_STACK_SIZE(14 * 1024);

namespace {

Pet gPet;
World gWorld;

// ---- game clock -----------------------------------------------------------------
// Game time = system time + offset. The offset grows while the game runs fast (speed x10,
// x60), and bridges the gap when the clock isn't set yet (continuing from the last save).
// It lives in RTC memory, which survives deep sleep (the system clock keeps running there).
struct RtcState {
  uint32_t magic;
  int64_t offset;
  int32_t tz;     // last known UTC offset, for bed times while asleep
  uint8_t wakes;  // timer wakes since the last real one
  uint8_t real;   // game time is anchored to a real clock (now or in a saved session),
                  // not the 2026-01-01 placeholder used before the first sync
  uint8_t called; // boards without an LED: this call already woke the screen
  uint8_t wom;    // the IMU is armed to wake the chip on motion (C6)
  uint8_t reboot; // C6: a full start after light sleep, done through a moment of deep sleep
  uint8_t coldGap; // started from cold (power lost, reset): the time off is skipped once the clock is back
  uint8_t paused;  // the battery went flat: the pet is on hold from pausedAt (game time)
  int64_t pausedAt;
  uint8_t stepping;    // the IMU was left counting steps when it went to sleep
  uint32_t stepsSeen;  // the IMU's step count when last read
};
constexpr uint32_t RTC_MAGIC = 0xB7C10C01u;
RTC_DATA_ATTR RtcState gRtc;

float gOffsetFrac = 0;     // sub-second part of the speed-up
int64_t gLastReal = 0;
uint32_t gLastRealMs = 0;

int64_t realNow() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_sec;
}

uint32_t gameNow() { return (uint32_t)(realNow() + gRtc.offset); }

// Game time becomes real time. If it was only the no-clock placeholder until now, move the
// pet's timeline with it instead of making it live through the gap.
void snapToReal(int64_t r) {
  int64_t delta = -gRtc.offset;        // new game time minus old, at this instant
  gRtc.offset = 0;
  if (gRtc.real && gRtc.coldGap && delta > 0 && gPet.alive) {
    // The board was off (power lost or reset) since its last save: it couldn't show calls or
    // be cared for, so the pet waited rather than living through it unattended.
    gPet.lastTick = (uint32_t)((int64_t)gPet.lastTick + delta);
    Serial.printf("clock: board was off %lld s; the pet waited\n", (long long)delta);
    hostSave();
  }
  gRtc.coldGap = 0;
  if (!gRtc.real && delta) {
    gPet.lastTick = (uint32_t)((int64_t)gPet.lastTick + delta);
    gPet.born = (uint32_t)((int64_t)gPet.born + delta);
    for (auto& e : gPet.log)
      if (e.t) e.t = (uint32_t)((int64_t)e.t + delta);
    Serial.printf("clock: first real time; pet timeline moved %+lld s, no catch-up\n", (long long)delta);
    hostSave();
  }
  gRtc.real = 1;
  (void)r;
}

void clockUpdate(float dt) {
  int64_t r = realNow();
  uint32_t ms = millis();
  // The system clock jumped (NTP or an HTTP Date set it): keep game time continuous across
  // the jump; snapToReal below decides what happens next.
  if (gLastRealMs) {
    int64_t expected = gLastReal + (int64_t)((ms - gLastRealMs) / 1000);
    if (llabs(r - expected) > 120) {
      int64_t game = expected + gRtc.offset;
      gRtc.offset = game - r;
      Serial.printf("clock: system time jumped by %lld s\n", (long long)(r - expected));
    }
  }
  if (gSettings.speed > 1) {
    gOffsetFrac += dt * (gSettings.speed - 1);
    int whole = (int)gOffsetFrac;
    gRtc.offset += whole;
    gOffsetFrac -= whole;
  } else if (gWorld.timeOk && (gRtc.offset != 0 || !gRtc.real)) {
    snapToReal(r);  // x1 with a real clock: game time is real time
  }
  gLastReal = r;
  gLastRealMs = ms;
}

BattGauge gauge;          // the battery, filtered (loop() feeds it)
#if HAS_PMU
bool gOnUsb = false;      // USB power present (refreshed with the battery reading)
#endif
bool gFreshPet = false;   // no pet was saved: a new egg, or one from the card's backups

// ---- persistence ------------------------------------------------------------------
bool gDirty = false;
uint32_t gDirtyAt = 0, gLastSave = 0;

void saveNow() {
  Preferences p;
  if (!p.begin("byteling", false)) return;
  p.putBytes("pet", &gPet, sizeof gPet);
  p.putBytes("set", &gSettings, sizeof gSettings);
  if (gHistoryDirty) { p.putBytes("hist", &gHistory, sizeof gHistory); gHistoryDirty = false; }
  p.putULong("clock", gameNow());
  p.putBool("clockReal", gRtc.real);
  p.end();
  gDirty = false;
  gLastSave = millis();
}

// A flat battery puts the pet on hold: the board can't wake for its calls, so the time until
// it's charged doesn't count against it (it carries on from where it was).
void petPause() {
  if (gRtc.paused) return;
  gRtc.paused = 1;
  gRtc.pausedAt = gameNow();
  Serial.println("byteling: battery flat, pet on hold");
}
void petResume() {
  if (!gRtc.paused) return;
  gRtc.paused = 0;
  int64_t d = (int64_t)gameNow() - gRtc.pausedAt;
  if (d > 0 && gPet.alive) {
    gPet.lastTick = (uint32_t)((int64_t)gPet.lastTick + d);
    if (gPet.lastTick > gameNow()) gPet.lastTick = gameNow();
    Serial.printf("byteling: pet back after %lld s on hold\n", (long long)d);
  }
}

void loadAll() {
  Preferences p;
  settingsDefaults(gSettings);
  bool havePet = false;
  uint32_t clock = 0;
  bool clockReal = false;
  if (p.begin("byteling", true)) {
    uint8_t raw[sizeof(Settings)];
    size_t n = p.getBytesLength("set");
    if (n && n <= sizeof raw && p.getBytes("set", raw, n) == n) settingsFromBytes(gSettings, raw, n);
    if (p.getBytesLength("hist") == sizeof gHistory) p.getBytes("hist", &gHistory, sizeof gHistory);
    if (p.getBytesLength("pet") == sizeof gPet && p.getBytes("pet", &gPet, sizeof gPet) == sizeof gPet && petValid(gPet))
      havePet = true;
    clock = p.getULong("clock", 0);
    clockReal = p.getBool("clockReal", false);
    p.end();
  }
  gSettings.ssid[sizeof gSettings.ssid - 1] = 0;
  gSettings.pass[sizeof gSettings.pass - 1] = 0;
  gSettings.webhook[sizeof gSettings.webhook - 1] = 0;
  gSettings.nick[sizeof gSettings.nick - 1] = 0;
  if (gSettings.speed != 1 && gSettings.speed != 10 && gSettings.speed != 60) gSettings.speed = 1;
  if (gSettings.bright < 20) gSettings.bright = 20;
  // Cold boot: the system clock starts near zero. Continue from the last save until NTP.
  if (gRtc.magic != RTC_MAGIC) {
    gRtc.magic = RTC_MAGIC;
    gRtc.offset = 0;
    gRtc.wakes = 0;
    gRtc.tz = gSettings.tzManual;
    gRtc.real = 0;
    int64_t r = realNow();
    gRtc.paused = 0;
    gRtc.coldGap = 0;
    gRtc.stepping = 0;
    gRtc.stepsSeen = 0;
    if (r < 1700000000 && clock) {
      gRtc.offset = (int64_t)clock - r;  // carry on from the last save
      gRtc.real = clockReal;             // a real time then means the gap since is real...
      gRtc.coldGap = clockReal;          // ...but not lived through (snapToReal)
    } else if (r < 1700000000) {
      gRtc.offset = 1767225600LL - r;    // 2026-01-01 placeholder until the first sync
    } else {
      gRtc.real = 1;                     // the system clock survived (it was set this power-up)
    }
  }
  gFreshPet = !havePet;
  if (!havePet) petNew(gPet, gameNow(), 1, esp_random());
  if (gPet.lastTick > gameNow()) gPet.lastTick = gameNow();
  historyAdopt(gPet);
}

Mods currentMods() {
  Mods m;
  m.mortal = gSettings.mortal;
  m.difficulty = gSettings.difficulty;
  if (gSettings.weatherFx && gWorld.weatherCode >= 0) {
    if (gWorld.tempC >= 28) m.hungerRate = 1.3f;   // heat: hungrier
    if (gWorld.tempC <= 5) m.strengthRate = 1.3f;  // cold: weaker
    if (gWorld.weatherCode >= 95) { m.hungerRate *= 1.15f; m.strengthRate *= 1.15f; }  // storms: restless
  }
  return m;
}

void tickPet() {
  uint32_t now = gameNow();
  if (gPet.lastTick > now) gPet.lastTick = now;  // the clock went back (speed reset)
  if (now - gPet.lastTick >= 60) {
    uint32_t mins = petTick(gPet, now, gWorld.tz, currentMods());
    if (mins && (millis() - gLastSave > 5 * 60000 || gPetEvolvedFrom >= 0 || gPetDied)) hostSave();
  }
}

// ---- steps -------------------------------------------------------------------------
// The IMU's pedometer keeps a running count (in sleep too, when it was left counting). What's
// new since the last reading waits in gStepsPending until the pet is up to date (applySteps).
uint32_t gStepsPending = 0;

void stepsRead(uint32_t count) {
  uint32_t d = count >= gRtc.stepsSeen ? count - gRtc.stepsSeen : count;  // it started over from 0
  gRtc.stepsSeen = count;
  if (stepsActive() && !gRtc.paused) gStepsPending += d;
}

// Read the count straight from the IMU (with the IMU task stopped, or before it starts).
void stepsPoll() {
  uint32_t n;
  if (imuSteps(n)) stepsRead(n);
}

void applySteps() {
  if (!gStepsPending) return;
  uint32_t n = gStepsPending;
  gStepsPending = 0;
  int got = petAddSteps(gPet, n);
  Serial.printf("steps: %lu walked, +%d energy (%u of %u today, %u toward the next)\n", (unsigned long)n, got,
                gPet.stepEnergy, petStepCap(gPet), gPet.stepCount);
  if (got) hostSave();  // the progress alone rides along with the next save
}

// Before sleep: leave the IMU counting steps, or off. Returns whether it's counting.
bool imuSleepSteps() {
  gRtc.stepping = 0;
  if (stepsActive() && !gRtc.paused && imuPedometerSleep()) {
    gRtc.stepping = 1;
    gRtc.stepsSeen = 0;  // setting it up zeroed the count
    return true;
  }
  imuStandby();
  return false;
}

// A flat battery: stop the IMU counting (nothing walked counts while the pet is on hold).
void imuStepsOff() {
  if (!gRtc.stepping) return;
  imuStandby();
  gRtc.stepping = 0;
}

// ---- LED -------------------------------------------------------------------------
void setLed(uint8_t r, uint8_t g, uint8_t b) {
#if HAS_RGB_LED
#if LED_SWAP_RG
  uint8_t t = r; r = g; g = t;
#endif
  rgbLedWrite(PIN_LED_RGB, r, g, b);
#elif defined(PIN_STATUS_LED)
  digitalWrite(PIN_STATUS_LED, (r | g | b) ? HIGH : LOW);  // one colour, on or off
#else
  (void)r; (void)g; (void)b;
#endif
}

// Flashes asked for over the API: phases of 150 ms, on for the even ones (2 per flash).
volatile int gLedPhases = 0;
volatile uint32_t gLedPhaseMs = 0;

bool bootDown() {
  return digitalRead(PIN_BOOT) == LOW;
}

// ---- IMU and touch sampling (core 0, 100 Hz) -------------------------------------------
// They share the I2C bus, so one task reads both.
struct ImuShared { float gx; float joltPeak; bool tDown; int16_t tx, ty; uint32_t steps; bool stepsNew; };
ImuShared gImu = {0, 0, false, 0, 0, 0, false};
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t gImuTask = nullptr;
bool gImuOk = false, gTouchOk = false;
volatile bool gImuHold = false, gImuHeld = false;   // going to sleep: the task stops between reads

void imuTask(void*) {
  float lp[3] = {0, 0, 0}, gx = 0;
  bool primed = false, down = false;
  uint32_t tick = 0;
  TickType_t last = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&last, pdMS_TO_TICKS(10));
    if (gImuHold) { gImuHeld = true; vTaskSuspend(nullptr); continue; }
    tick++;
    // Touch: when the controller signals, and every 20 ms anyway (cheap, and doesn't depend on
    // how the INT line behaves while a finger rests).
    if (gTouchOk && (touchPending() || down || (tick & 1))) {
      int16_t x = 0, y = 0;
      down = touchRead(gSettings.flip, x, y);
      portENTER_CRITICAL(&gMux);
      gImu.tDown = down;
      if (down) { gImu.tx = x; gImu.ty = y; }
      portEXIT_CRITICAL(&gMux);
    }
    if (!gImuOk) continue;
    if (tick % 500 == 0) {  // the pedometer's count, every 5 s (this task owns the bus)
      uint32_t n;
      if (imuSteps(n)) {
        portENTER_CRITICAL(&gMux);
        if (n != gImu.steps) { gImu.steps = n; gImu.stepsNew = true; }
        portEXIT_CRITICAL(&gMux);
      }
    }
    float a[3], g[3];
    if (!imuRead(a, g)) continue;
    float s[3] = {a[IMU_GX_SRC] * IMU_GX_SIGN, a[IMU_GY_SRC] * IMU_GY_SIGN, a[IMU_GZ_SRC] * IMU_GZ_SIGN};
    if (!primed) { for (int i = 0; i < 3; i++) lp[i] = s[i]; primed = true; }
    for (int i = 0; i < 3; i++) lp[i] += 0.08f * (s[i] - lp[i]);
    float dx = s[0] - lp[0], dy = s[1] - lp[1], dz = s[2] - lp[2];
    float lin = sqrtf(dx * dx + dy * dy + dz * dz);
    // Landscape: the screen's x axis runs along the portrait y axis.
    gx += 0.25f * (s[1] * TILT_SIGN - gx);
    portENTER_CRITICAL(&gMux);
    gImu.gx = gx;
    if (lin > gImu.joltPeak) gImu.joltPeak = lin;
    portEXIT_CRITICAL(&gMux);
  }
}

// ---- power -----------------------------------------------------------------------------
float gBacklight = 0;
bool gScreenOn = true;
uint32_t gLastInput = 0;
bool gSleepReq = false;

#ifdef CPU_IDLE_MHZ
// Dynamic frequency scaling: the CPU runs at 240 MHz while there's work and drops to CPU_IDLE_MHZ
// between frames. The SPI, I2C, I2S and SD drivers and the radios hold the bus clock while they
// need it. If the core was built without power management, the clock is set by hand instead:
// CPU_IDLE_MHZ while the screen is off, 240 while it's on.
bool gDfs = false;
int gCpuMax = 0;   // the clock the build runs at (240 on the S3, 160 on the C6)
void powerScalingBegin() {
  gCpuMax = (int)getCpuFrequencyMhz();
  esp_pm_config_t pm = {};
  pm.max_freq_mhz = gCpuMax;
  pm.min_freq_mhz = CPU_IDLE_MHZ;
  pm.light_sleep_enable = false;
  esp_err_t e = esp_pm_configure(&pm);
  gDfs = e == ESP_OK;
  if (gDfs) Serial.printf("power: frequency scaling on, %d/%d MHz\n", gCpuMax, CPU_IDLE_MHZ);
  else Serial.printf("power: no frequency scaling in this core (%s): %d MHz with the screen off\n", esp_err_to_name(e), CPU_IDLE_MHZ);
}
void cpuForScreen(bool on) {
  if (gDfs || !gCpuMax) return;
  static int cur = 0;
  int want = on ? gCpuMax : CPU_IDLE_MHZ;
  if (want != cur) { setCpuFrequencyMhz(want); cur = want; }
}
#endif

// What the card's battery log records now; `volts` alone when the gauge isn't running (asleep).
CardTick cardTick(float volts = -1) {
  CardTick t;
  if (volts >= 0) {
    t.volts = volts;
    t.pct = volts > 2.5f ? (int)(battLevelFromVolts(volts) * 100.f + 0.5f) : -1;
    t.charging = t.full = t.screen = false;
  } else {
    t.volts = gauge.volts;
    t.pct = gauge.percent();
    t.charging = gauge.charging;
    t.full = gauge.full;
    t.screen = gScreenOn;
  }
  return t;
}

float readBatteryV() {
#if HAS_PMU
  return pmuBatteryV() * battCalGain(gSettings);   // the AXP2101 measures it
#else
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BAT_ADC);
  return sum / 8.f / 1000.f * BAT_DIVIDER * BAT_ADC_SCALE * battCalGain(gSettings);
#endif
}

[[noreturn]] void deepSleep(bool calling) {
#if BOARD_C6
  // The C6 only deep-sleeps when its battery is flat (other sleep is light, so BOOT works).
  // BOOT (GPIO9) can't wake it from deep sleep; the IMU's motion interrupt (GPIO5) can, and the
  // timer checks every 2 min whether it's been charged, then starts up (timerWake).
  uint64_t mins = 2;
  if (gImuOk) esp_sleep_enable_ext1_wakeup_io(1ULL << PIN_IMU_INT1, ESP_EXT1_WAKEUP_ANY_HIGH);
#else
  uint64_t mins = calling ? 2 : WAKE_CHECK_MIN;  // check back sooner while it's calling, to blink
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
#if HAS_RGB_LED
  pinMode(PIN_LED_RGB, INPUT);  // the board's pull-up keeps the LED data line idle
#endif
#if BOARD_AMOLED18
  setLed(0, 0, 0);
  audioOff();                   // amplifier, codec and its rail down
  boardSleep();                 // touch controller and panel supply off
#endif
#endif
  (void)calling;
  esp_sleep_enable_timer_wakeup(mins * 60ULL * 1000000ULL);
#if BOARD_AMOLED18
  Serial.flush();
  boardSleepPins();             // last: pads held / isolated for the sleep
#endif
  esp_deep_sleep_start();
}

#if BOARD_C6
#include <driver/gpio.h>
// Sleep on the C6. Deep sleep can only be woken by GPIO0-7, and BOOT is GPIO9, so this is light
// sleep with the radios, screen and IMU task already off: BOOT can wake it, and so can motion
// unless it was put to sleep with the button (then only the button). Every few minutes the timer
// brings the pet up to date; a new call starts it up. Any wake that starts it up restarts the
// firmware, the same as waking from deep sleep would.
// Undo the wake setup on the pins (a precaution: arduino's pinMode() keeps a pin's interrupt
// type and turns the interrupt on if there is one, and esp_restart() wouldn't clear it).
void c6WakePinsOff() {
  const gpio_num_t pins[] = {(gpio_num_t)PIN_BOOT, (gpio_num_t)PIN_IMU_INT1};
  for (gpio_num_t p : pins) {
    gpio_wakeup_disable(p);
    gpio_intr_disable(p);
    gpio_set_intr_type(p, GPIO_INTR_DISABLE);
  }
}

// Start over after light sleep. esp_restart() only resets the CPU on the C6 and leaves the rest
// of the chip as light sleep set it up: after one sleep, holding BOOT stalled the whole loop until
// it was let go (so it never registered). A moment of deep sleep powers the digital side down, which
// is as clean as the reset button short of losing RTC memory; setup() sees `reboot` and starts
// normally instead of treating it as a timer wake.
[[noreturn]] void c6Reboot() {
  c6WakePinsOff();
  gRtc.reboot = 1;
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup(20000);  // 20 ms
  Serial.flush();
  esp_deep_sleep_start();
}

[[noreturn]] void c6Sleep(bool manual) {
  gpio_wakeup_enable((gpio_num_t)PIN_BOOT, GPIO_INTR_LOW_LEVEL);
  if (!manual && gImuOk) gpio_wakeup_enable((gpio_num_t)PIN_IMU_INT1, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(WAKE_CHECK_MIN * 60ULL * 1000000ULL);
  Serial.flush();
  for (;;) {
    esp_light_sleep_start();
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
      float v = readBatteryV();
      bool low = v > 2.5f && v < LOW_BATT_V + 0.08f;
      if (low) { petPause(); imuStepsOff(); }   // it can't wake for calls like this: the pet waits
      else { petResume(); tickPet(); if (gRtc.stepping) { stepsPoll(); applySteps(); } }
      saveNow();
      cardSleepWake(cardTick(v));
      bool calling = petCalling(gPet) && gPet.alive;
#ifdef PIN_STATUS_LED
      if (calling) {  // the only sign of a call while it was put to sleep with the button
        for (int i = 0; i < 3; i++) { setLed(40, 0, 0); delay(120); setLed(0, 0, 0); delay(160); }
      }
#endif
      if (!manual && !low && calling && !gRtc.called) { gRtc.called = 1; c6Reboot(); }
      if (!calling) gRtc.called = 0;
      continue;
    }
    while (bootDown()) delay(10);  // let go of BOOT first, so the press isn't taken as input
    c6Reboot();
  }
}
#endif

// manual: put to sleep with the button (held 3 s, or after the screen was turned off with it).
void powerOff(bool manual = false) {
  Serial.printf("byteling: going to sleep%s\n", manual ? " (button)" : "");
  if (gImuTask) {   // stop the IMU task between reads (suspended mid-transfer, it would keep the bus)
    gImuHold = true;
    for (int i = 0; i < 50 && !gImuHeld; i++) delay(1);
    vTaskSuspend(gImuTask);
  }
  if (gImuOk) { stepsPoll(); applySteps(); }
  saveNow();
  cardBeforeSleep(cardTick());
  bleAnnounceSleep();
  setLed(0, 0, 0);
  lcdBacklight(0);  // off at once: a fade looks stepped on this backlight
  gBacklight = 0;
  lcdSleep();
  bleShutdown();
  netShutdown();
  while (bootDown()) delay(10);  // wait for release, or we'd wake at once
  delay(60);
#if BOARD_C6
  // The touch controller held in reset for the sleep (the restart after it resets it anyway); the
  // panel is in SLPIN and its backlight off from lcdSleep.
  pinMode(PIN_TP_RST, OUTPUT);
  digitalWrite(PIN_TP_RST, LOW);
  gRtc.called = petCalling(gPet) && gPet.alive;   // a call that's already on doesn't wake it again
  gRtc.wakes = 0;
  if (manual) {   // only BOOT wakes it: the IMU is free to count steps
    if (gImuOk) imuSleepSteps();
    gImuOk = false;
  } else {         // motion wakes it (that resets the IMU, so no step counting in this sleep)
    gRtc.stepping = 0;
    gRtc.wom = gImuOk && imuWakeOnMotion(WAKE_MOTION_MG);
    gImuOk = gRtc.wom;
  }
  c6Sleep(manual);
#else
  if (gImuOk) imuSleepSteps();
#endif
  gRtc.wakes = 0;
  deepSleep(petCalling(gPet));
}

// Woken by the timer: bring the pet up to date, blink if it wants attention, sleep again.
// The screen, radios and IMU stay off, so this takes a fraction of a second.
void timerWake() {
  gRtc.wakes++;
  float v = readBatteryV();
  if (v > 2.5f && v < LOW_BATT_V + 0.08f) {  // still flat (with a margin, or it would bounce): stay asleep
    petPause();
    imuStepsOff();
    saveNow();
    if (gRtc.wom) gImuOk = true;
    deepSleep(false);
  }
  petResume();
  tickPet();
  if (gRtc.stepping) { stepsPoll(); applySteps(); }  // walked since the last check
  bool calling = petCalling(gPet) && gPet.alive;
  saveNow();
#if !BOARD_C6
  cardSleepWake(cardTick(v));   // (the C6 sleeps light and logs from c6Sleep; its card needs the display's bus)
#endif
#if HAS_RGB_LED
  if (calling) {
    for (int i = 0; i < 3; i++) { setLed(40, 18, 0); delay(120); setLed(0, 0, 0); delay(160); }
  }
#elif BOARD_C6
  // Deep sleep on the C6 only means a flat battery. It isn't flat any more (charging, or it
  // recovered): start up. Sleeping again here left it asleep for good, since BOOT can't wake it.
  (void)calling;
  Serial.printf("byteling: battery back to %.2f V, starting up\n", v);
  return;
#else
#ifdef PIN_STATUS_LED
  // The AMOLED-1.8's added LED: blink on each check while it calls (every 2 min), on top of the
  // wake-up below for a new call.
  if (calling) {
    for (int i = 0; i < 3; i++) { setLed(40, 0, 0); delay(120); setLed(0, 0, 0); delay(160); }
  }
#endif
  // A new call wakes the whole thing up (setup carries on and the screen comes on with the pet
  // calling). The motion interrupt is still armed from going to sleep.
  if (calling && !gRtc.called) { gRtc.called = 1; return; }
  if (!calling) gRtc.called = 0;
  gImuOk = gRtc.wom;   // still armed from going to sleep: keep using it
#endif
  deepSleep(calling);
}

// ---- input --------------------------------------------------------------------------------
#ifndef SWIPE_PX
#define SWIPE_PX 28
#endif
ButtonGestures gButtons(300, 1000, 3000);

Input readInput(uint32_t now, bool& anyInput) {
  ImuShared m;
  portENTER_CRITICAL(&gMux);
  m = gImu;
  gImu.joltPeak = 0;
  portEXIT_CRITICAL(&gMux);
  bool down = bootDown();
  ButtonEvents be = gButtons.update(down, now);
  Input in = {};
  in.press = be.press;
  in.dbl = be.dbl;
  in.triple = be.triple;
  in.off = be.off;
  in.clear = be.clear;
  in.hold = be.hold;
  in.jolt = m.joltPeak;
  in.ms = now;
  // Tilt left/right: one step per tilt, repeating while held.
  static bool armed = true;
  static int dir = 0;
  static uint32_t lastStep = 0;
  float gx = gSettings.flip ? -m.gx : m.gx;
  // Touch boards: tilt can be turned off in Settings.
  if (gTouchOk && gSettings.tiltOff) gx = 0;
  if (fabsf(gx) > TILT_ON_G) {
    int d = gx > 0 ? 1 : -1;
    if (armed || (d == dir && now - lastStep > TILT_REPEAT_MS)) {
      if (d > 0) in.tiltR = true;
      else in.tiltL = true;
      armed = false;
      dir = d;
      lastStep = now;
    }
  } else if (fabsf(gx) < TILT_OFF_G) {
    armed = true;
  }
  // Touch: the finger's position while it's down; on release, a tap (short, stayed put) where it
  // started or a swipe the way it went; and turns while rubbing back and forth (cleaning, petting,
  // the SHAKE game). A rub is neither a tap nor a swipe.
  static bool tWas = false;
  static int16_t sx = 0, sy = 0, lx = 0, ly = 0, ex = 0;
  static int8_t sdir = 0;
  static uint32_t t0 = 0;
  static int turns = 0;
  if (m.tDown) {
    if (!tWas) { sx = lx = ex = m.tx; sy = ly = m.ty; t0 = now; sdir = 0; turns = 0; }
    in.touching = true;
    in.cx = m.tx;
    in.cy = m.ty;
    lx = m.tx;
    ly = m.ty;
    // ex is the far end of the current stroke; coming back 10 px from it is a turn
    if (sdir == 0) {
      if (abs(m.tx - ex) >= 10) { sdir = m.tx > ex ? 1 : -1; ex = m.tx; }
    } else if ((sdir > 0 && m.tx > ex) || (sdir < 0 && m.tx < ex)) {
      ex = m.tx;
    } else if (abs(m.tx - ex) >= 10) {
      sdir = -sdir;
      ex = m.tx;
      turns++;
      in.scrubs++;
    }
  } else if (tWas) {
    int dx = lx - sx, dy = ly - sy;
    if (turns >= 2) {
      // a rub: nothing on release
    } else if (abs(dx) >= SWIPE_PX || abs(dy) >= SWIPE_PX) {
      in.swipe = abs(dx) >= abs(dy) ? (dx < 0 ? 'L' : 'R') : (dy < 0 ? 'U' : 'D');
    } else if (now - t0 < 600) {
      in.tap = true;
      in.tx = sx;
      in.ty = sy;
    }
  }
  tWas = m.tDown;
  anyInput = down || m.tDown || in.tap || in.swipe || in.scrubs || in.press || in.dbl || in.clear || in.tiltL || in.tiltR || in.jolt > 0.6f;
  return in;
}

// ---- webhook ---------------------------------------------------------------------------
uint32_t gLastHook = 0;
uint8_t gLastLogHead = 0;
void webhookPoll() {
  if (!gSettings.webhook[0] || gWorld.wifi != NET_ONLINE) return;
  uint32_t now = millis();
  bool event = gPet.logHead != gLastLogHead;
  if (!event && gLastHook && now - gLastHook < 15 * 60000UL) return;
  gLastLogHead = gPet.logHead;
  gLastHook = now;
  constexpr size_t N = 1600;
  char* buf = (char*)malloc(N);   // only while posting: the C6 has no RAM to keep it
  if (!buf) return;
  apiState(buf, N);
  netWebhook(buf);
  free(buf);
}

}  // namespace

// Outside the namespace above, so they replace api.cpp's weak defaults (inside it, they didn't:
// the app's LED flash and Settings > Test LED did nothing on any board).
bool hostHasLed() {
#if HAS_RGB_LED || defined(PIN_STATUS_LED)
  return true;
#else
  return false;
#endif
}
bool hostLedFlash(int n) {
  if (!hostHasLed()) return false;
  gLedPhaseMs = millis();
  gLedPhases = n * 2;
  return true;
}

// ---- host hooks (host.h, api.h) ----------------------------------------------------------
bool hostCountsSteps() { return gImuOk || gRtc.stepping; }

void hostSave() {
  if (!gDirty) gDirtyAt = millis();
  gDirty = true;
}
void hostApplySettings() {
  lcdSetFlip(gSettings.flip);
  hostSave();
}
void hostSettingsChanged(bool wifi) {
  hostApplySettings();
  if (!netHaveTz()) gWorld.tz = gSettings.tzManual;
  if (wifi) netReconnect();
}
void hostWifiSetup() { netSetupAp(); }
void hostWifiSync() { netSync(); }
void hostLinkScan(bool on) { linkScan(on); }
void hostLinkChallenge(uint32_t uid) { linkChallenge(uid, gPet); }
void hostLinkAnswer(bool accept) { linkAnswer(accept, gPet); }
bool hostLinkGift(uint32_t uid, uint8_t item) { return linkGift(uid, item, gPet); }
bool hostGiftConfirms() { return true; }   // link.cpp reports every gift through uiGiftDelivered
bool hostPhonePeer(uint32_t uid, const Fighter& f, uint8_t stage) { return linkPhonePeer(uid, f, stage); }
int hostCardCommand(const char* cmd, const char* arg, char* buf, size_t n) { return cardCommand(cmd, arg, buf, n); }
int hostCardStatus(char* line, size_t n) {
  uint32_t t = 0, fr = 0;
  if (!cardReady()) { snprintf(line, n, "CARD: NONE"); return 0; }
  cardInfo(t, fr);
  if (fr >= 10240) snprintf(line, n, "CARD %lu GB FREE", (unsigned long)(fr / 1024));
  else snprintf(line, n, "CARD %lu MB FREE", (unsigned long)fr);
  return 1;
}
bool hostCardMount() { return cardBegin(); }
bool hostCardBackupNow() { return cardBackupNow(); }
int hostCardBackups(char labels[][24], int max) {
  CardBackup* list = (CardBackup*)malloc(sizeof(CardBackup) * 6);
  if (!list) return 0;
  int n = cardBackups(list, max < 6 ? max : 6);
  for (int i = 0; i < n; i++) { strncpy(labels[i], list[i].label, 23); labels[i][23] = 0; }
  free(list);
  return n;
}
bool hostCardRestore(int i, const char** err) {
  CardBackup* list = (CardBackup*)malloc(sizeof(CardBackup) * 6);
  if (!list) { *err = "out of memory"; return false; }
  int n = cardBackups(list, 6);
  bool ok = false;
  if (i < 0 || i >= n) *err = "gone";
  else ok = cardRestore(list[i].rel, err);
  free(list);
  return ok;
}
bool hostPhoneAnswer(bool accept, uint32_t seed, const Fighter& f) { return linkPhoneAnswer(accept, seed, f); }
void hostSleepNow() { gSleepReq = true; }
void hostNewEgg() {
  petNew(gPet, gameNow(), gPet.generation + 1, esp_random());
  gPetEvolvedFrom = -1;
  gPetDied = false;
  hostSave();
}
uint32_t hostRandom() { return esp_random(); }
void hostPetReplaced() {
  gPetEvolvedFrom = -1;
  gPetDied = false;
  uiInit(&gPet);
  gLastLogHead = gPet.logHead;
  saveNow();
}
void hostSetTime(uint32_t t, int32_t tz) { netPhoneTime(t, tz); }
void hostSetWeather(int code, float tempC, bool isDay, const char* place) { netPhoneWeather(code, tempC, isDay, place); }
Pet& hostPet() { return gPet; }
int64_t hostRealNow() { return realNow(); }
void hostSaveNow() { saveNow(); }
const World& hostWorld() { return gWorld; }

// ---- setup / loop --------------------------------------------------------------------------
// The logo over the name, while everything else starts.
void bootSplash() {
  gfx::fill(gfx::hex(0x0b0718));
  const int h = 84, dy = (gfx::H - 172) / 2;   // centred on taller frames
  logo::draw((gfx::W - logo::width(h)) / 2, 18 + dy, h, gfx::hex(0x5af0ff));
  gfx::textCentered(gfx::W / 2, 122 + dy, "BYTELING", gfx::hex(0x5af0ff), 3);
}

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  Serial.setTxTimeoutMs(0);  // never stall on a USB host that isn't reading
#endif
#if BOARD_C6
  c6WakePinsOff();  // in case the last run slept and restarted (see c6WakePinsOff)
#endif
#if BOARD_AMOLED18
  boardWakePins();   // the pads the last sleep held: drivers below claim them again
#endif
  pinMode(PIN_BOOT, INPUT_PULLUP);
#if BOARD_AMOLED18
  boardBegin();   // I2C, expander (panel left off), PMU (the battery reading below needs it)
#endif
#ifdef PIN_STATUS_LED
  pinMode(PIN_STATUS_LED, OUTPUT);
  // Weakest drive: plenty with a series resistor, and it holds the current down if there isn't
  // one (not a hard limit, the pin just has more resistance at this setting).
  gpio_set_drive_capability((gpio_num_t)PIN_STATUS_LED, GPIO_DRIVE_CAP_0);
  digitalWrite(PIN_STATUS_LED, LOW);
#endif
#ifdef PIN_LED_UNDRIVEN
  pinMode(PIN_LED_UNDRIVEN, INPUT);  // no pulls either, so no faint glow
#endif
  bool timer = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
  gWorld.weatherCode = -1;  // no weather effects until there's a fresh report
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) gRtc.magic = 0;  // power-on: RTC memory is junk
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && gRtc.reboot) timer = false;  // c6Reboot(): a normal start
  gRtc.reboot = 0;
  Serial.printf("byteling: reset %d, wake cause %d%s\n", (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause(),
                timer ? " (timer)" : "");
  loadAll();
  gWorld.tz = gRtc.tz;
  if (timer) timerWake();
  {  // too flat to run: back to sleep before the screen and radios load the battery
    float v = readBatteryV();
    if (v > 2.5f && v < LOW_BATT_V) {
      Serial.printf("byteling: battery at %.2f V, too low to start; charge it\n", v);
      petPause();
      imuStepsOff();
      saveNow();
#if BOARD_C6
      gRtc.stepping = 0;
      gImuOk = imuBegin();
      gRtc.wom = gImuOk && imuWakeOnMotion(WAKE_MOTION_MG);
      gImuOk = gRtc.wom;
#endif
      deepSleep(false);
    }
  }
  petResume();   // charged again (or it never went flat)

  // Framebuffer: PSRAM on the S3, internal RAM on the C6 (lcd.cpp streams it through small
  // internal DMA buffers either way).
  gfx::fb = (uint16_t*)bigAlloc(gfx::W * gfx::H * 2);
  if (!gfx::fb) {
    for (;;) { Serial.println("byteling: no memory for the framebuffer (S3: build with PSRAM: OPI)"); setLed(40, 0, 0); delay(300); setLed(0, 0, 0); delay(300); }
  }
#if BOARD_AMOLED18
  boardDisplayOn();  // not before: a timer wake (above) never needs the panel
#endif
#ifdef CPU_IDLE_MHZ
  powerScalingBegin();
#endif
  lcdBegin(gSettings.flip);
#if HAS_SPEAKER
  audioBegin();
#endif
  bootSplash();
  lcdPush(gfx::fb);
  lcdBacklight(gSettings.bright);
  gBacklight = gSettings.bright;

  bool cardOk = cardBegin();
  bool offerRestore = gFreshPet && cardOk && cardFreshOffer();
  cardRelease();   // C6: give its RAM back before Wi-Fi and BLE start (it mounts again when used)
  if (!storeBegin()) Serial.println("byteling: no sprite storage (S3: app3M_fat9M_16MB scheme; C6: partitions.csv); custom sprites off");

  if (gRtc.stepping) stepsPoll();   // walked while it slept (imuBegin resets the count)
  gImuOk = imuBegin();
  gRtc.stepping = 0;
  gRtc.stepsSeen = 0;
  if (gImuOk && !imuPedometer()) Serial.println("imu: pedometer didn't start; no step counting");
  gTouchOk = touchBegin();
  uiSetTouch(gTouchOk);
  if (gImuOk) {
    float a[3], g[3];
    if (imuRead(a, g)) Serial.printf("imu: raw gravity %+.2f %+.2f %+.2f g (flat, screen up)\n", a[0], a[1], a[2]);
  }
  if (gImuOk || gTouchOk) xTaskCreatePinnedToCore(imuTask, "imu", 3072, nullptr, 3, &gImuTask, 0);

  memset(&gWorld, 0, sizeof gWorld);
  gWorld.weatherCode = -1;
  gWorld.tz = gRtc.tz;
  gWorld.battPct = -1;
  netBegin();
  bool linkOk = linkBegin();
  webBegin();
  bool bleOk = bleBegin();
  uiInit(&gPet);
  if (offerRestore) uiOfferRestore();  // after a wipe: bring the pet back
  gLastLogHead = gPet.logHead;
  gLastInput = millis();
  Serial.printf("byteling %s (%s): IMU %s, touch %s, link %s, BLE %s, PSRAM free %u, internal free %u\n", FW_VERSION,
                BOARD_ID, gImuOk ? "ok" : "MISSING", gTouchOk ? "ok" : "none", linkOk ? "ok" : "off", bleOk ? "on" : "off",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void loop() {
  static uint32_t lastMs = millis(), lastBatt = 0;
  static bool wasCalling = false;
  uint32_t now = millis();
  float dt = (now - lastMs) / 1000.f;
  lastMs = now;

  netPoll(gWorld);
  gRtc.tz = gWorld.tz;
  clockUpdate(dt);
  gWorld.now = gameNow();
  gWorld.ble = bleConnected();
  static int16_t cal = gSettings.battCal;
  if (cal != gSettings.battCal) {  // recalibrated: rescale what's filtered so far, or it reads as a step
    float k = battCalGain(gSettings) / (1.f + cal / 10000.f);
    cal = gSettings.battCal;
    gauge.volts *= k;
    gauge.offset *= k;
    gauge.level = -1;
    gauge.update(gauge.volts, 0.f);
    gWorld.battPct = gauge.percent();
    gWorld.battV = gauge.volts;
  }
  if (now - lastBatt > 2000 || !lastBatt) {
    gauge.update(readBatteryV(), lastBatt ? (now - lastBatt) / 1000.f : 2.f);
    gWorld.battPct = gauge.percent();
    gWorld.battV = gauge.volts;
#if HAS_PMU
    gWorld.battCharging = pmuCharging();   // the charger says so: no need to guess from the voltage
    gOnUsb = pmuUsb();
#else
    gWorld.battCharging = gauge.charging;
#endif
    lastBatt = now;
  }
  linkPoll(gWorld, gPet);
  webPoll();
  blePoll();
  tickPet();
  {
    uint32_t n;
    bool fresh;
    portENTER_CRITICAL(&gMux);
    n = gImu.steps;
    fresh = gImu.stepsNew;
    gImu.stepsNew = false;
    portEXIT_CRITICAL(&gMux);
    if (fresh) stepsRead(n);
    applySteps();
  }
#if RADIO_ON_DEMAND
  // On USB it stays up (the web page reachable, as before); on the battery, only while it's used.
#if HAS_PMU
  bool usb = gOnUsb;
#else
  bool usb = gauge.charging || gauge.full;   // no USB sense on this board: the gauge's charge state
#endif
  netRadioWant(usb || linkWantsRadio() || webRecentlyUsed(120000) || uiWantsRadio());
#endif

  bool anyInput = false;
  Input in = readInput(now, anyInput);
  // Touch boards can give BOOT to the screen: a press turns it off or on, and BOOT does nothing
  // else (holding it for 3 s still puts it to sleep). Touch, tilt and shaking still work.
  bool bootToggle = false;
  if (gTouchOk && gSettings.bootScreen) {
    bootToggle = in.press || in.dbl || in.triple;
    in.press = in.dbl = in.triple = in.clear = false;
  }
#if HAS_PMU
  // The PWR button (through the PMU): a short press turns the screen off or on, whatever the
  // BOOT setting; a long one puts it to sleep.
  static uint32_t lastKeys = 0;
  if (now - lastKeys >= 100) {
    lastKeys = now;
    uint8_t k = pmuKeys();
    if (k & PMU_KEY_SHORT) { bootToggle = true; anyInput = true; }
    if (k & PMU_KEY_LONG) gSleepReq = true;   // even with the screen off
  }
#endif
  // Turned off with BOOT, only BOOT turns it back on: moving it, touching it, a call or a
  // challenge don't, and none of them count as use (so it still goes to sleep when idle).
  static bool manualOff = false, busyWas = false;
  if (manualOff && !gScreenOn && !bootToggle && !in.off) {
    anyInput = false;
    in = Input();
    in.ms = now;
  }
  if (anyInput) gLastInput = now;

  // Screen: off after SCREEN_OFF_S idle. A press (or a jolt) turns it back on and is
  // used up doing so. Something happening (a call, a challenge, a gift) turns it on too.
  bool calling = petCalling(gPet) && gPet.alive;
  bool busy = uiBusy();
  bool wake = !manualOff && ((calling && !wasCalling) || (busy && !gScreenOn) || (busy && !busyWas));
  wasCalling = calling;
  busyWas = busy;
  bool wasOn = gScreenOn;
  if (!gScreenOn) {
    if (anyInput && (bootToggle || in.press || in.dbl || in.clear || in.tap || in.jolt > 1.0f)) wake = true;
    in = Input();
    in.ms = now;
  }
  if (wake && !gScreenOn) {
    gScreenOn = true;
    gLastInput = now;
    if (manualOff) { gBacklight = gSettings.bright; manualOff = false; }  // the button: on at once
  }
  if (bootToggle && wasOn) {  // the button: off at once
    gScreenOn = false;
    manualOff = true;
    gBacklight = 0;
    in = Input();
    in.ms = now;
  }
  if (gScreenOn && now - gLastInput > SCREEN_OFF_S * 1000UL && !uiBusy()) gScreenOn = false;

  if (gScreenOn) {
    uiFrame(in, gWorld);
    lcdPush(gfx::fb);
  }
#ifdef CPU_IDLE_MHZ
  cpuForScreen(gScreenOn);
#endif
  float target = gScreenOn ? gSettings.bright : 0;
#ifdef DIM_AFTER_S
  // Left alone on the home screen it dims first (an AMOLED's draw follows its brightness), then
  // goes off at SCREEN_OFF_S. Any input brings it straight back.
  if (gScreenOn && now - gLastInput > DIM_AFTER_S * 1000UL && !uiBusy()) {
    float dim = gSettings.bright * DIM_PCT / 100.f;
    target = dim < 16 ? (gSettings.bright < 16 ? gSettings.bright : 16) : dim;
  }
  if (gScreenOn && target > gBacklight + 1 && now - gLastInput < 200) gBacklight = target;   // undim at once
#endif
  gBacklight += (target - gBacklight) * fminf(1.f, dt * 6.f);
  if (fabsf(target - gBacklight) < 1) gBacklight = target;
  lcdBacklight((uint8_t)gBacklight);

#if HAS_RGB_LED || defined(PIN_STATUS_LED)
  // LED: flashes asked for over the API, else a pulse (RGB) or a blip (one colour) while it calls.
  // Signed: a flash asked for during this pass (the Test LED row, the web API) starts after `now`,
  // and unsigned that difference wrapped round to ~49 days, which used every phase up at once.
  while (gLedPhases > 0 && (int32_t)(now - gLedPhaseMs) >= 150) { gLedPhases = gLedPhases - 1; gLedPhaseMs = gLedPhaseMs + 150; }
  static uint8_t lastLed = 255;
  uint8_t led = 0;
  if (gLedPhases > 0) led = gLedPhases % 2 == 0 ? 40 : 0;
#if HAS_RGB_LED
  else if (calling) led = (uint8_t)(10 + 30 * (0.5f + 0.5f * sinf(now / 400.f)));
#else
  else if (calling) led = now % 1500 < 120 ? 40 : 0;
#endif
  if (led != lastLed) { setLed(led, (uint8_t)(led * 0.45f), 0); lastLed = led; }
#endif

  webhookPoll();
  cardLoop(now, cardTick());
  if (gHistoryDirty && !gDirty) hostSave();
  if (gDirty && now - gDirtyAt > 2000) saveNow();

  // Deep sleep: held BOOT for 3 s, or idle long enough (not while someone uses the web
  // page or the phone app, or something is going on on screen).
  if (in.off && !uiBusy()) gSleepReq = true;
  // A menu or status page left open doesn't keep it awake: it's closed first. A phone that's
  // connected only counts while it's sending commands.
  bool quiet = gSettings.sleepMin && now - gLastInput > gSettings.sleepMin * 60000UL &&
               !webRecentlyUsed(120000) && !bleRecentlyUsed(600000);
  if (quiet && uiBusy()) uiLeaveIdle();
  bool idle = quiet && !uiBusy();
  if (gSleepReq || idle) powerOff(gSleepReq || manualOff);

  // A flat battery: sleep before the 3.3 V rail sags (the screen dims and flickers, and the chip
  // browns out and restarts). It wakes as usual and goes straight back to sleep until it's charged.
  static uint32_t lowSince = 0;
#if HAS_PMU
  bool onUsb = gauge.charging || gWorld.battCharging;
#else
  bool onUsb = gauge.charging;
#endif
  if (!onUsb && gauge.volts > 2.5f && gauge.volts < LOW_BATT_V) {
    if (!lowSince) lowSince = now | 1;
  } else {
    lowSince = 0;
  }
  if (lowSince && now - lowSince > 6000) {  // three readings in a row below the line
    Serial.printf("byteling: battery at %.2f V, sleeping until it's charged\n", gauge.volts);
    petPause();
    powerOff();
  }

  uint32_t spent = millis() - now;
  uint32_t frame = gScreenOn ? 33 : 100;
#ifdef IDLE_FRAME_MS
  // Nothing being touched or played: the pet idles at a lower frame rate (the UI runs on time, not
  // frames, so only smoothness changes).
  if (gScreenOn && now - gLastInput > 4000 && !uiBusy()) frame = IDLE_FRAME_MS;
#endif
  if (spent < frame) delay(frame - spent);
}
