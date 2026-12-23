/* S3CYD - a "Cheap Yellow Display" (ESP32-2432S028R) as the touch-screen remote control of an ESP32-S3 camera board running
 * the ESP32-S3-CAM_PDX DATV Beacon by IZ7PDX. The beacon firmware is not changed: the CYD uses its serial console. GPL-3.0
 *
 * Arduino IDE: board "ESP32 Dev Module" (esp32 by Espressif, 3.3.x), library "LovyanGFX". Wiring and settings: config.h
 * For licensed radio amateurs only. You are responsible for staying inside your licence and the band plan. */
#include <Preferences.h>
#define LGFX_ESP32_2432S028          // this display board only (both the ILI9341 and the ST7789 version)
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <LGFX_AUTODETECT.hpp>
#include "driver/gpio.h"
#include "soc/gpio_struct.h"
#include "config.h"
#include "beacon.h"
#include "ui.h"

static LGFX lcd;
static bool getTouch(int &x, int &y) { lgfx::touch_point_t p; if (!lcd.getTouch(&p)) return false; x = p.x; y = p.y; return true; }
static Preferences prefs;
static Beacon bc;
static bool invertCol;

// ---- link ------------------------------------------------------------------------------------------------------------
static void linkWrite(const char *s) { Serial2.print(s); }
static void linkBegin() {
  Serial2.setRxBufferSize(8192);                         // everything the beacon prints at a restart, even while the screen is busy
  Serial2.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
  // The camera board's own USB chip is on the same wire and normally holds it high. The CYD therefore only pulls the wire low (open drain,
  // full strength, to win against that chip) and lets go for a high, so a PC on the camera board's USB port can still use the wire too.
  GPIO.pin[LINK_TX_PIN].pad_driver = 1;
  gpio_pullup_en((gpio_num_t)LINK_TX_PIN); gpio_set_drive_capability((gpio_num_t)LINK_TX_PIN, GPIO_DRIVE_CAP_3); gpio_pullup_en((gpio_num_t)LINK_RX_PIN);
}
static void linkPoll() {
  while (Serial2.available()) bc.feed(Serial2.read(), millis());
  bc.poll(millis());
  bool air = bc.state == B_AIR && bc.live; digitalWrite(LED_R, !air); digitalWrite(LED_G, bc.state != B_IDLE);
}

// ---- screens ---------------------------------------------------------------------------------------------------------
static bool touched(int &x, int &y) {                     // one event per press. Every screen waits here, so the link is always looked after
  static bool down; linkPoll(); bool t = getTouch(x, y);
  if (t && !down) { delay(15); t = getTouch(x, y); if (!t) return false; down = true; return true; }
  if (!t) down = false;
  return false;
}
static bool gone() { return !bc.idle(); }                 // the beacon was started or restarted by someone else: leave the settings screens
static bool editText(const char *title, char *val, size_t cap, const char *keys) {
  char v[24]; strlcpy(v, val, sizeof v); uiKeys(lcd, title, v, keys, true);
  while (!gone()) {
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    size_t l = strlen(v);
    if (K_X.in(x, y)) return false;
    if (K_OK.in(x, y)) { strlcpy(val, v, cap); return true; }
    if (K_DEL.in(x, y) && l) v[l - 1] = 0;
    for (int i = 0; keys[i]; i++) if (keyBox(i).in(x, y) && l < cap - 1 && l < sizeof v - 1) { v[l] = keys[i]; v[l + 1] = 0; }
    uiKeys(lcd, title, v, keys, false);
  }
  return false;
}
static const char *pick(const char *title, const char *const *v, int n, const char *cur, const char *hint) {
  uiPick(lcd, bc, title, v, n, cur, hint);
  while (!gone()) { int x, y; if (!touched(x, y)) { delay(10); continue; } if (P_X.in(x, y)) break; for (int i = 0; i < n; i++) if (pickBox(i).in(x, y)) return v[i]; }
  return nullptr;
}
static bool inUk(uint32_t k) {
  uint32_t half = (uint32_t)bc.cfg.sr * 135 / 200;          // half the width of the signal (roll-off 0.35), kHz
  return (k >= 2310000 + half && k <= 2350000 - half) || (k >= 2390000 + half && k <= 2450000 - half);
}
static bool ukOut() { return UK_HINT && !bc.cfg.loKhz && !inUk(bc.cfg.khz); }
static bool preMade() { return bc.cfg.mono && (bc.cfg.card == CARD_STD || bc.cfg.card == CARD_VIDEO || bc.cfg.card == CARD_SD); }
static bool fecHigh() { const char *f = bc.cfg.fec; return !strcmp(f, "5/6") || !strcmp(f, "8/9") || !strcmp(f, "9/10"); }
static bool mainMsg(char *m, size_t n) {                  // what to say above the start button. True if it may start
  const BCfg &c = bc.cfg; bool can = false; m[0] = 0;
  if (!c.known) strlcpy(m, "Reading the beacon's settings", n);
  else if (!c.call[0]) strlcpy(m, "Enter your callsign in Settings", n);
  else if (!c.mono && !c.cam) strlcpy(m, "Choose what to send", n);
  else {
    can = true;
    if (bc.note[0]) strlcpy(m, bc.note, n);
    else if (c.off) strlcpy(m, "Beacon switched off remotely: see Timing", n);
    else if (c.slot || c.mute) strlcpy(m, c.slot ? "Timed slots are on: see Timing" : "Silent Parrot is on: see Timing", n);
    else if (c.sr < 125 && (preMade() || c.cam)) strlcpy(m, "Below 125 kS: live card or My picture only", n);
    else if (c.sr == 125 && c.mono && c.card == CARD_STD && !fecHigh()) strlcpy(m, "Standard card at 125 kS: use FEC 5/6 or higher", n);
    else if (c.sr > 500 && (c.cam || c.card == CARD_LIVE || c.card == CARD_IMAGE)) strlcpy(m, "No camera or live picture at 1000 kS", n);
    else if (c.loKhz) { uint32_t f = c.diff ? (c.loKhz > c.khz ? c.loKhz - c.khz : c.khz - c.loKhz) : c.loKhz + c.khz; snprintf(m, n, "After the mixer: %u.%03u MHz", (unsigned)(f / 1000), (unsigned)(f % 1000)); }
    else if (ukOut()) strlcpy(m, "Note: outside the UK amateur segments", n);
  }
  return can;
}
static void showMain() { char m[96]; bool can = mainMsg(m, sizeof m); uiMain(lcd, bc, m, can, ukOut()); }

static const int STEPS[] = {10, 20, 30, 60, 120, 300, 600, 900, 1800, 3600};
static int stepTime(int v, bool up, bool zero) {
  const int n = sizeof STEPS / sizeof *STEPS;
  if (up) { for (int s : STEPS) if (s > v) return s; return STEPS[n - 1]; }
  for (int i = n - 1; i >= 0; i--) if (STEPS[i] < v) return STEPS[i];
  return zero ? 0 : STEPS[0];
}
static void setMono(int s) { bc.cfg.mono = s; bc.set("mono", s); }
static void setCam(int s) { bc.cfg.cam = s; bc.set("cam", s); }
static void setPause(int s) { bc.cfg.pause = s; bc.set("pause", s); if (s < 30 && bc.cfg.parrot) { bc.cfg.parrot = false; bc.set("parrot", false); } }
static int alone(int s) { return bc.cfg.mono && bc.cfg.cam && !bc.cfg.pause ? 3600 : s; }   // one thing without a pause: restart it as seldom as possible
static void useCard(int k) {
  int s = alone(bc.cfg.mono ? bc.cfg.mono : bc.cfg.cam ? bc.cfg.cam : 60); bc.cfg.card = k; bc.set("monosrc", CARD_KEY[k]);
  if (bc.cfg.mono != s) setMono(s);
  if (bc.cfg.cam) setCam(0);
}
static void useCam(bool pip) {
  int s = alone(bc.cfg.cam ? bc.cfg.cam : bc.cfg.mono ? bc.cfg.mono : 60); bc.cfg.pip = pip; bc.set("cammode", pip ? "PIP" : "FULL");
  if (bc.cfg.cam != s) setCam(s);
  if (bc.cfg.mono) setMono(0);
}

static void sdScreen() {
  int top = 0; bc.askSd(); bc.changed = true;
  while (!gone()) {
    if (bc.changed) { bc.changed = false; uiSd(lcd, bc, top); }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    if (L_UP.in(x, y) && top) { top -= 5; bc.changed = true; }
    if (L_DN.in(x, y) && top + 5 < bc.nSd) { top += 5; bc.changed = true; }
    for (int i = 0; i < 5 && top + i < bc.nSd; i++) if (listRow(i).in(x, y) && bc.sd[top + i].ok) { bc.sd[top + i].use = !bc.sd[top + i].use; bc.changed = true; }
    if (!L_X.in(x, y)) continue;
    if (bc.sdBusy) continue;
    if (!bc.nSd) return;                                  // no card: leave the playlist as it was
    char l[120] = ""; int n = 0;
    for (int i = 0; i < bc.nSd; i++) if (bc.sd[i].use) {
      if (n == 8 || strlen(l) + strlen(bc.sd[i].name) + 1 > 112) { bc.say("The rest did not fit in the playlist", millis()); break; }   // the beacon takes 8 files and lines of 127 characters
      if (n++) strcat(l, "|");
      strcat(l, bc.sd[i].name);
    }
    if (n) useCard(CARD_SD);
    if (strcmp(l, bc.list)) { bc.set("sdlist", n ? l : "-"); strcpy(bc.list, l); bc.save(); }   // the beacon forgets an unsaved playlist when it starts to transmit
    return;
  }
}
static void whatScreen() {
  bc.askMedia(); bc.changed = true;
  while (!gone()) {
    if (bc.changed) { bc.changed = false; uiWhat(lcd, bc); }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    bool both = bc.cfg.mono && bc.cfg.cam;
    if (W_DONE.in(x, y)) return;
    for (int i = 0; i < 6; i++) if (whatRow(i).in(x, y)) { int k = W_ITEM[i]; if (k >= 10) useCam(k == 11); else if (!(k == CARD_IMAGE && !bc.hasImage) && !(k == CARD_VIDEO && !bc.hasVideo)) useCard(k); bc.changed = true; }
    if (W_BOTH.in(x, y)) {
      if (x < 160) sdScreen();
      else if (both) setCam(0); else { int s = bc.cfg.mono ? bc.cfg.mono : bc.cfg.cam; if (s > 300 || !s) s = 60; setMono(s); setCam(s); }   // in turns: a sensible time each
      bc.changed = true;
    }
  }
}
static void timingScreen() {
  bc.changed = true;
  while (!gone()) {
    if (bc.changed) { bc.changed = false; uiTiming(lcd, bc); }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    BCfg &c = bc.cfg;
    if (T_OK.in(x, y)) return;
    for (int i = 0; i < 3; i++) {
      bool up = tPlus(i).in(x, y); if (!up && !tMinus(i).in(x, y)) continue;
      if (i == 0 && c.mono) setMono(stepTime(c.mono, up, false)); else if (i == 1 && c.cam) setCam(stepTime(c.cam, up, false)); else if (i == 2) setPause(stepTime(c.pause, up, true));
    }
    if (T_PAR.in(x, y)) { c.parrot = !c.parrot; bc.set("parrot", c.parrot); if (c.parrot && c.pause < 30) setPause(60); }
    if (T_AUTO.in(x, y)) {
      if (!bc.special()) { c.autoTx = !c.autoTx; bc.set("auto", c.autoTx); }
      else { if (c.slot) { c.slot = false; bc.set("slot", false); } else if (c.mute) { c.mute = false; bc.set("mute", false); } else { c.off = false; bc.set("toff", false); } bc.save(); }   // these only count once saved
    }
    bc.changed = true;
  }
}
static void calibrate() {
  uint16_t c[8]; lcd.fillScreen(C_BG); uiText(lcd, "Touch the tip of each arrow", 120); lcd.calibrateTouch(c, C_ACC, C_BG, 20); prefs.putBytes("cal", c, sizeof c);
}
static void settingsScreen() {
  bc.changed = true;
  while (!gone()) {
    if (bc.changed) { bc.changed = false; uiSettings(lcd, bc); }
    int x, y; if (!touched(x, y)) { delay(10); continue; }
    BCfg &c = bc.cfg; char v[20]; bc.changed = true;
    if (S_OK.in(x, y)) return;
    if (S_SAVE.in(x, y) && bc.dirty) bc.save();
    if (setBox(0).in(x, y)) { strlcpy(v, c.call, sizeof v); if (editText("Your callsign", v, sizeof c.call, "1234567890QWERTYUIOPASDFGHJKL/ZXCVBNM-") && strlen(v) >= 3) { strlcpy(c.call, v, sizeof c.call); bc.set("call", v); } }
    if (setBox(1).in(x, y)) { strlcpy(v, c.loc, sizeof v); if (editText("QTH locator, 4 or 6 characters", v, 7, "1234567890QWERTYUIOPASDFGHJKLZXCVBNM")) { strlcpy(c.loc, v, sizeof c.loc); bc.set("loc", v[0] ? v : "-"); } }
    if (setBox(2).in(x, y)) { c.ovl = !c.ovl; bc.set("ovl", c.ovl); }
    if (setBox(3).in(x, y)) { c.telem = !c.telem; bc.set("telem", c.telem); }
    if (setBox(4).in(x, y)) { c.flipH = !c.flipH; bc.set("camh", c.flipH); }
    if (setBox(5).in(x, y)) { c.flipV = !c.flipV; bc.set("camv", c.flipV); }
    if (setBox(6).in(x, y)) { snprintf(v, sizeof v, "%u.%03u", (unsigned)(c.loKhz / 1000), (unsigned)(c.loKhz % 1000)); if (editText("Mixer oscillator in MHz, 0 = no mixer", v, 11, "1234567890.")) { c.loKhz = (uint32_t)(atof(v) * 1000.0 + 0.5); bc.set("lo", v[0] ? v : "0"); } }
    if (setBox(7).in(x, y) && c.loKhz) { c.diff = !c.diff; bc.set("xvtr", c.diff ? "DIFF" : "SUM"); }
    if (setBox(8).in(x, y)) calibrate();
    if (setBox(9).in(x, y)) { invertCol = !invertCol; lcd.invertDisplay(invertCol); prefs.putBool("inv", invertCol); }
  }
}
static void mainTap(int x, int y) {
  BCfg &c = bc.cfg; if (!c.known) return;
  bc.note[0] = 0;
  if (B_WHAT.in(x, y)) whatScreen();
  else if (B_TIME.in(x, y)) timingScreen();
  else if (B_SET.in(x, y)) settingsScreen();
  else if (B_FREQ.in(x, y)) {
    char v[16]; snprintf(v, sizeof v, "%u.%03u", (unsigned)(c.khz / 1000), (unsigned)(c.khz % 1000));
    if (editText("Frequency in MHz, 2300 to 2450", v, 9, "1234567890.")) {
      uint32_t k = (uint32_t)(atof(v) * 1000.0 + 0.5);
      if (k >= 2300000 && k <= 2450000) { c.khz = k; snprintf(v, sizeof v, "%u.%03u", (unsigned)(k / 1000), (unsigned)(k % 1000)); bc.set("freq", v); } else bc.say("Frequency not changed: outside the range", millis());
    }
  } else if (B_SR.in(x, y)) {
    static const char *const v[] = {"125", "250", "333", "500", "1000", "100", "66", "50", "40"}; char cur[8]; snprintf(cur, sizeof cur, "%d", c.sr);
    const char *p = pick("Symbol rate, kS", v, 9, cur, "Camera and live card: 125 to 500 kS"); if (p) { c.sr = atoi(p); bc.set("sr", p); }
  } else if (B_FEC.in(x, y)) {
    static const char *const v[] = {"1/2", "3/5", "2/3", "3/4", "4/5", "5/6", "8/9", "9/10"};
    const char *p = pick("FEC", v, 8, c.fec, "Lower: more robust. Higher: better picture"); if (p) { strlcpy(c.fec, p, sizeof c.fec); bc.set("fec", p); }
  } else if (B_LDN.in(x, y) || B_LUP.in(x, y)) {
    int d = B_LUP.in(x, y) ? 1 : -1, l = ampToLevel(c.amp) + d;
    while (l > -40 && l < -5 && levelToAmp(l) == c.amp) l += d;                // at the bottom end several dB steps are the same to the beacon
    if (l >= -40 && l <= -5) { c.amp = levelToAmp(l); bc.set("level", l); }
  } else if (B_GO.in(x, y)) { char m[96]; if (mainMsg(m, sizeof m)) bc.start(millis()); }
}

void setup() {
  linkBegin(); bc.begin(linkWrite);                       // first of all, so that nothing the beacon says at power-on is missed
  Serial.begin(115200);
  pinMode(LED_R, OUTPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT); digitalWrite(LED_B, HIGH); digitalWrite(LED_R, HIGH); digitalWrite(LED_G, HIGH);
  lcd.init(); lcd.setRotation(1); lcd.setBrightness(200);
  if (lcd.width() < lcd.height()) lcd.setRotation(0);
  prefs.begin("s3cyd", false); invertCol = prefs.getBool("inv", false); if (invertCol) lcd.invertDisplay(true);
  uint16_t cal[8]; bool haveCal = prefs.getBytes("cal", cal, sizeof cal) == sizeof cal;
  if (!haveCal) { Preferences old; if (old.begin("c5cyd", true)) { haveCal = old.getBytes("cal", cal, sizeof cal) == sizeof cal; invertCol = old.getBool("inv", false); old.end(); if (invertCol) lcd.invertDisplay(true); } }   // this CYD was a C5CYD player before
  if (haveCal) lcd.setTouchCalibrate(cal);
  lcd.fillScreen(C_BG); uiText(lcd, "Beacon remote " APP_VERSION, 100); uiText(lcd, "Hold the screen now to calibrate the touch", 130);
  for (int i = 0, h = 0; i < 25; i++) { int x, y; linkPoll(); h = getTouch(x, y) ? h + 1 : 0; if (h > 12) { while (getTouch(x, y)) delay(20); calibrate(); break; } delay(60); }
  Serial.printf("S3CYD %s, %u bytes free\n", APP_VERSION, (unsigned)ESP.getFreeHeap());
}

void loop() {
  static int shown = -1; static uint32_t last;             // which of the three screens is up: 0 no contact, 1 main, 2 busy
  int x, y; bool tap = touched(x, y);
  int want = bc.state == B_UNKNOWN ? 0 : bc.idle() ? 1 : 2; static BState was;
  if (want == 2 && (was == B_WAIT) != (bc.state == B_WAIT)) shown = -1;         // the big button says CANCEL or STOP
  was = bc.state;
  if (tap && (want == shown || (want == 2 && B_STOP.in(x, y)))) {
    if (want == 0 && U_GO.in(x, y)) { bc.note[0] = 0; bc.stop(millis()); }
    else if (want == 1) { mainTap(x, y); shown = -1; }
    else if (want == 2 && B_STOP.in(x, y)) { bc.note[0] = 0; bc.stop(millis()); }
    return;
  }
  bool full = want != shown;
  if (full || bc.changed || (want == 2 && millis() - last > 500)) {
    bc.changed = false; last = millis(); if (full) lcd.fillScreen(C_BG);
    if (want == 0) uiConnect(lcd, bc); else if (want == 1) showMain(); else uiAir(lcd, bc, millis(), full);
    shown = want;
  }
  delay(10);
}
