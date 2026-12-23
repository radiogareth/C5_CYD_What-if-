// ui.h - all screens, drawn from the state in beacon.h. GPL-3.0
#pragma once
#include "beacon.h"

static const uint16_t C_BG = 0x0000, C_BTN = 0x2145, C_LINE = 0x5AEB, C_TXT = 0xFFFF, C_DIM = 0xAD75, C_ACC = 0xFD20, C_GO = 0x0540, C_AIR = 0xC000, C_OFF = 0x3186, C_SEL = 0x8A40;

struct Box { int16_t x, y, w, h; bool in(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

template <class G> void uiBox(G &g, const Box &b, const char *t, uint16_t fill = C_BTN, uint16_t col = C_TXT) {
  g.fillRoundRect(b.x, b.y, b.w, b.h, 5, fill); g.drawRoundRect(b.x, b.y, b.w, b.h, 5, C_LINE);
  g.setTextColor(col, fill); g.setTextDatum(lgfx::middle_center); g.setFont(&lgfx::fonts::Font2); g.drawString(t, b.x + b.w / 2, b.y + b.h / 2);
}
template <class G> void uiText(G &g, const char *t, int y, uint16_t col = C_TXT) { g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_center); g.setTextColor(col, C_BG); g.drawString(t, 160, y); }
template <class G> void uiHeader(G &g, const char *title, const Beacon &b) {
  static const char *ln[] = {"no contact", "restarting", "ready", "auto start", "starting", "ON AIR", "pause", "listening", "stopping"};
  static const uint16_t lc[] = {0xF800, C_ACC, 0x07E0, C_ACC, C_ACC, 0xF800, C_ACC, 0x07FF, C_ACC};
  g.fillRect(0, 0, 320, 26, C_BG); g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_left); g.setTextColor(C_TXT, C_BG); g.drawString(title, 6, 13); bool room = g.textWidth(title) < 130;
  if (room && b.temp10 && b.state != B_UNKNOWN) { char t[16]; snprintf(t, sizeof t, "%u C", (unsigned)((b.temp10 + 5) / 10)); g.setTextDatum(lgfx::middle_center); g.setTextColor(b.temp10 >= 800 ? C_ACC : C_DIM, C_BG); g.drawString(t, 160, 13); g.setTextColor(C_TXT, C_BG); }
  bool on = b.state == B_AIR && !b.live; g.setTextDatum(lgfx::middle_right); g.drawString(on ? "starting" : ln[b.state], 298, 13); g.fillCircle(309, 13, 5, on ? C_ACC : lc[b.state]);
}
inline void secsText(char *t, size_t n, int s) {
  if (s >= 3600 && s % 3600 == 0) snprintf(t, n, s == 3600 ? "1 hour" : "%d hours", s / 3600); else if (s >= 120 && s % 60 == 0) snprintf(t, n, "%d min", s / 60); else snprintf(t, n, "%d s", s);
}
static const char *const CARD_NAME[CARD_N] = {"Standard test card", "Live data card", "My picture", "My video", "uSD playlist"};
static const char *const CAM_NAME[2] = {"Camera, full screen", "Camera in the test card"};
inline void whatText(char *t, size_t n, const BCfg &c) {
  if (c.mono && c.cam) snprintf(t, n, "%s, then camera", CARD_NAME[c.card]); else snprintf(t, n, "%s", c.cam ? CAM_NAME[c.pip] : c.mono ? CARD_NAME[c.card] : "Tap to choose what to send");
}
inline void timeText(char *t, size_t n, const BCfg &c) {
  char a[16], b[16], p[16]; secsText(a, sizeof a, c.mono); secsText(b, sizeof b, c.cam); secsText(p, sizeof p, c.pause); int k;
  if (!c.mono && !c.cam) { t[0] = 0; return; }
  if (c.mono && c.cam) k = snprintf(t, n, "%s + %s", a, b); else k = snprintf(t, n, "%s", c.mono ? a : b);
  if (c.pause) snprintf(t + k, n - k, c.parrot ? " on, %s listening" : " on, %s off", p); else snprintf(t + k, n - k, ", repeating without a pause");
}

// ---- no contact ----------------------------------------------------------------------------------------------
static const Box U_GO{4, 176, 312, 62};
template <class G> void uiConnect(G &g, const Beacon &b) {
  g.fillScreen(C_BG); uiHeader(g, "Beacon remote " APP_VERSION, b);
  uiText(g, b.note[0] ? b.note : "Waiting to hear from the camera board", 50, b.note[0] ? C_ACC : C_TXT);
  uiText(g, "Switch it on now, or press its RST button.", 82, C_DIM); uiText(g, "If it is already running, tap Connect.", 104, C_DIM);
  uiText(g, "That stops it if it is transmitting.", 126, C_DIM);
  uiBox(g, U_GO, "", C_BTN); g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextColor(C_TXT, C_BTN); g.setTextDatum(lgfx::middle_center); g.drawString("Connect", 160, 207);
}
// ---- main ------------------------------------------------------------------------------------------------------
static const Box B_WHAT{4, 28, 312, 40}, B_FREQ{4, 72, 150, 36}, B_SR{158, 72, 80, 36}, B_FEC{242, 72, 74, 36}, B_LDN{4, 112, 56, 34}, B_LVL{64, 112, 192, 34}, B_LUP{260, 112, 56, 34},
    B_TIME{4, 150, 154, 32}, B_SET{162, 150, 154, 32}, B_GO{4, 200, 312, 38};
template <class G> void uiMain(G &g, const Beacon &b, const char *msg, bool can, bool ukOut) {
  char t[96]; const BCfg &c = b.cfg;
  uiHeader(g, c.call[0] ? c.call : "Callsign not set", b);
  uiBox(g, B_WHAT, ""); g.setTextDatum(lgfx::middle_left); whatText(t, sizeof t, c); g.setTextColor(C_TXT, C_BTN); g.drawString(t, 12, B_WHAT.y + 12); timeText(t, sizeof t, c); g.setTextColor(C_DIM, C_BTN); g.drawString(t, 12, B_WHAT.y + 29);
  snprintf(t, sizeof t, "%u.%03u MHz", (unsigned)(c.khz / 1000), (unsigned)(c.khz % 1000)); uiBox(g, B_FREQ, t, C_BTN, ukOut ? C_ACC : C_TXT);
  snprintf(t, sizeof t, "%d kS", c.sr); uiBox(g, B_SR, t); snprintf(t, sizeof t, "FEC %s", c.fec); uiBox(g, B_FEC, t);
  int lv = ampToLevel(c.amp), w = B_LVL.w * (lv + 42) / 37; if (w < 10) w = 10; if (w > B_LVL.w) w = B_LVL.w;
  uiBox(g, B_LDN, "-"); uiBox(g, B_LUP, "+"); g.fillRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_OFF); g.fillRoundRect(B_LVL.x, B_LVL.y, w, B_LVL.h, 5, C_SEL); g.drawRoundRect(B_LVL.x, B_LVL.y, B_LVL.w, B_LVL.h, 5, C_LINE);
  snprintf(t, sizeof t, "Level %d dB", lv); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT); g.drawString(t, B_LVL.x + B_LVL.w / 2, B_LVL.y + B_LVL.h / 2);
  uiBox(g, B_TIME, "Timing"); uiBox(g, B_SET, b.dirty ? "Settings, save" : "Settings");
  g.fillRect(0, 183, 320, 16, C_BG); uiText(g, msg, 191, C_ACC); uiBox(g, B_GO, "START TRANSMITTING", can ? C_GO : C_OFF, can ? C_TXT : C_DIM);
}
// ---- while it is busy: transmitting, pausing, listening, starting, stopping ---------------------------------------
static const Box B_STOP{4, 176, 312, 62};
template <class G> void uiAir(G &g, const Beacon &b, uint32_t now, bool full) {
  char t[96], p[24]; const BCfg &c = b.cfg; uiHeader(g, c.call[0] ? c.call : "Beacon", b);
  if (full) { g.fillRect(0, 26, 320, 214, C_BG); uiBox(g, B_STOP, "", C_AIR); g.setFont(&lgfx::fonts::FreeSansBold18pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_AIR); g.drawString(b.state == B_WAIT ? "CANCEL" : "STOP", 160, B_STOP.y + B_STOP.h / 2); }
  g.setTextPadding(312); g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_BG);
  if (c.known) snprintf(t, sizeof t, "%u.%03u MHz  %d kS", (unsigned)(c.khz / 1000), (unsigned)(c.khz % 1000), c.sr); else t[0] = 0;
  g.drawString(t, 160, 42);
  int s = b.partSecs ? (int)((now - b.partAt) / 1000) : 0; if (s > b.partSecs) s = b.partSecs;
  bool timed = b.partSecs && ((b.state == B_AIR && b.live) || b.state == B_PAUSE || b.state == B_LISTEN);
  if (b.state == B_STOPPING) snprintf(t, sizeof t, "Stopping the beacon");
  else if (b.state == B_WAIT) { int l = b.waitSecs - (int)((now - b.partAt) / 1000); snprintf(t, sizeof t, "Starts by itself in %d s", l < 0 ? 0 : l); }
  else if (b.state == B_PAUSE) snprintf(t, sizeof t, "Pause, transmitter off"); else if (b.state == B_LISTEN) snprintf(t, sizeof t, "Listening on its own frequency");
  else if (b.state == B_BOOT) snprintf(t, sizeof t, "The beacon is restarting"); else snprintf(t, sizeof t, "%s", b.what[0] ? b.what : "Starting");
  uiText(g, t, 68);
  g.drawRect(8, 82, 304, 12, C_LINE); int w = timed ? 300 * s / b.partSecs : 0; g.fillRect(10, 84, w, 8, C_ACC); g.fillRect(10 + w, 84, 300 - w, 8, C_BG);
  t[0] = 0; if (timed) { secsText(p, sizeof p, b.partSecs); snprintf(t, sizeof t, "%d:%02d of %s     Cycle %d", s / 60, s % 60, p, b.cycle); }
  uiText(g, t, 108);
  t[0] = 0; if (b.state != B_WAIT && b.state != B_BOOT && c.known) snprintf(t, sizeof t, "Level %d dB     FEC %s     Data gaps %u", ampToLevel(c.amp), c.fec, b.underruns); uiText(g, t, 128, C_DIM);
  bool late = b.state == B_STOPPING && b.stopLate;
  uiText(g, late ? "No answer. It may still be transmitting:" : b.note[0] ? b.note : b.heard, 148, C_ACC);
  uiText(g, late ? "switch the camera board off" : b.note[0] ? b.heard : "", 164, C_ACC); g.setTextPadding(0);
}
// ---- what to send ------------------------------------------------------------------------------------------------
inline Box whatRow(int i) { return Box{(int16_t)(4 + (i % 2) * 158), (int16_t)(46 + (i / 2) * 36), 154, 34}; }   // cards on the left, camera on the right
static const Box W_BOTH{4, 162, 312, 34}, W_DONE{4, 202, 312, 36};
// left column: the cards, right column: camera full, camera in the card, playlist files
static const int8_t W_ITEM[] = {CARD_STD, 10, CARD_LIVE, 11, CARD_IMAGE, CARD_VIDEO};
template <class G> void uiWhat(G &g, const Beacon &b) {
  const BCfg &c = b.cfg; g.fillScreen(C_BG); uiHeader(g, "What to send", b); g.setFont(&lgfx::fonts::Font2);
  uiText(g, "Tap a card or the camera", 36, C_DIM);
  static const char *nm[] = {"Standard card", "Camera, full screen", "Live data card", "Camera in the card", "My picture", "My video"};
  for (int i = 0; i < 6; i++) { int k = W_ITEM[i]; bool sel = k >= 10 ? c.cam && c.pip == (k == 11) : c.mono && c.card == k, none = (k == CARD_IMAGE && b.hasImage == 0) || (k == CARD_VIDEO && b.hasVideo == 0);
    char t[32]; snprintf(t, sizeof t, "%s%s", nm[i], none ? ": none" : ""); uiBox(g, whatRow(i), t, sel ? C_SEL : C_BTN, none ? C_DIM : C_TXT); }
  bool sd = c.mono && c.card == CARD_SD, both = c.mono && c.cam;
  uiBox(g, Box{W_BOTH.x, W_BOTH.y, 154, W_BOTH.h}, "uSD playlist", sd ? C_SEL : C_BTN); uiBox(g, Box{162, W_BOTH.y, 154, W_BOTH.h}, both ? "Card and camera: on" : "Card and camera: off", both ? C_SEL : C_BTN);
  uiBox(g, W_DONE, "Done", C_GO);
}
// ---- uSD files ---------------------------------------------------------------------------------------------------
static const Box L_UP{4, 200, 100, 38}, L_DN{110, 200, 100, 38}, L_X{216, 200, 100, 38};
inline Box listRow(int i) { return Box{4, (int16_t)(28 + i * 34), 312, 32}; }
template <class G> void uiSd(G &g, const Beacon &b, int top) {
  g.fillScreen(C_BG); uiHeader(g, "Files to send in turn", b);
  for (int i = 0; i < 5 && top + i < b.nSd; i++) { const Beacon::SdFile &f = b.sd[top + i]; char t[48]; snprintf(t, sizeof t, strlen(f.name) > 38 ? "%.35s..." : "%s", f.name); uiBox(g, listRow(i), t, f.use ? C_SEL : C_BTN, f.ok ? C_TXT : C_DIM); }
  if (!b.nSd) { uiText(g, b.sdBusy ? "Reading the card in the camera board" : b.sdMsg[0] ? b.sdMsg : "No files found", 90, C_ACC); if (!b.sdBusy) { uiText(g, "Test cards (.bin) go in a folder called beacon", 120, C_DIM); uiText(g, "on a FAT32 card in the camera board", 138, C_DIM); } }
  uiBox(g, L_UP, "Up", top ? C_BTN : C_OFF); uiBox(g, L_DN, "Down", top + 5 < b.nSd ? C_BTN : C_OFF); uiBox(g, L_X, "Done", C_GO);
}
// ---- timing --------------------------------------------------------------------------------------------------------
inline Box tMinus(int i) { return Box{4, (int16_t)(28 + i * 34), 50, 32}; }
inline Box tPlus(int i) { return Box{266, (int16_t)(28 + i * 34), 50, 32}; }
static const Box T_PAR{4, 130, 312, 32}, T_AUTO{4, 164, 312, 32}, T_OK{4, 202, 312, 36};
template <class G> void uiTiming(G &g, const Beacon &b) {
  const BCfg &c = b.cfg; g.fillScreen(C_BG); uiHeader(g, "Timing", b);
  const int v[3] = {c.mono, c.cam, c.pause}; static const char *nm[] = {"Card", "Camera", "Pause"};
  for (int i = 0; i < 3; i++) { bool use = i == 2 || v[i]; char t[40], s[16]; secsText(s, sizeof s, v[i]); snprintf(t, sizeof t, "%s: %s", nm[i], v[i] ? s : i == 2 ? "none" : "not used"); uiBox(g, tMinus(i), "-", use ? C_BTN : C_OFF); uiBox(g, tPlus(i), "+", use ? C_BTN : C_OFF); uiBox(g, Box{58, (int16_t)(28 + i * 34), 204, 32}, t, C_BG, use ? C_TXT : C_DIM); }
  uiBox(g, T_PAR, c.parrot ? "Listen and answer in the pauses: on" : "Listen and answer in the pauses: off", c.parrot ? C_SEL : C_BTN);
  if (b.special()) uiBox(g, T_AUTO, c.slot ? "Timed slots are on. Tap to turn them off" : c.mute ? "Silent Parrot is on. Tap to turn it off" : "Beacon switched off remotely. Tap to turn on", C_SEL);
  else uiBox(g, T_AUTO, c.autoTx ? "Start by itself at power-on: on" : "Start by itself at power-on: off", c.autoTx ? C_SEL : C_BTN);
  uiBox(g, T_OK, "Done", C_GO);
}
// ---- settings ------------------------------------------------------------------------------------------------------
inline Box setBox(int i) { return Box{(int16_t)(4 + (i % 2) * 158), (int16_t)(28 + (i / 2) * 34), 154, 32}; }
static const Box S_SAVE{4, 202, 200, 36}, S_OK{208, 202, 108, 36};
template <class G> void uiSettings(G &g, const Beacon &b) {
  const BCfg &c = b.cfg; char t[48]; g.fillScreen(C_BG); snprintf(t, sizeof t, "Settings, beacon %s", b.version); uiHeader(g, t, b);
  snprintf(t, sizeof t, "Call: %s", c.call[0] ? c.call : "tap to enter"); uiBox(g, setBox(0), t, C_BTN, c.call[0] ? C_TXT : C_ACC);
  snprintf(t, sizeof t, "Locator: %s", c.loc[0] ? c.loc : "none"); uiBox(g, setBox(1), t);
  uiBox(g, setBox(2), c.ovl ? "Text on picture: on" : "Text on picture: off"); uiBox(g, setBox(3), c.telem ? "Temperature line: on" : "Temperature line: off");
  uiBox(g, setBox(4), c.flipH ? "Mirror camera: on" : "Mirror camera: off"); uiBox(g, setBox(5), c.flipV ? "Upside down: on" : "Upside down: off");
  if (c.loKhz) snprintf(t, sizeof t, "Mixer LO %u.%03u", (unsigned)(c.loKhz / 1000), (unsigned)(c.loKhz % 1000)); else snprintf(t, sizeof t, "Mixer LO: none"); uiBox(g, setBox(6), t);
  uiBox(g, setBox(7), !c.loKhz ? "Mixer: not used" : c.diff ? "Mixer: difference" : "Mixer: sum", c.loKhz ? C_BTN : C_OFF, c.loKhz ? C_TXT : C_DIM);
  uiBox(g, setBox(8), "Calibrate touch"); uiBox(g, setBox(9), "Swap colours");
  uiBox(g, S_SAVE, b.dirty ? "Save in the beacon" : "All saved in the beacon", b.dirty ? C_SEL : C_OFF, b.dirty ? C_TXT : C_DIM); uiBox(g, S_OK, "Done", C_GO);
}
// ---- a short list of values ------------------------------------------------------------------------------------------
inline Box pickBox(int i) { return Box{(int16_t)(4 + (i % 3) * 105), (int16_t)(36 + (i / 3) * 50), 101, 46}; }
static const Box P_X{4, 202, 312, 36};
template <class G> void uiPick(G &g, const Beacon &b, const char *title, const char *const *v, int n, const char *cur, const char *hint) {
  g.fillScreen(C_BG); uiHeader(g, title, b); for (int i = 0; i < n; i++) uiBox(g, pickBox(i), v[i], strcmp(v[i], cur) ? C_BTN : C_SEL);
  uiText(g, hint, 192, C_DIM); uiBox(g, P_X, "Cancel");
}
// ---- keyboard: keys come from a string, 10 per row ---------------------------------------------------------------------
inline Box keyBox(int i) { return Box{(int16_t)(2 + (i % 10) * 32), (int16_t)(66 + (i / 10) * 34), 29, 31}; }
static const Box K_DEL{2, 204, 100, 34}, K_X{108, 204, 100, 34}, K_OK{214, 204, 104, 34};
template <class G> void uiKeys(G &g, const char *title, const char *val, const char *keys, bool full) {
  if (full) { g.fillScreen(C_BG); g.setFont(&lgfx::fonts::Font2); g.setTextDatum(lgfx::middle_left); g.setTextColor(C_DIM, C_BG); g.drawString(title, 6, 12);
    char k[2] = {0, 0}; for (int i = 0; keys[i]; i++) { k[0] = keys[i]; uiBox(g, keyBox(i), k); }
    uiBox(g, K_DEL, "Delete"); uiBox(g, K_X, "Cancel"); uiBox(g, K_OK, "OK", C_GO); }
  g.fillRoundRect(4, 26, 312, 34, 5, C_OFF); g.setFont(&lgfx::fonts::FreeSansBold12pt7b); g.setTextDatum(lgfx::middle_center); g.setTextColor(C_TXT, C_OFF); g.drawString(val, 160, 43);
}
