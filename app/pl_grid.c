/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: a Novation Launchpad Mini MK3 on the FM-1's USB port (SETUP > USB GRID), in programmer mode.
 *
 *            1    2    3    4    5    6    7    8      right column
 *   row 8  [ steps 1-4         ] [K] [mK]            [morph 100 %]
 *   row 7  [ steps 5-8         ] [S] [mS] [K] [S]    [   ...     ]
 *   row 6  [ steps 9-12        ] [H] [mH] [H] [P]    [   ...     ]
 *   row 5  [ steps 13-16       ] [P] [mP]            [   ...     ]
 *   row 4  [ punch-in 1-4      ] [ patterns 1-4   ]  [   ...     ]
 *   row 3  [ punch-in 5-8      ] [ patterns 5-8   ]  [   ...     ]
 *   row 2  [ punch-in 9-12     ] [ patterns 9-12  ]  [   ...     ]
 *   row 1  [ punch-in 13-16    ] [ patterns 13-16 ]  [morph 0 %  ]
 *   top row: the first button plays / stops, the second arms REC, the arrows left and right (third and fourth) undo
 *   and redo, the fifth is a fill as long as it is held, Drums (the sixth, red) rolls the whole kit wide, as ENV held on SOUND (the notes stay, UNDO brings it
 *   back), Keys (the seventh, orange) rolls the whole pattern and the kit, as ARP held on RANDOM.
 *
 * Patterns (bottom right, 4 x 4): orange against the yellow punch-ins: the one playing bright, the one queued for
 * the bar line blinking white, patterns with notes dim, empty ones barely lit. A pad picks a pattern as the PATTERNS
 * page does (the bar line when playing). The drum pads (2 x 2 beside the tracks): K S over H P, played live.
 *
 * Steps: the track picked in column 5 (as the FM-1's grid and rail); a pad sets or clears its step. Column 6
 * mutes. The punch-ins (laid out as on the FM-1's punch-in page) work on every page, held as long as the pad;
 * while one is held, its scene plays over all 8 x 8 pads in hard white pixels, with the screen's clock (the held
 * pads stay marked). The right column is morph, held: the
 * button's height is the amount while it is down, and morph goes back where it was when it is let go. The
 * amount slider (column 8, a punch-in held) stays where it was let go, as KNOB 4 does (2.5.4).
 * The LEDs: what changed, as RGB SysEx (up to 12 a message), as far as the output ring has room.
 * An older Launchpad (plat_grid_model() 5: S, Mini MK1) plays the same in red, green and amber (pl_mk1.h).
 * A monome grid (plat_grid_model() 4) plays the same, its pads as the left 8 x 8 (pl_mono.h). */
#include "pl_app.h"
#include "pl_ui.h"
#include "pl_port.h"
#include "pl_gfx.h"
#include "pl_mono.h"
#include "pl_mk1.h"

#define LP_PLAY 91
#define LP_REC 92                            /* top row, next to play: red */
#define LP_UNDO 93                           /* left and right arrows: undo, redo (light blue) */
#define LP_REDO 94
#define UNDO_RGB 0x103A7Fu
static uint8_t lp_undo_flash[2];             /* frames each flashes white after a press */
#define LP_FILL 95                           /* the button after the arrows: a fill, held (2.9; white) */
#define LP_KIT 96                            /* Drums: the kit rolled wide (red) */
#define LP_PDICE 97                          /* Keys: the whole pattern rolled, with the kit (orange) */
static uint8_t lp_kit_flash PL_POOL, lp_pdice_flash PL_POOL; /* frames the dice buttons flash white after a roll */
static uint8_t lp_hit[NTRK];                 /* a drum pad just hit: frames it flashes */
static const uint8_t DEVID[3] = {0x0D, 0x0E, 0x0C};   /* SysEx device: Mini MK3, Pro MK3, X */
static uint32_t lp_want[100], lp_led[100];   /* r << 16 | g << 8 | b, 0..127 each (lp_led 0xFFFFFFFF: unknown) */
static uint8_t lp_trk_held;                  /* a track pad (column 5) held: 1 + its track; a step pad then sets its length */
static uint8_t lp_prog, lp_morph_held[8], lp_amt_held[8];   /* the pad slider (column 8) for a held punch-in's amount */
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
#define FX_RGB 0x7F7400u                     /* yellow */
#define MORPH_RGB 0x10307Fu
#define PAT_RGB 0x7F3A00u                    /* orange: the patterns, against the yellow punch-ins */

static int pad(int col, int row) { return row * 10 + col; }   /* col 1..8, row 1 (bottom) .. 8 */

/* ------------------------------------------------------------ the scenes, 8 x 8, hard pixels
 * Each punch-in's scene from the screen, drawn again for 8 x 8 (scaling the 24 x 24 one down smears its
 * lines): the same idea and the same clock, so the pads move with the screen. m: a row each, bit 0 left. */
static uint8_t m8[8];
static void dot(int x, int y) { if (x >= 0 && x < 8 && y >= 0 && y < 8) m8[y] |= (uint8_t)(1u << x); }
static int ri(float v) { return (int)pl_floorf(v + 0.5f); }
static float sn(float x) { return pl_fsin01(pl_wrap01(x)); }   /* sin(2 pi x) */
static float tri(float x) { float p = pl_wrap01(x); return p < 0.5f ? p * 2.0f : 2.0f - p * 2.0f; }
static void hline(int x0, int x1, int y) { for (; x0 <= x1; x0++) dot(x0, y); }
static void vline(int x, int y0, int y1) { for (; y0 <= y1; y0++) dot(x, y0); }

static void scene8(int fx, float b)
{
    float ph = pl_wrap01(b);
    int i, x, y;
    pl_memset(m8, 0, sizeof m8);
    switch (fx) {
    case 0:                                          /* REPEAT: bars stamped one after another */
        for (i = 0; i < 4; i++) {
            if (i < (int)(ph * 4.0f) + 1) { vline(i * 2, 1, 6); }
            else { dot(i * 2, 1); dot(i * 2, 6); }
        }
        break;
    case 1: {                                        /* ROLL: a wheel rolling to and fro, its spoke turning */
        int cx = 1 + ri(tri(ph) * 5.0f), cy = 4, k = (int)(ph * 16.0f) & 3;
        static const int8_t RX[8] = {-1, 0, 1, 1, 1, 0, -1, -1}, RY[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
        for (i = 0; i < 8; i++) dot(cx + RX[i] * 1, cy + RY[i] * 1);
        dot(cx + RX[k * 2] * 2 / 2, cy + RY[k * 2] * 2 / 2);
        hline(0, 7, 6);
        (void)y;
        break;
    }
    case 2: {                                        /* HALF: a ball bouncing slowly, squashed on the floor */
        int h = ri(pl_absf(sn(ph * 0.5f)) * 5.0f);
        hline(0, 7, 7);
        if (h == 0) hline(2, 5, 6);
        else { dot(3, 6 - h); dot(4, 6 - h); dot(3, 5 - h); dot(4, 5 - h); }
        break;
    }
    case 3: {                                        /* SKIP: a stone hopping over the water, rings behind it */
        int sx = (int)(ph * 8.0f), hop = ri(pl_absf(sn(ph * 1.5f)) * 4.0f);
        hline(0, 7, 7);
        dot(sx, 6 - hop);
        for (i = 0; i < 3; i++) { int rx = i * 3; if (rx < sx - 1) { dot(rx - 1, 6); dot(rx + 1, 6); } }
        break;
    }
    case 4: {                                        /* REVERSE: arrows running backwards */
        int o = (int)(ph * 8.0f);
        for (i = 0; i < 2; i++) {
            int ax = 7 - ((o + i * 4) & 7);
            dot(ax, 3); dot(ax, 4); dot(ax + 1, 2); dot(ax + 1, 5); dot(ax + 2, 1); dot(ax + 2, 6);
        }
        break;
    }
    case 5: {                                        /* TAPE: two reels turning, the tape between them sagging */
        int k = (int)(ph * 8.0f) & 3, sag = ri(1.0f + sn(ph));
        static const int8_t SX[4] = {0, 1, 0, -1}, SY[4] = {-1, 0, 1, 0};
        for (i = 0; i < 2; i++) {
            int cx = i ? 6 : 1, cy = 2;
            dot(cx - 1, cy); dot(cx + 1, cy); dot(cx, cy - 1); dot(cx, cy + 1);
            dot(cx + SX[k], cy + SY[k]);
        }
        hline(1, 6, 4 + sag);
        dot(1, 4); dot(6, 4);
        break;
    }
    case 6: {                                        /* ECHO: squares going out, one after another */
        for (i = 0; i < 2; i++) {
            int r = ((int)(ph * 4.0f) + i * 2) % 4;      /* 0..3: half size */
            int a = 3 - r, c = 4 + r;
            hline(a, c, a); hline(a, c, c); vline(a, a, c); vline(c, a, c);
        }
        break;
    }
    case 7: {                                        /* SPEW: a spiral arm turning */
        for (i = 0; i <= 10; i++) {
            float r = (float)i * 0.38f, a = (float)i * 0.11f + ph;
            dot(ri(3.5f + r * sn(a + 0.25f)), ri(3.5f + r * sn(a)));
        }
        break;
    }
    case 8: {                                        /* FILTER: a wave under a lid that moves */
        int lid = 1 + ri(tri(ph) * 4.0f);
        for (x = 0; x < 8; x++) {
            int wy = ri(4.0f - 3.0f * sn((float)x / 8.0f + ph * 0.5f));
            dot(x, wy < lid ? lid : wy);
        }
        break;
    }
    case 9: {                                        /* SWEEP: a beam going round, a trail behind */
        for (i = 0; i < 4; i++) {
            float a = ph - (float)i * 0.02f;
            int k;
            for (k = 1; k <= 4; k++) if (i == 0 || k == 4) dot(ri(3.5f + (float)k * sn(a + 0.25f)), ri(3.5f + (float)k * sn(a)));
        }
        dot(3, 3); dot(4, 4); dot(3, 4); dot(4, 3);
        break;
    }
    case 10: {                                       /* CRUSH: a wave in stairs, coarser and coarser */
        int st = 1 + ((int)(ph * 3.0f));
        for (x = 0; x < 8; x++) {
            int q = (x / st) * st;
            dot(x, ri(3.5f - 3.0f * sn((float)q / 8.0f)));
        }
        break;
    }
    case 11: {                                       /* FUZZ: a ball, its hairs restless */
        uint32_t h = (uint32_t)(ph * 24.0f) * 2654435761u;
        for (y = 2; y <= 5; y++) for (x = 2; x <= 5; x++) if (!((x == 2 || x == 5) && (y == 2 || y == 5))) dot(x, y);
        for (i = 0; i < 6; i++) {
            h = h * 1103515245u + 12345u;
            switch ((h >> 16) % 8) {
            case 0: dot(1, 2 + (int)(h >> 20) % 4); break;
            case 1: dot(6, 2 + (int)(h >> 20) % 4); break;
            case 2: dot(2 + (int)(h >> 20) % 4, 1); break;
            case 3: dot(2 + (int)(h >> 20) % 4, 6); break;
            case 4: dot(1, 1); break;
            case 5: dot(6, 6); break;
            case 6: dot(6, 1); break;
            default: dot(1, 6); break;
            }
        }
        break;
    }
    case 12: {                                       /* RING: a bell swinging, the clapper striking */
        int sw = ri(sn(ph) * 1.6f);
        dot(3 + sw / 2, 0); dot(4 + sw / 2, 0);
        for (y = 1; y <= 5; y++) {
            int w = y < 3 ? 1 : y < 5 ? 2 : 3;
            hline(4 - w + sw * y / 5, 3 + w + sw * y / 5, y);
        }
        dot(3 + sw, 6); dot(4 + sw, 6);
        break;
    }
    case 13: {                                       /* FM: a wave squeezed and stretched */
        float f = 1.0f + tri(ph) * 1.5f;
        for (x = 0; x < 8; x++) dot(x, ri(3.5f - 3.0f * sn((float)x / 8.0f * f + ph)));
        break;
    }
    case 14: {                                       /* PITCH: a note hopping up the stairs */
        int s0 = (int)(ph * 4.0f);
        for (i = 0; i < 4; i++) hline(i * 2, i * 2 + 1, 7 - i * 2 + (i ? 0 : 0));
        dot(s0 * 2, 6 - s0 * 2); dot(s0 * 2 + 1, 6 - s0 * 2);
        dot(s0 * 2 + 1, 5 - s0 * 2);
        break;
    }
    default: {                                       /* MORPH: a square melting into a circle and back */
        float t = tri(ph), r2 = 3.2f * 3.2f;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                float dx = (float)x - 3.5f, dy = (float)y - 3.5f, adx = pl_absf(dx), ady = pl_absf(dy);
                int in_sq = adx <= 3.0f && ady <= 3.0f, in_c = dx * dx + dy * dy <= r2;
                int edge_sq = in_sq && (adx > 2.0f || ady > 2.0f), edge_c = in_c && dx * dx + dy * dy > 2.0f * 2.0f;
                if (t < 0.5f ? edge_sq && (t < 0.25f || in_c) : edge_c && (t > 0.75f || in_sq)) dot(x, y);
            }
        break;
    }
    }
}


static void compose(void)
{
    const step_t *s = S.pat[Q.cur_slot].t[Q.cur].s;
    int i, held = -1, head = Q.playing ? CH[Q.cur].shown : -1, lvl, scene = 0;
    pl_memset(lp_want, 0, sizeof lp_want);
    int len = S.pat[Q.cur_slot].t[Q.cur].len ? S.pat[Q.cur_slot].t[Q.cur].len : 16;
    for (i = 0; i < 16; i++) {                       /* the steps; past the track's end dimmer; a track pad held: its length */
        uint32_t c = s[i].on ? TRACK_RGB[Q.cur] : (i % 4 == 0 ? rgb(9, 9, 9) : 0u);
        if (s[i].on && step_asleep(&s[i], Q.fill)) c = dim(TRACK_RGB[Q.cur], 1, 4);   /* waits for a fill */
        if (i >= len) c = s[i].on ? dim(TRACK_RGB[Q.cur], 1, 6) : 0u;
        if (lp_trk_held) c = i < len ? (i == len - 1 ? WHITE : dim(TRACK_RGB[Q.cur], 1, 3)) : 0u;
        else if (i == head) c = WHITE;
        lp_want[pad(1 + i % 4, 8 - i / 4)] = c;
    }
    {                                                /* the patterns, bottom right */
        int blink = (int)(eng_now() / 5512u) & 1;    /* eighth seconds */
        for (i = 0; i < SLOTS && i < 16; i++) {
            uint32_t c = i == Q.cur_slot ? PAT_RGB : pattern_has_notes(i) ? dim(PAT_RGB, 1, 6) : rgb(5, 2, 0);
            if (i == Q.queued) c = blink ? WHITE : PAT_RGB;
            lp_want[pad(5 + i % 4, 4 - i / 4)] = c;
        }
    }
    for (i = 0; i < NTRK; i++) {                     /* tracks, mutes */
        lp_want[pad(5, 8 - i)] = i == Q.cur ? TRACK_RGB[i] : dim(TRACK_RGB[i], 1, 8);
        lp_want[pad(6, 8 - i)] = CH[i].mute ? rgb(127, 0, 0) : rgb(6, 14, 6);
    }
    for (i = 0; i < NFX; i++)                        /* the punch-ins: held white, playing back yellow, else dim */
        lp_want[pad(1 + i % 4, 4 - i / 4)] = Q.fx_live[i] ? WHITE : Q.fx_on[i] ? FX_RGB : dim(FX_RGB, 1, 7);
    {   /* a punch-in held (the one in focus, as on the screen): its scene over the 8 x 8, white; held pads yellow */
        int fx = Q.focus_fx;
        if (fx < 0 || fx >= NFX || !Q.fx_live[fx]) for (fx = 0; fx < NFX && !Q.fx_live[fx]; fx++) {}
        if (fx < NFX) {
            int x, y;
            scene = 1;
            scene8(fx, ui_fx_clock(fx));
            for (y = 0; y < 8; y++)
                for (x = 0; x < 7; x++) lp_want[pad(x + 1, 8 - y)] = (m8[y] >> x) & 1u ? WHITE : 0u;
            for (i = 0; i < NFX; i++) if (Q.fx_live[i]) lp_want[pad(1 + i % 4, 4 - i / 4)] = FX_RGB;
            {   /* column 8: the amount slider, lit up to the punch-in's amount, the touched pad white */
                int top = -1, al = (int)(S.fxamt[fx] * 7.0f + 0.5f);
                for (i = 0; i < 8; i++) if (lp_amt_held[i]) top = i;
                for (i = 0; i < 8; i++)
                    lp_want[pad(8, i + 1)] = i == top ? WHITE : i <= al ? (i == al ? FX_RGB : dim(FX_RGB, 1, 3)) : rgb(6, 3, 0);
            }
        }
    }
    for (i = 0; i < 8; i++) if (lp_morph_held[i]) held = i;
    lvl = (int)(S.morph * 7.0f + 0.5f);              /* morph: lit up to its level, the held button white */
    for (i = 0; i < 8; i++)
        lp_want[pad(9, i + 1)] = i == held ? WHITE : i <= lvl && S.morph > 0.0f ? (i == lvl ? MORPH_RGB : dim(MORPH_RGB, 1, 4))
                                                                                  : rgb(2, 3, 8);
    for (i = 0; i < NTRK && !scene; i++)             /* the drum pads: a punch-in's scene covers them (they still play) */
        lp_want[pad(7 + i % 2, 7 - i / 2)] = lp_hit[i] ? WHITE : i == Q.cur ? TRACK_RGB[i] : dim(TRACK_RGB[i], 1, 4);
    lp_want[LP_PLAY] = Q.playing ? rgb(0, 127, 20) : rgb(0, 14, 3);
    lp_want[LP_REC] = ui_rec_armed() ? (Q.playing ? rgb(127, 0, 0) : rgb(60, 0, 0)) : rgb(10, 0, 0);
    lp_want[LP_PDICE] = lp_pdice_flash ? WHITE : PAT_RGB;
    lp_want[LP_FILL] = Q.fill && (Q.fill_held || pattern_has_fill(Q.cur_slot)) ? WHITE : rgb(14, 14, 14);
    lp_want[LP_KIT] = lp_kit_flash ? WHITE : rgb(100, 0, 6);
    lp_want[LP_UNDO] = lp_undo_flash[0] ? WHITE : dim(UNDO_RGB, 1, 2);
    lp_want[LP_REDO] = lp_undo_flash[1] ? WHITE : dim(UNDO_RGB, 1, 2);
}

/* ------------------------------------------------------------ a pad controller (M-VAVE SMC-PAD Pocket)
 * Any MIDI device that is not a Launchpad: 16 pads, assumed notes 36..51, 36 bottom left, rows upwards (the
 * usual drum layout). The pads always fire the 16 punch-ins, held (top left = punch-in 1, as the FM-1's FX grid).
 * (Both bottom corner pads together swap the two. SETUP > USB out > DRUM: instead the four middle pads play the tracks, K S over H P, finger drumming with velocity.)
 * The velocity of a pad sets how strong its punch-in is while held (the first pad held; back to the crank on release).
 * Aftertouch (poly or channel pressure) on that pad pushes it further, up to full; easing off goes back to the
 * velocity's level.
 * No LEDs: the SMC-PAD does not take lighting commands over MIDI, so there is no running light to show steps. */
#define SP_BASE 36
static uint8_t sp_note = 255, sp_ch = 9, sp_vel, sp_live;
static int8_t sp_amt = -1;
static uint8_t sp_base, sp_at = 255, sp_lvl;              /* velocity level 0..255, last pressure, level shown */                           /* the pad whose velocity sets its punch-in's amount (held) */
const char *grid_pad_line(void)
{
    static char b[32];
    if (sp_note == 255) return "press a pad";
    if (sp_at != 255) g_fmt(b, sizeof b, "note %d vel %d at %d", sp_note, sp_vel, sp_at);
    else g_fmt(b, sizeof b, "note %d ch %d vel %d", sp_note, sp_ch + 1, sp_vel);
    return b;
}
#define SP_VEL_MIN 36                               /* the lightest touch of this pad reads about 39: that is "almost nothing" */
static uint8_t sp_curve(int vel)                    /* velocity -> level 0..255: from nothing, bending in (x^1.3) */
{
    float x = (float)(vel - SP_VEL_MIN) / (float)(127 - SP_VEL_MIN);
    if (x < 0.0f) x = 0.0f;
    return (uint8_t)(255.0f * pl_powf(x, 1.3f) + 0.5f);
}
static int sp_step(int note)                         /* a pad's punch-in 0..15, -1 not a pad */
{
    int i = note - SP_BASE;
    if (i < 0 || i > 15) return -1;
    return (3 - i / 4) * 4 + i % 4;
}
static uint8_t sp_corner, sp_swap;                  /* bottom corners held (bit 0 left, 1 right); the swap done */
static void sp_event(int ty, int ch, int d1, int d2)
{
    int on = ty == 0x90 && d2 > 0, s;
    if ((ty == 0x90 || ty == 0x80) && (d1 == SP_BASE || d1 == SP_BASE + 3)) {   /* both bottom corners at once: swap modes */
        uint8_t bit = (uint8_t)(d1 == SP_BASE ? 1 : 2);
        if (on) sp_corner |= bit; else sp_corner &= (uint8_t)~bit;
        if (sp_corner == 3 && !sp_swap) {
            int i;
            sp_swap = 1;
            for (i = 0; i < NFX; i++) if (Q.fx_live[i]) ui_grid_fx(i, 0);
            if (sp_amt >= 0) { sp_amt = -1; ui_grid_amount(-1, 0.0f); }
            ui_grid_padmode();
            return;
        }
        if (sp_corner == 0) sp_swap = 0;
        if (sp_swap) return;                         /* (the chord's own pads stay quiet until both are up) */
    }
    if (ty == 0xA0 || ty == 0xD0) {                 /* pressure: poly (note, value) or channel (value) */
        int pr = ty == 0xD0 ? d1 : d2, lv;
        if (ty == 0xA0 && sp_step(d1) != sp_amt) return;
        if (sp_at != (uint8_t)pr) { sp_at = (uint8_t)pr; if (U.page == PG_SETUP) ui_mark_dirty(); }
        if (sp_amt < 0 || U.page == PG_SETUP) return;
        lv = sp_base + (255 - sp_base) * pr / 127;
        if (lv - sp_lvl < 3 && sp_lvl - lv < 3 && lv != 255 && lv != sp_base) return;   /* (no redraw for a twitch) */
        sp_lvl = (uint8_t)lv;
        ui_grid_amount(1, (float)lv / 255.0f);
        return;
    }
    if (ty != 0x90 && ty != 0x80) return;
    if (on) { sp_note = (uint8_t)d1; sp_ch = (uint8_t)ch; sp_vel = (uint8_t)d2; if (U.page == PG_SETUP) ui_mark_dirty(); }
    s = sp_step(d1);
    if (s < 0 || U.page == PG_SETUP) return;        /* (on SETUP the pads are only read) */
    if (SET.usb_only == 4) {                        /* DRUM: the four middle pads play the tracks, K S over H P */
        int tr = s == 5 ? 0 : s == 6 ? 1 : s == 9 ? 2 : s == 10 ? 3 : -1;
        if (on && tr >= 0) {
            int vol = 1 + (int)(7.0f * pl_powf((float)d2 / 127.0f, 0.7f) + 0.5f);   /* the Pro MK3's curve: 1..8 */
            ui_grid_pad(tr, vol);
        }
        return;
    }
    if (on) {
        ui_grid_fx(s, 1);
        if (sp_amt < 0) {
            sp_amt = (int8_t)s;
            sp_base = sp_lvl = sp_curve(d2);
            ui_grid_amount(1, (float)sp_base / 255.0f);
        }
    } else {
        ui_grid_fx(s, 0);
        if (sp_amt == s) { sp_amt = -1; ui_grid_amount(-1, 0.0f); }
    }
}
static void sp_pump(int st)
{
    int i;
    if (st != 2) {                                  /* pads gone: let go of any punch-in still held */
        if (sp_live) for (i = 0; i < NFX; i++) if (Q.fx_live[i]) ui_grid_fx(i, 0);
        if (sp_amt >= 0) { sp_amt = -1; ui_grid_amount(-1, 0.0f); }
        sp_live = 0;
        return;
    }
    sp_live = 1;
}

void grid_mono_key(int x, int y, int down)           /* a monome key: the Launchpad's pad or button it stands for */
{
    int i = mono_idx(x, y, plat_grid_cols());
    if (!i) return;
    if (i % 10 == 9 || i > 90) grid_event(0xB0, (uint8_t)i, down ? 127u : 0u);          /* the morph column, play, REC: buttons */
    else grid_event(down ? 0x90 : 0x80, (uint8_t)i, down ? 127u : 0u);
}

static int fx_any_live(void)
{
    int i;
    for (i = 0; i < NFX; i++) if (Q.fx_live[i]) return 1;
    return 0;
}

void grid_event(uint8_t status, uint8_t d1, uint8_t d2)
{
    if (plat_grid_model() == 3) { sp_event(status & 0xF0, status & 0x0F, d1, d2); return; }
    if (plat_grid_model() == 5) {                    /* an older Launchpad: its numbers to the MK3's */
        int k = mk1_idx(status & 0xF0, d1);
        if (!k) return;
        if ((status & 0xF0) == 0x80) d2 = 0;
        d1 = (uint8_t)k;
        status = k % 10 == 9 || k > 90 ? 0xB0 : 0x90;
    }
    int ty = status & 0xF0, on = (ty == 0x90 || ty == 0xB0) && d2 > 0, col = d1 % 10, row = d1 / 10;
    if (ty == 0x90 || ty == 0x80) {                  /* the 8 x 8 pads */
        if (col < 1 || col > 8 || row < 1 || row > 8) return;
        if (col == 8 && (lp_amt_held[row - 1] || fx_any_live())) {   /* amount slider, held: only with a punch-in held */
            int i, top = -1;
            lp_amt_held[row - 1] = (uint8_t)on;
            for (i = 0; i < 8; i++) if (lp_amt_held[i]) top = i;
            ui_grid_amount(top >= 0, top >= 0 ? (float)top / 7.0f : 0.0f);
            return;
        }
        if (row >= 5) {
            int r = 8 - row;
            if (col == 5) lp_trk_held = on ? (uint8_t)(r + 1) : lp_trk_held == r + 1 ? 0 : lp_trk_held;
            if (!on) return;
            if (col >= 7 && (row == 7 || row == 6)) {   /* the drum pads, 2 x 2 beside the tracks: K S over H P (REC: recorded) */
                int ch = (7 - row) * 2 + col - 7;
                int vol = 0;
                if (plat_grid_model() == 1) {         /* Pro MK3: velocity pads. A gentle curve: a light touch is a
                                                       * ghost note, an ordinary hit lands high (x^0.7 over 1..8) */
                    float x = (float)d2 / 127.0f;
                    vol = 1 + (int)(7.0f * pl_powf(x, 0.7f) + 0.5f);
                }
                lp_hit[ch] = 4;
                ui_grid_pad(ch, vol);
                return;
            }
            if (col <= 4 && lp_trk_held) ui_grid_len(lp_trk_held - 1, r * 4 + col);   /* track held: its last step */
            else if (col <= 4) ui_grid_step(r * 4 + col - 1);
            else if (col == 5) ui_grid_track(r);
            else if (col == 6) ui_grid_mute(r);
            return;
        }
        if (col >= 5) { if (on) ui_grid_pattern((4 - row) * 4 + col - 5); return; }   /* a pattern, bottom right */
        if (col <= 4 && row <= 4) ui_grid_fx((4 - row) * 4 + col - 1, on);   /* a punch-in, as on the FM-1's page */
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
    if (d1 == LP_REC && on) ui_grid_rec();
    if (d1 == LP_PDICE && on) { ui_grid_patdice(); lp_pdice_flash = 4; }
    if (d1 == LP_FILL) ui_fill(FILL_GRID, on);
    if (d1 == LP_KIT && on) { ui_grid_kitdice(); lp_kit_flash = 4; }
    if ((d1 == LP_UNDO || d1 == LP_REDO) && on) { ui_grid_undo(d1 == LP_REDO); lp_undo_flash[d1 == LP_REDO] = 4; }
}

void grid_pump(void)
{
    static const uint8_t PROG[9] = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x0D, 0x0E, 0x01, 0xF7};
    uint8_t sx[7 + 12 * 5 + 1];
    int i, n, room, st = plat_grid_state();
    if (plat_grid_model() == 3 || sp_live) {        /* a pad controller instead */
        if (st != lp_state) {
            if (st == 2) toast("pads on");
            else if (st == 1) toast(lp_state == 2 ? "pads gone" : "looking for pads");
            else if (lp_state) toast("pads off");
            lp_state = st;
        }
        sp_pump(plat_grid_model() == 3 ? st : 0);
        if (plat_grid_model() == 3) return;
    }
    if (st != lp_state) {
        int mn = plat_grid_model() == 4;
        if (st == 2) toast(mn ? "monome on" : "launchpad on");
        else if (st == 1) toast(lp_state == 2 ? (mn ? "monome gone" : "launchpad gone") : "looking for a grid");
        else if (lp_state) toast(mn ? "monome off" : "launchpad off");
        lp_state = st;
    }
    if (st != 2) {
        if (lp_prog) {                               /* (gone: nothing stays held) */
            for (i = 0; i < NFX; i++) if (Q.fx_live[i]) ui_grid_fx(i, 0);
            if (Q.fill_held & FILL_GRID) ui_fill(FILL_GRID, 0);
            for (i = 0; i < 8; i++) if (lp_morph_held[i]) { lp_morph_held[i] = 0; ui_grid_morph(0, 0.0f); }
            for (i = 0; i < 8; i++) lp_amt_held[i] = 0;
            ui_grid_amount(0, 0.0f);
        }
        lp_prog = 0;
        return;
    }
    if (plat_grid_model() == 4) {                    /* a monome grid: levels as mext words, once its size is known */
        static int cols;
        int cc = plat_grid_cols(), sent = 0;
        if (!lp_prog) { pl_memset(lp_led, 0xFF, sizeof lp_led); pl_memset(lp_morph_held, 0, sizeof lp_morph_held); pl_memset(lp_amt_held, 0, sizeof lp_amt_held); lp_prog = 1; }
        if (!cc) return;
        if (cc != cols) { cols = cc; pl_memset(lp_led, 0xFF, sizeof lp_led); }
        for (i = 0; i < NTRK; i++) if (lp_hit[i]) lp_hit[i]--;
        if (lp_kit_flash) lp_kit_flash--;
    if (lp_pdice_flash) lp_pdice_flash--;
        for (i = 0; i < 2; i++) if (lp_undo_flash[i]) lp_undo_flash[i]--;
        compose();
        room = plat_grid_room() - 4;
        for (i = 11; i <= 99 && room > 0 && sent < 24; i++) {
            uint32_t w = lp_want[i];
            int x, y;
            if (i % 10 == 0 || w == lp_led[i]) continue;
            if (!mono_xy(i, cc, &x, &y)) { lp_led[i] = w; continue; }
            {
                uint8_t m[4];
                m[0] = 0x18; m[1] = (uint8_t)x; m[2] = (uint8_t)y; m[3] = (uint8_t)mono_level(w);
                plat_grid_send(m, 4);
            }
            lp_led[i] = w;
            room--; sent++;
        }
        return;
    }
    if (plat_grid_model() == 5) {                    /* an older Launchpad: one short message an LED */
        uint8_t m[3];
        room = plat_grid_room() - 4;
        if (!lp_prog) {                              /* a new connection: all dark, the X-Y layout */
            if (room < 2) return;
            m[0] = 0xB0; m[1] = 0; m[2] = 0;
            plat_grid_send(m, 3);
            m[2] = 1;
            plat_grid_send(m, 3);
            pl_memset(lp_led, 0xFF, sizeof lp_led);
            pl_memset(lp_morph_held, 0, sizeof lp_morph_held);
            pl_memset(lp_amt_held, 0, sizeof lp_amt_held);
            lp_prog = 1;
            return;
        }
        for (i = 0; i < NTRK; i++) if (lp_hit[i]) lp_hit[i]--;
        if (lp_kit_flash) lp_kit_flash--;
        if (lp_pdice_flash) lp_pdice_flash--;
        for (i = 0; i < 2; i++) if (lp_undo_flash[i]) lp_undo_flash[i]--;
        compose();
        for (i = 11; i <= 98 && room > 0; i++) {     /* (lp_led holds the velocities: a change the LED can't show costs nothing) */
            uint32_t v;
            if (i % 10 == 0) continue;
            v = mk1_vel(lp_want[i]);
            if (v == lp_led[i] || !mk1_led(i, (uint8_t)v, m)) continue;
            plat_grid_send(m, 3);
            lp_led[i] = v;
            room--;
        }
        return;
    }
    if (!lp_prog) {                                  /* a new connection: programmer mode, every LED unknown */
        if (plat_grid_room() < 4) return;
        {
            uint8_t pg[9];
            pl_memcpy(pg, PROG, 9);
            pg[5] = DEVID[plat_grid_model() % 3];   /* each Launchpad answers its own device byte */
            plat_grid_send(pg, 9);
        }
        pl_memset(lp_led, 0xFF, sizeof lp_led);
        pl_memset(lp_morph_held, 0, sizeof lp_morph_held);
        pl_memset(lp_amt_held, 0, sizeof lp_amt_held);
        lp_prog = 1;
        return;
    }
    for (i = 0; i < NTRK; i++) if (lp_hit[i]) lp_hit[i]--;
    if (lp_kit_flash) lp_kit_flash--;
    if (lp_pdice_flash) lp_pdice_flash--;
    for (i = 0; i < 2; i++) if (lp_undo_flash[i]) lp_undo_flash[i]--;
    compose();
    room = plat_grid_room() - 4;
    for (;;) {
        sx[0] = 0xF0; sx[1] = 0x00; sx[2] = 0x20; sx[3] = 0x29; sx[4] = 0x02; sx[5] = DEVID[plat_grid_model() % 3]; sx[6] = 0x03;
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
