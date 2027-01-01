// ui.h - all screens, drawn from one state structure. Kept apart from the rest so it can be drawn on a PC too. GPL-3.0
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <string.h>

// QO-100 wideband transponder, narrow channels for 333 kS (also used for 250): BATC / AMSAT-DL band plan version 3, February 2021,
// https://wiki.batc.org.uk/QO-100_WB_Bandplan . Channel 1 goes up on 2403.25 MHz, the next ones are 500 kHz apart, and all come down 8089.5 MHz higher
#define QO_CHANNELS 14
#define QO_DOWN_KHZ 8089500u
inline uint32_t qoKhz(int ch) { return 2403250u + 500u * (ch - 1); }                     // ch 1 to 14, uplink
inline int qoChannel(uint32_t khz, uint32_t sr) {                                       // 0: not one of them
  for (int c = 1; c <= QO_CHANNELS; c++) if (sr >= 250000 && khz == qoKhz(c)) return c;
  return 0;
}
#define MEMS 10
struct Memory { uint32_t khz, sr; char name[12]; };                                     // khz 0: empty

struct UiState {
  // link: 0 no reply, 1 ready, 2 starting, 3 on air, 4 stopping, 5 C5 restarting its transmitter
  int link = 0;
  char call[16] = "", file[64] = "", msg[64] = "";
  uint32_t fileRate = 0, fileSecs = 0; int fileKind = 0;   // 0 not known, 1 still, 2 video
  int kind = 0;                     // "all files": 0 both, 1 stills only, 2 videos only
  uint32_t hold = 0;                // "all files": seconds on air for each file, 0 = its full length
  bool band6 = false; uint32_t khz = 2330000, sr = 250000; int level = 0, repeat = 0, ant = -1;   // repeat: 0 this file, 1 all files, 2 once
  bool dry = false, ukOut = false, canStart = false;
  int ofs[2] = {0, 0}; bool ofsOwn[2] = {false, false}; uint32_t txKhz = 2330000;   // frequency offset in kHz on 13 and 6 cm, set for that band itself or not; what the C5 is told
  char clock[8] = "";               // hh:mm, empty until the time is known
  uint32_t airSecs = 0, padPct = 0, dummies = 0; int bufPct = 0, filePct = 0;
  bool contest = false; char loc[12] = "", code[2][8] = {"", ""}, bandText[2][8] = {"13cm", "6cm"}, conNote[48] = "";   // contest card: locator, and a code and the band's name for 13 and for 6 cm
  bool portable = false; int colours = 0; char airCall[20] = "";    // /P on the contest card, its colours, and the callsign as it is sent
  Memory mem[MEMS] = {}; bool memOwn = false, memEdit = false;       // the user's own memories; frequency screen: which page, and change instead of use
  char sdNote[48] = "";             // file list: why there is nothing from the uSD card
  uint32_t retries = 0, sdMHz = 0;  // how often the uSD card had to be started again, and its speed
};

static const uint16_t C_BG = 0x0000, C_BTN = 0x2145, C_LINE = 0x5AEB, C_TXT = 0xFFFF, C_DIM = 0xAD75, C_ACC = 0xFD20, C_GO = 0x0540, C_AIR = 0xC000, C_OFF = 0x3186;

struct Box { int16_t x, y, w, h; bool in(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
static const Box B_FILE{4, 28, 312, 38}, B_BAND{4, 70, 74, 36}, B_FREQ{82, 70, 150, 36}, B_SR{236, 70, 80, 36},
    B_LDN{4, 110, 56, 36}, B_LVL{64, 110, 192, 36}, B_LUP{260, 110, 56, 36}, B_REP{4, 150, 130, 32}, B_REPW{4, 150, 226, 32}, B_HOLD{138, 150, 92, 32}, B_SET{234, 150, 82, 32},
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
inline void uiFreqName(char *out, size_t n, const UiState &s) {     // what the frequency in use is called: one of the user's memories, a QO-100 channel or nothing
  out[0] = 0;
  for (auto &m : s.mem) if (m.khz == s.khz && m.sr == s.sr && m.name[0]) { snprintf(out, n, "%s", m.name); return; }
  int c = qoChannel(s.khz, s.sr); if (c) snprintf(out, n, "QO-100 channel %d", c);
}
template <class G> void uiMain(G &g, const UiState &s) {
  char t[80], f[48];
  uiHeader(g, "C5CYD", s);
  g.fillRoundRect(B_FILE.x, B_FILE.y, B_FILE.w, B_FILE.h, 5, C_BTN); g.drawRoundRect(B_FILE.x, B_FILE.y, B_FILE.w, B_FILE.h, 5, C_LINE);
  g.setTextDatum(lgfx::middle_left); g.setTextColor(s.file[0] ? C_TXT : C_ACC, C_BTN); g.setFont(&lgfx::fonts::Font2);
  uiClip(f, sizeof f, s.file[0] ? s.file : "Tap to choose a file", 40); g.drawString(f, 12, B_FILE.y + 12);
  if (s.contest) { snprintf(t, sizeof t, "%s    %s    %s", s.code[s.band6][0] ? s.code[s.band6] : "no code", s.loc[0] ? s.loc : "no locator", s.bandText[s.band6]); g.setTextColor(C_DIM, C_BTN); g.drawString(t, 12, B_FILE.y + 28); }
  else if (s.fileRate) { snprintf(t, sizeof t, "%u kb/s    %u:%02u    %s", (unsigned)(s.fileRate / 1000), (unsigned)(s.fileSecs / 60), (unsigned)(s.fileSecs % 60), s.fileKind == 1 ? "still" : s.fileKind == 2 ? "video" : "");
    g.setTextColor(C_DIM, C_BTN); g.drawString(t, 12, B_FILE.y + 28); }
  uiBox(g, B_BAND, s.band6 ? "6 cm" : "13 cm");
  snprintf(t, sizeof t, "%u.%03u MHz", (unsigned)(s.khz / 1000), (unsigned)(s.khz % 1000)); uiBox(g, B_FREQ, "", C_BTN); g.setTextColor(s.ukOut ? C_ACC : C_TXT, C_BTN);
  char nm[24]; uiFreqName(nm, sizeof nm, s); int fx = B_FREQ.x + B_FREQ.w / 2; g.drawString(t, fx, B_FREQ.y + (nm[0] ? 11 : 18));
  if (nm[0]) { g.setTextColor(C_DIM, C_BTN); g.drawString(nm, fx, B_FREQ.y + 26); }
  snprintf(t, sizeof t, "%u kS", (unsigned)(s.sr / 1000)); uiBox(g, B_SR, t);
  uiBox(g, B_LDN, "-"); uiBox(g, B_LUP, "+");
  g.fillRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_OFF); if (s.level) g.fillRoundRect(B_LVL.x, B_LVL.y, B_LVL.w * s.level / 100 < 10 ? 10 : B_LVL.w * s.level / 100, B_LVL.h, 5, 0x8A40);
  g.drawRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_LINE);
  snprintf(t, sizeof t, "Level %d %%", s.level); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT); g.drawString(t, B_LVL.x + B_LVL.w / 2, B_LVL.y + B_LVL.h / 2);
  g.fillRect(B_REPW.x, B_REPW.y, B_REPW.w, B_REPW.h, C_BG);          // the time for each file is only there when it counts
  if (s.repeat != 1) uiBox(g, B_REPW, s.repeat ? "Play once" : "Repeat this file");
  else {
    uiBox(g, B_REP, !s.kind ? "Repeat all files" : s.kind == 1 ? "Repeat all stills" : "Repeat all videos");
    if (s.hold) snprintf(t, sizeof t, "%u s each", (unsigned)s.hold); else snprintf(t, sizeof t, "Full length"); uiBox(g, B_HOLD, t);
  }
  uiBox(g, B_SET, "Settings");
  g.fillRect(0, 183, 320, 16, C_BG); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(s.msg, 160, 191);
  uiBox(g, B_GO, s.dry ? "START TEST (no RF)" : "START TRANSMITTING", s.canStart ? C_GO : C_OFF, s.canStart ? C_TXT : C_DIM);
}
template <class G> void uiAir(G &g, const UiState &s, bool full) {
  char t[80], f[48];
  uiHeader(g, s.airCall, s);
  if (full) { g.fillRect(0, 26, 320, 214, C_BG); uiBox(g, B_STOP, "", C_AIR);
    g.setFont(&lgfx::fonts::FreeSansBold18pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_AIR); g.drawString("STOP", 160, B_STOP.y + B_STOP.h / 2); }
  g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_BG); g.setTextPadding(312);
  snprintf(t, sizeof t, "%u.%03u MHz  %u kS", (unsigned)(s.khz / 1000), (unsigned)(s.khz % 1000), (unsigned)(s.sr / 1000)); g.drawString(t, 160, 42);
  g.setFont(&lgfx::fonts::Font2); if (s.contest) snprintf(f, sizeof f, "Contest card    %s    %s    %s", s.code[s.band6], s.loc, s.bandText[s.band6]); else uiClip(f, sizeof f, s.file, 42);
  g.drawString(f, 160, 68);
  g.drawRect(8, 82, 304, 12, C_LINE); int w = 300 * s.filePct / 100; g.fillRect(10, 84, w, 8, C_ACC); g.fillRect(10 + w, 84, 300 - w, 8, C_BG);
  snprintf(t, sizeof t, "Time %u:%02u:%02u     Level %d %%     Buffer %d %%", (unsigned)(s.airSecs / 3600), (unsigned)(s.airSecs / 60 % 60), (unsigned)(s.airSecs % 60), s.level, s.bufPct); g.drawString(t, 160, 110);
  g.setTextColor(C_DIM, C_BG); if (s.retries) snprintf(t, sizeof t, "Padding %u %%   filler %u   uSD retries %u (%u MHz)", (unsigned)s.padPct, (unsigned)s.dummies, (unsigned)s.retries, (unsigned)s.sdMHz);
  else snprintf(t, sizeof t, "C5 padding %u %%     filler frames %u", (unsigned)s.padPct, (unsigned)s.dummies); g.drawString(t, 160, 130);
  g.setTextColor(C_ACC, C_BG); g.drawString(s.msg, 160, 154); g.setTextPadding(0);
}
static const Box S_CALL{4, 28, 206, 32}, S_P{216, 28, 100, 32}, S_ANT{4, 62, 312, 32}, S_DRY{4, 96, 154, 32}, S_OFS{162, 96, 154, 32}, S_NET{4, 130, 206, 32}, S_SD{216, 130, 100, 32}, S_CAL{4, 164, 100, 32}, S_INV{110, 164, 100, 32}, S_TURN{216, 164, 100, 32}, S_OK{4, 202, 312, 36};
template <class G> void uiSettings(G &g, const UiState &s) {
  char t[64]; g.fillScreen(C_BG); uiHeader(g, "Settings", s);
  snprintf(t, sizeof t, "Callsign: %s", s.call[0] ? s.call : "(tap to enter)"); uiBox(g, S_CALL, t, C_BTN, s.call[0] ? C_TXT : C_ACC); uiBox(g, S_P, s.portable ? "/P: on" : "/P: off", s.portable ? 0x8A40 : C_BTN);
  uiBox(g, S_ANT, s.ant < 0 ? "Aerial: as set in the C5 (normally external)" : s.ant ? "Aerial: external (IPEX socket)" : "Aerial: internal (on the C5 board)");
  uiBox(g, S_DRY, s.dry ? "Test mode: ON (no RF)" : "Test mode: off", s.dry ? 0x8A40 : C_BTN);
  snprintf(t, sizeof t, s.ofs[s.band6] ? "Offset: %+d kHz" : "Frequency offset", s.ofs[s.band6]); uiBox(g, S_OFS, t);
  uiBox(g, S_NET, "Wi-Fi, time, settings page"); uiBox(g, S_SD, "uSD test"); uiBox(g, S_CAL, "Calibrate"); uiBox(g, S_INV, "Swap colours"); uiBox(g, S_TURN, "Turn screen"); uiBox(g, S_OK, "Back", C_GO);
}
// frequency offset: added to the frequency the C5 is told, so that the signal comes out where the screen says
static const Box O_BAND{4, 30, 74, 36}, O_M10{4, 114, 75, 36}, O_M1{83, 114, 75, 36}, O_P1{162, 114, 75, 36}, O_P10{241, 114, 75, 36}, O_MEAS{4, 156, 180, 36}, O_ZERO{190, 156, 126, 36}, O_OK{4, 202, 312, 36};
template <class G> void uiOffset(G &g, const UiState &s, const char *note) {
  char t[80]; int b = s.band6, o = !b; g.fillScreen(C_BG); uiHeader(g, "Offset", s); uiBox(g, O_BAND, b ? "6 cm" : "13 cm");
  g.setFont(&lgfx::fonts::FreeSansBold18pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(s.ofs[b] ? C_ACC : C_TXT, C_BG); snprintf(t, sizeof t, s.ofs[b] ? "%+d kHz" : "0 kHz", s.ofs[b]); g.drawString(t, 199, 47);
  g.setFont(&lgfx::fonts::Font2); g.setTextColor(C_TXT, C_BG);
  snprintf(t, sizeof t, "For %u.%03u the C5 is set to %u.%03u MHz", (unsigned)(s.khz / 1000), (unsigned)(s.khz % 1000), (unsigned)(s.txKhz / 1000), (unsigned)(s.txKhz % 1000)); g.drawString(t, 160, 80);
  if (note[0]) snprintf(t, sizeof t, "%s", note); else if (!s.ofs[0] && !s.ofs[1]) snprintf(t, sizeof t, "Signal too high: press minus. Too low: press plus");
  else snprintf(t, sizeof t, s.ofsOwn[o] ? "%s: %+d kHz" : "%s: %+d kHz, worked out from this band", o ? "6 cm" : "13 cm", s.ofs[o]);
  if (!note[0] && !s.ofsOwn[b] && s.ofsOwn[o]) snprintf(t, sizeof t, "Worked out from %s (%+d kHz)", o ? "6 cm" : "13 cm", s.ofs[o]);
  g.setTextColor(note[0] ? C_ACC : C_DIM, C_BG); g.drawString(t, 160, 98);
  uiBox(g, O_M10, "-10"); uiBox(g, O_M1, "-1"); uiBox(g, O_P1, "+1"); uiBox(g, O_P10, "+10"); uiBox(g, O_MEAS, "Type the measured MHz"); uiBox(g, O_ZERO, "Clear both bands"); uiBox(g, O_OK, "Back", C_GO);
}
// frequency: the QO-100 channels, or the user's own memories
static const Box F_TYPE{4, 202, 74, 36}, F_PAGE{82, 202, 92, 36}, F_EDIT{178, 202, 66, 36}, F_X{248, 202, 68, 36};
inline Box qoBox(int i) { return Box{(int16_t)(4 + i % 3 * 105), (int16_t)(28 + i / 3 * 34), 102, 31}; }
inline Box memBox(int i) { return Box{(int16_t)(4 + i % 2 * 158), (int16_t)(28 + i / 2 * 34), 154, 31}; }
template <class G> void uiFreq(G &g, const UiState &s) {
  char t[48]; g.fillScreen(C_BG); uiHeader(g, !s.memOwn ? "QO-100, 333 kS" : s.memEdit ? "Tap to change" : "My memories", s);
  if (!s.memOwn) for (int i = 0; i < QO_CHANNELS; i++) { uint32_t k = qoKhz(i + 1); snprintf(t, sizeof t, "%d:  %u.%02u", i + 1, (unsigned)(k / 1000), (unsigned)(k % 1000 / 10)); uiBox(g, qoBox(i), t, !s.band6 && s.khz == k && s.sr == 333000 ? 0x8A40 : C_BTN); }
  else for (int i = 0; i < MEMS; i++) {
    const Memory &m = s.mem[i]; Box b = memBox(i); uiBox(g, b, m.khz ? "" : "empty", m.khz && m.khz == s.khz && m.sr == s.sr ? 0x8A40 : C_BTN, C_DIM); if (!m.khz) continue;
    g.setTextColor(C_TXT); snprintf(t, sizeof t, "%u.%03u   %u kS", (unsigned)(m.khz / 1000), (unsigned)(m.khz % 1000), (unsigned)(m.sr / 1000)); g.drawString(t, b.x + b.w / 2, b.y + (m.name[0] ? 9 : 16));
    if (m.name[0]) { g.setTextColor(C_ACC); g.drawString(m.name, b.x + b.w / 2, b.y + 23); }
  }
  uiBox(g, F_TYPE, "Type MHz"); uiBox(g, F_PAGE, s.memOwn ? "QO-100" : "My memories"); uiBox(g, F_EDIT, s.memEdit ? "Use" : "Change", !s.memOwn ? C_OFF : s.memEdit ? 0x8A40 : C_BTN, s.memOwn ? C_TXT : C_DIM); uiBox(g, F_X, "Back", C_GO);
}
static const Box M_KHZ{4, 30, 312, 36}, M_SR{4, 70, 312, 36}, M_NAME{4, 110, 312, 36}, M_DEL{4, 202, 100, 36}, M_X{110, 202, 100, 36}, M_OK{216, 202, 100, 36};
template <class G> void uiMemory(G &g, const UiState &s, int slot, const Memory &m, const char *note) {
  char t[48]; g.fillScreen(C_BG); snprintf(t, sizeof t, "Memory %d", slot + 1); uiHeader(g, t, s);
  snprintf(t, sizeof t, "Frequency: %u.%03u MHz", (unsigned)(m.khz / 1000), (unsigned)(m.khz % 1000)); uiBox(g, M_KHZ, t);
  snprintf(t, sizeof t, "Symbol rate: %u kS", (unsigned)(m.sr / 1000)); uiBox(g, M_SR, t);
  snprintf(t, sizeof t, "Name: %s", m.name[0] ? m.name : "none"); uiBox(g, M_NAME, t);
  g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(note, 160, 172);
  uiBox(g, M_DEL, "Empty it", C_AIR); uiBox(g, M_X, "Cancel"); uiBox(g, M_OK, "Save", C_GO);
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
static const Box L_UP{4, 200, 74, 38}, L_DN{82, 200, 74, 38}, L_CON{160, 200, 74, 38}, L_X{238, 200, 78, 38};
inline Box listRow(int i) { return Box{4, (int16_t)(28 + i * 34), 312, 32}; }
template <class G> void uiList(G &g, const UiState &s, const char (*names)[64], int n, int top) {
  char f[48]; g.fillScreen(C_BG); int rows = listRows(s);
  snprintf(f, sizeof f, n > rows ? "Files %d to %d of %d" : "Choose a file", top + 1, top + rows < n ? top + rows : n, n); uiHeader(g, f, s);
  if (rows < 5) { g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(s.sdNote, 160, 180); }
  for (int i = 0; i < rows && top + i < n; i++) { uiClip(f, sizeof f, names[top + i], 38); uiBox(g, listRow(i), f, strcmp(names[top + i], s.file) ? C_BTN : 0x8A40); }
  if (!n) { g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString("No .ts files found on the uSD card", 160, 100); }
  uiBox(g, L_UP, "Up", top ? C_BTN : C_OFF); uiBox(g, L_DN, "Down", top + rows < n ? C_BTN : C_OFF); uiBox(g, L_CON, "Contest"); uiBox(g, L_X, "Back", C_GO);
}
// repeat: the five choices in the rows of the file list
#define REPEATS 5
static const Box RP_BACK{4, 202, 312, 36};
inline int repeatNow(const UiState &s) { return s.repeat == 1 ? 1 + s.kind : s.repeat ? 4 : 0; }
template <class G> void uiRepeat(G &g, const UiState &s, bool sd) {      // sd: there are files on the uSD card
  static const char *t[REPEATS] = {"Repeat this file", "Repeat all files on the uSD card", "Repeat all stills on the uSD card", "Repeat all videos on the uSD card", "Play this file once, then stop"};
  g.fillScreen(C_BG); uiHeader(g, "What to repeat", s);
  for (int i = 0; i < REPEATS; i++) uiBox(g, listRow(i), i == 1 && !sd ? "Repeat all built-in cards for this rate" : t[i], i == repeatNow(s) ? 0x8A40 : C_BTN);
  uiBox(g, RP_BACK, "Back", C_GO);
}
// contest card: a small view of it (made by the caller) at the left, what is on it at the right
static const Box C_P{172, 28, 144, 29}, C_LOC{172, 59, 144, 29}, C_CODE{172, 90, 144, 29}, C_BAND{4, 123, 154, 30}, C_COL{162, 123, 154, 30}, C_NEW{4, 170, 154, 30}, C_SW{162, 170, 154, 30}, C_OK{4, 204, 312, 34};
template <class G> void uiContest(G &g, const UiState &s, const char *colours) {
  char t[48]; const char *c = s.code[s.band6]; g.fillScreen(C_BG); uiHeader(g, s.band6 ? "Contest card, 6 cm" : "Contest card, 13 cm", s);
  uiBox(g, C_P, s.portable ? "Portable: /P on" : "Portable: /P off", s.portable ? 0x8A40 : C_BTN);
  snprintf(t, sizeof t, "Locator: %s", s.loc[0] ? s.loc : "(tap)"); uiBox(g, C_LOC, t, C_BTN, s.loc[0] ? C_TXT : C_ACC);
  snprintf(t, sizeof t, "Code: %s", c[0] ? c : "(tap)"); uiBox(g, C_CODE, t, C_BTN, c[0] ? C_TXT : C_ACC);
  snprintf(t, sizeof t, "Band text: %s", s.bandText[s.band6][0] ? s.bandText[s.band6] : "none"); uiBox(g, C_BAND, t); uiBox(g, C_COL, colours);
  g.setTextDatum(lgfx::middle_center); g.setTextColor(C_ACC, C_BG); g.drawString(s.conNote, 160, 161);
  uiBox(g, C_NEW, "New codes"); uiBox(g, C_SW, s.band6 ? "Band: 6 cm" : "Band: 13 cm"); uiBox(g, C_OK, "Back", C_GO);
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
