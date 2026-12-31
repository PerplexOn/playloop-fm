/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the FM-1 interface. PlayLoop's d-pad, A, B and crank become the FM-1's controls:
 *   16 white keys     the 16 steps of the selected track (tap: note on / off; hold + knob: edit)
 *   black keys        K S H P (select, audition, live record), sounds 1-4, MUTE, CLEAR, UNDO
 *   KNOB 1-4          the four values of the page
 *   page buttons      HOME step, SCL pitch, LFO groove (again: track), ENV sound, EDIT synth, ARP random,
 *                     FX punch-in, GLO mix / setup, SEQ patterns / song, SAVE library
 *   FX held + keys    the 16 punch-in effects, from any page
 *   SELECT            tempo         ALGORITHM   morph (the crank)      PRESETS   the sound
 *   OCT- / OCT+       previous / next page; both together: help; both held 5 s: update mode */
#include "pl_ui.h"
#include "pl_platform.h"
#include "pl_gfx.h"
#include "pl_port.h"

ui_t U;
uint8_t pl_leds[NLEDS];
uint32_t frame, now_ms;

const uint8_t WHITE_KEY[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
const uint8_t BLACK_KEY[NBK] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};

static pl_input_t prev;
static uint32_t key_at[NKEYS], btn_at[NBTN];
static uint8_t key_used[NKEYS], key_had[NKEYS], btn_used[NBTN];
static uint8_t set_unsaved PL_POOL;                    /* a setting changed, not in flash yet */
#ifdef PL_LINK
void plat_save_user_later(void) { set_unsaved = 1; }   /* (the Wi-Fi's record: saved as a setting is, stopped and idle) */
#endif
static float algo_v PL_POOL;                           /* ALGORITHM on an effect: 0 off, up to 1 (2.6) */
float ui_algo_v(void) { return algo_v; }
static void kit_ask_all(int src);
static void keys_octave(int d);
static uint8_t scl_was PL_POOL;                          /* SCL went down on PITCH already */
static int8_t keys_on PL_POOL, keys_oct PL_POOL, keys_last PL_POOL;   /* the keyboard (see keys_toggle_to) */
static int white_of[NKEYS], black_of[NKEYS];     /* note key -> white index / black index, -1 */
static uint32_t both_at;                         /* OCT- and OCT+ both down since */
static int rec;                                  /* REC armed */
static int stepin(void);
static void sin_move(int d);
static void sin_put(int ch);
static void rec_toggle(void);
static uint32_t undo_at;

#define NAV_HOLD_MS 400u
#define HOLD_MS 600u
#define TAP_MS 450u

static const char *const PAGE_NAMES[NPAGES] = {
    "STEP", "TRACKS", "PITCH", "GROOVE", "SOUND", "SYNTH", "RANDOM", "PUNCH-IN", "MIX", "PATTERNS", "SONG",
    "LIBRARY", "SETUP", "LFO", "MIDI", "COLORS", "REVERB"};
int page_cell(int p) { return p == PG_VERB ? PG_FX : p == PG_MIDI || p == PG_COLOR ? PG_SETUP : p; }   /* its cell in the page map */
const char *page_name(int p) { return PAGE_NAMES[pl_clampi(p, 0, NPAGES - 1)]; }

/* the page map, as on the Playdate: rows of step pages, sound pages, the mix and setup, the arrangement */
const int8_t NAV_SLOT[16] = {
    PG_STEP, PG_TRACK, PG_PITCH, PG_GROOVE,
    PG_SOUND, PG_SYNTH, PG_RANDOM, PG_LFO,
    PG_FX, PG_MIX, NAV_TEMPO, PG_SETUP,
    NAV_HELP, PG_PATTERN, PG_SONG, PG_LIB,
};

const char *nav_info(int slot)
{
    switch (NAV_SLOT[slot & 15]) {
    case PG_STEP: return "Level, ratchet, chance";
    case PG_PITCH: return "The note of each step";
    case PG_GROOVE: return "Swing delay and pan";
    case PG_TRACK: return "All tracks, lengths";
    case PG_SOUND: return "Pick and roll sounds";
    case PG_SYNTH: return "Shape the sounds";
    case PG_RANDOM: return "Roll grooves and kits";
    case PG_FX: return "Hold effects; reverb";
    case PG_MIX: return "Level, comp, drive, verb; hold K S H P: the track";
    case NAV_TEMPO: return "Tempo and swing";
    case PG_SETUP: return "Colors, USB, sync, MIDI";
    case NAV_HELP: return "How it all works";
    case PG_PATTERN: return "16 patterns, copy";
    case PG_SONG: return "Chain patterns";
    case PG_LIB: return "Save and load songs";
    case PG_LFO: return "Waves on tracks, effects";
    default: return "";
    }
}

/* the buttons with two jobs: a pair of pages, or a second press that does something on its page */
const char *page_button(int p, int *twice)
{
    *twice = 0;
    switch (p) {
    case PG_STEP: *twice = 2; return "HOME";
    case PG_PITCH: return "SEL";
    case PG_GROOVE: *twice = 2; return "LFO";
    case PG_LFO: *twice = 2; return "LFO";
    case PG_TRACK: *twice = 2; return "HOME";
    case PG_SOUND: *twice = 1; return "ENV";
    case PG_SYNTH: *twice = 1; return "EDIT";
    case PG_RANDOM: *twice = 1; return "ARP";
    case PG_FX: case PG_VERB: *twice = 2; return "FX";
    case PG_MIX: *twice = 2; return "GLO";
    case PG_SETUP: *twice = 2; return "GLO";
    case PG_MIDI: *twice = 2; return "GLO";
    case PG_COLOR: *twice = 2; return "GLO";
    case PG_PATTERN: *twice = 2; return "SEQ";
    case PG_SONG: *twice = 2; return "SEQ";
    case PG_LIB: *twice = 1; return "SAVE";
    default: return "";
    }
}

const char *page_again(int p)
{
    switch (p) {
    case PG_TRACK: return "HOME again: Steps";
    case PG_SOUND: return "ENV: dice, hold: kit";
    case PG_SYNTH: return "EDIT again: next row";
    case PG_RANDOM: return "ARP again: roll";
    case PG_FX: return "FX again: Reverb";
    case PG_VERB: return "FX again: Punch-in";
    case PG_MIX: return "GLO again: Setup";
    case PG_SETUP: return "GLO again: MIDI";
    case PG_MIDI: return "GLO again: Colors";
    case PG_COLOR: return "GLO again: Mix";
    case PG_PATTERN: return "SEQ again: Song";
    case PG_SONG: return "SEQ again: Patterns, hold: fill";
    case PG_LIB: return "SAVE again: save";
    case PG_STEP: return "HOME again: Tracks";
    case PG_GROOVE: return "LFO again: LFO";
    case PG_LFO: return "LFO again: Groove";
    default: return "";
    }
}

static void go_page(int p);

static void nav_go(int slot)
{
    int t = NAV_SLOT[slot & 15];
    U.nav = 0;
    U.full_redraw = 1;
    if (t == NAV_TEMPO) { U.overlay = OV_TEMPO; U.overlay_until = now_ms + 2500u; }
    else if (t == NAV_HELP) U.help = 1;
    else if (t >= 0) go_page(t);
}

/* a critically damped spring (implicit, stable at any frame time): x chases target, v is its speed */
void ui_spring(float *x, float *v, float target, float omega, float dt)
{
    float f = 1.0f + 2.0f * dt * omega, oo = omega * omega, hoo = dt * oo, det = 1.0f / (f + dt * hoo);
    float nx = (f * *x + dt * *v + dt * hoo * target) * det;
    *v = (*v + hoo * (target - *x)) * det;
    *x = nx;
}

/* a meter: jumps up to a new peak, falls smoothly (about 12 dB a second); a peak tick holds 0.7 s */
void ui_meter_feed(int r, float level)
{
    float *d = &U.meter_disp[r], fall = 1.0f - 3.0f * U.dt;
    if (fall < 0.0f) fall = 0.0f;
    *d = level > *d * fall ? level : *d * fall;
    if (*d >= U.meter_pk[r]) { U.meter_pk[r] = *d; U.meter_pk_t[r] = now_ms; }
    else if (now_ms - U.meter_pk_t[r] > 700u) {
        U.meter_pk[r] -= 0.8f * U.dt;
        if (U.meter_pk[r] < *d) U.meter_pk[r] = *d;
    }
}

void toast(const char *msg)
{
    pl_strncpy(U.toast, msg, sizeof U.toast);
    U.toast_at = now_ms;
    U.toast_on = 1;
}

void ui_mark_dirty(void)
{
    U.dirty = 1;
    U.last_edit = now_ms;
}

static int is_step_page(int p)
{
    return p == PG_STEP || p == PG_PITCH || p == PG_GROOVE || p == PG_TRACK || p == PG_SOUND || p == PG_SYNTH || p == PG_RANDOM ||
           p == PG_MIX || p == PG_SETUP || p == PG_MIDI || p == PG_COLOR || p == PG_VERB;
}

void ui_init(void)
{
    int k;
    pl_memset(&U, 0, sizeof U);
    for (k = 0; k < NKEYS; k++) white_of[k] = black_of[k] = -1;
    for (k = 0; k < 16; k++) white_of[WHITE_KEY[k]] = k;
    for (k = 0; k < NBK; k++) black_of[BLACK_KEY[k]] = k;
    for (k = 0; k < STEPS; k++) U.pop[k] = U.ghost[k] = 99;
    U.page = PG_STEP;
    U.sel_slot = 0;
    U.full_redraw = 1;
}

static int8_t lfo_pick PL_POOL;                      /* LFO: the tab, 0 all tracks, 1..4 the track picked */
static int8_t lfo_row[NLFOG] PL_POOL;                /* LFO: each tab's row the knobs set (2.2: 4 a tab) */
int ui_lfo_pick(void) { return lfo_pick; }
int ui_lfo_grp(void) { int h = tracks_held(); return h >= 0 ? h + 1 : lfo_pick; }   /* (a track key held: that one) */
int ui_lfo_row(void) { return lfo_row[ui_lfo_grp()] & (NLFOS - 1); }
int ui_lfo_sel(void) { return LFO_N(ui_lfo_grp(), ui_lfo_row()); }

static void go_page(int p)
{
    if (p == U.page) return;
    if (p != PG_PITCH) keys_on = 0;                   /* the keyboard belongs to PITCH */
    U.hdr_focus_t = now_ms;                           /* a cut; the header shows the new page's name, big, the pip glides */
    U.page = p;
    U.full_redraw = 1;
    if (p == PG_LFO) lfo_pick = 0;                    /* LFO: all tracks, until K S H P picks one */
    if (p == PG_LIB) {                                 /* the open song, else the first free slot */
        int k, bpm, pats;
        U.lib_sel = SET.lib_open ? SET.lib_open - 1 : 0;
        if (!SET.lib_open)
            for (k = 0; k < 16; k++) if (!plat_slot_info(k + 1, &bpm, &pats)) { U.lib_sel = k; break; }
    }
}

/* ------------------------------------------------------------ step editing */

static step_t *cur_steps(void) { return S.pat[Q.cur_slot].t[Q.cur].s; }

/* the steps the knobs edit: held ones, else the cursor's; none = the next note */
static int edit_targets(step_t **out)
{
    step_t *s = cur_steps();
    int n = 0, i;
    if (U.held_steps) {
        for (i = 0; i < STEPS; i++)
            if (((U.held_steps >> i) & 1u) && s[i].on) out[n++] = &s[i];
        return n;
    }
    if (s[U.cursor].on) out[n++] = &s[U.cursor];
    return n;
}

static void edit_steps(int knob, int d)
{
    step_t *t[STEPS], *last = &CH[Q.cur].last;
    int n = edit_targets(t), i, changed = 0;
    if (U.page == PG_GROOVE && knob == 3) {          /* swing: the whole groove (song-wide) */
        S.swing = (uint8_t)pl_clampi(S.swing + d, 50, 75);
        ui_mark_dirty();
        return;
    }
    if (n) undo_touch(U_TRACK, Q.cur_slot, Q.cur);
    for (i = -1; i < n; i++) {                       /* -1: the next note follows the edit */
        step_t *st = i < 0 ? last : t[i];
        step_t before = *st;
        if (i < 0 && n) continue;
        switch (U.page) {
        case PG_PITCH:
            if (knob == 0) st->pit = (int8_t)pl_clampi(st->pit + d, PIT_LO, PIT_HI);
            else if (knob == 1) {                    /* an octave, only while the note stays whole (2.5.3, #8:
                                                      * clamped at the top, C turned into D# and stayed) */
                int c = d > 0 ? d : -d, o = d > 0 ? 12 : -12;
                while (c-- > 0 && st->pit + o >= PIT_LO && st->pit + o <= PIT_HI) st->pit = (int8_t)(st->pit + o);
            }
            else if (knob == 2) st->bnd = (int8_t)pl_clampi(st->bnd + d, -8, 8);
            else st->bln = (int8_t)pl_clampi(st->bln + d, 1, 12);
            break;
        case PG_GROOVE:
            if (knob == 0) st->dly = (int8_t)pl_clampi(st->dly + d, 0, 7);
            else if (knob == 1) st->pan = (int8_t)pl_clampi(st->pan + d, -4, 4);
            else st->len = (int8_t)pl_clampi(st->len + d, 1, 12);
            break;
        default:                                     /* STEP: how the hit comes */
            if (knob == 0) st->vol = (int8_t)pl_clampi(st->vol + d, 1, 8);
            else if (knob == 1) {                    /* ratchet: 1 2 3 4 6 */
                int r = 0;
                while (r < 4 && RATCHETS[r] != st->rat) r++;
                st->rat = RATCHETS[pl_clampi(r + (d > 0 ? 1 : -1), 0, 4)];
            }
            else if (knob == 2) st->prob = (int8_t)pl_clampi(st->prob + d * 10, 10, 100);
            else when_set(st, when_get(st) + (d > 0 ? 1 : -1));   /* (2.9: left of always: FILL, NO FILL) */
        }
        if (pl_memcmp(&before, st, sizeof before)) changed = 1;
    }
    if (n) {
        *last = *t[n - 1];                           /* new notes take what was just set */
        for (i = 0; i < NKEYS; i++)
            if (white_of[i] >= 0 && ((U.held_steps >> white_of[i]) & 1u)) key_used[i] = 1;
    }
    if (changed) {
        ui_mark_dirty();
        if (!Q.playing) seq_trigger(Q.cur, n ? t[n - 1] : last, eng_now(), 1.0f);
    }
}

/* ------------------------------------------------------------ the knobs */

static int snd_cur(void) { return CH[Q.cur].last.snd & 3; }

/* one click of KNOB 4 on an effect: a 24th of the way; PITCH a semitone (2.5.3, #7: it went in whole tones) */
static float fx_click(int key) { int k = fx_of(key); return k == FX_PITCH || k == FX_CLIMB ? 1.0f / (FXDEF[k].hi - FXDEF[k].lo) : 1.0f / 24.0f; }

static int fx_any_live(void) { int i; for (i = 0; i < NFX; i++) if (Q.fx_live[i]) return 1; return 0; }

/* a finger on the mirrored screen went up (down: negative) by px pixels: with a punch-in held, its amount, half
 * the screen for the whole way */
void ui_touch_bend(int px)
{
    if (!fx_any_live() || Q.focus_fx < 0) return;
    fx_bend(Q.focus_fx, (float)px / 120.0f);
    ui_mark_dirty();
}

/* ---- the colours (2.6.2: the player's own two beside the palettes) */
const uint8_t OWN_DEF[2][3] = {{54, 16, 5}, {28, 9, 19}};        /* deep violet on mint */
static uint8_t own_i PL_POOL;            /* what the COLORS page turns: 0 the text, 1 the back */
static uint8_t own_grab PL_POOL;         /* the viewer's finger: 1 on the wheel, 2..4 on a knob's card, 5 elsewhere, 0 none */
int own_sel(void) { return own_i; }

static uint16_t own565(int i) { const uint8_t *o = SET.own[i]; return pl_hsv565((float)o[0] / 12.0f, (float)o[1] * 0.05f, (float)o[2] * 0.05f); }
static float lum565(uint16_t c)          /* how bright a colour looks, 0..1 (WCAG's weights, a square for its curve) */
{
    float r = (float)(c >> 11) / 31.0f, g = (float)((c >> 5) & 63) / 63.0f, b = (float)(c & 31) / 31.0f;
    return 0.2126f * r * r + 0.7152f * g * g + 0.0722f * b * b;
}
static int own_pair(uint16_t *ink, uint16_t *paper)
{
    float a, b, k;
    *ink = own565(0); *paper = own565(1);
    a = lum565(*ink); b = lum565(*paper);
    k = a > b ? (a + 0.05f) / (b + 0.05f) : (b + 0.05f) / (a + 0.05f);
    if (k >= 2.5f) return 0;
    *ink = b > 0.18f ? 0x0000u : 0xFFFFu;   /* too close to read (nobody could turn it back): black or white instead */
    return *ink ? 2 : 1;
}
int own_too_close(void) { uint16_t a, b; return own_pair(&a, &b); }
void colours_apply(void)
{
    uint16_t ink, paper;
    if (SET.palette == PL_OWN) (void)own_pair(&ink, &paper);
    else {
        const uint16_t *p = PL_PALETTES[SET.palette % PL_NPAL];
        ink = p[SET.invert ? 1 : 0]; paper = p[SET.invert ? 0 : 1];
    }
    plat_set_colours(ink, paper);
}
static void own_changed(void)
{
    SET.palette = PL_OWN; SET.invert = 0;
    colours_apply();
    set_unsaved = 1;
    U.full_redraw = 1;
}
/* the viewer's finger on the COLORS page: the wheel (hue and saturation, it follows), the two chips under it, the
 * knobs' cards (a slide sets the value) */
void ui_touch_at(int n, int x, int y)
{
    int dx = x - WHEEL_X, dy = y - WHEEL_Y, d2 = dx * dx + dy * dy, i;
    uint8_t *o = SET.own[own_i];
    if (!n || U.page != PG_COLOR || U.nav || U.help) { own_grab = 0; return; }
    if (!own_grab) {
        own_grab = 5;
        if (d2 < WHEEL_R * WHEEL_R) own_grab = 1;
        else if (x >= OWN_CX && y >= OWN_CY(0) && y < OWN_CY(4)) {
            own_grab = (uint8_t)(1 + (y - OWN_CY(0)) / OWN_CH);
            if (own_grab == 1) { own_grab = 5; own_i ^= 1; own_changed(); return; }
        } else if (y >= OWN_CHIPY && y < OWN_CHIPY + 40 && x < OWN_CX) { own_i = x >= WHEEL_X; own_changed(); return; }
    }
    if (own_grab == 1) {
        i = (int)(pl_wheel_len(dx, dy) * 20.0f / (float)(WHEEL_R - 6) + 0.5f);
        if (i > 0) o[0] = (uint8_t)((int)(pl_wheel_hue(dx, dy) * 12.0f + 0.5f) % 72);
        o[1] = (uint8_t)pl_clampi(i, 0, 20);
    } else if (own_grab >= 2 && own_grab <= 4) {
        int top = own_grab == 2 ? 71 : 20;
        o[own_grab - 2] = (uint8_t)pl_clampi(((x - OWN_CX - 4) * top + 41) / 82, 0, top);
    } else return;
    own_changed();
}

static void knob(int k, int d)
{
    if (k == 3 && U.overlay == OV_TEMPO && !fx_any_live()) {   /* the tempo card open: KNOB 4 is swing (2.5.4, #13) */
        S.swing = (uint8_t)pl_clampi((S.swing < 50 ? 50 : S.swing) + d, 50, 75);
        U.overlay_until = now_ms + 1400u;
        ui_mark_dirty();
        return;
    }
    if (k == 3 && fx_any_live() && Q.focus_fx >= 0) {   /* an effect held: KNOB 4 is its amount, on every page */
        fx_bend(Q.focus_fx, (float)d * fx_click(Q.focus_fx));
        ui_mark_dirty();
        return;
    }
    if (ui_keys() && k < 2) {                        /* the keyboard: KNOB 1 the track, KNOB 2 the octave */
        if (k == 0) { Q.cur = (uint8_t)pl_clampi(Q.cur + (d > 0 ? 1 : -1), 0, NTRK - 1); U.full_redraw = 1; }
        else if (stepin()) sin_move(d);             /* step input: KNOB 2 the write position */
        else keys_octave(d > 0 ? 1 : -1);
        return;
    }
    switch (U.page) {
    case PG_STEP: case PG_PITCH: case PG_GROOVE:
        edit_steps(k, d);
        break;
    case PG_TRACK: {                                 /* TRACKS: KNOB n = track n's length; its pad held: its speed */
        static const uint8_t DIVS[4] = {DIV_32, 1, 2, 4};
        int h = tracks_held(), r = h >= 0 ? h : k;
        track_t *tr = &S.pat[Q.cur_slot].t[r];
        undo_touch(U_TRACK, Q.cur_slot, r);
        if (h >= 0) {
            int idx = tr->div == DIV_32 ? 0 : tr->div == 4 ? 3 : tr->div == 2 ? 2 : 1;
            tr->div = DIVS[pl_clampi(idx + (d > 0 ? 1 : -1), 0, 3)];
            key_used[BLACK_KEY[BK_K + h]] = 1;
        } else tr->len = (uint8_t)pl_clampi(tr->len + d, 1, STEPS);
        ui_mark_dirty();
        break;
    }
    case PG_SOUND:
        undo_touch(U_SOUND, Q.cur, snd_cur());
        shape_adjust(Q.cur, snd_cur(), k, d);
        ui_mark_dirty();
        break;
    case PG_SYNTH: {
        int p = lab_col(Q.cur, snd_cur(), U.sub, k);
        if (p == 255) break;
        undo_touch(U_SOUND, Q.cur, snd_cur());
        lab_set(Q.cur, snd_cur(), p, d);
        ui_mark_dirty();
        break;
    }
    case PG_RANDOM:
        if (k == 0) SET.rnd_style = (uint8_t)pl_clampi(SET.rnd_style + d, 0, NSTYLES - 1);
        else if (k == 1) SET.rnd_density = (uint8_t)pl_clampi(SET.rnd_density + d, 1, 8);
        else if (k == 2) {                            /* evolve: 0 off .. 100, in fives */
            int was = Q.ev_amt;
            Q.ev_amt = pl_clampi(Q.ev_amt + d * 5, 0, 100);
            if (!Q.ev_amt) { pl_memset(Q.ev, 0, sizeof Q.ev); Q.ev_fill = 0; }
            if (!was && Q.ev_amt) { Q.ev_slot = Q.cur_slot; if (!Q.ev_face) Q.ev_face = 1; }
        } else Q.ev_every = pl_clampi(Q.ev_every + (d > 0 ? 1 : -1), 0, 3);
        U.full_redraw = 1;                            /* (the die in the header) */
        break;
    case PG_FX:                                       /* KNOB 1 picks an effect, KNOB 4 sets its amount */
        if (Q.focus_fx < 0) Q.focus_fx = 0;
        if (k == 0 && !fx_any_live()) { Q.focus_fx = (Q.focus_fx + d % NFX + NFX) % NFX; U.fx_row = Q.focus_fx / 4; }
        /* (2.5.3: an effect held keeps KNOB 1 off it, else KNOB 4 went to another, and seemed dead, #7) */
        else if (k == 3) { fx_bend(Q.focus_fx, (float)d * fx_click(Q.focus_fx)); ui_mark_dirty(); }
        else if (k == 1 || k == 2) {                  /* the recorded lane: its length and clock (2.5.4) */
            pattern_t *pt = &S.pat[Q.cur_slot];
            if (k == 1) pt->fx_len = (uint8_t)pl_clampi((pt->fx_len ? pt->fx_len : STEPS) + d, 1, STEPS);
            else pt->fx_div = (uint8_t)pl_clampi(pt->fx_div + d, 0, 3);
            if (pt->fx_len == STEPS) pt->fx_len = 0;
            ui_mark_dirty();
            U.full_redraw = 1;
        }
        break;
    case PG_LFO: {                                   /* the LFO picked (all tracks, or K S H P): target, shape, rate, depth */
        lfo_t *l = &S.lfo[ui_lfo_sel()];
        int h = tracks_held();
        k = k == 0 ? 2 : k == 1 ? 0 : k == 2 ? 1 : 3;  /* (2.0.2: the target first) */
        if (h >= 0) key_used[BLACK_KEY[BK_K + h]] = 1;
        if (k == 0) l->shape = (uint8_t)pl_clampi(l->shape + d, 0, NLSHAPE - 1);
        else if (k == 1) l->rate = (uint8_t)pl_clampi(l->rate + d, l->shape == LS_HIT ? 4 : 0, NLRATE - 1);   /* (per hit: each, 2nd, 3rd, 4th) */
        else if (k == 2) {                           /* (a track's own: only what one track can do) */
            int n = ui_lfo_sel(), t = l->tgt, st = d > 0 ? 1 : -1, c = d > 0 ? d : -d;
            while (c-- > 0) {
                int u = t + st;
                while (u >= 0 && u < NLTGT && !lfo_tgt_shown(n, u)) u += st;
                if (u < 0 || u >= NLTGT) break;
                t = u;
            }
            if (l->tgt == LT_OFF && t != LT_OFF) lfo_pause(n, 0);   /* (a fresh one runs here) */
            l->tgt = (uint8_t)t;
        }
        else l->dep = (int8_t)pl_clampi(l->dep + d * 5, -100, 100);
        ui_mark_dirty();
        U.full_redraw = 1;
        break;
    }
    case PG_MIX: {                                   /* the sum; a track key held: that track (level, pan, drive, reverb) */
        int h = tracks_held(), step = (d > 1 || d < -1) ? d * 4 : d * 2;
        if (h >= 0) {
            tmix_t *t = &S.tmix[h];
            if (k == 1) t->pan = (int8_t)pl_clampi(t->pan + (d > 0 ? 1 : -1), -8, 8);
            else {
                uint8_t *v = k == 0 ? &t->lev : k == 2 ? &t->drive : &t->verb;
                *v = (uint8_t)pl_clampi(*v + step, 0, 100);
            }
            key_used[BLACK_KEY[BK_K + h]] = 1;
        } else {
            if (k == 3) {                            /* Reverb, both ways: right ROOM, left SPACE (2.2) */
                int sv = pl_clampi(mix_verb() + step, -100, 100);
                S.mix.verb = (uint8_t)(sv >= 0 ? sv : 100 - sv);
            } else {
                uint8_t *v = k == 0 ? &S.mix.vol : k == 1 ? &S.mix.comp : &S.mix.drive;
                *v = (uint8_t)pl_clampi(*v + step, 0, 100);
            }
        }
        mix_send();
        ui_mark_dirty();
        break;
    }
    case PG_VERB:                                    /* the reverb's own page (2.7): how much, pre-delay, low cut, tone */
        if (k == 0) {
            int sv = pl_clampi(mix_verb() + ((d > 1 || d < -1) ? d * 4 : d * 2), -100, 100);
            S.mix.verb = (uint8_t)(sv >= 0 ? sv : 100 - sv);
        } else if (k == 1) S.mix.pre = (uint8_t)pl_clampi(S.mix.pre + d * 5, 0, 100);
        else { int8_t *v = k == 2 ? &S.mix.cut : &S.mix.tone; *v = (int8_t)pl_clampi(*v + d, -10, 10); }
        mix_send();
        ui_mark_dirty();
        U.full_redraw = 1;
        break;
    case PG_PATTERN:
        if (k == 0) { S.bpm = (uint8_t)pl_clampi(S.bpm + d, 40, 240); ui_mark_dirty(); }
        else if (k == 1) { SET.pat_now = d > 0; set_unsaved = 1; U.full_redraw = 1; }   /* at the bar / at once (2.5.4) */
        else if (k == 2) {                           /* the automatic fill: off, every 2, 4, 8, 16 bars (2.9) */
            int e = S.fill_every ? S.fill_every : 1;
            e = d > 0 ? (e < 16 ? e * 2 : 16) : e / 2;
            S.fill_every = (uint8_t)(e < 2 ? 0 : e);
            ui_mark_dirty();
            U.full_redraw = 1;
        }
        break;
    case PG_SONG:
        if (k == 0 || k == 1) {
            undo_touch(U_SONG, 0, 0);
            if (k == 0) S.song[U.sel_slot] = (uint8_t)pl_clampi(S.song[U.sel_slot] + d, 0, SLOTS);
            else S.rep[U.sel_slot] = (uint8_t)pl_clampi(S.rep[U.sel_slot] + d, 1, 8);   /* repeats */
            U.pop[U.sel_slot] = 2;
            ui_mark_dirty();
        }
        break;
    case PG_SETUP:
        if (k == 0) {                    /* the palettes, each plain and inverted: twice as many looks */
            int c = (SET.palette * 2 + SET.invert + (d > 0 ? 1 : PL_NPAL * 2)) % (PL_NPAL * 2 + 1);   /* (the last: OWN) */
            SET.palette = (uint8_t)(c / 2); SET.invert = (uint8_t)(c & 1);
            colours_apply();
        }
        else if (k == 1) { SET.usb_only = (uint8_t)pl_clampi(SET.usb_only + d, 0, 4); plat_set_usb_only(SET.usb_only > 3 ? 3 : SET.usb_only); }
        else if (k == 2) { SET.leds = (uint8_t)pl_clampi(SET.leds + d, 0, 2); plat_set_leds_level(SET.leds); }
        else { SET.sync = SYNC_ORDER[pl_clampi(sync_pos(SET.sync) + d, 0, SYNC_TOP)]; sync_apply(); }
        set_unsaved = 1;
        U.full_redraw = 1;
        break;
    case PG_MIDI:                        /* (2.6: a page of its own, was SETUP with a track key held) */
        if (k == 0) SET.notes_ch = (uint8_t)pl_clampi(SET.notes_ch + d, 0, 16);
        else if (k == 1) SET.notes_out = (uint8_t)pl_clampi(SET.notes_out + d, 0, 2);
        else if (k == 2) SET.map_ch = (uint8_t)pl_clampi(SET.map_ch + d, 0, 16);
        else break;                      /* (KNOB 4: none, its row shows the last note in) */
        set_unsaved = 1;
        U.full_redraw = 1;
        break;
    case PG_COLOR: {                     /* the own colours: text or back, then its hue, saturation, light */
        uint8_t *o = SET.own[own_i];
        if (k == 0) own_i = d > 0;
        else if (k == 1) o[0] = (uint8_t)((o[0] + d % 72 + 72) % 72);
        else o[k - 1] = (uint8_t)pl_clampi(o[k - 1] + d, 0, 20);
        own_changed();
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------ actions */

static void do_undo(int redo)
{
    char lab[24], msg[40];
    if (redo ? undo_redo(lab, sizeof lab) : undo_undo(lab, sizeof lab)) {
        g_fmt(msg, sizeof msg, "%s: %s", redo ? "redo" : "undo", lab);
        ui_mark_dirty();
    } else {
        pl_strncpy(msg, redo ? "nothing to redo" : "nothing to undo", sizeof msg);
    }
    toast(msg);
}

static void roll(int all)
{
    char msg[40];
    undo_touch(U_RANDOM, Q.cur_slot, 0);
    if (all) {
        int i;
        rnd_new_cuts();
        rnd_kit(-1);
        for (i = 0; i < NTRK; i++) rnd_track(i);
        g_fmt(msg, sizeof msg, "rolled %s + kit", style_name(SET.rnd_style));
    } else {
        static const char TR[4] = {'K', 'S', 'H', 'P'};
        rnd_track(Q.cur);
        g_fmt(msg, sizeof msg, "rolled %c", TR[Q.cur]);
    }
    {
        int s;
        for (s = 0; s < STEPS; s++) U.pop[s] = -(((s % 4) + s / 4) * 2) / 2 - (s / 4);
    }
    U.rolled_at = now_ms;
    toast(msg);
    ui_mark_dirty();
}

/* ENV held on SOUND (2.0.2): the whole kit of this pattern rolled wide (all four tracks, four sounds each, see
 * lab_roll). The notes stay. One undo step. */
static void kit_roll(void)
{
    char msg[32];
    undo_break();                                /* (its own step, also after another roll) */
    undo_touch(U_RANDOM, Q.cur_slot, 0);
    {
        int i, s;
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) lab_roll(i, s);
        S.kown[Q.cur_slot] = 1;
        kit_send_slot(Q.cur_slot);
    }
    U.rolled_at = now_ms;
    g_fmt(msg, sizeof msg, "kit rolled");
    toast(msg);
    ui_mark_dirty();
}

void ui_grid_patdice(void) { undo_break(); roll(1); }   /* the Launchpad's Keys button: ARP held on RANDOM */
void ui_grid_kitdice(void) { kit_roll(); }      /* the Launchpad's red button: the same */
void ui_grid_undo(int redo) { do_undo(redo); }   /* the Launchpad's arrows: undo, redo */

static void dice(void)
{
    static const char *const NAMES[3] = {"dice: nudge", "dice: mix", "dice: wild"};
    if (now_ms - U.dice_at > 1200u || U.dice_tag != -1) U.dice_n = 0;
    U.dice_tag = -1;
    U.dice_n = (int16_t)(U.dice_n < 3 ? U.dice_n + 1 : 3);
    U.dice_at = now_ms;
    undo_touch(U_SOUND, Q.cur, snd_cur());
    lab_dice(Q.cur, snd_cur(), U.dice_n);
    U.rolled_at = now_ms;
    toast(NAMES[U.dice_n - 1]);
    ui_mark_dirty();
}

/* the humanize dice: a held track key + ARP (on any page). The track's notes stay where they are; each gets a
 * little of its own volume, pitch, delay and pan. Again within 1.2 s: stronger (nudge, mix, wild), each tap rolled
 * from the track as it was before the first, so they do not pile up. One undo step. */
static void humanize(int ch)
{
    static const char *const NAMES[3] = {"nudge", "mix", "wild"};
    static const char TR[4] = {'K', 'S', 'H', 'P'};
    static const int8_t VOL[3] = {1, 2, 3}, PIT[3] = {1, 2, 5}, DLY[3] = {1, 2, 3}, PAN[3] = {0, 1, 3}, PITP[3] = {25, 50, 70};
    track_t *t = &S.pat[Q.cur_slot].t[ch];
    const track_t *base = 0;
    char msg[32];
    int i, n, k;
    int tag = Q.cur_slot * 4 + ch;
    if (now_ms - U.dice_at <= 1200u && U.dice_tag == tag && U.dice_n > 0)
        base = undo_track_base(Q.cur_slot, ch);
    if (!base) U.dice_n = 0;
    U.dice_n = (int16_t)(U.dice_n < 3 ? U.dice_n + 1 : 3);
    U.dice_at = now_ms;
    U.dice_tag = (int8_t)tag;
    if (base) *t = *base;                         /* (the run keeps the undo copy: one step for the series) */
    else { undo_break(); undo_touch(U_TRACK, Q.cur_slot, ch); }   /* (a copy of its own: the series' start) */
    k = U.dice_n - 1;
    for (i = n = 0; i < STEPS; i++) {
        step_t *st = &t->s[i];
        if (!st->on) continue;
        n++;
        st->vol = (int8_t)pl_clampi(st->vol + pl_rng_range(&RNG, -VOL[k], VOL[k]), 1, 8);
        st->dly = (int8_t)pl_clampi(st->dly + pl_rng_range(&RNG, -DLY[k], DLY[k]), 0, 7);
        if (pl_rng_range(&RNG, 1, 100) <= PITP[k]) {
            if (lab_synth(KIT(ch, st->snd & 3).p))   /* a synth keeps its notes; its filter accent moves (2.2) */
                st->bnd = (int8_t)pl_clampi(st->bnd + pl_rng_range(&RNG, -PIT[k], PIT[k]), -8, 8);
            else
                st->pit = (int8_t)pl_clampi(st->pit + pl_rng_range(&RNG, -PIT[k], PIT[k]), -24, 24);
        }
        if (PAN[k]) st->pan = (int8_t)pl_clampi(st->pan + pl_rng_range(&RNG, -PAN[k], PAN[k]), -4, 4);
        U.pop[i] = (int8_t)(-(i % 4) - 1);
    }
    if (!n) g_fmt(msg, sizeof msg, "%c: no notes", TR[ch]);
    else g_fmt(msg, sizeof msg, "%c humanize: %s", TR[ch], NAMES[k]);
    toast(msg);
    ui_mark_dirty();
}

static void save_sound(void)
{
    char msg[40];
    int slot = lab_store_user(Q.cur, snd_cur(), -1);
    if (slot < 0) { toast("user bank full (32)"); return; }
    plat_save_user();
    g_fmt(msg, sizeof msg, "saved as user %02d", slot + 1);
    toast(msg);
}

static void lib_save(int slot)
{
    char msg[40];
    if (plat_save_slot(slot + 1) == 0) {
        U.dirty = 0;                                  /* the autosave holds it too (plat_save_slot) */
        U.bg = 0;
        SET.lib_open = (uint8_t)(slot + 1);
        plat_save_user();
        g_fmt(msg, sizeof msg, "saved to %02d", slot + 1);
        U.pop[slot] = 0;
    } else {
        pl_strncpy(msg, "memory full", sizeof msg);
    }
    toast(msg);
}

static void lib_load(int slot)
{
    char msg[40];
    int bpm, pats;
    if (!plat_slot_info(slot + 1, &bpm, &pats)) {   /* an empty slot: a new song there */
        song_new();
        kit_send_all();
        mix_send();
        Q.cur_slot = 0; Q.queued = -1;
        SET.lib_open = (uint8_t)(slot + 1);
        undo_reset();
        g_fmt(msg, sizeof msg, "new song %02d", slot + 1);
    } else if (plat_load_slot(slot + 1) == 0) {
        store_autosave_is(slot + 1);                  /* power-on opens this song, not the one before */
        U.dirty = 0;
        U.bg = 0;
        kit_send_all();
        mix_send();
        Q.cur_slot = 0; Q.queued = -1;
        Q.run_from = 0;                               /* a song in song mode: from its first position */
        SET.lib_open = (uint8_t)(slot + 1);
        undo_reset();
        if (Q.playing) seq_start();
        g_fmt(msg, sizeof msg, "loaded %02d", slot + 1);
    } else {
        g_fmt(msg, sizeof msg, "song %02d unreadable", slot + 1);
    }
    plat_save_user();
    toast(msg);
    U.full_redraw = 1;
}

static void clear_action(void)                    /* CLEAR held: what it clears depends on the page */
{
    char msg[40];
    static const char TR[4] = {'K', 'S', 'H', 'P'};
    switch (U.page) {
    case PG_FX:
        undo_touch(U_LANE, Q.cur_slot, 0);
        pl_memset(S.pat[Q.cur_slot].fx, 0, sizeof S.pat[Q.cur_slot].fx);
        toast("fx lane cleared");
        break;
    case PG_PATTERN:
        undo_touch(U_PATTERN, Q.cur_slot, 0);
        pattern_clear(Q.cur_slot);
        g_fmt(msg, sizeof msg, "pattern %02d cleared", Q.cur_slot + 1);
        toast(msg);
        break;
    case PG_SONG:
        undo_touch(U_SONG, 0, 0);
        pl_memset(S.song, 0, sizeof S.song);
        { int n; for (n = 0; n < SLOTS; n++) S.rep[n] = 1; }
        S.song_on = 0;
        toast("song cleared");
        break;
    case PG_LIB:
        if (plat_delete_slot(U.lib_sel + 1) == 0) {
            if (SET.lib_open == U.lib_sel + 1) SET.lib_open = 0;
            U.ghost[U.lib_sel] = 0;
            plat_save_user();
            g_fmt(msg, sizeof msg, "deleted %02d", U.lib_sel + 1);
            toast(msg);
        }
        break;
    case PG_LFO: {                                    /* the tab's four LFOs back to off (2.5.3, #10) */
        static const char *const GN[NLFOG] = {"all", "K", "S", "H", "P"};
        int g = ui_lfo_grp(), n;
        undo_touch(U_LFO, 0, 0);
        for (n = 0; n < NLFOS; n++) {
            lfo_t *l = &S.lfo[LFO_N(g, n)];
            l->shape = LS_SINE; l->rate = 4; l->tgt = LT_OFF; l->dep = 50;
        }
        g_fmt(msg, sizeof msg, "LFOs %s cleared", GN[g]);
        toast(msg);
        break;
    }
    case PG_VERB:                                     /* its three back (the amount stays) */
        verb_default();
        mix_send();
        toast("reverb reset");
        break;
    case PG_COLOR:                                    /* the own colours as they came (the song is not touched) */
        pl_memcpy(SET.own, OWN_DEF, sizeof SET.own);
        own_changed();
        toast("colours reset");
        return;
    case PG_SOUND: case PG_SYNTH:
        undo_touch(U_SOUND, Q.cur, snd_cur());
        KIT(Q.cur, snd_cur()) = lab_factory(lab_first(Q.cur) + snd_cur());
        SHAPE(Q.cur, snd_cur()).tune = SHAPE(Q.cur, snd_cur()).dec = SHAPE(Q.cur, snd_cur()).tone = 0;
        kit_send(Q.cur, snd_cur());
        toast("sound reset");
        break;
    default: {
        int s;
        undo_touch(U_TRACK, Q.cur_slot, Q.cur);
        for (s = 0; s < STEPS; s++) if (cur_steps()[s].on) U.ghost[s] = 0;
        track_clear(Q.cur_slot, Q.cur);
        g_fmt(msg, sizeof msg, "%c cleared", TR[Q.cur]);
        toast(msg);
    }
    }
    ui_mark_dirty();
}

/* ------------------------------------------------------------ the Launchpad's ways in (pl_grid.c) */
void ui_grid_step(int w)
{
    step_t *s = cur_steps();
    if (s[w].on) {
        undo_touch(U_TRACK, Q.cur_slot, Q.cur);
        s[w].on = 0;
        U.ghost[w] = 0;
    } else {
        step_place(w);
        U.pop[w] = 0;
    }
    U.cursor = w;
    ui_mark_dirty();
}

void ui_grid_track(int ch)
{
    if (ch != Q.cur) { Q.cur = ch; U.full_redraw = 1; }
    U.pad_flash[ch] = 6;
}

/* a pattern picked on the PATTERNS page or the Launchpad. (2.2) It also ends song mode: playing, the song's pattern
 * plays to its end and this one follows; stopped, PLAY then plays this one. The song itself stays as it is (SONG:
 * its start slot twice brings it back) */
static void pattern_pick(int w)
{
    char msg[32];
    int was = S.song_on;
    if (was) { S.song_on = 0; Q.run_from = 0; ui_mark_dirty(); }
    if (Q.playing) {
        Q.queued = w != Q.cur_slot ? w : -1;
        if (Q.queued >= 0) g_fmt(msg, sizeof msg, was ? "song off, next %02d" : SET.pat_now ? "now: %02d" : "next up: %02d", w + 1);
        else pl_strncpy(msg, was ? "song off" : "", sizeof msg);
    } else {
        seq_enter_slot(w, Q.cur_slot);               /* an empty pattern takes the kit in use */
        Q.cur_slot = w;
        Q.slot_pop = 0;
        Q.queued = -1;
        U.full_redraw = 1;
        g_fmt(msg, sizeof msg, was ? "song off, %02d" : "", w + 1);
    }
    if (msg[0]) toast(msg);
    U.pop[w] = 2;
}

void ui_grid_pattern(int w)                         /* a pattern from the grid, as on the PATTERNS page */
{
    if (w < 0 || w >= SLOTS) return;
    pattern_pick(w);
}

void ui_grid_len(int ch, int len)
{
    static const char TR[4] = {'K', 'S', 'H', 'P'};
    char msg[24];
    track_t *tr = &S.pat[Q.cur_slot].t[ch];
    undo_touch(U_TRACK, Q.cur_slot, ch);
    tr->len = (uint8_t)pl_clampi(len, 1, STEPS);
    g_fmt(msg, sizeof msg, "%c: %d steps", TR[ch], tr->len);
    toast(msg);
    ui_mark_dirty();
}

void ui_grid_mute(int ch)
{
    static const char TR[4] = {'K', 'S', 'H', 'P'};
    char msg[24];
    CH[ch].mute ^= 1u;
    g_fmt(msg, sizeof msg, CH[ch].mute ? "%c muted" : "%c is back", TR[ch]);
    toast(msg);
}

static uint16_t grid_fx;                              /* punch-ins the Launchpad holds */
void ui_grid_fx(int k, int on)
{
    if (on) grid_fx |= (uint16_t)(1u << k);
    else grid_fx &= (uint16_t)~(1u << k);
    if (on) {
        Q.fx_live[k] = 1;
        Q.focus_fx = k;
        U.fx_row = k / 4;
        if (rec) undo_touch(U_LANE, Q.cur_slot, 0);
    } else {
        Q.fx_live[k] = 0;
    }
    ui_mark_dirty();
}

void ui_grid_morph(int on, float level)
{
    static float home;
    static int held;
    if (on) {
        if (!held) home = S.morph;
        held = 1;
        S.morph = pl_clampf(level, 0.0f, 1.0f);
    } else if (held) {
        held = 0;
        S.morph = home;
    }
    U.overlay = OV_MORPH;                             /* the morph layer, as the crank shows it */
    U.overlay_until = now_ms + (on ? 60000u : 600u);
    ui_mark_dirty();
}

void ui_grid_amount(int on, float level)
{
    static float home;
    static int held = -1;
    if (on > 0) {
        int fx = Q.focus_fx;
        if (held < 0) {                               /* needs a punch-in held: it is what the slider bends */
            if (fx < 0 || fx >= NFX || !Q.fx_live[fx]) return;
            held = fx;
            home = S.fxamt[fx];
        }
        S.fxamt[held] = pl_clampf(level, 0.0f, 1.0f);
    } else if (held >= 0) {
        if (on < 0) S.fxamt[held] = home;             /* a pressure pad let go: back where it was (its last touch is
                                                       * light); the Launchpad's slider stays, as KNOB 4 (2.5.4) */
        held = -1;
    }
    ui_mark_dirty();
}

void ui_grid_play(void)
{
    seq_toggle();
    toast(Q.playing ? "play" : "stop");
}

static void track_pad(int ch, int keys)        /* keys: the FM-1's own black key (no preview while it plays) */
{
    if (prev.keys & (1u << BLACK_KEY[BK_MUTE])) {   /* MUTE held + pad: that track */
        static const char TR[4] = {'K', 'S', 'H', 'P'};
        char msg[24];
        CH[ch].mute ^= 1u;
        key_used[BLACK_KEY[BK_MUTE]] = 1;
        g_fmt(msg, sizeof msg, CH[ch].mute ? "%c muted" : "%c is back", TR[ch]);
        toast(msg);
        return;
    }
    U.pad_flash[ch] = 6;
    if (!keys && stepin()) { sin_put(ch); U.full_redraw = 1; return; }   /* a pad controller, notes in: step input */
    if (ch != Q.cur) { Q.cur = ch; U.full_redraw = 1; }
    if (rec && Q.playing) {                         /* live recording: onto the nearest step (one take, one undo) */
        undo_touch(U_PATTERN, Q.cur_slot, 0);
        if (seq_live_pad(ch)) ui_mark_dirty();
        return;
    }
    if (!keys || !Q.playing) seq_audition(ch, CH[ch].last.snd & 3);   /* (a pad controller: always, it drums) */
}

void ui_grid_pad(int ch, int vel)
{
    if (ch < 0 || ch >= NTRK) return;
    seq_hit_vol(vel);
    track_pad(ch, 0);
    seq_hit_vol(0);
}
/* a fill held (2.9): OCT+, the Launchpad's fifth top button, the MIDI map's note 70. It starts and ends with the steps */
void ui_fill(int who, int on)
{
    int was = Q.fill_held;
    Q.fill_held = (uint8_t)(on ? was | who : was & ~who);
    if (!was && Q.fill_held) toast(pattern_has_fill(Q.cur_slot) ? "FILL" : "no FILL steps yet");
    U.full_redraw = 1;
}
/* The MIDI map (2.6): what the Launchpad does, from any controller, a DAW or the MIDI IN jack, on the channel
 * SET.map_ch (the MIDI page, KNOB 3). Notes press and hold, CCs turn (0..127) or press (64 and up).
 *   notes  0-15  steps 1-16 of the picked track (set / clear)    CC 1   ALGORITHM (morph, or the effect on it)
 *         16-19  pick track K S H P                              CC 2   the held punch-in's amount (else the picked one's)
 *         20-23  mute K S H P                                    CC 20-23  length of K S H P (1-16 steps)
 *         24-27  play K S H P (velocity; REC: recorded)          CC 102-107  as the notes 64-69
 *         32-47  punch-ins 1-16, held
 *         48-63  patterns 1-16 (at the bar line when playing)
 *         64 play / stop, 65 REC, 66 undo, 67 redo, 68 kit dice, 69 pattern dice
 *         70 fill, held (2.9; CC 108: 64 and up)
 * It comes before notes in on the same channel. */
static void map_button(int b)
{
    switch (b) {
    case 0: ui_grid_play(); break;
    case 1: ui_grid_rec(); break;
    case 2: ui_grid_undo(0); break;
    case 3: ui_grid_undo(1); break;
    case 4: ui_grid_kitdice(); break;
    case 5: ui_grid_patdice(); break;
    default: break;
    }
}
int ui_map_in(uint8_t status, uint8_t d1, uint8_t d2)
{
    int ty = status & 0xF0u, on, n = d1 & 0x7F;
    static uint8_t cc_was[6];
    if (!SET.map_ch || (status & 15u) + 1u != SET.map_ch || (ty != 0x80 && ty != 0x90 && ty != 0xB0)) return 0;
    on = ty == 0x90 && d2 > 0;
    if (ty == 0xB0) {
        float v = (float)(d2 & 0x7F) / 127.0f;
        if (n == 1) {                                      /* ALGORITHM, set where the controller stands */
            if (algo_key() < 0) S.morph = v; else algo_v = v;
            U.overlay = OV_MORPH;
            U.overlay_until = now_ms + 1400u;
        } else if (n == 2) {                               /* the punch-in's amount: the held one, else the picked */
            int k, t = Q.focus_fx;
            for (k = 0; k < NFX; k++) if (Q.fx_live[k]) t = k;
            if (t >= 0 && t < NFX) S.fxamt[t] = v;
        } else if (n >= 20 && n <= 23) ui_grid_len(n - 20, 1 + (int)(v * 15.0f + 0.5f));
        else if (n >= 102 && n <= 107) {                   /* a button: once each press (64 and up) */
            int up = (d2 & 0x7F) >= 64;
            if (up && !cc_was[n - 102]) map_button(n - 102);
            cc_was[n - 102] = (uint8_t)up;
        } else if (n == 108) { ui_fill(FILL_MIDI, (d2 & 0x7F) >= 64); return 1; }
        else return 1;
        U.full_redraw = 1;
        ui_mark_dirty();
        return 1;
    }
    if (n >= 32 && n <= 47) { ui_grid_fx(n - 32, on); return 1; }   /* punch-ins: held, so the offs count */
    if (n == 70) { ui_fill(FILL_MIDI, on); return 1; }              /* a fill: held too */
    if (!on) return 1;
    if (n <= 15) ui_grid_step(n);
    else if (n <= 19) ui_grid_track(n - 16);
    else if (n <= 23) ui_grid_mute(n - 20);
    else if (n <= 27) ui_grid_pad(n - 24, 1 + (int)(7.0f * pl_powf((float)(d2 & 0x7F) / 127.0f, 0.7f) + 0.5f));
    else if (n >= 48 && n <= 63) ui_grid_pattern(n - 48);
    else if (n >= 64 && n <= 69) map_button(n - 64);
    return 1;
}

/* Notes in (2.0.1): a pad controller (an SPD, a drum module, a DAW) on MIDI IN or over USB plays the tracks, on
 * the channel SET.notes_ch. The General MIDI drum notes go to the track and sound they stand for; any other note
 * to note % 16 (K 1..4, S 1..4, H 1..4, P 1..4). The velocity counts; REC on: recorded, as the black keys. */
uint8_t notes_last[3];
static int gm_note(int n)                /* track * 4 + sound, -1: not a GM drum this knows */
{
    switch (n) {
    case 36: return 0;  case 35: return 1;  case 33: return 2;  case 34: return 3;    /* K */
    case 38: return 4;  case 40: return 5;  case 37: return 6;  case 39: return 7;    /* S: snare, rim, clap */
    case 42: return 8;  case 44: return 9;  case 46: return 10; case 49: case 57: case 55: case 52: return 11;   /* H, crash */
    case 41: case 43: return 12; case 45: case 47: return 13; case 48: case 50: return 14;   /* P: toms low to high */
    case 51: case 53: case 59: case 54: case 56: case 58: return 15;               /* ride, bell, perc */
    default: return -1;
    }
}
void ui_notes_in(uint8_t status, uint8_t note, uint8_t vel)
{
    int m, tr, snd, v;
    int8_t keep;
    if (!SET.notes_ch || (status & 0xF0u) != 0x90u || vel == 0 || (status & 15u) + 1u != SET.notes_ch) return;
    m = gm_note(note & 0x7F);
    if (m < 0) m = note % 16;
    tr = m / 4; snd = m % 4;
    notes_last[0] = note; notes_last[1] = vel; notes_last[2] = (uint8_t)(m + 1);
    if (U.page == PG_MIDI) U.full_redraw = 1;
    v = 1 + (int)(7.0f * pl_powf((float)vel / 127.0f, 0.7f) + 0.5f);
    keep = CH[tr].last.snd;
    CH[tr].last.snd = (int8_t)snd;       /* (this hit's sound: what it records and plays) */
    ui_grid_pad(tr, v);
    CH[tr].last.snd = keep;
}

void ui_grid_padmode(void)               /* the pad controller: punch-ins <-> finger drumming */
{
    if (SET.usb_only < 3) return;
    SET.usb_only = SET.usb_only == 4 ? 3 : 4;
    toast(SET.usb_only == 4 ? "pads: drum" : "pads: punch-ins");
    U.full_redraw = 1;
}
void ui_grid_rec(void)
{
    rec_toggle();
}

static void sound_pad(int n)
{
    int i;
    step_t *s = cur_steps();
    CH[Q.cur].last.snd = (int8_t)n;
    if (stepin() && !U.held_steps) { sin_put(Q.cur); U.full_redraw = 1; return; }   /* step input: this sound */
    if (U.held_steps) {
        undo_touch(U_TRACK, Q.cur_slot, Q.cur);
        for (i = 0; i < STEPS; i++)
            if (((U.held_steps >> i) & 1u) && s[i].on) s[i].snd = (int8_t)n;
        for (i = 0; i < NKEYS; i++)
            if (white_of[i] >= 0 && ((U.held_steps >> white_of[i]) & 1u)) key_used[i] = 1;
        ui_mark_dirty();
    }
    if (!Q.playing) seq_audition(Q.cur, n);       /* the preview only while it stands */
    U.full_redraw = 1;
}

/* ------------------------------------------------------------ keys */

/* TRACKS: the track whose pad (K S H P) is held, -1 none */
int tracks_held(void)
{
    int i;
    for (i = 0; i < NTRK; i++) if ((prev.keys >> BLACK_KEY[BK_K + i]) & 1u) return i;
    return -1;
}

static int fx_mode(void) { return U.page == PG_FX || ((prev.buttons >> B_FX) & 1u); }
int ui_fx_held(void) { return (prev.buttons >> B_FX) & 1u; }

/* the keyboard (2.2): SCL again on PITCH. The 27 keys play the selected track chromatically, the C key (the
 * eighth from the left) its own note; OCT- / OCT+ shift an octave, KNOB 1 picks the track, KNOB 2 the octave,
 * KNOB 3 and 4 stay the next note's bend (filter on a synth). REC on and playing: recorded onto the nearest step,
 * with its note. FX held: the punch-ins, as always. Another page or SCL again: the sequencer keys. */
int ui_keys(void) { return keys_on && U.page == PG_PITCH; }
int ui_keys_oct(void) { return keys_oct; }
int ui_keys_last(void) { return keys_last; }
static int keys_live(void) { return ui_keys() && !fx_mode(); }
static int keys_pit(int key) { return pl_clampi(key - 7 + keys_oct * 12, -KEYS_RANGE, KEYS_RANGE); }
static void keys_toggle_to(int on)
{
    if (on && U.page != PG_PITCH) go_page(PG_PITCH);
    keys_on = (int8_t)on;
    keys_last = -1;
    toast(keys_on ? "keys: play notes" : "keys: steps");
    U.full_redraw = 1;
}
static void keys_octave(int d)
{
    char msg[20];
    keys_oct = (int8_t)pl_clampi(keys_oct + d, -3, 3);
    g_fmt(msg, sizeof msg, keys_oct ? "octave %+d" : "octave 0", keys_oct);
    toast(msg);
    U.full_redraw = 1;
}
/* step input (2.2): REC on while it stands, on a step page or the keyboard. Each note goes into the write
 * position and moves it on a step (the track's own length; past its end back to 1): the sequencer waits for the
 * next. Keyboard: the keys write, KNOB 2 moves the position (OCT- / OCT+ keep the octave). Step pages: 1..4 write
 * that sound, C a rest (the step emptied), U one back (emptied too), a white key puts the position there. A pad
 * controller and notes in write their track and sound. PLAY plays; REC stays on: live from there. */
static int8_t sin_pos PL_POOL;
static int stepin(void)
{
    return rec && !Q.playing && !fx_mode() && (U.page == PG_STEP || U.page == PG_PITCH || U.page == PG_GROOVE);
}
int ui_stepin(void) { return stepin(); }
static int sin_len(void) { const track_t *t = &S.pat[Q.cur_slot].t[Q.cur]; return t->len ? t->len : STEPS; }
int ui_stepin_pos(void) { int l = sin_len(); return sin_pos >= 0 && sin_pos < l ? sin_pos : 0; }
static void sin_move(int d)
{
    int l = sin_len(), p = ui_stepin_pos() + d;
    if (p >= l) { p %= l; toast("step 1 again"); }
    while (p < 0) p += l;
    sin_pos = (int8_t)p;
    U.full_redraw = 1;
}
static uint32_t sin_t PL_POOL;                       /* step input: the last write, when and on which track */
static int8_t sin_ch PL_POOL;
static void sin_put(int ch)
{
    int chord = ch != sin_ch && now_ms - sin_t < 60u;  /* another track within 60 ms (a pad controller's kick and
                                                         * hat together): the same step, no move */
    Q.cur = (uint8_t)ch;
    if (chord) sin_move(-1);
    undo_touch(U_TRACK, Q.cur_slot, ch);
    seq_step_put(ch, ui_stepin_pos());
    seq_audition(ch, CH[ch].last.snd & 3);
    ui_mark_dirty();
    sin_move(1);
    sin_t = now_ms; sin_ch = (int8_t)ch;
}
static void sin_clear(void)
{
    undo_touch(U_TRACK, Q.cur_slot, Q.cur);
    S.pat[Q.cur_slot].t[Q.cur].s[ui_stepin_pos()].on = 0;
    ui_mark_dirty();
    U.full_redraw = 1;
}
static void rec_toggle(void)
{
    rec = !rec;
    if (rec && !Q.playing) sin_pos = (int8_t)U.cursor;   /* step input starts on the step picked */
    if (!rec) toast("rec off");
    else if (stepin()) toast(ui_keys() ? "step in: play the keys" : "step in: 1-4, C rest, U back");
    else toast(U.page == PG_FX ? "rec: hold fx" : "rec: play the pads");
}

static void keys_note(int key)
{
    int ch = Q.cur;
    keys_last = (int8_t)key;
    U.pad_flash[ch] = 6;
    seq_hit_pit(keys_pit(key));
    if (stepin()) sin_put(ch);                        /* step input: into the write position, on to the next */
    else if (rec && Q.playing) {                      /* live recording, as the pads: one take, one undo */
        undo_touch(U_PATTERN, Q.cur_slot, 0);
        if (seq_live_pad(ch)) ui_mark_dirty();
    } else seq_audition(ch, CH[ch].last.snd & 3);
    seq_hit_pit(SEQ_NO_PIT);
    U.full_redraw = 1;
}

static void white_down(int w, int key)
{
    step_t *s = cur_steps();
    if (fx_mode()) {                                  /* punch-in */
        Q.fx_live[w] = 1;
        Q.focus_fx = w;
        U.fx_row = w / 4;
        btn_used[B_FX] = 1;
        if (rec) undo_touch(U_LANE, Q.cur_slot, 0);
        return;
    }
    if (stepin()) {                                   /* step input: the write position goes there */
        key_used[key] = 1;
        if (w < sin_len()) { sin_pos = (int8_t)w; U.full_redraw = 1; }
        return;
    }
    switch (U.page) {
    case PG_TRACK: {                                  /* TRACKS: the selected track ends on this step */
        char msg[24];
        static const char NM[4] = {'K', 'S', 'H', 'P'};
        undo_touch(U_TRACK, Q.cur_slot, Q.cur);
        S.pat[Q.cur_slot].t[Q.cur].len = (uint8_t)(w + 1);
        g_fmt(msg, sizeof msg, "%c: %d steps", NM[Q.cur], w + 1);
        toast(msg);
        key_used[key] = 1;
        ui_mark_dirty();
        return;
    }
    case PG_PATTERN: {
        int k, src = -1;
        for (k = 0; k < 16; k++)                      /* another pattern key held: copy it here */
            if (k != w && ((prev.keys >> WHITE_KEY[k]) & 1u)) src = k;
        if (src >= 0) {
            char msg[32];
            undo_touch(U_PATTERN, w, 0);
            pattern_copy(w, src);
            key_used[WHITE_KEY[src]] = 1;
            key_used[key] = 1;
            U.pop[w] = 0;
            g_fmt(msg, sizeof msg, "copied %02d > %02d", src + 1, w + 1);
            toast(msg);
            ui_mark_dirty();
        }
        return;
    }
    case PG_SONG: case PG_LIB:
        return;                                       /* on release (LIB: hold loads) */
    case PG_LFO: return;
    default:
        break;
    }
    /* a step page: an empty step gets a note at once, a set one goes on release (if not edited) */
    U.cursor = w;
    if (!U.held_steps) U.steps_t = now_ms;
    U.held_steps |= (uint16_t)(1u << w);
    key_had[key] = s[w].on;
    if (!s[w].on) {
        step_place(w);
        U.pop[w] = 0;
        key_used[key] = 1;                            /* (the release keeps it) */
        ui_mark_dirty();
    } else {
        CH[Q.cur].last = s[w];
        if (!Q.playing) seq_trigger(Q.cur, &s[w], eng_now(), 1.0f);
    }
}

static void white_up(int w, int key, uint32_t held)
{
    step_t *s = cur_steps();
    if (Q.fx_live[w] && fx_mode()) { Q.fx_live[w] = 0; return; }
    Q.fx_live[w] = 0;
    switch (U.page) {
    case PG_TRACK: case PG_LFO: return;
    case PG_PATTERN:
        if (key_used[key]) return;
        pattern_pick(w);
        return;
    case PG_SONG: {
        char msg[32];
        if (S.song[w] == 0) {
            undo_touch(U_SONG, 0, 0);
            S.song[w] = (uint8_t)(Q.cur_slot + 1);
            U.pop[w] = 0;
            ui_mark_dirty();
        } else if (U.sel_slot == w) {
            if (S.song_on && Q.run_from == w) {
                S.song_on = 0; Q.run_from = 0;
                ui_mark_dirty();                      /* (saved: the next power-on or load plays it the same way) */
                toast("song off");
            } else {
                S.song_on = 1; Q.queued = -1;
                Q.song_pos = w; Q.run_from = w;
                ui_mark_dirty();
                g_fmt(msg, sizeof msg, "song from %02d", w + 1);
                toast(msg);
            }
        }
        U.sel_slot = w;
        return;
    }
    case PG_LIB:
        if (U.hold_kind == 2 && U.hold_arg == w) U.hold_kind = 0;   /* let go before the load */
        if (held < HOLD_MS) U.lib_sel = w;
        return;
    default:
        break;
    }
    U.held_steps &= (uint16_t)~(1u << w);
    if (key_had[key] && !key_used[key] && held < TAP_MS && s[w].on) {
        undo_touch(U_TRACK, Q.cur_slot, Q.cur);
        s[w].on = 0;
        U.ghost[w] = 0;
        ui_mark_dirty();
    }
}

static void black_down(int b, int key)
{
    (void)key;
    U.bk_last = b;
    if (b <= BK_P && U.page == PG_LFO) {               /* LFO: a track's own LFOs; again: all tracks (on release) */
        U.full_redraw = 1;
        return;
    }
    if (b >= BK_S1 && b <= BK_S4 && U.page == PG_LFO) {   /* LFO: 1..4 pick the row in the tab (2.2) */
        static const char TR[4] = {'K', 'S', 'H', 'P'};
        char msg[24];
        int g = ui_lfo_grp();
        if (prev.keys & (1u << BLACK_KEY[BK_MUTE])) {  /* MUTE held: that LFO pauses in this pattern, or runs again (2.9) */
            int n = LFO_N(g, b - BK_S1);
            key_used[BLACK_KEY[BK_MUTE]] = 1;
            if (!lfo_aimed(n)) { toast("no target yet"); return; }
            undo_touch(U_PATTERN, Q.cur_slot, 0);
            lfo_pause(n, !lfo_paused(n));
            g_fmt(msg, sizeof msg, lfo_paused(n) ? "LFO %d off in P%02d" : "LFO %d on in P%02d", b - BK_S1 + 1, Q.cur_slot + 1);
            toast(msg);
            ui_mark_dirty();
            U.full_redraw = 1;
            return;
        }
        lfo_row[g] = (int8_t)(b - BK_S1);
        if (g) g_fmt(msg, sizeof msg, "LFO %d of %c", b - BK_S1 + 1, TR[g - 1]);
        else g_fmt(msg, sizeof msg, "LFO %d of all", b - BK_S1 + 1);
        toast(msg);
        U.full_redraw = 1;
        return;
    }
    if (stepin() && (b == BK_CLEAR || b == BK_UNDO)) {   /* step input: C a rest, U one back (both empty it) */
        key_used[key] = 1;
        if (b == BK_UNDO) sin_move(-1);
        sin_clear();
        if (b == BK_CLEAR) sin_move(1);
        toast(b == BK_CLEAR ? "rest" : "back");
        return;
    }
    if (b <= BK_P) track_pad(b, 1);
    else if (b <= BK_S4) sound_pad(b - BK_S1);
    else if (b == BK_CLEAR) {
        if (rec && Q.playing && (U.page == PG_FX || ((prev.buttons >> B_FX) & 1u))) {
            undo_touch(U_LANE, Q.cur_slot, 0);
            Q.erasing = 1;                           /* live: wipes the lane under the playhead */
        } else {
            U.hold_kind = 1;
            U.hold_from = now_ms;
        }
    } else if (b == BK_UNDO) {
        undo_at = now_ms;
    }
}

static void black_up(int b, int key, uint32_t held)
{
    if (b <= BK_P && U.page == PG_LFO) {               /* a tap picks the track, again: all tracks (a hold: knobs) */
        static const char TR[4] = {'K', 'S', 'H', 'P'};
        char msg[24];
        if (key_used[key]) return;
        lfo_pick = (int8_t)(lfo_pick == b + 1 ? 0 : b + 1);
        if (lfo_pick) g_fmt(msg, sizeof msg, "LFOs of %c", TR[b]); else pl_strncpy(msg, "LFOs of all tracks", sizeof msg);
        toast(msg);
        U.full_redraw = 1;
        return;
    }
    if (b == BK_MUTE && !key_used[key]) {        /* tap: mute <-> play; hold: solo <-> play (solo keeps the other mutes) */
        static const char TR[4] = {'K', 'S', 'H', 'P'};
        char msg[24];
        if (held >= 500u) {
            if (Q.solo == Q.cur) { Q.solo = -1; g_fmt(msg, sizeof msg, "%c is back", TR[Q.cur]); }
            else { CH[Q.cur].mute = 0; Q.solo = Q.cur; g_fmt(msg, sizeof msg, "%c solo", TR[Q.cur]); }
        } else if (Q.solo == Q.cur) { Q.solo = -1; g_fmt(msg, sizeof msg, "%c is back", TR[Q.cur]); }
        else if (CH[Q.cur].mute) { CH[Q.cur].mute = 0; g_fmt(msg, sizeof msg, "%c is back", TR[Q.cur]); }
        else { CH[Q.cur].mute = 1; g_fmt(msg, sizeof msg, "%c muted", TR[Q.cur]); }
        toast(msg);
    } else if (b == BK_CLEAR) {
        Q.erasing = 0;
        if (U.hold_kind == 1) U.hold_kind = 0;
    } else if (b == BK_UNDO && !key_used[key]) {
        if (held < 500u) do_undo(0);
    }
}

/* ------------------------------------------------------------ buttons */

static void button_down(int b)
{
    switch (b) {
    case B_PLAY:
        seq_toggle();
        toast(Q.playing ? "play" : "stop");
        break;
    case B_REC:
        rec_toggle();
        break;
    case B_HOME: break;                               /* on release: STEP; held: the page map */
    case B_SCL:
        scl_was = U.page == PG_PITCH;
        if (ui_keys()) { keys_toggle_to(0); btn_used[B_SCL] = 1; }   /* out of the keyboard: a plain press, at once */
        else go_page(PG_PITCH);
        break;   /* again, released: the keyboard; held: it too */
    case B_LFO: go_page(U.page == PG_GROOVE ? PG_LFO : PG_GROOVE); break;
    case B_ENV:
        if (ui_pattern_held() >= 0) {                /* PATTERNS, a pattern held: its kit to all */
            key_used[WHITE_KEY[ui_pattern_held()]] = 1;
            btn_used[B_ENV] = 1;
            kit_ask_all(ui_pattern_held());
        }
        else if (U.page == PG_SOUND) {}              /* again: on release the dice on this sound, held the kit */
        else { go_page(PG_SOUND); btn_used[B_ENV] = 1; }
        break;
    case B_EDIT:
        if (U.page == PG_SYNTH) { U.sub = (U.sub + 1) % 5; U.full_redraw = 1; }
        else go_page(PG_SYNTH);
        break;
    case B_GLO: go_page(U.page == PG_MIX ? PG_SETUP : U.page == PG_SETUP ? PG_MIDI : U.page == PG_MIDI ? PG_COLOR : PG_MIX); break;
    case B_SEQ: if (U.page != PG_SONG) { go_page(U.page == PG_PATTERN ? PG_SONG : PG_PATTERN); btn_used[B_SEQ] = 1; } break;   /* (on SONG: on release, a hold fills) */
    case B_SAVE: break;                           /* (on release: a hold keeps the evolve variation) */
    case B_ARP: {
        int h = tracks_held();
        if (h >= 0) {                             /* a track key held: humanize it, on this page */
            humanize(h);
            key_used[BLACK_KEY[BK_K + h]] = 1;
            btn_used[B_ARP] = 1;
        } else if (U.page != PG_RANDOM) { go_page(PG_RANDOM); btn_used[B_ARP] = 1; }
        break;
    }
    case B_OCTDN: case B_OCTUP:
        break;                                        /* on release: page, or help with both */
    default:
        break;
    }
}

/* SEQ held on the song page: fill the song, after a question (as the Playdate's hold B). SEQ: the patterns
 * with notes, in order; SAVE: all sixteen. One undo step. */
static void song_fill(int all)
{
    int n, k = 0;
    char msg[32];
    undo_touch(U_SONG, 0, 0);
    for (n = 0; n < SLOTS; n++) { S.song[n] = 0; S.rep[n] = 1; }
    for (n = 0; n < SLOTS; n++)
        if (all || pattern_has_notes(n)) { S.song[k] = (uint8_t)(n + 1); U.pop[k] = 0; k++; }
    if (k == 0) { S.song[0] = (uint8_t)(Q.cur_slot + 1); U.pop[0] = 0; k = 1; }   /* nothing played yet: this one */
    Q.song_left = 0;
    g_fmt(msg, sizeof msg, "song: %d pattern%s", k, k == 1 ? "" : "s");
    toast(msg);
    ui_mark_dirty();
}

/* A kit to every pattern (2.0.2, as on the Perkons): on PATTERNS, hold a pattern and press ENV; a question, then
 * ENV again gives its kit (the sounds and their shapes) to all 16 patterns, notes kept. No undo (it would take 16
 * kits of memory): hence the question. */
/* Kits from and to the viewer page (fm1_mirror.h: a sound at a time). Taking the first sound makes the undo step,
 * the whole kit then one step; the engine gets it when it is all in. */
static int kit_in_open PL_POOL;
int ui_kit_out(int i, uint8_t *raw, int cap)
{
    const sound_t *v = &KIT(i / 4, i % 4);
    const shape_t *sh = &SHAPE(i / 4, i % 4);
    int n = 0, k;
    if (i < 0 || i > 15 || cap < 1 + NAME_N + 4 * ENG_NPARAM + 4) return 0;
    raw[n++] = ENG_NPARAM;
    for (k = 0; k < NAME_N; k++) raw[n++] = (uint8_t)(k < NAME_N - 1 ? v->name[k] & 127 : 0);
    for (k = 0; k < ENG_NPARAM; k++) {
        union { float f; uint32_t u; } x;
        x.f = v->p[k];
        raw[n++] = (uint8_t)x.u; raw[n++] = (uint8_t)(x.u >> 8); raw[n++] = (uint8_t)(x.u >> 16); raw[n++] = (uint8_t)(x.u >> 24);
    }
    raw[n++] = (uint8_t)sh->tune; raw[n++] = (uint8_t)sh->dec; raw[n++] = (uint8_t)sh->tone; raw[n++] = (uint8_t)sh->to;
    return n;
}
int ui_kit_in(int i, const uint8_t *raw, int n)
{
    sound_t v;
    shape_t *sh;
    int k, at = 1 + NAME_N;
    if (i < 0 || i > 15 || n != 1 + NAME_N + 4 * ENG_NPARAM + 4 || raw[0] != ENG_NPARAM) return 0;
    for (k = 0; k < NAME_N; k++) v.name[k] = (char)(raw[1 + k] & 127);
    v.name[NAME_N - 1] = 0;
    for (k = 0; k < ENG_NPARAM; k++, at += 4) {
        union { float f; uint32_t u; } x;
        x.u = (uint32_t)raw[at] | (uint32_t)raw[at + 1] << 8 | (uint32_t)raw[at + 2] << 16 | (uint32_t)raw[at + 3] << 24;
        if (!(x.f == x.f) || x.f > 1e6f || x.f < -1e6f) return 0;   /* (not a number, or far out: not taken) */
        v.p[k] = x.f;
    }
    if (!kit_in_open) { undo_break(); undo_touch(U_RANDOM, Q.cur_slot, 0); kit_in_open = 1; }
    KIT(i / 4, i % 4) = v;
    sh = &SHAPE(i / 4, i % 4);
    sh->tune = (int8_t)pl_clampi((int8_t)raw[at], -12, 12);
    sh->dec = (int8_t)pl_clampi((int8_t)raw[at + 1], -8, 8);
    sh->tone = (int8_t)pl_clampi((int8_t)raw[at + 2], -10, 10);
    sh->to = (int8_t)(raw[at + 3] & 3);
    return 1;
}
void ui_kit_in_done(void)
{
    char msg[32];
    if (!kit_in_open) return;
    kit_in_open = 0;
    S.kown[Q.cur_slot] = 1;
    kit_send_slot(Q.cur_slot);
    g_fmt(msg, sizeof msg, "kit loaded: %02d", Q.cur_slot + 1);
    toast(msg);
    U.full_redraw = 1;
    ui_mark_dirty();
}

int ui_pattern_held(void)                /* PATTERNS: the pattern key held, -1 none */
{
    int k;
    if (U.page != PG_PATTERN) return -1;
    for (k = 0; k < 16; k++) if ((prev.keys >> WHITE_KEY[k]) & 1u) return k;
    return -1;
}

static void kit_ask_all(int src)
{
    U.ask_kind = 3;
    U.ask_arg = src;
    g_fmt(U.ask_title, sizeof U.ask_title, "KIT %02d TO ALL?", src + 1);
    pl_strncpy(U.ask_a, "ENV again: all 16 patterns", sizeof U.ask_a);
    pl_strncpy(U.ask_b, "any other key: keep them", sizeof U.ask_b);
    U.overlay = OV_ASK;
    U.overlay_until = now_ms + 6000u;
}

static void kit_to_all(int src)
{
    int n;
    char msg[32];
    for (n = 0; n < SLOTS; n++) {
        if (n == src) continue;
        pl_memcpy(S.kit[n], S.kit[src], sizeof S.kit[n]);
        pl_memcpy(S.shape[n], S.shape[src], sizeof S.shape[n]);
        S.kown[n] = 1;
    }
    S.kown[src] = 1;
    kit_send_all();
    g_fmt(msg, sizeof msg, "kit %02d > all 16", src + 1);
    toast(msg);
    ui_mark_dirty();
}

/* ---- songs from the viewer page (2.0.2) */
static int xf_state PL_POOL, xf_len PL_POOL, xf_armed PL_POOL, xf_last PL_POOL;   /* (RAM is tight: in the pool) */

int ui_xfer_ask(int kind, int len)
{
    if (U.overlay == OV_ASK) return 0;           /* (another question is up) */
    U.ask_kind = 4;
    U.ask_arg = kind;
    xf_len = len;
    xf_state = 2;
    if (kind == 1) {
        pl_strncpy(U.ask_title, "LOAD SONG?", sizeof U.ask_title);
        pl_strncpy(U.ask_a, "ENV: load it, unsaved goes", sizeof U.ask_a);
        pl_strncpy(U.ask_b, "any other key: keep yours", sizeof U.ask_b);
    } else {
        pl_strncpy(U.ask_title, "RESTORE BACKUP?", sizeof U.ask_title);
        pl_strncpy(U.ask_a, "ENV: all 16 songs replaced", sizeof U.ask_a);
        pl_strncpy(U.ask_b, "any other key: keep them", sizeof U.ask_b);
    }
    U.overlay = OV_ASK;
    U.overlay_until = now_ms + 20000u;
    return 1;
}
int ui_xfer_state(void) { return xf_state; }

static void xf_loaded(int lib)                   /* a song came in: as a library load does it */
{
    U.dirty = lib ? 0 : 1;
    U.bg = 0;
    kit_send_all();
    mix_send();
    Q.cur_slot = 0; Q.queued = -1;
    Q.run_from = 0;
    SET.lib_open = (uint8_t)lib;
    undo_reset();
    if (Q.playing) seq_start();
    U.full_redraw = 1;
}

static void xf_answer(int yes)
{
    if (!yes) { xf_state = 0; toast(U.ask_arg == 1 ? "song kept" : "library kept"); return; }
    if (U.ask_arg == 1) {
        if (store_song_decode(store_snap_bytes(), xf_len) == 0) { xf_loaded(0); toast("song loaded"); xf_state = 1; }
        else { song_new(); xf_loaded(0); toast("song unreadable"); xf_state = 0; }
        store_upload_end();
    } else {
        xf_armed = 1; xf_last = 0; xf_state = 1;
        toast("restoring...");
    }
}

int ui_xfer_slot(int slot, int len)
{
    int ok;
    if (!xf_armed || slot < 1 || slot > 16) return 0;
    if (len <= 0) { int b, p; ok = !plat_slot_info(slot, &b, &p) || plat_delete_slot(slot) == 0; }
    else {
        ok = store_song_decode(store_snap_bytes(), len) == 0 && plat_save_slot(slot) == 0;
        if (ok) xf_last = slot;
    }
    store_upload_end();
    return ok;
}
int ui_xfer_user(int len)
{
    int ok;
    if (!xf_armed) return 0;
    ok = store_user_decode(store_snap_bytes(), len) == 0 && plat_save_user() == 0;
    store_upload_end();
    return ok;
}
void ui_xfer_done(void)
{
    char msg[32];
    if (!xf_armed) return;
    xf_armed = 0;
    if (xf_last && plat_load_slot(xf_last) == 0) { store_autosave_is(xf_last); xf_loaded(xf_last); }
    else { song_new(); xf_loaded(0); }
    colours_apply();
    g_fmt(msg, sizeof msg, "backup restored");
    toast(msg);
}

static void song_ask_fill(void)
{
    U.ask_kind = 2;
    pl_strncpy(U.ask_title, "FILL SONG?", sizeof U.ask_title);
    pl_strncpy(U.ask_a, "SEQ: patterns with notes", sizeof U.ask_a);
    pl_strncpy(U.ask_b, "SAVE: all 16 in order", sizeof U.ask_b);
    U.overlay = OV_ASK;
    U.overlay_until = now_ms + 6000u;
}

static void save_press(void)
{
        if (U.ask_kind == 1) {                        /* the second press: overwrite */
            U.ask_kind = 0;
            U.overlay = OV_NONE;
            lib_save(U.ask_arg);
        } else if (U.page == PG_SOUND || U.page == PG_SYNTH) {
            save_sound();
        } else if (U.page != PG_LIB) {
            go_page(PG_LIB);
        } else {
            int bpm, pats;
            if (!plat_slot_info(U.lib_sel + 1, &bpm, &pats) || SET.lib_open == U.lib_sel + 1) {
                lib_save(U.lib_sel);
            } else {
                U.ask_kind = 1;
                U.ask_arg = U.lib_sel;
                g_fmt(U.ask_title, sizeof U.ask_title, "OVERWRITE %02d?", U.lib_sel + 1);
                pl_strncpy(U.ask_a, "SAVE again: save over it", sizeof U.ask_a);
                pl_strncpy(U.ask_b, "any other key: keep it", sizeof U.ask_b);
                U.overlay = OV_ASK;
                U.overlay_until = now_ms + 4000u;
            }
        }
}

static void button_up(int b, uint32_t held)
{
    if (b == B_SAVE && !btn_used[B_SAVE]) save_press();
    if (b == B_SEQ && U.page == PG_SONG && !btn_used[B_SEQ]) go_page(PG_PATTERN);
    if (b == B_HOME && !btn_used[B_HOME] && held < NAV_HOLD_MS) go_page(U.page == PG_STEP ? PG_TRACK : PG_STEP);   /* again: TRACKS */
    if (b == B_FX && !btn_used[B_FX] && held < TAP_MS) go_page(U.page == PG_FX ? PG_VERB : PG_FX);   /* again: REVERB (2.7) */
    if (b == B_ARP && U.page == PG_RANDOM && !btn_used[B_ARP]) roll(0);
    if (b == B_SCL && scl_was && U.page == PG_PITCH && !btn_used[B_SCL]) keys_toggle_to(!ui_keys());
    if (b == B_ENV && U.page == PG_SOUND && !btn_used[B_ENV]) dice();
    if ((b == B_OCTDN || b == B_OCTUP) && !btn_used[b] && ui_keys()) keys_octave(b == B_OCTUP ? 1 : -1);
    else if ((b == B_OCTDN || b == B_OCTUP) && !btn_used[b]) {
        /* (2.5.4, #13: in the page map's order, it went by the internal list: LFO last, LIB before SETUP) */
        int i, at = 0, dir = b == B_OCTUP ? 1 : -1;
        /* (MIDI and COLORS have no cell of their own in the map: they come after SETUP) */
        int here = page_cell(U.page);
        for (i = 0; i < 16; i++) if (NAV_SLOT[i] == here) at = i;
        if (U.page == PG_SETUP && dir > 0) { go_page(PG_MIDI); return; }
        if (U.page == PG_MIDI) { go_page(dir < 0 ? PG_SETUP : PG_COLOR); return; }
        if (U.page == PG_COLOR && dir < 0) { go_page(PG_MIDI); return; }
        if (U.page == PG_FX && dir > 0) { go_page(PG_VERB); return; }   /* (REVERB neither: it comes after PUNCH-IN) */
        if (U.page == PG_VERB && dir < 0) { go_page(PG_FX); return; }
        do at = (at + dir + 16) % 16; while (NAV_SLOT[at] < 0);
        go_page(dir < 0 && NAV_SLOT[at] == PG_SETUP ? PG_COLOR : dir < 0 && NAV_SLOT[at] == PG_FX ? PG_VERB : NAV_SLOT[at]);
    }
}

/* ------------------------------------------------------------ the frame */

static void help_input(uint32_t bp, uint32_t kp)
{
    if (bp & (1u << B_OCTUP)) U.help = U.help % 5 + 1;
    else if (bp & (1u << B_OCTDN)) U.help = (U.help + 3) % 5 + 1;
    else if (bp || kp) U.help = 0;
    U.full_redraw = 1;
}

#define FILL_HOLD_MS 180u                             /* (shorter: a tap, the next page) */
void ui_frame(const pl_input_t *in)
{
    static uint32_t fill_at PL_POOL;
    uint32_t bp = in->buttons & ~prev.buttons, br = ~in->buttons & prev.buttons;
    uint32_t kp = in->keys & ~prev.keys, kr = ~in->keys & prev.keys;
    uint32_t both = (1u << B_OCTDN) | (1u << B_OCTUP);
    int i;
    frame++;
    if (in->buttons || in->keys) U.last_input = now_ms;
    for (i = 0; i < NENC; i++) if (in->enc[i]) U.last_input = now_ms;

    /* OCT- + OCT+: tap both = help, hold 5 s = update mode */
    if ((in->buttons & both) == both) {
        if (!both_at) both_at = now_ms ? now_ms : 1;
        btn_used[B_OCTDN] = btn_used[B_OCTUP] = 1;
        if (now_ms - both_at > 2000u) {
            int left = (int)((5000u - (now_ms - both_at) + 999u) / 1000u);
            if (now_ms - both_at >= 5000u) plat_uboot();
            if (left != U.uboot_left) { U.uboot_left = left; U.full_redraw = 1; }
        }
        bp &= ~both;
        if (Q.fill_held & FILL_KEY) ui_fill(FILL_KEY, 0);
    } else {
        /* OCT+ held while it plays: a fill, as long as it is down (2.9); a tap still turns the page */
        if ((in->buttons >> B_OCTUP) & 1u) {
            if (!((prev.buttons >> B_OCTUP) & 1u)) fill_at = now_ms;
            else if (Q.playing && !U.help && !both_at && !btn_used[B_OCTUP] && now_ms - fill_at >= FILL_HOLD_MS) {
                btn_used[B_OCTUP] = 1;
                ui_fill(FILL_KEY, 1);
            }
        } else if (Q.fill_held & FILL_KEY) ui_fill(FILL_KEY, 0);
        if (both_at && (in->buttons & both) == 0) {
            if (now_ms - both_at < 1000u) { U.help = U.help ? 0 : 1; U.full_redraw = 1; }
            both_at = 0;
            br &= ~both;
        }
        if (U.uboot_left) { U.uboot_left = 0; U.full_redraw = 1; toast("update cancelled"); }
    }

    if (U.help) {                                     /* help pages: OCT turns, anything else closes */
        if (bp || kp) help_input(bp, kp);
        prev = *in;
        for (i = 0; i < NBTN; i++) btn_used[i] = 1;
        for (i = 0; i < NKEYS; i++) key_used[i] = 1;
        goto rest;
    }
    if (U.overlay == OV_ASK && U.ask_kind == 2 && (bp || kp || now_ms > U.overlay_until)) {
        int a = (bp >> B_SEQ) & 1u, b = (bp >> B_SAVE) & 1u;  /* the fill question: SEQ or SAVE answers */
        U.ask_kind = 0;
        U.overlay = OV_NONE;
        U.full_redraw = 1;
        if (a || b) song_fill(b);
        else toast("song kept");
        for (i = 0; i < NBTN; i++) if ((bp >> i) & 1u) btn_used[i] = 1;
        for (i = 0; i < NKEYS; i++) if ((kp >> i) & 1u) key_used[i] = 1;
        bp = 0;
        kp = 0;
    }
    if (U.overlay == OV_ASK && U.ask_kind == 3 && (bp || kp || now_ms > U.overlay_until)) {
        U.ask_kind = 0;                               /* the kit question: ENV answers, anything else keeps */
        U.overlay = OV_NONE;
        U.full_redraw = 1;
        if ((bp >> B_ENV) & 1u) kit_to_all(U.ask_arg);
        else toast("kits kept");
        for (i = 0; i < NBTN; i++) if ((bp >> i) & 1u) btn_used[i] = 1;
        for (i = 0; i < NKEYS; i++) if ((kp >> i) & 1u) key_used[i] = 1;
        bp = 0;
        kp = 0;
    }
    if (U.overlay == OV_ASK && U.ask_kind == 4 && (bp || kp || now_ms > U.overlay_until)) {
        U.ask_kind = 0;                               /* a song from the viewer page: ENV takes it */
        U.overlay = OV_NONE;
        U.full_redraw = 1;
        xf_answer((int)((bp >> B_ENV) & 1u));
        for (i = 0; i < NBTN; i++) if ((bp >> i) & 1u) btn_used[i] = 1;
        for (i = 0; i < NKEYS; i++) if ((kp >> i) & 1u) key_used[i] = 1;
        bp = 0;
        kp = 0;
    }
    if (U.overlay == OV_ASK && (bp & ~(1u << B_SAVE) || kp || now_ms > U.overlay_until)) {
        U.ask_kind = 0;                               /* any other key cancels */
        U.overlay = OV_NONE;
        toast("not saved");
        bp &= (1u << B_SAVE);
        kp = 0;
    }

    if (U.nav) {                                      /* the page map, as on the Playdate: HOME held, SELECT picks,
                                                       * letting go of HOME goes there (a white key: at once) */
        int d = in->enc[E_SELECT];
        while (d > 0) { do U.nav_sel = (U.nav_sel + 1) & 15; while (NAV_SLOT[U.nav_sel] == NAV_EMPTY); d--; }
        while (d < 0) { do U.nav_sel = (U.nav_sel + 15) & 15; while (NAV_SLOT[U.nav_sel] == NAV_EMPTY); d++; }
        if ((br & (1u << B_HOME)) || !((in->buttons >> B_HOME) & 1u)) nav_go(U.nav_sel);
        else if (bp) { U.nav = 0; U.full_redraw = 1; }
        else if (kp)
            for (i = 0; i < 16; i++)
                if (((kp >> WHITE_KEY[i]) & 1u) && NAV_SLOT[i] != NAV_EMPTY) { nav_go(i); break; }
        prev = *in;
        for (i = 0; i < NBTN; i++) btn_used[i] = 1;
        for (i = 0; i < NKEYS; i++) key_used[i] = 1;
        goto rest;
    }

    /* buttons */
    for (i = 0; i < NBTN; i++) {
        if ((bp >> i) & 1u) { btn_at[i] = now_ms; btn_used[i] = 0; button_down(i); }
    }
    for (i = 0; i < NBTN; i++)
        if ((br >> i) & 1u) button_up(i, now_ms - btn_at[i]);
    /* HOME held: the page map, on the page you are on */
    if (((in->buttons >> B_HOME) & 1u) && !btn_used[B_HOME] && now_ms - btn_at[B_HOME] >= NAV_HOLD_MS) {
        btn_used[B_HOME] = 1;
        U.nav = 1;
        U.nav_sel = 0;
        for (i = 0; i < 16; i++) if (NAV_SLOT[i] == page_cell(U.page)) U.nav_sel = i;
        U.full_redraw = 1;
    }
    /* SAVE held with an evolve variation running: it becomes a new pattern, in the next empty slot */
    if (((in->buttons >> B_SAVE) & 1u) && !btn_used[B_SAVE] && U.ask_kind == 0 && (ev_any() || U.page == PG_RANDOM) && now_ms - btn_at[B_SAVE] >= HOLD_MS) {
        int d = ev_save_new();
        char msg[32];
        btn_used[B_SAVE] = 1;
        if (d >= 0) g_fmt(msg, sizeof msg, ev_any() ? "variation > pattern %02d" : "saved as pattern %02d", d + 1);
        else if (d == -1) pl_strncpy(msg, "pattern empty", sizeof msg);
        else pl_strncpy(msg, "no empty pattern", sizeof msg);
        toast(msg);
        ui_mark_dirty();
    }
    /* SEQ held on SONG: fill the song, after a question */
    if (((in->buttons >> B_SEQ) & 1u) && U.page == PG_SONG && !btn_used[B_SEQ] && U.ask_kind == 0 && now_ms - btn_at[B_SEQ] >= HOLD_MS) {
        btn_used[B_SEQ] = 1;
        song_ask_fill();
    }
    /* ARP held on RANDOM: everything + kit */
    if (((in->buttons >> B_ENV) & 1u) && U.page == PG_SOUND && !btn_used[B_ENV] && U.ask_kind == 0 && now_ms - btn_at[B_ENV] >= HOLD_MS) {
        btn_used[B_ENV] = 1;                         /* ENV held on SOUND: the whole kit */
        kit_roll();
    }
    /* SCL held (from any page): the keyboard, on or off; the second press must not toggle it back */
    if (((in->buttons >> B_SCL) & 1u) && !btn_used[B_SCL] && now_ms - btn_at[B_SCL] >= HOLD_MS) {
        btn_used[B_SCL] = 1;
        keys_toggle_to(!ui_keys());
    }
    if (((in->buttons >> B_ARP) & 1u) && U.page == PG_RANDOM && !btn_used[B_ARP] && now_ms - btn_at[B_ARP] >= HOLD_MS) {
        btn_used[B_ARP] = 1;
        roll(1);
    }

    /* keys: presses, then releases */
    prev.buttons = in->buttons;                       /* (fx_mode reads the FX button) */
    for (i = 0; i < NKEYS; i++) {
        if (!((kp >> i) & 1u)) continue;
        key_at[i] = now_ms;
        key_used[i] = 0;
        if (keys_live()) { key_used[i] = 1; keys_note(i); prev.keys |= 1u << i; continue; }
        if (white_of[i] >= 0) white_down(white_of[i], i);
        else black_down(black_of[i], i);
        prev.keys |= 1u << i;
    }
    for (i = 0; i < NKEYS; i++) {
        if (!((kr >> i) & 1u)) continue;
        if (keys_live() && key_used[i]) continue;
        if (white_of[i] >= 0) white_up(white_of[i], i, now_ms - key_at[i]);
        else black_up(black_of[i], i, now_ms - key_at[i]);
    }
    /* FX released: every effect it held goes off */
    if (!fx_mode())
        for (i = 0; i < NFX; i++) if (!((grid_fx >> i) & 1u)) Q.fx_live[i] = 0;   /* (the Launchpad's stay) */

    /* holds: UNDO -> redo, CLEAR -> clear, a library slot -> load */
    {
        int uk = BLACK_KEY[BK_UNDO];
        if (((in->keys >> uk) & 1u) && !key_used[uk] && now_ms - key_at[uk] >= 500u) {
            key_used[uk] = 1;
            do_undo(1);
        }
    }
    if (U.page == PG_LIB && !fx_mode())
        for (i = 0; i < 16; i++) {
            int k = WHITE_KEY[i];
            if (((in->keys >> k) & 1u) && !key_used[k]) {
                if (U.hold_kind != 2 || U.hold_arg != i) { U.hold_kind = 2; U.hold_arg = i; U.hold_from = key_at[k]; }
            }
        }
    if (U.hold_kind) {
        uint32_t need = U.hold_kind == 2 ? 700u : HOLD_MS;
        U.hold_frac = pl_u2f(now_ms - U.hold_from) / pl_u2f(need);
        if (U.hold_frac >= 1.0f) {
            int kind = U.hold_kind;
            U.hold_kind = 0;
            if (kind == 1) { key_used[BLACK_KEY[BK_CLEAR]] = 1; clear_action(); }
            else { key_used[WHITE_KEY[U.hold_arg]] = 1; U.lib_sel = U.hold_arg; lib_load(U.hold_arg); }
        }
    }

    /* encoders */
    if (in->enc[E_SELECT]) {
        int d = in->enc[E_SELECT];
        if (d > 2 || d < -2) d *= 3;
        S.bpm = (uint8_t)pl_clampi(S.bpm + d, 40, 240);
        U.overlay = OV_TEMPO;
        U.overlay_until = now_ms + 1400u;
        ui_mark_dirty();
    }
    if (in->enc[E_ALGO]) {
        int d = in->enc[E_ALGO];
        if (ui_fx_held()) {                              /* FX held: what ALGORITHM turns (2.6), the 16 in a ring */
            int m = d < 0 ? -d : d;                      /* (key 16 beside the morph only when something else is on it, 2.8) */
            while (m--) do SET.algo = (uint8_t)((SET.algo + (d > 0 ? 1 : NFX)) % (NFX + 1)); while (SET.algo == 16 && fx_of(15) == FX_MORPH);
            algo_v = 0.0f;                             /* (the one it had goes off) */
            btn_used[B_FX] = 1;                          /* (letting go is no tap: no FX page) */
            set_unsaved = 1;
            U.overlay = OV_PICK;
            U.overlay_until = now_ms + 1400u;
        } else if (algo_key() < 0) {                     /* morph, as always */
            S.morph = pl_clampf(S.morph + (float)d / 24.0f, 0.0f, 1.0f);
            U.overlay = OV_MORPH;
            U.overlay_until = now_ms + 1400u;
            ui_mark_dirty();
        } else {                                         /* an effect: left off, then on and deeper */
            algo_v = pl_clampf(algo_v + (float)d / 24.0f, 0.0f, 1.0f);
            U.overlay = OV_MORPH;
            U.overlay_until = now_ms + 1400u;
        }
        U.full_redraw = 1;
    }
    if (in->enc[E_PRESETS] && fx_any_live()) {           /* an effect's key held: another effect on it (2.8) */
        int k = Q.focus_fx;
        if (k < 0 || !Q.fx_live[k]) for (k = 0; k < NFX - 1 && !Q.fx_live[k]; k++) {}
        fx_swap(k, in->enc[E_PRESETS]);
        U.swap_t = now_ms ? now_ms : 1u;
        btn_used[B_FX] = 1;
        ui_mark_dirty();
        U.full_redraw = 1;
    } else if (in->enc[E_PRESETS]) {
        int d = in->enc[E_PRESETS] > 0 ? 1 : -1, n = in->enc[E_PRESETS] > 0 ? in->enc[E_PRESETS] : -in->enc[E_PRESETS];
        undo_touch(U_SOUND, Q.cur, snd_cur());
        while (n--) lab_browse(Q.cur, snd_cur(), d);
        U.overlay = OV_PRESET;
        U.overlay_until = now_ms + 1600u;
        ui_mark_dirty();
    }
    for (i = 0; i < 4; i++)
        if (in->enc[E_K1 + i]) { knob(i, in->enc[E_K1 + i]); U.kb_focus_t = now_ms; U.kb_last = i; }
    {   /* a black key that needs a word in the band: a sound (its name), clear and undo (they want a hold).
         * Tracks show on the rail, mute on its light: they leave the band alone */
        uint32_t bk = 0;
        if (U.page != PG_LFO) for (i = BK_S1; i <= BK_S4; i++) bk |= 1u << BLACK_KEY[i];   /* (LFO: they pick a row) */
        bk |= 1u << BLACK_KEY[BK_CLEAR] | 1u << BLACK_KEY[BK_UNDO];
        if (in->keys & bk) U.ks_focus_t = now_ms;
    }

rest:
    prev = *in;
    if (U.overlay != OV_NONE && U.overlay != OV_ASK && now_ms > U.overlay_until) { U.overlay = OV_NONE; U.full_redraw = 1; }

    /* the pattern in use always has a kit of its own */
    if (!S.kown[Q.cur_slot]) S.kown[Q.cur_slot] = 1;
    if (rec && Q.playing && !fx_mode()) undo_touch(U_PATTERN, Q.cur_slot, 0);   /* a take is one undo step */
    for (i = 0; i < NTRK; i++) if (U.pad_flash[i]) { U.pad_flash[i]--; U.full_redraw = 1; }

    /* the sequencer: punch-in, recording, scheduling */
    Q.live_bits = 0;
    for (i = 0; i < NFX; i++) if (Q.fx_live[i]) Q.live_bits |= (uint16_t)(1u << i);
    if (Q.focus_fx >= 0 && !Q.fx_live[Q.focus_fx] && U.page != PG_FX) Q.focus_fx = -1;
    {   /* ALGORITHM on an effect: on above its left end (a hand on the effect wins, the engine sees to that) */
        int ak = algo_key();
        algo_k = (ak >= 0 && algo_v > 0.0f) ? ak : -1;
        if (algo_k >= 0) { algo_a = fx_algo_amount(ak, algo_v); if (!Q.fx_live[ak]) Q.fx_use[ak] = algo_a; }
    }
    Q.rec_arm = rec && Q.playing && (Q.live_bits || Q.erasing || algo_k >= 0);
    if (Q.rec_arm && (Q.live_bits || algo_k >= 0)) ui_mark_dirty();
    seq_apply_fx();
    seq_schedule(0);
    undo_tick();

    /* autosave, 4 s after the last change. Stopped: at once. Playing: in the background, one flash page
     * a frame and no erase (the audio keeps running); it needs sectors erased ahead, which happens while
     * stopped and idle (store_prep_step). Without them it waits for the stop, as before */
    /* the settings (SETUP, ALGORITHM's effect): saved once stopped and left alone for 2 s (an erase clicks) */
    if (set_unsaved && !Q.playing && !U.bg && now_ms - U.last_input >= 2000u) { set_unsaved = 0; plat_save_user(); }
    if (U.bg) {
        int r = store_bg_step();
        if (r <= 0) { U.bg = 0; if (r < 0) U.dirty = 1; }
    } else if (U.dirty && now_ms - U.last_edit > 4000u) {
        if (!Q.playing) {                         /* an erase silences ~20 ms: only once nothing was played for 2 s */
            if (now_ms - U.last_input < 2000u) goto saved;
            U.dirty = 0;
            plat_save_slot(0);
        } else if (now_ms - U.bg_try_at >= 1000u) {
            U.bg_try_at = now_ms;
            if (store_bg_start() == 0) { U.dirty = 0; U.bg = 1; }
        }
    } else if (!U.dirty && !Q.playing && now_ms - U.last_edit > 4000u && now_ms - U.last_input > 4000u &&
               now_ms - U.prep_at >= 250u) {
        U.prep_at = now_ms;
        store_prep_step();
    }
saved:
    if (U.toast_on && now_ms - U.toast_at > 1400u) { U.toast_on = 0; U.full_redraw = 1; }
    for (i = 0; i < STEPS; i++) {
        if (U.pop[i] < 99) U.pop[i]++;
        if (U.ghost[i] < 99) U.ghost[i]++;
        if (Q.lane_pop[i] < 99) Q.lane_pop[i]++;
    }
    ui_leds();
    ui_draw();
}

int ui_rec_armed(void) { return rec; }

/* ------------------------------------------------------------ LEDs */

static int playhead_step(int ch)
{
    if (!Q.playing) return -1;
    return CH[ch].shown;
}

void ui_leds(void)
{
    static const uint8_t PAGE_BTN[NPAGES] = {B_HOME, B_HOME, B_SCL, B_LFO, B_ENV, B_EDIT, B_ARP, B_FX, B_GLO, B_SEQ, B_SEQ,
                                              B_SAVE, B_GLO, B_LFO, B_GLO, B_GLO, B_FX};
    int i, w, beat;
    uint32_t sp = pl_f2u(seq_step_samples()), now = eng_now();
    uint8_t back = SET.leds ? LED_MID : LED_OFF;        /* the buttons' backlight: the printing reads on the black case (the glow is too faint) */
    for (i = 0; i < NBTN; i++) pl_leds[i] = back;
    for (; i < NLEDS; i++) pl_leds[i] = LED_GLOW;
    pl_leds[PAGE_BTN[U.page]] = LED_ON;
    if (ui_keys()) pl_leds[B_SCL] = ((now / 30000u) & 1u) ? LED_ON : LED_OFF;   /* the keyboard: SCL blinks slowly */
    beat = Q.playing && (int32_t)(now - Q.beat_at) >= 0 && now - Q.beat_at < sp;
    if (Q.playing) pl_leds[B_PLAY] = beat ? LED_MID : LED_ON;   /* playing: lit, a dip on each beat (the backlight is the mid level) */
    if (rec) pl_leds[B_REC] = Q.rec_arm ? LED_ON : LED_BREATH;
    if (Q.fill_held || (Q.fill && pattern_has_fill(Q.cur_slot))) pl_leds[B_OCTUP] = LED_ON;   /* a fill is on (2.9) */
    if (stepin()) {                                  /* step input: REC blinks; on a step page the write position too */
        int on = ((now / 6615u) & 1u) != 0;
        pl_leds[B_REC] = on ? LED_ON : LED_OFF;
    }
    /* FX: lit on its page and while an effect is held; breathing where the lane plays one; else the backlight
     * (before 2.5.3 this went over the page light: on the FX page reached by OCT or HOME it stayed dark) */
    pl_leds[B_FX] = (Q.live_bits || U.page == PG_FX || U.page == PG_VERB) ? LED_ON : (Q.shown_bits ? LED_BREATH : back);

    /* white keys */
    for (w = 0; w < 16; w++) {
        uint8_t *l = &pl_leds[NBTN + WHITE_KEY[w]];
        if (fx_mode()) {
            *l = Q.fx_live[w] ? LED_ON : ((Q.shown_bits >> w) & 1u) ? LED_MID : LED_OFF;
        } else if (U.page == PG_PATTERN) {
            *l = (Q.queued == w) ? LED_BREATH : (Q.cur_slot == w) ? LED_ON : pattern_has_notes(w) ? LED_MID : LED_OFF;
        } else if (U.page == PG_SONG) {
            *l = (S.song_on && Q.playing && Q.song_pos - 1 == w) ? LED_ON : (U.sel_slot == w) ? LED_BREATH
                 : S.song[w] ? LED_MID : LED_OFF;
        } else if (U.page == PG_LIB) {
            int bpm, pats;
            *l = (U.lib_sel == w) ? LED_BREATH : (SET.lib_open == w + 1) ? LED_ON
                 : plat_slot_info(w + 1, &bpm, &pats) ? LED_MID : LED_OFF;
        } else {
            const track_t *tr = &S.pat[Q.cur_slot].t[Q.cur];
            const step_t *st = &tr->s[w];
            int head = playhead_step(Q.cur) == w;
            if (w >= tr->len) *l = LED_OFF;
            else if (st->on) *l = head ? LED_OFF : (st->prob < 100 || st->met > 1 || step_asleep(st, Q.fill)) ? LED_MID : LED_ON;
            else *l = head ? LED_ON : (w % 4 == 0) ? LED_GLOW : LED_OFF;   /* an empty 1, 5, 9, 13: a faint glow, the count of four */
            if ((U.held_steps >> w) & 1u) *l = LED_ON;
        }
    }
    /* black keys */
    for (i = 0; i < 4; i++) {
        uint8_t *l = &pl_leds[NBTN + BLACK_KEY[BK_K + i]];
        uint32_t hit = Q.hit_at[i][CH[i].shown >= 0 ? CH[i].shown : 0];
        int flash = Q.playing && (int32_t)(now - hit) >= 0 && now - hit < sp / 2u;
        *l = ch_silent(i) ? LED_OFF : (i == Q.cur || flash) ? LED_ON : LED_GLOW;
    }
    {   /* 1..4: the sound picked; while it plays, the one you hear flashes and the picked one steps back to half */
        int p = playhead_step(Q.cur), hot = -1, run = Q.playing && !U.held_steps;
        if (run && p >= 0 && !ch_silent(Q.cur)) {
            const step_t *st = &cur_steps()[p];
            uint32_t hit = Q.hit_at[Q.cur][p];
            if (st->on && (int32_t)(now - hit) >= 0 && now - hit < sp / 2u) hot = st->snd & 3;
        }
        for (i = 0; i < 4; i++)
            pl_leds[NBTN + BLACK_KEY[BK_S1 + i]] = i == hot ? LED_ON : i == snd_cur() ? (run ? LED_MID : LED_ON) : LED_GLOW;
    }
    if (U.page == PG_LFO) {                          /* LFO: 1..4 the rows of the tab: the one picked lit, one at work mid */
        int on = lfo_group_on(ui_lfo_grp()), mu = (prev.keys >> BLACK_KEY[BK_MUTE]) & 1;   /* (MUTE held: which ones run here) */
        for (i = 0; i < 4 && mu; i++)
            pl_leds[NBTN + BLACK_KEY[BK_S1 + i]] = ((on >> i) & 1) ? LED_ON : lfo_aimed(LFO_N(ui_lfo_grp(), i)) ? LED_GLOW : LED_OFF;
        for (i = 0; i < 4 && !mu; i++)
            pl_leds[NBTN + BLACK_KEY[BK_S1 + i]] = i == ui_lfo_row() ? LED_ON : ((on >> i) & 1) ? LED_MID : LED_GLOW;
    }
    /* M C U each their own light (the LEDs have one colour): M a soft glow (lit while the track is muted),
     * C fully lit (blinking while it erases), U breathing */
    pl_leds[NBTN + BLACK_KEY[BK_MUTE]] = (CH[Q.cur].mute || Q.solo == Q.cur) ? LED_ON : LED_MID;
    pl_leds[NBTN + BLACK_KEY[BK_CLEAR]] = (U.hold_kind == 1 || Q.erasing) ? (((now / 4410u) & 1u) ? LED_ON : LED_OFF)
                                                                          : LED_ON;
    pl_leds[NBTN + BLACK_KEY[BK_UNDO]] = LED_BREATH;
    if (stepin() && !ui_keys()) {                    /* step input on a step page: the write position blinks */
        pl_leds[NBTN + WHITE_KEY[ui_stepin_pos()]] = ((now / 6615u) & 1u) ? LED_ON : LED_OFF;
        pl_leds[NBTN + BLACK_KEY[BK_UNDO]] = LED_ON;
    }
    if (ui_keys() && !fx_mode()) {                   /* the keyboard: the white keys lit, the C keys brighter, the last note on */
        for (i = 0; i < NKEYS; i++) pl_leds[NBTN + i] = white_of[i] >= 0 ? ((i - 7) % 12 == 0 ? LED_ON : LED_MID) : LED_GLOW;
        for (i = 0; i < NKEYS; i++) if ((prev.keys >> i) & 1u) pl_leds[NBTN + i] = LED_ON;
    }
}
