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

enum { MIR_NONE, MIR_HELLO, MIR_HELLO_ALL, MIR_SOUND, MIR_INFO };

/* a received SysEx frame (the bytes between F0 and F7): which request, or MIR_NONE (not ours) */
static int mir_parse(const uint8_t *p, uint32_t n)
{
    if (n != 4u || p[0] != 0x7Du || p[1] != 'F') return MIR_NONE;
    if (p[2] == 'S') return p[3] == 0u ? MIR_HELLO : p[3] == 1u ? MIR_HELLO_ALL : p[3] == 2u ? MIR_SOUND : MIR_NONE;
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

#endif
