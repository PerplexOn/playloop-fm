/* SPDX-License-Identifier: GPL-3.0-only
 * The TRS MIDI IN path (firmware/playloop/fm1_trs.c over bsp/chip/fm1_uart.h) against a fake UART: between
 * receive events HRXCNT keeps its last count (allowed by the chip), so a poll that reads it without an
 * event replays old bytes. Each clock byte must arrive once, however often it is polled. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint32_t pend, latched, avail;
static uint32_t con_read(void) { return pend; }
static void con_write(uint32_t v)
{
    if ((v & 0x80u) && pend) latched = avail;
    if (v & 0x1400u) { pend = 0; avail = 0; }
}
#define FM1_UART1_CON_READ() con_read()
#define FM1_UART1_CON_WRITE(v) con_write(v)
#define FM1_UART1_COUNT_READ() latched
#define FM1_UART1_SYNC() ((void)0)
static uint32_t q[256], nq;
static int midi_enqueue(uint32_t pkt, uint32_t src) { (void)src; if (nq < 256) q[nq++] = pkt; return 1; }
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "fm1_uart.h"
#include "fm1_trs.c"
static uint32_t prod;
static void arrive(const uint8_t *b, uint32_t n) { uint32_t i; for (i = 0; i < n; i++) um_ring[prod++ % UM_RING] = b[i]; avail += n; pend |= 0x800u; }
int main(void)
{
    static const uint8_t clk = 0xF8, start = 0xFA, note[3] = {0x90, 60, 100};
    int i, ticks = 0, fail = 0;
    arrive(&start, 1); trs_midi_poll();
    for (i = 0; i < 48; i++) {
        int k;
        arrive(&clk, 1);
        if (i % 7 == 0) arrive(note, 3);                 /* notes in between: read past */
        for (k = 0; k < 40; k++) trs_midi_poll();        /* polled far more often than bytes come */
    }
    for (i = 0; i < (int)nq; i++) ticks += ((q[i] >> 8) & 0xFFu) == 0xF8u;
    if (nq < 1 || ((q[0] >> 8) & 0xFFu) != 0xFAu) { puts("trs: start missing"); fail = 1; }
    if (ticks != 48) { printf("trs: %d ticks, want 48\n", ticks); fail = 1; }
    if (!fail) puts("trs: ok (48 ticks once each)");
    return fail;
}
