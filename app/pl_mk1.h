/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the older Launchpads (Launchpad S, Launchpad Mini MK1 and MK2) in the MK3's grid language (the app's half;
 * pl_grid.c and the simulator). After Novation's Launchpad S Programmer's Reference, X-Y layout: a pad is the note
 * 16 * row + column, row 0 on top; the right column is column 8, a note too; the top row is CC 104..111. One message
 * sets one LED: 3 levels each of red and green, no blue, so the colours are roles here: white (the playhead, a held
 * pad) is green, the tracks K red, S amber, H orange-amber, P orange; patterns orange; morph and undo green. */
#pragma once
#include <stdint.h>

#define MK1_VEL(r, g) (uint8_t)((g) << 4 | 0x0C | (r))   /* (bits 2, 3: the plain way, both buffers) */

/* a message in -> the grid's index (11..99), 0 for none */
static inline int mk1_idx(int ty, int d1)
{
    int c = d1 & 15, r = d1 >> 4;
    if (ty == 0xB0) return d1 >= 104 && d1 <= 111 ? 91 + d1 - 104 : 0;
    if ((ty != 0x90 && ty != 0x80) || c > 8 || r > 7) return 0;
    return (8 - r) * 10 + c + 1;
}
/* the other way: the LED's message for an index (0: no such LED) */
static inline int mk1_led(int idx, uint8_t vel, uint8_t m[3])
{
    int c = idx % 10, r = idx / 10;
    if (idx >= 91 && idx <= 98) { m[0] = 0xB0; m[1] = (uint8_t)(104 + idx - 91); }
    else if (r >= 1 && r <= 8 && c >= 1) { m[0] = 0x90; m[1] = (uint8_t)((8 - r) * 16 + c - 1); }
    else return 0;
    m[2] = vel;
    return 1;
}
/* an MK3 colour (r, g, b 0..127) -> the LED's velocity */
static inline uint8_t mk1_vel(uint32_t rgb)
{
    int r = (int)((rgb >> 16) & 127u), g = (int)((rgb >> 8) & 127u), b = (int)(rgb & 127u);
    int v = r > g ? r : g, lv;
    if (b > v) v = b;
    lv = v <= 8 ? 0 : v < 36 ? 1 : v < 80 ? 2 : 3;
    if (!lv) return MK1_VEL(0, 0);
    if (r == g && g == b) return MK1_VEL(0, lv);                        /* white, grey: green */
    if (b >= r && b >= g)
        return g * 2 > b ? MK1_VEL(lv, lv > 1 ? lv - 1 : 1)             /* H's cyan: amber, a little red */
             : r * 2 > b ? MK1_VEL(lv, lv > 1 ? 1 : 0) : MK1_VEL(0, lv);   /* blue: green */
    if (g > r) return MK1_VEL(0, lv);
    if (b * 2 > r) return MK1_VEL(lv, lv > 1 ? 1 : 0);                  /* P's magenta: orange */
    if (g * 5 > r * 3) return MK1_VEL(lv, lv);                          /* yellow: amber */
    if (g * 4 > r) return MK1_VEL(lv, lv > 1 ? 1 : 0);                  /* orange */
    return MK1_VEL(lv, 0);                                              /* red */
}
