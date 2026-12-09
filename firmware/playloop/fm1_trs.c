/* SPDX-License-Identifier: GPL-3.0-only
 * MIDI IN on the TRS jack: 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments (Felucca midi_uart.c)
 * PlayLoop FM: the clock, and notes (2.0.1) */
/* The FM-1's 3.5 mm MIDI IN: PH8 -> input channel 1 -> UART1 RX, 31250 baud, RX DMA into a small ring,
 * polled from the TIMER5 ISR (no UART IRQ; bsp/chip/fm1_uart.h, RX verified on hardware by Felucca). It reads
 * only on a receive event: between events the count register keeps its last value (host/trs_test.c).
 * PlayLoop takes only the clock from it: Clock, Start, Continue and Stop go into midi_in_q next to USB's
 * (source 2, with their time), so Sync MIDI IN follows the jack exactly as it follows USB. Note on and off go in
 * too, as USB packets (a pad controller: SETUP, Notes in); everything else (CCs, system common, SysEx) is read
 * past, keeping track of running status. */
/* PlayLoop's ring is 32 bytes (RAM is short), so an event every 32 would come only with the ring full: under a
 * busy cable (notes, CCs: no idle gap for the timeout) the DMA wrapped over bytes not read yet and clock ticks were
 * lost. An event every 8 leaves 24 bytes (7.7 ms) for TIMER5 to come round, and stamps a tick at most 8 bytes late. */
#define FM1_UART1_RX_FRAME 8u
#include "fm1_uart.h"

#define UM_RING 32u                               /* 10 ms of a full-speed cable; polled every 0.1 ms (between renders) */
static volatile uint8_t um_ring[UM_RING] __attribute__((aligned(16)));
static uint32_t um_rd, um_pend;
static uint8_t um_st, um_d1, um_n;               /* running status, the first data byte, data bytes so far */

static void trs_midi_init(void)                   /* before the timer starts (PORTH read-modify-write) */
{
    fm1_uart1_midi_init(um_ring, UM_RING);
}

static void trs_midi_poll(void)                   /* TIMER5 ISR, as usb_poll */
{
    um_pend += fm1_uart1_rx_take();
    if (um_pend > UM_RING) {                      /* overrun: keep the newest bytes */
        um_rd = (um_rd + um_pend - UM_RING) & (UM_RING - 1u);
        um_pend = UM_RING;
    }
    while (um_pend) {
        uint32_t b = um_ring[um_rd];
        um_rd = (um_rd + 1u) & (UM_RING - 1u);
        um_pend--;
        if (b >= 0xF8u) {                         /* realtime: may sit inside other messages */
            if (b == 0xF8u || b == 0xFAu || b == 0xFBu || b == 0xFCu) (void)midi_enqueue(0xFu | b << 8, 2u);
        } else if (b >= 0xF0u) {                  /* system common, SysEx: running status ends */
            um_st = 0; um_n = 0;
        } else if (b & 0x80u) {                   /* a channel message starts */
            um_st = (uint8_t)b; um_n = 0;
        } else if (um_st) {                       /* data */
            uint32_t ty = um_st & 0xF0u, need = (ty == 0xC0u || ty == 0xD0u) ? 1u : 2u;
            if (um_n == 0u) um_d1 = (uint8_t)b;
            if (++um_n >= need) {
                um_n = 0;
                if (ty == 0x80u || ty == 0x90u)
                    (void)midi_enqueue((ty >> 4) | (uint32_t)um_st << 8 | (uint32_t)um_d1 << 16 | b << 24, 2u);
            }
        }
    }
}
