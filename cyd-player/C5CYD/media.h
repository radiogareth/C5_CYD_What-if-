// media.h - your own pictures, kept apart from the program: converter/make_media.py makes media.bin, which is flashed on its own at 0x280000
// (see partitions.csv). It can hold a start-up photo, a start-up video and one picture to transmit at each symbol rate. Without it the CYD
// simply starts, with only the test cards built in. GPL-3.0
#pragma once
#include "esp_partition.h"

struct MediaTs { char name[40]; uint32_t sr, at, len; };
struct MediaHead { char magic[8]; uint32_t size, photoAt, photoLen, fps, frames, indexAt, nTs; MediaTs ts[3]; };   // index: frames + 1 places of JPEGs
#define SPLASH_PHOTO_MS 5000
#define SPLASH_FADE_MS  800
#define SPLASH_BRIGHT   200
static const uint8_t *media;                                              // the whole of media.bin, or null
static const MediaHead *mediaHead() { return (const MediaHead *)media; }

static void mediaBegin() {
  const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  static MediaHead h; const void *map; esp_partition_mmap_handle_t mh;
  if (!p || esp_partition_read(p, 0, &h, sizeof h) || memcmp(h.magic, "C5MEDIA1", 8) || h.size > p->size) return;
  auto in = [&](uint32_t at, uint32_t len) { return at <= h.size && len <= h.size - at; };
  bool ok = in(h.photoAt, h.photoLen) && h.frames <= 2000 && h.fps >= 1 && h.fps <= 30 && !(h.indexAt & 3) && in(h.indexAt, (h.frames + 1) * 4) && h.nTs <= 3;
  for (uint32_t i = 0; ok && i < h.nTs; i++) ok = in(h.ts[i].at, h.ts[i].len) && memchr(h.ts[i].name, 0, sizeof h.ts[i].name);
  if (!ok || esp_partition_mmap(p, 0, h.size, ESP_PARTITION_MMAP_DATA, &map, &mh)) { Serial.println("media.bin cannot be used"); return; }
  media = (const uint8_t *)map;
  for (uint32_t i = 0; i < h.nTs; i++) own[nOwn++] = {h.ts[i].name, media + h.ts[i].at, h.ts[i].len, h.ts[i].sr};
}

static bool splashTap() { lgfx::touch_point_t p; return lcd.getTouch(&p) > 0; }
static int splashLevel(uint32_t t, uint32_t total) {                      // fade in at the beginning and out at the end
  uint32_t left = t < total ? total - t : 0, k = t < left ? t : left;
  return k >= SPLASH_FADE_MS ? SPLASH_BRIGHT : (int)(k * SPLASH_BRIGHT / SPLASH_FADE_MS);
}
static void splashShow() {                                                // a touch skips it
  if (!media) return;
  const MediaHead &h = *mediaHead(); const uint32_t *at = (const uint32_t *)(media + h.indexAt); uint32_t t0; bool skip = false; int shown = 0;
  auto draw = [](uint32_t a, uint32_t len) { lcd.drawJpg(media + a, len, 0, 0, 320, 240, 0, 0, 1.0f, 1.0f, lgfx::middle_center); };
  lcd.setBrightness(0); lcd.fillScreen(0);
  if (h.photoLen) {
    draw(h.photoAt, h.photoLen); t0 = millis();
    for (uint32_t t; !skip && (t = millis() - t0) < SPLASH_PHOTO_MS; delay(10)) { lcd.setBrightness(splashLevel(t, SPLASH_PHOTO_MS)); skip = splashTap(); }
    lcd.setBrightness(0); lcd.fillScreen(0);
  }
  uint32_t total = h.frames * 1000 / h.fps; int last = -1; t0 = millis();
  for (uint32_t t; !skip && (t = millis() - t0) < total;) {               // the clock picks the frame, so a slow one is skipped and not dragged along
    int i = t * h.fps / 1000; lcd.setBrightness(splashLevel(t, total));
    if (i == last || i >= (int)h.frames) { delay(3); continue; }
    last = i; if (at[i] >= at[i + 1] || at[i + 1] > h.size) break;
    draw(at[i], at[i + 1] - at[i]); shown++; skip = splashTap();
  }
  Serial.printf("splash: photo %u bytes, %d of %u video frames shown%s\n", (unsigned)h.photoLen, shown, (unsigned)h.frames, skip ? ", skipped by touch" : "");
  lcd.setBrightness(0); lcd.fillScreen(0);
  while (splashTap()) delay(20);                                          // so that the skipping touch does not start the calibration
  lcd.setBrightness(SPLASH_BRIGHT);
}
