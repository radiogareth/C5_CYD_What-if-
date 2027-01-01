// net.h - Wi-Fi: takes the time from the router and serves the settings page (web_page.h). GPL-3.0
// The Wi-Fi is switched off while the C5 is transmitting: it shares the 13 cm band, and the memory and timing are better used by the stream.
// Nothing here can start a transmission or change the level: that is only done at the screen.
#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <esp_sntp.h>
#include <time.h>
#include "web_page.h"

#define NET_NAME  "c5cyd"                                  // http://c5cyd.local
#define SETUP_SSID "C5CYD-setup"
#define DEF_TZ    "GMT0BST,M3.5.0/1,M10.5.0"               // UK

enum NetState { NET_OFF, NET_JOINING, NET_ON, NET_SETUP, NET_PAUSED };
static WebServer web(80);
static DNSServer dns;
static NetState netState = NET_OFF;
static bool wifiOn, webChanged;                            // webChanged: the page changed something, draw the screen again
static char wifiSsid[33], wifiPass[65], setupPass[9], tz[48] = DEF_TZ, netIp[16];
static char ntpA[16], ntpB[16];                            // SNTP keeps pointers to these
static char trySsid[33], tryPass[65], tryMsg[72];          // a network typed on the page: saved only once it has been joined
static int trying;                                         // 0 no, 1 asked, 2 joining, 3 joined
static uint32_t netSince, trySince;

// ---- time ------------------------------------------------------------------------------------------------------
static bool clockText(char *out, size_t n, const char *fmt) {
  time_t t = time(nullptr); struct tm m; out[0] = 0;
  if (t < 1700000000) return false;                        // not set yet
  localtime_r(&t, &m); return strftime(out, n, fmt, &m) > 0;
}
static void startClock() {                                 // the router's advertised time server, then the router itself, then the internet
  const ip_addr_t *d = esp_sntp_getserver(0); ntpB[0] = 0;
  strlcpy(ntpA, WiFi.gatewayIP().toString().c_str(), sizeof ntpA);
  if (d && !ip_addr_isany(d)) { char t[48]; ipaddr_ntoa_r(d, t, sizeof t); if (strlen(t) < sizeof ntpA && strcmp(t, ntpA)) { strlcpy(ntpB, ntpA, sizeof ntpB); strlcpy(ntpA, t, sizeof ntpA); } }
  if (ntpB[0]) configTzTime(tz, ntpA, ntpB, "pool.ntp.org"); else configTzTime(tz, ntpA, "pool.ntp.org");
}
static void setZone(const char *z) { strlcpy(tz, z, sizeof tz); setenv("TZ", tz, 1); tzset(); }

// ---- the page's requests -----------------------------------------------------------------------------------------
static void jstr(String &o, const char *s) {
  o += '"';
  for (; *s; s++) { uint8_t c = *s; if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c < 32) { char t[8]; snprintf(t, sizeof t, "\\u%04x", c); o += t; } else o += (char)c; }
  o += '"';
}
static void jkey(String &o, const char *k, const char *v) { if (o.length() > 1) o += ','; jstr(o, k); o += ':'; jstr(o, v); }
static void jkey(String &o, const char *k, long v) { if (o.length() > 1) o += ','; jstr(o, k); o += ':'; o += v; }
static void sendJson(const String &o) { web.sendHeader("Cache-Control", "no-store"); web.send(200, "application/json", o); }
static bool fromPage() {                                   // other web sites cannot add this header, so they cannot change the settings
  if (web.header("X-C5CYD") == "1") return true;
  web.send(403, "text/plain", "Please use the settings page"); return false;
}
static void webState() {
  String o = "{"; o.reserve(3000 + nFiles * 40); char t[40];
  jkey(o, "version", APP_VERSION); jkey(o, "link", (long)ui.link); jkey(o, "setup", (long)(netState == NET_SETUP)); jkey(o, "ip", netIp); jkey(o, "ssid", wifiSsid);
  clockText(t, sizeof t, "%H:%M:%S  %a %d %b %Y"); jkey(o, "time", t); jkey(o, "tz", tz);
  jkey(o, "call", ui.call); jkey(o, "band6", (long)ui.band6); jkey(o, "f13", (long)f13); jkey(o, "f6", (long)f6); jkey(o, "ofs13", (long)ofsKhz(0)); jkey(o, "ofs6", (long)ofsKhz(1)); jkey(o, "sr", (long)ui.sr);
  jkey(o, "repeat", (long)(ui.repeat == 1 && ui.kind ? 2 + ui.kind : ui.repeat)); jkey(o, "hold", (long)ui.hold); jkey(o, "ant", (long)ui.ant); jkey(o, "dry", (long)ui.dry); jkey(o, "file", ui.file); jkey(o, "msg", ui.msg); jkey(o, "trying", (long)trying); jkey(o, "wifi", tryMsg);
  o += ",\"files\":["; for (int i = 0; i < nFiles; i++) { if (i) o += ','; jstr(o, names[i]); } o += "]}";
  sendJson(o);
}
// Everything is checked first and only then used, so a wrong value never leaves half of the changes behind
static const char *applySettings() {
  String call = web.arg("call"), z = web.arg("tz"), file = web.arg("file"); call.trim(); call.toUpperCase();
  auto mhz = [](const char *k) { return (uint32_t)(web.arg(k).toDouble() * 1000.0 + 0.5); };
  uint32_t n13 = mhz("f13"), n6 = mhz("f6"), sr = web.arg("sr").toInt(); int rep = web.arg("repeat").toInt(), ant = web.arg("ant").toInt(), hold = web.arg("hold").toInt(), k = -1;
  for (const char *a : {"call", "tz", "file", "f13", "f6", "ofs13", "ofs6", "sr", "repeat", "hold", "ant", "band6", "dry"}) if (!web.hasArg(a)) return "Something is missing: reload the page";
  if (call.length() >= sizeof ui.call) return "The callsign is too long";
  for (char c : call) if (!isalnum((uint8_t)c) && c != '/') return "The callsign may only have letters, numbers and /";
  if (n13 < 2300000 || n13 > 2450000) return "The 13 cm frequency must be 2300 to 2450 MHz";
  if (n6 < 5650000 || n6 > 5850000) return "The 6 cm frequency must be 5650 to 5850 MHz";
  int nOfs[2]; bool newOfs[2];                                // an offset that was not touched keeps its exact value, and its band
  for (int b = 0; b < 2; b++) {
    String s = web.arg(b ? "ofs6" : "ofs13"); s.trim(); if (!s.length()) s = "0"; char *end; long v = strtol(s.c_str(), &end, 10);
    if (*end || labs(v) * 1e9 / (b ? n6 : n13) > OFS_MAX) return b ? "The 6 cm offset must be whole kHz, up to 565" : "The 13 cm offset must be whole kHz, up to 230";
    nOfs[b] = v; newOfs[b] = v != ofsKhz(b);
  }
  if (sr != 125000 && sr != 250000 && sr != 333000) return "Unknown symbol rate";
  if (rep < 0 || rep > 4 || ant < -1 || ant > 1) return "Unknown choice";
  if (hold && (hold < 5 || hold > 3600)) return "The time for each file must be 5 to 3600 seconds, or 0";
  if (!z.length() || z.length() >= sizeof tz) return "Unknown time zone";
  for (char c : z) if (!isalnum((uint8_t)c) && !strchr("<>+-,./:", c)) return "Unknown time zone";
  for (int i = 0; i < nFiles; i++) if (file == names[i]) k = i;
  if (file.length() && k < 0) return "That file is no longer there";
  strlcpy(ui.call, call.c_str(), sizeof ui.call); f13 = n13; f6 = n6; for (int b = 0; b < 2; b++) if (newOfs[b]) setOfs(b, nOfs[b]); if (!nOfs[0] && !nOfs[1]) ofsPpb[0] = ofsPpb[1] = OFS_NONE;
  ui.sr = sr; ui.repeat = rep > 2 ? 1 : rep; ui.kind = rep > 2 ? rep - 2 : 0; ui.hold = hold; ui.ant = ant;
  ui.band6 = web.arg("band6") == "1"; ui.dry = web.arg("dry") == "1"; setZone(z.c_str());
  if (k >= 0 && strcmp(ui.file, names[k])) pickFile(names[k]);
  allFiles();
  prefs.putString("tz", tz); saveSettings(); refresh(); webChanged = true;
  return nullptr;
}
static void webScan() {
  if (netState != NET_SETUP) { web.send(403, "text/plain", "Only while choosing a network"); return; }
  int n = WiFi.scanComplete(); String o = "{"; jkey(o, "busy", (long)(n == WIFI_SCAN_RUNNING)); o += ",\"nets\":[";
  if (!trying && (n == WIFI_SCAN_FAILED || web.hasArg("again"))) { WiFi.scanDelete(); WiFi.scanNetworks(true); o = "{\"busy\":1,\"nets\":["; }
  else for (int i = 0, c = 0; i < n; i++) {
    String s = WiFi.SSID(i); bool dup = !s.length(); for (int j = 0; j < i && !dup; j++) dup = WiFi.SSID(j) == s;
    if (dup) continue;
    if (c++) o += ','; o += '['; jstr(o, s.c_str()); o += ','; o += WiFi.RSSI(i); o += ','; o += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? 0 : 1; o += ']';
  }
  o += "]}"; sendJson(o);
}
static void webWifi() {
  if (!fromPage()) return;
  if (netState != NET_SETUP || trying) { web.send(403, "text/plain", "Choose the network from the CYD's Wi-Fi screen"); return; }
  String s = web.arg("ssid"), p = web.arg("pass");
  if (!s.length() || s.length() > 32) { web.send(400, "text/plain", "Choose a network"); return; }
  if (p.length() && (p.length() < 8 || p.length() > 63)) { web.send(400, "text/plain", "The password must be 8 to 63 characters"); return; }
  strlcpy(trySsid, s.c_str(), sizeof trySsid); strlcpy(tryPass, p.c_str(), sizeof tryPass);
  web.send(200, "text/plain", "OK"); trying = 1; trySince = millis(); snprintf(tryMsg, sizeof tryMsg, "Trying %s", trySsid);
}
static void webRoutes() {
  static bool done; if (done) return; done = true;
  static const char *hd[] = {"X-C5CYD"}; web.collectHeaders(hd, 1);
  web.on("/", HTTP_GET, []() { web.sendHeader("Cache-Control", "no-store"); web.send_P(200, "text/html; charset=utf-8", WEB_PAGE); });
  web.on("/api/state", HTTP_GET, webState);
  web.on("/api/scan", HTTP_GET, webScan);
  web.on("/api/set", HTTP_POST, []() { if (!fromPage()) return; const char *e = applySettings(); web.send(e ? 400 : 200, "text/plain", e ? e : "OK"); });
  web.on("/api/wifi", HTTP_POST, webWifi);
  web.onNotFound([]() {                                    // phones look for a page of their own when they join: send them to ours
    if (netState == NET_SETUP) { web.sendHeader("Location", "http://192.168.4.1/"); web.send(302, "text/plain", ""); } else web.send(404, "text/plain", "Not found");
  });
}

// ---- on, off and in between ----------------------------------------------------------------------------------------
static void netStop(NetState to) {
  if (netState == NET_ON || netState == NET_SETUP) { web.stop(); MDNS.end(); }
  if (netState == NET_SETUP) dns.stop();
  if (netState != NET_OFF && netState != NET_PAUSED) { WiFi.scanDelete(); WiFi.softAPdisconnect(false); WiFi.disconnect(false); WiFi.mode(WIFI_OFF); }
  netState = to; netIp[0] = 0; trying = 0; tryMsg[0] = 0;
}
static void netJoin() {                                    // join the home network
  netStop(NET_OFF); if (!wifiOn || !wifiSsid[0]) return;
  WiFi.persistent(false); WiFi.setHostname(NET_NAME); WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  esp_sntp_servermode_dhcp(true);                          // ask the router for its time server
  WiFi.begin(wifiSsid, wifiPass[0] ? wifiPass : nullptr); netState = NET_JOINING; netSince = millis();
}
static bool netQuiet() {                                   // called when the uSD card has to be started
  if (netState != NET_ON && netState != NET_JOINING) return false;
  netStop(NET_PAUSED); return true;
}
static void netSetup() {                                   // our own network, to choose the home network from a phone or PC
  netStop(NET_OFF);  snprintf(setupPass, sizeof setupPass, "%08u", (unsigned)(esp_random() % 100000000u));
  WiFi.persistent(false); WiFi.mode(WIFI_AP_STA); WiFi.softAP(SETUP_SSID, setupPass);
  strlcpy(netIp, WiFi.softAPIP().toString().c_str(), sizeof netIp);
  dns.start(53, "*", WiFi.softAPIP()); webRoutes(); web.begin(); WiFi.scanNetworks(true); netState = NET_SETUP; netSince = millis();
}
static void netBegin() {
  wifiOn = prefs.getBool("wifi", false); strlcpy(wifiSsid, prefs.getString("ssid", "").c_str(), sizeof wifiSsid); strlcpy(wifiPass, prefs.getString("wpass", "").c_str(), sizeof wifiPass);
  setZone(prefs.getString("tz", DEF_TZ).c_str()); netJoin();
}
static void tryPoll() {                                    // our own network stays up meanwhile, so the page can say how it went
  uint32_t t = millis() - trySince; wl_status_t s = WiFi.status();
  if (trying == 1 && t > 500) { WiFi.scanDelete(); WiFi.setHostname(NET_NAME); WiFi.begin(trySsid, tryPass[0] ? tryPass : nullptr); trying = 2; trySince = millis(); }
  else if (trying == 2 && s == WL_CONNECTED) {
    strlcpy(wifiSsid, trySsid, sizeof wifiSsid); strlcpy(wifiPass, tryPass, sizeof wifiPass); wifiOn = true;
    prefs.putString("ssid", wifiSsid); prefs.putString("wpass", wifiPass); prefs.putBool("wifi", true);
    snprintf(tryMsg, sizeof tryMsg, "Joined: %s", WiFi.localIP().toString().c_str()); trying = 3; trySince = millis();
  } else if (trying == 2 && t > 2000 && (t > 20000 || s == WL_CONNECT_FAILED || s == WL_NO_SSID_AVAIL)) {
    WiFi.disconnect(false); trying = 0;
    snprintf(tryMsg, sizeof tryMsg, "Could not join: %s", s == WL_NO_SSID_AVAIL ? "not found" : s == WL_CONNECT_FAILED ? "wrong password?" : "no answer");
  } else if (trying == 3 && t > 6000) { netJoin(); webChanged = true; }
}
static void netPoll() {                                    // called whenever the screen is waiting for a touch, never while on air
  switch (netState) {
    case NET_OFF: case NET_PAUSED: return;
    case NET_JOINING:
      if (WiFi.status() == WL_CONNECTED) {
        strlcpy(netIp, WiFi.localIP().toString().c_str(), sizeof netIp); startClock(); webRoutes(); web.begin();
        if (MDNS.begin(NET_NAME)) MDNS.addService("http", "tcp", 80);
        netState = NET_ON; webChanged = true;
      }
      return;
    case NET_ON:
      if (WiFi.status() != WL_CONNECTED) { web.stop(); MDNS.end(); netState = NET_JOINING; netSince = millis(); netIp[0] = 0; webChanged = true; return; }
      break;
    case NET_SETUP: dns.processNextRequest(); break;
  }
  web.handleClient();
  if (trying) tryPoll();
}
static void netText(char *out, size_t n) {
  switch (netState) {
    case NET_OFF: snprintf(out, n, "Wi-Fi is off"); break;
    case NET_PAUSED: snprintf(out, n, "Off while transmitting"); break;
    case NET_JOINING: snprintf(out, n, millis() - netSince > 30000 ? "Cannot join %s: check the password" : "Joining %s", wifiSsid); break;
    case NET_ON: snprintf(out, n, "Connected to %s", wifiSsid); break;
    case NET_SETUP: snprintf(out, n, "%s", tryMsg[0] ? tryMsg : WiFi.softAPgetStationNum() ? "Phone connected" : "Waiting for a phone"); break;
  }
}
