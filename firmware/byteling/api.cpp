#include "api.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "config.h"
#ifndef BOARD_ID
#define BOARD_ID "esp32-lcd"
#endif
#include "sprites.h"
#include "battle.h"
#include "ui.h"

namespace {

struct Out {
  char* p;
  size_t n, len = 0;
  Out(char* p_, size_t n_) : p(p_), n(n_) {}
  void add(const char* fmt, ...) {
    if (len >= n) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(p + len, n - len, fmt, ap);
    va_end(ap);
    if (k > 0) len = len + k < n ? len + k : n - 1;
  }
  // A JSON string, escaped.
  void str(const char* s) {
    add("\"");
    for (; *s && len + 8 < n; s++) {
      unsigned char c = *s;
      if (c == '"' || c == '\\') add("\\%c", c);
      else if (c < 0x20) add("\\u%04x", c);
      else add("%c", c);
    }
    add("\"");
  }
};

const char* ACT_ERR[] = {"ok", "refused", "asleep", "not_needed", "overfed", "dead", "no_energy", "sick"};

bool parseBool(const char* v, uint8_t& out) {
  if (!strcmp(v, "1") || !strcmp(v, "on") || !strcmp(v, "true")) { out = 1; return true; }
  if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false")) { out = 0; return true; }
  return false;
}

bool parseInt(const char* v, long lo, long hi, long& out) {
  char* end;
  long x = strtol(v, &end, 10);
  if (end == v || *end || x < lo || x > hi) return false;
  out = x;
  return true;
}

bool parseFloat(const char* v, float lo, float hi, float& out) {
  char* end;
  float x = strtof(v, &end);
  if (end == v || *end || !(x >= lo && x <= hi)) return false;
  out = x;
  return true;
}

void copyStr(char* dst, size_t n, const char* v) {
  strncpy(dst, v, n - 1);
  dst[n - 1] = 0;
}

Pet gStage;            // incoming pet record from the phone
bool gStageUsed = false;

}  // namespace

uint32_t apiCrc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t apiB64Encode(const uint8_t* in, size_t n, char* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    if (o + 4 >= cap) break;
    out[o++] = B64[v >> 18 & 63];
    out[o++] = B64[v >> 12 & 63];
    out[o++] = i + 1 < n ? B64[v >> 6 & 63] : '=';
    out[o++] = i + 2 < n ? B64[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

int apiB64Decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (; *in && *in != '='; in++) {
    const char* p = strchr(B64, *in);
    if (!p || !*in) return -1;
    acc = acc << 6 | (uint32_t)(p - B64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return -1;
      out[o++] = (uint8_t)(acc >> bits);
    }
  }
  return (int)o;
}

const char* apiEventName(uint8_t t) {
  static const char* N[] = {"none",    "new_egg", "hatch",  "evolve",  "win",      "loss",       "mistake",   "sick",
                            "injured", "healed",  "death",  "gift_in", "gift_out", "train_ok", "train_fail"};
  return t < sizeof N / sizeof N[0] ? N[t] : "?";
}

int apiState(char* buf, size_t n) {
  const Pet& p = hostPet();
  const World& w = hostWorld();
  const Species& s = petSpecies(p);
  Out o{buf, n};
  o.add("{\"fw\":\"%s\",\"board\":\"%s\",\"led\":%s,\"name\":", FW_VERSION, BOARD_ID, hostHasLed() ? "true" : "false");
  o.str(gSettings.nick[0] ? gSettings.nick : s.name);
  o.add(",\"species\":\"%s\",\"speciesId\":%u,\"speciesName\":", s.sheet, p.species);
  o.str(s.name);
  o.add(",\"stage\":\"%s\",\"alive\":%d,\"death\":%d,\"generation\":%u", stageName(s.stage), p.alive, p.death,
        p.generation);
  o.add(",\"ageMin\":%lu,\"stageMin\":%lu,\"born\":%lu,\"weight\":%u", (unsigned long)p.ageMin,
        (unsigned long)p.stageMin, (unsigned long)p.born, p.weight);
  o.add(",\"hunger\":%u,\"strength\":%u,\"effort\":%d,\"energy\":%u,\"poop\":%u,\"sick\":%u,\"injured\":%u", p.hunger,
        p.strength, petEffort(p), p.energy, p.poop, p.sick, p.injured);
  o.add(",\"asleep\":%u,\"lights\":%u,\"calling\":%d,\"mistakes\":%u,\"overfeed\":%u", p.asleep, p.lightsOn,
        petCalling(p) ? 1 : 0, p.mistakes, p.overfeed);
  o.add(",\"trainings\":%u,\"battles\":%u,\"wins\":%u,\"totalBattles\":%u,\"totalWins\":%u,\"power\":%d", p.trainings,
        p.battles, p.wins, p.totalBattles, p.totalWins, petPower(p));
  o.add(",\"treats\":%u,\"pills\":%u,\"energyTreats\":%u", p.items[ITEM_TREAT], p.items[ITEM_PILL], p.energyTreats);
  // Walking: whether it counts here, points earned today of the day's allowance, steps toward the next.
  o.add(",\"steps\":{\"on\":%d,\"earned\":%u,\"cap\":%u,\"count\":%u,\"per\":%u}", stepsActive() ? 1 : 0,
        p.stepEnergy, petStepCap(p), p.stepCount, STEPS_PER_ENERGY);
  long next = s.evolveMin ? (long)s.evolveMin - (long)p.stageMin : -1;
  o.add(",\"evolveInMin\":%ld", next < 0 && s.evolveMin ? 0L : next);
  o.add(",\"time\":%lu,\"tz\":%ld,\"timeOk\":%d,\"speed\":%u", (unsigned long)w.now, (long)w.tz, w.timeOk ? 1 : 0,
        gSettings.speed);
  o.add(",\"weather\":{\"code\":%d,\"temp\":%.1f,\"tempf\":%u,\"day\":%d,\"place\":", w.weatherCode, w.tempC,
        gSettings.tempF, w.isDay ? 1 : 0);
  o.str(w.place);
  o.add("},\"wifi\":%u,\"ip\":\"%s\",\"wifiErr\":", w.wifi, w.ip);
  o.str(w.netErr);
  o.add(",\"batt\":%d,\"charging\":%d,\"busy\":%d}", w.battPct, w.battCharging ? 1 : 0, uiBusy() ? 1 : 0);
  return (int)o.len;
}

int apiLog(char* buf, size_t n) {
  const Pet& p = hostPet();
  Out o{buf, n};
  o.add("[");
  for (int i = 0;; i++) {
    const Event* e = petLogAt(p, i);
    if (!e) break;
    o.add("%s{\"t\":%lu,\"type\":\"%s\",\"a\":%u,\"b\":%u}", i ? "," : "", (unsigned long)e->t, apiEventName(e->type),
          e->a, e->b);
  }
  o.add("]");
  return (int)o.len;
}

int apiSettings(char* buf, size_t n) {
  const Settings& s = gSettings;
  Out o{buf, n};
  o.add("{\"nick\":");
  o.str(s.nick);
  o.add(",\"speed\":%u,\"sleep\":%u,\"bright\":%u,\"flip\":%u,\"mortal\":%u,\"weatherfx\":%u,\"tz\":%ld", s.speed,
        s.sleepMin, s.bright, s.flip, s.mortal, s.weatherFx, (long)s.tzManual);
  o.add(",\"lat\":%.4f,\"lon\":%.4f,\"ssid\":", s.lat, s.lon);
  o.str(s.ssid);
  o.add(",\"lora\":%u,\"sound\":%u,\"tempf\":%u,\"difficulty\":\"%s\",\"battcal\":%.2f", s.loraBand, s.sound,
        s.tempF, difficultyName(s.difficulty), s.battCal / 100.f);
  o.add(",\"music\":%u,\"speaker\":%s", s.music, hostHasSpeaker() ? "true" : "false");
  o.add(",\"steps\":%u,\"canSteps\":%d", s.stepsOff ? 0 : 1, hostCountsSteps() ? 1 : 0);
  o.add(",\"havePass\":%d,\"webhook\":", s.pass[0] ? 1 : 0);
  o.str(s.webhook);
  o.add("}");
  return (int)o.len;
}

bool apiSet(const char* k, const char* v, bool& wifi) {
  Settings& s = gSettings;
  long x;
  float f;
  uint8_t b;
  if (!strcmp(k, "nick")) {
    char clean[sizeof s.nick];
    size_t j = 0;
    for (const char* c = v; *c && j + 1 < sizeof clean; c++)  // the screen font has A-Z, 0-9 and a few marks
      if (*c >= 32 && *c < 127) clean[j++] = (char)toupper((unsigned char)*c);
    clean[j] = 0;
    copyStr(s.nick, sizeof s.nick, clean);
  } else if (!strcmp(k, "speed")) {
    if (!parseInt(v, 1, 60, x) || (x != 1 && x != 10 && x != 60)) return false;
    s.speed = (uint8_t)x;
  } else if (!strcmp(k, "sleep")) {
    if (!parseInt(v, 0, 240, x)) return false;
    s.sleepMin = (uint8_t)x;
  } else if (!strcmp(k, "bright")) {
    if (!parseInt(v, 20, 255, x)) return false;
    s.bright = (uint8_t)x;
  } else if (!strcmp(k, "flip")) {
    if (!parseBool(v, b)) return false;
    s.flip = b;
  } else if (!strcmp(k, "mortal")) {
    if (!parseBool(v, b)) return false;
    s.mortal = b;
  } else if (!strcmp(k, "weatherfx")) {
    if (!parseBool(v, b)) return false;
    s.weatherFx = b;
  } else if (!strcmp(k, "tz")) {
    if (!parseInt(v, -12 * 3600, 14 * 3600, x)) return false;
    s.tzManual = (int32_t)x;
  } else if (!strcmp(k, "lat")) {
    if (!parseFloat(v, -90, 90, f)) return false;
    s.lat = f;
  } else if (!strcmp(k, "lon")) {
    if (!parseFloat(v, -180, 180, f)) return false;
    s.lon = f;
  } else if (!strcmp(k, "webhook")) {
    if (*v && strncmp(v, "http://", 7) && strncmp(v, "https://", 8)) return false;
    if (strlen(v) >= sizeof s.webhook) return false;
    copyStr(s.webhook, sizeof s.webhook, v);
  } else if (!strcmp(k, "lora")) {
    if (!parseInt(v, 0, 1, x)) return false;
    s.loraBand = (uint8_t)x;
  } else if (!strcmp(k, "difficulty")) {  // easy / normal / hard (or 0 normal, 1 easy, 2 hard)
    int d = -1;
    for (int i = 0; i < DIFF_COUNT; i++)
      if (!strcasecmp(v, difficultyName(i))) d = i;
    if (d < 0 && parseInt(v, 0, DIFF_COUNT - 1, x)) d = (int)x;
    if (d < 0) return false;
    s.difficulty = (uint8_t)d;
  } else if (!strcmp(k, "battcal")) {  // battery reading correction in percent, -15..15 (0 = none)
    if (!parseFloat(v, -15, 15, f)) return false;
    s.battCal = (int16_t)lroundf(f * 100.f);
  } else if (!strcmp(k, "tempf")) {
    if (!parseBool(v, b)) return false;
    s.tempF = b;
  } else if (!strcmp(k, "steps")) {  // walking gives energy
    if (!parseBool(v, b)) return false;
    s.stepsOff = !b;
  } else if (!strcmp(k, "sound")) {   // 0 off, 1 on (speaker: quiet), 2 medium, 3 loud
    if (!parseInt(v, 0, 3, x)) {
      if (!parseBool(v, b)) return false;
      x = b;
    }
    s.sound = (uint8_t)x;
  } else if (!strcmp(k, "music")) {   // 0 off, 1 on, 2 battles only (true/false still work)
    if (!parseInt(v, 0, 2, x)) {
      if (!parseBool(v, b)) return false;
      x = b;
    }
    s.music = (uint8_t)x;
  } else if (!strcmp(k, "ssid")) {
    if (strlen(v) >= sizeof s.ssid) return false;
    copyStr(s.ssid, sizeof s.ssid, v);
    wifi = true;
  } else if (!strcmp(k, "pass")) {
    if (strlen(v) >= sizeof s.pass) return false;
    copyStr(s.pass, sizeof s.pass, v);
    wifi = true;
  } else {
    return false;
  }
  return true;
}

__attribute__((weak)) bool hostLedFlash(int) { return false; }
__attribute__((weak)) int hostCardCommand(const char*, const char*, char*, size_t) { return -1; }
__attribute__((weak)) bool hostPhonePeer(uint32_t, const Fighter&, uint8_t) { return false; }
__attribute__((weak)) bool hostGiftConfirms() { return false; }
__attribute__((weak)) bool hostPhoneAnswer(bool, uint32_t, const Fighter&) { return false; }

// A fighter from a phone's numbers, clamped to what a real pet can have.
static Fighter fighterFrom(unsigned sp, unsigned st, unsigned ef, unsigned pw, const char* name) {
  Fighter f;
  memset(&f, 0, sizeof f);
  f.species = (uint8_t)sp;
  f.strength = (uint8_t)(st > 4 ? 4 : st);
  f.effort = (uint8_t)(ef > 4 ? 4 : ef);
  f.power = (uint16_t)(pw > 999 ? 999 : pw);
  strncpy(f.name, name && name[0] ? name : SPECIES[sp].name, sizeof f.name - 1);
  return f;
}
__attribute__((weak)) bool hostHasLed() { return false; }
__attribute__((weak)) void hostSound(uint8_t) {}
__attribute__((weak)) void hostMusic(uint8_t) {}
__attribute__((weak)) bool hostHasSpeaker() { return false; }
__attribute__((weak)) bool hostCountsSteps() { return false; }

int apiCommand(const char* line, char* buf, size_t n) {
  char cmd[16] = "", arg[240] = "";
  while (*line == ' ') line++;
  size_t i = 0;
  while (*line && *line != ' ' && i + 1 < sizeof cmd) cmd[i++] = *line++;
  cmd[i] = 0;
  while (*line == ' ') line++;
  copyStr(arg, sizeof arg, line);
  for (char* c = arg + strlen(arg); c > arg && (c[-1] == '\r' || c[-1] == '\n' || c[-1] == ' ');) *--c = 0;

  Out o{buf, n};
  if (!strcmp(cmd, "state")) return apiState(buf, n);
  if (!strcmp(cmd, "log")) return apiLog(buf, n);
  if (!strcmp(cmd, "settings")) return apiSettings(buf, n);
  if (!strcmp(cmd, "species")) {
    // The roster: sheet, name, stage and how each form is reached. It's longer than a reply can
    // hold, so it comes a page at a time: "species [from]", with "next" while there's more.
    long from = 0;
    if (*arg && !parseInt(arg, 0, SP_COUNT, from)) { o.add("{\"ok\":false,\"err\":\"from is 0-%d\"}", SP_COUNT); return (int)o.len; }
    o.add("{\"species\":[");
    int i = (int)from;
    for (; i < SP_COUNT; i++) {
      const char* how = evolveHow(i);
      size_t need = strlen(SPECIES[i].sheet) + strlen(SPECIES[i].name) + strlen(how) + 72;
      if (i > from && o.len + need + 16 >= n) break;   // keep room for "],"next":NN}"
      o.add("%s{\"sheet\":\"%s\",\"name\":\"%s\",\"stage\":\"%s\",\"how\":", i > from ? "," : "", SPECIES[i].sheet,
            SPECIES[i].name, stageName(SPECIES[i].stage));
      o.str(how);
      o.add("}");
    }
    o.add("]");
    if (i < SP_COUNT) o.add(",\"next\":%d", i);
    o.add("}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "led")) {  // led [n]: flash the status LED n times (1-20, default 3)
    long x = 3;
    if (*arg && !parseInt(arg, 1, 20, x)) { o.add("{\"ok\":false,\"err\":\"n is 1-20\"}"); return (int)o.len; }
    if (hostLedFlash((int)x)) o.add("{\"ok\":true}");
    else o.add("{\"ok\":false,\"err\":\"no led\"}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "ping")) { o.add("{\"ok\":true,\"fw\":\"%s\"}", FW_VERSION); return (int)o.len; }
  if (!strcmp(cmd, "act")) {
    for (int a = UA_MEAT; a < UA_COUNT; a++)
      if (!strcmp(arg, uiActName((UiAct)a))) {
        ActResult r = uiDo((UiAct)a);
        if (r == ACT_OK || r == ACT_OVERFED) o.add("{\"ok\":true,\"result\":\"%s\"}", ACT_ERR[r]);
        else o.add("{\"ok\":false,\"err\":\"%s\"}", ACT_ERR[r]);
        return (int)o.len;
      }
    o.add("{\"ok\":false,\"err\":\"unknown action\"}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "set")) {
    char key[16] = "";
    const char* v = arg;
    size_t j = 0;
    while (*v && *v != ' ' && j + 1 < sizeof key) key[j++] = *v++;
    key[j] = 0;
    if (*v == ' ') v++;
    bool wifi = false;
    if (!apiSet(key, v, wifi)) { o.add("{\"ok\":false,\"err\":\"bad setting\"}"); return (int)o.len; }
    hostSettingsChanged(wifi);
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "time")) {
    char* e;
    unsigned long t = strtoul(arg, &e, 10);
    long tz = strtol(e, &e, 10);
    if (t < 1700000000UL || tz < -12 * 3600 || tz > 14 * 3600) { o.add("{\"ok\":false,\"err\":\"bad time\"}"); return (int)o.len; }
    hostSetTime((uint32_t)t, (int32_t)tz);
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "weather")) {
    char* e;
    long code = strtol(arg, &e, 10);
    float t = strtof(e, &e);
    long day = strtol(e, &e, 10);
    while (*e == ' ') e++;
    if (e == arg || code < 0 || code > 99) { o.add("{\"ok\":false,\"err\":\"bad weather\"}"); return (int)o.len; }
    hostSetWeather((int)code, t, day != 0, e);
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "sync")) { hostWifiSync(); o.add("{\"ok\":true}"); return (int)o.len; }
  if (!strcmp(cmd, "setup")) { hostWifiSetup(); o.add("{\"ok\":true}"); return (int)o.len; }
  if (!strcmp(cmd, "newegg")) {
    if (strcmp(arg, "yes")) { o.add("{\"ok\":false,\"err\":\"send 'newegg yes'\"}"); return (int)o.len; }
    hostNewEgg();
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "petget")) {
    const Pet& p = hostPet();
    char b64[400];
    apiB64Encode((const uint8_t*)&p, sizeof p, b64, sizeof b64);
    o.add("{\"ok\":true,\"size\":%u,\"crc\":%lu,\"b64\":\"%s\"}", (unsigned)sizeof p,
          (unsigned long)apiCrc32((const uint8_t*)&p, sizeof p), b64);
    return (int)o.len;
  }
  if (!strcmp(cmd, "petput")) {
    char* end;
    long off = strtol(arg, &end, 10);
    if (end == arg || off < 0 || off >= (long)sizeof(Pet) || *end != ' ') { o.add("{\"ok\":false,\"err\":\"bad offset\"}"); return (int)o.len; }
    uint8_t buf[128];
    int n = apiB64Decode(end + 1, buf, sizeof buf);
    if (n <= 0 || off + n > (long)sizeof(Pet)) { o.add("{\"ok\":false,\"err\":\"bad data\"}"); return (int)o.len; }
    if (off == 0) memset(&gStage, 0, sizeof gStage);
    memcpy((uint8_t*)&gStage + off, buf, n);
    gStageUsed = true;
    o.add("{\"ok\":true,\"next\":%ld}", off + n);
    return (int)o.len;
  }
  if (!strcmp(cmd, "petcommit")) {
    unsigned long want = strtoul(arg, nullptr, 10);
    if (!gStageUsed) { o.add("{\"ok\":false,\"err\":\"nothing staged\"}"); return (int)o.len; }
    uint32_t crc = apiCrc32((const uint8_t*)&gStage, sizeof gStage);
    if (crc != want) { o.add("{\"ok\":false,\"err\":\"crc mismatch\"}"); return (int)o.len; }
    if (!petValid(gStage)) { o.add("{\"ok\":false,\"err\":\"not a valid pet\"}"); return (int)o.len; }
    Pet& p = hostPet();
    p = gStage;
    if (p.lastTick > hostWorld().now) p.lastTick = hostWorld().now;  // never in our future
    gStageUsed = false;
    hostPetReplaced();
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "duel")) {
    unsigned sp, st, ef, pw;
    unsigned long seed;
    char name[16] = "";
    if (sscanf(arg, "%u %u %u %u %lu %15[^\n]", &sp, &st, &ef, &pw, &seed, name) < 5 || sp >= SP_COUNT) {
      o.add("{\"ok\":false,\"err\":\"bad duel\"}");
      return (int)o.len;
    }
    const Pet& p = hostPet();
    if (!petCanBattle(p) || uiBusy()) {
      o.add("{\"ok\":false,\"err\":\"%s\"}", uiBusy() ? "busy" : !p.alive ? "dead" : p.asleep ? "asleep" :
            (p.sick || p.injured) ? "sick" : petSpecies(p).stage < ST_CHILD ? "too_young" : "no_energy");
      return (int)o.len;
    }
    Fighter opp = fighterFrom(sp, st, ef, pw, name);
    const char* me = gSettings.nick[0] ? gSettings.nick : petSpecies(p).name;
    o.add("{\"ok\":true,\"species\":%u,\"strength\":%u,\"effort\":%d,\"power\":%d,\"name\":", p.species, p.strength,
          petEffort(p), petPower(p));
    o.str(me);
    o.add("}");
    uiLinkBattle(opp, (uint32_t)seed, false);  // the phone is fighter A
    return (int)o.len;
  }
  if (!strcmp(cmd, "peer")) {  // peer <uid> <species> <strength> <effort> <power> <stage> [name]
    unsigned long uid;
    unsigned sp, st, ef, pw, stage;
    char name[16] = "";
    if (sscanf(arg, "%lu %u %u %u %u %u %15[^\n]", &uid, &sp, &st, &ef, &pw, &stage, name) < 6 || !uid ||
        sp >= SP_COUNT) {
      o.add("{\"ok\":false,\"err\":\"bad peer\"}");
      return (int)o.len;
    }
    bool ok = hostPhonePeer((uint32_t)uid, fighterFrom(sp, st, ef, pw, name), (uint8_t)stage);
    o.add(ok ? "{\"ok\":true}" : "{\"ok\":false,\"err\":\"no link\"}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "linkanswer")) {  // linkanswer <0|1> <seed> <species> <strength> <effort> <power> [name]
    unsigned a, sp, st, ef, pw;
    unsigned long seed;
    char name[16] = "";
    if (sscanf(arg, "%u %lu %u %u %u %u %15[^\n]", &a, &seed, &sp, &st, &ef, &pw, name) < 6 || sp >= SP_COUNT) {
      o.add("{\"ok\":false,\"err\":\"bad answer\"}");
      return (int)o.len;
    }
    bool ok = hostPhoneAnswer(a != 0, (uint32_t)seed, fighterFrom(sp, st, ef, pw, name));
    o.add(ok ? "{\"ok\":true}" : "{\"ok\":false,\"err\":\"no challenge\"}");
    return (int)o.len;
  }
  if (!strcmp(cmd, "gift")) {
    char what[8] = "", name[16] = "";
    int item = -1;
    if (sscanf(arg, "%7s %15[^\n]", what, name) < 1 || (item = itemFromName(what)) < 0) {
      o.add("{\"ok\":false,\"err\":\"bad gift\"}");
      return (int)o.len;
    }
    uiGiftReceived(name[0] ? name : "PHONE", (uint8_t)item);
    o.add("{\"ok\":true}");
    return (int)o.len;
  }
  int k = hostCardCommand(cmd, arg, buf, n);
  if (k >= 0) return k;
  o.add("{\"ok\":false,\"err\":\"unknown command\"}");
  return (int)o.len;
}
