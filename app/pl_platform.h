/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: what a target gives the app, and what it calls.
 *
 *   the target calls:
 *     pl_app_init(sample_rate, ms)       once, when its flash can be read
 *     pl_app_frame(&input, ms)           from the main loop, ~60 times a second; draws into g_fb
 *                                        (pl_gfx.h, 1 bit) and sets pl_leds[] (pl_app.h)
 *     pl_app_audio(left, right, n)       from the audio interrupt: n frames, -1..1
 *
 *   the target implements (besides the ones in pl_ui.h):
 *     plat_flash_read / _erase / _prog   PL_NSEC sectors of 4 KiB for pl_store.c */
#ifndef PL_PLATFORM_H
#define PL_PLATFORM_H
#include <stdint.h>
#include "pl_app.h"

void pl_app_init(float sample_rate, uint32_t ms);
void pl_app_frame(const pl_input_t *in, uint32_t ms);
void pl_app_audio(float *left, float *right, int n);

int plat_flash_read(int sector, uint32_t off, void *dst, uint32_t n);
int plat_flash_erase(int sector);
int plat_flash_prog(int sector, uint32_t off, const void *src, uint32_t n);
int plat_headphones(void);               /* 1: headphones plugged in (debounced; the sim and the web emulator: a stub) */

/* diagnostic build only (build.py --diag): the target marks each start-up stage on the screen */
#ifdef PL_DIAG
void plat_diag(int stage);
#define PL_DIAG_MARK(n) plat_diag(n)
#else
#define PL_DIAG_MARK(n) ((void)0)
#endif

/* (only app/pl_ui.c colours_apply reads them: the platforms are given two colours, never an index they might not know) */
/* the two-colour palettes (RGB565): ink, paper. NIGHT is the classic (white on black, inverted black on white);
 * AMBER the old amber; the other five answer the FM-1's own case colours: a screen that looks like it was cast
 * from the same material as the keys. Every pair keeps at least 6.8 : 1 (WCAG contrast), plain and inverted.
 * Saves hold the index with bit 7 set (pl_store.c); older saves, which had PLAYDATE and PAPER in front, are mapped. */
static const uint16_t PL_PALETTES[PL_NPAL][2] = {
    {0xFFFF, 0x0000},                    /* 0 NIGHT: white on black */
    {0x0000, 0xFE20},                    /* 1 AMBER: black on bright amber */
    {0x0081, 0x5718},                    /* 2 TEAL: the black FM-1 with turquoise keys */
    {0x08A7, 0x9DDD},                    /* 3 BLUE: the cream FM-1 with blue keys, navy on powder blue */
    {0x2046, 0xE53E},                    /* 4 LILAC: the orchid FM-1, deep plum on lilac */
    {0x1840, 0xFB45},                    /* 5 FLAME: the vermilion FM-1, dark brown on orange-red */
    {0x3943, 0xEEB6},                    /* 6 BONE: dark brown on sand, the white FM-1 warmed (2.5.4: further from NIGHT) */
};

#endif
