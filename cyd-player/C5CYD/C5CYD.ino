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
#include "sd_diskio.h"
#include "diskio.h"
#include "ff.h"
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
static bool invertCol, turned;
static uint32_t f13 = DEF_F13_KHZ, f6 = DEF_F6_KHZ;

// ---- files ---------------------------------------------------------------------------------------------------
#define MAX_FILES 256                                  // with the built-in ones; each takes 90 bytes of memory
static char names[MAX_FILES][64];
static uint32_t fSize[MAX_FILES], fRate[MAX_FILES]; static uint8_t fKind[MAX_FILES];   // kind: 0 not looked at yet, 1 still, 2 video, 3 not usable
static int nFiles;

static volatile bool sdOk; static volatile int sdStep;    // step: which of the speeds in SD_HZ
static const uint32_t sdHz[] = SD_HZ;
static bool sdAlive() { static uint8_t sec[512]; return sdOk && SD.readRAW(sec, 0); }   // really reads: SD.exists("/") also says yes for a card that has stopped answering
// Says hello to the card with the first command of its start-up, slowly and without the SD library. 1: it answers as it should, 0: silent,
// 2: its data line stays low, 3: it answers, but not what it should. raw: what came back at each try
static int sdHello(char *raw, size_t cap) {
  static const uint8_t cmd0[] = {0x40, 0, 0, 0, 0, 0x95}; int ff = 0, zero = 0; size_t at = 0; raw[0] = 0;
  sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS); gpio_pullup_en((gpio_num_t)SD_MISO); pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  for (int t = 0; t < 5; t++) {
    sdSpi.beginTransaction(SPISettings(200000, MSBFIRST, SPI_MODE0));
    for (int i = 0; i < 20; i++) sdSpi.transfer(0xFF);
    digitalWrite(SD_CS, LOW); uint8_t r = sdSpi.transfer(0xFF);
    if (r != 0xFF) for (int i = 0; i < 600; i++) sdSpi.transfer(0xFF);                 // stuck in the middle of a block: let it finish
    sdSpi.writeBytes(cmd0, 6); r = 0xFF; for (int i = 0; i < 10 && (r & 0x80); i++) r = sdSpi.transfer(0xFF);
    digitalWrite(SD_CS, HIGH); sdSpi.transfer(0xFF); sdSpi.endTransaction();
    at += snprintf(raw + at, cap - at, "%s%02X", t ? " " : "", r); if (at >= cap) at = cap - 1;
    if (r == 1) return 1;
    ff += r == 0xFF; zero += r == 0; delay(20);
  }
  return ff == 5 ? 0 : zero == 5 ? 2 : 3;
}
static void sdWhy() {                                     // the card could not be used: find out why, for the file list
  static uint8_t sec[512]; const char *m = nullptr;
  uint8_t d = sdcard_init(SD_CS, &sdSpi, 4000000);
  if (d != 0xFF) {
    if (!(disk_initialize(d) & STA_NOINIT)) {
      uint32_t at = 0; m = "uSD: the card answers but cannot be read";
      if (sd_read_raw(d, sec, 0)) {
        if (memcmp(sec + 3, "EXFAT", 5) && memcmp(sec + 3, "NTFS", 4) && sec[510] == 0x55 && (at = sec[454] | sec[455] << 8 | sec[456] << 16 | (uint32_t)sec[457] << 24)) sd_read_raw(d, sec, at);
        m = !memcmp(sec + 3, "EXFAT", 5) ? "uSD: this card is exFAT, it must be FAT32" : !memcmp(sec + 3, "NTFS", 4) ? "uSD: this card is NTFS, it must be FAT32"
          : !memcmp(sec + 82, "FAT", 3) || !memcmp(sec + 54, "FAT", 3) ? "uSD: the card is back, try again" : "uSD: card found, but no FAT32 format on it";
      }
    }
    sdcard_uninit(d);
  }
  char raw[20], t[48];
  if (!m) switch (sdHello(raw, sizeof raw)) {
    case 1: m = "uSD: the card answers but does not start up"; break;
    case 0: m = "uSD: silent, no answer to the first command"; break;
    case 2: m = "uSD: the card's data line is stuck low"; break;
    default: snprintf(t, sizeof t, "uSD: garbled answer %s", raw); m = t;
  }
  strlcpy(ui.sdNote, m, sizeof ui.sdNote); Serial.println(m);
}
static bool netQuiet();                                  // net.h: Wi-Fi off for now, true if it was on
static bool sdStart(bool fresh) {
  SD.end();
  if (fresh) {                                             // the port too, as a restart of the CYD would
    char raw[20]; sdSpi.end(); int r = sdHello(raw, sizeof raw); Serial.printf("uSD hello: %d (%s)\n", r, raw);
  } else sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  gpio_pullup_en((gpio_num_t)SD_MISO); sdOk = SD.begin(SD_CS, sdSpi, sdHz[sdStep]);
  if (sdOk) ui.sdNote[0] = 0;
  Serial.printf("uSD: %s at %u kHz\n", sdOk ? "started" : "not usable", (unsigned)(sdHz[sdStep] / 1000));
  return sdOk;
}
static bool mountSd(bool again = false) {                 // again: after a read error, so start afresh and slower
  if (!again && sdAlive()) return true;
  const int last = sizeof sdHz / sizeof sdHz[0] - 1;
  // the Wi-Fi transmitter shares the 3.3 V supply with the card and draws it in bursts: keep it off while the card starts. loop() brings it back
  if (netQuiet()) delay(300);
  if (again && sdStep < last) sdStep = sdStep + 1;
  if (sdStart(again)) return true;                        // the first start is the plain one
  if (sdStep < last) sdStep = sdStep + 1;
  if (sdStart(true)) return true;
  sdStep = 0; return false;
}
// test cards live in the program itself, and media.bin can add pictures of your own, so everything can be sent without a uSD card
struct Own { const char *name; const uint8_t *data; uint32_t len, sr; };
static Own own[6] = {{"Built-in test card 250 kS", card250, sizeof card250, 250000}, {"Built-in test card 125 kS", card125, sizeof card125, 125000}, {"Built-in test card 333 kS", card333, sizeof card333, 333000}};
static int nOwn = 3;
static int builtin(const char *n) { for (int i = 0; i < nOwn; i++) if (!strcmp(n, own[i].name)) return i; return -1; }
static void scanSd() {
  ui.sdNote[0] = 0;
  if (!mountSd()) { sdWhy(); return; }
  // read straight from the directory: opening every file, as the SD library does, takes long with many files, and one that fails ends the list
  static FILINFO f; FF_DIR d; int more = 0, longName = 0; bool good = false;
  for (int t = 0; t < 2 && !good; t++) {
    if (t && !mountSd(true)) break;
    nFiles = more = longName = 0; char root[4] = "0:"; for (int i = 0; i < FF_VOLUMES; i++) if (sdcard_type(i) != CARD_NONE) { root[0] = '0' + i; break; }
    if (f_opendir(&d, root) != FR_OK) continue;
    while ((good = f_readdir(&d, &f) == FR_OK) && f.fname[0]) {
      const char *n = f.fname; size_t l = strlen(n);
      if ((f.fattrib & AM_DIR) || n[0] == '.' || l <= 3 || strcasecmp(n + l - 3, ".ts")) continue;
      if (l >= 63) longName++; else if (nFiles >= MAX_FILES - nOwn) more++; else { fSize[nFiles] = f.fsize; fKind[nFiles] = 0; strcpy(names[nFiles++], n); }
    }
    f_closedir(&d);
  }
  if (!good) { nFiles = 0; sdWhy(); sdOk = false; return; }
  if (more) snprintf(ui.sdNote, sizeof ui.sdNote, "uSD: %d files left out, %d is the most", more, nFiles);
  else if (longName) snprintf(ui.sdNote, sizeof ui.sdNote, "uSD: %d left out, name over 62 letters", longName);
  else if (!nFiles) strlcpy(ui.sdNote, "uSD: no .ts files in the card's top folder", sizeof ui.sdNote);
  for (int i = 1; i < nFiles; i++) for (int j = i; j && strcasecmp(names[j - 1], names[j]) > 0; j--) { char t[64]; strcpy(t, names[j]); strcpy(names[j], names[j - 1]); strcpy(names[j - 1], t); uint32_t z = fSize[j]; fSize[j] = fSize[j - 1]; fSize[j - 1] = z; }
}
struct Known { uint32_t id, size, rate; uint8_t kind; };   // what has been found out about the files stays valid when the card is read again
static Known known[MAX_FILES];
static void saveKnown() { int n = 0; while (n < MAX_FILES && known[n].kind) n++; prefs.putBytes("known", known, n * sizeof known[0]); }   // so that they are looked at only once
static uint32_t nameId(const char *s) { uint32_t h = 2166136261u; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static void keepKnown() {
  for (int i = 0; i < nFiles; i++) if (builtin(names[i]) < 0 && fKind[i]) {
    uint32_t id = nameId(names[i]); int k = 0; while (k < MAX_FILES && known[k].kind && known[k].id != id) k++;
    if (k == MAX_FILES) { memset(known, 0, sizeof known); i = -1; continue; }            // full of files from other cards: start again with this one
    known[k] = {id, fSize[i], fRate[i], fKind[i]};
  }
}
static void scanFiles() {
  keepKnown(); nFiles = 0; scanSd();
  for (int i = 0; i < nFiles; i++) { uint32_t id = nameId(names[i]); for (auto &k : known) if (k.kind && k.id == id && k.size == fSize[i]) { fKind[i] = k.kind; fRate[i] = k.rate; } }
  for (int i = 0; i < nOwn; i++) { fSize[nFiles] = own[i].len; fRate[nFiles] = 0; fKind[nFiles] = 1; strcpy(names[nFiles++], own[i].name); }   // the card's own files come first
}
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
static uint8_t kindOf(Src &f, const char *name, const TsInfo &in) {   // 1 still, 2 video, 0 the card could not be read
  if (!strncasecmp(name, "still", 5) || !strncasecmp(name, "testcard_bars", 13)) return 1;   // the name can say it (the bars come with a tone)
  if (!strncasecmp(name, "video", 5)) return 2;
  TsKind k; const int spots = 5; uint32_t last = in.packets > KIND_PACKETS ? in.packets - KIND_PACKETS : 0;
  for (int s = 0; s < spots; s++) {
    if (!f.f.seek((uint64_t)last * s / spots * 188)) return 0;
    k.begin();
    for (uint32_t n = 0; n < KIND_PACKETS && n < in.packets; n += 8) {
      int got = f.read(probeBuf, sizeof probeBuf); if (got < 188) { if (in.packets - n < 8) break; return 0; }
      for (int i = 0; i + 188 <= got; i += 188) k.feed(probeBuf + i);
    }
    if (k.video(in.rate)) return 2;
    if (!last) break;
  }
  return k.someMovement() ? 2 : 1;
}
static void look(int i) {                                // find out what file i is, once
  if (fKind[i]) return;
  Src f; if (!f.open(names[i])) return;
  TsInfo in = probe(f); fRate[i] = in.rate;
  if (in.ok) fKind[i] = kindOf(f, names[i], in); else if (sdAlive()) fKind[i] = 3;
  f.close();
}
static bool fits(int i) { return fKind[i] == ui.kind && fRate[i] && fRate[i] <= channelRate(ui.sr); }
static void pickFile(const char *name) {
  ui.file[0] = 0; ui.fileRate = ui.fileSecs = 0; ui.fileKind = 0;
  Src f;
  if (!f.open(name)) { if (builtin(name) >= 0) return; if (!mountSd()) { sdWhy(); return; } if (!f.open(name)) return; }
  TsInfo i = probe(f); f.close();
  strlcpy(ui.file, name, sizeof ui.file);
  if (!i.ok) { snprintf(ui.msg, sizeof ui.msg, "Cannot use this file: %s", i.why); return; }
  ui.fileRate = i.rate; ui.fileSecs = (uint32_t)((uint64_t)i.packets * 1504 / i.rate);
  if (builtin(name) < 0) for (int k = 0; k < nFiles; k++) if (!strcmp(names[k], name)) { look(k); ui.fileKind = fKind[k] < 3 ? fKind[k] : 0; }
}

// ---- reader: uSD -> memory -------------------------------------------------------------------------------------
#define SBUF_BYTES (188 * 260)                          // about one second at 385 kb/s
static StreamBufferHandle_t sbuf;
static volatile bool rdRun, rdBusy, rdEnd, rdErr;       // run: keep reading; busy: the task owns the uSD card; end: nothing more will come
static volatile uint32_t rdRate; static volatile int rdPct;
static volatile int rdIndex;                            // file being read
static uint8_t rdBuf[188 * 16];
static volatile uint32_t rdRetry;                       // times the uSD card had to be started again

static int nextFile(int i) {                             // "all files": the uSD files, or without any the built-in cards for this symbol rate
  bool b = builtin(names[i]) >= 0;
  for (int k = 1; k < nFiles; k++) { int j = (i + k) % nFiles, o = builtin(names[j]); if (b ? o >= 0 && own[o].sr == ui.sr : o < 0 && (!ui.kind || fits(j))) return j; }
  return i;
}
static void allFiles() {                                 // "all files" with a built-in card chosen: go to the first uSD file that fits, if there is one
  if (ui.repeat != 1 || builtin(ui.file) < 0) return;
  int n = nFiles - nOwn;
  for (int i = 0; i < n; i++) { pickFile(names[i]); if (ui.fileRate && ui.fileRate <= channelRate(ui.sr)) return; }
  if (n > 0) pickFile(names[0]);
}
static bool reopen(Src &f, const char *name, uint32_t done) {   // the uSD card failed: start it again and go on at the same place
  f.close();
  for (int t = 0; t < 3 && rdRun; t++) {
    rdRetry = rdRetry + 1; if (mountSd(true) && f.open(name) && f.f.seek(done * 188)) return true;
    f.close(); vTaskDelay(100);
  }
  return false;
}
static void readerTask(void *) {
  static TsJoiner join;
  for (;;) {
    if (!rdRun) { rdBusy = false; vTaskDelay(10); continue; }
    rdBusy = true; join.reset();
    int idx = rdIndex, fails = 0, known = -1; TsInfo in;
    uint32_t item = 0, hold = ui.repeat == 1 ? ui.hold : 0;   // packets sent of this file, repeats included; seconds wanted
    while (rdRun) {
      Src f; bool opened = f.open(names[idx]), own = builtin(names[idx]) >= 0;
      if (!opened && !own) opened = reopen(f, names[idx], 0);
      if (!opened) { memset(&in, 0, sizeof in); known = -1; } else if (known != idx) {
        in = probe(f); known = idx;
        if (!in.ok && !own && !sdAlive() && reopen(f, names[idx], 0)) in = probe(f);    // it was the card, not the file
      }
      if (!in.ok || in.rate > channelRate(ui.sr)) {      // skip a file that does not fit when playing all
        if (opened) f.close();
        if (ui.repeat != 1 || ++fails >= nFiles) { rdErr = true; break; }
        idx = nextFile(idx); item = 0; continue;
      }
      fails = 0; rdIndex = idx; rdRate = in.rate; join.startFile(in);
      // with a set time a longer file is cut at the next key frame (they come every 2 s), and a shorter one is repeated
      int bad = 0; uint32_t sec = in.rate / 1504, full = hold * sec, early = hold ? full - sec / 4 : 0, done = 0; bool cut = false;
      while (rdRun && !cut && done < in.packets) {
        int n = in.packets - done < sizeof rdBuf / 188 ? in.packets - done : sizeof rdBuf / 188;
        bool good = f.read(rdBuf, n * 188) == n * 188;
        for (int i = 0; good && i < n; i++) good = rdBuf[i * 188] == 0x47;
        if (!good) { if (own || ++bad > 4 || !reopen(f, names[idx], done)) { rdErr = rdRun; break; } continue; }
        bad = 0;
        for (int i = 0; i < n; i++) {
          if (hold && item >= early && (tsKeyPicture(rdBuf + i * 188) || item >= full + sec * 3)) { cut = true; n = i; break; }
          item++;
          join.packet(rdBuf + i * 188); if (own) tsRename(rdBuf + i * 188, ui.call);
        }
        size_t len = n * 188, off = 0;
        while (rdRun && off < len) off += xStreamBufferSend(sbuf, rdBuf + off, len - off, pdMS_TO_TICKS(100));
        done += n; rdPct = !hold ? (int)((uint64_t)done * 100 / in.packets) : item < full ? (int)((uint64_t)item * 100 / full) : 100;
      }
      f.close();
      if (rdErr || ui.repeat == 2) break;
      if (ui.repeat == 1 && (!hold || cut || item >= early)) { idx = nextFile(idx); item = 0; }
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
  uint32_t heard = 0, since = 0, lastPing = 0, lastData = 0; bool alive = false, endQueued = false;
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
        if (ui.link == 2 || ui.link == 5) { if (ui.link == 2) airStart = now; lastData = now; flow(true); pace.start(rdRate, micros()); ui.link = 3; led(true, false); }
      } else if (!strncmp(m, "SEG", 3)) { if (ui.link == 3) { ui.link = 5; since = now; flow(false); } }
      else if (!strncmp(m, "ERR", 3)) { char t[64]; snprintf(t, sizeof t, "C5 refused:%s", m + 3); say(t); finish(); ui.link = 4; since = now; }
      else if (!strncmp(m, "END", 3)) { if (ui.link == 3 && !endQueued) say("The C5 ended the transmission"); finish(); ui.link = 4; since = now; }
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
        if (rdErr && !endQueued) { say(sdOk ? "uSD read error: the card gives bad data" : "uSD read error: the card stopped answering"); wantStop = true; }
        if (wantStop && endQueued) wantStop = false;
        if (wantStop) { wantStop = false; rdRun = false; for (int i = 0; i < 2; i++) makeStopPacket(out + i * 188); have = 376; pos = 0; endQueued = true; }
        if (pos == have && endQueued) { finish(); ui.link = 4; since = now; break; }
        pace.setRate(rdRate);
        uint32_t may = pace.allowed(micros());
        while (true) {
          if (pos == have) {
            if (endQueued) break;
            pos = 0; have = xStreamBufferReceive(sbuf, out, sizeof out, 0);
            if (!have) { if (rdEnd) { for (int i = 0; i < 2; i++) makeStopPacket(out + i * 188); have = 376; endQueued = true; say("Finished"); }
              else if (now - lastData > 500) { makeStopPacket(out); memset(out + 4, 0xFF, 8); have = 188; }   // an empty packet: the C5 ends after 3 s of silence, and the uSD card may be restarting
              if (!have) break; }
          }
          uint32_t k = have - pos; int room = txRoom();
          if (!endQueued && k > may) k = may;
          if ((int)k > room) k = room;
          if (!k) break;
          Serial2.write(out + pos, k); pos += k; lastData = now; if (!endQueued) { pace.sent(k); may -= k; }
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
  static bool down; static uint32_t last; lgfx::touch_point_t p; netPoll(); bool t = lcd.getTouch(&p) > 0;
  if (t && !down) { delay(15); t = lcd.getTouch(&p) > 0; if (!t) return false; down = true; last = millis(); x = p.x; y = p.y; return true; }
  if (t) last = millis(); else if (millis() - last > 100) down = false;   // a shaky press must not count twice: OK here is START on the screen after it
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
  prefs.putUInt("sr", ui.sr); prefs.putInt("rep", ui.repeat); prefs.putInt("kind", ui.kind); prefs.putUInt("hold", ui.hold); prefs.putInt("ant", ui.ant); prefs.putString("file", ui.file); prefs.putBool("inv", invertCol); prefs.putBool("turn", turned);
}
static void refresh() {                                     // work out what may be done and why not
  ui.khz = ui.band6 ? f6 : f13; ui.ukOut = UK_HINT && !inUk(ui.khz);
  const char *m = "";
  ui.canStart = false;
  if (!ui.file[0]) m = ui.sdNote[0] ? ui.sdNote : "Choose a file";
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
  for (int i = 0; i < nFiles; i++) if (!strcmp(names[i], ui.file)) top = i / listRows(ui) * listRows(ui);
  for (;;) {
    if (draw) { uiList(lcd, ui, names, nFiles, top); draw = false; }
    int x, y, rows = listRows(ui); if (!touched(x, y)) { delay(10); continue; }
    if (L_X.in(x, y)) { allFiles(); return; }
    if (L_UP.in(x, y) && top) { top -= rows; draw = true; }
    if (L_DN.in(x, y) && top + rows < nFiles) { top += rows; draw = true; }
    for (int i = 0; i < rows && top + i < nFiles; i++) if (listRow(i).in(x, y)) {
      int b = builtin(names[top + i]); if (b >= 0) ui.sr = own[b].sr;      // a built-in card brings its own symbol rate
      if (b >= 0 && ui.repeat == 1 && nFiles > nOwn) ui.repeat = 0;                   // and "all files" means those on the uSD card
      pickFile(names[top + i]); saveSettings(); return;
    }
  }
}
static void turnScreen() {                                // turned: 180 degrees round, for a case that holds the CYD with its USB on the left
  lcd.setRotation(turned ? 3 : 1);                        // LovyanGFX turns the touch with the picture; the stored calibration is for the glass and stays valid
  if (lcd.width() < lcd.height()) lcd.setRotation(turned ? 2 : 0);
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
// Reads the card without a break and shows how it goes: to compare cards and supplies, or to see if moving the card makes it drop out
static void sdTestScreen() {
  static char ln[6][56]; static uint8_t sec[512]; bool again = true, full = true, up = false; uint32_t at = 0, kb = 0, lost = 0, t0 = 0, last = 0, tries = 0, tried = 0; char raw[20];
  netQuiet();
  auto hello = [&]() {
    SD.end(); sdSpi.end(); sdOk = false; int r = sdHello(raw, sizeof raw);
    snprintf(ln[0], sizeof ln[0], "First command: %s (%s)", r == 1 ? "answers" : r == 0 ? "silent" : r == 2 ? "line stuck low" : "garbled", raw);
  };
  for (;;) {
    int x, y;
    if (touched(x, y)) { if (T_OK.in(x, y)) break; if (T_AGAIN.in(x, y)) again = true; }
    if (again) {
      again = false; full = true; at = kb = lost = tries = 0; memset(ln, 0, sizeof ln); strcpy(ln[0], "Starting the card"); uiSdTest(lcd, ui, ln, full);
      hello(); sdStep = 0; up = sdStart(true) || mountSd(true); if (!up) sdWhy(); t0 = tried = millis(); last = 0;
    }
    if (up) {
      for (int i = 0; i < 64 && up; i++) { if (SD.readRAW(sec, at)) { if (++at >= SD.numSectors()) at = 0; if (at % 2 == 0) kb++; } else { up = false; lost++; last = 0; } }
      if (!up) { snprintf(ln[4], sizeof ln[4], "Last dropout after %u s, %u KB", (unsigned)((millis() - t0) / 1000), (unsigned)kb); sdOk = false; Serial.println(ln[4]); }
    if (!up) tried = millis();
    } else if (millis() - tried > 1500) { tries++; hello(); up = mountSd(true); if (!up) sdWhy(); tried = millis(); last = 0; }
    if (!last || millis() - last > 500) {
      last = millis();
      if (up) { snprintf(ln[1], sizeof ln[1], "Card: %u MB, %u kHz", (unsigned)(SD.cardSize() >> 20), (unsigned)(sdHz[sdStep] / 1000)); strcpy(ln[2], "Reading"); }
      else snprintf(ln[2], sizeof ln[2], "Not reading, start tried %u times", (unsigned)tries);
      snprintf(ln[3], sizeof ln[3], "%u KB read in %u s, dropouts: %u", (unsigned)kb, (unsigned)((millis() - t0) / 1000), (unsigned)lost);
      strlcpy(ln[5], up ? "" : ui.sdNote, sizeof ln[5]); uiSdTest(lcd, ui, ln, full); full = false;
    }
    delay(2);
  }
  sdStep = 0; scanFiles();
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
    else if (S_SD.in(x, y)) sdTestScreen();
    else if (S_CAL.in(x, y)) calibrate();
    else if (S_INV.in(x, y)) { invertCol = !invertCol; lcd.invertDisplay(invertCol); }
    else if (S_TURN.in(x, y)) { turned = !turned; prefs.putBool("turn", turned); turnScreen(); }
    else draw = false;
  }
}
static int firstOfKind(int k) {                           // stills or videos only: looks at every file now, as there is no time for it on air. -1: cannot start
  const char *what = ui.kind == 1 ? "stills" : "videos"; char t[64]; int n = nFiles - nOwn, any = 0; bool found = false; lgfx::touch_point_t p;
  for (int i = 0; i < 100 && lcd.getTouch(&p); i++) delay(20);                       // the press on START is over
  for (int i = 0; i < n; i++) {
    if (fKind[i]) continue;
    snprintf(t, sizeof t, "Looking for %s: %d of %d (touch to stop)", what, i + 1, n); lcd.fillRect(0, 183, 320, 16, C_BG);
    lcd.setFont(&lgfx::fonts::Font2); lcd.setTextDatum(lgfx::middle_center); lcd.setTextColor(C_ACC, C_BG); lcd.drawString(t, 160, 191);
    if (lcd.getTouch(&p)) { keepKnown(); saveKnown(); while (lcd.getTouch(&p)) delay(20); say("Stopped looking"); return -1; }
    look(i); if (!fKind[i] && mountSd(true)) look(i);
    found = true;
    if (!fKind[i] && !sdAlive()) { sdOk = false; say("uSD: the card stopped answering"); return -1; }
  }
  if (found) { keepKnown(); saveKnown(); }
  for (int j = 0; j < n; j++) { int i = (k < n ? k + j : j) % n; if (fits(i)) return i; any += fKind[i] == ui.kind; }
  snprintf(t, sizeof t, any ? "The %s need a higher symbol rate" : "No %s found on the uSD card", what); say(t); return -1;
}
static void startPlay() {
  if (builtin(ui.file) < 0) scanFiles();                 // look at the uSD card again, it may have been changed
  int k = -1;
  for (int i = 0; i < nFiles; i++) if (!strcmp(names[i], ui.file)) k = i;
  if (k < 0) { ui.file[0] = 0; ui.fileRate = 0; webChanged = true; return; }   // the card is gone: the main screen says why
  netStop(NET_PAUSED);                                    // no Wi-Fi while transmitting; loop() brings it back
  if (ui.repeat == 1 && ui.kind) { k = firstOfKind(k); if (k < 0) return; }
  xStreamBufferReset(sbuf); rdIndex = k; rdErr = false; rdEnd = false; rdRetry = 0; rdPct = 0; rdRate = fRate[k] ? fRate[k] : ui.fileRate; wantStop = false; rdRun = true; wantStart = true;
  saveSettings();
}

static const char *whyRestart() {                         // null after a normal start
  switch (esp_reset_reason()) {
    case ESP_RST_BROWNOUT: return "The CYD restarted: its 5 V supply dipped";
    case ESP_RST_PANIC: return "The CYD restarted: program fault";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "The CYD restarted: program stuck";
    default: return nullptr;
  }
}
void setup() {
  sbuf = xStreamBufferCreate(SBUF_BYTES, 1);                // first, as it needs one large piece of memory
  Serial.begin(115200);
  pinMode(LED_R, OUTPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT); digitalWrite(LED_B, HIGH); led(false, false);
  prefs.begin("c5cyd", false); turned = prefs.getBool("turn", false);
  lcd.init(); turnScreen(); lcd.setBrightness(200);
  strlcpy(ui.call, prefs.getString("call", DEF_CALL).c_str(), sizeof ui.call); f13 = prefs.getUInt("f13", DEF_F13_KHZ); f6 = prefs.getUInt("f6", DEF_F6_KHZ);
  ui.band6 = prefs.getBool("band6", false); ui.sr = prefs.getUInt("sr", 250000); ui.repeat = prefs.getInt("rep", 0); ui.kind = prefs.getInt("kind", 0); ui.hold = prefs.getUInt("hold", 0); ui.ant = prefs.getInt("ant", -1);
  invertCol = prefs.getBool("inv", false); if (invertCol) lcd.invertDisplay(true);
  uint16_t cal[8]; if (prefs.getBytes("cal", cal, sizeof cal) == sizeof cal) lcd.setTouchCalibrate(cal);
  mediaBegin(); splashShow();
  lcd.fillScreen(C_BG); lcd.setFont(&lgfx::fonts::Font2); lcd.setTextColor(C_TXT, C_BG); lcd.setTextDatum(lgfx::middle_center);
  lcd.drawString("C5CYD " APP_VERSION, 160, 100); lcd.drawString("Hold the screen now to calibrate the touch", 160, 130);
  for (int i = 0, h = 0; i < 25; i++) { lgfx::touch_point_t p; h = lcd.getTouch(&p) ? h + 1 : 0; if (h > 12) { while (lcd.getTouch(&p)) delay(20); calibrate(); break; } delay(60); }

  prefs.getBytes("known", known, sizeof known);
  if (!sbuf) sbuf = xStreamBufferCreate(SBUF_BYTES, 1);
  scanFiles(); if (!sdOk && whyRestart()) { delay(700); scanFiles(); }     // after a dip in the supply the card needs a moment
  String last = prefs.getString("file", ""); for (int i = 0; i < nFiles; i++) if (last == names[i]) pickFile(names[i]);
  if (!ui.file[0]) pickFile(own[0].name);
  allFiles();
  netBegin();
  xTaskCreatePinnedToCore(readerTask, "reader", 6144, NULL, 2, NULL, 0);
  xTaskCreatePinnedToCore(linkTask, "link", 6144, NULL, 5, NULL, 0);
  Serial.printf("C5CYD %s, %d files, %u bytes free, %u in one piece\n", APP_VERSION, nFiles, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  Serial.printf("reset reason %d\n", (int)esp_reset_reason());
  showMain(); if (whyRestart()) say(whyRestart());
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
  if (linkMsgNew) { linkMsgNew = false; msgUntil = millis() + 30000; shown = -1; }
  if (air) {
    bool full = !wasAir; if (full) { lcd.fillScreen(C_BG); p0 = n0 = 0; ui.padPct = 0; }
    if (tap && B_STOP.in(x, y)) { if (wantStart) { wantStart = false; rdRun = false; } else wantStop = true; }
    if (full || link != shown || millis() - lastDraw > 500) {
      lastDraw = millis(); shown = link;
      ui.airSecs = link == 3 || link == 5 ? (millis() - airStart) / 1000 : 0; ui.dummies = c5Dummy; ui.retries = rdRetry; ui.sdMHz = sdHz[sdStep] / 1000000; ui.filePct = rdPct; ui.bufPct = xStreamBufferBytesAvailable(sbuf) * 100 / SBUF_BYTES;
      uint32_t p = c5Pass, q = c5Null; if (p < p0) p0 = n0 = 0; if (p > p0) { ui.padPct = (q - n0) * 100 / (p - p0); p0 = p; n0 = q; }
      if (rdRun) strlcpy(ui.file, names[rdIndex], sizeof ui.file);
      strlcpy(ui.msg, link == 2 ? "Starting the C5" : link == 4 ? (millis() < msgUntil ? linkMsg : "Stopping") : link == 5 ? "The C5 is restarting its transmitter" : ui.ukOut ? "Note: outside the UK amateur segments" : "", sizeof ui.msg);
      uiAir(lcd, ui, full);
    }
    wasAir = true;
  } else {
    if (wasAir) { wasAir = false; for (int i = 0; i < 800 && rdBusy; i++) delay(10); pickFile(String(ui.file).c_str()); lcd.fillScreen(C_BG); shown = -1; }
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
      else if (B_REP.in(x, y)) {
        if (ui.repeat == 1 && ui.kind < 2) ui.kind++; else { ui.repeat = (ui.repeat + 1) % 3; ui.kind = 0; }   // this file, all files, all stills, all videos, once
        if (ui.repeat == 1 && !ui.kind) { if (nFiles == nOwn) scanFiles(); allFiles(); }          // the uSD card may have been put in later
      } else if (B_HOLD.in(x, y)) {
        char v[8] = ""; if (ui.hold) snprintf(v, sizeof v, "%u", (unsigned)ui.hold);
        if (editText("Seconds for each file, 5 to 3600. 0: full length", v, 5, "1234567890")) { int s = atoi(v); ui.hold = !s ? 0 : s < 5 ? 5 : s > 3600 ? 3600 : s; }
      }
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
