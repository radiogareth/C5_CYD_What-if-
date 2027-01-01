// ui.h - all screens, drawn from one state structure. Kept apart from the rest so it can be drawn on a PC too. GPL-3.0
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <string.h>

struct UiState {
  // link: 0 no reply, 1 ready, 2 starting, 3 on air, 4 stopping, 5 C5 restarting its transmitter
  int link = 0;
  char call[16] = "", file[64] = "", msg[64] = "";
  uint32_t fileRate = 0, fileSecs = 0; int fileKind = 0;   // 0 not known, 1 still, 2 video
  int kind = 0;                     // "all files": 0 both, 1 stills only, 2 videos only
  uint32_t hold = 0;                // "all files": seconds on air for each file, 0 = its full length
  bool band6 = false; uint32_t khz = 2330000, sr = 250000; int level = 0, repeat = 0, ant = -1;   // repeat: 0 this file, 1 all files, 2 once
  bool dry = false, ukOut = false, canStart = false;
  char clock[8] = "";               // hh:mm, empty until the time is known
  uint32_t airSecs = 0, padPct = 0, dummies = 0; int bufPct = 0, filePct = 0;
  char sdNote[48] = "";             // file list: why there is nothing from the uSD card
  uint32_t retries = 0, sdMHz = 0;  // how often the uSD card had to be started again, and its speed
};

static const uint16_t C_BG = 0x0000, C_BTN = 0x2145, C_LINE = 0x5AEB, C_TXT = 0xFFFF, C_DIM = 0xAD75, C_ACC = 0xFD20, C_GO = 0x0540, C_AIR = 0xC000, C_OFF = 0x3186;

struct Box { int16_t x, y, w, h; bool in(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
static const Box B_FILE{4, 28, 312, 38}, B_BAND{4, 70, 74, 36}, B_FREQ{82, 70, 150, 36}, B_SR{236, 70, 80, 36},
    B_LDN{4, 110, 56, 36}, B_LVL{64, 110, 192, 36}, B_LUP{260, 110, 56, 36}, B_REP{4, 150, 130, 32}, B_HOLD{138, 150, 92, 32}, B_SET{234, 150, 82, 32},
    B_GO{4, 200, 312, 38}, B_STOP{4, 176, 312, 62};

template <class G> void uiBox(G &g, const Box &b, const char *t, uint16_t fill = C_BTN, uint16_t col = C_TXT) {
  g.fillRoundRect(b.x, b.y, b.w, b.h, 5, fill); g.drawRoundRect(b.x, b.y, b.w, b.h, 5, C_LINE);
  g.setTextColor(col, fill); g.setTextDatum(lgfx::middle_center); g.setFont(&lgfx::fonts::Font2); g.drawString(t, b.x + b.w / 2, b.y + b.h / 2);
}
template <class G> void uiHeader(G &g, const char *title, const UiState &s) {
  static const char *ln[] = {"C5: no reply", "C5 ready", "C5 starting", "ON AIR", "stopping", "C5 restarting"};
  static const uint16_t lc[] = {0xF800, 0x07E0, C_ACC, 0xF800, C_ACC, C_ACC};
  g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_left); g.setTextColor(C_TXT, C_BG); g.fillRect(0, 0, 320, 26, C_BG);
  g.drawString(title, 6, 13);
  if (s.clock[0]) { g.setTextDatum(lgfx::middle_center); g.drawString(s.clock, 160, 13); g.setTextDatum(lgfx::middle_left); }
  const char *t = s.link == 3 && s.dry ? "TEST, no RF" : ln[s.link];
  g.setTextDatum(lgfx::middle_right); g.drawString(t, 298, 13); g.fillCircle(309, 13, 5, s.link == 3 && s.dry ? C_ACC : lc[s.link]);
}
inline void uiClip(char *out, size_t n, const char *in, size_t max) {
  if (strlen(in) <= max) snprintf(out, n, "%s", in); else snprintf(out, n, "%.*s...", (int)max - 3, in);
}
template <class G> void uiMain(G &g, const UiState &s) {
  char t[80], f[48];
  uiHeader(g, "C5CYD", s);
  g.fillRoundRect(B_FILE.x, B_FILE.y, B_FILE.w, B_FILE.h, 5, C_BTN); g.drawRoundRect(B_FILE.x, B_FILE.y, B_FILE.w, B_FILE.h, 5, C_LINE);
  g.setTextDatum(lgfx::middle_left); g.setTextColor(s.file[0] ? C_TXT : C_ACC, C_BTN); g.setFont(&lgfx::fonts::Font2);
  uiClip(f, sizeof f, s.file[0] ? s.file : "Tap to choose a file", 40); g.drawString(f, 12, B_FILE.y + 12);
  if (s.fileRate) { snprintf(t, sizeof t, "%u kb/s    %u:%02u    %s", (unsigned)(s.fileRate / 1000), (unsigned)(s.fileSecs / 60), (unsigned)(s.fileSecs % 60), s.fileKind == 1 ? "still" : s.fileKind == 2 ? "video" : "");
    g.setTextColor(C_DIM, C_BTN); g.drawString(t, 12, B_FILE.y + 28); }
  uiBox(g, B_BAND, s.band6 ? "6 cm" : "13 cm");
  snprintf(t, sizeof t, "%u.%03u MHz", (unsigned)(s.khz / 1000), (unsigned)(s.khz % 1000)); uiBox(g, B_FREQ, t, C_BTN, s.ukOut ? C_ACC : C_TXT);
  snprintf(t, sizeof t, "%u kS", (unsigned)(s.sr / 1000)); uiBox(g, B_SR, t);
  uiBox(g, B_LDN, "-"); uiBox(g, B_LUP, "+");
  g.fillRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_OFF); if (s.level) g.fillRoundRect(B_LVL.x, B_LVL.y, B_LVL.w * s.level / 100 < 10 ? 10 : B_LVL.w * s.level / 100, B_LVL.h, 5, 0x8A40);
  g.drawRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_LINE);
  snprintf(t, sizeof t, "Level %d %%", s.level); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT); g.drawString(t, B_LVL.x + B_LVL.w / 2, B_LVL.y + B_LVL.h / 2);
  static const char *rp[] = {"Repeat this file", "Repeat all files", "Play once"}; uiBox(g, B_REP, s.repeat != 1 || !s.kind ? rp[s.repeat] : s.kind == 1 ? "Repeat all stills" : "Repeat all videos");
  if (s.hold) snprintf(t, sizeof t, "%u s each", (unsigned)s.hold); else snprintf(t, sizeof t, "Full length"); uiBox(g, B_HOLD, t, C_BTN, s.repeat == 1 ? C_TXT : C_DIM);
  uiBox(g, B_SET, "Settings");
  g.fillRect(0, 183, 320, 16, C_BG); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(s.msg, 160, 191);
  uiBox(g, B_GO, s.dry ? "START TEST (no RF)" : "START TRANSMITTING", s.canStart ? C_GO : C_OFF, s.canStart ? C_TXT : C_DIM);
}
template <class G> void uiAir(G &g, const UiState &s, bool full) {
  char t[80], f[48];
  uiHeader(g, s.call, s);
  if (full) { g.fillRect(0, 26, 320, 214, C_BG); uiBox(g, B_STOP, "", C_AIR);
    g.setFont(&lgfx::fonts::FreeSansBold18pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_AIR); g.drawString("STOP", 160, B_STOP.y + B_STOP.h / 2); }
  g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_BG); g.setTextPadding(312);
  snprintf(t, sizeof t, "%u.%03u MHz  %u kS", (unsigned)(s.khz / 1000), (unsigned)(s.khz % 1000), (unsigned)(s.sr / 1000)); g.drawString(t, 160, 42);
  g.setFont(&lgfx::fonts::Font2); uiClip(f, sizeof f, s.file, 42); g.drawString(f, 160, 68);
  g.drawRect(8, 82, 304, 12, C_LINE); int w = 300 * s.filePct / 100; g.fillRect(10, 84, w, 8, C_ACC); g.fillRect(10 + w, 84, 300 - w, 8, C_BG);
  snprintf(t, sizeof t, "Time %u:%02u:%02u     Level %d %%     Buffer %d %%", (unsigned)(s.airSecs / 3600), (unsigned)(s.airSecs / 60 % 60), (unsigned)(s.airSecs % 60), s.level, s.bufPct); g.drawString(t, 160, 110);
  g.setTextColor(C_DIM, C_BG); if (s.retries) snprintf(t, sizeof t, "Padding %u %%   filler %u   uSD retries %u (%u MHz)", (unsigned)s.padPct, (unsigned)s.dummies, (unsigned)s.retries, (unsigned)s.sdMHz);
  else snprintf(t, sizeof t, "C5 padding %u %%     filler frames %u", (unsigned)s.padPct, (unsigned)s.dummies); g.drawString(t, 160, 130);
  g.setTextColor(C_ACC, C_BG); g.drawString(s.msg, 160, 154); g.setTextPadding(0);
}
static const Box S_CALL{4, 28, 312, 32}, S_ANT{4, 62, 312, 32}, S_DRY{4, 96, 312, 32}, S_NET{4, 130, 206, 32}, S_SD{216, 130, 100, 32}, S_CAL{4, 164, 100, 32}, S_INV{110, 164, 100, 32}, S_TURN{216, 164, 100, 32}, S_OK{4, 202, 312, 36};
template <class G> void uiSettings(G &g, const UiState &s) {
  char t[64]; g.fillScreen(C_BG); uiHeader(g, "Settings", s);
  snprintf(t, sizeof t, "Callsign: %s", s.call[0] ? s.call : "(tap to enter)"); uiBox(g, S_CALL, t, C_BTN, s.call[0] ? C_TXT : C_ACC);
  uiBox(g, S_ANT, s.ant < 0 ? "Aerial: C5 setting (normally IPEX)" : s.ant ? "Aerial: IPEX socket" : "Aerial: on-board ceramic");
  uiBox(g, S_DRY, s.dry ? "Test mode: ON (RF stage stays off)" : "Test mode: off", s.dry ? 0x8A40 : C_BTN);
  uiBox(g, S_NET, "Wi-Fi, time, settings page"); uiBox(g, S_SD, "uSD test"); uiBox(g, S_CAL, "Calibrate"); uiBox(g, S_INV, "Swap colours"); uiBox(g, S_TURN, "Turn screen"); uiBox(g, S_OK, "Back", C_GO);
}
// Wi-Fi. ssid and pass are only given while the CYD runs its own set-up network
static const Box N_ON{4, 162, 154, 36}, N_NEW{162, 162, 154, 36}, N_OK{4, 202, 312, 36};
template <class G> void uiNet(G &g, const UiState &s, bool on, const char *line, const char *ip, const char *date, const char *ssid, const char *pass) {
  char t[80]; g.fillScreen(C_BG); uiHeader(g, "Wi-Fi", s); g.setTextDatum(lgfx::middle_left);
  if (ssid) {
    snprintf(t, sizeof t, "WIFI:T:WPA;S:%s;P:%s;;", ssid, pass); g.fillRect(4, 30, 126, 126, C_TXT); g.qrcode(t, 9, 35, 116, 3);
    g.setTextColor(C_DIM, C_BG); g.drawString("1. Scan, or join this", 138, 40); g.drawString("Wi-Fi by hand:", 138, 56); g.setTextColor(C_TXT, C_BG); g.drawString(ssid, 138, 74); g.drawString(pass, 138, 92);
    g.setTextColor(C_DIM, C_BG); g.drawString("2. Open in a browser:", 138, 118); g.setTextColor(C_TXT, C_BG); snprintf(t, sizeof t, "http://%s", ip); g.drawString(t, 138, 134);
    char c[32]; uiClip(c, sizeof c, line, 27); g.setTextColor(C_ACC, C_BG); g.drawString(c, 138, 152);
  } else {
    char c[48]; uiClip(c, sizeof c, line, 42); g.setTextColor(C_TXT, C_BG); g.drawString(c, 8, 42);
    if (ip[0]) { g.setTextColor(C_DIM, C_BG); g.drawString("Settings page:", 8, 66); g.setTextColor(C_ACC, C_BG); g.drawString("http://c5cyd.local", 108, 66); snprintf(t, sizeof t, "http://%s", ip); g.drawString(t, 108, 84); }
    g.setTextColor(C_DIM, C_BG); g.drawString("Time:", 8, 110); g.setTextColor(C_TXT, C_BG); g.drawString(date[0] ? date : "not set yet", 108, 110);
    g.setTextColor(C_DIM, C_BG); g.drawString("Wi-Fi goes off while transmitting", 8, 136);
  }
  uiBox(g, N_ON, on ? "Wi-Fi: on" : "Wi-Fi: off", on ? C_GO : C_BTN); uiBox(g, N_NEW, "Choose network"); uiBox(g, N_OK, "Back", C_GO);
}
// uSD test: five lines of text
static const Box T_AGAIN{4, 202, 154, 36}, T_OK{162, 202, 154, 36};
template <class G> void uiSdTest(G &g, const UiState &s, const char lines[6][56], bool full) {
  if (full) { g.fillScreen(C_BG); uiHeader(g, "uSD test", s); uiBox(g, T_AGAIN, "Start again"); uiBox(g, T_OK, "Back", C_GO); }
  g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_left); g.setTextPadding(312);
  for (int i = 0; i < 6; i++) { g.setTextColor(i == 5 ? C_ACC : C_TXT, C_BG); g.drawString(lines[i], 6, 42 + i * 26); }
  g.setTextPadding(0);
}
// file list: 5 rows a page, 4 when there is something to say about the uSD card
inline int listRows(const UiState &s) { return s.sdNote[0] ? 4 : 5; }
static const Box L_UP{4, 200, 100, 38}, L_DN{110, 200, 100, 38}, L_X{216, 200, 100, 38};
inline Box listRow(int i) { return Box{4, (int16_t)(28 + i * 34), 312, 32}; }
template <class G> void uiList(G &g, const UiState &s, const char (*names)[64], int n, int top) {
  char f[48]; g.fillScreen(C_BG); int rows = listRows(s);
  snprintf(f, sizeof f, n > rows ? "Files %d to %d of %d" : "Choose a file", top + 1, top + rows < n ? top + rows : n, n); uiHeader(g, f, s);
  if (rows < 5) { g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(s.sdNote, 160, 180); }
  for (int i = 0; i < rows && top + i < n; i++) { uiClip(f, sizeof f, names[top + i], 38); uiBox(g, listRow(i), f, strcmp(names[top + i], s.file) ? C_BTN : 0x8A40); }
  if (!n) { g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString("No .ts files found on the uSD card", 160, 100); }
  uiBox(g, L_UP, "Up", top ? C_BTN : C_OFF); uiBox(g, L_DN, "Down", top + rows < n ? C_BTN : C_OFF); uiBox(g, L_X, "Back", C_GO);
}
// keyboard: keys come from a string, 10 per row
inline Box keyBox(int i) { return Box{(int16_t)(2 + (i % 10) * 32), (int16_t)(66 + (i / 10) * 34), 29, 31}; }
static const Box K_DEL{2, 204, 100, 34}, K_X{108, 204, 100, 34}, K_OK{214, 204, 104, 34};
template <class G> void uiKeys(G &g, const char *title, const char *val, const char *keys, bool full) {
  if (full) { g.fillScreen(C_BG); g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_left); g.setTextColor(C_DIM, C_BG); g.drawString(title, 6, 12);
    char k[2] = {0, 0}; for (int i = 0; keys[i]; i++) { k[0] = keys[i]; uiBox(g, keyBox(i), k); }
    uiBox(g, K_DEL, "Delete"); uiBox(g, K_X, "Cancel"); uiBox(g, K_OK, "OK", C_GO); }
  g.fillRoundRect(4, 26, 312, 34, 5, C_OFF); g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_OFF); g.drawString(val, 160, 43);
}
