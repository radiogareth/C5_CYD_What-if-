// beacon.h - talks to the unmodified ESP32-S3-CAM_PDX DATV Beacon firmware (IZ7PDX, v1.2.0 and v1.3.0) over its serial console.
// Plain C++ with no Arduino in it, so it can also be run on a PC against a simulated beacon. GPL-3.0
//
// Two facts about the beacon shape everything here:
//  - ANY character it receives while transmitting, listening or counting down stops it. So nothing is ever sent then, except to stop it.
//  - It only answers commands while it is idle. An answer to INFO is therefore proof that it is not transmitting.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum BState { B_UNKNOWN, B_BOOT, B_IDLE, B_WAIT, B_STARTING, B_AIR, B_PAUSE, B_LISTEN, B_STOPPING };
enum BCard { CARD_STD, CARD_LIVE, CARD_IMAGE, CARD_VIDEO, CARD_SD, CARD_N };
static const char *const CARD_KEY[CARD_N] = {"STD", "LIVE", "IMAGE", "VIDEO", "SD"};

struct BCfg {
  bool known = false, autoTx = false, pip = false, ovl = true, telem = true, flipH = false, flipV = false, parrot = false, diff = false;
  bool mute = false, slot = false, off = false;          // silent Parrot, timed slots, "beacon off" by remote control
  uint32_t khz = 2375000, loKhz = 0; int sr = 333, amp = 200, card = CARD_STD, mono = 60, cam = 60, pause = 0, led = 0;
  char fec[6] = "3/4", call[16] = "", loc[8] = "";
};

#define BEACON_AMP_MAX 480
inline int levelToAmp(int db) { return (int)(BEACON_AMP_MAX * pow(10.0, db / 20.0) + 0.5); }
inline int ampToLevel(int a) { return (int)lround(20.0 * log10((double)(a < 1 ? 1 : a) / BEACON_AMP_MAX)); }

struct Beacon {
  void (*write)(const char *) = nullptr;
  BState state = B_UNKNOWN; BCfg cfg;
  char version[12] = "", what[48] = "", note[72] = "", heard[56] = "";
  uint32_t noteAt = 0, partAt = 0, airAt = 0, temp10 = 0; int partSecs = 0, cycle = 0, waitSecs = 0; unsigned underruns = 0;
  bool dirty = false, changed = true, live = false;      // dirty: settings not saved in the beacon; changed: draw the screen again; live: this part really is on air
  bool stopLate = false;                                 // asked to stop but it has not answered
  // uSD card in the camera board, and pictures stored in its flash
  struct SdFile { char name[48]; bool ok, use; }; SdFile sd[16]; int nSd = 0; bool sdBusy = false; char sdMsg[48] = "";
  char list[120] = "";                                   // names in the playlist, separated by |
  int hasVideo = -1, hasImage = -1;                      // -1 not known

  // ---- what the screen asks for ----------------------------------------------------------------------------
  void begin(void (*w)(const char *)) { write = w; }
  bool idle() const { return state == B_IDLE; }
  bool special() const { return cfg.mute || cfg.slot || cfg.off; }
  bool pending() const { return nq || inFlight; }
  void stop(uint32_t now) {                              // also used to make contact
    nq = 0; inFlight = false; state = B_STOPPING; stopAt = now; lastStop = now; stopLate = false; waitSecs = 0; changed = true;
    write("\n");
  }
  void set(const char *key, const char *val) {
    char c[128]; if (!idle() || snprintf(c, sizeof c, "SET %s %s", key, val) >= (int)sizeof c) return;
    size_t k = strlen(key) + 5;
    for (int i = 0; i < nq; i++) if (!strncmp(q[i], c, k)) { strcpy(q[i], c); return; }   // not sent yet: only the last value matters
    push(c); dirty = true; changed = true;
  }
  void set(const char *key, int v) { char t[12]; snprintf(t, sizeof t, "%d", v); set(key, t); }
  void set(const char *key, bool v) { set(key, v ? "ON" : "OFF"); }
  void save() { if (idle()) push("SAVE"); }
  void start(uint32_t now) { if (!idle()) return; push("BEACON"); note[0] = 0; heard[0] = 0; (void)now; }
  void askConfig() { push("CONFIG"); push("EXT"); push("INFO"); }          // INFO: its OK shows that the answers before it are complete
  void askSd() { if (!idle()) return; nSd = 0; sdMsg[0] = 0; sdBusy = true; push("SDINFO"); push("INFO"); }
  void askMedia() { if (idle()) { push("MEDIA"); push("INFO"); } }
  void say(const char *m, uint32_t now) { snprintf(note, sizeof note, "%s", m); noteAt = now; changed = true; }

  // ---- called often ----------------------------------------------------------------------------------------
  void poll(uint32_t now) {
    if (state == B_IDLE) {
      if (inFlight && now - sentAt > 20000) { lost(now, "The beacon stopped answering"); return; }
      if (!inFlight && nq) send(now);
      else if (!inFlight && now - heardAt > 20000) { push("INFO"); send(now); }        // still there? Also brings the temperature
    } else if (state == B_STOPPING) {
      if (now - lastStop > 1000) { lastStop = now; write("\nINFO\n"); }
      if (!stopLate && now - stopAt > 15000) { stopLate = true; changed = true; }
    } else if (state == B_BOOT || state == B_STARTING) {
      if (now - stateAt() > 45000) lost(now, "The beacon went quiet while starting");
    } else if (state == B_AIR || state == B_PAUSE || state == B_LISTEN) {
      if (partSecs && now - partAt > (partSecs + 60) * 1000u && now - heardAt > 60000) lost(now, "Nothing heard from the beacon");
    }
  }
  void feed(char c, uint32_t now) {
    if (c == '\n') { line[n] = 0; if (n) parse(line, now); n = 0; }
    else if (c >= 32 && c < 127 && n < sizeof line - 1) line[n++] = c;                  // accented letters are left out
  }

 private:
  char q[16][128]; int nq = 0; bool inFlight = false; char cur[128] = "";
  uint32_t sentAt = 0, heardAt = 0, stopAt = 0, lastStop = 0; char line[700]; size_t n = 0; uint32_t newLo = 0; bool newDiff = false, planned = false, sdSent = false;
  uint32_t stateAt() const { return sentAt > heardAt ? sentAt : heardAt; }

  void push(const char *c) { if (nq < 16) snprintf(q[nq++], sizeof q[0], "%s", c); }
  void send(uint32_t now) {
    strcpy(cur, q[0]); nq--; memmove(q[0], q[1], nq * sizeof q[0]);
    sentAt = now; if (!strcmp(cur, "SDINFO")) sdSent = true;
    write(cur); write("\n");
    if (!strcmp(cur, "BEACON")) { to(B_STARTING); what[0] = 0; partSecs = 0; airAt = 0; nq = 0; }
    else inFlight = !(!strcmp(cur, "CONFIG") || !strcmp(cur, "EXT") || !strcmp(cur, "SDINFO") || !strcmp(cur, "MEDIA"));   // these have no OK
  }
  void to(BState s) { if (s != state) { state = s; changed = true; } if (s != B_AIR) live = false; }
  void lost(uint32_t now, const char *m) { nq = 0; inFlight = false; sdBusy = false; cfg.known = false; to(B_UNKNOWN); say(m, now); }
  void ready() { nq = 0; inFlight = false; stopLate = false; waitSecs = 0; to(B_IDLE); if (!cfg.known) askConfig(); }

  static bool starts(const char *l, const char *p) { return !strncmp(l, p, strlen(p)); }
  static const char *after(const char *l, const char *p) { const char *s = strstr(l, p); return s ? s + strlen(p) : nullptr; }
  static void word(char *out, size_t cap, const char *s) { size_t i = 0; while (s && *s && *s != ' ' && i < cap - 1) out[i++] = *s++; out[i] = 0; }
  static uint32_t khz(const char *s) { return (uint32_t)(atof(s) * 1000.0 + 0.5); }

  // the beacon speaks Italian: the messages that matter, in English
  const char *english(const char *l) {
    static const char *const t[][2] = {
      {"bitrate troppo basso", "Symbol rate too low for live pictures"}, {"il file ES richiede", "That card needs a higher symbol rate or FEC"},
      {"immagine di sfondo assente", "The beacon has no background picture"}, {"file ES", "The beacon has no test card stored"},
      {"video personalizzato assente", "No video stored: sending the test card"}, {"immagine personalizzata assente", "No picture stored: sending the test card"},
      {"scaletta microSD", "No usable uSD file: sending the stored card"}, {"file non trasmissibile", "A uSD file does not fit this symbol rate"}, {"saltato:", "A uSD file could not be read"},
      {"camera non disponibile", "No camera picture: sending the test card"}, {"non disponibile a", "No live pictures at 1000 kS: sending the card"},
      {"niente da trasmettere", "Nothing to send: choose what to send"}, {"nessun segmento", "Nothing could be sent, so it stopped"},
      {"ora sconosciuta", "Timed slots need the time: GPS or Wi-Fi"}, {"sintonia", "The beacon could not tune"}, {"salvataggio", "The beacon could not save"}, {"memoria", "The beacon ran out of memory"}};
    for (auto &r : t) if (strstr(l, r[0])) return r[1];
    return nullptr;
  }
  void parseCfg(const char *l) {
    const char *p;
    if ((p = after(l, "CFG SR "))) cfg.sr = atoi(p);
    cfg.loKhz = newLo; if (newLo) cfg.diff = newDiff; newLo = 0;
    if ((p = after(l, "auto "))) cfg.autoTx = starts(p, "ON");
    if ((p = after(l, "freq "))) cfg.khz = khz(p);
    if ((p = after(l, "FEC "))) word(cfg.fec, sizeof cfg.fec, p);
    if ((p = after(l, "(amp "))) cfg.amp = atoi(p);
    if ((p = after(l, "monoscopio "))) { for (int i = 0; i < CARD_N; i++) { size_t k = strlen(CARD_KEY[i]); if (!strncmp(p, CARD_KEY[i], k) && p[k] == ' ') { cfg.card = i; cfg.mono = atoi(p + k); } } }
    if ((p = after(l, ", camera "))) { cfg.pip = starts(p, "PIP"); if ((p = strchr(p, ' '))) cfg.cam = atoi(p); }
    if ((p = after(l, "pausa "))) cfg.pause = atoi(p);
    if ((p = after(l, "sovrimpressione "))) cfg.ovl = starts(p, "ON");
    if ((p = after(l, "LED "))) cfg.led = starts(p, "OFF") ? 2 : starts(p, "MIN") ? 1 : 0;
    if ((p = after(l, "telemetria "))) cfg.telem = starts(p, "ON");
    if ((p = after(l, "QRZ "))) { word(cfg.call, sizeof cfg.call, p); if (!strcmp(cfg.call, "NOCALL")) cfg.call[0] = 0; }
    if ((p = after(l, "LOC "))) { word(cfg.loc, sizeof cfg.loc, p); if (cfg.loc[0] == '-') cfg.loc[0] = 0; }
    if ((p = after(l, "| camera"))) { cfg.flipH = strstr(p, "ribaltata H"); cfg.flipV = strstr(p, "ribaltata V"); }
    cfg.known = true; changed = true;
  }
  void parsePlaylist(const char *p) {                     // names may contain spaces, but always end in .bin
    list[0] = 0;
    while (*p == ' ') p++;
    while (*p) {
      const char *e = p; while (*e && !(e[0] == '.' && (e[1] | 32) == 'b' && (e[2] | 32) == 'i' && (e[3] | 32) == 'n' && (e[4] == ' ' || !e[4]))) e++;
      if (!*e) break;
      size_t u = strlen(list), k = e + 4 - p; if (u + k + 2 > sizeof list) break;
      if (u) list[u++] = '|';
      memcpy(list + u, p, k); list[u + k] = 0; p = e + 4; while (*p == ' ') p++;
    }
  }
 public:
  bool inList(const char *name) const {
    size_t k = strlen(name); for (const char *p = list; *p;) { const char *e = strchr(p, '|'); size_t m = e ? (size_t)(e - p) : strlen(p); if (m == k && !strncmp(p, name, k)) return true; p += m; if (*p) p++; }
    return false;
  }
 private:
  void reply(bool ok, const char *l, uint32_t now) {
    bool info = !strcmp(cur, "INFO"); inFlight = false; if (info && sdSent) { sdSent = false; sdBusy = false; changed = true; }
    if (ok) { if (!strcmp(cur, "SAVE")) { dirty = false; say("Saved in the beacon", now); } return; }
    nq = 0; sdBusy = sdSent = false;                       // never go on to transmit after a refused setting
    const char *e = english(l); say(e ? e : "The beacon refused that setting", now); askConfig();
  }
  void sdLine(const char *l) {
    if (starts(l, "SD ERR")) { snprintf(sdMsg, sizeof sdMsg, "No uSD card found in the camera board"); return; }
    if (starts(l, "SD nessun .bin")) { snprintf(sdMsg, sizeof sdMsg, "No .bin files in its /beacon folder"); return; }
    int i, used = 0; char st[4]; if (sscanf(l, "SD %d %3s %n", &i, st, &used) != 2 || !used || nSd >= 16) return;
    const char *p = l + used, *e = strstr(p, ".bin  "); if (!e) e = strstr(p, ".BIN  ");
    if (!e || e + 4 - p >= (int)sizeof sd[0].name) return;
    SdFile &f = sd[nSd++]; snprintf(f.name, sizeof f.name, "%.*s", (int)(e + 4 - p), p); f.ok = !strcmp(st, "OK"); f.use = inList(f.name);
  }
  void onAir(uint32_t now, int secs) { partSecs = secs; partAt = now; if (!airAt) airAt = now; to(B_AIR); live = false; changed = true; }

  void parse(const char *l, uint32_t now) {
    const char *p; heardAt = now; char t[72];
    bool stopping = state == B_STOPPING;
    // start-up and restarts
    if (starts(l, "=== ESP32-S3")) {
      if (!planned) { if (state == B_AIR || state == B_PAUSE || state == B_LISTEN) say("The beacon restarted by itself", now); dirty = false; }
      planned = false; nq = 0; inFlight = false; sdBusy = false; newLo = 0;
      if ((p = after(l, " - v"))) { p--; word(version, sizeof version, p); }
      if (!stopping && state != B_STARTING && state != B_LISTEN && state != B_PAUSE) to(B_BOOT);
      return;
    }
    if (starts(l, "RIAVVIO per TX") || starts(l, "comando dopo il riavvio")) {
      if (l[0] == 'R') { planned = true; nq = 0; inFlight = false; }
      if (!stopping) { if (strstr(l, "CONFIGMODE")) to(B_BOOT); else if (state == B_IDLE || state == B_UNKNOWN || state == B_BOOT || state == B_AIR) to(B_STARTING); }
      return;
    }
    // settings: printed at every start and after every SET. While more changes are waiting to be sent the answer is already out of date
    const char *c = starts(l, "OK ") ? l + 3 : l;
    if (starts(c, "CFG transverter")) { if ((p = after(c, "OL "))) newLo = khz(p); newDiff = strstr(c, "|OL-IF|"); }
    else if (starts(c, "CFG SR")) { if (!nq || !cfg.known) parseCfg(c); else newLo = 0; }
    else if (starts(c, "CFG Parrot ")) { if (!nq) cfg.parrot = starts(c + 11, "ON"); changed = true; }
    else if (starts(c, "EXT Parrot Muto ")) { cfg.mute = starts(c + 16, "ON"); }
    else if (starts(c, "EXT GPS ")) { if ((p = after(c, "| slot "))) cfg.slot = starts(p, "ON"); }
    else if (starts(c, "EXT scaletta SD")) { if ((p = after(c, "):"))) parsePlaylist(p); }
    else if (starts(c, "TELE O")) { cfg.off = strstr(c, "| BEACON OFF"); }
    else if (starts(c, "TEMP chip ")) { temp10 = (uint32_t)(atof(c + 10) * 10); changed = true; }
    else if (starts(c, "SD ")) { sdLine(c); changed = true; }
    else if (starts(c, "MEDIA video personalizzato")) { hasVideo = strstr(c, "H.26") ? 1 : 0; changed = true; }
    else if (starts(c, "MEDIA immagine personalizzata")) { hasImage = strstr(c, "320x240") ? 1 : 0; changed = true; }
    // idle
    if (starts(l, "OK modo configurazione") || starts(l, "AUTO TX OFF") || starts(l, "AUTO TX annullata") || starts(l, "BEACON pausa fermata") || starts(l, "TELE WIFI SETUP fermato") || starts(l, "SLOT ERR")) {
      if (starts(l, "SLOT ERR")) say(english("ora sconosciuta"), now);
      ready(); return;
    }
    if (starts(l, "OK v")) {                               // the answer to INFO: only given when idle
      word(version, sizeof version, l + 3);
      if (state != B_IDLE) { ready(); return; }
    }
    if (inFlight && starts(l, "OK ")) { reply(true, l, now); return; }
    if (inFlight && starts(l, "ERR ") && strcmp(cur, "INFO")) {   // v1.2.0 does not know EXT and SDINFO, sent just before an INFO
      reply(false, l, now); return; }
    if (stopping) return;                                  // whatever it was doing, it has been told to stop
    if (starts(l, "AUTO TX ON") || starts(l, "AUTO TX tra ")) { p = after(l, " tra "); waitSecs = p ? atoi(p) : 0; partAt = now; to(B_WAIT); changed = true; return; }
    if (starts(l, "BEACON ciclo ")) {                      // BEACON ciclo 1: camera 2375.000 MHz SR 333 kS FEC 3/4 livello -7.6 dB per 60 s
      cycle = atoi(l + 13); p = after(l, " per "); int secs = p ? atoi(p) : 0;
      if ((p = after(l, ": "))) what4(p);
      onAir(now, secs); return;
    }
    if (starts(l, "LIVE TS")) { partAt = now; if (state == B_AIR) live = true; changed = true; return; }
    if (starts(l, "TX ON PARROT")) { char w[16]; word(w, sizeof w, after(l, "risposta a ")); snprintf(what, sizeof what, "Answering %s", w); p = after(l, " per "); onAir(now, p ? atoi(p) : 0); return; }
    if (starts(l, "TX ON")) { snprintf(what, sizeof what, "Test transmission"); p = after(l, " per "); onAir(now, p ? atoi(p) : 0); return; }
    if (starts(l, "BEACON TX OFF") || starts(l, "TX OFF")) {
      if ((p = after(l, "buffer vuoto "))) underruns += atoi(p);
      if ((p = after(l, "TEMP ")) && atof(p) > 0) temp10 = (uint32_t)(atof(p) * 10);
      partSecs = 0; to(B_STARTING); return;
    }
    if (starts(l, "BEACON pausa ")) { partSecs = atoi(l + 13); partAt = now; to(strstr(l, "Parrot") ? B_LISTEN : B_PAUSE); return; }
    if (starts(l, "PARROT ascolto su")) { p = after(l, " per "); partSecs = p ? atoi(p) : 0; partAt = now; to(B_LISTEN); changed = true; return; }
    if (starts(l, "MUTE Parrot") || starts(l, "TELE BEACON OFF") || (starts(l, "SLOT ") && strstr(l, "ascolto"))) { to(B_LISTEN); return; }
    if (starts(l, "PARROT nominativo ")) { char w[16]; word(w, sizeof w, l + 18); snprintf(heard, sizeof heard, "Heard %s", w); changed = true; return; }
    if (starts(l, "PARROT QSO ")) {                        // PARROT QSO 1: QSO M0ABC | MER 18.6dB  D9.1 | RF -30dBFS 333kS 3/4 | ...
      char w[16] = "", m[10] = ""; if ((p = after(l, ": QSO "))) word(w, sizeof w, p); if ((p = after(l, "MER "))) word(m, sizeof m, p);
      snprintf(heard, sizeof heard, "Heard %s  MER %s", w, m); changed = true; return;
    }
    if (starts(l, "BEACON ") || starts(l, "LIVE ") || (starts(l, "ERR ") && !strstr(l, "sconosciuto"))) {
      bool summary = strstr(l, "nessun segmento"); if (strstr(l, "camera non disponibile") || strstr(l, "non disponibile a")) snprintf(what, sizeof what, "Standard test card"); const char *e = english(l);
      if (e && !(summary && note[0] && now - noteAt < 5000)) say(e, now);
      if (!e && strstr(l, "ERR ")) { snprintf(t, sizeof t, "Beacon: %.60s", after(l, "ERR ")); say(t, now); }
    }
  }
  void what4(const char *p) {                              // the beacon's name for what it is sending
    if (starts(p, "monoscopio")) snprintf(what, sizeof what, "%s", cfg.card == CARD_SD ? "uSD playlist" : cfg.card == CARD_VIDEO ? "My video" : "Standard test card");
    else if (starts(p, "camera in PiP") || starts(p, "PiP") || strstr(p, "PiP")) snprintf(what, sizeof what, "Camera in the test card");
    else if (starts(p, "camera")) snprintf(what, sizeof what, "Camera, full screen");
    else snprintf(what, sizeof what, "%s", cfg.card == CARD_IMAGE ? "My picture" : "Live data card");
  }
};
