// ts_engine.h - MPEG transport stream helpers with no hardware in them (also compiled and tested on a PC). GPL-3.0
#pragma once
#include <stdint.h>
#include <string.h>

static const uint64_t PCR_WRAP = (1ULL << 33) * 300ULL;      // the 27 MHz clock in a TS wraps here (about 26.5 h)

inline bool tsHasPcr(const uint8_t *p) { return p[0] == 0x47 && (p[3] & 0x20) && p[4] >= 7 && (p[5] & 0x10); }
inline uint16_t tsPid(const uint8_t *p) { return ((p[1] & 0x1F) << 8) | p[2]; }
inline uint64_t tsGetPcr(const uint8_t *p) {
  uint64_t base = ((uint64_t)p[6] << 25) | ((uint32_t)p[7] << 17) | ((uint32_t)p[8] << 9) | ((uint32_t)p[9] << 1) | (p[10] >> 7);
  return base * 300ULL + (((p[10] & 1) << 8) | p[11]);
}
inline void tsSetPcr(uint8_t *p, uint64_t v) {
  uint64_t b = v / 300ULL; uint32_t e = (uint32_t)(v % 300ULL);
  p[6] = b >> 25; p[7] = b >> 17; p[8] = b >> 9; p[9] = b >> 1;
  p[10] = ((b & 1) << 7) | 0x7E | (e >> 8); p[11] = e;
}
inline uint64_t tsGetStamp(const uint8_t *s) {
  return ((uint64_t)((s[0] >> 1) & 7) << 30) | ((uint32_t)s[1] << 22) | ((uint32_t)(s[2] >> 1) << 15) | ((uint32_t)s[3] << 7) | (s[4] >> 1);
}
inline void tsSetStamp(uint8_t *s, uint64_t v) {
  s[0] = (s[0] & 0xF0) | (((v >> 30) & 7) << 1) | 1; s[1] = v >> 22; s[2] = (((v >> 15) & 0x7F) << 1) | 1; s[3] = v >> 7; s[4] = ((v & 0x7F) << 1) | 1;
}

// ---- what is in the file ---------------------------------------------------------------------------------
struct TsInfo {
  bool ok; uint32_t rate;            // constant bit rate, bits per second
  uint32_t packets;                  // whole file
  uint64_t startPcr;                 // clock value at the first byte
  const char *why;                   // reason when !ok
};
// Feed the first packets of the file in order; stops asking when it knows enough.
class TsProbe {
 public:
  TsProbe() { memset(this, 0, sizeof *this); }
  bool feed(const uint8_t *p) {      // false = enough seen, or not a TS
    if (p[0] != 0x47) { bad = true; return false; }
    if (tsHasPcr(p)) {
      uint64_t v = tsGetPcr(p);
      if (!seen) { seen = true; pid = tsPid(p); p0 = v; n0 = n; }
      else if (tsPid(p) == pid) { uint64_t d = (v + PCR_WRAP - p0) % PCR_WRAP; if (d < 27000000ULL * 60) { dp = d; dn = n - n0; } }
    }
    n++;
    return !(dp > 27000000ULL);
  }
  TsInfo result(uint32_t totalPackets) const {
    TsInfo i; memset(&i, 0, sizeof i); i.packets = totalPackets;
    if (bad) { i.why = "not a TS file"; return i; }
    if (!dp || !dn) { i.why = "no clock in file"; return i; }
    i.rate = (uint32_t)((double)dn * 188.0 * 8.0 * 27e6 / (double)dp + 0.5);
    uint64_t back = (uint64_t)((double)n0 * 188.0 * 8.0 * 27e6 / i.rate);
    i.startPcr = (p0 + PCR_WRAP - back) % PCR_WRAP;
    i.ok = i.rate > 20000 && i.rate < 2000000; if (!i.ok) i.why = "bit rate not usable";
    return i;
  }
 private:
  bool seen, bad; uint16_t pid; uint64_t p0, dp; uint32_t n, n0, dn;
};

// ---- makes repeats and following files look like one endless programme -----------------------------------
// The clock, the picture/sound times and the packet counters carry on across the join, so a receiver does not see a jump.
class TsJoiner {
 public:
  TsJoiner() { reset(); }
  void reset() { memset(this, 0, sizeof *this); }
  void startFile(const TsInfo &f) {
    uint64_t want = started ? (clock0 + ticks(count)) % PCR_WRAP : 27000000ULL;    // a new programme starts at 1 s
    started = true; clock0 = want; count = 0; rate = f.rate;
    delta = (want + PCR_WRAP - f.startPcr) % PCR_WRAP;
    delta -= delta % 300;                                                            // picture times count in steps of 300
  }
  void packet(uint8_t *p) {
    count++;
    uint16_t pid = tsPid(p);
    if (pid == 0x1FFF) return;
    if (tsHasPcr(p)) tsSetPcr(p, (tsGetPcr(p) + delta) % PCR_WRAP);
    bool payload = p[3] & 0x10;
    int k = slot(pid);
    if (k >= 0) {
      if (payload) cc[k] = (cc[k] + 1) & 15;
      p[3] = (p[3] & 0xF0) | cc[k];
    }
    if (payload && (p[1] & 0x40)) {                                                  // start of a picture or sound block
      int o = 4 + ((p[3] & 0x20) ? p[4] + 1 : 0);
      if (o + 19 <= 188 && p[o] == 0 && p[o + 1] == 0 && p[o + 2] == 1 && (p[o + 6] & 0xC0) == 0x80) {
        uint64_t d90 = delta / 300, m = (1ULL << 33) - 1; uint8_t fl = p[o + 7];
        if (fl & 0x80) tsSetStamp(p + o + 9, (tsGetStamp(p + o + 9) + d90) & m);
        if ((fl & 0xC0) == 0xC0) tsSetStamp(p + o + 14, (tsGetStamp(p + o + 14) + d90) & m);
      }
    }
  }
 private:
  uint64_t ticks(uint32_t pk) const { return (uint64_t)((double)pk * 188.0 * 8.0 * 27e6 / rate); }
  int slot(uint16_t pid) {
    for (int i = 0; i < n; i++) if (pids[i] == pid) return i;
    if (n == 16) return -1;
    pids[n] = pid; cc[n] = 15; return n++;
  }
  bool started; uint64_t clock0, delta; uint32_t count, rate; int n; uint16_t pids[16]; uint8_t cc[16];
};

// ---- puts a name into the programme list (SDT) of the built-in test cards ------------------------------------------
inline uint32_t tsCrc(const uint8_t *d, int n) {
  uint32_t c = 0xFFFFFFFF; while (n--) { c ^= (uint32_t)*d++ << 24; for (int i = 0; i < 8; i++) c = c & 0x80000000 ? (c << 1) ^ 0x04C11DB7 : c << 1; } return c;
}
inline void tsRename(uint8_t *p, const char *name) {
  if (p[0] != 0x47 || tsPid(p) != 0x11 || !(p[1] & 0x40) || (p[3] & 0x30) != 0x10 || p[4] != 0 || p[5] != 0x42) return;
  int l = strlen(name); if (l > 40) l = 40;
  uint8_t *s = p + 5, *d = s + 11;                       // 11 bytes of table header stay; then one service: id (2), flags (1), length (2)
  int desc = 5 + 2 * l, total = 11 + 5 + desc + 4;       // desc: tag, length, type, provider, name
  s[1] = (s[1] & 0xF0) | ((total - 3) >> 8); s[2] = (total - 3) & 0xFF;
  d[3] = (d[3] & 0xF0) | (desc >> 8); d[4] = desc & 0xFF;
  uint8_t *q = d + 5; *q++ = 0x48; *q++ = desc - 2; *q++ = 1; *q++ = l; memcpy(q, name, l); q += l; *q++ = l; memcpy(q, name, l); q += l;
  uint32_t c = tsCrc(s, q - s); *q++ = c >> 24; *q++ = c >> 16; *q++ = c >> 8; *q++ = c;
  memset(q, 0xFF, p + 188 - q);
}

// ---- a good place to cut: the packet in which a complete picture (key frame) starts ---------------------------------
inline bool tsKeyPicture(const uint8_t *p) {
  if (p[0] != 0x47 || !(p[1] & 0x40) || (p[3] & 0x30) != 0x30 || !p[4] || !(p[5] & 0x40)) return false;
  int o = 5 + p[4]; return o + 4 <= 188 && !p[o] && !p[o + 1] && p[o + 2] == 1 && (p[o + 3] & 0xF0) == 0xE0;
}

// ---- still picture or video? ----------------------------------------------------------------------------------------
// The files do not say. What gives a still away: the pictures that no other picture builds on (x265 makes many) have nothing to add in it and are
// tiny, often enough even when the photo is grainy and the others are large. The converter also gives a still silence and a length of whole seconds.
// Feed it samples from five places of the file, begin() before each and end() after it.
// Measured on 189 stills from the converter: at least 38 % tiny. Clips with movement: 0 to 7 %, and up to 53 % in cartoons and slow scenes.
#define KIND_PACKETS 320                                // one sample: 1 to 2 seconds
#define KIND_TINY    100                                // bytes
#define KIND_SOUND   800                                // bytes per second: silence takes about 300, sound 2000
class TsKind {
 public:
  TsKind() { allTiny = allPics = busy = 0; begin(); }
  void begin() { vid = aud = 0xFFFF; cur = -1; tiny = pics = 0; sound = n = 0; }
  void feed(const uint8_t *p) {
    n++; uint16_t pid = tsPid(p); if (p[0] != 0x47 || pid == 0x1FFF || !(p[3] & 0x10)) return;
    int o = 4 + ((p[3] & 0x20) ? p[4] + 1 : 0); if (o >= 188) return;
    bool first = p[1] & 0x40;
    if (first && o + 4 <= 188 && !p[o] && !p[o + 1] && p[o + 2] == 1) { if ((p[o + 3] & 0xF0) == 0xE0) vid = pid; else if ((p[o + 3] & 0xE0) == 0xC0) aud = pid; }
    if (pid == aud) sound += 188 - o;
    if (pid != vid) return;
    if (first) { if (cur >= 0) { pics++; tiny += cur <= KIND_TINY; } cur = spare(p, o) ? 0 : -1; }
    if (cur >= 0) cur += 188 - o;
  }
  // after each sample. whole: silent files from the converter that are not whole seconds long cannot be stills, so less is enough
  bool video(uint32_t rate, bool whole) {
    if ((uint64_t)sound * rate > (uint64_t)n * 1504 * KIND_SOUND) return true;
    allPics += pics; allTiny += tiny; if (pics < 5) return false;
    if (!whole) return tiny * 100 <= pics * 35;
    busy += tiny * 20 <= pics; return busy >= 2;
  }
  bool mostlyMoves() const { return allPics >= 10 && allTiny * 4 < allPics; }   // after the last sample
  static bool wholeSeconds(uint32_t packets, uint32_t rate) {
    static const uint32_t sr[] = {125000, 250000, 333000}; double r = rate;
    for (uint32_t s : sr) { double c = (uint32_t)((uint64_t)s * 48128 / 33282); if (s == 333000) c = (uint32_t)(c * 0.8); if (r > c * 0.999 && r < c * 1.001) r = c; }
    double sec = packets * 1504.0 / r; uint32_t w = (uint32_t)(sec + 0.01); return w && (sec - w) * r / 1504 <= 30;
  }
 private:
  static bool spare(const uint8_t *p, int o) {             // does a picture start here that no other one builds on?
    for (int i = o + 9; i + 3 < 188; i++) if (!p[i] && !p[i + 1] && p[i + 2] == 1) { int t = p[i + 3] >> 1 & 63; if (t < 32) return t < 16 && !(t & 1); }
    return false;
  }
  uint16_t vid, aud; int cur, tiny, pics, allTiny, allPics, busy; uint32_t sound, n;
};

// ---- how much a DVB-S2 QPSK 3/4 channel carries --------------------------------------------------------------
// 32 packets in 33282 symbols. At 333 kS the C5 was measured (C5CAST notes) to keep up with about 83 % of that.
inline uint32_t channelRate(uint32_t sr) {
  uint64_t r = (uint64_t)sr * 48128ULL / 33282ULL;
  return (uint32_t)(sr >= 333000 ? r * 83 / 100 : r + r / 1000);
}

// ---- lets bytes out at the speed of the file, however unevenly the C5 takes them -------------------------------
class Pacer {
 public:
  void start(uint32_t bitrate, uint32_t nowUs) { rate = bitrate; last = nowUs; credit = 2048.0; }
  uint32_t allowed(uint32_t nowUs) {
    credit += (double)(uint32_t)(nowUs - last) * rate / 8e6; last = nowUs;
    if (credit > 12000.0) credit = 12000.0;                                          // the C5 takes about 6 KB in one go per frame
    return credit > 0 ? (uint32_t)credit : 0;
  }
  void sent(uint32_t n) { credit -= n; }
  void setRate(uint32_t r) { rate = r; }
 private:
  uint32_t rate = 0, last = 0; double credit = 0;
};

inline void makeStopPacket(uint8_t *p) { p[0] = 0x47; p[1] = 0x1F; p[2] = 0xFF; p[3] = 0x10; memset(p + 4, 0xFF, 184); memcpy(p + 4, "C5STOP!!", 8); }
