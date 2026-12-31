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

/* the tempo shown: the outside clock's while one is followed */
static int shown_bpm(void) { float b = seq_ext_bpm(); return b > 0.0f ? (int)(b + 0.5f) : S.bpm; }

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
static const char *const PALETTE_SHORT[PL_NPAL] = {"NIGHT", "AMBER", "TEAL", "BLUE", "LILAC", "FLAME", "BONE"};
uint8_t pl_wheel;                                /* (pl_color.h) */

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


/* evolve on: a die in the header, a new face with every variation (3x3 pips, bit 8 top left) */
static void draw_die(int dx, int dy)
{
    static const uint16_t FACE[7] = {0, 0x010, 0x101, 0x111, 0x145, 0x155, 0x16D};
    int r, c, f = FACE[Q.ev_face < 1 || Q.ev_face > 6 ? 1 : Q.ev_face];
    g_fill(dx, dy, 12, 12, C_PAPER);
    g_fill(dx, dy, 1, 1, C_INK); g_fill(dx + 11, dy, 1, 1, C_INK);
    g_fill(dx, dy + 11, 1, 1, C_INK); g_fill(dx + 11, dy + 11, 1, 1, C_INK);
    for (r = 0; r < 3; r++) for (c = 0; c < 3; c++)
        if ((f >> (8 - (r * 3 + c))) & 1) g_fill(dx + 2 + c * 3, dy + 2 + r * 3, 2, 2, C_INK);
}

static void draw_header_h(int hh)
{
    char b[16];
    int x, ty = (hh - 10) / 2;
    static const char *const *const ICONS[NPAGES] = {IC_VOL, IC_CHN, IC_PIT, IC_PAN, IC_SND, IC_SYN, IC_RND, IC_FX, IC_MIX,
                                                     IC_PAT, IC_SNG, IC_LIB, IC_CHN, IC_LFO, IC_MID, IC_COL, IC_VRB};
    g_fill(0, 0, GW, hh, C_INK);
    g_icon(ICONS[U.page], 12, 3, ty - 1, 1, C_PAPER);
    if (U.page == PG_SYNTH) g_fmt(b, sizeof b, "SYNTH %s", lab_colname(Q.cur, CH[Q.cur].last.snd & 3, U.sub));
    else pl_strncpy(b, page_name(U.page), sizeof b);
    g_caps(b, 19, ty, 2, C_PAPER);
    /* right: transport, pattern, tempo */
    x = GW - 4;
    if (Q.playing) g_tri(x - 8, ty, x - 8, ty + 9, x, ty + 4, C_PAPER);
    else g_fill(x - 8, ty + 1, 8, 8, C_PAPER);
    if (ui_rec_armed() && (frame / 12) % 2 == 0) g_disc(x - 15, ty + 4, 3, C_PAPER);
    else if (ui_rec_armed()) g_circle(x - 15, ty + 4, 3, C_PAPER);
    x -= 24;
    g_itoa(shown_bpm(), b);
    g_caps_r(b, x, ty, 2, C_PAPER);
    x -= g_caps_w(b, 2) + 8;
    g_fmt(b, sizeof b, "%c%02d", S.song_on ? 'S' : 'P', Q.cur_slot + 1);
    g_caps_r(b, x, ty, 2, C_PAPER);
    if (Q.ev_amt) draw_die(x - g_caps_w(b, 2) - 8 - 12, ty - 1);
    if (S.morph > 0.0f) {                              /* morph: a hairline along the bottom, as on the Playdate */
        int mw = (int)(S.morph * GW + 0.5f);
        g_fill(0, hh - 2, mw, 2, C_XOR);
    }
}

static void draw_header(void) { draw_header_h(HDR_H); }

/* what the top encoders change (tempo, morph, sound): the grid shows it in its band, not as a card */
static int hdr_kind(void)
{
    if (U.overlay == OV_TEMPO) return 1;
    if (U.overlay == OV_MORPH) return 2;
    if (U.overlay == OV_PRESET) return 3;
    if (U.overlay == OV_PICK) return 4;
    return 0;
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

static const char *const FXNAME[NFXK] = {"REPEAT", "ROLL", "HALF", "SKIP", "REVERSE", "TAPE", "ECHO", "SPEW",
                                       "FILTER", "SWEEP", "CRUSH", "FUZZ", "RING", "FM", "PITCH", "MORPH", "MUTE", "GATE", "CLIMB"};
/* the LFOs (1.5) */
static const char *const LSHAPE[NLSHAPE] = {"SINE", "TRI", "RAMP", "SQUARE", "S+H", "DRIFT", "PER HIT"};
static const char *const LSHAPE_T[NLSHAPE] = {"Sine", "Triangle", "Ramp", "Square", "S+H", "Drift", "Per hit"};
static const char *const LRATE[NLRATE] = {"1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS", "4 BARS", "8 BARS"};
static const char *const LRATE_T[NLRATE] = {"1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars", "8 bars"};
static const char *const LTGT[LT_FX] = {"OFF", "LEVEL", "PITCH", "PAN", "DELAY", "DECAY", "TONE", "CHANCE"};
static const char *const SYNAME[NSYT] = {"MACHINE", "COLOR", "SUB", "NOISE", "GLIDE", "RESO", "F.ENV", "DRIVE"};
static const char *lfo_tgt_name(int t) { return t < LT_FX ? LTGT[t] : t < LT_SYN ? FXNAME[fx_of(t - LT_FX)] : SYNAME[(t - LT_SYN) % NSYT]; }
static const char *const *lfo_tgt_icon(int t) { return t < LT_FX ? TGIC[t] : t < LT_SYN ? FXIC[fx_of(t - LT_FX)] : SYIC[(t - LT_SYN) % NSYT]; }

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
            k[1].frac = pl_clampf((float)o / 2.0f, -1.0f, 1.0f); k[1].bi = 1;
        }
        if (ui_keys()) {                             /* the keyboard (2.2): KNOB 1 the track, KNOB 2 the octave */
            int o = ui_keys_oct(), kl = ui_keys_last();
            slot_label(&k[0], "Track"); g_fmt(k[0].value, 20, "%c", TRK[Q.cur]); k[0].frac = Q.cur / 3.0f;
            slot_label(&k[1], "Octave"); g_fmt(k[1].value, 20, o ? "%+d" : "%d", o); k[1].frac = o / 3.0f; k[1].bi = 1;
            if (kl >= 0) {
                int pt = pl_clampi(kl - 7 + o * 12, -KEYS_RANGE, KEYS_RANGE);
                g_fmt(cap, capn, "Keys on %c: %s%+d", TRK[Q.cur], NOTE_NAMES[((pt % 12) + 12) % 12], pt >= 0 ? pt / 12 : -((-pt + 11) / 12));
            } else g_fmt(cap, capn, "Keys on %c", TRK[Q.cur]);
        }
        {   /* on a synth voice (2.2) the bend and rate move its filter envelope: amount and length */
            int syn = lab_synth(KIT(Q.cur, t->snd & 3).p);
            slot_label(&k[2], syn ? "Filter" : "Bend"); g_fmt(k[2].value, 20, t->bnd ? "%+d" : "%d", t->bnd); k[2].frac = t->bnd / 8.0f; k[2].bi = 1;
            slot_label(&k[3], syn ? "F.Decay" : "Rate"); g_itoa(t->bln, k[3].value); k[3].frac = (t->bln - 1) / 11.0f;
        }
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
        slot_label(&k[1], "Speed"); g_fmt(k[1].value, 20, "1/%d", trk_note(tr));
        k[1].frac = tr->div == DIV_32 ? 0.0f : tr->div == 4 ? 1.0f : tr->div == 2 ? 0.67f : 0.33f;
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
        if (t->fill) pl_strncpy(k[3].value, t->fill == 1 ? "FILL" : "NO FILL", 20);   /* (2.9: to the left) */
        else if (t->met <= 1) pl_strncpy(k[3].value, "ALL", 20);
        else g_fmt(k[3].value, 20, "%d/%d", t->mph + 1, t->met);
        k[3].frac = t->fill ? when_get(t) / 2.0f : cond_index(t) / 6.0f; k[3].bi = 1;
    }
    }
}

/* a track's clock against the sixteenths: x2 (1/32), x1 (1/16), /2 (1/8), /4 (1/4) */
static const char *clk_tag(const track_t *t) { return t->div == DIV_32 ? "x2" : t->div == 2 ? "/2" : t->div == 4 ? "/4" : "x1"; }

static void knob_slots(kslot_t *k, char *cap, int capn, const char **hint)
{
    int i, snd = CH[Q.cur].last.snd & 3;
    for (i = 0; i < 4; i++) { k[i].label[0] = 0; k[i].value[0] = 0; k[i].frac = 0; k[i].bi = 0; k[i].empty = 0; }
    cap[0] = 0;
    *hint = "";
    switch (U.page) {
    case PG_STEP: case PG_PITCH: case PG_GROOVE:
        fill_step_slots(k, cap, capn);
        *hint = ui_keys() ? "play the keys" : U.held_steps ? "" : "hold a step, turn";
        if (ui_stepin()) {                             /* step input: where the next note goes */
            const track_t *tr = &S.pat[Q.cur_slot].t[Q.cur];
            g_fmt(cap, capn, "Step in: %d of %d on %c", ui_stepin_pos() + 1, tr->len ? tr->len : STEPS, TRK[Q.cur]);
            if (ui_keys()) { slot_label(&k[1], "Step"); g_fmt(k[1].value, 20, "%d", ui_stepin_pos() + 1); k[1].frac = ui_stepin_pos() / 15.0f; k[1].bi = 0; }
            *hint = ui_keys() ? "keys write, KNOB 2 moves" : "1-4 write, C rest, U back";
        }
        break;
    case PG_LFO: {
        const lfo_t *l = &S.lfo[ui_lfo_sel()];
        slot_label(&k[1], "Shape"); pl_strncpy(k[1].value, LSHAPE[l->shape % NLSHAPE], 20); k[1].frac = l->shape / (float)(NLSHAPE - 1);
        slot_label(&k[2], "Rate");
        if (l->shape == LS_HIT) {                        /* each hit, or every 2nd, 3rd, 4th */
            static const char *const EV[4] = {"EVERY HIT", "EVERY 2ND", "EVERY 3RD", "EVERY 4TH"};
            pl_strncpy(k[2].value, EV[(lfo_hit_every(l) - 1) & 3], 20);
            k[2].frac = (lfo_hit_every(l) - 1) / 3.0f;
        } else {
            pl_strncpy(k[2].value, LRATE[l->rate % NLRATE], 20);
            k[2].frac = l->rate / (float)(NLRATE - 1);
        }
        slot_label(&k[0], "Target"); pl_strncpy(k[0].value, lfo_tgt_name(l->tgt), 20); k[0].frac = l->tgt / (float)(NLTGT - 1);
        slot_label(&k[3], "Depth"); g_fmt(k[3].value, 20, "%+d", l->dep); k[3].frac = l->dep / 100.0f; k[3].bi = 1;
        if (ui_lfo_grp()) g_fmt(cap, capn, "LFO %d of %c", ui_lfo_row() + 1, TRK[ui_lfo_grp() - 1]);
        else g_fmt(cap, capn, "LFO %d of all tracks", ui_lfo_row() + 1);
        break;
    }
    case PG_TRACK: {                                  /* TRACKS: a knob per track, its length; a pad held: its speed */
        static const char NM[4] = {'K', 'S', 'H', 'P'};
        int held = tracks_held();
        for (i = 0; i < 4; i++) {
            const track_t *t = &S.pat[Q.cur_slot].t[i];
            k[i].label[0] = NM[i]; k[i].label[1] = 0;
            if (held == i) {
                g_fmt(k[i].label, 20, "%c clock", NM[i]);
                g_fmt(k[i].value, 20, "%s 1/%d", clk_tag(t), trk_note(t));
                k[i].frac = t->div == DIV_32 ? 0.0f : t->div == 4 ? 1.0f : t->div == 2 ? 0.67f : 0.33f;
            } else {
                g_itoa(t->len, k[i].value);
                k[i].frac = (t->len - 1) / 15.0f;
            }
        }
        *hint = held >= 0 ? "turn: clock" : "hold K S H P: clock";
        break;
    }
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
            int p = lab_col(Q.cur, snd, U.sub, i);
            if (p == 255) { k[i].empty = 1; continue; }
            slot_label(&k[i], lab_rowname(Q.cur, snd, p));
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
        slot_label(&k[2], "Evolve");
        if (Q.ev_amt) g_fmt(k[2].value, 20, "%d%%", Q.ev_amt); else pl_strncpy(k[2].value, "OFF", 20);
        k[2].frac = Q.ev_amt / 100.0f;
        slot_label(&k[3], "Every");
        g_fmt(k[3].value, 20, "%d BAR%s", 1 << Q.ev_every, Q.ev_every ? "S" : "");
        k[3].frac = Q.ev_every / 3.0f;
        g_fmt(cap, capn, "ARP: roll %c", TRK[Q.cur]);
        *hint = "hold ARP: all, SAVE: new";
        break;
    case PG_FX: {
        int fx = Q.focus_fx < 0 ? 0 : Q.focus_fx;
        slot_label(&k[0], "Effect");
        pl_strncpy(k[0].value, FXDEF[fx_of(fx)].name, 20);
        k[0].frac = fx / 15.0f;
        {   /* the recorded lane: length and clock, the bars it spans in the caption below */
            const pattern_t *pt = &S.pat[Q.cur_slot];
            static const char *const LD[4] = {"1/16", "1/8", "1/4", "1/2"};
            int ll = pt->fx_len ? pt->fx_len : STEPS;
            slot_label(&k[1], "Lane"); g_fmt(k[1].value, 20, "%d STEPS", ll); k[1].frac = (ll - 1) / 15.0f;
            slot_label(&k[2], "Lane clock"); pl_strncpy(k[2].value, LD[pt->fx_div & 3], 20); k[2].frac = (pt->fx_div & 3) / 3.0f;
        }
        slot_label(&k[3], FXDEF[fx_of(fx)].label);
        fx_text(fx, k[3].value, 20);
        upcase(k[3].value);
        k[3].frac = S.fxamt[fx];
        pl_strncpy(cap, ui_rec_armed() ? (Q.erasing ? "Erasing the lane" : "REC: hold effects") : "Hold keys for effects",
                   (size_t)capn);
        *hint = "C: clear lane";
        break;
    }
    case PG_MIX: {
        static const char *const L[4] = {"Level", "Comp", "Drive", "Reverb"};
        const uint8_t v[3] = {S.mix.vol, S.mix.comp, S.mix.drive};
        int h = tracks_held();
        if (h >= 0) {                                 /* a track key held: that track's place in the mix */
            const tmix_t *t = &S.tmix[h];
            g_fmt(k[0].label, 20, "%c level", TRK[h]); g_itoa(t->lev, k[0].value); k[0].frac = t->lev / 100.0f;
            slot_label(&k[1], "Pan");
            if (!t->pan) pl_strncpy(k[1].value, "C", 20);
            else g_fmt(k[1].value, 20, "%c%d", t->pan < 0 ? 'L' : 'R', t->pan < 0 ? -t->pan : t->pan);
            k[1].frac = t->pan / 8.0f; k[1].bi = 1;
            slot_label(&k[2], "Drive");
            if (t->drive) g_fmt(k[2].value, 20, "%d%%", t->drive); else pl_strncpy(k[2].value, "OFF", 20);
            k[2].frac = t->drive / 100.0f;
            slot_label(&k[3], "Reverb");
            if (t->verb) g_fmt(k[3].value, 20, "%d%%", t->verb); else pl_strncpy(k[3].value, "OFF", 20);
            k[3].frac = t->verb / 100.0f;
            g_fmt(cap, capn, "Track %c", TRK[h]);
            *hint = "turn: this track";
            break;
        }
        for (i = 0; i < 3; i++) {
            slot_label(&k[i], L[i]);
            if (i && v[i] == 0) pl_strncpy(k[i].value, "OFF", 20);
            else if (i) g_fmt(k[i].value, 20, "%d%%", v[i]);
            else g_itoa(v[i], k[i].value);
            k[i].frac = v[i] / 100.0f;
        }
        {   /* Reverb, both ways from the middle: ROOM to the right, SPACE to the left */
            int sv = mix_verb();
            slot_label(&k[3], sv < 0 ? "Space" : "Room");
            if (!sv) { pl_strncpy(k[3].value, "OFF", 20); slot_label(&k[3], "Reverb"); }
            else g_fmt(k[3].value, 20, "%d%%", sv < 0 ? -sv : sv);
            k[3].frac = (float)sv / 100.0f; k[3].bi = 1;
        }
        pl_strncpy(cap, U.load_txt, (size_t)capn);
        *hint = "GLO: setup";
        break;
    }
    case PG_VERB: {                                   /* the reverb's own page (2.7) */
        int sv = mix_verb();
        slot_label(&k[0], sv < 0 ? "Space" : sv ? "Room" : "Reverb");
        if (!sv) pl_strncpy(k[0].value, "OFF", 20); else g_fmt(k[0].value, 20, "%d%%", sv < 0 ? -sv : sv);
        k[0].frac = (float)sv / 100.0f; k[0].bi = 1;
        slot_label(&k[1], "Pre-delay"); g_fmt(k[1].value, 20, "%d MS", verb_pre_ms()); k[1].frac = S.mix.pre / 100.0f;
        slot_label(&k[2], "Low cut"); g_fmt(k[2].value, 20, "%d HZ", verb_cut_hz()); k[2].frac = S.mix.cut / 10.0f; k[2].bi = 1;
        slot_label(&k[3], "Tone");
        if (!S.mix.tone) pl_strncpy(k[3].value, "0", 20); else g_fmt(k[3].value, 20, "%+d", S.mix.tone);
        k[3].frac = S.mix.tone / 10.0f; k[3].bi = 1;
        pl_strncpy(cap, "Reverb", (size_t)capn);
        *hint = "FX: punch-in";
        break;
    }
    case PG_PATTERN:
        slot_label(&k[0], "Tempo"); g_itoa(S.bpm, k[0].value); k[0].frac = (S.bpm - 40) / 200.0f;
        slot_label(&k[1], "Switch"); pl_strncpy(k[1].value, SET.pat_now ? "AT ONCE" : "AT BAR", 20);
        k[1].frac = SET.pat_now ? 1.0f : 0.0f;
        slot_label(&k[2], "Auto fill");
        if (S.fill_every) g_fmt(k[2].value, 20, "%d BARS", S.fill_every); else pl_strncpy(k[2].value, "OFF", 20);
        k[2].frac = (S.fill_every == 2 ? 1 : S.fill_every == 4 ? 2 : S.fill_every == 8 ? 3 : S.fill_every ? 4 : 0) / 4.0f;
        k[3].empty = 1;
        g_fmt(cap, capn, "Pattern %d", Q.cur_slot + 1);
        *hint = ui_pattern_held() >= 0 ? "tap: copy, ENV: kit to all" : "hold one, tap: copy";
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
        { int n, any = 0; for (n = 0; n < SLOTS; n++) any |= S.song[n];
          *hint = !any ? "hold SEQ: fill song" : S.song_on ? "song is on" : "song is off"; }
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
        /* COLORS: the palettes, each plain then inverted (the screen shows which); USB: BOTH plays on the
         * device and over USB, ONLY silences the device while a computer records, STEMS gives the computer 6
         * channels (K S H P, the master L R; the FM-1 shows up anew) */
        slot_label(&k[0], "Colors"); pl_strncpy(k[0].value, SET.palette == PL_OWN ? "CUSTOM" : PALETTE_SHORT[SET.palette % PL_NPAL], 20);
        k[0].frac = (SET.palette * 2 + SET.invert) / (float)(PL_NPAL * 2);
        slot_label(&k[1], "USB out");
        pl_strncpy(k[1].value, SET.usb_only == 4 ? "DRUM" : SET.usb_only == 3 ? "GRID" : SET.usb_only == 2 ? "STEMS" : SET.usb_only ? "ONLY" : "BOTH", 20);
        k[1].frac = SET.usb_only / 4.0f;
        slot_label(&k[2], "LEDs"); pl_strncpy(k[2].value, SET.leds == 0 ? "OFF" : SET.leds == 1 ? "DIM" : "BRIGHT", 20);
        k[2].frac = SET.leds / 2.0f;
        {   /* Sync: the pulse (MIDI IN, OFF, PULSE), or an outside MIDI clock (Bluetooth: BT OUT, BT IN) */
#ifdef PL_LINK
            static const char *const SY[8] = {"OFF", "PULSE", "", "MIDI IN", "BT OUT", "BT IN", "LINK AP", "LINK WIFI"};
            int top = SYNC_TOP;
            float b = seq_ext_bpm();
            slot_label(&k[3], "Sync"); pl_strncpy(k[3].value, SY[SET.sync % 8], 20); k[3].frac = (float)sync_pos(SET.sync) / (float)top;
            if (SYNC_IS_LINK(SET.sync)) {
                plat_lk_caption(cap, capn);
            } else if (SET.sync >= 4) {
#else
            static const char *const SY[6] = {"OFF", "PULSE", "", "MIDI IN", "BT OUT", "BT IN"};
            int top = plat_bt_avail() ? 4 : 2;
            float b = seq_ext_bpm();
            slot_label(&k[3], "Sync"); pl_strncpy(k[3].value, SY[SET.sync % 6], 20); k[3].frac = (float)sync_pos(SET.sync) / (float)top;
            if (SET.sync >= 4) {
#endif
                static const char *const BS[6] = {"off", "starting", "looking", "connecting", "", "failed"};
                int bs = plat_bt_state();
                if (bs == 4 && SET.sync == 5 && b > 0.0f) g_fmt(cap, capn, "%s, %d bpm", plat_bt_peer(), (int)(b + 0.5f));
                else if (bs == 4) g_fmt(cap, capn, "Linked: %s", plat_bt_peer());
                else g_fmt(cap, capn, "Bluetooth %s", BS[bs % 6]);
            } else if (SET.sync == 3) {
                if (b > 0.0f) g_fmt(cap, capn, "MIDI clock, %d bpm", (int)(b + 0.5f));
                else pl_strncpy(cap, "No clock yet", (size_t)capn);
            } else {
                pl_strncpy(cap, plat_version(), (size_t)capn);
            }
        }
        break;
    case PG_MIDI: {                    /* notes in, notes out, the map; KNOB 4's row: the last note in and what it played */
        static const char *const NO[3] = {"OFF", "CH 1-4", "GM 10"};
        slot_label(&k[0], "Notes in");
        if (SET.notes_ch) g_fmt(k[0].value, 20, "CH %d", SET.notes_ch); else pl_strncpy(k[0].value, "OFF", 20);
        k[0].frac = SET.notes_ch / 16.0f;
        slot_label(&k[1], "Notes out"); pl_strncpy(k[1].value, NO[SET.notes_out % 3], 20); k[1].frac = SET.notes_out / 2.0f;
        slot_label(&k[2], "MIDI map");
        if (SET.map_ch) g_fmt(k[2].value, 20, "CH %d", SET.map_ch); else pl_strncpy(k[2].value, "OFF", 20);
        k[2].frac = SET.map_ch / 16.0f;
        slot_label(&k[3], "Last in"); k[3].empty = 1;
        if (notes_last[2]) {
            g_fmt(k[3].value, 20, "%c%d", TRK[(notes_last[2] - 1) / 4], (notes_last[2] - 1) % 4 + 1);
            g_fmt(cap, capn, "Note %d, velocity %d", notes_last[0], notes_last[1]);
        } else { pl_strncpy(k[3].value, "-", 20); pl_strncpy(cap, "No note yet", (size_t)capn); }
        break;
    }
    case PG_COLOR: {
        const uint8_t *o = SET.own[own_sel()];
        slot_label(&k[0], "Color"); pl_strncpy(k[0].value, own_sel() ? "BACK" : "TEXT", 20); k[0].frac = own_sel() ? 1.0f : 0.0f;
        slot_label(&k[1], "Hue"); g_itoa(o[0] * 5, k[1].value); k[1].frac = o[0] / 71.0f;
        slot_label(&k[2], "Strength"); g_fmt(k[2].value, 20, "%d%%", o[1] * 5); k[2].frac = o[1] / 20.0f;
        slot_label(&k[3], "Light"); g_fmt(k[3].value, 20, "%d%%", o[2] * 5); k[3].frac = o[2] / 20.0f;
        break;
    }
    }
    {   /* an effect held: KNOB 4 is its amount, on every page */
        int fx = Q.focus_fx, any = 0;
        for (i = 0; i < NFX; i++) any |= Q.fx_live[i];
        if (any && fx >= 0) {
            k[3].empty = 0; k[3].bi = 0;
            slot_label(&k[3], FXDEF[fx_of(fx)].label);
            fx_text(fx, k[3].value, 20);
            upcase(k[3].value);
            k[3].frac = S.fxamt[fx];
        }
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
            g_icon(FXIC[fx_of(w)], 8, x + 4, y + 20, 1, lv == LED_ON ? C_PAPER : C_INK);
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

/* the sound as a picture: the body's and the noise's envelopes over time (solid and dotted), the
 * pitch sweep as a line, the wave and the noise filter in two small boxes */
static float env_body(const float *p, float t)
{
    float a = p[2], d = p[3], g = 2.0f * (1.0f - p[13]);
    if (lab_synth(p)) g = 1.0f;                        /* a synth: the amp */
    if (g > 1.0f) g = 1.0f;
    if (t < a) return g * t / a;
    return g * pl_expf(-6.908f * (t - a) / (d > 0.003f ? d : 0.003f));
}
static float env_noise(const float *p, float t)
{
    float a = p[11], d = p[12], g = 2.0f * p[13], e;
    int shape = (int)(p[10] + 0.5f);
    if (lab_synth(p)) {                                /* a synth: its filter envelope, as deep as it goes */
        d = d < 0.003f ? 0.003f : d;
        return pl_clampf(pl_absf(p[10]) / 6.0f, 0.0f, 1.0f) * pl_expf(-6.908f * t / d);
    }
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

/* ------------------------------------------------------------ overlays */

static void card(int x, int y, int w, int h)
{
    g_fill(x - 3, y - 3, w + 6, h + 6, C_PAPER);
    g_fill(x, y, w, h, C_INK);
    g_notch(x, y, w, 10, -1);
    g_hazard(x, y + h + 3, w, 4);
}

static int toast_y = CY1, zone_on;      /* (the grid shows its messages in its band) */

/* tempo, morph, a sound: a layer over the whole screen, ink, the value as big as it goes. It slides up
 * when it comes; it goes when the encoder rests (1.4 s). */
static void scene_big(int fx, float b, int y0);
static float fx_clock[NFX + 1];

static void draw_layer(int kind)
{
    static int last;
    static uint32_t t0;
    char b[40];
    int off = 0;
    (void)last; (void)t0;                              /* (it just appears) */
    g_clip(0, off, GW, GH - off);
    g_fill(0, off, GW, GH, C_INK);
    if (kind == 1) {                                   /* tempo */
        uint32_t now = eng_now(), sp = pl_f2u(seq_step_samples() * 4.0f);
        int on = Q.playing && now - Q.beat_at < sp / 4u;
        g_caps("TEMPO", 12, off + 14, 3, C_PAPER);
        g_caps_r("BPM", GW - 12, off + 14, 3, C_PAPER);
        g_itoa(shown_bpm(), b);
        g_caps_c(b, GW / 2, off + 52, g_caps_w(b, 14) <= GW - 24 ? 14 : 11, C_PAPER);
        g_fill(12, off + 150, GW - 24, 1, C_PAPER);
        if (S.swing <= 50) pl_strncpy(b, "Swing off", sizeof b); else g_fmt(b, sizeof b, "Swing %d%%", S.swing);
        g_text(b, 12, off + 160, C_PAPER);
        g_disc(GW - 24, off + 167, on ? 9 : 4, C_PAPER);
        g_text("SELECT tempo, KNOB 4 swing", 12, off + 214, C_PAPER);
    } else if (kind == 4) {                            /* FX held, ALGORITHM turned: what the knob turns */
        int k = algo_key(), i, e = k < 0 ? FX_MORPH : fx_of(k);
        scene_big(e, fx_clock[k < 0 ? NFX : k], 33);
        g_caps("ALGORITHM", 8, 8, 2, C_PAPER);
        g_caps(FXNAME[e], 8, 22, 4, C_PAPER);
        for (i = 0; i < NFX; i++) {                    /* the 16, as the white keys: where it is */
            int cx = 8 + i * 14;
            if (i == (k < 0 ? 15 : k)) g_fill(cx, 204, 12, 10, C_PAPER); else g_rect(cx, 204, 12, 10, C_PAPER);
        }
        g_text("Let go of FX to keep it", 8, 220, C_PAPER);
    } else if (kind == 2 && algo_key() >= 0) {   /* ALGORITHM on an effect: 0 off, then on, deeper */
        int k = algo_key();
        char lab[20], val[24];
        scene_big(fx_of(k), fx_clock[k], 33);
        g_caps(FXNAME[fx_of(k)], 8, 8, 4, C_PAPER);
        pl_strncpy(lab, FXDEF[fx_of(k)].label, sizeof lab);
        upcase(lab);
        if (ui_algo_v() <= 0.0f) pl_strncpy(val, "OFF", sizeof val); else { fx_text(k, val, sizeof val); upcase(val); }
        g_caps(lab, 8, 209, 2, C_PAPER);
        g_caps_r(val, GW - 8, 206, 3, C_PAPER);
        g_rect(8, 225, GW - 16, 8, C_PAPER);
        g_fill(10, 227, (int)((GW - 20) * pl_clampf(ui_algo_v(), 0, 1) + 0.5f), 4, C_PAPER);
    } else if (kind == 2) {                            /* morph */
        scene_big(15, fx_clock[NFX], 33);              /* as the MORPH effect looks, held */
        g_caps("MORPH", 8, 8, 4, C_PAPER);
        g_caps("AMOUNT", 8, 209, 2, C_PAPER);
        g_fmt(b, sizeof b, "%d%%", (int)(S.morph * 100.0f + 0.5f));
        g_caps_r(b, GW - 8, 206, 3, C_PAPER);
        g_rect(8, 225, GW - 16, 8, C_PAPER);
        g_fill(10, 227, (int)((GW - 20) * S.morph + 0.5f), 4, C_PAPER);
    } else {                                           /* a sound browsed */
        int snd = CH[Q.cur].last.snd & 3;
        g_fmt(b, sizeof b, "SOUND %c%d", TRK[Q.cur], snd + 1);
        g_caps(b, 12, off + 14, 3, C_PAPER);
        /* its place in the list, then its name: one size for every name (the longest, 11 letters, fits at 5), so
         * turning only changes the letters, never the type (2.0.2) */
        if (!lab_browse_tag(Q.cur, snd, b, sizeof b)) pl_strncpy(b, "UNSAVED", sizeof b);
        g_caps(b, 12, off + 84, 3, C_PAPER);
        if (b[0] != 'U' && b[1] >= '0' && b[1] <= '9') {   /* its family's 12 sounds: where this one is */
            int at = (b[1] - '0') * 10 + (b[2] - '0') - 1, k;
            for (k = 0; k < 12; k++) {
                int cx = 12 + k * 18;
                if (k == at) g_fill(cx, off + 158, 16, 8, C_PAPER); else g_rect(cx, off + 158, 16, 8, C_PAPER);
            }
        }
        pl_strncpy(b, KIT(Q.cur, snd).name, sizeof b);
        upcase(b);
        if (g_caps_w(b, 5) <= GW - 24) g_caps(b, 12, off + 106, 5, C_PAPER);
        else fit_value(b, 12, off + 106, off + 112, GW - 24, 5, C_PAPER);
        g_text("Turn PRESETS to browse", 12, off + 214, C_PAPER);
    }
    g_noclip();
}

static void draw_overlay(void)
{
    char b[40];
    if (hdr_kind()) {
        draw_layer(hdr_kind());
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
    if (U.toast_on && !zone_on) {                      /* black label, no slide (the grid: in its band) */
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
    static const char *const T[5] = {"KEYS", "KNOBS", "BUTTONS", "PERFORM", "ABOUT"};
    static const char *const L[5][8] = {
        {"White keys: the 16 steps", "Tap: note on or off", "Hold a step + knob: edit it", "K S H P: track, listen",
         "1 2 3 4: sound of the track", "M: mute   hold M: solo", "M + K S H P: mute that track", "C held: clear   U: undo"},
        {"KNOB 1-4: values of the page", "SELECT: tempo (HOME held: page)", "ALGORITHM: morph all sounds", "PRESETS: browse the sound",
         "MASTER: volume", "Step: level, ratchet, chance", "OCT-/+: page   OCT+ held: fill", "OCT- + OCT+: this help"},
        {"HOME steps, again: tracks", "SEL pitch, held: keys", "ENV sound, again: dice", "EDIT synth   ARP random",
         "FX punch-in, reverb   GLO mix, setup, MIDI, colors", "SEQ patterns, again: song", "SAVE library", "PLAY start   REC record"},
        {"FX held + white keys: effects", "Effect held: KNOB 4 its amount", "REC: K S H P drum, C held erase", "Patterns: hold one, tap another", "MIX, K S H P held: track mix",
         "Library: hold a key to load", "SAVE twice: save the song", "K S H P held + ARP: humanize"},
        {"PlayLoop by Perplex On", "On the Felucca base (Hugelton)", "Font: Roobert by Panic, CC BY 4.0",
         "All sounds are synthesized live", "Two pips: press again for more", "Hold both OCT 5 s: update mode",
         "C held at power-on: screen", "FAST (60 MHz) or SAFE (12)"},
    };
    int i, p = U.help - 1;
    char b[8];
    g_clear(C_PAPER);
    g_fill(0, 0, GW, 24, C_INK);
    g_caps("HELP", 6, 5, 3, C_PAPER);
    g_caps(T[p], 62, 8, 2, C_PAPER);
    g_fmt(b, sizeof b, "%d/5", U.help);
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

/* ------------------------------------------------------------ one frame for every page */
/* Every page has the same five parts, as on the Playdate:
 *
 *    0 +------------------------------------+   the header: the page, its pips, pattern, tempo, transport
 *   19 +------+------+------+------+  +-----+
 *      | 44 x 42 cells, gaps 4     |  |  K  |   the grid (step pages: the steps; FX: the effects; patterns,
 *      |                           |  |  S  |   songs, library: the slots; MIX, SETUP: one row per knob;
 *      |                           |  |  H  |   SYNTH: the picture, then the four knobs)   the track rail
 *      |                           |  |  P  |
 *  203 +---------------------------+  +-----+
 *      | the band: one thing at a  |  | ico |   the band (the keyboard at rest)   the page's icon
 *      | time                      |  |     |
 *  237 +---------------------------+  +-----+
 */
#define HH 16
#define GX 3
#define GY 19
#define CW g_cw                              /* 44 beside the track rail, 55 without it */
#define CHT 42
#define GP 4
#define ROW_W (4 * CW + 3 * GP)
#define RAIL_X 195
#define RAIL_W 42
#define BAND_X 3
#define BAND_Y 203
#define BAND_H 34
#define BAND_W 188
#define BAND_MS 160u


static const char *const *const ICONS[NPAGES] = {IC_VOL, IC_CHN, IC_PIT, IC_PAN, IC_SND, IC_SYN, IC_RND, IC_FX, IC_MIX,
                                                 IC_PAT, IC_SNG, IC_LIB, IC_CHN, IC_LFO, IC_MID, IC_COL, IC_VRB};

static int g_cw = 44;

/* the track rail only where you program the sequencer; elsewhere the grid takes the whole width */
static int rail_page(void)
{
    switch (U.page) {
    case PG_STEP: case PG_PITCH: case PG_GROOVE: case PG_SOUND: case PG_RANDOM: case PG_MIX: return !U.nav;
    default: return 0;
    }
}

/* a finger on the mirrored screen (the viewer's touch): the key under it, as a bit of pl_input_t.keys. The grid's
 * cells are the white keys (a step, a punch-in, a pattern: what the key does on this page), the rail's tabs the
 * track pads; elsewhere nothing. Gaps count to the nearer cell. */
uint32_t ui_touch_keys(int x, int y)
{
    int cw = rail_page() ? 44 : 55, c, r;
    if (U.help) return 1u << WHITE_KEY[0];             /* help: any key closes it, so does a finger (2.5) */
    if (ui_keys() && !U.nav) {                          /* the keyboard (2.5): the key drawn under the finger */
        int x0 = 6, kw = 11, y0 = 46, kh = 92, bh = 56, i, b;
        if (y < y0 || y >= y0 + kh || x < x0 || x >= x0 + 16 * kw) return 0;
        if (y < y0 + bh)                                /* the black keys first: they lie on top */
            for (b = 0; b < NBK; b++)
                for (i = 0; i < 16; i++)
                    if (WHITE_KEY[i] == BLACK_KEY[b] - 1 && x >= x0 + (i + 1) * kw - 3 && x < x0 + (i + 1) * kw + 4)
                        return 1u << BLACK_KEY[b];
        return 1u << WHITE_KEY[(x - x0) / kw];
    }
    if (y < GY || y >= GY + 4 * CHT + 3 * GP) return 0;
    if (U.page == PG_TRACK && !U.nav) {                 /* TRACKS (2.5): a track's quarter picks it; on the one
                                                         * picked, its small steps set where it ends (as the keys) */
        int t = (x >= GX + 118 ? 1 : 0) + (y >= GY + 4 + 92 ? 2 : 0), qx = GX + (t % 2) * 118, qy = GY + 4 + (t / 2) * 92;
        int gx = qx + 32;
        if (t == Q.cur && x >= gx - 1 && x < gx + 80 && y >= qy - 1 && y < qy + 80) {
            c = (x - gx + 1) / 20; r = (y - qy + 1) / 20;
            return 1u << WHITE_KEY[(r > 3 ? 3 : r) * 4 + (c > 3 ? 3 : c)];
        }
        return 1u << BLACK_KEY[BK_K + t];
    }
    if (U.page == PG_MIX && !U.nav) {                   /* MIX (2.5): the rail's tabs, held: that track's mix */
        if (x < RAIL_X - GP / 2) return 0;
        r = (y - GY + GP / 2) / (CHT + GP); if (r > 3) r = 3;
        return 1u << BLACK_KEY[BK_K + r];
    }
    if (!U.nav && (U.page == PG_SETUP || U.page == PG_MIDI || U.page == PG_COLOR || U.page == PG_VERB || U.page == PG_SYNTH)) return 0;   /* (knobs only) */
    if (U.page == PG_LFO && !U.nav) {                  /* LFO (2.5): the rows are keys 1-4, the tabs K S H P */
        if (x >= RAIL_X - GP / 2) {                    /* (ALL: the tab shown tapped again, as on the device) */
            int t = (y - GY + 2) / (33 + 4);
            if (t > NTRK) t = NTRK;
            if (t == 0) return ui_lfo_pick() ? 1u << BLACK_KEY[BK_K + ui_lfo_pick() - 1] : 0;
            return 1u << BLACK_KEY[BK_K + t - 1];
        }
        r = (y - GY + 2) / (42 + 4); if (r > 3) r = 3;
        return x >= GX ? 1u << BLACK_KEY[BK_S1 + r] : 0;
    }
    r = (y - GY + GP / 2) / (CHT + GP); if (r > 3) r = 3;
    if (rail_page() && x >= RAIL_X - GP / 2 && x < RAIL_X + RAIL_W) return 1u << BLACK_KEY[BK_K + r];
    if (x < GX || x >= GX + 4 * cw + 3 * GP) return 0;
    c = (x - GX + GP / 2) / (cw + GP); if (c > 3) c = 3;
    return 1u << WHITE_KEY[r * 4 + c];
}

static void cell_xy(int s, int *x, int *y) { *x = GX + (s % 4) * (CW + GP); *y = GY + (s / 4) * (CHT + GP); }
static int row_y(int r) { return GY + r * (CHT + GP); }

/* pages that share a button: one pip each, the one you are on filled (LFO, SEQ: two; GLO: four; EDIT: the five
 * synth rows). They sit in the middle of the room between the title and the marks on the right (die, LFO,
 * pattern, tempo, transport), so the marks never run into them. The left edge of that room is the longest title
 * of the pages on this button: switching between them, the pips stay put. A mark coming or going: they glide
 * over. Little room (the synth's long names and both marks): smaller pips. */
static int pip_count(int p, int *at)
{
    switch (p) {
    case PG_STEP: case PG_PATTERN: case PG_GROOVE: *at = 0; return 2;
    case PG_MIX: *at = 0; return 4;
    case PG_SETUP: *at = 1; return 4;
    case PG_MIDI: *at = 2; return 4;
    case PG_COLOR: *at = 3; return 4;
    case PG_FX: *at = 0; return 2;
    case PG_VERB: *at = 1; return 2;
    case PG_TRACK: case PG_SONG: case PG_LFO: *at = 1; return 2;
    case PG_SYNTH: *at = U.sub; return 5;
    default: *at = 0; return 0;
    }
}

static int pip_left(void)                /* the room's left edge: after the longest title on this button */
{
    char b[24];
    int p, w = 0, tw, dummy;
    const char *btn = page_button(U.page, &tw);
    if (U.page == PG_SYNTH) {
        for (p = 0; p < 10; p++) {
            g_fmt(b, sizeof b, "SYNTH %s", p < 5 ? LAB_COLNAME[p] : LAB_COLNAME_S[p - 5]);
            w = g_caps_w(b, 2) > w ? g_caps_w(b, 2) : w;
        }
    } else for (p = 0; p < NPAGES; p++)
        if (pip_count(p, &dummy) && page_button(p, &tw) == btn) {
            int pw = g_caps_w(page_name(p), 2);
            if (pw > w) w = pw;
        }
    return 4 + w + 6;
}

static void pips(int xl, int xr, int y, int fg)
{
    int n, at, i, sz = 4, pitch = 7, w;
    static const char *last_btn;
    static float pos, vel, cx, cvel;
    int tw;
    const char *btn;
    n = pip_count(U.page, &at);
    if (!n) return;
    w = n * pitch - (pitch - sz);
    if (w > xr - xl - 8) { sz = 3; pitch = 4; w = n * pitch - (pitch - sz); y++; }   /* little room */
    btn = page_button(U.page, &tw);
    {
        float want = (float)(xl + xr) * 0.5f - (float)w * 0.5f;
        if (btn != last_btn) { last_btn = btn; pos = (float)at; vel = 0.0f; cx = want; cvel = 0.0f; }   /* new: at once */
        ui_spring(&pos, &vel, (float)at, 30.0f, U.dt);       /* the filled pip glides to its place */
        ui_spring(&cx, &cvel, want, 22.0f, U.dt);            /* the row glides when a mark comes or goes */
    }
    {
        int x = (int)(cx + 0.5f);
        for (i = 0; i < n; i++) g_rect(x + i * pitch, y, sz, sz, fg);
        g_fill(x + (int)(pos * (float)pitch + 0.5f), y, sz, sz, fg);
    }
}

/* the battery (2.8.1): on MIX beside the DSP's load, three bars or a flash (a USB host); on the other pages only when
 * it is nearly empty, blinking in the title bar where the pips are */
static void draw_batt(int x, int y, int lv)
{
    int i;
    g_rect(x, y, 24, 12, C_INK);
    g_fill(x + 24, y + 3, 2, 6, C_INK);
    if (lv < 4) for (i = 0; i < lv; i++) g_fill(x + 3 + i * 6, y + 3, 5, 6, C_INK);
    else { g_line(x + 13, y + 2, x + 9, y + 6, C_INK); g_line(x + 14, y + 2, x + 10, y + 6, C_INK); g_line(x + 9, y + 6, x + 15, y + 6, C_INK);
           g_line(x + 14, y + 6, x + 10, y + 10, C_INK); g_line(x + 15, y + 6, x + 11, y + 10, C_INK); }
}
static int batt_blink(void) { return U.batt == 0 && now_ms % 2400u >= 1600u; }   /* pips 1.6 s, the empty battery 0.8 s */
static void draw_batt_low(int xl, int xr)
{
    int x = (xl + xr) / 2 - 10;
    if (xr - xl < 24) return;
    g_rect(x, 3, 18, 9, C_PAPER);
    g_fill(x + 18, 5, 2, 5, C_PAPER);
}

static void draw_top(const char *title, int with_pips)
{
    char b[24];
    int x = GW - 4;
    g_fill(0, 0, GW, HH, C_INK);
    g_caps(title, 4, 3, 2, C_PAPER);
    if (Q.playing) g_tri(x - 8, 3, x - 8, 12, x, 7, C_PAPER);
    else g_fill(x - 8, 4, 8, 8, C_PAPER);
    if (ui_rec_armed() && (frame / 12) % 2 == 0) g_disc(x - 15, 7, 3, C_PAPER);
    else if (ui_rec_armed()) g_circle(x - 15, 7, 3, C_PAPER);
    x -= 24;
    g_itoa(shown_bpm(), b);
    g_caps_r(b, x, 3, 2, C_PAPER);
    x -= g_caps_w(b, 2) + 8;
    g_fmt(b, sizeof b, "%c%02d", S.song_on ? 'S' : 'P', Q.cur_slot + 1);
    g_caps_r(b, x, 3, 2, C_PAPER);
    x -= g_caps_w(b, 2);                           /* x: the left edge of what is drawn so far */
    if (Q.ev_amt) { x -= 7 + 12; draw_die(x, 2); }
    if (lfo_any()) { x -= (Q.ev_amt ? 3 : 7) + 12; g_icon(IC_LFO, 12, x, 2, 1, C_PAPER); }   /* an LFO is at work (1.5) */
    if (batt_blink()) { int at; draw_batt_low(with_pips && pip_count(U.page, &at) ? pip_left() : 8 + g_caps_w(title, 2), x); }
    else if (with_pips) pips(pip_left(), x, 6, C_PAPER);
    if (S.morph > 0.0f) g_fill(0, HH - 2, (int)(S.morph * GW + 0.5f), 2, C_XOR);   /* morph: a hairline */
}

static void page_title(char *b, int n)
{
    if (U.page == PG_SYNTH) g_fmt(b, n, "SYNTH %s", lab_colname(Q.cur, CH[Q.cur].last.snd & 3, U.sub));
    else if (ui_keys()) pl_strncpy(b, "KEYS", (size_t)n);
    else pl_strncpy(b, page_name(U.page), (size_t)n);
}

/* ---- motion: the steps move with the music. A step that plays punches out into its gaps for a moment
 * (harder the louder it is), its value square dips and springs back, the playhead's frame closes in.
 * The playhead on an empty step is a band of stripes running. Each track's tab in the rail pulses on
 * its own hits. All of it is an instant attack and a short decay: it follows the drums, it never
 * lingers. */
static uint32_t hit_t[STEPS], trk_hit[NTRK];
static float hit_lv[STEPS], trk_lv[NTRK];

static void watch_hits(void)
{
    static int last[NTRK] = {-1, -1, -1, -1};
    int t;
    for (t = 0; t < NTRK; t++) {
        int h = Q.playing ? CH[t].shown : -1;
        if (h != last[t] && h >= 0 && h < STEPS) {
            const step_t *st = &S.pat[Q.cur_slot].t[t].s[h];
            if (st->on && !step_asleep(st, Q.fill) && !CH[t].mute && !ch_silent(t)) {
                float lv = 0.45f + 0.55f * (float)(st->vol - 1) / 7.0f;
                trk_hit[t] = now_ms; trk_lv[t] = lv;
                if (t == Q.cur) { hit_t[h] = now_ms; hit_lv[h] = lv; }
            }
        }
        last[t] = h;
    }
}

static float decay(uint32_t at, float ms) { uint32_t d = now_ms - at; return d > (uint32_t)(ms * 5.0f) ? 0.0f : pl_expf(-(float)d / ms); }

static void stripes_running(int x, int y, int w, int h)   /* the hazard band, moving left, one step a frame */
{
    int r, c, ph = (int)(now_ms / 40u);
    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++)
            if (((c + r + ph) / 3) % 2 == 0) g_pixel(x + c, y + r, C_INK);
}

/* ---- the step pages: one cell per step of the current track */
static void draw_cell(int s, const track_t *tr, int head, int silent)
{
    const step_t *st = &tr->s[s];
    int x, y;
    cell_xy(s, &x, &y);
    if (s >= tr->len) {                                /* beyond the track: a small cross, no cell */
        g_fill(x + CW / 2 - 3, y + CHT / 2, 7, 1, C_INK);
        g_fill(x + CW / 2, y + CHT / 2 - 3, 1, 7, C_INK);
        return;
    }
    if (st->on && U.pop[s] >= 0) {
        int bi, ins = U.pop[s] < 4 ? (3 - U.pop[s]) * 3 : 0;
        float f = lane_frac(st, &bi);
        float e = decay(hit_t[s], 70.0f) * hit_lv[s];
        int pu = (int)(2.0f * e + 0.5f);               /* the punch: into the gaps, 2 px at most */
        uint32_t dt = now_ms - hit_t[s];
        int zz = step_asleep(st, Q.fill), fg = zz ? C_INK : C_PAPER;   /* it waits for a fill (or for its end): only its outline */
        if (ins) { g_fill(x + ins, y + ins, CW - 2 * ins, CHT - 2 * ins, C_INK); return; }   /* the pop */
        if (zz) { g_rect(x, y, CW, CHT, C_INK); g_notch(x, y, CW, 8, C_INK); }
        else {
            if (silent) { g_rect(x, y, CW, CHT, C_INK); g_dither(x + 1, y + 1, CW - 2, CHT - 2); }
            else g_fill(x - pu, y - pu, CW + 2 * pu, CHT + 2 * pu, C_INK);
            g_notch(x - pu, y - pu, CW + 2 * pu, 8 + pu, -1);
        }
        if (U.page == PG_SOUND) {                      /* the sound slot, as a digit */
            char d[2] = {(char)('1' + (st->snd & 3)), 0};
            g_caps_c(d, x + CW / 2, y + CHT / 2 - 7, 3, fg);
        } else {   /* the page's value: a paper square that travels up (pitch: from the middle up or down) */
            int my = bi ? y + CHT / 2 - 4 - (int)(f * (CHT / 2 - 10))
                        : y + CHT - 13 - (int)(f * (CHT - 21) + 0.5f);
            if (dt < 500u) {                           /* the square dips on the hit and springs back */
                float k = (float)dt / 1000.0f;
                my += (int)(4.0f * hit_lv[s] * pl_expf(-k / 0.09f) * pl_cosf(k * 6.2832f * 7.0f) + 0.5f);
            }
            int mx = x + CW / 2 - 4 + (U.page == PG_GROOVE ? st->pan * 3 : 0);
            int n = U.page == PG_STEP ? (st->snd & 3) + 1 : 1, k;   /* Step: the square falls into as many parts as its sound's number */
            if (n == 1) g_fill(mx, my, 8, 8, fg);
            else if (n == 2) for (k = 0; k < 2; k++) g_fill(mx + k * 5, my, 3, 8, fg);
            else if (n == 3) for (k = 0; k < 3; k++) g_fill(mx - 1 + k * 4, my, 2, 8, fg);
            else for (k = 0; k < 4; k++) g_fill(mx + (k & 1) * 5, my + (k >> 1) * 5, 3, 3, fg);
        }
        if (st->prob < 100) {                          /* chance: a meter up the left edge */
            int mh = (CHT - 18) * st->prob / 100;
            g_fill(x + 2, y + CHT - 5 - (CHT - 18), 3, CHT - 18, fg);
            g_fill(x + 3, y + CHT - 5 - mh, 1, mh, zz ? C_PAPER : C_INK);
        }
        if (st->rat > 1) { int k; for (k = 0; k < st->rat; k++) g_fill(x + 4 + k * 4, y + 3, 2, 4, fg); }
        if (st->met > 1 || st->fill) g_tri(x, y + CHT - 9, x, y + CHT - 1, x + 8, y + CHT - 1, fg);
        if (head) {                                    /* the playhead: a paper frame, closing in after the hit */
            int in = 5 - (int)(3.0f * decay(hit_t[s], 90.0f) + 0.5f);
            g_frame(x + in, y + in, CW - 2 * in, CHT - 2 * in, 2, fg);
        }
    } else {
        g_rect(x, y, CW, CHT, C_INK);
        g_notch(x, y, CW, 8, C_INK);
        if (head) stripes_running(x + 3, y + 11, CW - 6, CHT - 14);
        else if (U.ghost[s] < 5) { int g = U.ghost[s] * 4; g_dither(x + 2 + g, y + 2 + g, CW - 4 - 2 * g, CHT - 4 - 2 * g); }
    }
}

static void cursor_brackets(int s, int t) { int x, y; cell_xy(s, &x, &y); g_brackets(x, y, CW, CHT, 2, 8, t, C_INK); }

static void draw_steps(void)
{
    watch_hits();
    const track_t *tr = &S.pat[Q.cur_slot].t[Q.cur];
    int s, head = Q.playing ? CH[Q.cur].shown : -1, silent = ch_silent(Q.cur);
    for (s = 0; s < STEPS; s++) draw_cell(s, tr, s == head, silent);
    if (ui_stepin()) {                                 /* step input: the write position, blinking */
        cursor_brackets(ui_stepin_pos(), (frame / 8) % 2 == 0 ? 3 : 1);
        return;
    }
    for (s = 0; s < STEPS; s++)
        if (((U.held_steps >> s) & 1u) || (s == U.cursor && !U.held_steps)) cursor_brackets(s, 3);
}

/* the keyboard mode (SCL held or again on PITCH): a banner and the 27 keys as a piano, the last one played black */
static void draw_keys(void)
{
    int w, b, x0 = 6, kw = 11, y0 = 46, kh = 92, bh = 56, last = ui_keys_last(), pt = 0;
    char t[32];
    g_fill(GX, GY, 189, 20, C_INK);
    g_fmt(t, sizeof t, ui_stepin() ? "STEP IN  %c  OCT %+d" : "KEYBOARD  %c  OCT %+d", TRK[Q.cur], ui_keys_oct());
    g_caps_c(t, GX + 94, GY + 3, 2, C_PAPER);
    for (w = 0; w < 16; w++) {
        int x = x0 + w * kw;
        g_rect(x, y0, kw + 1, kh, C_INK);
        if (WHITE_KEY[w] == last) g_fill(x, y0, kw + 1, kh, C_INK);
    }
    for (b = 0; b < NBK; b++) {
        int k = BLACK_KEY[b], i;
        if (k == 0) continue;
        for (i = 0; i < 16 && WHITE_KEY[i] != k - 1; i++) {}
        if (i < 16) {
            int x = x0 + (i + 1) * kw - 3;
            g_fill(x, y0, 7, bh, C_INK);
            if (k == last) g_fill(x + 1, y0 + 1, 5, bh - 2, C_PAPER);
        }
    }
    if (ui_stepin()) {                                 /* step input: the track's steps under the keys, the write
                                                        * position inverted and blinking, the notes as bars */
        const track_t *tr = &S.pat[Q.cur_slot].t[Q.cur];
        int len = tr->len ? tr->len : STEPS, pos = ui_stepin_pos(), y = y0 + kh + 6, sh = 16, blink = (frame / 8) % 2 == 0;
        for (w = 0; w < STEPS; w++) {
            int x = x0 + w * kw;
            if (w >= len) { g_dither(x + 2, y + 2, kw - 3, sh - 3); continue; }
            g_rect(x, y, kw + 1, sh, C_INK);
            if (w == pos) {
                g_fill(x + 1, y + 1, kw - 1, sh - 2, blink ? C_INK : C_PAPER);
                if (tr->s[w].on) g_fill(x + 3, y + 4, kw - 5, sh - 8, blink ? C_PAPER : C_INK);
            } else if (tr->s[w].on) g_fill(x + 3, y + 4, kw - 5, sh - 8, C_INK);
            if (w % 4 == 0 && w != pos) g_pixel(x + kw / 2, y + sh + 2, C_INK);   /* the beats */
        }
        g_fmt(t, sizeof t, "STEP %d/%d", pos + 1, len);
        g_caps(t, x0, y + sh + 6, 2, C_INK);
        if (last >= 0) {
            pt = pl_clampi(last - 7 + ui_keys_oct() * 12, -KEYS_RANGE, KEYS_RANGE);
            g_fmt(t, sizeof t, "%s%d", NOTE_NAMES[((pt % 12) + 12) % 12], pt >= 0 ? pt / 12 : -((-pt + 11) / 12));
            g_caps_r(t, x0 + STEPS * kw, y + sh + 6, 2, C_INK);
        }
        return;
    }
    if (last >= 0) {
        pt = pl_clampi(last - 7 + ui_keys_oct() * 12, -KEYS_RANGE, KEYS_RANGE);
        g_fmt(t, sizeof t, "%s%d", NOTE_NAMES[((pt % 12) + 12) % 12], pt >= 0 ? pt / 12 : -((-pt + 11) / 12));
        g_caps_c(t, GX + 94, y0 + kh + 12, 4, C_INK);
    } else g_caps_c("PLAY THE KEYS", GX + 94, y0 + kh + 16, 2, C_INK);
}

/* ---- the effects as pictures: 16 little scenes on a 24 x 24 grid. Nothing loops: each scene is a pose
 * that moves; held, it fills the screen, blown up 7 times. */
static float SN(float x) { return pl_fsin01(pl_wrap01(x)); }   /* sin(2 pi x) */
static uint32_t hash2(uint32_t a, uint32_t b) { uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u) * 2246822519u; h ^= h >> 15; return h * 2654435761u; }

/* each scene runs on its own clock; the effect's amount sets its speed (a quarter of the tempo at 0, twice
 * the tempo at full), so turning KNOB 4 makes the picture race or crawl with the sound. Index 16: the
 * global morph. On the PUNCH-IN page an effect at rest shows its scene still, at a pose that reads. */
static float fx_clock[NFX + 1];
static const float FX_POSE[NFXK] = {0.6f, 0.3f, 0.6f, 0.45f, 0.5f, 0.1f, 0.3f, 0.5f, 1.0f, 0.4f, 1.2f, 0.2f,
                                       0.9f, 0.5f, 1.3f, 1.0f, 0.5f, 0.0f, 3.5f};

static void fx_clocks_run(void)                       /* once a frame */
{
    float bps = (float)S.bpm / 60.0f;
    int i;
    for (i = 0; i <= NFX; i++) {
        float a = i < NFX ? S.fxamt[i] : S.morph;
        fx_clock[i] += U.dt * bps * (0.25f + 1.75f * pl_clampf(a, 0.0f, 1.0f));
        if (fx_clock[i] > 1000.0f) fx_clock[i] -= 1000.0f;
    }
}

static void fx_anim(int fx, int x, int y, float b, int fg)
{
    float ph = pl_wrap01(b);
    int i;
    g_clip(x, y, 24, 24);
    switch (fx) {
    case 0: {                                          /* REPEAT: a bar stamped again and again */
        int n = (int)(pl_wrap01(b) * 4.0f) + 1;
        for (i = 0; i < 4; i++) {
            if (i < n) g_fill(x + 1 + i * 6, y + 5, 4, 14, fg);
            else g_rect(x + 1 + i * 6, y + 5, 4, 14, fg);
        }
        break;
    }
    case 1: {                                          /* ROLL: a wheel rolling to and fro */
        float u = pl_wrap01(b * 0.5f) * 2.0f, p = u < 1.0f ? u : 2.0f - u;
        int cx = x + 7 + (int)(p * 10.0f + 0.5f), cy = y + 12;
        float a = p * 10.0f / 6.0f / 6.2832f;
        g_circle(cx, cy, 6, fg);
        g_line(cx, cy, cx + (int)(SN(a + 0.25f) * 6.0f), cy + (int)(SN(a) * 6.0f), fg);
        g_line(cx, cy, cx - (int)(SN(a + 0.25f) * 6.0f), cy - (int)(SN(a) * 6.0f), fg);
        g_fill(x, y + 19, 24, 1, fg);
        break;
    }
    case 2: {                                          /* HALF: a ball bouncing at half speed, squashing */
        float h = pl_absf(SN(b * 0.25f));
        if (h < 0.12f) g_fill(x + 8, y + 16, 8, 3, fg);
        else g_disc(x + 12, y + 15 - (int)(h * 11.0f), 3, fg);
        g_fill(x, y + 19, 24, 1, fg);
        break;
    }
    case 3: {                                          /* SKIP: a stone skipping over the water */
        static const float W[4] = {0.4f, 0.3f, 0.2f, 0.1f}, H[4] = {10.0f, 6.0f, 3.0f, 1.5f};
        float u = pl_wrap01(b * 0.5f), s0 = 0.0f;
        int sx = x + 2 + (int)(u * 20.0f), sy = y + 17;
        for (i = 0; i < 4; i++) {
            if (u < s0 + W[i]) { sy = y + 17 - (int)(H[i] * SN((u - s0) / W[i] * 0.5f)); break; }
            s0 += W[i];
            g_fill(x + 2 + (int)(s0 * 20.0f) - 1, y + 18, 3, 1, fg);   /* the rings it left */
        }
        g_fill(sx - 1, sy - 1, 3, 3, fg);
        for (i = 0; i < 24; i += 3) g_fill(x + i, y + 20, 2, 1, fg);
        break;
    }
    case 4:                                            /* REVERSE: arrows running backwards */
        for (i = 0; i < 3; i++) {
            int ax = x + i * 11 + 11 - (int)(pl_wrap01(b) * 11.0f);
            g_tri(ax, y + 12, ax + 7, y + 6, ax + 7, y + 18, fg);
        }
        break;
    case 5: {                                          /* TAPE: two reels turning, the tape sagging */
        for (i = 0; i < 2; i++) {
            int cx = x + 6 + i * 12, cy = y + 9, k;
            g_circle(cx, cy, 4, fg);
            for (k = 0; k < 3; k++) {
                float a = b * 0.5f + k / 3.0f;
                g_line(cx, cy, cx + (int)(SN(a + 0.25f) * 3.5f), cy + (int)(SN(a) * 3.5f), fg);
            }
        }
        {
            int sag = 2 + (int)(SN(b * 0.5f) * 1.5f + 0.5f);
            g_line(x + 2, y + 9, x + 4, y + 18 + sag / 2, fg);
            g_line(x + 4, y + 18 + sag / 2, x + 19, y + 18 + sag / 2, fg);
            g_line(x + 19, y + 18 + sag / 2, x + 22, y + 9, fg);
        }
        break;
    }
    case 6:                                            /* ECHO: a square sending out echoes */
        g_fill(x + 10, y + 10, 4, 4, fg);
        for (i = 0; i < 3; i++) {
            float s = pl_wrap01(ph + i / 3.0f);
            int h = 3 + (int)(s * 9.0f);
            if (s < 0.75f || ((int)(b * 16.0f) & 1)) g_rect(x + 12 - h, y + 12 - h, 2 * h, 2 * h, fg);
        }
        break;
    case 7: {                                          /* SPEW: a spiral winding out and back in, turning */
        float sc = 0.6f + 0.4f * (0.5f + 0.5f * SN(b * 0.5f)), rot = b * 0.25f;
        int lx = 0, ly = 0, k;
        for (k = 0; k <= 72; k++) {                    /* three turns, the radius growing with the angle */
            float t = (float)k / 24.0f, r = t / 3.0f * 11.0f * sc;
            int px = x + 12 + (int)(SN(t + rot + 0.25f) * r + 0.5f), py = y + 12 + (int)(SN(t + rot) * r + 0.5f);
            if (k) g_line(lx, ly, px, py, fg);
            lx = px; ly = py;
        }
        g_fill(x + 11, y + 11, 2, 2, fg);
        break;
    }
    case 8: {                                          /* FILTER: a wave, its peaks shaved by a moving lid */
        int lid = 5 + (int)((0.5f + 0.5f * SN(b * 0.25f)) * 7.0f), ly = 0;
        for (i = 0; i < 24; i++) {
            int wy = 12 - (int)(SN(i / 12.0f + b * 0.5f) * 8.0f);
            if (wy < lid) wy = lid;
            if (i) g_line(x + i - 1, ly, x + i, y + wy, fg);
            ly = y + wy;
        }
        for (i = 0; i < 24; i += 4) g_fill(x + i, y + lid - 2, 2, 1, fg);
        break;
    }
    case 9: {                                          /* SWEEP: a beam sweeping, a trail behind it */
        float u = 0.5f - 0.5f * SN(b * 0.25f + 0.25f);
        int bx = x + 1 + (int)(u * 20.0f), dir = SN(b * 0.25f) > 0.0f ? -1 : 1;
        g_fill(bx, y + 2, 2, 20, fg);
        for (i = 1; i < 6; i++) if (i % 2) g_fill(bx - dir * (i * 2), y + 4 + i, 1, 16 - 2 * i, fg);
        break;
    }
    case 10: {                                         /* CRUSH: a wave crushed to stairs, coarser each beat */
        static const int BW[4] = {2, 3, 4, 6};
        int bw = BW[(int)b & 3];
        for (i = 0; i < 24; i += bw) {
            int h = (int)(SN(i / 24.0f) * 4.0f + (SN(i / 24.0f) > 0 ? 0.5f : -0.5f)) * 2;
            if (h > 0) g_fill(x + i, y + 12 - h, bw - 1, h, fg); else if (h < 0) g_fill(x + i, y + 12, bw - 1, -h, fg);
            else g_fill(x + i, y + 12, bw - 1, 1, fg);
        }
        break;
    }
    case 11: {                                         /* FUZZ: a hairy ball, every hair restless */
        uint32_t f = (uint32_t)(b * 8.0f);
        g_disc(x + 12, y + 12, 4, fg);
        for (i = 0; i < 16; i++) {
            float a = i / 16.0f;
            int len = 5 + (int)(hash2((uint32_t)i, f) % 6u);
            g_line(x + 12 + (int)(SN(a + 0.25f) * 4.0f), y + 12 + (int)(SN(a) * 4.0f),
                   x + 12 + (int)(SN(a + 0.25f) * len), y + 12 + (int)(SN(a) * len), fg);
        }
        break;
    }
    case 12: {                                         /* RING: a bell swinging, ringing at each end */
        float sw = SN(b * 0.5f);
        int top = x + 12, bl = x + 5 + (int)(sw * 3.0f), br = x + 19 + (int)(sw * 3.0f);
        g_tri(top, y + 4, bl, y + 17, br, y + 17, fg);
        g_fill(top - 1, y + 2, 3, 2, fg);
        g_disc((bl + br) / 2 - (int)(sw * 2.0f), y + 19, 2, fg);
        if (pl_absf(sw) > 0.8f) {
            int sx = sw > 0 ? x + 22 : x + 1;
            g_fill(sx, y + 8, 1, 3, fg); g_fill(sx, y + 13, 1, 3, fg);
        }
        break;
    }
    case 13: {                                         /* FM: a wave squeezed and stretched by another */
        float p = 0.0f;
        int ly = 0;
        for (i = 0; i < 24; i++) {
            int wy;
            p += (1.6f + 1.4f * SN(i / 24.0f + b * 0.5f)) / 12.0f;
            wy = 12 - (int)(SN(p) * 8.0f);
            if (i) g_line(x + i - 1, ly, x + i, y + wy, fg);
            ly = y + wy;
        }
        break;
    }
    case 14: {                                         /* PITCH: a note hopping up the stairs */
        int st = (int)(pl_wrap01(b * 0.5f) * 4.0f), nx, ny;
        float hop = SN(pl_wrap01(b * 2.0f) * 0.5f);
        for (i = 0; i < 4; i++) g_fill(x + i * 6, y + 21 - i * 4, 6, 1, fg);
        nx = x + 2 + st * 6; ny = y + 18 - st * 4 - (int)(hop * 3.0f);
        g_disc(nx, ny, 2, fg);
        g_fill(nx + 2, ny - 7, 1, 7, fg);
        g_fill(nx + 3, ny - 7, 2, 2, fg);
        break;
    }
    case FX_MUTE: {                                    /* MUTE: a loudspeaker, its waves gone, a cross blinking */
        g_fill(x + 2, y + 9, 4, 7, fg);
        g_tri(x + 5, y + 12, x + 11, y + 4, x + 11, y + 20, fg);
        if (ph < 0.75f) { g_line(x + 15, y + 9, x + 21, y + 15, fg); g_line(x + 21, y + 9, x + 15, y + 15, fg);
                          g_line(x + 16, y + 9, x + 22, y + 15, fg); g_line(x + 22, y + 9, x + 16, y + 15, fg); }
        break;
    }
    case FX_GATE: {                                    /* GATE: a wave cut into slices, running through */
        int o = (int)(ph * 8.0f);
        for (i = 0; i < 24; i++) {
            int h = 3 + (int)(pl_absf(SN((float)i / 24.0f + 0.1f)) * 7.0f);
            if (((i + o) & 7) < 4) g_fill(x + i, y + 12 - h, 1, 2 * h, fg); else g_fill(x + i, y + 12, 1, 1, fg);
        }
        break;
    }
    case FX_CLIMB: {                                   /* CLIMB: a loop's bars, each round higher */
        int up = (int)(pl_wrap01(b * 0.25f) * 4.0f);
        for (i = 0; i < 4; i++) {
            if (i <= up) g_fill(x + 1 + i * 6, y + 15 - i * 4, 4, 6, fg); else g_fill(x + 1 + i * 6, y + 20 - i * 4, 4, 1, fg);
        }
        break;
    }
    default: {                                         /* MORPH: a square melting into a circle and back */
        float m = 0.5f - 0.5f * SN(b * 0.25f + 0.25f);
        int dy;
        for (dy = -8; dy <= 8; dy++) {
            float r2 = 64.0f - (float)(dy * dy), c = 0.0f;
            int hw;
            if (r2 > 0.0f) { c = r2; { float g = 4.0f; int k; for (k = 0; k < 4; k++) g = 0.5f * (g + c / g); c = g; } }
            hw = (int)(pl_lerpf(8.0f, c, m) + 0.5f);
            if (hw > 0) g_fill(x + 12 - hw, y + 12 + dy, 2 * hw, 1, fg);
        }
    }
    }
    g_noclip();
}

/* a scene blown up 7 times (6 x 6 dots) onto an ink screen: drawn 1:1 in the top corner, read back */
static uint8_t pix[24][24];                            /* the scene, 24 x 24 (the Launchpad shows it too) */
static uint32_t pix_frame;
const uint8_t *ui_fx_pixels(void) { return frame - pix_frame <= 2u ? &pix[0][0] : 0; }
static float fx_clock[NFX + 1];
float ui_fx_clock(int fx) { return fx_clock[fx < 0 || fx > NFX ? NFX : fx]; }

static void scene_big(int fx, float b, int y0)
{
    int xx, yy;
    pix_frame = frame;
    g_fill(0, 0, 24, 24, C_PAPER);
    fx_anim(fx, 0, 0, b, C_INK);
    for (yy = 0; yy < 24; yy++)
        for (xx = 0; xx < 24; xx++) pix[yy][xx] = (g_fb[yy * GSTRIDE + (xx >> 3)] >> (7 - (xx & 7))) & 1u;
    g_fill(0, 0, GW, GH, C_INK);
    for (yy = 0; yy < 24; yy++)
        for (xx = 0; xx < 24; xx++)
            if (pix[yy][xx]) g_fill(36 + xx * 7, y0 + yy * 7, 6, 6, C_PAPER);
}

/* an effect held: the whole screen is its scene, its name, what it does */
static void draw_fx_layer(void)
{
    int fx = Q.focus_fx, i, n = 0;
    char b[8];
    for (i = 0; i < NFX; i++) n += Q.fx_live[i] != 0;
    if (fx < 0 || fx >= NFX || !Q.fx_live[fx]) for (fx = 0; fx < NFX && !Q.fx_live[fx]; fx++) {}
    if (fx >= NFX) return;
    scene_big(fx_of(fx), fx_clock[fx], 33);
    g_caps(FXNAME[fx_of(fx)], 8, 8, 4, C_PAPER);
    if (n > 1) { g_fmt(b, sizeof b, "+%d", n - 1); g_caps_r(b, GW - 8, 12, 2, C_PAPER); }
    if (U.swap_t && now_ms - U.swap_t < 1500u) {       /* PRESETS just put it on this key (2.8): where it is among them all */
        for (i = 0; i < NFXK; i++) {
            int cx = 7 + i * 12;
            if (i == fx_of(fx)) g_fill(cx, 206, 10, 10, C_PAPER); else g_rect(cx, 206, 10, 10, C_PAPER);
        }
        g_fmt(b, sizeof b, "KEY %d", fx + 1);
        g_caps_r(b, GW - 8, n > 1 ? 26 : 12, 2, C_PAPER);
        g_text("Let go: it stays on this key", 8, 222, C_PAPER);
    } else {   /* what KNOB 4 does to it, right now */
        char lab[20], val[24];
        pl_strncpy(lab, FXDEF[fx_of(fx)].label, sizeof lab);
        upcase(lab);
        fx_text(fx, val, sizeof val);
        upcase(val);
        g_caps(lab, 8, 209, 2, C_PAPER);
        g_caps_r(val, GW - 8, 206, 3, C_PAPER);
        g_rect(8, 225, GW - 16, 8, C_PAPER);
        g_fill(10, 227, (int)((GW - 20) * pl_clampf(S.fxamt[fx], 0, 1) + 0.5f), 4, C_PAPER);
    }
}

/* ---- the effects: one cell each, as the white keys read; under the name, its lane of the pattern */
static void draw_fx_grid(void)
{
    const pattern_t *pat = &S.pat[Q.cur_slot];
    int i, s;
    for (i = 0; i < NFX; i++) {
        int x, y, live = Q.fx_live[i] != 0, shown = (Q.shown_bits >> i) & 1u;
        cell_xy(i, &x, &y);
        g_rect(x, y, CW, CHT, C_INK);
        g_notch(x, y, CW, 8, C_INK);
        fx_anim(fx_of(i), x + CW / 2 - 12, y + 1, (live || shown) ? fx_clock[i] : FX_POSE[fx_of(i)], C_INK);   /* still at rest */
        g_caps_c(FXNAME[fx_of(i)], x + CW / 2, y + 27, 1, C_INK);
        for (s = 0; s < (pat->fx_len ? pat->fx_len : STEPS); s++) {   /* the lane (its length): a tick where recorded */
            int tx = x + CW / 2 - 16 + s * 2;
            if ((pat->fx[s].mask >> i) & 1u) g_fill(tx, y + 34, 2, 4, C_INK);
            else if (s % 4 == 0) g_pixel(tx, y + 37, C_INK);
        }
        if (Q.playing) g_fill(x + CW / 2 - 16 + lane_shown * 2, y + 33, 2, 6, C_XOR);
        if (i == algo_key()) {    /* on ALGORITHM: a little knob, top left, clear of the edge */
            g_disc(x + 7, y + 8, 3, C_INK);
            g_fill(x + 7, y + 5, 1, 3, C_PAPER);
        }
        if (live || shown) g_fill(x, y, CW, CHT, C_XOR);
        if (U.page == PG_FX && i == (Q.focus_fx < 0 ? 0 : Q.focus_fx)) cursor_brackets(i, 3);
    }

    if (ui_rec_armed() && (frame / 15) % 3 != 0) g_frame(GX - 2, GY - 2, ROW_W + 4, 4 * CHT + 3 * GP + 4, 1, C_INK);
}

/* ---- TRACKS: all four at once, each a little 4 x 4 of its steps; past its length a dot, so tracks of
 * different lengths drift apart and meet again (polymeter at a glance). The selected one: its letter inverted. */
static void draw_tracks(void)
{
    static const char NM[4] = {'K', 'S', 'H', 'P'};
    int r, i;
    for (r = 0; r < NTRK; r++) {
        const track_t *t = &S.pat[Q.cur_slot].t[r];
        int qx = GX + (r % 2) * 118, qy = GY + 4 + (r / 2) * 92, gx = qx + 32, head = Q.playing ? CH[r].shown : -1;
        int sil = ch_silent(r);
        char b[8];
        b[0] = NM[r]; b[1] = 0;
        if (r == Q.cur) { g_fill(qx, qy, 26, 26, C_INK); g_caps_c(b, qx + 13, qy + 6, 3, C_PAPER); }
        else { g_rect(qx, qy, 26, 26, C_INK); g_caps_c(b, qx + 13, qy + 6, 3, C_INK); }
        g_itoa(t->len, b);
        g_caps_c(b, qx + 13, qy + 32, 2, C_INK);
        if (trk_note(t) != 16 || tracks_held() == r) {   /* its clock: x2 /2 /4 (x1 only while its key is held) */
            g_fill(qx + 3, qy + 48, 20, 11, C_INK);
            pl_strncpy(b, clk_tag(t), sizeof b); upcase(b);
            g_caps_c(b, qx + 13, qy + 50, 1, C_PAPER);
        }
        if (sil) g_caps_c(r == Q.solo ? "SOLO" : "MUTE", qx + 13, qy + 62, 1, C_INK);
        for (i = 0; i < STEPS; i++) {
            int x = gx + (i % 4) * 20, y = qy + (i / 4) * 20;
            if (i >= t->len) { g_fill(x + 8, y + 8, 2, 2, C_INK); continue; }
            if (t->s[i].on && step_asleep(&t->s[i], Q.fill)) { g_rect(x, y, 18, 18, C_INK); g_fill(x + 6, y + 6, 6, 6, C_INK); }   /* waits for a fill */
            else if (t->s[i].on) { g_fill(x, y, 18, 18, C_INK); if (sil) g_dither(x + 2, y + 2, 14, 14); }
            else g_rect(x, y, 18, 18, C_INK);
            if (i == head) { g_frame(x - 2, y - 2, 22, 22, 2, C_INK); if (t->s[i].on) g_fill(x + 6, y + 6, 6, 6, C_PAPER); }
        }
    }
}

/* ---- patterns, songs, the library: one numbered cell per slot */
static void draw_slots(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        int x, y, filled = 0, ring = 0, pulse = 0, num = i + 1;
        char b[8];
        cell_xy(i, &x, &y);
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
            int ins = U.pop[i] < 4 ? (3 - U.pop[i]) * 3 : 0;
            g_fill(x + ins, y + ins, CW - 2 * ins, CHT - 2 * ins, C_INK);
            g_notch(x, y, CW, 8, -1);
            g_fmt(b, sizeof b, "%02d", num);
            g_caps_c(b, x + CW / 2, y + CHT / 2 - 7, 3, C_PAPER);
        } else {
            g_rect(x, y, CW, CHT, C_INK);
            g_notch(x, y, CW, 8, C_INK);
            if (U.page != PG_SONG) { g_fmt(b, sizeof b, "%02d", num); g_caps_c(b, x + CW / 2, y + CHT / 2 - 5, 2, C_INK); }
            else g_fill(x + CW / 2 - 4, y + CHT / 2, 8, 1, C_INK);   /* an empty position: a dash */
            if (U.ghost[i] < 5) { int g = U.ghost[i] * 4; g_dither(x + 2 + g, y + 2 + g, CW - 4 - 2 * g, CHT - 4 - 2 * g); }
        }
        if (U.page == PG_SONG) {                      /* the position small in the corner; repeats as ticks */
            int c = filled ? C_PAPER : C_INK, r = S.rep[i] ? S.rep[i] : 1, k;
            g_fmt(b, sizeof b, "%d", i + 1);
            g_caps(b, x + 4, y + 4, 1, c);
            if (filled && r > 1) for (k = 0; k < r; k++) g_fill(x + CW / 2 - r * 2 + k * 4, y + CHT - 8, 2, 3, C_PAPER);
        }
        if (ring) g_frame(x + 4, y + 4, CW - 8, CHT - 8, 2, filled ? C_PAPER : C_INK);
        if (pulse) cursor_brackets(i, (frame / 10) % 2 == 0 ? 3 : 1);
    }
    if (U.page == PG_LIB && U.hold_kind == 2) {      /* hold to load: a bar fills under the slot */
        int x, y;
        cell_xy(U.hold_arg, &x, &y);
        g_fill(x, y + CHT - 5, (int)(CW * pl_clampf(U.hold_frac, 0, 1)), 5, C_XOR);
    }
}

/* ---- MIX, SETUP: one row per knob, knob 1 on top */
/* ---- LFO (1.5; 2.2: four a tab): the rail beside is the tabs, ALL K S H P, the one shown inverted, four pips
 * under each for its LFOs at work. The rows: the tab's four LFOs, the one the knobs set framed, its number black.
 * A row: the number (keys 1-4), the wave as it runs (a dot where the music is), what it aims at (an effect:
 * inverted, with its key's picture), the depth as a number and a bar from the middle, the shape and rate. */
#define LF_H 42
#define LF_G 4
#define LF_W 188
#define LFT_H 33
#define LFT_G 4
static int lf_y(int r) { return GY + r * (LF_H + LF_G); }

static void lfo_scope(int n, int x, int y, int w, int h, int fg)
{
    const lfo_t *l = &S.lfo[n];
    float pos = seq_pos_now(), rs = (float)LFO_RATE[l->rate % NLRATE], span, start, d = (float)l->dep / 100.0f;
    int i, py = 0, mid = y + h / 2, amp = h / 2 - 4;
    span = l->shape == LS_SH || l->shape == LS_DRIFT ? 4.0f : 1.0f;     /* cycles in view */
    if (l->shape == LS_HIT) { rs = 1.0f; span = 8.0f; }                 /* per hit: a step each */
    start = pos < 0.0f ? 0.0f : pl_floorf(pos / rs / span) * span;
    for (i = x + 2; i < x + w - 2; i += 3) g_pixel(i, mid, fg);
    for (i = 0; i < w - 4; i++) {
        float ph = start + (float)i / (float)(w - 5) * span;
        int v = mid - (int)(lfo_wave(n, ph * rs) * d * (float)amp + (d < 0 ? -0.5f : 0.5f));
        if (l->shape == LS_HIT) {
            if (i % ((w - 4) / 8) == 0) { g_line(x + 2 + i, mid, x + 2 + i, v, fg); g_fill(x + 1 + i, v - 1, 3, 3, fg); }
            continue;
        }
        if (i) g_line(x + 1 + i, py, x + 2 + i, v, fg); else g_pixel(x + 2, v, fg);
        py = v;
    }
    if (pos >= 0.0f) {
        float f = (pos / rs - start) / span;
        int px = x + 2 + (int)(pl_clampf(f, 0.0f, 1.0f) * (float)(w - 5));
        int v = mid - (int)(lfo_wave(n, pos) * d * (float)amp + (d < 0 ? -0.5f : 0.5f));
        for (i = y + 2; i < y + h - 2; i += 2) g_pixel(px, i, fg);
        g_disc(px, v, 3, fg);
        g_disc(px, v, 1, fg == C_INK ? C_PAPER : C_INK);
    }
}

static void draw_lfo(void)
{
    int r, g = ui_lfo_grp(), sel = ui_lfo_row();
    char b[24];
    for (r = 0; r < NLFOS; r++) {
        int n = LFO_N(g, r), x = GX, y = lf_y(r), cur = r == sel, tx = x + 74;
        const lfo_t *l = &S.lfo[n];
        int on = l->tgt != LT_OFF && l->dep != 0;
        char num[2];
        num[0] = (char)('1' + r); num[1] = 0;
        g_rect(x, y, LF_W, LF_H, C_INK);
        g_notch(x, y, LF_W, 7, C_INK);
        if (cur) { g_frame(x, y, LF_W, LF_H, 2, C_INK); g_notch(x, y, LF_W, 7, C_INK); }
        if (cur) g_fill(x + 3, y + 3, 15, LF_H - 6, C_INK); else g_rect(x + 3, y + 3, 15, LF_H - 6, C_INK);
        g_caps_c(num, x + 11, y + LF_H / 2 - 7, 2, cur ? C_PAPER : C_INK);
        g_rect(x + 20, y + 3, 50, LF_H - 6, C_INK);
        if (!on) {
            g_dither(x + 22, y + 5, 46, LF_H - 10);
            g_caps("OFF", tx, y + 6, 2, C_INK);
            g_text(cur ? "Knob 1: aim it" : "free", tx, y + 21, C_INK);
            continue;
        }
        if (lfo_paused(n)) {                           /* it pauses in this pattern: the wave gives way to the pause sign */
            g_dither(x + 22, y + 5, 46, LF_H - 10);
            g_fill(x + 35, y + 11, 20, 20, C_PAPER);
            g_fill(x + 38, y + 13, 5, 16, C_INK); g_fill(x + 47, y + 13, 5, 16, C_INK);
        } else lfo_scope(n, x + 20, y + 3, 50, LF_H - 6, C_INK);
        {
            int fx = l->tgt >= LT_FX && l->tgt < LT_SYN, nw = g_caps_w(lfo_tgt_name(l->tgt), 2);
            if (fx) g_fill(tx - 2, y + 4, nw + 15, 12, C_INK);          /* an effect: inverted, as a key held */
            g_icon(lfo_tgt_icon(l->tgt), 8, tx, y + 6, 1, fx ? C_PAPER : C_INK);
            g_caps(lfo_tgt_name(l->tgt), tx + 11, y + 5, 2, fx ? C_PAPER : C_INK);
        }
        g_fmt(b, sizeof b, "%+d", l->dep);
        g_caps_r(b, x + LF_W - 6, y + 5, 2, C_INK);
        if (lfo_paused(n)) g_fmt(b, sizeof b, "Paused in P%02d", Q.cur_slot + 1);
        else if (l->shape == LS_HIT) {
            static const char *const PH[4] = {"Per hit", "Per 2nd hit", "Per 3rd hit", "Per 4th hit"};
            pl_strncpy(b, PH[(lfo_hit_every(l) - 1) & 3], sizeof b);
        }
        else g_fmt(b, sizeof b, "%s, %s", LSHAPE_T[l->shape % NLSHAPE], LRATE_T[l->rate % NLRATE]);
        g_text(b, tx, y + 18, C_INK);
        {   /* the depth: a bar from the middle */
            int bx = tx, bw = x + LF_W - 6 - tx, by = y + LF_H - 8, c = bx + bw / 2, e = c + l->dep * (bw / 2) / 100;
            g_rect(bx, by, bw, 4, C_INK);
            g_fill(c, by - 1, 1, 6, C_INK);
            if (e > c) g_fill(c, by, e - c, 4, C_INK); else if (e < c) g_fill(e, by, c - e, 4, C_INK);
        }
    }
    for (r = 0; r < NLFOG; r++) {                      /* the tabs: ALL K S H P */
        int y = GY + r * (LFT_H + LFT_G), cur = r == g, fg = cur ? C_PAPER : C_INK, cx = RAIL_X + RAIL_W / 2, m = lfo_group_on(r), i;
        char L[4];
        if (r) { L[0] = TRK[r - 1]; L[1] = 0; } else pl_strncpy(L, "ALL", sizeof L);
        if (cur) g_fill(RAIL_X, y, RAIL_W, LFT_H, C_INK); else g_rect(RAIL_X, y, RAIL_W, LFT_H, C_INK);
        g_caps_c(L, cx, y + (r ? 3 : 5), r ? 3 : 2, fg);
        for (i = 0; i < NLFOS; i++) {                  /* a pip each: at work filled */
            int px = cx - 15 + i * 8, py = y + LFT_H - 8;
            if ((m >> i) & 1) g_fill(px, py, 6, 5, fg); else g_rect(px, py, 6, 5, fg);
            if (lfo_aimed(LFO_N(r, i)) && lfo_paused(LFO_N(r, i))) g_fill(px + 2, py + 2, 2, 1, fg);   /* pausing here: a dot */
        }
    }
}

static void draw_knob_rows(const char *const info[4], int meters)
{
    kslot_t k[4];
    char cap[48];
    const char *hint;
    int r;
    knob_slots(k, cap, sizeof cap, &hint);
    for (r = 0; r < 4; r++) {
        int x = GX, y = row_y(r), w = ROW_W, h = CHT, bw;
        char lab[20];
        pl_strncpy(lab, k[r].label, sizeof lab);
        upcase(lab);
        g_rect(x, y, w, h, C_INK);
        g_notch(x, y, w, 8, C_INK);
        g_caps(lab, x + 6, y + 5, 2, C_INK);
        if (info) g_text(r == 3 && ((U.page == PG_SETUP && SET.sync >= 3) || U.page == PG_MIDI) ? cap : info[r], x + 6, y + 17, C_INK);   /* (the clock's state; the last note) */
        {   /* the value on the right; where it would touch the line under it (Link's state), or is too long: smaller */
            const char *in = info ? (r == 3 && ((U.page == PG_SETUP && SET.sync >= 3) || U.page == PG_MIDI) ? cap : info[r]) : "";
            int sc = g_caps_w(k[r].value, 3) > 90 || g_caps_w(k[r].value, 3) + g_text_w(in) > w - 14 ? 2 : 3;
            g_caps_r(k[r].value, x + w - 6, y + 5, sc, C_INK);
        }
        g_fill(x + 4, y + h - 5, w - 8, 1, C_INK);    /* the setting, as a bar along the bottom */
        if (k[r].bi) {                                 /* (pan: from the middle) */
            int mid = x + w / 2;
            bw = (int)(pl_clampf(k[r].frac, -1, 1) * (w / 2 - 4));
            g_fill(mid, y + h - 9, 1, 7, C_INK);
            if (bw > 0) g_fill(mid, y + h - 7, bw, 4, C_INK); else if (bw < 0) g_fill(mid + bw, y + h - 7, -bw, 4, C_INK);
            continue;
        }
        bw = (int)(pl_clampf(k[r].frac, 0, 1) * (w - 8) + 0.5f);
        if (bw > 0) g_fill(x + 4, y + h - 7, bw, 4, C_INK);
        if (meters) {                                  /* the live meter, a thin line above it, and its peak */
            int th = U.page == PG_MIX ? tracks_held() : -1, mi = th >= 0 ? 4 : r;
            int mw = (int)(pl_clampf(U.meter_disp[mi], 0, 1) * (w - 8) + 0.5f);
            int pk = (int)(pl_clampf(U.meter_pk[mi], 0, 1) * (w - 8) + 0.5f);
            if (th >= 0 && r) continue;                /* a track: only its level row has a meter */
            if (mw > 0) g_fill(x + 4, y + h - 10, mw, 2, C_INK);
            if (pk > 2) g_fill(x + 4 + pk - 2, y + h - 11, 2, 3, C_INK);
        }
    }
}

/* ---- COLORS (2.6.2): the wheel (its colours come in where the canvas becomes colours, pl_color.h), a mark for each
 * of the two, the chips that name the marks, and a card per knob */
static void own_mark(int i, int x, int y, int c)          /* the text's: a dot; the back's: a ring */
{
    if (i) { g_circle(x, y, 6, c); g_circle(x, y, 5, c); }
    else g_disc(x, y, 4, c);
}
static void draw_colours(void)
{
    static const char *const NAME[2] = {"TEXT", "BACK"};
    kslot_t k[4];
    char cap[48], lab[20];
    const char *hint;
    int i, sel = own_sel(), l = SET.own[sel][2];
    if (l < 12) l = 12;                                /* (a dark wheel would hide its hues: the screen shows the real colour) */
    knob_slots(k, cap, sizeof cap, &hint);
    g_disc(WHEEL_X, WHEEL_Y, WHEEL_R + 2, C_INK);      /* its rim; the wheel itself: paper, for the colours to come in */
    for (i = 1 - WHEEL_R; i < WHEEL_R; i++) {
        int w = 0;
        while ((w + 1) * (w + 1) + i * i < WHEEL_R * WHEEL_R) w++;
        g_fill(WHEEL_X - w, WHEEL_Y + i, 2 * w + 1, 1, C_PAPER);
    }
    for (i = 0; i < 2; i++) {
        const uint8_t *o = SET.own[i];
        float a = (float)o[0] * (6.2831853f / 72.0f), q = (float)(o[1] * (WHEEL_R - 6)) / 20.0f;
        int x = WHEEL_X + (int)(pl_sinf(a) * q + 100.5f) - 100, y = WHEEL_Y - ((int)(pl_cosf(a) * q + 100.5f) - 100);
        own_mark(i, x, y, C_INK);
        x = 6 + i * 69;                                /* the chip */
        if (i == sel) g_fill(x, OWN_CHIPY, 64, 38, C_INK); else g_rect(x, OWN_CHIPY, 64, 38, C_INK);
        g_notch(x, OWN_CHIPY, 64, 8, C_INK);
        own_mark(i, x + 13, OWN_CHIPY + 19, i == sel ? C_PAPER : C_INK);
        g_caps(NAME[i], x + 25, OWN_CHIPY + 14, 2, i == sel ? C_PAPER : C_INK);
    }
    for (i = 0; i < 4; i++) {
        int x = OWN_CX, y = OWN_CY(i), w = GW - 4 - OWN_CX, h = OWN_CH - 4, bw = (int)(pl_clampf(k[i].frac, 0, 1) * (w - 8) + 0.5f);
        g_rect(x, y, w, h, C_INK);
        g_notch(x, y, w, 8, C_INK);
        pl_strncpy(lab, k[i].label, sizeof lab);
        upcase(lab);
        g_caps(lab, x + 5, y + 5, 2, C_INK);
        g_caps_r(k[i].value, x + w - 5, y + 18, 3, C_INK);
        g_fill(x + 4, y + h - 4, w - 8, 1, C_INK);
        if (bw > 0) g_fill(x + 4, y + h - 6, bw, 4, C_INK);
    }
    pl_wheel = (uint8_t)(l + 1);
}

/* ---- SYNTH: the sound as a picture (two rows), the wave and the filter, then the column's four knobs */
static void draw_synth(void)
{
    kslot_t k[4];
    char cap[48];
    const char *hint;
    int x, i, snd = CH[Q.cur].last.snd & 3;
    const float *p = KIT(Q.cur, snd).p;
    float T;
    {   /* the envelopes over time (body solid, noise dotted), the pitch sweep as a line */
        int bx = GX, by = GY, bw = ROW_W, bh = 2 * CHT + GP, y0 = by + bh - 2;
        float dmax = p[3] + p[2];
        if (p[12] + (lab_synth(p) ? 0.0f : p[11]) > dmax) dmax = p[12] + (lab_synth(p) ? 0.0f : p[11]);
        T = pl_clampf(dmax * 0.8f, 0.08f, 2.0f);
        g_rect(bx, by, bw, bh, C_INK);
        g_notch(bx, by, bw, 8, C_INK);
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
        if (!lab_synth(p) && (int)(p[4] + 0.5f) == 0 && p[6] != 0.0f) {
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
            g_fill(bx + 3, by + 3, g_caps_w(tb, 1) + 3, 8, C_PAPER);
            g_caps(tb, bx + 4, by + 4, 1, C_INK);
        }
    }
    {   /* the wave (two cells) */
        int bx = GX, by = row_y(2), bw = 2 * CW + GP, bh = CHT, w = (int)(p[0] + 0.5f), lastx = 0, lasty = 0;
        int syn = lab_synth(p), sw = (int)(p[4] + 0.5f);
        static const char *const WN[3] = {"SINE", "TRI", "SAW"}, *const SWN[5] = {"DUAL", "PULSE", "TONE", "BITS", "CHORD"};
        float c = p[5];
        g_rect(bx, by, bw, bh, C_INK);
        if (lab_chord(p)) {                            /* a chord: its notes, over the octaves (a line each C) */
            int8_t no[6];
            int cn = eng_chord(p[5], p[6], no), j;
            for (j = -12; j <= 36; j += 12) g_fill(bx + 4 + (j + 12) * (bw - 11) / 48, by + 22, 1, 5, C_INK);
            g_fill(bx + 4, by + 24, bw - 8, 1, C_INK);
            for (j = 0; j < cn; j++) g_fill(bx + 4 + (no[j] + 12) * (bw - 11) / 48, by + 8, 3, 15, C_INK);
        } else for (x = 0; x < bw - 8; x++) {
            float ph = (float)x / (float)(bw - 8) * 1.5f, v;
            ph -= pl_floorf(ph);
            if (!syn) {
                v = w == 0 ? pl_fsin01(ph) : w == 1 ? 1.0f - 4.0f * pl_absf(pl_wrap01(ph + 0.25f) - 0.5f)
                  : 2.0f * pl_wrap01(ph + 0.5f) - 1.0f;
            } else if (sw == 0) {                      /* the machines as the engine draws them (pl_engine.c) */
                float dm = c < 0.5f ? c * 2.0f : 1.0f, sm = c > 0.5f ? (c - 0.5f) * 2.0f : 0.0f;
                v = (2.0f * ph - 1.0f + dm * (2.0f * pl_wrap01(ph + 0.37f) - 1.0f)) / (1.0f + 0.55f * dm);
                v = v * (1.0f - 0.75f * sm) + sm * 1.3f * pl_fsin01(pl_wrap01(ph * (1.0f + 6.0f * sm))) * (1.0f - ph);
            } else if (sw == 1) {
                float pw = 0.5f - 0.36f * c;
                v = 0.6f * ((ph < pw ? 1.0f : -1.0f) + 0.7f * (pl_wrap01(ph + 0.15f) < pw ? 1.0f : -1.0f));
            } else if (sw == 2) {
                float m = pl_fsin01(ph), i2 = c > 0.55f ? (c - 0.55f) * 1.6f : 0.0f;
                v = pl_fsin01(pl_wrap01(ph + c * 1.25f * m + i2 * pl_fsin01(pl_wrap01(ph * 3.0f))));
            } else {
                float ns = (float)(int)(32.0f - 26.0f * c), q = pl_floorf(ph * ns) / ns, bp = c < 0.6f ? 0.5f : c < 0.8f ? 0.25f : 0.125f;
                float tri = pl_floorf((1.0f - 4.0f * pl_absf(pl_wrap01(q + 0.25f) - 0.5f)) * 7.5f + 0.5f) / 7.5f;
                v = c < 0.4f ? tri : c < 0.55f ? 0.5f * tri + 0.4f * (q < bp ? 1.0f : -1.0f) : (q < bp ? 0.8f : -0.8f);
            }
            v = pl_clampf(v, -1.0f, 1.0f);
            {
                int yy = by + 17 - (int)(v * 11.0f);
                if (x) g_line(bx + 4 + lastx, lasty, bx + 4 + x, yy, C_INK);
                lastx = x; lasty = yy;
            }
        }
        g_caps(syn ? SWN[pl_clampi(sw, 0, 4)] : WN[pl_clampi(w, 0, 2)], bx + 4, by + bh - 9, 1, C_INK);
    }
    {   /* the noise filter (two cells) */
        int bx = GX + 2 * (CW + GP), by = row_y(2), bw = 2 * CW + GP, bh = CHT, ft = (int)(p[7] + 0.5f), lastx = 0, lasty = 0;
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
                int yy = by + bh - 12 - (int)(pl_clampf(m, 0.0f, 1.4f) * (float)(bh - 20));
                if (x) g_line(bx + 4 + lastx, lasty, bx + 4 + x, yy, C_INK);
                lastx = x; lasty = yy;
            }
        }
        g_caps(FN[pl_clampi(ft, 0, 2)], bx + 4, by + bh - 9, 1, C_INK);
    }
    knob_slots(k, cap, sizeof cap, &hint);              /* the column's four knobs, one cell each */
    for (i = 0; i < 4; i++) {
        int cx, cy, bw;
        char lab[16];
        cell_xy(12 + i, &cx, &cy);
        g_rect(cx, cy, CW, CHT, C_INK);
        if (k[i].empty) continue;
        pl_strncpy(lab, k[i].label, sizeof lab);
        upcase(lab);
        while (g_caps_w(lab, 1) > CW - 6 && pl_strlen(lab) > 1) lab[pl_strlen(lab) - 1] = 0;
        g_caps(lab, cx + 3, cy + 4, 1, C_INK);
        fit_value(k[i].value, cx + 3, cy + 16, cy + 14, CW - 6, 2, C_INK);
        bw = (int)(pl_clampf(k[i].frac, 0, 1) * (CW - 6) + 0.5f);
        g_fill(cx + 3, cy + CHT - 5, CW - 6, 1, C_INK);
        if (bw > 0) g_fill(cx + 3, cy + CHT - 7, bw, 3, C_INK);
    }
}

/* ---- the rail: the four tracks */
static void draw_rail(void)
{
    int i;
    watch_hits();                                     /* (also where no step grid is drawn: MIX) */
    for (i = 0; i < NTRK; i++) {
        int y = row_y(i), cur = U.page == PG_MIX ? tracks_held() == i : i == Q.cur;
        int fg = cur ? C_PAPER : C_INK, cx = RAIL_X + RAIL_W / 2;
        char L[2] = {TRK[i], 0};
        if (cur) g_fill(RAIL_X, y, RAIL_W, CHT, C_INK); else g_rect(RAIL_X, y, RAIL_W, CHT, C_INK);
        g_caps_c(L, cx, y + (CHT - (cur ? 20 : 15)) / 2, cur ? 4 : 3, fg);
        if (Q.solo == i) g_disc(RAIL_X + RAIL_W - 6, y + 6, 2, fg);
        else if (CH[i].mute) { g_line(RAIL_X + 4, y + CHT - 5, RAIL_X + RAIL_W - 5, y + 4, fg);
                               g_line(RAIL_X + 5, y + CHT - 5, RAIL_X + RAIL_W - 4, y + 4, fg); }
        else if (ch_silent(i)) g_line(RAIL_X + 4, y + CHT - 5, RAIL_X + RAIL_W - 5, y + 4, fg);
        if (U.pad_flash[i] > 0) g_fill(RAIL_X + 2, y + 2, RAIL_W - 4, CHT - 4, C_XOR);
        {   /* the track's hits: a bar along the bottom of its tab, as long as the hit is loud, fading */
            float e = decay(trk_hit[i], 110.0f) * trk_lv[i] * S.tmix[i].lev / 100.0f;   /* (after its fader) */
            int bw = (int)((RAIL_W - 10) * e + 0.5f);
            if (bw > 1) g_fill(RAIL_X + RAIL_W / 2 - bw / 2, y + CHT - 7, bw, 3, fg);
        }
    }
}

/* ---- the corner: where you are, the page's icon */
static void draw_corner(void)
{
    g_fill(RAIL_X, BAND_Y, RAIL_W, BAND_H, C_INK);
    g_icon(ICONS[U.page], 12, RAIL_X + (RAIL_W - 24) / 2, BAND_Y + (BAND_H - 24) / 2, 2, C_PAPER);
}

/* ---- the band: one thing at a time. At rest the keyboard; it changes only for what you are doing with intent:
 * a message, FX held, a knob turned (1.5 s), a step held on purpose (0.4 s, its values while held), a sound /
 * clear / undo key (1.2 s), a new page (its knobs, 3 s). A step tapped in leaves it alone. */
enum { BD_REST, BD_KNOB, BD_STEP, BD_KEY, BD_TOAST, BD_FX, BD_PAGE };

static int band_kind(void)
{
    if (U.toast_on) return BD_TOAST;
    if (ui_fx_held() && U.page != PG_FX) return BD_FX;
    if (U.kb_focus_t && now_ms - U.kb_focus_t < 1500u) return BD_KNOB;   /* (a step held: its knob, its value) */
    if (U.held_steps && now_ms - U.steps_t >= 400u) return BD_STEP;
    if (U.page == PG_TRACK && tracks_held() >= 0) return BD_REST;        /* (its clock, below) */
    if (U.ks_focus_t && now_ms - U.ks_focus_t < 1200u) return BD_KEY;
    {   /* a page or a pattern just changed: what it is for, what its button does again */
        static int pg = -1, slot = -1;
        static uint32_t at;
        if (pg != U.page || slot != Q.cur_slot) { pg = U.page; slot = Q.cur_slot; at = now_ms; }
        if (now_ms - at < 3000u) return BD_PAGE;
    }
    return BD_REST;
}

/* the keyboard as it lies under your hands: 16 white keys with their lights, the 11 black ones with what
 * they do (K S H P tracks, 1-4 sounds, M mute, C clear, U undo) */
static void draw_keymap(int y)
{
    static const char *const BL[NBK] = {"K", "S", "H", "P", "1", "2", "3", "4", "M", "C", "U"};
    int w, b, kw = 11, x0 = BAND_X + (BAND_W - 16 * kw - 1) / 2;
    for (w = 0; w < 16; w++) {
        int x = x0 + w * kw, lv = pl_leds[NBTN + WHITE_KEY[w]];
        g_rect(x, y, kw + 1, BAND_H, C_INK);
        if (lv == LED_ON) g_fill(x + 3, y + BAND_H - 8, kw - 5, 5, C_INK);
        else if (lv == LED_MID || lv == LED_BREATH) g_dither(x + 3, y + BAND_H - 8, kw - 5, 5);
    }
    for (b = 0; b < NBK; b++) {
        int k = BLACK_KEY[b], wl = 0, x, lv;
        for (w = 0; w < 16; w++) if (WHITE_KEY[w] < k) wl = w;
        x = x0 + (wl + 1) * kw - 4;
        lv = pl_leds[NBTN + k];
        g_fill(x, y, 9, 21, C_INK);
        if (lv == LED_ON) g_frame(x, y + 13, 9, 8, 1, C_PAPER);
        g_caps(BL[b], x + 2, y + 2, 2, C_PAPER);
    }
}

/* a knob, small: a ring with a pointer at the top and its number inside */
static void knob_icon(int cx, int cy, int n)
{
    char d[2] = {(char)('0' + n), 0};
    g_circle(cx, cy, 6, C_INK);
    g_fill(cx, cy - 6, 1, 3, C_INK);
    g_caps(d, cx - 1, cy - 2, 1, C_INK);
}

/* what the four knobs do on this page: 1 and 2 above, 3 and 4 below, as the knobs sit */
static void draw_knob_legend(int y)
{
    kslot_t k[4];
    char cap[48], lab[20];
    const char *hint;
    int i;
    knob_slots(k, cap, sizeof cap, &hint);
    for (i = 0; i < 4; i++) {
        int x = BAND_X + (i % 2) * 96, yy = y + 1 + (i / 2) * 17;
        knob_icon(x + 7, yy + 7, i + 1);
        if (k[i].empty) { g_fill(x + 18, yy + 7, 8, 1, C_INK); continue; }
        pl_strncpy(lab, k[i].label, sizeof lab);
        while (g_text_w(lab) > 74 && pl_strlen(lab) > 1) lab[pl_strlen(lab) - 1] = 0;
        g_text(lab, x + 17, yy, C_INK);
    }
}

static int nav_slot_of(int p) { int i; p = page_cell(p); for (i = 0; i < 16; i++) if (NAV_SLOT[i] == p) return i; return 15; }

static void draw_band_content(int kind, int y)
{
    char b[48], c[24];
    int i;
    switch (kind) {
    case BD_KNOB: case BD_STEP: {
        kslot_t k[4];
        char cap[48];
        const char *hint;
        knob_slots(k, cap, sizeof cap, &hint);
        if (kind == BD_KNOB && U.page == PG_LFO && (U.kb_last & 3) == 0) {   /* LFO target: the row of them, as pictures */
            int n = ui_lfo_sel(), t = S.lfo[n].tgt, o, cx = BAND_X + BAND_W / 2, nb[9], j, u;
            for (j = 0; j < 9; j++) nb[j] = -1;      /* the targets this LFO may have, four each side */
            nb[4] = t;
            for (j = 3, u = t - 1; j >= 0 && u >= 0; u--) if (lfo_tgt_shown(n, u)) nb[j--] = u;
            for (j = 5, u = t + 1; j < 9 && u < NLTGT; u++) if (lfo_tgt_shown(n, u)) nb[j++] = u;
            for (o = -4; o <= 4; o++) {
                int ix = cx - 8 + o * 21;
                u = nb[o + 4];
                if (u < 0) continue;
                if (o == 0) { g_fill(ix - 3, y, 22, 20, C_INK); g_icon(lfo_tgt_icon(u), 8, ix, y + 2, 2, C_PAPER); }
                else g_icon(lfo_tgt_icon(u), 8, ix, y + 2, 2, C_INK);
                if ((u >= LT_FX && o > -4 && nb[o + 3] >= 0 && nb[o + 3] < LT_FX) || (u >= LT_SYN && o > -4 && nb[o + 3] >= 0 && nb[o + 3] < LT_SYN)) g_fill(ix - 6, y + 1, 1, 18, C_INK);   /* where the effects begin */
            }
            g_caps(lfo_tgt_name(t), BAND_X, y + 24, 2, C_INK);
            g_caps_r(t == LT_OFF ? "" : t >= LT_SYN ? "SYNTH" : t >= LT_FX ? "PUNCH-IN" : "NOTES", BAND_X + BAND_W, y + 26, 1, C_INK);
            break;
        }
        if (kind == BD_KNOB) {                         /* the knob you turn: its name, its value, a bar */
            kslot_t *q = &k[U.kb_last & 3];
            int sc = g_caps_w(q->value, 3) <= BAND_W - 8 - g_text_w(q->label) ? 3 : 2;
            g_text(q->label, BAND_X, y + 1, C_INK);
            if (U.page == PG_STEP && (U.kb_last & 3) == 3 && q->frac < 0) g_text("hold OCT+", BAND_X, y + 14, C_INK);   /* FILL: how to make one */
            g_caps_r(q->value, BAND_X + BAND_W, y + 3, sc, C_INK);
            g_fill(BAND_X, y + 29, BAND_W, 1, C_INK);
            if (q->bi) {
                int mid = BAND_X + BAND_W / 2, bw = (int)(U.kb_x[U.kb_last & 3] * (BAND_W / 2));
                g_fill(mid, y + 24, 1, 7, C_INK);
                if (bw > 0) g_fill(mid, y + 25, bw, 4, C_INK); else if (bw < 0) g_fill(mid + bw, y + 25, -bw, 4, C_INK);
            } else {
                int bw = (int)(pl_clampf(U.kb_x[U.kb_last & 3], 0, 1) * BAND_W + 0.5f);
                if (bw > 0) g_fill(BAND_X, y + 25, bw, 4, C_INK);
            }
        } else {                                       /* a step held: the four knobs, two by two, as they sit */
            for (i = 0; i < 4; i++) {
                int x = BAND_X + (i % 2) * 97, yy = y + 2 + (i / 2) * 16, vw;
                if (k[i].empty) continue;
                pl_strncpy(b, k[i].value, sizeof b);
                vw = g_text_w(b);
                pl_strncpy(c, k[i].label, sizeof c);
                while (g_text_w(c) + vw + 6 > 91 && pl_strlen(c) > 1) c[pl_strlen(c) - 1] = 0;
                g_text(c, x, yy, C_INK);
                g_text_r(b, x + 91, yy, C_INK);
            }
            g_fill(BAND_X + 94, y + 3, 1, BAND_H - 6, C_INK);
        }
        break;
    }
    case BD_KEY: {                                     /* a black key: what it does */
        int bk = U.bk_last, t = Q.cur, snd = CH[Q.cur].last.snd & 3;
        if (bk >= BK_K && bk <= BK_P) { t = bk; snd = CH[t].last.snd & 3; g_fmt(c, sizeof c, "Track %c", TRK[t]); }
        else if (bk >= BK_S1 && bk <= BK_S4) { snd = bk - BK_S1; g_fmt(c, sizeof c, "Sound %c%d", TRK[t], snd + 1); }
        else if (bk == BK_MUTE) g_fmt(c, sizeof c, "Mute %c", TRK[t]);
        else if (bk == BK_CLEAR) g_fmt(c, sizeof c, "Clear %c", TRK[t]);
        else pl_strncpy(c, "Undo", sizeof c);
        g_text(c, BAND_X, y + 1, C_INK);
        if (bk == BK_MUTE) pl_strncpy(b, CH[t].mute ? "MUTED" : "PLAYS", sizeof b);
        else if (bk == BK_CLEAR) pl_strncpy(b, "HOLD", sizeof b);
        else if (bk == BK_UNDO) pl_strncpy(b, "HOLD: REDO", sizeof b);
        else { lab_browse_name(t, snd, b, sizeof b); upcase(b); }
        g_caps(b, BAND_X, y + 17, g_caps_w(b, 3) <= BAND_W ? 3 : 2, C_INK);
        break;
    }
    case BD_FX: {                                      /* FX held: what it does, and how many run */
        int n = 0;
        for (i = 0; i < 16; i++) n += Q.fx_live[i] != 0;
        g_caps("PUNCH-IN", BAND_X, y + 3, 3, C_INK);
        g_text(ui_rec_armed() ? "Recording the effects" : "Hold white keys", BAND_X, y + 19, C_INK);
        if (n) { g_itoa(n, c); g_caps_r(c, BAND_X + BAND_W, y + 3, 3, C_INK); g_text_r("on", BAND_X + BAND_W, y + 19, C_INK); }
        break;
    }
    case BD_TOAST:
        pl_strncpy(b, U.toast, sizeof b);
        first_up(b);
        g_fill(BAND_X, y, BAND_W, BAND_H, C_INK);
        g_text(b, BAND_X + 6, y + (BAND_H - 14) / 2, C_PAPER);
        break;
    case BD_PAGE:                                      /* a page just came: what its four knobs do */
        draw_knob_legend(y);
        break;
    default:
        if (U.page == PG_MIX) {                        /* MIX at rest: how hard the audio works, any dropouts */
            uint32_t late, fl;
            plat_audio_stats(&late, &fl);
            if (tracks_held() >= 0) {                  /* a track held: whose knobs these are, how to get back */
                g_fmt(b, sizeof b, "Track %c", TRK[tracks_held()]);
                g_text(b, BAND_X, y + 2, C_INK);
                g_text("let go: the sum again", BAND_X, y + 18, C_INK);
                break;
            }
            g_text(U.load_txt[0] ? U.load_txt : "DSP", BAND_X, y + 2, C_INK);
            if (U.batt <= 4) draw_batt(160, y + 4, U.batt);
            if (late || fl) g_fmt(b, sizeof b, "Dropouts %d (flash %d)", (int)late, (int)fl);
            else pl_strncpy(b, "hold K S H P: its mix", sizeof b);
            g_text(b, BAND_X, y + 18, C_INK);
        } else if (U.page == PG_LFO) {                 /* LFO at rest: whose LFO the knobs set, how to change it */
            int g = ui_lfo_grp();
            if (g) g_fmt(b, sizeof b, "LFO %d of %c", ui_lfo_row() + 1, TRK[g - 1]);
            else g_fmt(b, sizeof b, "LFO %d of all tracks", ui_lfo_row() + 1);
            g_text(b, BAND_X, y + 2, C_INK);
            if (lfo_aimed(LFO_N(g, ui_lfo_row()))) pl_strncpy(b, "hold MUTE + 1-4: pause it", sizeof b);
            else pl_strncpy(b, g && tracks_held() < 0 ? "1-4: row, tap again: all" : "1-4: row, K S H P: track", sizeof b);
            g_text(b, BAND_X, y + 18, C_INK);
        } else if (U.page == PG_TRACK) {               /* TRACKS at rest: what the knobs do; a track held: its clock */
            int h = tracks_held();
            if (h >= 0) {
                const track_t *t = &S.pat[Q.cur_slot].t[h];
                g_fmt(b, sizeof b, "%c clock: 1/%d", TRK[h], trk_note(t));
                g_text(b, BAND_X, y + 2, C_INK);
                g_text("turn: x2 x1 /2 /4", BAND_X, y + 18, C_INK);
                pl_strncpy(c, clk_tag(t), sizeof c); upcase(c);
                g_caps_r(c, BAND_X + BAND_W, y + 3, 3, C_INK);
            } else {
                g_text("Knobs: length K S H P", BAND_X, y + 2, C_INK);
                g_text("hold K S H P: its clock", BAND_X, y + 18, C_INK);
            }
        } else if (U.page == PG_SETUP) {               /* SETUP at rest: who made it */
            if (SET.usb_only >= 3) {                   /* GRID: what the port sees, all the time */
                g_fmt(b, sizeof b, "%s: %s", plat_grid_model() == 4 ? "Grid" : "Launchpad", plat_grid_detail());
                g_text(b, BAND_X, y + 2, C_INK);
                g_text(plat_grid_why()[0] ? plat_grid_why() : plat_grid_model() == 3 ? grid_pad_line()
                       : plat_grid_model() == 4 ? (plat_grid_cols() >= 16 ? "right half: morph, play, rec" : "play, rec: FM-1 keys")
                       : plat_grid_state() != 2 ? "needs a powered hub"
                       : plat_grid_detail()[0] == 'p' ? "unknown: may not work" : "connected", BAND_X, y + 18, C_INK);
            } else {
                g_text("PlayLoop by Perplex On", BAND_X, y + 2, C_INK);
                g_text("GLO again: MIDI", BAND_X, y + 18, C_INK);
            }
        } else if (U.page == PG_MIDI) {                /* MIDI at rest: where it comes in; map and notes in on one channel */
            int same = SET.map_ch && SET.map_ch == SET.notes_ch;
            if (same) g_fmt(b, sizeof b, "Map and notes in: ch %d", SET.map_ch);
            else pl_strncpy(b, "In: MIDI IN jack or USB", sizeof b);
            g_text(b, BAND_X, y + 2, C_INK);
            g_text(same ? "the map wins, no notes in" : "Out: USB", BAND_X, y + 18, C_INK);
        } else if (U.page == PG_FX) {                  /* PUNCH-IN at rest: how to change what is on the keys (2.8) */
            g_text("Hold a key, turn PRESETS:", BAND_X, y + 2, C_INK);
            g_text("another effect on it", BAND_X, y + 18, C_INK);
        } else if (U.page == PG_VERB) {                /* REVERB at rest */
            g_text(mix_verb() ? "Per track: Mix, K S H P held" : "KNOB 1: room or space", BAND_X, y + 2, C_INK);
            g_text("hold CLEAR: as built in", BAND_X, y + 18, C_INK);
        } else if (U.page == PG_COLOR) {               /* COLORS at rest */
            g_text(SET.palette != PL_OWN ? "Turn a knob: your colors" : own_too_close() ? (own_too_close() == 2 ? "Too close: text is white" : "Too close: text is black")
                   : "Your own two colors", BAND_X, y + 2, C_INK);
            g_text("hold CLEAR: start again", BAND_X, y + 18, C_INK);
        } else draw_keymap(y);                         /* at rest: the keyboard and what its keys do */
    }
}

static void draw_band(int kind)
{
    static int last = -1;
    static uint32_t t0;
    int off = 0;
    if (kind != last) { last = kind; t0 = now_ms; }
    {   /* new content slides up into the band, eased out */
        float t = pl_u2f(now_ms - t0) / (float)BAND_MS;
        if (t < 1.0f) { float e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); off = (int)((1.0f - e) * BAND_H + 0.5f); }
    }
    g_clip(BAND_X, BAND_Y, BAND_W, BAND_H);
    if (kind >= 100) {                                 /* the page map's pick */
        int t = NAV_SLOT[U.nav_sel & 15], twice = 0, yy = BAND_Y + off;
        const char *btn = t >= 0 ? page_button(t, &twice) : t == NAV_TEMPO ? "SELECT" : "OCT- +";
        char b[24];
        g_caps(t >= 0 ? page_name(t) : t == NAV_TEMPO ? "TEMPO" : "HELP", BAND_X, yy + 3, 3, C_INK);
        if (twice == 2) g_fmt(b, sizeof b, "%s X2", btn); else pl_strncpy(b, btn, sizeof b);
        g_caps_r(b, BAND_X + BAND_W, yy + 5, 2, C_INK);
        g_text(nav_info(U.nav_sel), BAND_X, yy + 19, C_INK);
    } else draw_band_content(kind, BAND_Y + off);
    g_noclip();
}

/* ---- the page map (HOME held): every page in a cell, the one you are on inverted; SELECT picks,
 * letting go of HOME goes there (a white key: at once) */
static void draw_nav(void)
{
    static const char *const SHORT[NPAGES] = {"STEP", "TRACKS", "PITCH", "GROOVE", "SOUND", "SYNTH", "RANDOM", "FX",
                                              "MIX", "PATTERN", "SONG", "LIBRARY", "SETUP", "LFO", "MIDI", "COLORS", "REVERB"};
    char b[12];
    int i;
    for (i = 0; i < 16; i++) {
        int x, y, p = NAV_SLOT[i], here = p == page_cell(U.page), fg = here ? C_PAPER : C_INK;
        cell_xy(i, &x, &y);
        if (p == NAV_EMPTY) continue;
        if (here) g_fill(x, y, CW, CHT, C_INK); else g_rect(x, y, CW, CHT, C_INK);
        if (p >= 0) {
            g_icon(ICONS[p], 12, x + CW / 2 - 12, y + 5, 2, fg);
            g_caps_c(SHORT[p], x + CW / 2, y + CHT - 10, 1, fg);
        } else if (p == NAV_TEMPO) {
            g_itoa(shown_bpm(), b);
            g_caps_c(b, x + CW / 2, y + 9, 3, fg);
            g_caps_c("TEMPO", x + CW / 2, y + CHT - 10, 1, fg);
        } else {
            g_caps_c("?", x + CW / 2, y + 6, 5, fg);
            g_caps_c("HELP", x + CW / 2, y + CHT - 10, 1, fg);
        }
    }
    cursor_brackets(U.nav_sel & 15, 3);
}

/* ------------------------------------------------------------ the frame */

void ui_draw(void)
{
    fx_clocks_run();
#ifdef PL_LINK
#define SYNC_INFO "Midi In, PO, Link"
#else
#define SYNC_INFO "Midi In, PO, Volca"
#endif
    static const char *const SETUP_INFO[4] = {"Screen colours", "Stems, grid or drum pads", "Key lights", SYNC_INFO};
    static const char *const MIDI_INFO[4] = {"Drum pads play K S H P", "Each hit over USB", "Remote control", ""};
    char t[24];
    g_noclip();
    pl_wheel = 0;
    if (U.help) { draw_help(); return; }
    g_clear(C_PAPER);
    zone_on = 1;
    if (U.nav) {
        g_cw = 55;
        draw_top("ALL PAGES", 0);
        draw_nav();
        draw_band(100 + U.nav_sel);
        g_fill(RAIL_X, BAND_Y, RAIL_W, BAND_H, C_INK);      /* the corner: the way out */
        g_caps_c("LET", RAIL_X + RAIL_W / 2, BAND_Y + 5, 1, C_PAPER);
        g_caps_c("GO", RAIL_X + RAIL_W / 2, BAND_Y + 13, 2, C_PAPER);
        draw_overlay();
        return;
    }
    g_cw = rail_page() ? 44 : 55;
    page_title(t, sizeof t);
    draw_top(t, 1);
    switch (U.page) {
    case PG_FX: draw_fx_grid(); break;
    case PG_MIX: {                                    /* the sum; a track key held: that track (its tab lit) */
        static const char *const TRK_INFO[4] = {"Track volume", "Left or right", "Its own saturation", "Its reverb send"};
        const char *mix_info[4] = {"Master level", "Glue and punch", "Warm saturation", "Stereo room"};
        int sv = mix_verb();
        mix_info[3] = sv > 0 ? "Stereo room" : sv < 0 ? "Wide endless space" : "Right room, left space";
        draw_knob_rows(tracks_held() >= 0 ? TRK_INFO : mix_info, 1);
        break;
    }
    case PG_SETUP: draw_knob_rows(SETUP_INFO, 0); break;
    case PG_MIDI: draw_knob_rows(MIDI_INFO, 0); break;
    case PG_COLOR: draw_colours(); break;
    case PG_VERB: {
        static const char *const VERB_INFO[4] = {"Right room, left space", "Until the wash begins", "Keeps the bass out", "Left dark, right bright"};
        draw_knob_rows(VERB_INFO, 0);
        break;
    }
    case PG_LFO: draw_lfo(); break;
    case PG_SYNTH: draw_synth(); break;
    case PG_PATTERN: case PG_SONG: case PG_LIB: draw_slots(); break;
    case PG_TRACK: draw_tracks(); break;
    default: if (ui_fx_held()) draw_fx_grid(); else if (ui_keys()) draw_keys(); else draw_steps();
    }
    if (rail_page()) draw_rail();
    draw_band(band_kind());
    draw_corner();
    {   int i, any = 0; for (i = 0; i < NFX; i++) any |= Q.fx_live[i]; if (any) { draw_fx_layer(); pl_wheel = 0; } }
    draw_overlay();
    if (hdr_kind() || U.overlay == OV_ASK || U.hold_kind == 1) pl_wheel = 0;   /* (something lies over it) */
}
