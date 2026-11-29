/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the screen on another device ("mirror"), in the message format of pfkellogg's FM-1 Mirror
 * (github.com/pfkellogg/fm1-mirror), so its apps and the PlayLoop viewer page (github.com/PerplexOn/fm1-mirror)
 * both show it. Our own code; only the format is shared.
 *
 *   viewer -> FM-1   F0 7D 'F' 'S' 00 F7      hello, about once a second (01: send the whole screen again)
 *                    F0 7D 'F' 'S' 02 F7      the sound name (PlayLoop has none: no answer)
 *                    F0 7D 'F' 'L' 01 F7      which firmware is this?
 *   FM-1 -> viewer   F0 7D 'F' 'S' 01 y_lo y_hi x_lo x_hi {count c0 c1 c2} F7
 *                        one row: runs of a count (1..127) and an RGB565 colour as 7 + 7 + 2 bits
 *                    F0 7D 'F' 'L' 01 "PLAYLOOP FM 1.1" 00 F7
 *
 * The rows go out for 3 s after each hello, and only the bytes of a row that changed (x says where the run starts:
 * every viewer of the format places a row's runs from x). Pure functions here (the host test builds them); the
 * FM-1 glue is in fm1_main.c. */
#ifndef FM1_MIRROR_H
#define FM1_MIRROR_H
#include <stdint.h>

#define MIR_W 240u
#define MIR_ROW_MAX (10u + MIR_W * 4u)          /* every pixel its own run */
#define MIR_HOLD_MS 3000u

enum { MIR_NONE, MIR_HELLO, MIR_HELLO_ALL, MIR_SOUND, MIR_INFO, MIR_FAST, MIR_FAST_ALL, MIR_PUNCH };

/* Touch from the viewer (PlayLoop's own): the punch-in pads held on the viewer's screen.
 *   viewer -> FM-1   F0 7D 'F' 'P' m0 m1 m2 F7    the 16 pads held now, bits 0-6, 7-13, 14-15 (bit n: white key n+1)
 * The whole state each time: on every change and about every 300 ms while a pad is held. The FM-1 lets go of
 * everything 1 s after the last one (a pulled cable leaves no effect hanging). */
#define MIR_PUNCH_HOLD_MS 1000u
static uint32_t mir_punch_mask(const uint8_t *p) { return p[3] | (uint32_t)p[4] << 7 | (uint32_t)(p[5] & 3u) << 14; }

/* the held pads as FX held + white keys, once a frame: FX a frame before the keys and a frame after them, so the
 * app sees a punch-in (not a step set, not a tap on FX). fx_bit: the FX button's bit; white: the white keys' bits;
 * *was: FX pressed for the pads last frame */
static void mir_punch_press(uint32_t pm, uint32_t *buttons, uint32_t *keys, uint32_t fx_bit,
                            const uint8_t white[16], uint8_t *was)
{
    uint32_t i;
    if (pm || *was) *buttons |= fx_bit;
    if (*was)
        for (i = 0; i < 16u; i++) if ((pm >> i) & 1u) *keys |= 1u << white[i];
    *was = pm != 0u;
}

/* The fast format (PlayLoop's own, the viewer page's default): the 1-bit canvas
 * as it is, 7 bytes in 8, a few rows to a message, and a mark after the last row of a picture, so the viewer
 * shows whole pictures only.
 *   viewer -> FM-1   F0 7D 'F' 'S' 10 F7      hello, fast (11: the whole screen again)
 *   FM-1 -> viewer   F0 7D 'F' 'S' 12 y_lo y_hi rows c0 c1 <packed> F7
 *                        rows y.. (1..8) with the canvas bytes c0..c1 of each (bit 7 the left pixel, set = ink),
 *                        packed as MIDI does: per 7 bytes one byte of their top bits (bit i: byte i), then the 7
 *                    F0 7D 'F' 'S' 13 F7      the picture is whole: show it
 *                    F0 7D 'F' 'S' 14 ink paper F7   the two colours, RGB565 as 7 + 7 + 2 bits each */
#define MIR_FAST_ROWS 8u
#define MIR_FAST_MAX (12u + (MIR_FAST_ROWS * MIR_W / 8u) * 8u / 7u + 8u)

/* a received SysEx frame (the bytes between F0 and F7): which request, or MIR_NONE (not ours) */
static int mir_parse(const uint8_t *p, uint32_t n)
{
    if (n == 6u && p[0] == 0x7Du && p[1] == 'F' && p[2] == 'P') return MIR_PUNCH;
    if (n != 4u || p[0] != 0x7Du || p[1] != 'F') return MIR_NONE;
    if (p[2] == 'S')
        return p[3] == 0u ? MIR_HELLO : p[3] == 1u ? MIR_HELLO_ALL : p[3] == 2u ? MIR_SOUND :
               p[3] == 0x10u ? MIR_FAST : p[3] == 0x11u ? MIR_FAST_ALL : MIR_NONE;
    if (p[2] == 'L' && p[3] == 1u) return MIR_INFO;
    return MIR_NONE;
}

/* the bytes c0..c1 (8 pixels each) of one row of a 1-bit canvas (MSB first, set = ink) as a row message from
 * x = 8 * c0; returns its length */
static uint32_t mir_encode_row(uint8_t *m, const uint8_t *row, uint32_t y, uint32_t c0, uint32_t c1,
                               uint16_t ink, uint16_t paper)
{
    uint32_t n = 0, x = c0 * 8u, end = (c1 + 1u) * 8u;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'S'; m[n++] = 1u;
    m[n++] = (uint8_t)(y & 127u); m[n++] = (uint8_t)(y >> 7);
    m[n++] = (uint8_t)(x & 127u); m[n++] = (uint8_t)(x >> 7);
    if (end > MIR_W) end = MIR_W;
    while (x < end) {
        uint32_t on = (row[x >> 3] >> (7u - (x & 7u))) & 1u, run = 1;
        uint16_t c;
        while (x + run < end && run < 127u && ((row[(x + run) >> 3] >> (7u - ((x + run) & 7u))) & 1u) == on) run++;
        c = on ? ink : paper;
        m[n++] = (uint8_t)run;
        m[n++] = (uint8_t)(c & 127u);
        m[n++] = (uint8_t)((c >> 7) & 127u);
        m[n++] = (uint8_t)(c >> 14);
        x += run;
    }
    m[n++] = 0xF7u;
    return n;
}

/* the answer to MIR_INFO: the firmware's name (ASCII, 7-bit), 0, F7; returns its length */
static uint32_t mir_encode_info(uint8_t *m, const char *name, uint32_t max)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'L'; m[n++] = 1u;
    while (*name && n + 2u < max) m[n++] = (uint8_t)(*name++ & 127);
    m[n++] = 0u;
    m[n++] = 0xF7u;
    return n;
}

/* fast: rows y..y+rows-1 of a 1-bit canvas (stride MIR_W / 8), their bytes c0..c1; returns the length */
static uint32_t mir_fast_rows(uint8_t *m, const uint8_t *canvas, uint32_t y, uint32_t rows, uint32_t c0, uint32_t c1)
{
    uint32_t n = 0, r, c, k = 0, hdr = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'S'; m[n++] = 0x12u;
    m[n++] = (uint8_t)(y & 127u); m[n++] = (uint8_t)(y >> 7);
    m[n++] = (uint8_t)rows; m[n++] = (uint8_t)c0; m[n++] = (uint8_t)c1;
    for (r = 0; r < rows; r++)
        for (c = c0; c <= c1; c++) {
            uint8_t b = canvas[(y + r) * (MIR_W / 8u) + c];
            if (k == 0) { hdr = n; m[n++] = 0; }
            m[hdr] |= (uint8_t)((b >> 7) << k);
            m[n++] = (uint8_t)(b & 127u);
            k = k == 6u ? 0u : k + 1u;
        }
    m[n++] = 0xF7u;
    return n;
}

static uint32_t mir_fast_end(uint8_t *m)
{
    m[0] = 0xF0u; m[1] = 0x7Du; m[2] = 'F'; m[3] = 'S'; m[4] = 0x13u; m[5] = 0xF7u;
    return 6u;
}

static uint32_t mir_fast_colours(uint8_t *m, uint16_t ink, uint16_t paper)
{
    m[0] = 0xF0u; m[1] = 0x7Du; m[2] = 'F'; m[3] = 'S'; m[4] = 0x14u;
    m[5] = (uint8_t)(ink & 127u); m[6] = (uint8_t)((ink >> 7) & 127u); m[7] = (uint8_t)(ink >> 14);
    m[8] = (uint8_t)(paper & 127u); m[9] = (uint8_t)((paper >> 7) & 127u); m[10] = (uint8_t)(paper >> 14);
    m[11] = 0xF7u;
    return 12u;
}

#endif
