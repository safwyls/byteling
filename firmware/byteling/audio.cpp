// Speaker: sound effects and music on boards with a codec and amplifier (the AMOLED-1.8's ES8311).
//
// The sounds aren't in the app: they're a separate image (tools/make_sounds.py) flashed into the
// second app slot, which Byteling doesn't use because it has no OTA updates. Without that image the
// game runs silent. A task on core 0 mixes up to three effects and one music track into the I2S
// stream at 16 kHz; with nothing to play for a moment it stops the clocks and the amplifier.
//
// Only this file's setup touches I2C (the codec), from setup(), so it never races the touch or PMU
// reads in the loop. After that the codec is left alone: volume is done in the mixer.
#include "config.h"
#if HAS_SPEAKER
#include <Arduino.h>
#include <Wire.h>
#include <string.h>
#include <driver/i2s_std.h>
#include <esp_partition.h>
#include "host.h"

namespace {

constexpr uint32_t RATE = 16000;
constexpr int FRAMES = 256;           // per mixer pass: 16 ms
constexpr int VOICES = 3;
constexpr uint32_t IDLE_MS = 300;     // silence this long and the clocks and amplifier go off
constexpr uint32_t MUSIC_HOLD_MS = 600;   // music stops this long after the game last asked for it

const char* const SND_NAMES[SND_COUNT] = {
    "move", "select", "back", "eat", "eat2", "refuse", "happy", "sad", "pet", "poop",
    "clean", "heal", "lightsoff", "lightson", "call", "gift", "shot", "hit", "trainhit",
    "miss", "shake", "win", "lose", "link", "hatch", "evolve", "death"};
const char* const MUS_NAMES[MUS_COUNT] = {"", "mus_home", "mus_game", "mus_battle"};

struct __attribute__((packed)) BlobHead {
  char magic[4];
  uint16_t version, count;
  uint32_t total, rate;
  uint8_t spare[16];
};
struct __attribute__((packed)) BlobEntry {
  char name[16];
  uint32_t offset, samples;
  uint8_t codec, loop;    // codec 0 = PCM16, 2 = mu-law
  int16_t first;
  uint32_t bytes;
};
static_assert(sizeof(BlobHead) == 32 && sizeof(BlobEntry) == 32, "matches tools/make_sounds.py");

struct Clip {
  const uint8_t* data = nullptr;
  uint32_t samples = 0;
  bool mulaw = false;
};

Clip sSnd[SND_COUNT];
Clip sMus[MUS_COUNT];
int16_t sMulaw[256];

struct Voice {
  const Clip* clip = nullptr;
  uint32_t pos = 0;
  uint32_t age = 0;
};

enum : uint8_t { CMD_SOUND, CMD_MUSIC, CMD_STOP };
struct Cmd {
  uint8_t kind, id;
};

i2s_chan_handle_t sTx = nullptr;
QueueHandle_t sQueue = nullptr;
bool sReady = false;
volatile uint32_t sMusicAsked = 0;   // millis() of the game's last hostMusic() with a track
uint8_t sMusicWant = MUS_NONE;       // loop side: last track asked for (to send changes only)

bool wr(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}
int rd(uint8_t reg) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((int)ES8311_ADDR, 1) != 1) return -1;
  return Wire.read();
}

// ES8311 as an I2S slave, MCLK from the pin at 256 x 16 kHz, DAC only. The sequence and the clock
// values (the 4.096 MHz / 16 kHz row of the coefficient table) are from Espressif's es8311 driver.
bool codecBegin() {
  if (!wr(0x00, 0x1F)) return false;   // reset
  delay(20);
  wr(0x00, 0x00);
  wr(0x00, 0x80);                      // power on, slave
  wr(0x01, 0x3F);                      // clocks on, MCLK from the pin
  int r = rd(0x06);
  wr(0x06, (uint8_t)(((r < 0 ? 0 : r) & 0xE0) | (4 - 1)));   // BCLK divider (unused as a slave)
  wr(0x02, 0x00);                      // pre-divide 1, multiply 1
  wr(0x03, 0x10);                      // ADC: single speed, OSR
  wr(0x04, 0x10);                      // DAC OSR
  wr(0x05, 0x00);                      // ADC and DAC dividers 1
  r = rd(0x07);
  wr(0x07, (uint8_t)((r < 0 ? 0 : r) & 0xC0));   // LRCK divider 256: high bits
  wr(0x08, 0xFF);                      // ...low bits
  r = rd(0x00);
  wr(0x00, (uint8_t)((r < 0 ? 0x80 : r) & 0xBF));   // slave mode
  wr(0x09, 0x0C);                      // DAC in: I2S, 16-bit
  wr(0x0A, 0x0C);                      // ADC out: I2S, 16-bit
  wr(0x0D, 0x01);                      // analog power up
  wr(0x0E, 0x02);                      // PGA and ADC modulator
  wr(0x12, 0x00);                      // DAC power up
  wr(0x13, 0x10);                      // output to the line driver
  wr(0x1C, 0x6A);                      // ADC equaliser bypass, DC offset cancel
  wr(0x37, 0x08);                      // DAC equaliser bypass
  wr(0x32, 0xBF);                      // DAC volume 0 dB; the mixer does the rest
  r = rd(0x31);
  wr(0x31, (uint8_t)((r < 0 ? 0 : r) & 0x9F));   // unmute
  return true;
}

void mulawTable() {
  for (int i = 0; i < 256; i++) {
    uint8_t u = (uint8_t)~i;
    int t = ((u & 0x0F) << 3) + 0x84;
    t <<= (u & 0x70) >> 4;
    sMulaw[i] = (int16_t)((u & 0x80) ? (0x84 - t) : (t - 0x84));
  }
}

// The sounds image in the ota_1 slot, mapped into the address space.
bool loadSounds() {
  const esp_partition_t* p =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
  if (!p) { Serial.println("audio: no second app slot (partition table?)"); return false; }
  BlobHead h;
  if (esp_partition_read(p, 0, &h, sizeof h) != ESP_OK || memcmp(h.magic, "BYSN", 4) || h.version != 1 ||
      h.rate != RATE || h.total > p->size || h.count == 0) {
    Serial.printf("audio: no sounds image at 0x%lx (flash byteling-amoled18-sounds.bin there)\n",
                  (unsigned long)p->address);
    return false;
  }
  const void* base;
  esp_partition_mmap_handle_t mh;
  if (esp_partition_mmap(p, 0, h.total, ESP_PARTITION_MMAP_DATA, &base, &mh) != ESP_OK) {
    Serial.println("audio: can't map the sounds image");
    return false;
  }
  const uint8_t* b = (const uint8_t*)base;
  const BlobEntry* e = (const BlobEntry*)(b + sizeof(BlobHead));
  int found = 0;
  for (int i = 0; i < h.count; i++) {
    char name[17];
    memcpy(name, e[i].name, 16);
    name[16] = 0;
    uint32_t need = e[i].codec == 2 ? e[i].samples : e[i].samples * 2;
    if (e[i].offset + need > h.total || (e[i].codec != 0 && e[i].codec != 2)) continue;
    Clip c;
    c.data = b + e[i].offset;
    c.samples = e[i].samples;
    c.mulaw = e[i].codec == 2;
    for (int s = 0; s < SND_COUNT; s++)
      if (!strcmp(name, SND_NAMES[s])) { sSnd[s] = c; found++; }
    for (int m = 1; m < MUS_COUNT; m++)
      if (!strcmp(name, MUS_NAMES[m])) { sMus[m] = c; found++; }
  }
  Serial.printf("audio: %d of %d sounds, %lu KB\n", found, (int)SND_COUNT + MUS_COUNT - 1,
                (unsigned long)(h.total / 1024));
  return found > 0;
}

bool i2sBegin() {
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  cc.dma_desc_num = 4;
  cc.dma_frame_num = FRAMES;
  cc.auto_clear = true;   // an underrun plays silence, not the last buffer again
  if (i2s_new_channel(&cc, &sTx, nullptr) != ESP_OK) return false;
  i2s_std_config_t sc = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {
          .mclk = (gpio_num_t)PIN_I2S_MCK,
          .bclk = (gpio_num_t)PIN_I2S_BCK,
          .ws = (gpio_num_t)PIN_I2S_WS,
          .dout = (gpio_num_t)PIN_I2S_DO,
          .din = I2S_GPIO_UNUSED,
          .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
      },
  };
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  return i2s_channel_init_std_mode(sTx, &sc) == ESP_OK;
}

// Master volume from Settings > Sound (Q8): off, quiet, medium, loud. About 9 dB between steps.
int masterGain() {
  switch (gSettings.sound) {
    case 0: return 0;
    case 1: return 40;    // ~0.16, -16 dB
    case 2: return 115;   // ~0.45, -7 dB
    default: return 256;
  }
}

void mixerTask(void*) {
  static int16_t out[FRAMES * 2];
  int32_t acc[FRAMES];
  Voice v[VOICES];
  Voice mus;
  uint8_t musId = MUS_NONE;
  uint32_t ticket = 0;
  bool running = false;
  uint32_t quietSince = millis();
  int musFade = 0;   // Q8 gain ramp for music starts and stops

  for (;;) {
    // Commands: wait for one while everything's off, otherwise just take what's there.
    Cmd c;
    TickType_t wait = running ? 0 : portMAX_DELAY;
    while (xQueueReceive(sQueue, &c, wait) == pdTRUE) {
      wait = 0;
      if (c.kind == CMD_SOUND && c.id < SND_COUNT && sSnd[c.id].data) {
        int slot = 0;
        for (int i = 0; i < VOICES; i++) {   // a free voice, else the oldest
          if (!v[i].clip) { slot = i; break; }
          if (v[i].age < v[slot].age) slot = i;
        }
        v[slot].clip = &sSnd[c.id];
        v[slot].pos = 0;
        v[slot].age = ++ticket;
      } else if (c.kind == CMD_MUSIC && c.id < MUS_COUNT && c.id != musId) {
        musId = c.id;
        mus.clip = (musId != MUS_NONE && sMus[musId].data) ? &sMus[musId] : nullptr;
        mus.pos = 0;
        musFade = 0;
      } else if (c.kind == CMD_STOP) {
        for (Voice& x : v) x.clip = nullptr;
        mus.clip = nullptr;
        musId = MUS_NONE;
      }
    }
    // The game stopped asking for music (screen off, sleep, a quiet scene): let it go.
    if (mus.clip && millis() - sMusicAsked > MUSIC_HOLD_MS) { mus.clip = nullptr; musId = MUS_NONE; }

    int master = masterGain();
    bool any = master > 0 && (mus.clip || v[0].clip || v[1].clip || v[2].clip);
    if (!any) {
      for (Voice& x : v) x.clip = nullptr;
      if (running && millis() - quietSince > IDLE_MS) {
        digitalWrite(PIN_SPK_EN, LOW);
        delay(5);
        i2s_channel_disable(sTx);
        running = false;
        continue;
      }
    } else {
      quietSince = millis();
      if (!running) {   // clocks first, a little silence, then the amplifier (no click)
        i2s_channel_enable(sTx);
        memset(out, 0, sizeof out);
        size_t n;
        for (int i = 0; i < 2; i++) i2s_channel_write(sTx, out, sizeof out, &n, portMAX_DELAY);
        digitalWrite(PIN_SPK_EN, HIGH);
        running = true;
      }
    }
    if (!running) continue;

    memset(acc, 0, sizeof acc);
    for (Voice& x : v) {
      if (!x.clip) continue;
      const int16_t* s = (const int16_t*)x.clip->data;
      uint32_t left = x.clip->samples - x.pos;
      int n = left < (uint32_t)FRAMES ? (int)left : FRAMES;
      for (int i = 0; i < n; i++) acc[i] += s[x.pos + i];
      x.pos += n;
      if (x.pos >= x.clip->samples) x.clip = nullptr;
    }
    if (mus.clip) {   // mu-law, looped, under the effects (about 0.6 of them) with a short fade in
      const uint8_t* s = mus.clip->data;
      for (int i = 0; i < FRAMES; i++) {
        if (musFade < 256) musFade++;
        acc[i] += (sMulaw[s[mus.pos]] * 154 / 256) * musFade / 256;
        if (++mus.pos >= mus.clip->samples) mus.pos = 0;
      }
    }
    for (int i = 0; i < FRAMES; i++) {
      int32_t s = acc[i] * master / 256;
      s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
      out[2 * i] = out[2 * i + 1] = (int16_t)s;
    }
    size_t n;
    i2s_channel_write(sTx, out, sizeof out, &n, portMAX_DELAY);   // paces the loop
  }
}

}  // namespace

void audioBegin() {
  pinMode(PIN_SPK_EN, OUTPUT);
  digitalWrite(PIN_SPK_EN, LOW);
  mulawTable();
  if (!loadSounds()) return;
  if (!i2sBegin()) { Serial.println("audio: I2S setup failed"); return; }
  i2s_channel_enable(sTx);   // the codec wants MCLK running while it's set up
  bool ok = codecBegin();
  i2s_channel_disable(sTx);
  if (!ok) { Serial.println("audio: no ES8311 on I2C"); return; }
  sQueue = xQueueCreate(8, sizeof(Cmd));
  if (!sQueue) return;
  if (xTaskCreatePinnedToCore(mixerTask, "audio", 3072, nullptr, 5, nullptr, 0) != pdPASS) return;
  sReady = true;
}

// Before deep sleep: amplifier off now (the task is frozen with the rest of the chip).
void audioOff() {
  if (sReady) { Cmd c{CMD_STOP, 0}; xQueueSend(sQueue, &c, 0); }
  digitalWrite(PIN_SPK_EN, LOW);
}

void hostSound(uint8_t id) {
  if (!sReady || !gSettings.sound || id >= SND_COUNT) return;
  Cmd c{CMD_SOUND, id};
  xQueueSend(sQueue, &c, 0);   // a full queue drops it: better than stalling the frame
}

void hostMusic(uint8_t id) {
  if (!sReady || id >= MUS_COUNT) return;
  if (id != MUS_NONE) sMusicAsked = millis();
  if (id != sMusicWant) {
    Cmd c{CMD_MUSIC, id};
    if (xQueueSend(sQueue, &c, 0) == pdTRUE) sMusicWant = id;
  }
}

// Only once the sounds are there: without the image the Sound settings would do nothing.
bool hostHasSpeaker() { return sReady; }
#endif
