/* Transport-stream input (USB or serial wires) for the PDX C5 beacon - GPL-3.0
 *
 * SERIAL LINK (added for the CYD player, December 2026): the same transmit mode fed from UART1 instead of USB, so a small
 * microcontroller can replace the PC / Raspberry Pi. 921600 baud 8N1 with RTS flow control: GPIO12 = data in, GPIO11 = replies out,
 * GPIO9 = RTS out (low = send, high = wait). Commands (one line each):
 *   PING                                                       -> C5:IDLE <version>
 *   TX <13|6> <kHz> <sr> <amp> <call> <ant -1|0|1> <dry 0|1>   -> C5:OK, reboot, C5:READY; then plain 188-byte TS packets
 * dry = 1 runs everything except the RF output stage. While transmitting the board reports "C5:S <packets> <nulls> <dummy frames>"
 * (hex) about once a second. A null packet carrying "C5STOP!!" ends the transmission at once; 3 s of silence ends it too.
 * "C5:SEG" = long transmission, the board restarts its transmitter: stop sending and wait for the next C5:READY.
 *
 * USB MODE (unchanged):
 * Command "USB <13|6> <kHz> <sr> <amp> <call> [ant 0|1]" -> request saved in NVS -> reboot into LAB (clean radio) ->
 * pdx_usb_run_if_pending() -> TX with the TS taken from USB. During TX the engine masks interrupts, so the USB
 * hardware FIFO is polled from the engine's stream loop (pdx_usb_poll, one call per ~300 us interval).
 * Ends (host silent 3 s, or 20 s before any data) -> back to CONFIG, never into the beacon cycle. */
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_timer.h"
#include "esp_cpu.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "hal/usb_serial_jtag_ll.h"
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "soc/interrupts.h"
#include "driver/uart.h"
#include "hal/uart_ll.h"
#include "beacon.h"
#include "rf_c5.h"
#include "led_status.h"

#define MAGIC 0x55534231u
#define RING_MAX 2048u                       /* the ring lives in the low-power RAM: what the engine leaves free (see pdx_usb_run_if_pending) */
#define RING_MIN 512u
#define ENGINE_LP_BYTES (6144u + 8100u)      /* rf_c5.c takes live_bch + live_cw1 from the same RAM when the TX starts */
typedef struct { uint32_t magic, band, khz, sr; int32_t amp; char call[16]; int32_t ant; uint32_t src, dry; } req_t;   /* ant: -1 as configured, 0 PCB ceramic, 1 IPEX */
#define SRC_USB  0u
#define SRC_UART 1u
#define LINK_UART  UART_NUM_1
#define LINK_HW    UART_LL_GET_HW(1)
#define LINK_BAUD  921600
#define LINK_RX    12
#define LINK_TX    11
#define LINK_RTS   9
#define LINK_VER   "C5CAST-LINK-1"
uint32_t pdx_rf_live_dummies(void);
static uint8_t *ring;
static volatile uint32_t rd, wr;
static volatile bool active, got_data;
static volatile int64_t last_rx;
/* bank 0 has less than 100 bytes to spare: no new static data here. Requests and settings live on the heap, counters in the low-power RAM */

static void link_say(const char *f, ...)                /* a reply line on the serial link; the leading newline ends any boot noise */
{
    char l[80]; va_list a; va_start(a, f); int n = vsnprintf(l, sizeof l, f, a); va_end(a);
    if (n > (int)sizeof l - 1) n = sizeof l - 1;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 20 && !uart_ll_get_txfifo_len(LINK_HW); k++) vTaskDelay(1);
        const uint8_t c = (uint8_t)l[i]; uart_ll_write_txfifo(LINK_HW, &c, 1);
    }
}
/* no driver is installed (no interrupts, no buffers): the FIFO is always polled */
static bool link_init(void)
{
    const uart_config_t c = {.baud_rate = LINK_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                             .flow_ctrl = UART_HW_FLOWCTRL_RTS, .rx_flow_ctrl_thresh = 96, .source_clk = UART_SCLK_XTAL};
    if (uart_param_config(LINK_UART, &c) != ESP_OK || uart_set_pin(LINK_UART, LINK_TX, LINK_RX, LINK_RTS, UART_PIN_NO_CHANGE) != ESP_OK) return false;
    gpio_pullup_en(LINK_RX);                              /* quiet input when nothing is connected */
    uart_ll_rxfifo_rst(LINK_HW);
    return true;
}

static bool req_save(const req_t *q)
{
    nvs_handle_t h;
    if (nvs_open("usbreq", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = nvs_set_blob(h, "req", q, sizeof *q);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK;
}

static bool req_take(req_t *q)             /* read and erase, so a later LAB boot never re-runs it */
{
    nvs_handle_t h; size_t n = sizeof *q; bool ok = false;
    if (nvs_open("usbreq", NVS_READWRITE, &h) != ESP_OK) return false;
    if (nvs_get_blob(h, "req", q, &n) == ESP_OK && n == sizeof *q && q->magic == MAGIC) ok = true;
    nvs_erase_all(h); nvs_commit(h); nvs_close(h);
    return ok;
}

static void rep_clear(void);

static void do_request(const char *p, uint32_t src)
{
    req_t req;
    unsigned b, khz, sr; int amp; char call[16] = {0}; int ant = -1, dry = 0;
    const int nf = sscanf(p, "%*s %u %u %u %d %15s %d %d", &b, &khz, &sr, &amp, call, &ant, &dry);
    if (nf < 5) {
        if (src == SRC_UART) link_say("\nC5:ERR command\n");
        else printf("ERR uso: USB <13|6> <kHz> <sr> <amp> <call> [ant: 0 PCB, 1 IPEX]\n");
        return;
    }
    bool ok = (b == 13 && khz >= 2300000 && khz <= 2450000) || (b == 6 && khz >= 5650000 && khz <= 5850000);
    ok = ok && (sr == 125000 || sr == 250000 || sr == 333000) && amp >= 1 && amp <= 300 && call[0];
    if (ant < -1 || ant > 1 || dry < 0 || dry > 1) ok = false;
    for (const char *c = call; *c; c++) if (!isalnum((unsigned char)*c) && *c != '/') ok = false;
    if (!ok) { if (src == SRC_UART) link_say("\nC5:ERR settings\n"); else printf("ERR USB parametri\n"); return; }
    memset(&req, 0, sizeof req);
    req.magic = MAGIC; req.band = (b == 13) ? 0 : 1; req.khz = khz; req.sr = sr; req.amp = amp;
    req.ant = ant; req.src = src; req.dry = (uint32_t)dry;
    strcpy(req.call, call);
    rep_clear();
    if (!req_save(&req)) { if (src == SRC_UART) link_say("\nC5:ERR memory\n"); else printf("ERR USB nvs\n"); return; }
    if (src == SRC_UART) link_say("\nC5:OK\n"); else { printf("OK USB riavvio\n"); fflush(stdout); }
    vTaskDelay(pdMS_TO_TICKS(100));
    pdx_bcn_reboot(PDX_BCN_BOOT_LAB, (int)req.band, 1);
}
void pdx_usb_request(const char *p) { do_request(p, SRC_USB); }

/* configuration mode: answers the serial link while the dashboard and the USB console stay available */
static void link_task(void *arg)
{
    (void)arg;
    char l[96]; unsigned n = 0;
    link_say("\nC5:IDLE %s\n", LINK_VER);
    for (;;) {
        if (!uart_ll_get_rxfifo_len(LINK_HW)) { vTaskDelay(1); continue; }
        uint8_t c; uart_ll_read_rxfifo(LINK_HW, &c, 1);
        if (c != '\n' && c != '\r') { if (n < sizeof l - 1 && c >= 32 && c < 127) l[n++] = (char)c; else n = 0; continue; }
        l[n] = 0; n = 0;
        if (!strcmp(l, "PING")) link_say("\nC5:IDLE %s\n", LINK_VER);
        else if (!strncmp(l, "TX ", 3)) do_request(l, SRC_UART);
    }
}
void pdx_link_start(void)
{
    if (!link_init() || xTaskCreate(link_task, "link", 4608, NULL, 4, NULL) != pdPASS) printf("ERR LINK: serial link not started\n");
    else printf("LINK ready: RX GPIO%d, TX GPIO%d, RTS GPIO%d, %d baud\n", LINK_RX, LINK_TX, LINK_RTS, LINK_BAUD);
}

/* The radio engine hands RAM banks 1 and 2 to the DAC in turn while it transmits, and bank 0 is full: anything the polling code touches
 * would be unreadable half of the time. So this block and the ring live in the low-power RAM, which the CPU can always reach. */
typedef struct {
    uint32_t rm;                                           /* ring size - 1 */
    bool nowait;                                           /* test switch: callsign ending in /N = pad with nulls instead of waiting for data */
    uint32_t n_under, n_nosync, n_pass, n_null, fill_max, n_poll, n_polldata, bytes_in, discarded, n_full, n_short;
    uint32_t seq_n, seq_last, seq_gap, seq_dup, not_num; bool seq_have;     /* feed.py numbered null packets */
    uint32_t pbytes, pframes, pdup, dh[6];                 /* frames: accepted, repeated copies, jumps of the frame number */
    uint8_t fr_last; bool fr_have;
    int64_t now;                                           /* coarse clock, refreshed every 256 polls: the hot path must not read the system timer */
    uint32_t lp_free0, lp_free1, ring_addr, dg_addr;
    uint32_t cy_n[3], cy_max[3], cy_sum[3];                /* CPU cycles: 0 pass with a real packet, 1 pass with a null, 2 poll that read data */
    int64_t t0, tp0, tp1, tq0, tq1;
    uint32_t src; bool stop;                               /* where the data comes from; stop marker received */
} diag_t;
static diag_t *dg;

/* the report is printed AND kept in flash (namespace "usbrep"), so it survives the host losing the port: ask with USBREP */
static char *rbuf; static size_t rlen;
static void rp(const char *f, ...)
{
    char line[220]; va_list a; va_start(a, f); vsnprintf(line, sizeof line, f, a); va_end(a);
    fputs(line, stdout);
    const size_t k = strlen(line);
    if (rbuf && rlen + k < 2000) { memcpy(rbuf + rlen, line, k + 1); rlen += k; }
}
static void rep_clear(void)
{
    nvs_handle_t h; if (nvs_open("usbrep", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_all(h); nvs_commit(h); nvs_close(h);
}
static void rep_save(void)
{
    if (!rbuf || !rlen) return;
    nvs_handle_t h; size_t n = 0; if (nvs_open("usbrep", NVS_READWRITE, &h) != ESP_OK) return;
    const char *key = (nvs_get_blob(h, "r1", NULL, &n) == ESP_OK) ? "r2" : "r1";      /* first segment and latest segment */
    nvs_set_blob(h, key, rbuf, rlen + 1); nvs_commit(h); nvs_close(h);
}
void pdx_usb_report(void)
{
    nvs_handle_t h; bool any = false;
    printf("USB REP ultimo riavvio: motivo %d (3=software 4=PANICO 5/6/7=watchdog 1=accensione)\n", (int)esp_reset_reason());
    if (nvs_open("usbrep", NVS_READWRITE, &h) == ESP_OK) {
        static const char *keys[2] = {"r1", "r2"};
        for (int i = 0; i < 2; i++) {
            size_t n = 0;
            if (nvs_get_blob(h, keys[i], NULL, &n) != ESP_OK || !n) continue;
            char *t = malloc(n + 1);
            if (t && nvs_get_blob(h, keys[i], t, &n) == ESP_OK) { t[n] = 0; printf("USB REP %s:\n%s", keys[i], t); any = true; }
            free(t);
        }
        nvs_erase_all(h); nvs_commit(h); nvs_close(h);
    }
    printf(any ? "USB REP FINE\n" : "USB REP vuoto\n");
}

/* called by pdx_mux_next(): next TS packet from the ring, or a null packet on underrun.
 * The producer asks for one packet per step (~every 3 ms), so a small ring is enough. Block copies only: ~10k cycles per step. */
static bool pass_inner(uint8_t *pkt)
{
    const uint32_t rm = dg->rm, rs = rm + 1u;
    uint32_t r = rd;
    const uint32_t w = wr;
    dg->n_pass++;
    if (!dg->tp0) { dg->tp0 = dg->now; }
    dg->tp1 = dg->now;
    int scan = 0;
    while (w - r >= 188) {
        if (++scan > 300) break;                                                        /* never burn the engine's budget on a long resync */
        const uint32_t i = r & rm;
        if (ring[i] == 0x47 && (w - r < 189 || ring[(r + 188) & rm] == 0x47)) {   /* two syncs = aligned */
            if (i + 188 <= rs) memcpy(pkt, ring + i, 188);
            else { const uint32_t k = rs - i; memcpy(pkt, ring + i, k); memcpy(pkt + k, ring, 188 - k); }
            rd = r + 188;
            if (pkt[1] == 0x1F && pkt[2] == 0xFF && pkt[4] == 'C' && !memcmp(pkt + 4, "C5STOP!!", 8)) dg->stop = true;
            if (pkt[1] == 0x1F && pkt[2] == 0xFF && pkt[8] == 0xA5) {          /* feed.py test stream: numbered nulls */
                const uint32_t sq = ((uint32_t)pkt[4] << 24) | ((uint32_t)pkt[5] << 16) | ((uint32_t)pkt[6] << 8) | pkt[7];
                if (dg->seq_have) { if (sq > dg->seq_last + 1) dg->seq_gap += sq - dg->seq_last - 1; else if (sq <= dg->seq_last) dg->seq_dup++; }
                dg->seq_have = true; dg->seq_last = sq; dg->seq_n++;
            } else dg->not_num++;
            return true;
        }
        r++; dg->discarded++;                                                           /* resync */
    }
    rd = r;
    dg->n_null++; if (w - r < 188) dg->n_under++; else dg->n_nosync++;
    pkt[0] = 0x47; pkt[1] = 0x1F; pkt[2] = 0xFF; pkt[3] = 0x10;
    memset(pkt + 4, 0xFF, 184);
    return true;
}

static inline void cy_add(int k, uint32_t c)
{
    dg->cy_n[k]++; dg->cy_sum[k] += c; if (c > dg->cy_max[k]) dg->cy_max[k] = c;
}
bool pdx_usb_pass(uint8_t *pkt)
{
    if (!active) return false;
    const uint32_t c0 = esp_cpu_get_cycle_count(), nn = dg->n_null;
    const bool r = pass_inner(pkt);
    cy_add(dg->n_null != nn ? 1 : 0, esp_cpu_get_cycle_count() - c0);
    return r;
}

/* Reads the USB FIFO by polling (interrupts are masked in the engine anyway). Host framing (host/frame.py): every 64-byte USB packet =
 * 1 sequence byte + 63 TS bytes (a repeated number is a duplicate copy and is dropped). Flow control: when the ring has no room the packet
 * stays in the chip's FIFO, the chip answers NAK and Windows simply waits - nothing is lost. */
static void rx_drain(int maxk)
{
    uint8_t buf[64];
    const uint32_t rm = dg->rm, rs = rm + 1u;
    for (int k = 0; k < maxk; k++) {
        if (rs - (wr - rd) < 64u) { dg->n_full++; break; }
        if (!usb_serial_jtag_ll_rxfifo_data_available()) break;
        for (int i = 0; i < 64; i++) buf[i] = (uint8_t)REG_READ(USB_SERIAL_JTAG_EP1_REG);   /* data register only: the helper also reads the status flag for every byte */
        dg->n_polldata++; dg->bytes_in += 64;
        last_rx = dg->now; got_data = true;
        if (!dg->tq0) { dg->tq0 = dg->now; }
        dg->tq1 = dg->now;
        if (dg->fr_have && buf[0] == dg->fr_last) { dg->pdup++; continue; }          /* repeat copy */
        if (dg->fr_have) { const uint8_t d = (uint8_t)(buf[0] - dg->fr_last); dg->dh[d == 1 ? 0 : d == 2 ? 1 : d == 3 ? 2 : d == 4 ? 3 : d <= 8 ? 4 : 5]++; }
        dg->fr_have = true; dg->fr_last = buf[0]; dg->pframes++; dg->pbytes += 63;
        uint32_t w = wr;
        for (int i = 1; i < 64; i++) ring[w++ & rm] = buf[i];
        __sync_synchronize();
        wr = w;
        if (w - rd > dg->fill_max) dg->fill_max = w - rd;
    }
}

/* serial link: plain TS bytes. The FIFO holds 128 bytes and one 300 us interval brings at most 28 at 921600 baud; when the ring is full the
 * bytes stay in the FIFO and RTS tells the sender to wait. */
static void link_drain(void)
{
    const uint32_t rm = dg->rm;
    uint32_t n = uart_ll_get_rxfifo_len(LINK_HW), w = wr;
    const uint32_t room = rm + 1u - (w - rd);
    if (n > room) { n = room; dg->n_full++; }
    if (!n) return;
    for (uint32_t i = 0; i < n; i++) ring[w++ & rm] = (uint8_t)LINK_HW->fifo.val;
    __sync_synchronize();
    wr = w;
    dg->n_polldata++; dg->bytes_in += n; dg->pbytes += n;
    last_rx = dg->now; got_data = true;
    if (!dg->tq0) dg->tq0 = dg->now;
    dg->tq1 = dg->now;
    if (w - rd > dg->fill_max) dg->fill_max = w - rd;
}
static void link_report(void)                              /* no printf here: interrupts are masked and time is short */
{
    if (uart_ll_get_txfifo_len(LINK_HW) < 40u) return;
    const uint32_t v[3] = {dg->n_pass, dg->n_null, pdx_rf_live_dummies()};
    uint8_t l[34]; unsigned k = 0;
    l[k++] = '\n'; l[k++] = 'C'; l[k++] = '5'; l[k++] = ':'; l[k++] = 'S';
    for (int i = 0; i < 3; i++) {
        l[k++] = ' ';
        for (int b = 28; b >= 0; b -= 4) { const uint32_t d = (v[i] >> b) & 15u; l[k++] = (uint8_t)(d < 10u ? '0' + d : 'a' + d - 10u); }
    }
    l[k++] = '\n';
    uart_ll_write_txfifo(LINK_HW, l, k);
}

/* the engine calls this every interval (300 us) */
void pdx_usb_poll(void)
{
    if (!active) return;
    if ((++dg->n_poll & 255u) == 0) dg->now = esp_timer_get_time();
    const uint32_t c0 = esp_cpu_get_cycle_count(), pn = dg->n_polldata;
    if (dg->src == SRC_UART) { link_drain(); if ((dg->n_poll & 4095u) == 0) link_report(); }
    else rx_drain(3);
    if (dg->n_polldata != pn) cy_add(2, esp_cpu_get_cycle_count() - c0);
}

/* called by the engine's frame builder before it asks for a TS packet. It builds a frame's data field in a burst (about 33 packets in a row),
 * faster than the chip's FIFO can refill the small ring: instead of padding with null packets (which wastes channel capacity), it waits for
 * the data and tries again at its next step. Before the first data arrives, and when the host has gone quiet, it never waits. */
bool pdx_usb_ready(void)
{
    if (!active || !got_data || dg->nowait) return true;
    if (wr - rd >= 188u) return true;
    return dg->now - last_rx > 300000;
}

bool pdx_usb_want_stop(void)                  /* host silent: 3 s after data, 20 s before any */
{
    return active && (dg->stop || esp_timer_get_time() - last_rx > (got_data ? 3000000 : 20000000));
}

/* like pdx_bcn_segment(), but it always ends in CONFIG so the stock beacon cycle can never start */
static void usb_segment(const pdx_bcn_cfg_t *c, int b, const req_t *q)
{
    pdx_bcn_quick_clear();
    const uint32_t fk = b == 0 ? c->f13_khz : c->f6_khz;
    const double lvl = 20.0 * log10((double)c->amp / 480.0);
    char prov[40], ftxt[16];
    snprintf(prov, sizeof prov, "BEACON %" PRIu32 ".%03" PRIu32 " MHz", fk / 1000u, fk % 1000u);
    snprintf(ftxt, sizeof ftxt, "%" PRIu32 ".%03" PRIu32 " MHz", fk / 1000u, fk % 1000u);
    pdx_rf_live_source(b == 0 ? 1 : 0, c->call, prov);
    pdx_rf_live_overlay(c->call, ftxt);
    pdx_rf_set_ppm(c->ppm_x100);
    if (!pdx_rf_tune_khz(fk)) { printf("USB ERR frequenza\n"); fflush(stdout); if (q->src == SRC_UART) link_say("\nC5:ERR frequency\n"); pdx_bcn_reboot(PDX_BCN_BOOT_CONFIG, b, 1); }
    printf("USB TX %s %" PRIu32 ".%03" PRIu32 " MHz SR %" PRIu32 " amp %d\n", b == 0 ? "13cm" : "6cm",
           fk / 1000u, fk % 1000u, c->sr, (int)c->amp);
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    {   /* aerial switch (GPIO26): the pin is set up here too, so it does not depend on what app_main did before */
        const gpio_config_t ag = {.pin_bit_mask = 1ULL << PDX_C5_ANT_GPIO, .mode = GPIO_MODE_INPUT_OUTPUT};
        gpio_config(&ag);
    }
    pdx_bcn_route(c, b, true);
    printf("USB antenna: %s (GPIO%d = %d)\n", (b == 0 ? c->ant13 : c->ant6) ? "IPEX connector" : "onboard PCB/ceramic",
           (int)PDX_C5_ANT_GPIO, gpio_get_level(PDX_C5_ANT_GPIO));
    if (b == 0) pdx_led_tx(lvl); else pdx_led_tx6(lvl);
    /* remove the stock driver console falls back to plain FIFO writes; the engine polls the FIFO */
    fflush(stdout); vTaskDelay(pdMS_TO_TICKS(20));
    usb_serial_jtag_vfs_use_nonblocking();
    usb_serial_jtag_driver_uninstall();
    usb_serial_jtag_ll_disable_intr_mask(0xFFFFFFFFu);
    usb_serial_jtag_ll_clr_intsts_mask(0xFFFFFFFFu);
    pdx_stream_res_t r;
    const char *e = pdx_rf_s2live(c->sr, c->amp, 0x7FFFFFFFu, 50, 0, q->dry, &r);   /* the engine caps the duration */
    usb_serial_jtag_ll_disable_intr_mask(0xFFFFFFFFu);
    pdx_led_idle();
    pdx_bcn_route(c, b, false);
    rp("USB esito: errore %s, fermato dal pin/host %d, host silenzioso %d, durata %" PRIu32 " ms\n", e ? e : "-", e ? -1 : (int)r.stopped, (int)pdx_usb_want_stop(),
       (uint32_t)((esp_timer_get_time() - dg->t0) / 1000));
    if (e) rp("USB ERR %s\n", e);
    else {
        pdx_live_stats_t st;
        pdx_rf_live_stats(&st);
        rp("USB fine TX: frame %" PRIu32 " DUMMY %" PRIu32 " ritardo max %" PRIu32 " sforamenti %" PRIu32 " fermato %" PRIu32 "\n",
               st.frames, st.dummies, r.late_max, r.overruns, r.stopped);
        rp("USB pacchetti %" PRIu32 " vuoti %" PRIu32 " (ring corto %" PRIu32 ", sync non trovato %" PRIu32 ") ring max %" PRIu32 "/%" PRIu32 " B | ingresso %" PRIu32 " B, poll %" PRIu32 " (con dati %" PRIu32 "), ring pieno %" PRIu32 " volte, non da 64 B %" PRIu32 "\n",
               dg->n_pass, dg->n_null, dg->n_under, dg->n_nosync, dg->fill_max, dg->rm + 1u, dg->bytes_in, dg->n_poll, dg->n_polldata, dg->n_full, dg->n_short);
        rp("USB memoria (RAM a basso consumo): libera prima %" PRIu32 " B, dopo %" PRIu32 " B | dg %08" PRIx32 " ring %08" PRIx32 " | attesa dati: %s\n", dg->lp_free0, dg->lp_free1, dg->dg_addr, dg->ring_addr, dg->nowait ? "NO" : "si");
        rp("USB frame: ricevuti %" PRIu32 " (%" PRIu32 " B utili), copie ripetute %" PRIu32 " | salti numero 1:%" PRIu32 " 2:%" PRIu32 " 3:%" PRIu32 " 4:%" PRIu32 " 5-8:%" PRIu32 " 9+:%" PRIu32 "\n",
               dg->pframes, dg->pbytes, dg->pdup, dg->dh[0], dg->dh[1], dg->dh[2], dg->dh[3], dg->dh[4], dg->dh[5]);
        rp("USB test numerato: pacchetti TS %" PRIu32 " ultimo %" PRIu32 " mancanti %" PRIu32 " ripetuti %" PRIu32 " non numerati %" PRIu32 " | scartati %" PRIu32 " B\n",
               dg->seq_n, dg->seq_last, dg->seq_gap, dg->seq_dup, dg->not_num, dg->discarded);
        rp("USB cicli CPU (n / medio / max): pass con pacchetto %" PRIu32 "/%" PRIu32 "/%" PRIu32 ", pass vuoto %" PRIu32 "/%" PRIu32 "/%" PRIu32 ", poll con dati %" PRIu32 "/%" PRIu32 "/%" PRIu32 "\n",
               dg->cy_n[0], dg->cy_n[0] ? dg->cy_sum[0] / dg->cy_n[0] : 0u, dg->cy_max[0], dg->cy_n[1], dg->cy_n[1] ? dg->cy_sum[1] / dg->cy_n[1] : 0u, dg->cy_max[1],
               dg->cy_n[2], dg->cy_n[2] ? dg->cy_sum[2] / dg->cy_n[2] : 0u, dg->cy_max[2]);
        rp("USB tempi ms da avvio (clock a 80 ms): pass %" PRIu32 "..%" PRIu32 ", dati %" PRIu32 "..%" PRIu32 "\n",
               (uint32_t)((dg->tp0 - dg->t0) / 1000), (uint32_t)((dg->tp1 - dg->t0) / 1000), (uint32_t)((dg->tq0 - dg->t0) / 1000), (uint32_t)((dg->tq1 - dg->t0) / 1000));
    }
    rep_save();
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    /* the engine caps one TX at ~2 min: if the host is still streaming, carry on with a fresh segment */
    if (!e && !r.stopped && !pdx_usb_want_stop() && req_save(q)) {
        if (q->src == SRC_UART) link_say("\nC5:SEG\n");
        pdx_bcn_reboot(PDX_BCN_BOOT_LAB, b, 1);
    }
    if (q->src == SRC_UART) link_say(e ? "\nC5:ERR %s\n" : "\nC5:END\n", e ? e : "");
    pdx_bcn_reboot(PDX_BCN_BOOT_CONFIG, b, 1);
}

void pdx_usb_run_if_pending(const pdx_bcn_cfg_t *c)
{
    req_t *q = malloc(sizeof *q);
    pdx_bcn_cfg_t *cf = malloc(sizeof *cf);
    if (!q || !cf || !req_take(q)) { free(q); free(cf); return; }
#define req (*q)
#define cfg (*cf)
    cfg = *c; const int band = (int)req.band;
    strncpy(cfg.call, req.call, sizeof cfg.call - 1); cfg.call[sizeof cfg.call - 1] = 0;
    if (band == 0) cfg.f13_khz = req.khz; else cfg.f6_khz = req.khz;
    cfg.sr = req.sr; cfg.amp = req.amp; cfg.bands = (uint8_t)(1u << band);
    if (req.ant == 0 || req.ant == 1) {                      /* aerial chosen in the panel; otherwise the board's own setting stays */
        if (band == 0) { cfg.ant13 = (uint8_t)req.ant; } else { cfg.ant6 = (uint8_t)req.ant; }
    }
    dg = heap_caps_calloc(1, sizeof *dg, MALLOC_CAP_RTCRAM);
    if (dg) {
        dg->lp_free0 = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_RTCRAM);
        const uint32_t avail = dg->lp_free0 > ENGINE_LP_BYTES + 192u ? dg->lp_free0 - ENGINE_LP_BYTES - 192u : 0u;   /* what the engine leaves */
        uint32_t rs = RING_MAX; while (rs > RING_MIN && rs + 16u > avail) rs >>= 1;
        if (rs + 16u <= avail) ring = heap_caps_malloc(rs, MALLOC_CAP_RTCRAM);
        if (ring) dg->rm = rs - 1u;
        dg->lp_free1 = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_RTCRAM);
        dg->dg_addr = (uint32_t)(uintptr_t)dg; dg->ring_addr = (uint32_t)(uintptr_t)ring;
        { const size_t cl = strlen(cfg.call); dg->nowait = cl >= 3 && cfg.call[cl - 2] == '/' && cfg.call[cl - 1] == 'N'; }
    }
    rbuf = calloc(1, 2048); rlen = 0;
    if (!ring || !dg) { printf("ERR USB: RAM a basso consumo insufficiente (liberi %u B)\n", dg ? (unsigned)dg->lp_free0 : 0u); fflush(stdout); pdx_bcn_reboot(PDX_BCN_BOOT_CONFIG, band, 1); }
    dg->t0 = dg->now = esp_timer_get_time();
    dg->src = req.src;
    if (req.src == SRC_UART) link_init();
    rd = wr = 0; got_data = false; last_rx = esp_timer_get_time(); active = true;
    printf("USB READY\n"); fflush(stdout);
    if (req.src == SRC_UART) link_say("\nC5:READY\n");
    usb_segment(&cfg, band, q);                  /* never returns */
#undef req
#undef cfg
}
