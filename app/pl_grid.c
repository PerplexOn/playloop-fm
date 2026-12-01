/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: a Novation Launchpad Mini MK3 on the FM-1's USB port (SETUP > USB GRID), in programmer mode.
 *
 *            1    2    3    4    5    6    7    8      right column
 *   row 8  [ steps 1-4         ] [K] [mK]            [morph 100 %]
 *   row 7  [ steps 5-8         ] [S] [mS]            [   ...     ]
 *   row 6  [ steps 9-12        ] [H] [mH]            [   ...     ]
 *   row 5  [ steps 13-16       ] [P] [mP]            [   ...     ]
 *   row 4  [ punch-in 1-4      ]                      [   ...     ]
 *   row 3  [ punch-in 5-8      ]                      [   ...     ]
 *   row 2  [ punch-in 9-12     ]                      [   ...     ]
 *   row 1  [ punch-in 13-16    ]                      [morph 0 %  ]
 *   top row: the first button plays / stops.
 *
 * Steps: the track picked in column 5 (as the FM-1's grid and rail); a pad sets or clears its step. Column 6
 * mutes. The punch-ins (laid out as on the FM-1's punch-in page) work on every page, held as long as the pad;
 * while one is held, its scene plays over all 8 x 8 pads as on the screen (the held pads stay marked). The right column is morph, held: the
 * button's height is the amount while it is down, and morph goes back where it was when it is let go.
 * The LEDs: what changed, as RGB SysEx (up to 12 a message), as far as the output ring has room. */
#include "pl_app.h"
#include "pl_ui.h"
#include "pl_port.h"

#define LP_PLAY 91
static uint32_t lp_want[100], lp_led[100];   /* r << 16 | g << 8 | b, 0..127 each (lp_led 0xFFFFFFFF: unknown) */
static uint8_t lp_prog, lp_morph_held[8];
static int lp_state;

static uint32_t rgb(int r, int g, int b)
{
    return (uint32_t)pl_clampi(r, 0, 127) << 16 | (uint32_t)pl_clampi(g, 0, 127) << 8 | (uint32_t)pl_clampi(b, 0, 127);
}
static uint32_t dim(uint32_t c, int num, int den)
{
    return rgb((int)((c >> 16) & 127) * num / den, (int)((c >> 8) & 127) * num / den, (int)(c & 127) * num / den);
}
/* K S H P: red, Playdate yellow, cyan, magenta */
static const uint32_t TRACK_RGB[NTRK] = {0x7F1000u, 0x7F5A00u, 0x00607Fu, 0x6A007Fu};
#define WHITE 0x7F7F7Fu
#define FX_RGB 0x7F3A00u                     /* amber */
#define MORPH_RGB 0x10307Fu

static int pad(int col, int row) { return row * 10 + col; }   /* col 1..8, row 1 (bottom) .. 8 */

static void compose(void)
{
    const step_t *s = S.pat[Q.cur_slot].t[Q.cur].s;
    int i, held = -1, head = Q.playing ? CH[Q.cur].shown : -1, lvl;
    pl_memset(lp_want, 0, sizeof lp_want);
    for (i = 0; i < 16; i++) {                       /* the steps */
        uint32_t c = s[i].on ? TRACK_RGB[Q.cur] : (i % 4 == 0 ? rgb(9, 9, 9) : 0u);
        if (i == head) c = WHITE;
        lp_want[pad(1 + i % 4, 8 - i / 4)] = c;
    }
    for (i = 0; i < NTRK; i++) {                     /* tracks, mutes */
        lp_want[pad(5, 8 - i)] = i == Q.cur ? TRACK_RGB[i] : dim(TRACK_RGB[i], 1, 8);
        lp_want[pad(6, 8 - i)] = CH[i].mute ? rgb(127, 0, 0) : rgb(6, 14, 6);
    }
    for (i = 0; i < NFX; i++)                        /* the punch-ins: held white, playing back amber, else dim */
        lp_want[pad(1 + i % 4, 4 - i / 4)] = Q.fx_live[i] ? WHITE : Q.fx_on[i] ? FX_RGB : dim(FX_RGB, 1, 7);
    {   /* a punch-in held: its scene over the 8 x 8 (3 x 3 pixels a pad: its middle lit, bright; else a glow), held pads amber */
        const uint8_t *px = 0;
        for (i = 0; i < NFX && !px; i++) if (Q.fx_live[i]) px = ui_fx_pixels();
        if (px) {
            int x, y, dx, dy;
            for (y = 0; y < 8; y++)
                for (x = 0; x < 8; x++) {
                    int n = 0;
                    for (dy = 0; dy < 3; dy++) for (dx = 0; dx < 3; dx++) n += px[(y * 3 + dy) * 24 + x * 3 + dx];
                    lp_want[pad(x + 1, 8 - y)] = n >= 6 ? rgb(127, 118, 96) : n >= 4 ? rgb(80, 72, 54) : n == 3 ? rgb(40, 35, 26) : n == 2 ? rgb(16, 14, 10) : n ? rgb(5, 4, 3) : 0u;
                }
            for (i = 0; i < NFX; i++) if (Q.fx_live[i]) lp_want[pad(1 + i % 4, 4 - i / 4)] = FX_RGB;
        }
    }
    for (i = 0; i < 8; i++) if (lp_morph_held[i]) held = i;
    lvl = (int)(S.morph * 7.0f + 0.5f);              /* morph: lit up to its level, the held button white */
    for (i = 0; i < 8; i++)
        lp_want[pad(9, i + 1)] = i == held ? WHITE : i <= lvl && S.morph > 0.0f ? (i == lvl ? MORPH_RGB : dim(MORPH_RGB, 1, 4))
                                                                                  : rgb(2, 3, 8);
    lp_want[LP_PLAY] = Q.playing ? rgb(0, 127, 20) : rgb(0, 14, 3);
}

void grid_event(uint8_t status, uint8_t d1, uint8_t d2)
{
    int ty = status & 0xF0, on = (ty == 0x90 || ty == 0xB0) && d2 > 0, col = d1 % 10, row = d1 / 10;
    if (ty == 0x90 || ty == 0x80) {                  /* the 8 x 8 pads */
        if (col < 1 || col > 8 || row < 1 || row > 8) return;
        if (row >= 5) {
            int r = 8 - row;
            if (!on) return;
            if (col <= 4) ui_grid_step(r * 4 + col - 1);
            else if (col == 5) ui_grid_track(r);
            else if (col == 6) ui_grid_mute(r);
            return;
        }
        if (col <= 4) ui_grid_fx((4 - row) * 4 + col - 1, on);   /* a punch-in, as on the FM-1's page */
        return;
    }
    if (ty != 0xB0) return;
    if (col == 9 && row >= 1 && row <= 8) {          /* morph, held */
        int i, top = -1;
        lp_morph_held[row - 1] = (uint8_t)on;
        for (i = 0; i < 8; i++) if (lp_morph_held[i]) top = i;
        if (on) ui_grid_morph(1, (float)(row - 1) / 7.0f);
        else if (top >= 0) ui_grid_morph(1, (float)top / 7.0f);
        else ui_grid_morph(0, 0.0f);
        return;
    }
    if (d1 == LP_PLAY && on) ui_grid_play();
}

void grid_pump(void)
{
    static const uint8_t PROG[9] = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x0D, 0x0E, 0x01, 0xF7};
    uint8_t sx[7 + 12 * 5 + 1];
    int i, n, room, st = plat_grid_state();
    if (st != lp_state) {
        if (st == 2) toast("launchpad on");
        else if (st == 1) toast(lp_state == 2 ? "launchpad gone" : "looking for a launchpad");
        else if (lp_state) toast("launchpad off");
        lp_state = st;
    }
    if (st != 2) {
        if (lp_prog) {                               /* (gone: nothing stays held) */
            for (i = 0; i < NFX; i++) if (Q.fx_live[i]) ui_grid_fx(i, 0);
            for (i = 0; i < 8; i++) if (lp_morph_held[i]) { lp_morph_held[i] = 0; ui_grid_morph(0, 0.0f); }
        }
        lp_prog = 0;
        return;
    }
    if (!lp_prog) {                                  /* a new connection: programmer mode, every LED unknown */
        if (plat_grid_room() < 4) return;
        plat_grid_send(PROG, 9);
        pl_memset(lp_led, 0xFF, sizeof lp_led);
        pl_memset(lp_morph_held, 0, sizeof lp_morph_held);
        lp_prog = 1;
        return;
    }
    compose();
    room = plat_grid_room() - 4;
    for (;;) {
        sx[0] = 0xF0; sx[1] = 0x00; sx[2] = 0x20; sx[3] = 0x29; sx[4] = 0x02; sx[5] = 0x0D; sx[6] = 0x03;
        for (i = 11, n = 0; i <= 99 && n < 12; i++) {
            uint32_t w = lp_want[i];
            if (i % 10 == 0 || w == lp_led[i]) continue;
            if (room < (7 + (n + 1) * 5 + 1 + 2) / 3) break;
            sx[7 + n * 5] = 3;                       /* RGB */
            sx[8 + n * 5] = (uint8_t)i;
            sx[9 + n * 5] = (uint8_t)(w >> 16);
            sx[10 + n * 5] = (uint8_t)(w >> 8);
            sx[11 + n * 5] = (uint8_t)w;
            lp_led[i] = w;
            n++;
        }
        if (!n) return;
        sx[7 + n * 5] = 0xF7;
        plat_grid_send(sx, 7 + n * 5 + 1);
        room -= (7 + n * 5 + 1 + 2) / 3;
    }
}
