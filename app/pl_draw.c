/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the pictures. PlayLoop's NEO look (block lettering, notched cells, black slabs,
 * hazard stripes, inversion) laid out for the FM-1's 240 x 240 screen:
 *    0..17   header slab: page, pattern, tempo, transport
 *   20..145  the page: on step pages the four tracks as 16-step lanes, one column per white key
 *  148..205  the knob bar: what KNOB 1-4 set right now
 *  208..239  the keyboard: the 16 white keys and what each black key does
 * Type (1.1 layout pass): the block caps carry numbers, values and titles; Roobert carries labels, captions
 * and help in sentence case. Every text has its own box and is measured before it is drawn: a value that
 * does not fit in block caps falls back to Roobert, nothing is drawn over anything else. */
#include "pl_ui.h"
#include "pl_gfx.h"
#include "pl_icons.h"
#include "pl_port.h"

#define HDR_H 18
#define LANE_X 16
#define STEP_W 14
#define CY0 20
#define CY1 146
#define KB_Y 148
#define KB_H 58
#define KS_Y 208

static const char TRK[4] = {'K', 'S', 'H', 'P'};
static const char *const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const PALETTE_SHORT[6] = {"PLAY", "PAPER", "NIGHT", "AMBER", "MINT", "BLUE"};

static void upcase(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

/* "REPEAT" -> "Repeat", "EQ HZ" stays: a name in capitals goes to sentence case, words of up to two
 * letters (FM, EQ, HZ) keep theirs; names that already have small letters stay as they are */
static void sentence(char *s)
{
    char *p, *w;
    for (p = s; *p; p++) if (*p >= 'a' && *p <= 'z') return;
    for (w = s; *w;) {
        char *e = w;
        while (*e && *e != ' ') e++;
        if (e - w > 2)
            for (p = (w == s) ? w + 1 : w; p < e; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
        w = *e ? e + 1 : e;
    }
}
static void first_up(char *s) { if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

/* text in a box of width w: block caps at scale sc if they fit, else Roobert, cut to fit */
static void fit_value(const char *v, int x, int y_caps, int y_text, int w, int sc, int c)
{
    char t[24];
    if (g_caps_w(v, sc) <= w) { g_caps(v, x, y_caps, sc, c); return; }
    pl_strncpy(t, v, sizeof t);
    while (g_text_w(t) > w && pl_strlen(t) > 1) t[pl_strlen(t) - 1] = 0;
    g_text(t, x, y_text, c);
}

static int step_x(int s) { return LANE_X + s * STEP_W + 1; }

/* ------------------------------------------------------------ header */

static void draw_header_h(int hh)
{
    char b[16];
    int x, ty = (hh - 10) / 2;
    static const char *const *const ICONS[NPAGES] = {IC_VOL, IC_PIT, IC_PAN, IC_CHN, IC_SND, IC_SYN, IC_RND, IC_FX, IC_MIX,
                                                     IC_PAT, IC_SNG, IC_LIB, IC_CHN};
    g_fill(0, 0, GW, hh, C_INK);
    g_icon(ICONS[U.page], 12, 3, ty - 1, 1, C_PAPER);
    if (U.page == PG_SYNTH) g_fmt(b, sizeof b, "SYNTH %s", LAB_COLNAME[U.sub]);
    else pl_strncpy(b, page_name(U.page), sizeof b);
    g_caps(b, 19, ty, 2, C_PAPER);
    /* right: transport, pattern, tempo */
    x = GW - 4;
    if (Q.playing) g_tri(x - 8, ty, x - 8, ty + 9, x, ty + 4, C_PAPER);
    else g_fill(x - 8, ty + 1, 8, 8, C_PAPER);
    if (ui_rec_armed() && (frame / 12) % 2 == 0) g_disc(x - 15, ty + 4, 3, C_PAPER);
    else if (ui_rec_armed()) g_circle(x - 15, ty + 4, 3, C_PAPER);
    x -= 24;
    g_itoa(S.bpm, b);
    g_caps_r(b, x, ty, 2, C_PAPER);
    x -= g_caps_w(b, 2) + 8;
    g_fmt(b, sizeof b, "%c%02d", S.song_on ? 'S' : 'P', Q.cur_slot + 1);
    g_caps_r(b, x, ty, 2, C_PAPER);
    if (S.morph > 0.0f) {                              /* morph: a hairline along the bottom, as on the Playdate */
        int mw = (int)(S.morph * GW + 0.5f);
        g_fill(0, hh - 2, mw, 2, C_XOR);
    }
}

static void draw_header(void) { draw_header_h(HDR_H); }

/* the header in focus (36 px, drawn from y0 down): the page that just came in, or what the top encoders
 * change (tempo, morph, sound), in big letters instead of a card over the steps */
#define HDR_BIG 36
static int hdr_kind(void)
{
    if (U.overlay == OV_TEMPO) return 1;
    if (U.overlay == OV_MORPH) return 2;
    if (U.overlay == OV_PRESET) return 3;
    return 0;
}

static void draw_header_big(int y0)
{
    static const char *const *const ICONS[NPAGES] = {IC_VOL, IC_PIT, IC_PAN, IC_CHN, IC_SND, IC_SYN, IC_RND, IC_FX, IC_MIX,
                                                     IC_PAT, IC_SNG, IC_LIB, IC_CHN};
    char b[40];
    int kind = hdr_kind();
    g_fill(0, y0, GW, HDR_BIG, C_INK);
    if (kind == 1) {                                   /* tempo: the number big, swing and the beat beside it */
        uint32_t now = eng_now(), sp = pl_f2u(seq_step_samples() * 4.0f);
        g_caps("TEMPO", 6, y0 + 5, 2, C_PAPER);
        if (S.swing <= 50) pl_strncpy(b, "Swing off", sizeof b); else g_fmt(b, sizeof b, "Swing %d%%", S.swing);
        g_text(b, 6, y0 + 19, C_PAPER);
        g_disc(118, y0 + 18, Q.playing && now - Q.beat_at < sp / 4u ? 6 : 3, C_PAPER);
        g_itoa(S.bpm, b);
        g_caps_r(b, GW - 6, y0 + 6, 5, C_PAPER);
    } else if (kind == 2) {                            /* morph: the amount big, a bar under it */
        g_caps("MORPH", 6, y0 + 5, 2, C_PAPER);
        g_text("blends every sound", 6, y0 + 19, C_PAPER);
        g_fmt(b, sizeof b, "%d%%", (int)(S.morph * 100.0f + 0.5f));
        g_caps_r(b, GW - 6, y0 + 4, 4, C_PAPER);
        g_fill(0, y0 + HDR_BIG - 3, (int)(S.morph * GW + 0.5f), 3, C_PAPER);
    } else if (kind == 3) {                            /* a sound browsed: its slot, then its name as big as fits */
        int snd = CH[Q.cur].last.snd & 3, sc;
        g_fmt(b, sizeof b, "SOUND %c%d", TRK[Q.cur], snd + 1);
        g_caps(b, 6, y0 + 3, 1, C_PAPER);
        lab_browse_name(Q.cur, snd, b, sizeof b);
        upcase(b);
        sc = g_caps_w(b, 4) <= GW - 12 ? 4 : g_caps_w(b, 3) <= GW - 12 ? 3 : 2;
        g_caps(b, 6, y0 + 11 + (4 - sc) * 3, sc, C_PAPER);
    } else {                                           /* a new page: its icon and name, big */
        g_icon(ICONS[U.page], 12, 6, y0 + 6, 2, C_PAPER);
        if (U.page == PG_SYNTH) g_fmt(b, sizeof b, "SYNTH %s", LAB_COLNAME[U.sub]);
        else pl_strncpy(b, page_name(U.page), sizeof b);
        g_caps(b, 38, y0 + 8, g_caps_w(b, 4) <= GW - 44 ? 4 : 3, C_PAPER);
    }
}

/* ------------------------------------------------------------ the lanes */

static float lane_frac(const step_t *st, int *bi)   /* the page's value of a step, 0..1 (or -1..1) */
{
    *bi = 0;
    switch (U.page) {
    case PG_PITCH: *bi = 1; return (float)st->pit / 24.0f;
    case PG_GROOVE: return (float)st->dly / 7.0f;
    case PG_TRACK: return (float)(st->len - 1) / 11.0f;
    default: return (float)(st->vol - 1) / 7.0f;
    }
}

static void draw_note_tall(int x, int y, int h, const step_t *st, int ins)
{
    int bi, bh, by;
    float f = lane_frac(st, &bi);
    if (bi) {                                          /* pitch: from the middle up or down */
        int mid = y + h / 2, d = (int)(f * (h / 2 - 2));
        if (d >= 0) { by = mid - d - 3; bh = d + 4; }
        else { by = mid - 1; bh = -d + 4; }
    } else {
        bh = 8 + (int)(f * (h - 8) + 0.5f);
        by = y + h - bh;
    }
    if (ins > 0) { g_fill(x + ins, by + ins, 12 - 2 * ins, bh - 2 * ins > 1 ? bh - 2 * ins : 1, C_INK); return; }
    if (st->prob < 100) {                              /* chance: a dotted bar, the denser the likelier */
        g_rect(x, by, 12, bh, C_INK);
        if (st->prob >= 50) g_dither(x + 1, by + 1, 10, bh - 2);
        else { int j; for (j = by + 2; j < by + bh - 1; j += 3) g_fill(x + 2, j, 8, 1, C_INK); }
    } else {
        g_fill(x, by, 12, bh, C_INK);
    }
    g_notch(x, by, 12, 3, -1);
    if (st->rat > 1 && bh >= 8) {                      /* ratchet: one paper tick per hit along the top */
        int k, gap = st->rat > 4 ? 2 : 3;
        for (k = 0; k < st->rat; k++) g_fill(x + 1 + k * gap, by + 4, 1, 3, C_PAPER);
    }
    if (st->met > 1) g_tri(x, by + bh - 4, x, by + bh - 1, x + 3, by + bh - 1, C_PAPER);   /* meta: a second cut */
    if (U.page == PG_GROOVE && st->pan) {              /* pan: a paper tick across the bar */
        int px = x + 6 + st->pan * 5 / 4;
        g_fill(px - 1 < x ? x : px - 1, by + 2, 2, bh - 3 > 1 ? bh - 3 : 1, C_XOR);
    }
    if (U.page == PG_SOUND || U.page == PG_SYNTH) {   /* the sound slot, as a digit */
        char d[2] = {(char)('1' + (st->snd & 3)), 0};
        if (bh >= 14) g_caps(d, x + 3, by + bh - 12, 2, C_PAPER);
    }
}

static void draw_lanes(int y0, int tall, int small, int gap, int only_cur)
{
    int i, s, y = y0, ytot = only_cur ? tall : tall + 3 * (small + gap);
    for (s = 4; s < STEPS; s += 4) {                   /* beats: dotted lines between the groups of four */
        int x = LANE_X + s * STEP_W, j;
        for (j = y0; j < y0 + ytot; j += 2) g_pixel(x, j, C_INK);
    }
    for (i = 0; i < NTRK; i++) {
        const track_t *tr = &S.pat[Q.cur_slot].t[i];
        int cur = i == Q.cur, h = cur ? tall : small, head = Q.playing ? CH[i].shown : -1;
        char L[2] = {TRK[i], 0};
        if (only_cur && !cur) continue;
        /* the track letter */
        {   /* the track letter: muted crossed out, quiet because of a solo a thin cross, solo a dot */
            int fg = cur ? C_PAPER : C_INK, ly = cur ? y + 3 : y + (h - 10) / 2, fl = U.pad_flash[i] > 0;
            if (cur) g_fill(0, y, LANE_X - 2, h, C_INK);
            if (fl) g_fill(0, ly - 2, LANE_X - 2, 14, C_XOR);
            g_caps(L, 4, ly, 2, fl ? (cur ? C_INK : C_PAPER) : fg);
            if (Q.solo == i) g_fill(11, ly, 3, 3, fg);
            else if (CH[i].mute) { g_line(1, ly + 11, LANE_X - 4, ly - 1, fg); g_line(2, ly + 11, LANE_X - 3, ly - 1, fg); }
            else if (ch_silent(i)) g_line(1, ly + 11, LANE_X - 4, ly - 1, fg);
        }
        for (s = 0; s < STEPS; s++) {
            int x = step_x(s);
            const step_t *st = &tr->s[s];
            if (s >= tr->len) {                       /* beyond the track: a small cross */
                g_fill(x + 4, y + h / 2, 5, 1, C_INK);
                g_fill(x + 6, y + h / 2 - 2, 1, 5, C_INK);
                continue;
            }
            if (cur) {
                int pop = U.pop[s];
                if (st->on && pop < 0) continue;      /* (a roll reveals left to right) */
                if (st->on) draw_note_tall(x, y, h, st, pop < 4 ? 3 - pop : 0);
                else {
                    g_fill(x + 5, y + h - 3, 2, 2, C_INK);
                    if (U.ghost[s] < 5) g_dither(x + U.ghost[s], y + h - 20 + U.ghost[s] * 3, 12 - 2 * U.ghost[s], 20 - U.ghost[s] * 3);
                }
            } else if (st->on) {
                int bh = st->vol <= 3 ? h / 2 : h - 2;
                if (ch_silent(i)) g_dither(x, y + h - bh, 12, bh);
                else g_fill(x, y + h - bh, 12, bh, C_INK);
                g_notch(x, y + h - bh, 12, 2, -1);
            } else {
                g_fill(x + 5, y + h - 2, 2, 1, C_INK);
            }
        }
        if (head >= 0 && head < tr->len) g_fill(step_x(head) - 1, y - 1, 14, h + 2, C_XOR);   /* the playhead */
        if (cur) {                                     /* the cursor and the held keys */
            for (s = 0; s < STEPS; s++)
                if (((U.held_steps >> s) & 1u) || (s == U.cursor && !U.held_steps))
                    g_brackets(step_x(s), y, 12, h, 2, 4, 2, C_INK);
        }
        y += h + gap;
    }
}

static void draw_ruler(int y)
{
    int s;
    for (s = 0; s <= STEPS; s++) {
        int x = LANE_X + s * STEP_W;
        g_fill(x, y + ((s % 4) ? 2 : 0), 1, (s % 4) ? 2 : 4, C_INK);
    }
    g_fill(LANE_X, y + 4, STEPS * STEP_W + 1, 1, C_INK);
    {   /* the bar position of the pattern */
        if (Q.playing) {
            int x = step_x(Q.bar_shown);
            g_fill(x, y, 12, 4, C_INK);
        }
    }
}

/* ------------------------------------------------------------ the knob bar */

typedef struct { char label[16]; char value[20]; float frac; int bi, empty; } kslot_t;

static void slot_label(kslot_t *k, const char *l) { pl_strncpy(k->label, l, sizeof k->label); sentence(k->label); }

static void fill_step_slots(kslot_t *k, char *cap, int capn)
{
    step_t *t = 0, *s = S.pat[Q.cur_slot].t[Q.cur].s;
    const track_t *tr = &S.pat[Q.cur_slot].t[Q.cur];
    int i, n = 0;
    if (U.held_steps) {
        for (i = 0; i < STEPS; i++)
            if (((U.held_steps >> i) & 1u) && s[i].on) { if (!t) t = &s[i]; n++; }
        if (n > 1) g_fmt(cap, capn, "%d steps on %c", n, TRK[Q.cur]);
        else if (t) g_fmt(cap, capn, "Step %d on %c", (int)(t - s) + 1, TRK[Q.cur]);
    } else if (s[U.cursor].on) {
        t = &s[U.cursor];
        g_fmt(cap, capn, "Step %d on %c", U.cursor + 1, TRK[Q.cur]);
    }
    if (!t) { t = &CH[Q.cur].last; g_fmt(cap, capn, "Next note on %c", TRK[Q.cur]); }
    switch (U.page) {
    case PG_PITCH:
        slot_label(&k[0], "Note"); pl_strncpy(k[0].value, NOTE_NAMES[((t->pit % 12) + 12) % 12], 20);
        k[0].frac = (float)(((t->pit % 12) + 12) % 12) / 11.0f;
        slot_label(&k[1], "Octave");
        {
            int o = t->pit >= 0 ? t->pit / 12 : -((-t->pit + 11) / 12);
            g_fmt(k[1].value, 20, o ? "%+d" : "%d", o);
            k[1].frac = (float)o / 2.0f; k[1].bi = 1;
        }
        slot_label(&k[2], "Bend"); g_fmt(k[2].value, 20, t->bnd ? "%+d" : "%d", t->bnd); k[2].frac = t->bnd / 8.0f; k[2].bi = 1;
        slot_label(&k[3], "Rate"); g_itoa(t->bln, k[3].value); k[3].frac = (t->bln - 1) / 11.0f;
        break;
    case PG_GROOVE:
        slot_label(&k[0], "Delay"); g_fmt(k[0].value, 20, "%d/8", t->dly); k[0].frac = t->dly / 7.0f;
        slot_label(&k[1], "Pan");
        if (t->pan == 0) pl_strncpy(k[1].value, "C", 20);
        else g_fmt(k[1].value, 20, "%c%d", t->pan < 0 ? 'L' : 'R', t->pan < 0 ? -t->pan : t->pan);
        k[1].frac = t->pan / 4.0f; k[1].bi = 1;
        slot_label(&k[2], "Length"); g_itoa(t->len, k[2].value); k[2].frac = (t->len - 1) / 11.0f;
        slot_label(&k[3], "Swing");
        if (S.swing <= 50) pl_strncpy(k[3].value, "OFF", 20); else g_fmt(k[3].value, 20, "%d%%", S.swing);
        k[3].frac = (S.swing - 50) / 25.0f;
        break;
    case PG_TRACK: {
        static const char *const PS[3] = {"PLAY", "MUTE", "SOLO"};
        int ps = Q.solo == Q.cur ? 2 : CH[Q.cur].mute ? 1 : 0;
        slot_label(&k[0], "Steps"); g_itoa(tr->len, k[0].value); k[0].frac = (tr->len - 1) / 15.0f;
        slot_label(&k[1], "Speed"); g_fmt(k[1].value, 20, "1/%d", 16 / (tr->div ? tr->div : 1));
        k[1].frac = tr->div == 4 ? 1.0f : tr->div == 2 ? 0.5f : 0.0f;
        slot_label(&k[2], "Plays"); pl_strncpy(k[2].value, PS[ps], 20); k[2].frac = ps / 2.0f;
        k[3].empty = 1;
        g_fmt(cap, capn, "Track %c", TRK[Q.cur]);
        break;
    }
    default: {
        int r = 0;
        while (r < 4 && RATCHETS[r] != t->rat) r++;
        slot_label(&k[0], "Level"); g_itoa(t->vol, k[0].value); k[0].frac = (t->vol - 1) / 7.0f;
        slot_label(&k[1], "Ratchet"); g_fmt(k[1].value, 20, "%dX", t->rat > 0 ? t->rat : 1); k[1].frac = r / 4.0f;
        slot_label(&k[2], "Chance"); g_fmt(k[2].value, 20, "%d%%", t->prob); k[2].frac = (t->prob - 10) / 90.0f;
        slot_label(&k[3], "Loops");
        if (t->met <= 1) pl_strncpy(k[3].value, "ALL", 20);
        else g_fmt(k[3].value, 20, "%d/%d", t->mph + 1, t->met);
        k[3].frac = cond_index(t) / 6.0f;
    }
    }
}

static void knob_slots(kslot_t *k, char *cap, int capn, const char **hint)
{
    int i, snd = CH[Q.cur].last.snd & 3;
    for (i = 0; i < 4; i++) { k[i].label[0] = 0; k[i].value[0] = 0; k[i].frac = 0; k[i].bi = 0; k[i].empty = 0; }
    cap[0] = 0;
    *hint = "";
    switch (U.page) {
    case PG_STEP: case PG_PITCH: case PG_GROOVE:
        fill_step_slots(k, cap, capn);
        *hint = U.held_steps ? "" : "hold a step, turn";
        break;
    case PG_TRACK:
        fill_step_slots(k, cap, capn);
        *hint = "M: mute, solo";
        break;
    case PG_SOUND: {
        static const char *const L[4] = {"Tune", "Decay", "Tone", "Target"};
        const shape_t *sh = &SHAPE(Q.cur, snd);
        for (i = 0; i < 3; i++) {
            slot_label(&k[i], L[i]);
            shape_text(Q.cur, snd, i, k[i].value, 20);
            upcase(k[i].value);
        }
        slot_label(&k[3], L[3]);
        if (sh->to == snd) pl_strncpy(k[3].value, "OFF", 20);
        else g_fmt(k[3].value, 20, "%c%d", TRK[Q.cur], sh->to + 1);
        k[0].frac = sh->tune / 12.0f; k[0].bi = 1;
        k[1].frac = sh->dec / 8.0f; k[1].bi = 1;
        k[2].frac = sh->tone / 10.0f; k[2].bi = 1;
        k[3].frac = sh->to / 3.0f;
        g_fmt(cap, capn, "%c%d %s", TRK[Q.cur], snd + 1, KIT(Q.cur, snd).name);
        first_up(cap);
        *hint = "ENV: dice";
        break;
    }
    case PG_SYNTH:
        for (i = 0; i < 4; i++) {
            int p = LAB_COLS[U.sub][i];
            if (p == 255) { k[i].empty = 1; continue; }
            slot_label(&k[i], LABP[p].name);
            lab_text(Q.cur, snd, p, k[i].value, 20);
            upcase(k[i].value);
            k[i].frac = lab_frac(Q.cur, snd, p, &k[i].bi);
        }
        g_fmt(cap, capn, "%c%d %s", TRK[Q.cur], snd + 1, KIT(Q.cur, snd).name);
        *hint = "EDIT: next";
        break;
    case PG_RANDOM:
        slot_label(&k[0], "Style"); pl_strncpy(k[0].value, style_name(SET.rnd_style), 20); upcase(k[0].value);
        k[0].frac = SET.rnd_style / (float)(NSTYLES - 1);
        slot_label(&k[1], "Density"); g_itoa(SET.rnd_density, k[1].value); k[1].frac = (SET.rnd_density - 1) / 7.0f;
        k[2].empty = k[3].empty = 1;
        g_fmt(cap, capn, "ARP: roll %c", TRK[Q.cur]);
        *hint = "hold: all + kit";
        break;
    case PG_FX:
        for (i = 0; i < 4; i++) {
            int fx = U.fx_row * 4 + i;
            slot_label(&k[i], FXDEF[fx].name);
            fx_text(fx, k[i].value, 20);
            upcase(k[i].value);
            k[i].frac = Q.fx_live[fx] ? S.fxamt[fx] : Q.fx_use[fx];
        }
        pl_strncpy(cap, ui_rec_armed() ? (Q.erasing ? "Erasing the lane" : "REC: hold effects") : "Hold keys for effects",
                   (size_t)capn);
        *hint = "C: clear lane";
        break;
    case PG_MIX: {
        static const char *const L[4] = {"Level", "Comp", "Drive", "Reverb"};
        const uint8_t v[4] = {S.mix.vol, S.mix.comp, S.mix.drive, S.mix.verb};
        for (i = 0; i < 4; i++) {
            slot_label(&k[i], L[i]);
            if (i && v[i] == 0) pl_strncpy(k[i].value, "OFF", 20);
            else if (i) g_fmt(k[i].value, 20, "%d%%", v[i]);
            else g_itoa(v[i], k[i].value);
            k[i].frac = v[i] / 100.0f;
        }
        pl_strncpy(cap, U.load_txt, (size_t)capn);
        *hint = "GLO: setup";
        break;
    }
    case PG_PATTERN:
        slot_label(&k[0], "Tempo"); g_itoa(S.bpm, k[0].value); k[0].frac = (S.bpm - 40) / 200.0f;
        k[1].empty = k[2].empty = k[3].empty = 1;
        g_fmt(cap, capn, "Pattern %d", Q.cur_slot + 1);
        *hint = "hold one, tap: copy";
        break;
    case PG_SONG: {
        int r = S.rep[U.sel_slot] ? S.rep[U.sel_slot] : 1;
        slot_label(&k[0], "Pattern");
        if (S.song[U.sel_slot]) g_fmt(k[0].value, 20, "%02d", S.song[U.sel_slot]);
        else pl_strncpy(k[0].value, "-", 20);
        k[0].frac = S.song[U.sel_slot] / 16.0f;
        slot_label(&k[1], "Repeat"); g_fmt(k[1].value, 20, "%dX", r); k[1].frac = (r - 1) / 7.0f;
        k[2].empty = k[3].empty = 1;
        g_fmt(cap, capn, "Position %d", U.sel_slot + 1);
        *hint = S.song_on ? "song is on" : "song is off";
        break;
    }
    case PG_LIB: {
        int bpm, pats;
        for (i = 0; i < 4; i++) k[i].empty = 1;
        if (plat_slot_info(U.lib_sel + 1, &bpm, &pats)) g_fmt(cap, capn, "Song %d, %d bpm, %d patterns", U.lib_sel + 1, bpm, pats);
        else g_fmt(cap, capn, "Slot %d is empty", U.lib_sel + 1);
        *hint = SET.lib_open == U.lib_sel + 1 ? "open" : "";
        break;
    }
    case PG_SETUP:
        /* COLORS: the 6 palettes, each plain then inverted (the screen shows which); USB: BOTH plays on the
         * device and over USB, ONLY silences the device while a computer records */
        slot_label(&k[0], "Colors"); pl_strncpy(k[0].value, PALETTE_SHORT[SET.palette % 6], 20);
        k[0].frac = (SET.palette * 2 + SET.invert) / 11.0f;
        slot_label(&k[1], "USB out"); pl_strncpy(k[1].value, SET.usb_only ? "ONLY" : "BOTH", 20); k[1].frac = SET.usb_only;
        slot_label(&k[2], "LEDs"); pl_strncpy(k[2].value, SET.leds == 0 ? "OFF" : SET.leds == 1 ? "DIM" : "BRIGHT", 20);
        k[2].frac = SET.leds / 2.0f;
        slot_label(&k[3], "Sync"); pl_strncpy(k[3].value, SET.sync == 2 ? "PHONES" : SET.sync ? "PULSE" : "OFF", 20); k[3].frac = SET.sync / 2.0f;
        pl_strncpy(cap, plat_version(), (size_t)capn);
        break;
    }
}

/* the knob bar: a caption row, then one card per knob: label, value, and the value as a bar */
static void draw_knob_bar_at(int KB_Y0, int rest)
{
    kslot_t k[4];
    char cap[48];
    const char *hint;
    int i, capw;
    knob_slots(k, cap, sizeof cap, &hint);
    for (i = 0; i < 4; i++) {                          /* the bars glide to their values (a new page: at once) */
        float tgt = k[i].bi ? k[i].frac : pl_clampf(k[i].frac, 0, 1);
        if (U.kb_page != U.page || k[i].empty) { U.kb_x[i] = tgt; U.kb_v[i] = 0.0f; }
        else ui_spring(&U.kb_x[i], &U.kb_v[i], tgt, 28.0f, U.dt);
        k[i].frac = U.kb_x[i];
    }
    U.kb_page = U.page;
    g_fill(0, KB_Y0, GW, 1, C_INK);
    if (rest) {                                        /* at rest: the four values as hairline bars, no words */
        for (i = 0; i < 4; i++) {
            int x = i * 60 + 4, w = 52, y = KB_Y0 + 3;
            if (k[i].empty) { int j; for (j = x; j < x + w; j += 4) g_pixel(j, y + 1, C_INK); continue; }
            g_fill(x, y + 1, w, 1, C_INK);
            if (k[i].bi) {
                int mid = x + w / 2, bw = (int)(k[i].frac * (w / 2));
                g_fill(mid, y - 1, 1, 5, C_INK);
                if (bw > 0) g_fill(mid, y, bw, 3, C_INK); else if (bw < 0) g_fill(mid + bw, y, -bw, 3, C_INK);
            } else {
                int bw = (int)(pl_clampf(k[i].frac, 0, 1) * w + 0.5f);
                if (bw > 0) g_fill(x, y, bw, 3, C_INK);
            }
        }
        return;
    }
    capw = g_text_w(cap);
    if (capw > GW - 6) {                               /* (a long name: cut, never over the hint) */
        while (g_text_w(cap) > GW - 6 && pl_strlen(cap) > 1) cap[pl_strlen(cap) - 1] = 0;
        capw = g_text_w(cap);
    }
    g_text(cap, 3, KB_Y0 + 1, C_INK);
    if (hint[0] && capw + g_text_w(hint) + 14 <= GW) g_text_r(hint, GW - 3, KB_Y0 + 1, C_INK);
    for (i = 0; i < 4; i++) {
        int x = i * 60, y = KB_Y0 + 17, w = 58;
        char lab[16];
        if (k[i].empty) {                              /* nothing on this knob: a quiet slot */
            int j;
            for (j = x + 6; j < x + w - 4; j += 4) g_pixel(j, y + 20, C_INK);
            continue;
        }
        g_rect(x + 1, y, w, 40, C_INK);
        g_notch(x + 1, y, w, 6, C_INK);
        pl_strncpy(lab, k[i].label, sizeof lab);
        while (g_text_w(lab) > w - 4 && pl_strlen(lab) > 1) lab[pl_strlen(lab) - 1] = 0;
        g_text(lab, x + 3, y + 1, C_INK);
        fit_value(k[i].value, x + 3, y + 18, y + 15, w - 6, 2, C_INK);
        /* the value as a bar along the bottom */
        g_fill(x + 4, y + 35, w - 6, 1, C_INK);
        if (k[i].bi) {
            int mid = x + 1 + w / 2, bw = (int)(k[i].frac * (w / 2 - 4));
            g_fill(mid, y + 32, 1, 5, C_INK);
            if (bw > 0) g_fill(mid + 1, y + 33, bw, 3, C_INK);
            else if (bw < 0) g_fill(mid + bw, y + 33, -bw, 3, C_INK);
        } else {
            int bw = (int)(pl_clampf(k[i].frac, 0, 1) * (w - 6) + 0.5f);
            if (bw > 0) g_fill(x + 4, y + 33, bw, 3, C_INK);
        }
    }
}

/* ------------------------------------------------------------ the keyboard */

static void draw_keystrip_at(int y, int rest)
{
    static const char *const BL[NBK] = {"K", "S", "H", "P", "1", "2", "3", "4", "M", "C", "U"};
    int w, b;
    g_fill(0, y - 1, GW, 1, C_INK);
    if (rest) {                                        /* at rest: the key LEDs as marks, no letters */
        for (w = 0; w < 16; w++) {
            int x = LANE_X + w * STEP_W, lv = pl_leds[NBTN + WHITE_KEY[w]];
            if (lv == LED_ON) g_fill(x + 3, y + 3, STEP_W - 5, 4, C_INK);
            else if (lv == LED_MID || lv == LED_BREATH) g_dither(x + 3, y + 3, STEP_W - 5, 4);
            else g_fill(x + 6, y + 5, 2, 2, C_INK);
        }
        for (b = 0; b < NBK; b++) {
            int k = BLACK_KEY[b], wl = 0, x, lv;
            for (w = 0; w < 16; w++) if (WHITE_KEY[w] < k) wl = w;
            x = LANE_X + (wl + 1) * STEP_W - 3;
            lv = pl_leds[NBTN + k];
            if (lv == LED_ON) g_fill(x, y, 7, 3, C_INK);
            else if (lv == LED_MID || lv == LED_BREATH) g_dither(x, y, 7, 3);
            else g_fill(x + 2, y, 3, 1, C_INK);
        }
        return;
    }
    for (w = 0; w < 16; w++) {
        int x = LANE_X + w * STEP_W, lv = pl_leds[NBTN + WHITE_KEY[w]];
        g_rect(x, y + 1, STEP_W + 1, 31, C_INK);
        if (lv == LED_ON) g_fill(x + 2, y + 21, STEP_W - 3, 9, C_INK);
        else if (lv == LED_MID || lv == LED_BREATH) g_dither(x + 2, y + 21, STEP_W - 3, 9);
        if (U.page == PG_FX || ((pl_leds[B_FX] == LED_ON))) {
            g_icon(FXIC[w], 8, x + 4, y + 20, 1, lv == LED_ON ? C_PAPER : C_INK);
        }
    }
    for (b = 0; b < NBK; b++) {
        int k = BLACK_KEY[b], wl = 0, x, lv;
        for (w = 0; w < 16; w++) if (WHITE_KEY[w] < k) wl = w;
        x = LANE_X + (wl + 1) * STEP_W - 5;
        lv = pl_leds[NBTN + k];
        g_fill(x, y + 1, 11, 18, C_INK);
        if (lv == LED_ON) g_rect(x + 1, y + 2, 9, 16, C_PAPER);
        g_caps(BL[b], x + 2, y + 5, 2, C_PAPER);
    }
}

/* ------------------------------------------------------------ pages */

static void cell_grid(int idx, int *x, int *y) { *x = 2 + (idx % 4) * 59; *y = CY0 + 2 + (idx / 4) * 31; }

static void draw_numbers_page(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        int x, y, filled = 0, ring = 0, pulse = 0, num = i + 1;
        char b[8];
        cell_grid(i, &x, &y);
        if (U.page == PG_PATTERN) {
            filled = pattern_has_notes(i);
            ring = Q.cur_slot == i;
            pulse = Q.queued == i;
        } else if (U.page == PG_SONG) {
            filled = S.song[i] != 0;
            num = S.song[i];
            ring = S.song_on && Q.playing && Q.song_pos - 1 == i;
            pulse = U.sel_slot == i;
        } else {
            int bpm, pats;
            filled = plat_slot_info(i + 1, &bpm, &pats);
            ring = SET.lib_open == i + 1;
            pulse = U.lib_sel == i;
        }
        if (filled) {
            int ins = U.pop[i] < 4 ? 3 - U.pop[i] : 0;
            g_fill(x + ins, y + ins, 56 - 2 * ins, 29 - 2 * ins, C_INK);
            g_notch(x, y, 56, 7, -1);
            g_fmt(b, sizeof b, "%02d", num);
            g_caps_c(b, x + 28, y + 9, 2, C_PAPER);
        } else {
            g_rect(x, y, 56, 29, C_INK);
            g_notch(x, y, 56, 7, C_INK);
            if (U.page != PG_SONG) { g_fmt(b, sizeof b, "%02d", num); g_caps_c(b, x + 28, y + 9, 2, C_INK); }
            else g_fill(x + 24, y + 14, 8, 1, C_INK);       /* an empty position: a dash */
            if (U.ghost[i] < 5) g_dither(x + U.ghost[i] * 2, y + U.ghost[i], 56 - 4 * U.ghost[i], 29 - 2 * U.ghost[i]);
        }
        if (U.page == PG_SONG) {                      /* the position, small in the corner; repeats as ticks */
            int c = filled ? C_PAPER : C_INK, r = S.rep[i] ? S.rep[i] : 1, k;
            g_fmt(b, sizeof b, "%d", i + 1);
            g_caps(b, x + 4, y + 4, 1, c);
            if (filled && r > 1)
                for (k = 0; k < r; k++) g_fill(x + 28 - r * 2 + k * 4, y + 22, 2, 3, C_PAPER);
        }
        if (ring) g_frame(x + 4, y + 4, 48, 21, 2, filled ? C_PAPER : C_INK);
        if (pulse && (frame / 10) % 2 == 0) g_brackets(x, y, 56, 29, 2, 6, 2, C_INK);
        else if (pulse) g_brackets(x, y, 56, 29, 2, 6, 1, C_INK);
    }
    if (U.page == PG_LIB && U.hold_kind == 2) {      /* hold to load: a bar fills under the slot */
        int x, y;
        cell_grid(U.hold_arg, &x, &y);
        g_fill(x, y + 25, (int)(56 * pl_clampf(U.hold_frac, 0, 1)), 4, C_XOR);
    }
}

static void draw_fx_page(void)
{
    int i, s;
    const pattern_t *pat = &S.pat[Q.cur_slot];
    /* the 16 effects, as the white keys read: four rows of four */
    for (i = 0; i < NFX; i++) {
        int x = 2 + (i % 4) * 30, y = CY0 + 3 + (i / 4) * 30;
        int on = (Q.shown_bits >> i) & 1u;
        g_rect(x, y, 28, 28, C_INK);
        g_rect(x + 1, y + 1, 26, 26, C_INK);
        g_notch(x, y, 28, 5, C_INK);
        g_icon(FXIC[i], 8, x + 6, y + 6, 2, C_INK);
        if (on) g_fill(x, y, 28, 28, C_XOR);
        if (i == Q.focus_fx) g_brackets(x, y, 28, 28, 1, 5, 2, C_INK);
    }
    {   /* the row the knobs bend */
        int y = CY0 + 3 + U.fx_row * 30;
        g_tri(124, y + 9, 124, y + 19, 120, y + 14, C_INK);
    }
    /* the automation lane: 16 steps x 16 effects */
    {
        int x0 = 128, y0 = CY0 + 3;
        if (ui_rec_armed() && (frame / 15) % 3 != 0) g_frame(x0 - 3, y0 - 3, 16 * 7 + 5, 16 * 7 + 5, 2, C_INK);
        for (s = 0; s < STEPS; s++) {
            const fxstep_t *e = &pat->fx[s];
            int x = x0 + s * 7;
            for (i = 0; i < NFX; i++) {
                int y = y0 + i * 7;
                if ((e->mask >> i) & 1u) g_fill(x, y, 6, 6, C_INK);
                else if (i % 4 == 0 && s % 4 == 0) g_pixel(x + 2, y + 2, C_INK);
            }
            if (Q.lane_pop[s] < 4) g_fill(x, y0 - 2, 6, 1, C_INK);
        }
        for (i = 1; i < 4; i++) g_fill(x0, y0 + i * 28 - 1, 16 * 7 - 1, 1, C_INK);
        g_rect(x0 - 2, y0 - 2, 16 * 7 + 3, 16 * 7 + 3, C_INK);
        for (s = 4; s < 16; s += 4) g_fill(x0 + s * 7 - 1, y0 + 16 * 7 + 1, 1, 3, C_INK);
        if (Q.playing) {
            int x = x0 + Q.bar_shown * 7 - 1;
            if (Q.erasing) g_hazard(x, y0 - 1, 8, 16 * 7 + 1);
            else g_fill(x, y0 - 1, 8, 16 * 7 + 1, C_XOR);
        }
    }
}

static void draw_sound_page(void)
{
    int s, snd = CH[Q.cur].last.snd & 3;
    for (s = 0; s < 4; s++) {
        int x = 2 + s * 59, y = CY0 + 2, w = 56, h = 62, j;
        const shape_t *sh = &SHAPE(Q.cur, s);
        char name[NAME_N + 2], d[4];
        int sel = s == snd;
        pl_strncpy(name, KIT(Q.cur, s).name, sizeof name);
        upcase(name);
        if (sel) g_fill(x, y, w, h, C_INK); else g_rect(x, y, w, h, C_INK);
        g_notch(x, y, w, 7, sel ? -1 : C_INK);
        g_fmt(d, sizeof d, "%c%d", TRK[Q.cur], s + 1);
        g_caps(d, x + 4, y + 4, 2, sel ? C_PAPER : C_INK);
        /* the name, on two lines if it has to */
        {
            char l1[NAME_N + 2];
            int n = (int)pl_strlen(name), cut = n;
            pl_strncpy(l1, name, sizeof l1);
            while (g_text_w(l1) > w - 6 && cut > 1) {
                for (cut = (int)pl_strlen(l1) - 1; cut > 0 && l1[cut] != ' '; cut--)
                    ;
                if (cut <= 0) cut = (int)pl_strlen(l1) - 1;
                l1[cut] = 0;
            }
            g_text(l1, x + 4, y + 17, sel ? C_PAPER : C_INK);
            if (cut < n) g_text(name + cut + (name[cut] == ' '), x + 4, y + 30, sel ? C_PAPER : C_INK);
        }
        for (j = 0; j < 3; j++) {                     /* tune, decay, tone: centred bars */
            int v = j == 0 ? sh->tune * 2 : j == 1 ? sh->dec * 3 : sh->tone * 2, by = y + 46 + j * 5, mid = x + w / 2;
            g_fill(mid, by, 1, 4, sel ? C_PAPER : C_INK);
            if (v > 0) g_fill(mid + 1, by + 1, v, 2, sel ? C_PAPER : C_INK);
            else if (v < 0) g_fill(mid + v, by + 1, -v, 2, sel ? C_PAPER : C_INK);
        }
        if (sh->to != s && S.morph > 0.0f) {          /* morphing towards another slot */
            char t[4];
            g_fmt(t, sizeof t, ">%d", sh->to + 1);
            g_caps_r(t, x + w - 4, y + 4, 1, sel ? C_PAPER : C_INK);
        }
    }
    draw_ruler(CY0 + 68);
    draw_lanes(CY0 + 74, 50, 0, 0, 1);
}

/* the sound as a picture: the body's and the noise's envelopes over time (solid and dotted), the
 * pitch sweep as a line, the wave and the noise filter in two small boxes */
static float env_body(const float *p, float t)
{
    float a = p[2], d = p[3], g = 2.0f * (1.0f - p[13]);
    if (g > 1.0f) g = 1.0f;
    if (t < a) return g * t / a;
    return g * pl_expf(-6.908f * (t - a) / (d > 0.003f ? d : 0.003f));
}
static float env_noise(const float *p, float t)
{
    float a = p[11], d = p[12], g = 2.0f * p[13], e;
    int shape = (int)(p[10] + 0.5f);
    if (g > 1.0f) g = 1.0f;
    if (d < 0.003f) d = 0.003f;
    if (t < a) return g * t / a;
    t -= a;
    if (shape == 1) e = 1.0f - t / d;
    else if (shape == 2) {                             /* clap: three bursts, then the tail */
        if (t < 0.033f) e = pl_expf(-6.908f * (t - 0.011f * pl_floorf(t / 0.011f)) / 0.02f);
        else e = pl_expf(-6.908f * (t - 0.033f) / d);
    } else e = pl_expf(-6.908f * t / d);
    return g * (e < 0.0f ? 0.0f : e);
}

static void draw_synth_page(void)
{
    int c, x, snd = CH[Q.cur].last.snd & 3;
    const float *p = KIT(Q.cur, snd).p;
    float T;
    for (c = 0; c < 5; c++) {                          /* the five columns as tabs: EDIT steps through */
        int tx = 2 + c * 47, sel = c == U.sub;
        if (sel) g_fill(tx, CY0 + 1, 45, 15, C_INK); else g_rect(tx, CY0 + 1, 45, 15, C_INK);
        g_caps_c(LAB_COLNAME[c], tx + 23, CY0 + 4, 2, sel ? C_PAPER : C_INK);
    }
    /* the envelope plot */
    {
        int bx = 2, by = CY0 + 20, bw = 160, bh = CY1 - CY0 - 22, y0 = by + bh - 2;
        float dmax = p[3] + p[2];
        if (p[12] + p[11] > dmax) dmax = p[12] + p[11];
        T = pl_clampf(dmax * 0.8f, 0.08f, 2.0f);
        g_rect(bx, by, bw, bh, C_INK);
        for (x = 1; x < bw - 1; x++) {
            float t = T * (float)x / (float)(bw - 2);
            int hb = (int)(env_body(p, t) * (bh - 14) + 0.5f), hn = (int)(env_noise(p, t) * (bh - 14) + 0.5f);
            if (hb > 0) g_fill(bx + x, y0 - hb, 1, hb, C_INK);
            if (hn > 0) {
                int j;
                for (j = 0; j < hn; j++) if (((bx + x) + (y0 - j)) % 2 == 0) g_pixel(bx + x, y0 - j, C_XOR);
                g_pixel(bx + x, y0 - hn, C_INK);
            }
        }
        if ((int)(p[4] + 0.5f) == 0 && p[6] != 0.0f) {   /* the pitch sweep, in semitones over time */
            int py0 = by + 12, lastx = -1, lasty = 0;
            for (x = 1; x < bw - 1; x += 2) {
                float t = T * (float)x / (float)(bw - 2), st = p[6] * pl_expf(-6.908f * t / (p[5] > 0.002f ? p[5] : 0.002f));
                int py = py0 + (int)(pl_clampf(-st / 48.0f, -0.2f, 1.0f) * 30.0f);
                if (lastx >= 0) g_line(bx + lastx, lasty, bx + x, py, C_XOR);
                lastx = x; lasty = py;
            }
        }
        {
            char tb[16];
            int ms = (int)(T * 1000.0f + 0.5f);
            if (ms >= 1000) g_fmt(tb, sizeof tb, "%d.%dS", ms / 1000, ms / 100 % 10); else g_fmt(tb, sizeof tb, "%dMS", ms);
            g_fill(bx + bw - g_caps_w(tb, 1) - 4, by + 2, g_caps_w(tb, 1) + 3, 8, C_PAPER);
            g_caps_r(tb, bx + bw - 3, by + 3, 1, C_INK);
        }
    }
    /* the wave */
    {
        int bx = 166, by = CY0 + 20, bw = 72, bh = 50, w = (int)(p[0] + 0.5f), lastx = 0, lasty = 0;
        static const char *const WN[3] = {"SINE", "TRI", "SAW"};
        g_rect(bx, by, bw, bh, C_INK);
        for (x = 0; x < bw - 8; x++) {
            float ph = (float)x / (float)(bw - 8) * 1.5f, v;
            ph -= pl_floorf(ph);
            v = w == 0 ? pl_fsin01(ph) : w == 1 ? 1.0f - 4.0f * pl_absf(pl_wrap01(ph + 0.25f) - 0.5f) : 2.0f * pl_wrap01(ph + 0.5f) - 1.0f;
            {
                int y = by + 22 - (int)(v * 14.0f);
                if (x) g_line(bx + 4 + lastx, lasty, bx + 4 + x, y, C_INK);
                lastx = x; lasty = y;
            }
        }
        g_caps(WN[pl_clampi(w, 0, 2)], bx + 4, by + bh - 9, 1, C_INK);
    }
    /* the noise filter */
    {
        int bx = 166, by = CY0 + 74, bw = 72, bh = CY1 - CY0 - 76, ft = (int)(p[7] + 0.5f), lastx = 0, lasty = 0;
        float fc = pl_log2f(p[8] / 60.0f) / pl_log2f(16000.0f / 60.0f), q = p[9];
        static const char *const FN[3] = {"LOW", "BAND", "HIGH"};
        g_rect(bx, by, bw, bh, C_INK);
        for (x = 0; x < bw - 8; x++) {
            float f = (float)x / (float)(bw - 8), d = (f - fc) * 6.0f, m, peak = pl_clampf(q / 6.0f, 0.0f, 1.0f);
            if (ft == 0) m = d < 0.0f ? 1.0f : 1.0f / (1.0f + d * d * 2.0f);
            else if (ft == 2) m = d > 0.0f ? 1.0f : 1.0f / (1.0f + d * d * 2.0f);
            else m = 1.0f / (1.0f + d * d * 3.0f);
            m += peak * 0.6f / (1.0f + d * d * 40.0f);
            {
                int y = by + bh - 12 - (int)(pl_clampf(m, 0.0f, 1.4f) * (float)(bh - 20));
                if (x) g_line(bx + 4 + lastx, lasty, bx + 4 + x, y, C_INK);
                lastx = x; lasty = y;
            }
        }
        g_caps(FN[pl_clampi(ft, 0, 2)], bx + 4, by + bh - 9, 1, C_INK);
    }
}

static void draw_mix_page(void)
{
    static const char *const L[4] = {"VOLUME", "COMP", "DRIVE", "REVERB"};
    static const char *const I[4] = {"Master level", "Glue and punch", "Warm saturation", "Stereo room"};
    const uint8_t v[4] = {S.mix.vol, S.mix.comp, S.mix.drive, S.mix.verb};
    int r;
    for (r = 0; r < 4; r++) {
        int x = 2, y = CY0 + 2 + r * 31, w = 236, h = 29, fw;
        char b[8];
        /* name and what it does on the left, the value on the right, the setting as a bar along the bottom
         * and the live meter as a thin line above it: nothing is drawn over the words */
        g_rect(x, y, w, h, C_INK);
        g_notch(x, y, w, 7, C_INK);
        g_caps(L[r], x + 6, y + 4, 2, C_INK);
        g_text(I[r], x + 76, y + 2, C_INK);
        if (r && v[r] == 0) pl_strncpy(b, "OFF", sizeof b); else g_itoa(v[r], b);
        g_caps_r(b, x + w - 8, y + 4, 2, C_INK);
        fw = (int)((w - 6) * v[r] / 100.0f + 0.5f);
        g_fill(x + 3, y + h - 6, w - 6, 1, C_INK);
        if (fw > 0) g_fill(x + 3, y + h - 8, fw, 4, C_INK);
        {   /* the live meter */
            int mw = (int)(pl_clampf(U.meter_disp[r], 0, 1) * (w - 6) + 0.5f);
            int pk = (int)(pl_clampf(U.meter_pk[r], 0, 1) * (w - 6) + 0.5f);
            if (mw > 0) g_fill(x + 3, y + h - 12, mw, 2, C_INK);
            if (pk > 2) g_fill(x + 3 + pk - 2, y + h - 13, 2, 3, C_INK);
        }
    }
}

static void draw_setup_page(void)
{
    int y = CY0 + 4;
    g_caps("PLAYLOOP FM", 4, y, 3, C_INK);
    y += 20;
    g_text("PlayLoop by Perplex On", 4, y, C_INK); y += 12;
    g_text("On the Felucca base (Hugelton)", 4, y, C_INK); y += 12;
    g_text("Font: Roobert by Panic, CC BY 4.0", 4, y, C_INK); y += 12;
    g_text("All sounds are synthesized live", 4, y, C_INK); y += 15;
    g_hazard(4, y, 232, 5); y += 9;
    g_text("OCT- + OCT+: help", 4, y, C_INK); y += 12;
    g_text("Hold both 5 s: update mode", 4, y, C_INK); y += 12;
    g_text(SET.screen_safe ? "Screen SAFE. C at power-on: FAST" : "Screen FAST. C at power-on: SAFE", 4, y, C_INK);
}

/* ------------------------------------------------------------ overlays */

static void card(int x, int y, int w, int h)
{
    g_fill(x - 3, y - 3, w + 6, h + 6, C_PAPER);
    g_fill(x, y, w, h, C_INK);
    g_notch(x, y, w, 10, -1);
    g_hazard(x, y + h + 3, w, 4);
}

static int toast_y = CY1, zone_on;      /* (the focus zones move the toast; their header shows tempo & co) */

static void draw_overlay(void)
{
    char b[40];
    if (zone_on && hdr_kind()) {
        /* tempo, morph, sound: in the header */
    } else if (U.overlay == OV_TEMPO) {
        int x = 30, y = 36;
        card(x, y, 180, 96);
        g_caps("TEMPO", x + 10, y + 8, 2, C_PAPER);
        g_caps_r("BPM", x + 170, y + 8, 2, C_PAPER);
        g_itoa(S.bpm, b);
        g_caps_c(b, x + 90, y + 26, 8, C_PAPER);
        g_fill(x + 10, y + 70, 160, 1, C_PAPER);
        if (S.swing <= 50) pl_strncpy(b, "Swing off", sizeof b); else g_fmt(b, sizeof b, "Swing %d%%", S.swing);
        g_text(b, x + 10, y + 76, C_PAPER);
        {   /* the beat: a dot that pulses */
            uint32_t now = eng_now(), sp = pl_f2u(seq_step_samples() * 4.0f);
            int on = Q.playing && now - Q.beat_at < sp / 4u;
            g_disc(x + 162, y + 83, on ? 6 : 3, C_PAPER);
        }
    } else if (U.overlay == OV_MORPH) {
        /* title, the amount big, what it does, the amount as a bar: four rows, none on another */
        int x = 24, y = 34, w = 192, pct = (int)(S.morph * 100.0f + 0.5f);
        card(x, y, w, 100);
        g_caps("MORPH", x + 10, y + 8, 2, C_PAPER);
        g_fmt(b, sizeof b, "%d%%", pct);
        g_caps(b, x + 10, y + 24, 5, C_PAPER);
        g_text("Every sound blends", x + 10, y + 54, C_PAPER);
        g_text("towards its target", x + 10, y + 67, C_PAPER);
        g_rect(x + 10, y + 84, w - 20, 9, C_PAPER);
        g_fill(x + 12, y + 86, (int)((w - 24) * S.morph + 0.5f), 5, C_PAPER);
    } else if (U.overlay == OV_PRESET) {
        int x = 14, y = 44, w = 212, snd = CH[Q.cur].last.snd & 3;
        card(x, y, w, 64);
        g_fmt(b, sizeof b, "SOUND %c%d", TRK[Q.cur], snd + 1);
        g_caps(b, x + 10, y + 8, 2, C_PAPER);
        lab_browse_name(Q.cur, snd, b, sizeof b);
        upcase(b);
        g_caps(b, x + 10, y + 28, g_caps_w(b, 3) <= w - 20 ? 3 : 2, C_PAPER);
    } else if (U.overlay == OV_ASK) {
        int x = 14, y = 40, w = 212;
        card(x, y, w, 84);
        g_caps(U.ask_title, x + 10, y + 10, 3, C_PAPER);
        g_text(U.ask_a, x + 10, y + 40, C_PAPER);
        g_fill(x + 10, y + 56, w - 20, 1, C_PAPER);
        g_text(U.ask_b, x + 10, y + 61, C_PAPER);
    }
    if (U.hold_kind == 1) {                            /* CLEAR held: a bar fills, then it clears */
        int w = (int)(200 * pl_clampf(U.hold_frac, 0, 1));
        card(20, 96, 200, 34);
        g_caps("HOLD TO CLEAR", 30, 104, 2, C_PAPER);
        g_fill(20, 122, w, 5, C_PAPER);
    }
    if (U.toast_on) {                                  /* black label, no slide */
        char t[44];
        int w;
        pl_strncpy(t, U.toast, sizeof t);
        first_up(t);
        w = g_text_w(t) + 26;
        if (w > GW) w = GW;
        g_fill(0, toast_y - 18, w, 18, C_INK);
        g_caps(">>", 4, toast_y - 12, 1, C_PAPER);
        g_text(t, 14, toast_y - 16, C_PAPER);
    }
    if (U.uboot_left) {
        g_fill(0, 0, GW, GH, C_INK);
        g_caps("UPDATE MODE IN", 20, 80, 2, C_PAPER);
        g_itoa(U.uboot_left, b);
        g_caps_c(b, 120, 104, 8, C_PAPER);
        g_text_c("Let go to cancel", 120, 160, C_PAPER);
    }
}

/* ------------------------------------------------------------ help */

static void draw_help(void)
{
    static const char *const T[4] = {"KEYS", "KNOBS", "BUTTONS", "PERFORM"};
    static const char *const L[4][8] = {
        {"White keys: the 16 steps", "Tap: note on or off", "Hold a step + knob: edit it", "K S H P: track, listen",
         "1 2 3 4: sound of the track", "M: mute, solo, play again", "M + K S H P: mute that track", "C held: clear   U: undo"},
        {"KNOB 1-4: values of the page", "SELECT: tempo", "ALGORITHM: morph all sounds", "PRESETS: browse the sound",
         "MASTER: volume", "Step: level, ratchet, chance", "OCT- / OCT+: page back, on", "OCT- + OCT+: this help"},
        {"HOME step   SCL pitch", "LFO groove, again: track", "ENV sound, again: dice", "EDIT synth   ARP random",
         "FX punch-in   GLO mix, setup", "SEQ patterns, again: song", "SAVE library", "PLAY start   REC record"},
        {"FX held + white keys: effects", "REC + FX: record the fx lane", "REC + C held: erase the lane",
         "REC + K S H P: drum it in", "Patterns: hold one, tap another", "Song: KNOB 2 sets the repeats",
         "Library: hold a key to load", "SAVE twice: save the song"},
    };
    int i, p = U.help - 1;
    char b[8];
    g_clear(C_PAPER);
    g_fill(0, 0, GW, 24, C_INK);
    g_caps("HELP", 6, 5, 3, C_PAPER);
    g_caps(T[p], 62, 8, 2, C_PAPER);
    g_fmt(b, sizeof b, "%d/4", U.help);
    g_caps_r(b, GW - 6, 8, 2, C_PAPER);
    for (i = 0; i < 8; i++) {
        if (!L[p][i][0]) continue;
        g_text(L[p][i], 6, 30 + i * 22, C_INK);
        g_fill(6, 30 + i * 22 + 16, 228, 1, C_INK);
    }
    g_text("OCT- / OCT+: page", 6, 210, C_INK);
    g_text_r("any key: close", GW - 6, 210, C_INK);
    g_hazard(0, 234, GW, 6);
}

/* ------------------------------------------------------------ the page slide */
/* The shown frame is kept when the page changes; for 220 ms it moves out to one side while the new page
 * (drawn live) comes in from the other, eased out (fast start, soft landing), header and all. A
 * thin line marks the seam. 1-bit rows, shifted bit by bit: well under a millisecond a frame. */
#define SLIDE_MS 220u
static uint8_t slide_old[GH * GSTRIDE] PL_POOL;      /* (the pool: RAM is tight) */

void draw_slide_begin(void) { pl_memcpy(slide_old, g_fb, sizeof slide_old); }

static void row_put(uint8_t *dst, int dx, const uint8_t *src, int sx, int n)   /* n pixels, src sx -> dst dx */
{
    int i;
    for (i = 0; i < n; i++) {
        int s = sx + i, d = dx + i;
        if (src[s >> 3] & (0x80u >> (s & 7))) dst[d >> 3] |= (uint8_t)(0x80u >> (d & 7));
        else dst[d >> 3] &= (uint8_t)~(0x80u >> (d & 7));
    }
}

static void draw_slide(void)
{
    float t = pl_u2f(now_ms - U.slide_t0) / (float)SLIDE_MS, e;
    int off, y;
    uint8_t nw[GSTRIDE];
    if (t >= 1.0f) { U.page_slide = 0; return; }
    e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    off = (int)(e * GW + 0.5f);
    if (off <= 0) off = 1;
    if (off >= GW) { U.page_slide = 0; return; }
    for (y = 0; y < GH; y++) {
        uint8_t *row = &g_fb[y * GSTRIDE];
        const uint8_t *old = &slide_old[y * GSTRIDE];
        pl_memcpy(nw, row, GSTRIDE);
        if (U.page_slide > 0) {          /* forward: the old page leaves left, the new one comes from the right */
            row_put(row, 0, old, off, GW - off);
            row_put(row, GW - off, nw, 0, off);
        } else {                         /* back: the old page leaves right, the new one comes from the left */
            row_put(row, off, old, 0, GW - off);
            row_put(row, 0, nw, GW - off, off);
        }
    }
    g_fill(U.page_slide > 0 ? GW - off : off - 1, 0, 1, GH, C_INK);
}

/* ------------------------------------------------------------ focus zones (the step pages) */
/* The steps own the screen. Header, knob bar and keyboard sit at a slim rest height with no words; the one
 * you touch grows on a spring (header: a new page or SELECT / ALGORITHM / PRESETS; knob bar: a knob or a
 * held step; keyboard: a held black key or FX) and pulls the lanes together, all four always in view.
 * 1.5 s after the last touch everything settles back. The full bars come up as drawers: their content
 * is anchored at the far edge and clipped to the zone, so it slides in rather than popping. */
#define Z_HOLD_MS 1500u
#define HDR_REST 14
#define KB_REST 8
#define KS_REST 10
#define KS_FULL 33

static void draw_zones(void)
{
    static const float REST[3] = {HDR_REST, KB_REST, KS_REST}, FULL[3] = {HDR_BIG, KB_H, KS_FULL};
    uint32_t at[3];
    int i, hh, kh, sh, kb_top, ks_top, y0, avail, tall, small, gap = 4;
    at[0] = U.hdr_focus_t; at[1] = U.kb_focus_t; at[2] = U.ks_focus_t;
    for (i = 0; i < 3; i++) {
        int on = (at[i] && now_ms - at[i] < Z_HOLD_MS) || (i == 0 && hdr_kind());
        float tgt = on ? FULL[i] : REST[i];
        if (U.zh[i] < REST[i]) { U.zh[i] = REST[i]; U.zv[i] = 0; }
        ui_spring(&U.zh[i], &U.zv[i], tgt, 26.0f, U.dt);
        if (U.zh[i] < REST[i]) U.zh[i] = REST[i];
    }
    hh = (int)(U.zh[0] + 0.5f); kh = (int)(U.zh[1] + 0.5f); sh = (int)(U.zh[2] + 0.5f);
    ks_top = GH - sh;
    kb_top = ks_top - kh;
    zone_on = 1;
    toast_y = kb_top - 1;

    /* the lanes in what is left: the current one tall, the others a third of it each */
    y0 = hh + 2;
    avail = kb_top - 2 - (y0 + 7);
    tall = (int)(avail * 0.4f);
    small = (avail - tall - 3 * gap) / 3;
    draw_ruler(y0);
    draw_lanes(y0 + 7, tall, small, gap, 0);

    /* the header */
    if (hh <= HDR_REST + 1) draw_header_h(HDR_REST);
    else { g_clip(0, 0, GW, hh); draw_header_big(hh - HDR_BIG); g_noclip(); }
    /* the knob bar */
    g_fill(0, kb_top, GW, kh, C_PAPER);
    if (kh <= KB_REST + 1) draw_knob_bar_at(kb_top, 1);
    else {
        g_clip(0, kb_top, GW, kh);
        draw_knob_bar_at(kb_top + kh - KB_H, 0);
        g_noclip();
        g_fill(0, kb_top, GW, 1, C_INK);
    }
    /* the keyboard */
    g_fill(0, ks_top, GW, sh, C_PAPER);
    if (sh <= KS_REST + 1) draw_keystrip_at(ks_top + 1, 1);
    else {
        g_clip(0, ks_top, GW, sh);
        draw_keystrip_at(GH - KS_FULL + 1, 0);
        g_noclip();
        g_fill(0, ks_top, GW, 1, C_INK);
    }
}

/* ------------------------------------------------------------ the frame */

void ui_draw(void)
{
    g_noclip();
    if (U.help) { draw_help(); return; }
    g_clear(C_PAPER);
    zone_on = 0;
    toast_y = CY1;
    switch (U.page) {
    case PG_SOUND: case PG_SYNTH: case PG_FX: case PG_MIX: case PG_SETUP: case PG_PATTERN: case PG_SONG: case PG_LIB:
        break;
    default:
        draw_zones();
        if (U.page_slide) draw_slide();
        draw_overlay();
        return;
    }
    draw_header();
    switch (U.page) {
    case PG_SOUND: draw_sound_page(); break;
    case PG_SYNTH: draw_synth_page(); break;
    case PG_FX: draw_fx_page(); break;
    case PG_MIX: draw_mix_page(); break;
    case PG_SETUP: draw_setup_page(); break;
    case PG_PATTERN: case PG_SONG: case PG_LIB: draw_numbers_page(); break;
    default:
        draw_ruler(CY0 + 1);
        draw_lanes(CY0 + 8, 48, 16, 5, 0);
    }
    draw_knob_bar_at(KB_Y, 0);
    draw_keystrip_at(KS_Y, 0);
    if (U.page_slide) draw_slide();
    draw_overlay();
}
