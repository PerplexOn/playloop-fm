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

/* the two-colour palettes (RGB565): ink, paper */
static const uint16_t PL_PALETTES[6][2] = {
    /* 1.0.1: hard contrast (black ink, the papers as bright as their tint allows) */
    {0x0000, 0xEF7D},                    /* PLAYDATE: black on a bright silver */
    {0x0000, 0xFFFF},                    /* PAPER: black on white */
    {0xFFFF, 0x0000},                    /* NIGHT: white on black */
    {0x0000, 0xFE20},                    /* AMBER: black on bright amber */
    {0x0000, 0xBFF7},                    /* MINT: black on bright mint */
    {0xFFFF, 0x0010},                    /* BLUEPRINT: white on deep blue */
};

#endif
