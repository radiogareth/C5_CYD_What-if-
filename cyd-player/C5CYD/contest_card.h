// contest_card.h - the contest card: callsign, 4-digit code and locator as a picture that the CYD makes by itself, with no PC and no uSD card.
// It is a very small H.265 coder: flat areas and sharp letters only, one complete picture every 2 seconds and "no change" in between. The picture is
// made piece by piece (16 x 16 pixels) while it is being sent, so it needs hardly any memory. No hardware in here, so it also runs on a PC. GPL-3.0
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "card_font.h"
#include "ts_engine.h"
#pragma GCC push_options
#pragma GCC optimize("O2")                            // the Arduino IDE builds for size; this part has to be quick

// ---- what is on the card --------------------------------------------------------------------------------------------
struct CardText { char call[20], code[8], loc[12], band[8]; uint8_t colours; };    // an empty one is left out
#define CARD_W 640
#define CARD_H 360
#define CARD_CH 368                                       // coded height: whole blocks of 16. The last 8 lines are cropped by the receiver
struct CardColours { const char *name; uint8_t text[3], back[3]; };                     // brightness and the two colour values, as in TV
static const CardColours cardColours[] = {
  {"White on black", {235, 128, 128}, {16, 128, 128}}, {"White on blue", {235, 128, 128}, {41, 200, 110}}, {"Yellow on blue", {210, 16, 146}, {41, 200, 110}},
  {"White on green", {235, 128, 128}, {70, 102, 90}},  {"White on red", {235, 128, 128}, {62, 110, 200}},  {"White on grey", {235, 128, 128}, {70, 128, 128}},
  {"Black on white", {16, 128, 128}, {225, 128, 128}}, {"Black on yellow", {16, 128, 128}, {200, 30, 142}}};
#define CARD_COLOURS (int)(sizeof cardColours / sizeof cardColours[0])

class CardPicture {
 public:
  // the rows of 16 pixels at which a new part of the picture starts. Each part (slice) can be read on its own, so damage in one leaves the others alone
  static int part(int i) { static const uint8_t row[] = {0, 3, 9, 16, CARD_CH / 16}; return row[i]; }
  static constexpr int PARTS = 4;
  void set(const CardText &t) {
    n = 0; col = &cardColours[t.colours < CARD_COLOURS ? t.colours : 0]; char s[52], low[24];
    snprintf(low, sizeof low, "%s%s%s", t.loc, t.loc[0] && t.band[0] ? " " : "", t.band);
    snprintf(s, sizeof s, "%s%s%s%s%s", t.call, t.code[0] ? " " : "", t.code, low[0] ? " " : "", low);
    add(s, 24, 26);                                         // everything, along the top: often the only part that gets through
    add(t.call, 100, 78); add(t.code, 204, 94); add(low, 308, 72);    // text, middle, height of the letters
  }
  // brightness and colour of the w x h block at x, y (even numbers). True when it is all one colour
  bool block(int x, int y, int w, int h, uint8_t *Y, uint8_t *U, uint8_t *V) const {
    const uint8_t *bg = col->back, *c = col->text; bool flat = true;
    memset(Y, bg[0], w * h); memset(U, bg[1], w * h / 4); memset(V, bg[2], w * h / 4);
    for (int i = 0; i < n; i++) {
      const Glyph &g = gl[i]; if (g.x1 <= x || g.x0 >= x + w || g.y1 <= y || g.y0 >= y + h) continue;
      const uint8_t *f = cfData[g.c];
      for (int py = y; py < y + h; py += 2) for (int px = x; px < x + w; px += 2) {
        int sum = 0;
        for (int k = 0; k < 4; k++) {
          int a = cover(g, f, px + (k & 1), py + (k >> 1)); if (!a) continue;
          uint8_t &d = Y[(py - y + (k >> 1)) * w + px - x + (k & 1)]; d += (c[0] - d) * a / 256; sum += a;
        }
        if (sum) { int j = (py - y) / 2 * (w / 2) + (px - x) / 2; U[j] += (c[1] - U[j]) * sum / 1024; V[j] += (c[2] - V[j]) * sum / 1024; flat = false; }
      }
    }
    return flat;
  }
 private:
  struct Glyph { int16_t x0, y0, x1, y1; uint32_t step; int gain; uint8_t c; } gl[80]; int n = 0; const CardColours *col = cardColours;      // step: font cells per pixel, 1/65536
  static int cover(const Glyph &g, const uint8_t *f, int px, int py) {                       // 0 to 256: how much of the pixel is letter
    if (px < g.x0 || px >= g.x1 || py < g.y0 || py >= g.y1) return 0;
    int u = (int)((((px - g.x0) * 2 + 1) * g.step) >> 9) - 128, v = (int)((((py - g.y0) * 2 + 1) * g.step) >> 9) - 128;    // 1/256 cell
    if (u < 0) u = 0;
    if (v < 0) v = 0;
    int a = u >> 8, b = v >> 8; if (a > CF_W - 2 || b > CF_H - 2) return 0;
    u &= 255; v &= 255; const uint8_t *p = f + b * CF_W + a;
    int d = ((p[0] * (256 - u) + p[1] * u) * (256 - v) + (p[CF_W] * (256 - u) + p[CF_W + 1] * u) * v) >> 8;      // 128 * 256 is the edge
    int k = ((d - 128 * 256) * g.gain >> 12) + 128;                                          // pixels from the edge, 1/256
    return k < 0 ? 0 : k > 256 ? 256 : k;
  }
  void add(const char *t, int cy, int cap) {
    const int cx = CARD_W / 2, maxW = CARD_W - 40; int w8 = 0; for (const char *s = t; *s; s++) w8 += *s == ' ' ? 80 : cfWidth[index(*s)];
    if (!w8) return;
    if (w8 * cap / (8 * CF_CAP) > maxW) cap = maxW * 8 * CF_CAP / w8;
    uint32_t step = CF_CAP * 65536 / cap; int x8 = 0, left = cx - w8 * cap / (8 * CF_CAP) / 2;
    for (; *t && n < 80; t++) {
      if (*t == ' ') { x8 += 80; continue; }
      int i = index(*t); Glyph &g = gl[n++]; g.c = i; g.step = step; g.gain = (int)(65536LL * 4096 / 40 / step);
      g.x0 = left + (x8 - 24) * cap / (8 * CF_CAP); g.y0 = cy - cap / 2 - 3 * cap / CF_CAP; g.x1 = g.x0 + (CF_W - 1) * cap / CF_CAP; g.y1 = g.y0 + (CF_H - 1) * cap / CF_CAP;
      x8 += cfWidth[i];
    }
  }
  static int index(char c) { const char *p = strchr(CF_CHARS, c); return p && c ? p - CF_CHARS : 0; }
};

// ---- bits, and the arithmetic coder of H.265 (CABAC, chapter 9.3 of the standard) --------------------------------------
class CardBits {
 public:
  uint8_t buf[1600]; int len = 0;                          // finished bytes, emulation prevention included
  void raw(uint8_t b) { if (len < (int)sizeof buf) buf[len++] = b; }
  void startNal(int type) { raw(0); raw(0); raw(0); raw(1); zeros = 0; cur = 0; nb = 0; u(type << 1, 8); u(1, 8); }
  void u(uint32_t v, int n) { while (n--) wbit(v >> n & 1); }
  void ue(uint32_t v) { v++; int n = 0; while (v >> (n + 1)) n++; u(0, n); u(v, n + 1); }
  void se(int v) { ue(v > 0 ? 2 * v - 1 : -2 * v); }
  void stop() { wbit(1); while (nb) wbit(0); }
  void wbit(int b) {
    cur = cur << 1 | b; if (++nb < 8) return;
    nb = 0; if (zeros >= 2 && cur <= 3) { raw(3); zeros = 0; }
    zeros = cur ? 0 : zeros + 1; raw(cur); cur = 0;
  }
 private:
  uint8_t cur = 0; int nb = 0, zeros = 0;
};
static const uint8_t cbLps[64][4] = {
  {128,176,208,240},{128,167,197,227},{128,158,187,216},{123,150,178,205},{116,142,169,195},{111,135,160,185},{105,128,152,175},{100,122,144,166},
  {95,116,137,158},{90,110,130,150},{85,104,123,142},{81,99,117,135},{77,94,111,128},{73,89,105,122},{69,85,100,116},{66,80,95,110},
  {62,76,90,104},{59,72,86,99},{56,69,81,94},{53,65,77,89},{51,62,73,85},{48,59,69,80},{46,56,66,76},{43,53,63,72},
  {41,50,59,69},{39,48,56,65},{37,45,54,62},{35,43,51,59},{33,41,48,56},{32,39,46,53},{30,37,43,50},{29,35,41,48},
  {27,33,39,45},{26,31,37,43},{24,30,35,41},{23,28,33,39},{22,27,32,37},{21,26,30,35},{20,24,29,33},{19,23,27,31},
  {18,22,26,30},{17,21,25,28},{16,20,23,27},{15,19,22,25},{14,18,21,24},{14,17,20,23},{13,16,19,22},{12,15,18,21},
  {12,14,17,20},{11,14,16,19},{11,13,15,18},{10,12,15,17},{10,12,14,16},{9,11,13,15},{9,11,12,14},{8,10,12,14},
  {8,9,11,13},{7,9,11,12},{7,9,10,12},{7,8,10,11},{6,8,9,11},{6,7,9,10},{6,7,8,9},{2,2,2,2}};
static const uint8_t cbNext[64] = {0,0,1,2,2,4,4,5,6,7,8,9,9,11,11,12,13,13,15,15,16,16,18,18,19,19,21,21,22,22,23,24,24,25,26,26,27,27,28,29,29,30,30,30,31,32,32,33,33,33,34,34,35,35,35,36,36,36,37,37,37,38,38,63};
enum { CX_SPLIT = 0, CX_SKIP = 3, CX_PART = 6, CX_PREV = 7, CX_CHROMA = 8, CX_CBFL = 9, CX_CBFC = 11, CX_LASTX = 15, CX_LASTY = 33, CX_CSB = 51, CX_SIG = 55, CX_G1 = 97, CX_G2 = 121, CX_ALL = 127 };
static const uint8_t cbInit[CX_ALL] = {139,141,157, 197,185,201, 184, 184, 63, 111,141, 94,138,182,154,
  110,110,124,125,140,153,125,127,140,109,111,143,127,111,79,108,123,63, 110,110,124,125,140,153,125,127,140,109,111,143,127,111,79,108,123,63, 91,171,134,141,
  111,111,125,110,110,94,124,108,124,107,125,141,179,153,125,107,125,141,179,153,125,107,125,141,179,153,125,140,139,182,182,152,136,152,136,153,136,139,111,136,139,111,
  140,92,137,138,140,152,138,139,153,74,149,92,139,107,122,152,140,179,166,182,140,227,122,197, 138,153,136,167,152,152};
class CardCabac {
 public:
  CardBits *o; uint8_t st[CX_ALL];                         // state * 2 + likely value
  void start(int qp, bool inter) {
    for (int i = 0; i < CX_ALL; i++) {
      int v = inter && i < 3 ? (i == 0 ? 107 : i == 1 ? 139 : 126) : cbInit[i], m = (v >> 4) * 5 - 45, n = ((v & 15) << 3) - 16;
      int p = ((m * qp) >> 4) + n; p = p < 1 ? 1 : p > 126 ? 126 : p; st[i] = p <= 63 ? (63 - p) << 1 : (p - 64) << 1 | 1;
    }
    low = 0; range = 510; first = true; wait = 0;
  }
  void bin(int cx, int b) {
    uint8_t &s = st[cx]; int k = s >> 1; uint32_t l = cbLps[k][range >> 6 & 3]; range -= l;
    if (b != (s & 1)) { low += range; range = l; if (!k) s ^= 1; s = cbNext[k] << 1 | (s & 1); } else if (k < 62) s += 2;
    renorm();
  }
  void bypass(int b) { low <<= 1; if (b) low += range; if (low >= 1024) { put(1); low -= 1024; } else if (low < 512) put(0); else { low -= 512; wait++; } }
  void bypass(uint32_t v, int n) { while (n--) bypass(v >> n & 1); }
  void end(bool last) {                                    // end_of_slice_segment_flag, and the closing of the slice
    range -= 2; if (!last) { renorm(); return; }
    low += range; range = 2; renorm(); put(low >> 9 & 1); o->wbit(low >> 8 & 1); o->stop();
  }
 private:
  uint32_t low, range; bool first; int wait;
  void put(int b) { if (first) first = false; else o->wbit(b); while (wait) { o->wbit(!b); wait--; } }
  void renorm() { while (range < 256) { if (low < 256) put(0); else if (low >= 512) { low -= 512; put(1); } else { low -= 256; wait++; } range <<= 1; low <<= 1; } }
};

// ---- the pictures -----------------------------------------------------------------------------------------------------
class CardCoder {
 public:
  CardBits out; CardPicture pic;
  uint8_t *dump = nullptr;                                 // for tests on a PC: the picture a receiver should end up with
  void begin(int q, int framesPerSecond) { qp = q; fps = framesPerSecond; }
  void startKey() { out.len = 0; poc = 0; aud(); headers(); last = CardPicture::PARTS; startPart(0); }          // a complete picture: then step() until it says false
  void startTop(int number) { out.len = 0; poc = number; aud(); last = 1; startPart(0); }                        // the top line again, "no change" below it: same way
  void still(int number) { out.len = 0; poc = number; aud(); noChange(0); }                                      // a whole picture that says "no change"
  bool step() {                                            // one block of 16 x 16; false after the last one
    uint8_t Y[256], U[64], V[64]; int x = cx * 16, y = cy * 16; bool flat = pic.block(x, y, 16, 16, Y, U, V);
    const bool up = cy > first;                            // something above it in the same part
    if (!cx) { memset(lY, 0, sizeof lY); leftMode[0] = leftMode[1] = 1; leftSmall = false; }
    bool big = flat && close(topY + x, lY, 16, true, lyc, Y) && close(topC[0] + x / 2, lC[0], 8, false, lcc[0], U) && close(topC[1] + x / 2, lC[1], 8, false, lcc[1], V);
    if (flat && !big) pic.block(x, y, 16, 16, Y, U, V);
    cb.bin(CX_SPLIT + (cx && leftSmall) + (up && topMode[cx * 2]), !big);
    uint8_t ny = topY[x + 15], nu = topC[0][x / 2 + 7], nv = topC[1][x / 2 + 7];
    if (big) {                                             // the receiver's guess is good enough
      mode(1, leftMode[0], 1); cb.bin(CX_CBFC, 0); cb.bin(CX_CBFC, 0); cb.bin(CX_CBFL + 1, 0);
      keep(0, x, y, 16, Y); keep(1, x / 2, y / 2, 8, U); keep(2, x / 2, y / 2, 8, V); leftMode[0] = leftMode[1] = 1;
    } else for (int k = 0; k < 4; k++) small(x + (k & 1) * 8, y + (k >> 1) * 8, k, Y, U, V);
    lyc = ny; lcc[0] = nu; lcc[1] = nv;                    // the corner for the next block
    leftSmall = !big; topMode[cx * 2] = topMode[cx * 2 + 1] = !big;
    if (++cx == CARD_W / 16) { cx = 0; cy++; }
    bool done = !cx && cy == CardPicture::part(now + 1); cb.end(done); if (!done) return true;
    if (now + 1 < last) { startPart(now + 1); return true; }
    if (poc) noChange(cy);
    return false;
  }
 private:
  CardCabac cb; int qp = 24, fps = 15, cx = 0, cy = 0, poc = 0, now = 0, last = 0, first = 0;   // poc: number of the picture after the last complete one; now: part; first: its first row
  uint8_t topY[CARD_W], topC[2][CARD_W / 2], lY[16], lC[2][8], lyc, lcc[2], topMode[CARD_W / 8], leftMode[2]; bool leftSmall;   // the finished picture's edge: line above, column to the left, corner
  uint8_t inMode[2];                                       // within the block of 16: modes of the upper two

  void sliceHead(int row, bool same) {                     // same: "no change", otherwise complete in itself
    out.startNal(poc ? 1 : 20); out.u(!row, 1); if (!poc) out.u(0, 1);
    out.ue(0); if (row) out.u(row * (CARD_W / 16), 10);
    out.ue(same ? 1 : 2); if (poc) { out.u(poc & 255, 8); out.u(1, 1); }
    if (same) { out.u(0, 1); out.ue(4); }
    out.se(qp - 26); out.stop(); cb.o = &out; cb.start(qp, same);
  }
  void startPart(int i) { now = i; first = cy = CardPicture::part(i); cx = 0; sliceHead(cy, false); }
  void noChange(int row) {
    sliceHead(row, true); const int rows = CARD_CH / 16, cols = CARD_W / 16;
    for (int y = row; y < rows; y++) for (int x = 0; x < cols; x++) { cb.bin(CX_SPLIT, 0); cb.bin(CX_SKIP + (x > 0) + (y > row), 1); cb.end(y == rows - 1 && x == cols - 1); }
  }
  void aud() { out.startNal(35); out.u(2, 3); out.stop(); }
  void level() { out.u(0, 2); out.u(0, 1); out.u(1, 5); out.u(0x60000000, 32); out.u(1, 1); out.u(0, 1); out.u(0, 1); out.u(1, 1); out.u(0, 32); out.u(0, 12); out.u(90, 8); }   // Main profile, level 3
  void headers() {
    out.startNal(32); out.u(0, 4); out.u(3, 2); out.u(0, 6); out.u(0, 3); out.u(1, 1); out.u(0xFFFF, 16); level(); out.u(1, 1); out.ue(1); out.ue(0); out.ue(0); out.u(0, 6); out.ue(0); out.u(0, 1); out.u(0, 1); out.stop();
    out.startNal(33); out.u(0, 4); out.u(0, 3); out.u(1, 1); level(); out.ue(0); out.ue(1); out.ue(CARD_W); out.ue(CARD_CH); out.u(1, 1); out.ue(0); out.ue(0); out.ue(0); out.ue((CARD_CH - CARD_H) / 2);
    out.ue(0); out.ue(0); out.ue(4); out.u(1, 1); out.ue(1); out.ue(0); out.ue(0);              // 8 bit, picture numbers of 8 bits, 2 pictures of memory
    out.ue(0); out.ue(1); out.ue(0); out.ue(2); out.ue(0); out.ue(0);                            // coding blocks 8 to 16, transforms 4 to 16, never split
    out.u(0, 4); out.ue(1); out.ue(1); out.ue(0); out.ue(0); out.u(1, 1);                        // none of the extra tools; one list: the picture before
    out.u(0, 3); out.u(1, 1);                                                                   // no long term, no motion prediction in time, no smoothing; VUI follows
    out.u(1, 1); out.u(1, 8); out.u(0, 1); out.u(0, 1); out.u(0, 1); out.u(0, 4); out.u(1, 1); out.u(1, 32); out.u(fps, 32); out.u(0, 1); out.u(0, 1); out.u(0, 1); out.u(0, 1); out.stop();   // square pixels; pictures per second
    out.startNal(34); out.ue(0); out.ue(0); out.u(0, 7); out.ue(0); out.ue(0); out.se(0); out.u(0, 3); out.se(0); out.se(0); out.u(0, 4);
    out.u(0, 2); out.u(0, 1); out.u(1, 1); out.u(0, 1); out.u(1, 1); out.u(0, 1); out.u(0, 1); out.ue(0); out.u(0, 1); out.u(0, 1); out.stop();   // no deblocking filter: the letters stay sharp
  }
  // the guess for a block of one colour. True: nobody will see the difference, and p is now what the receiver gets
  bool close(const uint8_t *T, const uint8_t *L, int n, bool luma, uint8_t corner, uint8_t *p) const {
    uint8_t t[16], l[16]; int v = p[0];
    const bool up = cy > first; if (up) memcpy(t, T, n); else memset(t, cx ? L[0] : 128, n);
    if (cx) memcpy(l, L, n); else memset(l, up ? T[0] : 128, n);
    guess(1, n, t, l, corner, luma, p); bool ok = true;
    for (int i = 0; i < n * n; i++) ok &= p[i] - v <= 1 && v - p[i] <= 1;
    if (!ok) memset(p, v, n * n);
    return ok;
  }
  void keep(int c, int x, int y, int n, const uint8_t *p) {   // a finished block of 16: its edge for the next ones
    uint8_t *T = (c ? topC[c - 1] : topY) + x, *L = c ? lC[c - 1] : lY; memcpy(T, p + n * (n - 1), n); for (int i = 0; i < n; i++) L[i] = p[i * n + n - 1];
    if (dump) for (int i = 0; i < n; i++) memcpy((c ? chroma(c - 1) + (y + i) * CARD_W / 2 : dump + (y + i) * CARD_W) + x, p + i * n, n);
  }
  uint8_t *chroma(int c) { return dump + CARD_W * CARD_CH + c * CARD_W * CARD_CH / 4; }
  void mode(int m, int a, int b) {                         // the direction of the guess, told with the help of the left and upper neighbours. Colour: the same
    int c[3];
    if (a == b) { if (a < 2) { c[0] = 0; c[1] = 1; c[2] = 26; } else { c[0] = a; c[1] = 2 + (a + 29) % 32; c[2] = 2 + (a - 1) % 32; } }
    else { c[0] = a; c[1] = b; c[2] = a && b ? 0 : a != 1 && b != 1 ? 1 : 26; }
    int k = m == c[0] ? 0 : m == c[1] ? 1 : m == c[2] ? 2 : 3;
    cb.bin(CX_PREV, k < 3);
    if (k < 3) { cb.bypass(k > 0); if (k) cb.bypass(k == 2); } else { int r = m; for (int i = 0; i < 3; i++) r -= m > c[i]; cb.bypass(r, 5); }
    cb.bin(CX_CHROMA, 0);
  }
  // guess of an n x n block from its edge: 1 average, 10 from the left, 26 from above
  static void guess(int m, int n, const uint8_t *t, const uint8_t *l, int corner, bool luma, uint8_t *p) {
    auto clip = [](int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
    if (m == 1) {
      int s = n; for (int i = 0; i < n; i++) s += t[i] + l[i];
      s /= 2 * n; memset(p, s, n * n);
      if (luma) { p[0] = (l[0] + 2 * s + t[0] + 2) >> 2; for (int i = 1; i < n; i++) { p[i] = (t[i] + 3 * s + 2) >> 2; p[i * n] = (l[i] + 3 * s + 2) >> 2; } }
    } else for (int y = 0; y < n; y++) for (int x = 0; x < n; x++)
      p[y * n + x] = m == 10 ? (luma && !y ? clip(l[0] + ((t[x] - corner) >> 1)) : l[y]) : (luma && !x ? clip(t[0] + ((l[y] - corner) >> 1)) : t[x]);
  }
  void small(int x, int y, int k, const uint8_t *Y, const uint8_t *U, const uint8_t *V) {       // a block of 8 x 8, colour 4 x 4
    uint8_t p[3][64], t[3][8], l[3][8], co[3]; int16_t lev[3][64]; bool any[3]; int best = 1, bestCost = 1 << 30; const bool up = (y & 8) || cy > first;
    const uint8_t *src[3] = {Y + (y & 8) * 16 + (x & 8), U + (y & 8) * 4 + (x & 8) / 2, V + (y & 8) * 4 + (x & 8) / 2};
    for (int c = 0; c < 3; c++) {
      int n = c ? 4 : 8, X = c ? x / 2 : x; uint8_t *T = (c ? topC[c - 1] : topY) + X, *L = (c ? lC[c - 1] : lY) + (c ? (y & 8) / 2 : y & 8);
      co[c] = x && up ? cornerOf(c, k) : 0;
      if (up) memcpy(t[c], T, n); else memset(t[c], x ? L[0] : 128, n);
      if (x) memcpy(l[c], L, n); else memset(l[c], up ? T[0] : 128, n);
      if (!x || !up) co[c] = x ? L[0] : up ? T[0] : 128;
    }
    for (int m : {1, 10, 26}) { guess(m, 8, t[0], l[0], co[0], true, p[0]); int s = m == 1 ? 0 : 12; for (int i = 0; i < 64; i++) { int d = src[0][(i >> 3) * 16 + (i & 7)] - p[0][i]; s += d < 0 ? -d : d; } if (s < bestCost) { bestCost = s; best = m; } }
    guess(best, 8, t[0], l[0], co[0], true, p[0]); guess(best, 4, t[1], l[1], co[1], false, p[1]); guess(best, 4, t[2], l[2], co[2], false, p[2]);
    for (int c = 0; c < 3; c++) any[c] = transform(src[c], c ? 8 : 16, p[c], c ? 2 : 3, lev[c], !c || qp < 30 ? qp : qp < 35 ? qp - 1 : 33);   // colour is coded a little finer above 30
    cb.bin(CX_PART, 1); int a = k & 1 ? inMode[k >> 1] : leftMode[k >> 1], b = k >> 1 ? upMode[k & 1] : 1; mode(best, x ? a : 1, b);
    cb.bin(CX_CBFC, any[1]); cb.bin(CX_CBFC, any[2]); cb.bin(CX_CBFL + 1, any[0]);
    for (int c = 0; c < 3; c++) if (any[c]) residual(lev[c], c, best);
    if (k & 1) leftMode[k >> 1] = best; else inMode[k >> 1] = best;
    if (!(k >> 1)) upMode[k & 1] = best;
    for (int c = 0; c < 3; c++) {                          // the finished pixels become the edge for the next blocks
      int n = c ? 4 : 8, X = c ? x / 2 : x, yy = c ? (y & 8) / 2 : y & 8; uint8_t *T = (c ? topC[c - 1] : topY) + X, *L = (c ? lC[c - 1] : lY) + yy;
      keepCorner(c, k, T[n - 1], L[n - 1]);
      memcpy(T, p[c] + n * (n - 1), n); for (int i = 0; i < n; i++) L[i] = p[c][i * n + n - 1];
      if (dump) for (int i = 0; i < n; i++) memcpy((c ? chroma(c - 1) + (y / 2 + i) * CARD_W / 2 : dump + (y + i) * CARD_W) + X, p[c] + i * n, n);
    }
  }
  uint8_t upMode[2], cor[3][4];                            // corners of the four small blocks
  uint8_t cornerOf(int c, int k) { return k ? cor[c][k] : c ? lcc[c - 1] : lyc; }
  void keepCorner(int c, int k, uint8_t topRight, uint8_t leftLow) {   // edge pixels that the block is about to cover
    if (k == 0) { cor[c][1] = topRight; cor[c][2] = leftLow; }
    if (k == 1) cor[c][3] = leftLow;
  }
  static const int8_t *dct(int n) {
    static const int8_t d8[64] = {64,64,64,64,64,64,64,64, 89,75,50,18,-18,-50,-75,-89, 83,36,-36,-83,-83,-36,36,83, 75,-18,-89,-50,50,89,18,-75, 64,-64,-64,64,64,-64,-64,64, 50,-89,18,75,-75,-18,89,-50, 36,-83,83,-36,-36,83,-83,36, 18,-50,75,-89,89,-75,50,-18};
    static const int8_t d4[16] = {64,64,64,64, 83,36,-36,-83, 64,-64,-64,64, 36,-83,83,-36};
    return n == 8 ? d8 : d4;
  }
  bool transform(const uint8_t *s, int stride, uint8_t *p, int lg, int16_t *lev, int qp) {   // difference to the guess -> levels; p becomes what the receiver gets
    static const uint16_t fq[6] = {26214, 23302, 20560, 18396, 16384, 14564}; static const uint8_t iq[6] = {40, 45, 51, 57, 64, 72};
    int n = 1 << lg, d[64], t[64], rows = 0, cols = 0; const int8_t *m = dct(n); bool any = false; int zero = 0;   // rows, cols: how far the levels go
    for (int i = 0; i < n * n; i++) { d[i] = s[(i >> lg) * stride + (i & (n - 1))] - p[i]; zero |= d[i]; }
    if (!zero) return false;
    for (int k = 0; k < n; k++) for (int y = 0; y < n; y++) { int a = 0; for (int x = 0; x < n; x++) a += m[k * n + x] * d[y * n + x]; t[y * n + k] = (a + (1 << (lg - 2))) >> (lg - 1); }
    uint32_t f = fq[qp % 6]; int qb = 14 + qp / 6 + 7 - lg, add = 110 << (qb - 9), sh = lg + 3;
    for (int k = 0; k < n; k++) for (int x = 0; x < n; x++) {
      int a = 0; for (int y = 0; y < n; y++) a += m[k * n + y] * t[y * n + x];
      a = (a + (1 << (lg + 5))) >> (lg + 6); int q = (int)(((uint32_t)(a < 0 ? -a : a) * f + add) >> qb); lev[k * n + x] = a < 0 ? -q : q; if (q) { any = true; rows = k + 1; if (x >= cols) cols = x + 1; }
    }
    if (!any) return false;
    auto c16 = [](int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; };
    const int mul = (16 * iq[qp % 6]) << (qp / 6);
    for (int i = 0; i < n * rows; i++) d[i] = lev[i] ? c16((lev[i] * mul + (1 << (sh - 1))) >> sh) : 0;
    for (int x = 0; x < cols; x++) for (int y = 0; y < n; y++) { int a = 0; for (int k = 0; k < rows; k++) a += m[k * n + y] * d[k * n + x]; t[y * n + x] = c16((a + 64) >> 7); }
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { int a = 0; for (int k = 0; k < cols; k++) a += m[k * n + x] * t[y * n + k]; a = p[y * n + x] + ((a + 2048) >> 12); p[y * n + x] = a < 0 ? 0 : a > 255 ? 255 : a; }
    return true;
  }
  void residual(const int16_t *lev, int c, int dir) {      // chapter 7.3.8.11
    static const uint8_t diag[16] = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15}, sub[3][4] = {{0, 2, 1, 3}, {0, 1, 2, 3}, {0, 2, 1, 3}};
    static const uint8_t map4[16] = {0, 1, 4, 5, 2, 3, 4, 5, 6, 6, 8, 8, 7, 7, 8, 8};
    int lg = c ? 2 : 3, n = 1 << lg, scan = dir == 10 ? 2 : dir == 26 ? 1 : 0, nsub = c ? 1 : 4;
    auto at = [&](int s, int i, int &x, int &y) {
      int q = scan == 0 ? diag[i] : scan == 1 ? i : (i & 3) << 2 | i >> 2, b = c ? 0 : sub[scan][s]; x = (q & 3) + (b & 1) * 4; y = (q >> 2) + (b >> 1) * 4; };
    int ls = nsub - 1, li = 15, x, y;
    for (;; ) { at(ls, li, x, y); if (lev[y * n + x]) break; if (!li--) { li = 15; ls--; } }
    int lx = scan == 2 ? y : x, ly = scan == 2 ? x : y, off = c ? 15 : 3, shf = c ? 0 : 1, mx = 2 * lg - 1;
    int px = lx < 4 ? lx : lx < 6 ? 4 : 5, py = ly < 4 ? ly : ly < 6 ? 4 : 5;
    for (int i = 0; i < px; i++) cb.bin(CX_LASTX + off + (i >> shf), 1);
    if (px < mx) cb.bin(CX_LASTX + off + (px >> shf), 0);
    for (int i = 0; i < py; i++) cb.bin(CX_LASTY + off + (i >> shf), 1);
    if (py < mx) cb.bin(CX_LASTY + off + (py >> shf), 0);
    if (px > 3) cb.bypass(lx & 1);
    if (py > 3) cb.bypass(ly & 1);
    uint8_t coded = 0; int c1 = 1;                         // coded: by place, 1 2 / 4 8
    for (int s = ls; s >= 0; s--) {
      int b = c ? 0 : sub[scan][s], bx = b & 1, by = b >> 1; bool some = false;
      for (int i = 0; i < 16 && !some; i++) { at(s, i, x, y); some = lev[y * n + x]; }
      int near = (!c && !bx && (coded >> (b + 1) & 1) ? 1 : 0) | (!c && !by && (coded >> (b + 2) & 1) ? 2 : 0);
      bool told = false; if (s < ls && s > 0) { cb.bin(CX_CSB + (near ? 1 : 0) + (c ? 2 : 0), some); told = true; if (!some) continue; }
      coded |= 1 << b;
      int v[16], nv = 0; if (s == ls) { at(s, li, x, y); v[nv++] = lev[y * n + x]; }
      for (int i = s == ls ? li - 1 : 15; i >= 0; i--) {
        at(s, i, x, y); int a = lev[y * n + x];
        if (i || !told || nv) {                             // not told when it must be the only one
          int q, xp = x & 3, yp = y & 3;
          if (!(x | y)) q = 0;
          else if (lg == 2) q = map4[yp << 2 | xp];
          else { q = near == 0 ? (xp + yp == 0 ? 2 : xp + yp < 3 ? 1 : 0) : near == 1 ? (yp == 0 ? 2 : yp == 1 ? 1 : 0) : near == 2 ? (xp == 0 ? 2 : xp == 1 ? 1 : 0) : 2; if (b) q += 3; q += scan ? 15 : 9; }
          cb.bin(CX_SIG + (c ? 27 : 0) + q, a != 0);
        }
        if (a) v[nv++] = a;
      }
      if (!nv) continue;                                   // only possible in the first sub-block, whose flag is not sent
      int set = (s && !c ? 2 : 0) + (c1 == 0 && s != ls), g2 = -1; c1 = 1;
      for (int i = 0; i < nv && i < 8; i++) { bool g = v[i] > 1 || v[i] < -1; cb.bin(CX_G1 + (c ? 16 : 0) + set * 4 + c1, g); if (g) { c1 = 0; if (g2 < 0) g2 = i; } else if (c1 > 0 && c1 < 3) c1++; }
      if (g2 >= 0) cb.bin(CX_G2 + (c ? 4 : 0) + set, v[g2] > 2 || v[g2] < -2);
      for (int i = 0; i < nv; i++) cb.bypass(v[i] < 0);
      int rice = 0;
      for (int i = 0; i < nv; i++) {
        int a = v[i] < 0 ? -v[i] : v[i], base = i >= 8 ? 1 : i == g2 ? 3 : 2; if (i < 8 && (g2 < 0 || i < g2)) continue;   // told completely
        if (a < base) continue;
        int r = a - base, k = rice;
        if (r < 3 << k) { int pre = r >> k; while (pre--) cb.bypass(1); cb.bypass(0); cb.bypass(r & ((1 << k) - 1), k); }
        else { int len = k; r -= 3 << k; while (r >= 1 << len) { r -= 1 << len; len++; } for (int j = 0; j < 3 + len - k; j++) cb.bypass(1); cb.bypass(0); cb.bypass(r, len); }
        if (a > 3 << rice) { if (rice < 4) rice++; }
      }
    }
  }
};

// ---- the transport stream: the same programme as the files of the converter, with silence as sound ---------------------------
class CardStream {
 public:
  CardCoder coder;
  // psi: the three packets with the programme tables of a built-in test card (the names are filled in later, tsRename)
  void begin(const CardText &t, uint32_t sr, const uint8_t *psi) {
    fps = sr >= 333000 ? 25 : sr >= 250000 ? 15 : 10; rate = rateFor(sr); pcrEvery = sr < 250000 ? 80 : 40; tables = psi; text = t; n = 0; pic = 0; sound = 0; rd = 0; tops = sr < 250000 ? 1 : 2; more = inPic = false; left = 3; nextPcr = nextPsi = 0;
    coder.begin(sr < 250000 ? 33 : 24, fps);
  }
  static uint32_t rateFor(uint32_t sr) { uint32_t r = (uint64_t)sr * 48128 / 33282; return sr >= 333000 ? r / 5 * 4 : r; }
  TsInfo info() const { TsInfo i; memset(&i, 0, sizeof i); i.ok = true; i.rate = rate; i.packets = 0xFFFFFFFF; return i; }
  uint32_t lastKey = 0;                                     // bytes in the last complete picture
  void packet(uint8_t *p) {
    uint64_t ms = (uint64_t)n * 1504000 / rate; uint64_t pcr = (uint64_t)n * 1504 * 27000000 / rate; n++;
    if (left || ms >= nextPsi) { if (!left) left = 3; if (left == 3) nextPsi = ms + 200; memcpy(p, tables + (3 - left) * 188, 188); left--; return; }
    if (ms >= nextPcr) { nextPcr = ms + pcrEvery; head(p, 0x100, false, false); p[3] = 0x20; p[4] = 183; p[5] = 0x10; memset(p + 6, 0xFF, 182); tsSetPcr(p, pcr); return; }
    if (ms * 24 + 4800 >= (uint64_t)sound * 1024) { silence(p); return; }
    if (inPic || ms * fps >= (uint64_t)pic * 1000) { picture(p); return; }
    memset(p, 0xFF, 188); p[0] = 0x47; p[1] = 0x1F; p[3] = 0x10;
  }
 private:
  static constexpr int DELAY = 1600;                        // ms from the first byte of a picture to the moment it is shown
  CardText text; const uint8_t *tables; uint32_t rate, n, pic, sound; uint64_t nextPcr, nextPsi; int fps, tops, pcrEvery, left, rd; bool more, inPic;
  static void head(uint8_t *p, int pid, bool first, bool payload) { p[0] = 0x47; p[1] = (first ? 0x40 : 0) | pid >> 8; p[2] = pid; p[3] = payload ? 0x10 : 0; }
  static int pes(uint8_t *q, int id, int len, uint64_t pts) { q[0] = q[1] = 0; q[2] = 1; q[3] = id; q[4] = len >> 8; q[5] = len; q[6] = 0x84; q[7] = 0x80; q[8] = 5; q[9] = 0x21; tsSetStamp(q + 9, pts); return 14; }
  static void pad(uint8_t *p, int k, bool key) {            // k bytes of adaptation field, its length byte included
    p[3] |= 0x20; p[4] = k - 1; if (k > 1) { p[5] = key ? 0x40 : 0; memset(p + 6, 0xFF, k - 2); }
  }
  void silence(uint8_t *p) {
    static const uint8_t aac[] = {255,241,88,64,1,127,252,1,24,32,7}; const int num = 6, len = 14 + num * (int)sizeof aac;
    head(p, 0x101, true, true); pad(p, 184 - len, false); uint8_t *q = p + 188 - len; q += pes(q, 0xC0, len - 6, (uint64_t)sound * 1024 * 90 / 24 + DELAY * 90);
    for (int i = 0; i < num; i++) { memcpy(q, aac, sizeof aac); q += sizeof aac; }
    sound += num;
  }
  void picture(uint8_t *p) {
    bool first = !inPic, key = first && pic % (fps * 2) == 0; uint8_t h[14]; int nh = 0;
    if (first) {
      inPic = true; rd = 0; int k = pic % (fps * 2);
      if (key) { coder.pic.set(text); coder.startKey(); more = true; size = 0; }
      else if (k * tops / fps != (k - 1) * tops / fps) { coder.startTop(k); more = true; }                            // three times between two complete pictures, at 125 kS once
      else { coder.still(k); more = false; }
      nh = pes(h, 0xE0, 0, (uint64_t)pic * 90000 / fps + DELAY * 90);
    }
    CardBits &o = coder.out; int af = key ? 2 : 0, room = 184 - af - nh;
    while (more && o.len - rd < room) { memmove(o.buf, o.buf + rd, o.len - rd); o.len -= rd; size += rd; rd = 0; more = coder.step(); }
    int have = o.len - rd; if (have < room) { af = 184 - nh - have; room = have; }
    head(p, 0x100, first, true); if (af) pad(p, af, key);
    memcpy(p + 4 + af, h, nh); memcpy(p + 4 + af + nh, o.buf + rd, room); rd += room;
    if (!more && rd == o.len) { if (pic % (fps * 2) == 0) lastKey = size + rd; inPic = false; pic++; }
  }
  uint32_t size = 0;
};
#pragma GCC pop_options
