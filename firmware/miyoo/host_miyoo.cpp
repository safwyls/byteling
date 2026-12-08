// The Miyoo Mini / Mini+ host for the Byteling game core: the same pet, rules, screens and
// sprites as the board and the phone, on a Linux handheld running Onion OS.
//
// No libraries beyond libc: the picture goes straight into /dev/fb0 (32-bit, mounted upside down,
// so it's drawn rotated 180 degrees, as Onion's own tools do) and the buttons come from
// /dev/input/event0. Built static, so it doesn't care which libraries the SD card's OS ships.
//
// Saves live next to the binary in data/ (pet.bin, settings.bin, hist.bin: the same files the
// Android app keeps, so a pet can move between the two by copying them).
//
// For testing on a PC (tools/run_miyoo_test.sh) the framebuffer and input paths can be a plain
// file and a pipe: BYTELING_FB, BYTELING_INPUT, BYTELING_SYS (a stand-in for /sys and /tmp).
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include "api.h"
#include "battle.h"
#include "config.h"
#include "gfx.h"
#include "history.h"
#include "host.h"
#include "logo.h"
#include "pet.h"
#include "sprites.h"
#include "ui.h"

namespace {

// ---- the pet ----
std::string gDir;
Pet gPet;
World gWorld;
uint16_t gFb[gfx::W * gfx::H];
bool gDirty = false;
int64_t gDirtyMs = 0, gNowMs = 0;
int64_t gOffset = 0;          // game clock - real clock (speed x10 / x60)
float gOffsetFrac = 0;
volatile sig_atomic_t gQuit = 0;

bool writeFile(const std::string& path, const void* data, size_t n) {
  std::string tmp = path + ".tmp";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(data, 1, n, f) == n;
  ok = (fflush(f) == 0) && ok;
  ok = (fsync(fileno(f)) == 0) && ok;   // an SD card pulled or a dead battery shouldn't eat the pet
  fclose(f);
  return ok && rename(tmp.c_str(), path.c_str()) == 0;
}

bool readFile(const std::string& path, void* data, size_t n) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  bool ok = fread(data, 1, n, f) == n;
  fclose(f);
  return ok;
}

void saveNow() {
  writeFile(gDir + "/pet.bin", &gPet, sizeof gPet);
  writeFile(gDir + "/settings.bin", &gSettings, sizeof gSettings);
  if (gHistoryDirty) { writeFile(gDir + "/hist.bin", &gHistory, sizeof gHistory); gHistoryDirty = false; }
  sync();
  gDirty = false;
}

int64_t monoMs() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Seconds east of UTC: the OS's zone if it has one (Onion sets TZ from its clock settings),
// else the pet's own setting.
int32_t tzNow(time_t t) {
  struct tm lt;
  localtime_r(&t, &lt);
  if (lt.tm_gmtoff) return (int32_t)lt.tm_gmtoff;
  return gSettings.tzManual;
}

uint32_t rnd() {
  uint32_t r = 0;
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) { if (read(fd, &r, sizeof r) != sizeof r) r = 0; close(fd); }
  return r ? r : (uint32_t)time(nullptr) * 2654435761u;
}

uint32_t gameNow(int64_t real) { return (uint32_t)(real + gOffset); }

Mods currentMods() {
  Mods m;
  m.mortal = gSettings.mortal;
  m.difficulty = gSettings.difficulty;
  return m;
}

void tick(int64_t real) {
  uint32_t now = gameNow(real);
  gWorld.now = now;
  if (gPet.lastTick > now) gPet.lastTick = now;
  if (now - gPet.lastTick >= 60) {
    if (petTick(gPet, now, gWorld.tz, currentMods())) gDirty = true;
  }
}

// ---- the device: files under /sys and /tmp (BYTELING_SYS prefixes them for tests) ----
std::string gSys;
std::string sys(const char* p) { return gSys + p; }

bool putFile(const std::string& path, const char* s) {
  int fd = open(path.c_str(), O_WRONLY);
  if (fd < 0) return false;
  bool ok = write(fd, s, strlen(s)) == (ssize_t)strlen(s);
  close(fd);
  return ok;
}

bool getFile(const std::string& path, char* buf, size_t n) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  ssize_t k = read(fd, buf, n - 1);
  close(fd);
  if (k <= 0) return false;
  buf[k] = 0;
  return true;
}

// The Mini+'s vibration motor (GPIO 48, active low), as Onion drives it.
void rumble(bool on) {
  static bool ready = false;
  if (!ready) {
    putFile(sys("/sys/class/gpio/export"), "48");
    putFile(sys("/sys/class/gpio/gpio48/direction"), "out");
    ready = true;
  }
  putFile(sys("/sys/class/gpio/gpio48/value"), on ? "0" : "1");
}

void buzz(int pulses) {
  for (int i = 0; i < pulses; i++) {
    rumble(true);
    usleep(140000);
    rumble(false);
    if (i + 1 < pulses) usleep(120000);
  }
}

// Backlight: PWM duty cycle, and GPIO 4 for the panel's power, as Onion does it.
const char* PWM = "/sys/devices/soc0/soc/1f003400.pwm/pwm/pwmchip0/pwm0/";
char gDuty[16] = "";
bool gScreenOn = true;

void screen(bool on) {
  if (on == gScreenOn) return;
  std::string duty = sys(PWM) + "duty_cycle";
  if (!on) {
    if (!getFile(duty, gDuty, sizeof gDuty)) gDuty[0] = 0;
    putFile(duty, "0");
    putFile(sys("/sys/class/gpio/export"), "4");
    putFile(sys("/sys/devices/gpiochip0/gpio/gpio4/direction"), "out");
    putFile(sys("/sys/devices/gpiochip0/gpio/gpio4/value"), "0");
  } else {
    putFile(sys("/sys/devices/gpiochip0/gpio/gpio4/value"), "1");
    putFile(sys(PWM) + "enable", "0");
    putFile(sys(PWM) + "enable", "1");
    if (gDuty[0] && strcmp(gDuty, "0\n") && strcmp(gDuty, "0")) putFile(duty, gDuty);
  }
  gScreenOn = on;
}

// Battery: Onion's batmon keeps the percentage in /tmp/percBat; the Mini+'s PMIC says whether
// it's charging (Onion asks /customer/app/axp_test, which prints JSON).
void readBattery() {
  char b[96];
  gWorld.battPct = getFile(sys("/tmp/percBat"), b, sizeof b) ? atoi(b) : -1;
  if (gWorld.battPct > 100) gWorld.battPct = 100;
  gWorld.battCharging = false;
  if (gSys.empty() && access("/customer/app/axp_test", X_OK) == 0) {
    if (FILE* p = popen("cd /customer/app/ && ./axp_test 2>/dev/null", "r")) {
      if (fgets(b, sizeof b, p)) {
        int chg = 0;
        if (sscanf(b, "{\"battery\":%*d, \"voltage\":%*d, \"charging\":%d}", &chg) == 1) gWorld.battCharging = chg != 0;
      }
      pclose(p);
    }
  }
}

// ---- framebuffer ----
struct Fb {
  int fd = -1;
  uint32_t* px = nullptr;
  size_t size = 0;
  int w = 640, h = 480, stride = 640, buffers = 1;
} fb;

bool fbOpen(const char* path) {
  fb.fd = open(path, O_RDWR);
  if (fb.fd < 0) { perror(path); return false; }
  fb_var_screeninfo v;
  fb_fix_screeninfo f;
  if (ioctl(fb.fd, FBIOGET_VSCREENINFO, &v) == 0 && ioctl(fb.fd, FBIOGET_FSCREENINFO, &f) == 0) {
    if (v.bits_per_pixel != 32) { fprintf(stderr, "fb: %u bpp, need 32\n", v.bits_per_pixel); return false; }
    fb.w = v.xres;
    fb.h = v.yres;
    fb.stride = f.line_length / 4;
    fb.buffers = v.yres_virtual / v.yres > 0 ? v.yres_virtual / v.yres : 1;
    fb.size = f.smem_len;
  } else {
    // A plain file standing in for the screen (tests): one 640x480 buffer.
    fb.size = (size_t)fb.w * fb.h * 4;
    if (ftruncate(fb.fd, fb.size) != 0) return false;
  }
  fb.px = (uint32_t*)mmap(nullptr, fb.size, PROT_READ | PROT_WRITE, MAP_SHARED, fb.fd, 0);
  if (fb.px == MAP_FAILED) { perror("fb mmap"); fb.px = nullptr; return false; }
  printf("fb: %dx%d, %d buffer(s)\n", fb.w, fb.h, fb.buffers);
  return true;
}

inline uint32_t argb(uint16_t c) {
  uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
  return (r << 19 | (r >> 2) << 16) | (g << 10 | (g >> 4) << 8) | (b << 3 | b >> 2);
}

// The whole 640x480 picture, built here and copied to the screen in one go.
uint32_t* gOut = nullptr;
uint16_t gStrip[gfx::W * gfx::H];   // a second canvas for the help line, drawn with the same font

void compose(bool help) {
  const int W = fb.w, H = fb.h;
  int s = W / gfx::W < H / gfx::H ? W / gfx::W : H / gfx::H;
  if (s < 1) s = 1;
  const int gw = gfx::W * s, gh = gfx::H * s;
  const int helpH = help ? 24 * s : 0;
  const int ox = (W - gw) / 2, oy = (H - gh - helpH) / 2;
  const uint32_t bg = argb(gfx::hex(0x0B0E14));
  for (int i = 0; i < W * H; i++) gOut[i] = bg;
  // a bezel, like the phone app's
  const uint32_t edge = argb(gfx::hex(0x2A3142));
  for (int x = ox - 4; x < ox + gw + 4; x++)
    for (int t = 1; t <= 2; t++) {
      if (oy - t - 2 >= 0) gOut[(oy - t - 2) * W + x] = edge;
      if (oy + gh + t + 1 < H) gOut[(oy + gh + t + 1) * W + x] = edge;
    }
  for (int y = oy - 4; y < oy + gh + 4; y++)
    for (int t = 1; t <= 2; t++) {
      if (y < 0 || y >= H) continue;
      if (ox - t - 2 >= 0) gOut[y * W + ox - t - 2] = edge;
      if (ox + gw + t + 1 < W) gOut[y * W + ox + gw + t + 1] = edge;
    }
  for (int y = 0; y < gfx::H; y++) {
    const uint16_t* src = gFb + y * gfx::W;
    for (int sy = 0; sy < s; sy++) {
      uint32_t* d = gOut + (oy + y * s + sy) * W + ox;
      for (int x = 0; x < gfx::W; x++) {
        uint32_t c = argb(src[x]);
        for (int sx = 0; sx < s; sx++) *d++ = c;
      }
    }
  }
  if (help) {
    uint16_t* keep = gfx::fb;
    gfx::fb = gStrip;
    gfx::fill(gfx::hex(0x0B0E14));
    gfx::textCentered(gfx::W / 2, 1, "+ MOVE   A SELECT   B BACK   X SHAKE", gfx::hex(0x6B7489), 1);
    gfx::textCentered(gfx::W / 2, 11, "SELECT: SCREEN OFF   MENU: SAVE AND QUIT", gfx::hex(0x4A5266), 1);
    gfx::fb = keep;
    const int hy = oy + gh + 6 * s;
    for (int y = 0; y < 19 && hy + y * s < H; y++)
      for (int sy = 0; sy < s && hy + y * s + sy < H; sy++) {
        uint32_t* d = gOut + (hy + y * s + sy) * W + ox;
        for (int x = 0; x < gfx::W; x++) {
          uint32_t c = argb(gStrip[y * gfx::W + x]);
          for (int sx = 0; sx < s; sx++) *d++ = c;
        }
      }
  }
}

// Onto the screen: every buffer (the system may be showing any of them), turned 180 degrees
// because the panel is mounted upside down. The pet's FLIP SCREEN setting undoes that, in case
// some revision of the device isn't.
void present() {
  const int W = fb.w, H = fb.h;
  const bool turn = !gSettings.flip;
  for (int b = 0; b < fb.buffers; b++) {
    uint32_t* base = fb.px + (size_t)b * fb.h * fb.stride;
    for (int y = 0; y < H; y++) {
      uint32_t* d = base + (size_t)y * fb.stride;
      if (turn) {
        const uint32_t* src = gOut + (H - 1 - y) * W + (W - 1);
        for (int x = 0; x < W; x++) *d++ = *src--;
      } else memcpy(d, gOut + y * W, (size_t)W * 4);
    }
  }
}

void splash() {
  uint16_t* keep = gfx::fb;
  gfx::fb = gFb;
  gfx::fill(gfx::hex(0x0B0E14));
  int h = 70;
  logo::draw(gfx::W / 2 - logo::width(h) / 2, 34, h, gfx::hex(0x7CE0B4));
  gfx::textCentered(gfx::W / 2, 124, "BYTELING", gfx::hex(0xE6EAF2), 2);
  gfx::fb = keep;
  compose(false);
  present();
}

// ---- buttons ----
#if defined(__arm__)
static_assert(sizeof(input_event) == 16, "the Miyoo's kernel sends 16-byte input events");
#endif
int gIn = -1;
// Tests: "frame code value" lines, delivered at those frames instead of reading the device.
struct Scripted { int frame, code, value; };
Scripted* gScript = nullptr;
int gScriptN = 0, gScriptAt = 0;

void loadScript(const char* path) {
  FILE* f = fopen(path, "r");
  if (!f) return;
  static Scripted buf[512];
  int fr, c, v;
  while (gScriptN < 512 && fscanf(f, "%d %d %d", &fr, &c, &v) == 3) buf[gScriptN++] = {fr, c, v};
  fclose(f);
  gScript = buf;
}

// The next key event for this frame, from the device or the test script.
bool nextEvent(int frame, input_event& ev) {
  if (gScript) {
    if (gScriptAt >= gScriptN || gScript[gScriptAt].frame > frame) return false;
    memset(&ev, 0, sizeof ev);
    ev.type = EV_KEY;
    ev.code = (uint16_t)gScript[gScriptAt].code;
    ev.value = gScript[gScriptAt].value;
    gScriptAt++;
    return true;
  }
  return gIn >= 0 && read(gIn, &ev, sizeof ev) == (ssize_t)sizeof ev;
}
struct Keys {
  bool aDown = false;
  int64_t aSince = 0;
  int64_t lastStep = 0;
};
Keys keys;

void onSignal(int) { gQuit = 1; }

void initPet(const char* dir) {
  gDir = dir;
  mkdir(gDir.c_str(), 0755);
  settingsDefaults(gSettings);
  if (FILE* f = fopen((gDir + "/settings.bin").c_str(), "rb")) {
    uint8_t raw[sizeof(Settings)];
    size_t n = fread(raw, 1, sizeof raw, f);
    fclose(f);
    settingsFromBytes(gSettings, raw, n);
  }
  gSettings.nick[sizeof gSettings.nick - 1] = 0;
  if (gSettings.speed != 1 && gSettings.speed != 10 && gSettings.speed != 60) gSettings.speed = 1;
  time_t t = time(nullptr);
  memset(&gWorld, 0, sizeof gWorld);
  gWorld.timeOk = t > 1700000000;   // the Mini+ keeps time; the original Mini has no clock
  gWorld.tz = tzNow(t);
  gWorld.weatherCode = -1;
  gWorld.wifi = NET_ONLINE;         // nothing to set up here: the UI shouldn't offer Wi-Fi setup
  strcpy(gWorld.ip, "NONE ON MIYOO");  // what the WiFi screen says (gWorld.host stays empty: no web page)
  readBattery();
  readFile(gDir + "/hist.bin", &gHistory, sizeof gHistory);
  if (!readFile(gDir + "/pet.bin", &gPet, sizeof gPet) || !petValid(gPet)) {
    petNew(gPet, (uint32_t)t, 1, rnd());
    gDirty = true;
  }
  historyAdopt(gPet);
  gfx::fb = gFb;
  uiInit(&gPet);
  tick(t);
}

}  // namespace

// ---- host.h / api.h ----
void hostSave() {
  if (!gDirty) gDirtyMs = gNowMs;
  gDirty = true;
}
void hostApplySettings() { hostSave(); }
void hostSettingsChanged(bool) { hostSave(); }
void hostWifiSetup() {}
void hostWifiSync() {}
void hostLinkScan(bool) {}
void hostLinkChallenge(uint32_t) {}
void hostLinkAnswer(bool) {}
bool hostLinkGift(uint32_t, uint8_t) { return false; }
void hostSleepNow() {}
void hostNewEgg() {
  petNew(gPet, gWorld.now, gPet.generation + 1, rnd());
  gPetEvolvedFrom = -1;
  gPetDied = false;
  saveNow();
}
uint32_t hostRandom() { return rnd(); }
Pet& hostPet() { return gPet; }
const World& hostWorld() { return gWorld; }
void hostSetTime(uint32_t, int32_t) {}
void hostSetWeather(int, float, bool, const char*) {}
void hostPetReplaced() {
  gPetEvolvedFrom = -1;
  gPetDied = false;
  uiInit(&gPet);
  saveNow();
}

bool sprFsLoad(const char* name, uint8_t** data, size_t* len) {
  std::string path = gDir + "/sprites/" + name + ".spr";
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n < 8 || n > 8 + 96 * 96 * 8 * 2) { fclose(f); return false; }
  uint8_t* buf = (uint8_t*)malloc(n);
  if (!buf) { fclose(f); return false; }
  bool ok = fread(buf, 1, n, f) == (size_t)n;
  fclose(f);
  if (!ok) { free(buf); return false; }
  *data = buf;
  *len = (size_t)n;
  return true;
}

int main(int argc, char** argv) {
  // data/ next to the binary (Onion starts apps from their own folder), or the first argument
  std::string dir;
  if (argc > 1) dir = argv[1];
  else {
    char exe[512];
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (k > 0) {
      exe[k] = 0;
      if (char* sl = strrchr(exe, '/')) *sl = 0;
      dir = std::string(exe) + "/data";
    } else dir = "data";
  }
  if (const char* s = getenv("BYTELING_SYS")) gSys = s;
  const char* fbPath = getenv("BYTELING_FB") ? getenv("BYTELING_FB") : "/dev/fb0";
  const char* inPath = getenv("BYTELING_INPUT") ? getenv("BYTELING_INPUT") : "/dev/input/event0";
  // Test runs: a fixed number of frames, a fixed clock, and the frames saved as they go.
  const int maxFrames = getenv("BYTELING_FRAMES") ? atoi(getenv("BYTELING_FRAMES")) : -1;
  const char* dumpDir = getenv("BYTELING_DUMP");
  const int64_t fakeStart = getenv("BYTELING_TIME") ? atoll(getenv("BYTELING_TIME")) : 0;

  signal(SIGTERM, onSignal);
  signal(SIGINT, onSignal);
  signal(SIGHUP, onSignal);

  if (!fbOpen(fbPath)) return 1;
  gOut = (uint32_t*)malloc((size_t)fb.w * fb.h * 4);
  if (!gOut) return 1;
  if (const char* sc = getenv("BYTELING_SCRIPT")) loadScript(sc);
  else {
    gIn = open(inPath, O_RDONLY | O_NONBLOCK);
    if (gIn < 0) perror(inPath);
  }

  // Keep Onion from putting the device to sleep while the pet is up: it manages its own screen
  // and buzzes when the pet calls. The power button still sleeps it as usual.
  if (gSys.empty()) { int f = open("/tmp/stay_awake", O_CREAT | O_WRONLY, 0644); if (f >= 0) close(f); }

  initPet(dir.c_str());
  printf("byteling: data in %s, species %d, gen %d\n", gDir.c_str(), gPet.species, gPet.generation);
  splash();
  if (maxFrames < 0) usleep(900000);

  int64_t start = monoMs(), lastFrame = 0, lastInput = start, lastBatt = start;
  int64_t simMs = 0;
  bool wasCalling = petCalling(gPet) && gPet.alive;
  const bool help = true;      // the button guide under the screen
  int frames = 0;

  while (!gQuit) {
    const int64_t ms = maxFrames >= 0 ? (simMs += 33) : monoMs();
    gNowMs = ms;
    const time_t now = fakeStart ? (time_t)(fakeStart + ms / 1000) : time(nullptr);

    Input in = {};
    bool any = false, menuQuit = false, screenToggle = false;
    {
      input_event ev;
      while (nextEvent(frames, ev)) {
        if (ev.type != EV_KEY) continue;
        const bool down = ev.value == 1, rep = ev.value == 2, up = ev.value == 0;
        if (down) any = true;
        switch (ev.code) {
          case KEY_LEFT: case KEY_UP: case KEY_RIGHT: case KEY_DOWN:
            // held: keep stepping, at a pace the menus can follow
            if (down || (rep && ms - keys.lastStep > 260)) {
              keys.lastStep = ms;
              if (ev.code == KEY_LEFT || ev.code == KEY_UP) in.tiltL = true; else in.tiltR = true;
            }
            break;
          case KEY_SPACE:   // A
          case KEY_ENTER:   // START
            if (down) { keys.aDown = true; keys.aSince = ms; }
            else if (up && keys.aDown) {
              keys.aDown = false;
              if (ms - keys.aSince >= 1000) in.clear = true; else in.press = true;
            }
            break;
          case KEY_LEFTCTRL: if (down) in.dbl = true; break;   // B
          case KEY_LEFTSHIFT: if (down) in.jolt = 3.f; break;  // X: shake
          case KEY_RIGHTCTRL: if (down) screenToggle = true; break;  // SELECT
          case KEY_ESC: if (up) menuQuit = true; break;              // MENU
          default: break;
        }
      }
    }
    if (menuQuit) break;
    if (any) lastInput = ms;

    // The screen: off after SCREEN_OFF_S idle (or SELECT); any button brings it back without
    // acting, like the board. A call turns it on and buzzes.
    const bool calling = petCalling(gPet) && gPet.alive;
    if (!gScreenOn) {
      if (any || (calling && !wasCalling)) {
        screen(true);
        lastInput = ms;
        if (calling && !wasCalling) buzz(2);
        in = Input{};
        keys.aDown = false;
      }
    } else if (screenToggle || (ms - lastInput > SCREEN_OFF_S * 1000LL && !uiBusy() && !keys.aDown)) {
      screen(false);
    } else if (calling && !wasCalling) {
      buzz(2);
    }
    wasCalling = calling;

    if (ms - lastBatt > 30000) { readBattery(); lastBatt = ms; }

    // game clock speed (x10 / x60 for testing in the pet's settings)
    float dt = lastFrame ? (ms - lastFrame) / 1000.f : 0;
    lastFrame = ms;
    if (gSettings.speed > 1) {
      gOffsetFrac += dt * (gSettings.speed - 1);
      int whole = (int)gOffsetFrac;
      gOffset += whole;
      gOffsetFrac -= whole;
    } else gOffset = 0;
    gWorld.tz = tzNow(now);
    if (!gWorld.timeOk && now > 1700000000) gWorld.timeOk = true;
    tick(now);

    in.hold = keys.aDown ? ((ms - keys.aSince) / 3000.f > 1 ? 1 : (ms - keys.aSince) / 3000.f) : 0;
    in.ms = (uint32_t)ms;
    uiFrame(in, gWorld);
    if (gScreenOn) {
      compose(help);
      present();
    }
    if (gHistoryDirty && !gDirty) hostSave();
    if (gDirty && ms - gDirtyMs > 2000) saveNow();

    if (dumpDir && (frames % 10 == 0)) {
      char p[512];
      snprintf(p, sizeof p, "%s/f%04d.raw", dumpDir, frames);
      if (FILE* f = fopen(p, "wb")) { fwrite(gOut, 4, (size_t)fb.w * fb.h, f); fclose(f); }
    }
    if (maxFrames >= 0 && ++frames >= maxFrames) break;
    if (maxFrames < 0) {
      // ~30 fps while the screen is on, a few frames a second while it's off
      int64_t spent = monoMs() - ms, want = gScreenOn ? 33 : 400;
      if (spent < want) usleep((useconds_t)(want - spent) * 1000);
    }
  }

  saveNow();
  screen(true);
  rumble(false);
  if (gSys.empty()) unlink("/tmp/stay_awake");
  // leave a clean screen behind for the menu
  memset(gOut, 0, (size_t)fb.w * fb.h * 4);
  present();
  printf("byteling: saved, bye\n");
  return 0;
}
