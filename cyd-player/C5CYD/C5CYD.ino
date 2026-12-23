/* C5CYD - plays .ts files from the uSD card of a "Cheap Yellow Display" (ESP32-2432S028R) into an ESP32-C5-Zero running the
 * C5CAST firmware with the serial link. The C5 does the DVB-S2 coding and transmits on 13 or 6 cm. GPL-3.0
 *
 * Arduino IDE: board "ESP32 Dev Module" (esp32 by Espressif, 3.3.x), Partition Scheme "Huge APP" (the sketch then uses its own partitions.csv), library "LovyanGFX". Wiring and settings: config.h
 * For licensed radio amateurs only. You are responsible for staying inside your licence and the band plan. */
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#define LGFX_ESP32_2432S028          // this display board only (both the ILI9341 and the ST7789 version)
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <LGFX_AUTODETECT.hpp>
#include "freertos/stream_buffer.h"
#include "driver/uart.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "config.h"
#include "ts_engine.h"
#include "ui.h"
#include "builtin_ts.h"

struct Src;                           // a file or a built-in test card, see below
static LGFX lcd;
static SPIClass sdSpi(VSPI);
static Preferences prefs;
static UiState ui;
static bool sdOk, invertCol;
static uint32_t f13 = DEF_F13_KHZ, f6 = DEF_F6_KHZ;

// ---- files ---------------------------------------------------------------------------------------------------
#define MAX_FILES 60
static char names[MAX_FILES][64];
static int nFiles;

static bool mountSd() {
  if (sdOk && SD.cardType() != CARD_NONE && SD.exists("/")) return true;
  SD.end(); sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdOk = SD.begin(SD_CS, sdSpi, SD_HZ);
  if (!sdOk) sdOk = SD.begin(SD_CS, sdSpi, 4000000);      // long or poor contacts: slower is still plenty
  return sdOk;
}
// test cards live in the program itself, and media.bin can add pictures of your own, so everything can be sent without a uSD card
struct Own { const char *name; const uint8_t *data; uint32_t len, sr; };
static Own own[6] = {{"Built-in test card 250 kS", card250, sizeof card250, 250000}, {"Built-in test card 125 kS", card125, sizeof card125, 125000}, {"Built-in test card 333 kS", card333, sizeof card333, 333000}};
static int nOwn = 3;
static int builtin(const char *n) { for (int i = 0; i < nOwn; i++) if (!strcmp(n, own[i].name)) return i; return -1; }
static void scanSd() {
  if (!mountSd()) return;
  File d = SD.open("/"); if (!d) return;
  for (File f = d.openNextFile(); f && nFiles < MAX_FILES - nOwn; f = d.openNextFile()) {
    const char *n = f.name(); size_t l = strlen(n);
    if (!f.isDirectory() && n[0] != '.' && l > 3 && l < 63 && !strcasecmp(n + l - 3, ".ts")) strcpy(names[nFiles++], n);
    f.close();
  }
  d.close();
  for (int i = 1; i < nFiles; i++) for (int j = i; j && strcasecmp(names[j - 1], names[j]) > 0; j--) { char t[64]; strcpy(t, names[j]); strcpy(names[j], names[j - 1]); strcpy(names[j - 1], t); }
}
static void scanFiles() { nFiles = 0; scanSd(); for (int i = 0; i < nOwn; i++) strcpy(names[nFiles++], own[i].name); }   // the card's own files come first
struct Src {                                            // a file on the uSD card or a built-in test card
  File f; const uint8_t *mem = nullptr; uint32_t len = 0, pos = 0;
  bool open(const char *name) {
    int b = builtin(name); pos = 0; mem = b < 0 ? nullptr : own[b].data;
    if (mem) { len = own[b].len; return true; }
    char p[72]; snprintf(p, sizeof p, "/%s", name); f = SD.open(p, FILE_READ); len = f ? f.size() : 0; return (bool)f;
  }
  int read(uint8_t *d, uint32_t n) { if (!mem) return f.read(d, n); if (n > len - pos) n = len - pos; memcpy(d, mem + pos, n); pos += n; return n; }
  void rewind() { if (mem) pos = 0; else f.seek(0); }
  void close() { if (!mem) f.close(); }
};

static uint8_t probeBuf[188 * 8];
static TsInfo probe(Src &f) {
  TsProbe p; bool more = true;
  f.rewind();
  while (more) { int n = f.read(probeBuf, sizeof probeBuf); if (n < 188) break; for (int i = 0; more && i + 188 <= n; i += 188) more = p.feed(probeBuf + i); }
  f.rewind();
  return p.result(f.len / 188);
}
static void pickFile(const char *name) {
  ui.file[0] = 0; ui.fileRate = ui.fileSecs = 0;
  Src f; if (!f.open(name)) return;
  TsInfo i = probe(f); f.close();
  strlcpy(ui.file, name, sizeof ui.file);
  if (!i.ok) { snprintf(ui.msg, sizeof ui.msg, "Cannot use this file: %s", i.why); return; }
  ui.fileRate = i.rate; ui.fileSecs = (uint32_t)((uint64_t)i.packets * 1504 / i.rate);
}

// ---- reader: uSD -> memory -------------------------------------------------------------------------------------
#define SBUF_BYTES (188 * 260)                          // about one second at 385 kb/s
static StreamBufferHandle_t sbuf;
static volatile bool rdRun, rdBusy, rdEnd, rdErr;       // run: keep reading; busy: the task owns the uSD card; end: nothing more will come
static volatile uint32_t rdRate; static volatile int rdPct;
static volatile int rdIndex;                            // file being read
static uint8_t rdBuf[188 * 16];

static int nextFile(int i) {                             // "all files" stays with the uSD files, or with the built-in cards
  bool b = builtin(names[i]) >= 0; do i = (i + 1) % nFiles; while ((builtin(names[i]) >= 0) != b); return i;
}
static void readerTask(void *) {
  static TsJoiner join;
  for (;;) {
    if (!rdRun) { rdBusy = false; vTaskDelay(10); continue; }
    rdBusy = true; join.reset();
    int idx = rdIndex, fails = 0, known = -1; TsInfo in;
    while (rdRun) {
      Src f; bool opened = f.open(names[idx]), own = builtin(names[idx]) >= 0;
      if (!opened) { memset(&in, 0, sizeof in); known = -1; } else if (known != idx) { in = probe(f); known = idx; }
      if (!in.ok || in.rate > channelRate(ui.sr)) {      // skip a file that does not fit when playing all
        if (opened) f.close();
        if (ui.repeat != 1 || ++fails >= nFiles) { rdErr = true; break; }
        idx = nextFile(idx); continue;
      }
      fails = 0; rdIndex = idx; rdRate = in.rate; join.startFile(in);
      uint32_t done = 0;
      while (rdRun && done < in.packets) {
        int n = f.read(rdBuf, sizeof rdBuf) / 188;
        if (n <= 0) { rdErr = true; break; }
        for (int i = 0; i < n; i++) { if (rdBuf[i * 188] != 0x47) rdErr = true; else { join.packet(rdBuf + i * 188); if (own) tsRename(rdBuf + i * 188, ui.call); } }
        if (rdErr) break;
        size_t len = n * 188, off = 0;
        while (rdRun && off < len) off += xStreamBufferSend(sbuf, rdBuf + off, len - off, pdMS_TO_TICKS(100));
        done += n; rdPct = (int)((uint64_t)done * 100 / in.packets);
      }
      f.close();
      if (rdErr || ui.repeat == 2) break;
      if (ui.repeat == 1) idx = nextFile(idx);
    }
    rdEnd = true;
    while (rdRun) vTaskDelay(10);
  }
}

// ---- link to the C5 ----------------------------------------------------------------------------------------------
static volatile bool wantStart, wantStop;
static volatile uint32_t c5Pass, c5Null, c5Dummy, airStart;
static char linkMsg[64]; static volatile bool linkMsgNew;
static void say(const char *m) { strlcpy(linkMsg, m, sizeof linkMsg); linkMsgNew = true; }
static void flow(bool on) { Serial2.setHwFlowCtrlMode(on ? UART_HW_FLOWCTRL_CTS : UART_HW_FLOWCTRL_DISABLE, 64); }
// free space in the send buffer. Serial2.availableForWrite() is not used: with a full buffer it counts the hardware FIFO instead, and the
// next write would then hang for as long as the C5 says "wait"
static int txRoom() { size_t n = 0; uart_get_tx_buffer_free_size(UART_NUM_2, &n); return n > 48 ? (int)n - 48 : 0; }
static void led(bool r, bool g) { digitalWrite(LED_R, !r); digitalWrite(LED_G, !g); }

static void linkTask(void *) {
  static char l[96]; static uint8_t out[512]; unsigned n = 0, have = 0, pos = 0;
  static Pacer pace;
  // started here so that its interrupts run on this core, away from the display
  Serial2.setRxBufferSize(1024); Serial2.setTxBufferSize(1024);   // small: the pacing is done just before this buffer
  Serial2.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
  // GPIO35 is input-only: Serial2.setPins() refuses it as CTS because it has no pull-up, so it is connected by hand
  pinMode(LINK_CTS_PIN, INPUT); esp_rom_gpio_connect_in_signal(LINK_CTS_PIN, U2CTS_IN_IDX, false); flow(false);
  uint32_t heard = 0, since = 0, lastPing = 0; bool alive = false, endQueued = false;
  auto finish = [&]() { rdRun = false; flow(false); have = pos = 0; endQueued = false; led(false, false); };
  for (;;) {
    uint32_t now = millis();
    // replies
    while (Serial2.available()) {
      char c = Serial2.read();
      if (c != '\n') { if (n < sizeof l - 1 && c >= 32 && c < 127) l[n++] = c; else if (c != '\r') n = 0; continue; }
      l[n] = 0; n = 0;
      if (strncmp(l, "C5:", 3)) continue;
      const char *m = l + 3; heard = now; alive = true;
      if (!strncmp(m, "S ", 2)) { unsigned a, b, d; if (sscanf(m + 2, "%x %x %x", &a, &b, &d) == 3) { c5Pass = a; c5Null = b; c5Dummy = d; } }
      else if (!strncmp(m, "READY", 5)) {
        if (ui.link == 2 || ui.link == 5) { if (ui.link == 2) airStart = now; flow(true); pace.start(rdRate, micros()); ui.link = 3; led(true, false); }
      } else if (!strncmp(m, "SEG", 3)) { if (ui.link == 3) { ui.link = 5; since = now; flow(false); } }
      else if (!strncmp(m, "ERR", 3)) { char t[64]; snprintf(t, sizeof t, "C5 refused:%s", m + 3); say(t); finish(); ui.link = 4; since = now; }
      else if (!strncmp(m, "END", 3)) { if (ui.link == 3) say("The C5 ended the transmission"); finish(); ui.link = 4; since = now; }
      else if (!strncmp(m, "IDLE", 4)) {
        if (ui.link == 3 || ui.link == 5) { say("The C5 restarted by itself"); finish(); }
        if (ui.link != 2) ui.link = 1;
      }
    }
    switch (ui.link) {
      case 0: case 1:
        if (now - lastPing > 1000 && txRoom() > 100) { lastPing = now; Serial2.print("\nPING\n"); }
        if (alive && now - heard > 3500) { alive = false; ui.link = 0; }
        if (wantStart && ui.link == 1) {
          // the C5 is only told to transmit when the first second of the file is already in memory
          if (rdErr) { wantStart = false; say("This file cannot be sent at this symbol rate"); finish(); }
          else if (rdEnd || xStreamBufferBytesAvailable(sbuf) > SBUF_BYTES * 3 / 4) {
            wantStart = false; c5Pass = 0; c5Null = 0; c5Dummy = 0;
            char t[80]; snprintf(t, sizeof t, "\nTX %d %u %u %d %s %d %d\n", ui.band6 ? 6 : 13, (unsigned)ui.khz, (unsigned)ui.sr, ui.level * 3, ui.call, ui.ant, ui.dry ? 1 : 0);
            Serial2.print(t); ui.link = 2; since = now;
          }
        } else if (wantStart) { wantStart = false; say("No reply from the C5: check wires and power"); finish(); }
        wantStop = false;
        break;
      case 2:
        if (now - since > 15000) { say("The C5 did not start"); finish(); ui.link = 4; since = now; }
        if (wantStop) { wantStop = false; finish(); ui.link = 4; since = now; }   // no data follows, but it would send a carrier for 20 s: see case 4
        break;
      case 3: {
        if (now - heard > 6000 && now - airStart > 8000) { say("The C5 stopped answering"); finish(); ui.link = 0; alive = false; break; }
        if (rdErr) { say("uSD read error: stopped"); wantStop = true; }
        if (wantStop) { wantStop = false; rdRun = false; for (int i = 0; i < 2; i++) makeStopPacket(out + i * 188); have = 376; pos = 0; endQueued = true; }
        if (pos == have && endQueued) { finish(); ui.link = 4; since = now; break; }
        pace.setRate(rdRate);
        uint32_t may = pace.allowed(micros());
        while (true) {
          if (pos == have) {
            if (endQueued) break;
            pos = 0; have = xStreamBufferReceive(sbuf, out, sizeof out, 0);
            if (!have) { if (rdEnd) { for (int i = 0; i < 2; i++) makeStopPacket(out + i * 188); have = 376; endQueued = true; say("Finished"); } break; }
          }
          uint32_t k = have - pos; int room = txRoom();
          if (!endQueued && k > may) k = may;
          if ((int)k > room) k = room;
          if (!k) break;
          Serial2.write(out + pos, k); pos += k; if (!endQueued) { pace.sent(k); may -= k; }
        }
        break; }
      case 4: {
        // Keep sending the stop marker until the C5 is back: this also catches a C5 that was still starting up. With no C5 this ends by itself.
        static uint32_t lastStop; if (now - lastStop > 200) { lastStop = now; makeStopPacket(out); if (txRoom() >= 200) { Serial2.write(out, 188); if (now - lastPing > 1000) { lastPing = now; Serial2.print("\nPING\n"); } } }
        if (now - since > 25000) ui.link = 0;
        break; }
      case 5:
        if (wantStop) { wantStop = false; finish(); ui.link = 4; since = now; }
        if (now - since > 15000) { say("The C5 did not come back"); finish(); ui.link = 0; }
        break;
    }
    vTaskDelay(1);
  }
}

static void refresh(); static void saveSettings();
#include "net.h"

#include "media.h"

// ---- screen ---------------------------------------------------------------------------------------------------------
static bool touched(int &x, int &y) {                     // one event per press
  static bool down; lgfx::touch_point_t p; netPoll(); bool t = lcd.getTouch(&p) > 0;
  if (t && !down) { delay(15); t = lcd.getTouch(&p) > 0; if (!t) return false; down = true; x = p.x; y = p.y; return true; }
  if (!t) down = false;
  return false;
}
static bool editText(const char *title, char *val, size_t cap, const char *keys) {
  char v[24]; strlcpy(v, val, sizeof v); uiKeys(lcd, title, v, keys, true);
  for (;;) {
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    size_t l = strlen(v);
    if (K_X.in(x, y)) return false;
    if (K_OK.in(x, y)) { strlcpy(val, v, cap); return true; }
    if (K_DEL.in(x, y) && l) v[l - 1] = 0;
    for (int i = 0; keys[i]; i++) if (keyBox(i).in(x, y) && l < cap - 1 && l < sizeof v - 1) { v[l] = keys[i]; v[l + 1] = 0; }
    uiKeys(lcd, title, v, keys, false);
  }
}
static bool inUk(uint32_t k) {
  static const uint32_t b[][2] = {{2310000, 2350000}, {2390000, 2450000}, {5650000, 5680000}, {5755000, 5765000}, {5820000, 5850000}};
  uint32_t half = ui.sr * 135 / 200 / 1000;                 // half the width of the signal (roll-off 0.35), kHz
  for (auto &r : b) if (k >= r[0] + half && k <= r[1] - half) return true;
  return false;
}
static void saveSettings() {
  prefs.putString("call", ui.call); prefs.putUInt("f13", f13); prefs.putUInt("f6", f6); prefs.putBool("band6", ui.band6);
  prefs.putUInt("sr", ui.sr); prefs.putInt("rep", ui.repeat); prefs.putInt("ant", ui.ant); prefs.putString("file", ui.file); prefs.putBool("inv", invertCol);
}
static void refresh() {                                     // work out what may be done and why not
  ui.khz = ui.band6 ? f6 : f13; ui.ukOut = UK_HINT && !inUk(ui.khz);
  const char *m = "";
  ui.canStart = false;
  if (!ui.file[0]) m = "Choose a file";
  else if (!sdOk && builtin(ui.file) < 0) m = "No uSD card found (FAT32): tap the file box to retry";
  else if (!ui.fileRate) m = "This file cannot be used";
  else if (ui.fileRate > channelRate(ui.sr)) m = "This file needs a higher symbol rate";
  else if (!ui.call[0]) m = "Enter your callsign in Settings";
  else if (ui.link != 1) m = ui.link ? "Wait for the C5" : "No reply from the C5: check wires and power";
  else if (!ui.level) m = "Raise the level to start";
  else { ui.canStart = true; if (ui.ukOut) m = "Note: outside the UK amateur segments"; }
  strlcpy(ui.msg, m, sizeof ui.msg);
}
static void showMain() { refresh(); lcd.fillScreen(C_BG); uiMain(lcd, ui); }

static void fileScreen() {
  lcd.fillScreen(C_BG); scanFiles(); int top = 0; bool draw = true;
  for (int i = 0; i < nFiles; i++) if (!strcmp(names[i], ui.file)) top = i / 5 * 5;
  for (;;) {
    if (draw) { uiList(lcd, ui, names, nFiles, top); draw = false; }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    if (L_X.in(x, y)) return;
    if (L_UP.in(x, y) && top) { top -= 5; draw = true; }
    if (L_DN.in(x, y) && top + 5 < nFiles) { top += 5; draw = true; }
    for (int i = 0; i < 5 && top + i < nFiles; i++) if (listRow(i).in(x, y)) {
      int b = builtin(names[top + i]); if (b >= 0) ui.sr = own[b].sr;      // a built-in card brings its own symbol rate
      pickFile(names[top + i]); saveSettings(); return;
    }
  }
}
static void calibrate() {
  uint16_t c[8]; lcd.fillScreen(C_BG); lcd.setTextDatum(lgfx::middle_center); lcd.setTextColor(C_TXT, C_BG); lcd.setFont(&lgfx::fonts::Font2);
  lcd.drawString("Touch the tip of each arrow", 160, 120); lcd.calibrateTouch(c, C_ACC, C_BG, 20); prefs.putBytes("cal", c, sizeof c);
}
static void netScreen() {
  bool draw = true; uint32_t last = 0; char line[96], date[40], was[140] = "", now[140];
  for (;;) {
    if (millis() - last > 500) {                            // draw again when anything shown has changed
      last = millis(); netText(line, sizeof line); clockText(date, sizeof date, "%H:%M  %a %d %b %Y"); clockText(ui.clock, sizeof ui.clock, "%H:%M");
      snprintf(now, sizeof now, "%s%s%d", line, date, netState); if (strcmp(now, was)) { strcpy(was, now); draw = true; }
    }
    if (draw) { bool su = netState == NET_SETUP; uiNet(lcd, ui, wifiOn || su, line, netIp, date, su ? SETUP_SSID : nullptr, setupPass); draw = false; }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    if (N_OK.in(x, y)) { if (netState == NET_SETUP) netJoin(); return; }        // leaving closes the set-up network
    if (N_NEW.in(x, y)) netSetup();
    else if (N_ON.in(x, y)) {
      wifiOn = !(wifiOn || netState == NET_SETUP); prefs.putBool("wifi", wifiOn);
      if (!wifiOn) netStop(NET_OFF); else if (wifiSsid[0]) netJoin(); else netSetup();
    } else continue;
    last = 0; was[0] = 0; draw = false;
  }
}
static void settingsScreen() {
  bool draw = true;
  for (;;) {
    if (draw || webChanged) { webChanged = false; uiSettings(lcd, ui); draw = false; }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    draw = true;
    if (S_OK.in(x, y)) { saveSettings(); return; }
    if (S_CALL.in(x, y)) editText("Your callsign", ui.call, sizeof ui.call, "1234567890QWERTYUIOPASDFGHJKL/ZXCVBNM");
    else if (S_ANT.in(x, y)) ui.ant = ui.ant == 1 ? -1 : ui.ant + 1;
    else if (S_DRY.in(x, y)) ui.dry = !ui.dry;
    else if (S_NET.in(x, y)) netScreen();
    else if (S_CAL.in(x, y)) calibrate();
    else if (S_INV.in(x, y)) { invertCol = !invertCol; lcd.invertDisplay(invertCol); }
    else draw = false;
  }
}
static void startPlay() {
  if (builtin(ui.file) < 0) scanFiles();                 // look at the uSD card again, it may have been changed
  int k = -1;
  for (int i = 0; i < nFiles; i++) if (!strcmp(names[i], ui.file)) k = i;
  if (k < 0) { ui.file[0] = 0; ui.fileRate = 0; return; }
  netStop(NET_PAUSED);                                    // no Wi-Fi while transmitting; loop() brings it back
  xStreamBufferReset(sbuf); rdIndex = k; rdErr = false; rdEnd = false; rdPct = 0; rdRate = ui.fileRate; wantStop = false; rdRun = true; wantStart = true;
  saveSettings();
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_R, OUTPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT); digitalWrite(LED_B, HIGH); led(false, false);
  lcd.init(); lcd.setRotation(1); lcd.setBrightness(200);
  if (lcd.width() < lcd.height()) lcd.setRotation(0);
  prefs.begin("c5cyd", false);
  strlcpy(ui.call, prefs.getString("call", DEF_CALL).c_str(), sizeof ui.call); f13 = prefs.getUInt("f13", DEF_F13_KHZ); f6 = prefs.getUInt("f6", DEF_F6_KHZ);
  ui.band6 = prefs.getBool("band6", false); ui.sr = prefs.getUInt("sr", 250000); ui.repeat = prefs.getInt("rep", 0); ui.ant = prefs.getInt("ant", -1);
  invertCol = prefs.getBool("inv", false); if (invertCol) lcd.invertDisplay(true);
  uint16_t cal[8]; if (prefs.getBytes("cal", cal, sizeof cal) == sizeof cal) lcd.setTouchCalibrate(cal);
  mediaBegin(); splashShow();
  lcd.fillScreen(C_BG); lcd.setFont(&lgfx::fonts::Font2); lcd.setTextColor(C_TXT, C_BG); lcd.setTextDatum(lgfx::middle_center);
  lcd.drawString("C5CYD " APP_VERSION, 160, 100); lcd.drawString("Hold the screen now to calibrate the touch", 160, 130);
  for (int i = 0, h = 0; i < 25; i++) { lgfx::touch_point_t p; h = lcd.getTouch(&p) ? h + 1 : 0; if (h > 12) { while (lcd.getTouch(&p)) delay(20); calibrate(); break; } delay(60); }

  sbuf = xStreamBufferCreate(SBUF_BYTES, 1);
  scanFiles(); String last = prefs.getString("file", ""); for (int i = 0; i < nFiles; i++) if (last == names[i]) pickFile(names[i]);
  if (!ui.file[0]) pickFile(own[0].name);
  netBegin();
  xTaskCreatePinnedToCore(readerTask, "reader", 6144, NULL, 2, NULL, 0);
  xTaskCreatePinnedToCore(linkTask, "link", 6144, NULL, 5, NULL, 0);
  Serial.printf("C5CYD %s, %d files, %u bytes free\n", APP_VERSION, nFiles, (unsigned)ESP.getFreeHeap());
  showMain();
}

void loop() {
  static int shown = -1; static uint32_t lastDraw, msgUntil; static bool wasAir;
  static uint32_t p0, n0;
  int link = ui.link; bool air = link >= 2 || wantStart;
  if (netState == NET_PAUSED && !air && !rdBusy) netJoin();
  char ck[8]; clockText(ck, sizeof ck, "%H:%M");
  if (strcmp(ck, ui.clock)) { strcpy(ui.clock, ck); shown = -1; }
  int x, y; bool tap = touched(x, y);
  if (webChanged) { webChanged = false; shown = -1; }
  if (linkMsgNew) { linkMsgNew = false; msgUntil = millis() + 8000; shown = -1; }
  if (air) {
    bool full = !wasAir; if (full) { lcd.fillScreen(C_BG); p0 = n0 = 0; ui.padPct = 0; }
    if (tap && B_STOP.in(x, y)) { if (wantStart) { wantStart = false; rdRun = false; } else wantStop = true; }
    if (full || link != shown || millis() - lastDraw > 500) {
      lastDraw = millis(); shown = link;
      ui.airSecs = link == 3 || link == 5 ? (millis() - airStart) / 1000 : 0; ui.dummies = c5Dummy; ui.filePct = rdPct; ui.bufPct = xStreamBufferBytesAvailable(sbuf) * 100 / SBUF_BYTES;
      uint32_t p = c5Pass, q = c5Null; if (p < p0) p0 = n0 = 0; if (p > p0) { ui.padPct = (q - n0) * 100 / (p - p0); p0 = p; n0 = q; }
      if (rdRun) strlcpy(ui.file, names[rdIndex], sizeof ui.file);
      strlcpy(ui.msg, link == 2 ? "Starting the C5" : link == 4 ? "Stopping" : link == 5 ? "The C5 is restarting its transmitter" : ui.ukOut ? "Note: outside the UK amateur segments" : "", sizeof ui.msg);
      uiAir(lcd, ui, full);
    }
    wasAir = true;
  } else {
    if (wasAir) { wasAir = false; for (int i = 0; i < 100 && rdBusy; i++) delay(10); pickFile(String(ui.file).c_str()); lcd.fillScreen(C_BG); shown = -1; }
    if (tap) {
      msgUntil = 0; bool redraw = true;
      if (B_FILE.in(x, y)) fileScreen();
      else if (B_BAND.in(x, y)) ui.band6 = !ui.band6;
      else if (B_FREQ.in(x, y)) {
        char v[16]; uint32_t k = ui.band6 ? f6 : f13; snprintf(v, sizeof v, "%u.%03u", (unsigned)(k / 1000), (unsigned)(k % 1000));
        if (editText(ui.band6 ? "Frequency in MHz, 5650 to 5850" : "Frequency in MHz, 2300 to 2450", v, sizeof v, "1234567890.")) {
          uint32_t nk = (uint32_t)(atof(v) * 1000.0 + 0.5);
          if (ui.band6 ? (nk >= 5650000 && nk <= 5850000) : (nk >= 2300000 && nk <= 2450000)) (ui.band6 ? f6 : f13) = nk;
          else say("Frequency not changed: outside the range");
        }
      } else if (B_SR.in(x, y)) ui.sr = ui.sr == 125000 ? 250000 : ui.sr == 250000 ? 333000 : 125000;
      else if (B_LDN.in(x, y)) ui.level = ui.level > 5 ? ui.level - 5 : 0;
      else if (B_LUP.in(x, y)) ui.level = ui.level < 95 ? ui.level + 5 : 100;
      else if (B_REP.in(x, y)) ui.repeat = (ui.repeat + 1) % 3;
      else if (B_SET.in(x, y)) settingsScreen();
      else if (B_GO.in(x, y)) { refresh(); if (ui.canStart) { startPlay(); return; } }
      else redraw = false;
      if (redraw) { showMain(); shown = ui.link; saveSettings(); }
    }
    if (link != shown) { shown = link; refresh(); if (millis() < msgUntil) strlcpy(ui.msg, linkMsg, sizeof ui.msg); uiMain(lcd, ui); }
    if (msgUntil && millis() > msgUntil) { msgUntil = 0; shown = -1; }
  }
  delay(10);
}
