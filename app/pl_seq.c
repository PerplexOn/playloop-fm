/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the sequencer, the punch-in effects, sounds and undo. A port of PlayLoop's
 * main.lua (the parts that are not drawing). Notes are scheduled ahead of the engine's clock and
 * played sample-accurately by pl_engine.c. */
#include "pl_app.h"
#include "pl_port.h"
#include "pl_gfx.h"

static void fxq_push(uint32_t t, uint16_t bits);

song_t S PL_POOL;
chan_t CH[NTRK];
settings_t SET;
sound_t USER[NUSER] PL_POOL;
uint8_t user_used[NUSER];
seq_t Q;
pl_rng_t RNG = {0x2545F491u};

const int8_t RATCHETS[5] = {1, 2, 3, 4, 6};
const int8_t COND[7][2] = {{1, 0}, {2, 0}, {2, 1}, {4, 0}, {4, 1}, {4, 2}, {4, 3}};
static const int8_t DEF_VOL[NTRK] = {7, 6, 5, 5};
static const int8_t KIT_TO[NTRK][4] = {{2, 3, 0, 1}, {1, 0, 3, 2}, {1, 3, 0, 0}, {2, 3, 0, 1}};
static const int8_t SKIPS[5] = {-2, -1, 1, 2, 4};

/* ------------------------------------------------------------ steps */

step_t step_default(int ch)
{
    step_t s;
    s.on = 1;
    s.vol = DEF_VOL[ch & 3];
    s.len = 6; s.pit = 0; s.bnd = 4; s.bln = 6; s.snd = 0;
    s.dly = 0; s.pan = 0; s.met = 1; s.mph = 0; s.prob = 100; s.rat = 1;
    return s;
}

int cond_index(const step_t *st)
{
    int c;
    for (c = 0; c < 7; c++)
        if (COND[c][0] == st->met && COND[c][1] == st->mph) return c;
    return 0;
}
void cond_set(step_t *st, int c)
{
    c = pl_clampi(c, 0, 6);
    st->met = COND[c][0];
    st->mph = COND[c][1];
}

void step_place(int idx)
{
    step_t st = CH[Q.cur].last;
    undo_touch(U_TRACK, Q.cur_slot, Q.cur);
    st.on = 1;
    st.dly = 0; st.met = 1; st.mph = 0; st.prob = 100; st.rat = 1;
    S.pat[Q.cur_slot].t[Q.cur].s[idx] = st;
    if (!Q.playing) seq_trigger(Q.cur, &st, eng_now(), 1.0f);
}

/* ------------------------------------------------------------ effects */

int fx_list_index(int k, float a)
{
    const fxdef_t *d = &FXDEF[k];
    return pl_clampi((int)(a * d->nlist), 0, d->nlist - 1);
}

float fx_value_of(int k, float a)
{
    const fxdef_t *d = &FXDEF[k];
    if (d->kind == 0) return d->list[fx_list_index(k, a)];
    if (d->kind == 2) return d->lo * pl_powf(d->hi / d->lo, a);
    return d->lo + a * (d->hi - d->lo);
}

float fx_value(int k)
{
    return fx_value_of(k, Q.fx_live[k] ? S.fxamt[k] : Q.fx_use[k]);
}

static float fx_default_amt(int k)
{
    const fxdef_t *d = &FXDEF[k];
    int i;
    if (d->kind == 0) {
        int idx = 0;
        for (i = 0; i < d->nlist; i++) if (d->list[i] == d->def) idx = i;
        return ((float)idx + 0.5f) / (float)d->nlist;
    }
    if (d->kind == 2) return pl_log2f(d->def / d->lo) / pl_log2f(d->hi / d->lo);
    return (d->def - d->lo) / (d->hi - d->lo);
}

void fx_text(int k, char *buf, int cap)
{
    const fxdef_t *d = &FXDEF[k];
    float a = Q.fx_live[k] ? S.fxamt[k] : Q.fx_use[k], v = fx_value_of(k, a);
    char t[16];
    if (d->txt) { pl_strncpy(buf, d->txt[fx_list_index(k, a)], (size_t)cap); return; }
    if (d->bi) {                         /* filter: low pass left of the middle, high pass right */
        if (v < -4.0f) g_fmt(buf, cap, "low %d", (int)(-v));
        else if (v > 4.0f) g_fmt(buf, cap, "high %d", (int)v);
        else pl_strncpy(buf, "off", (size_t)cap);
        return;
    }
    if (d->dec1) {
        int t10 = (int)(v * 10.0f + 0.5f);
        g_fmt(buf, cap, "%d.%d%s", t10 / 10, t10 % 10, d->unit);
        return;
    }
    {
        int iv = (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
        if (d->sign) g_fmt(t, sizeof t, "%+d", iv); else g_itoa(iv, t);
        g_fmt(buf, cap, "%s%s", t, d->unit);
    }
}

int fx_bend(int k, float delta)
{
    float before = fx_value_of(k, S.fxamt[k]);
    S.fxamt[k] = pl_clampf(S.fxamt[k] + delta, 0.0f, 1.0f);
    return FXDEF[k].kind == 0 && fx_value_of(k, S.fxamt[k]) != before;
}

uint16_t fx_engine_mask(uint16_t bits)
{
    uint16_t m = 0;
    int k;
    for (k = 0; k < NFX; k++)
        if ((bits >> k) & 1u) m |= FXDEF[k].eng;
    return m;
}

/* ------------------------------------------------------------ sound */

/* ------------------------------------------------------------ an outside MIDI clock (2.0)
 * Sync FOLLOW / BT FOLLOW: start, stop and the tempo come from outside (USB, or the Bluetooth link). The ticks'
 * times (samples, as they came) are followed by a small phase-locked loop: X.p where the last tick should have been,
 * X.t a tick's length (first the mean of the first 24, as FOMAJAM's clock.c; then each tick's error moves the
 * place a tenth and the length a little), so the bursts Bluetooth hands them over in average out. Each step is scheduled where its tick lies on that line (the
 * step k is tick 6k), never more than a quarter step off the plain tempo; a second without a tick: on at the last
 * tempo. The sound is never stretched, only the steps placed. */
static struct {
    uint8_t live;                        /* ticks are coming */
    uint32_t n, k, last;                 /* ticks since the start; how many were averaged; the last one's time */
    float t, p;                          /* a tick's length (samples); where tick n lies (from base) */
    uint32_t base;                       /* the outside start's time */
    uint32_t lost;                       /* ticks the last gap was counted as lost (taken back if the next is long too) */
} X PL_POOL;                             /* (main loop only: the pool, RAM is short) */

static void start_here(void);
int seq_following(void) { return SET.sync == 3 || SET.sync == 5; }
float seq_ext_bpm(void) { return seq_following() && X.live && X.k >= 2u && X.t > 0.0f ? eng_sr() * 60.0f / (X.t * 24.0f) : 0.0f; }

float seq_step_samples(void)
{
    if (seq_following() && X.k >= 2u && X.t > 0.0f) return X.t * 6.0f;   /* (the last tempo, also when it stopped coming) */
    return eng_sr() * 60.0f / (float)S.bpm / 4.0f;
}

void seq_clock_in(uint8_t st, uint32_t at)
{
    if (!seq_following()) { X.live = 0; X.k = 0; return; }
    if (st == 0xF8u) {
        int32_t d = (int32_t)(at - X.last);
        float rel = (float)(int32_t)(at - X.base);
        uint32_t m = 1u;                 /* how many ticks this one stands for (1: none lost) */
        X.n++;
        if (SET.sync == 3 && X.live && X.k >= 24u && X.t > 0.0f && d >= 0 && (float)d < eng_sr()) {
            /* MIDI IN (stamped as they came): a clean gap of two ticks or more, on a steady tempo, is ticks lost
             * on the way (an overrun). Counted, so the steps stay on the leader's ticks; uncounted, each lost tick
             * put every step after it one tick late, for good (1.4.3: "drifting"). The gap and the place must both
             * say the same whole number; and the next gap must be a plain one, else it was the tempo that
             * dropped: the count is taken back and the tempo learnt anew. (Bluetooth: bursts, not counted.) */
            float g = (float)d / X.t, q = (rel - X.p) / X.t;
            if (X.lost && g >= 1.6f) {
                X.n -= X.lost;
                X.k = 0;
            } else if (g >= 1.6f) {
                uint32_t r = (uint32_t)(g + 0.5f);
                float dg = g - (float)r, dq = q - (float)r;
                if (r <= 96u && dg < 0.3f && dg > -0.3f && dq < 0.35f && dq > -0.35f) {
                    m = r;
                    X.n += m - 1u;
                }
            }
        }
        X.lost = m - 1u;
        if (X.live && d >= 0 && (float)d < eng_sr() && (X.t <= 0.0f || (float)d < X.t * (3.0f + (float)(m - 1u)))) {
            /* Repeated BLE timestamps can exhaust learning at zero. A valid
             * positive interval must restart acquisition rather than the PLL. */
            if (SET.sync == 5 && X.t <= 0.0f && d > 0) X.k = 0;
            if (X.k < 24u) {             /* the first 24: their mean, the place as it came */
                X.k++;
                X.t += ((float)d / (float)m - X.t) / (float)X.k;
                X.p = rel;
            } else {                     /* then the loop */
                float pred = X.p + X.t * (float)m, e = rel - pred;
                if (e > X.t * 12.0f || e < -X.t * 12.0f) X.p = rel;   /* (half a beat off: taken as it is) */
                else { X.p = pred + e * 0.1f; X.t += e * 0.002f; }
            }
        } else {
            X.k = 0;
            X.t = X.t > 0.0f ? X.t : 0.0f;
            X.p = rel;
        }
        X.live = 1;
        X.last = at;
    } else if (st == 0xFAu || st == 0xFBu) {   /* start (continue: from the top too) */
        X.base = at;
        X.n = 0;
        X.lost = 0;
        X.p = -(X.t > 0.0f ? X.t : 0.0f);        /* the first tick comes with the start: tick 1 at base */
        start_here();
        Q.next_sample = at;                      /* the first step at once (it is due) */
    } else if (st == 0xFCu) {
        if (Q.playing) seq_stop();
    }
}

/* the time of the step after this one: on the outside clock's line while it comes */
static uint32_t ext_step_time(uint32_t prev, float plain)
{
    float want, d;
    if (!seq_following() || !X.live || X.k < 2u || X.t <= 0.0f) return 0u;
    if ((int32_t)(eng_now() - X.last) > (int32_t)eng_sr()) { X.live = 0; X.k = 0; return 0u; }   /* gone */
    want = X.p + ((float)(Q.tick_count * 6u + 1u) - (float)X.n) * X.t;   /* (tick_count: the step to come) */
    d = want - (float)(int32_t)(prev - X.base);
    d = pl_clampf(d, plain * 0.75f, plain * 1.25f);
    return pl_f2u(d < 1.0f ? 1.0f : d);
}

void seq_trigger(int i, const step_t *st, uint32_t when, float vm)
{
    float pit = (float)st->pit, dec = pl_powf(1.3f, (float)(st->len - 6)), amt = (float)st->bnd / 4.0f, xfm = 0.0f;
    const shape_t *k = &SHAPE(i, st->snd & 3);
    float tune = k->tune, dk = k->dec, tone = k->tone, m = S.morph;
    int to = k->to;
    if (Q.fx_on[FX_HALF]) { pit += fx_value(FX_HALF); dec *= 2.0f; }
    if (Q.fx_on[FX_FM]) xfm = fx_value(FX_FM) / 100.0f;
    if (Q.fx_on[FX_PITCH]) pit += pl_floorf(fx_value(FX_PITCH) + 0.5f);   /* every voice up or down */
    if (Q.fx_on[FX_MORPH]) m = fx_value(FX_MORPH) / 100.0f;               /* held, not turned */
    if (m > 0.0f && to != st->snd) {
        const shape_t *b = &SHAPE(i, to & 3);
        tune += (b->tune - tune) * m;
        dk += (b->dec - dk) * m;
        tone += (b->tone - tone) * m;
    } else {
        m = 0.0f;
    }
    {
        float v = (float)st->vol / 8.0f;
        eng_trigger(i, st->snd, when, v * pl_exp2f(0.5f * pl_log2f(v)) * vm /* (vol/8)^1.5 */,
                    pit + tune, dec * pl_powf(1.2f, dk), amt, pl_powf(1.3f, (float)(st->bln - 6)),
                    (float)st->pan / 4.0f, xfm, tone / 10.0f, to, m, Q.cur_slot);
    }
}

static int8_t hit_vol;                           /* a velocity pad's hit: its volume 1..8 (0: the track's own) */
void seq_hit_vol(int v) { hit_vol = (int8_t)(v < 0 ? 0 : v > 8 ? 8 : v); }

void seq_audition(int ch, int snd)
{
    step_t st = CH[ch].last;
    st.snd = (int8_t)snd;
    if (hit_vol) st.vol = hit_vol;
    seq_trigger(ch, &st, eng_now(), 1.0f);
}

/* the engine reads the sounds straight from S.kit when a note fires (eng_set_kit_source): an edit is heard
 * on the next hit. These stay as the places where a sound changes. */
void kit_send(int ch, int snd) { (void)ch; (void)snd; }
void kit_send_slot(int n) { (void)n; }
void kit_send_all(void) { eng_set_kit_source(S.kit, (int)sizeof(sound_t), (int)((const char *)S.kit[0][0][0].p - (const char *)&S.kit[0][0][0])); }

/* pattern n comes up (played, shown or selected): one without a kit of its own takes a copy of the kit
 * in use, the way PlayLoop 1.1 carries the kit to an empty pattern */
void seq_enter_slot(int n, int before)
{
    if (n < 0 || n >= SLOTS || S.kown[n]) return;
    if (before < 0 || before >= SLOTS || before == n) before = 0;
    pl_memcpy(S.kit[n], S.kit[before], sizeof S.kit[n]);
    pl_memcpy(S.shape[n], S.shape[before], sizeof S.shape[n]);
    S.kown[n] = 1;
    kit_send_slot(n);
}

int ch_silent(int ch)
{
    if (Q.solo >= 0) return Q.solo != ch;
    return CH[ch].mute;
}

uint32_t seq_swing_of(uint32_t tick)
{
    if (!(tick & 1u) || S.swing <= 50) return 0;
    return pl_f2u((float)(S.swing - 50) / 50.0f * seq_step_samples());
}

sound_t lab_factory(int n)
{
    sound_t v;
    int k;
    n = pl_clampi(n, 0, LAB_NF - 1);
    pl_strncpy(v.name, LAB_F[n].name, NAME_N);
    for (k = 0; k < ENG_NPARAM; k++) v.p[k] = LAB_F[n].p[k];
    return v;
}

int lab_family(char f) { return f == 'K' ? 0 : f == 'S' ? 1 : f == 'H' ? 2 : 3; }
int lab_first(int fam)
{
    int n;
    for (n = 0; n < LAB_NF; n++)
        if (lab_family(LAB_F[n].fam) == fam) return n;
    return 0;
}

void kit_default(void)                   /* the factory kit in every pattern; only the first owns it */
{
    int i, s, n;
    for (i = 0; i < NTRK; i++)
        for (s = 0; s < 4; s++) {
            S.kit[0][i][s] = lab_factory(lab_first(i) + s);
            S.shape[0][i][s].tune = 0; S.shape[0][i][s].dec = 0; S.shape[0][i][s].tone = 0;
            S.shape[0][i][s].to = KIT_TO[i][s];
        }
    for (n = 1; n < SLOTS; n++) {
        pl_memcpy(S.kit[n], S.kit[0], sizeof S.kit[0]);
        pl_memcpy(S.shape[n], S.shape[0], sizeof S.shape[0]);
    }
    pl_memset(S.kown, 0, sizeof S.kown);
    S.kown[0] = 1;
}

void mix_send(void)
{
    float v = (float)S.mix.vol / 80.0f;
    int c;
    eng_set_mix(v > 0.0f ? pl_powf(v, 1.6f) : 0.0f, S.mix.comp / 100.0f, S.mix.drive / 100.0f, S.mix.verb / 100.0f);
    for (c = 0; c < NTRK; c++) {
        const tmix_t *t = &S.tmix[c];
        float g = (float)t->lev / 100.0f;
        eng_set_track(c, g > 0.0f ? pl_powf(g, 1.6f) : 0.0f, (float)t->pan / 8.0f, t->drive / 100.0f, t->verb / 100.0f);
    }
}

void tmix_default(void)
{
    int c;
    for (c = 0; c < NTRK; c++) { S.tmix[c].lev = 100; S.tmix[c].pan = 0; S.tmix[c].drive = 0; S.tmix[c].verb = 100; }
}

/* ------------------------------------------------------------ patterns */

int pattern_has_notes(int slot)
{
    int i, s;
    for (i = 0; i < NTRK; i++)
        for (s = 0; s < STEPS; s++)
            if (S.pat[slot].t[i].s[s].on) return 1;
    return 0;
}

static void track_init(track_t *t)
{
    pl_memset(t, 0, sizeof *t);
    t->len = STEPS;
    t->div = 1;
}

void pattern_clear(int slot)
{
    int i;
    for (i = 0; i < NTRK; i++) track_init(&S.pat[slot].t[i]);
    pl_memset(S.pat[slot].fx, 0, sizeof S.pat[slot].fx);
}

void pattern_copy(int dst, int src)      /* the notes and the kit */
{
    S.pat[dst] = S.pat[src];
    pl_memcpy(S.kit[dst], S.kit[src], sizeof S.kit[dst]);
    pl_memcpy(S.shape[dst], S.shape[src], sizeof S.shape[dst]);
    S.kown[dst] = S.kown[src];
    kit_send_slot(dst);
}

void track_clear(int slot, int ch)
{
    int s;
    for (s = 0; s < STEPS; s++) S.pat[slot].t[ch].s[s].on = 0;
}

void song_new(void)
{
    int n, k;
    for (n = 0; n < SLOTS; n++) { pattern_clear(n); S.song[n] = 0; S.rep[n] = 1; }
    S.song_on = 0;
    S.swing = 50;
    S.bpm = 120;
    for (k = 0; k < NFX; k++) S.fxamt[k] = fx_default_amt(k);
    S.mix.vol = 80; S.mix.comp = 0; S.mix.drive = 0; S.mix.verb = 0;
    tmix_default();
    S.morph = 0.0f;
    kit_default();
}

/* ------------------------------------------------------------ the sequencer */

void seq_init(void)
{
    int i;
    pl_memset(&Q, 0, sizeof Q);
    Q.queued = -1;
    Q.focus_fx = -1;
    Q.solo = -1;
    for (i = 0; i < NTRK; i++) Q.live_skip[i] = -1;
    for (i = 0; i < 16; i++) { Q.ring_t[i] = 0; Q.ring_slot[i] = -1; }
    Q.look = pl_f2u(eng_sr() * 0.06f);
    for (i = 0; i < NTRK; i++) {
        CH[i].mute = 0;
        CH[i].pos = -1; CH[i].loop = 0; CH[i].shown = -1; CH[i].apos = 0;
        CH[i].last = step_default(i);
    }
    for (i = 0; i < STEPS; i++) Q.lane_pop[i] = 99;
    for (i = 0; i < NFX; i++) Q.fx_use[i] = S.fxamt[i];
}

static void start_here(void)
{
    int i;
    for (i = 0; i < NTRK; i++) { CH[i].pos = -1; CH[i].loop = 0; CH[i].shown = -1; }
    Q.tick_count = 0;
    Q.song_pos = Q.run_from;
    Q.song_left = 0;
    Q.hold_mode = 0;
    Q.next_sample = eng_now() + Q.look;
    Q.frac = 0.0f;
    Q.playing = 1;
}

/* start (PLAY, or a song loaded while it plays). Following an outside clock that runs: not from step 1 at once,
 * which would lose the leader's count (the steps were placed by it, and slid away for seconds: 1.4.3), but on the
 * leader's next bar line, every track on its step 1 there (silent until then, at most a bar) */
void seq_start(void)
{
    start_here();
    if (seq_following() && X.live && X.k >= 2u && X.t > 0.0f &&
        (int32_t)(eng_now() - X.last) < (int32_t)eng_sr()) {
        float rel = (float)(int32_t)(Q.next_sample - X.base);            /* the earliest a step can come */
        float n = (float)X.n + (rel - X.p) / X.t;                         /* the leader's tick there */
        uint32_t tc = n <= 1.0f ? 0u : (uint32_t)((n - 1.0f) / 6.0f) + 1u;   /* the step after it */
        tc = (tc + STEPS - 1u) / STEPS * STEPS;                            /* the next bar line */
        Q.tick_count = tc;
        Q.next_sample = X.base + pl_f2u(X.p + ((float)(tc * 6u + 1u) - (float)X.n) * X.t);
    }
}

void seq_stop(void)
{
    if (Q.playing) eng_midi_clock_stop();
    Q.playing = 0;
}
void seq_toggle(void) { if (Q.playing) seq_stop(); else seq_start(); }

static void tick(uint32_t t)
{
    pattern_t *pat;
    int bpos, live, mode, anchor = 0, since, rep_len, ratchet, skip = 0, i, k;
    uint32_t sw;
    uint16_t bits = 0;
    float dur;

    if (Q.tick_count % STEPS == 0) {               /* bar line: change pattern here */
        int before = Q.cur_slot;
        if (S.song_on && Q.song_left > 1 && Q.song_pos > 0 && S.song[Q.song_pos - 1] > 0) {
            Q.song_left--;                         /* this position plays again (1.1: repeats) */
        } else if (S.song_on) {
            for (k = 1; k <= SLOTS; k++) {
                int j = (Q.song_pos + k - 1) % SLOTS;   /* 0-based position */
                if (S.song[j] > 0) {
                    Q.song_pos = j + 1;
                    Q.cur_slot = S.song[j] - 1;
                    Q.song_left = S.rep[j] ? S.rep[j] : 1;
                    break;
                }
            }
        } else if (Q.queued >= 0) {
            Q.cur_slot = Q.queued;
            Q.queued = -1;
        }
        if (Q.cur_slot != before) {
            /* a new pattern starts every track on its step 1: tracks shorter than 16 (polymeter) run on
             * within a pattern, but must not carry their offset into the next one */
            for (i = 0; i < NTRK; i++) { CH[i].pos = -1; CH[i].loop = 0; }
            Q.slot_pop = 0;
            seq_enter_slot(Q.cur_slot, before);
        }
    }

    if (Q.tick_count % STEPS == 0) ev_bar(Q.tick_count / STEPS);   /* evolve: a new variation, a fill */

    /* punch-in automation: record the held fx, erase, or play the lane back */
    pat = &S.pat[Q.cur_slot];
    bpos = (int)(Q.tick_count % STEPS);
    Q.bar_shown = bpos;
    live = Q.live_bits != 0;
    if (Q.rec_arm) {
        if (Q.erasing) {
            if (pat->fx[bpos].mask) Q.lane_pop[bpos] = 0;
            pat->fx[bpos].mask = 0;
        } else if (live) {
            fxstep_t *e = &pat->fx[bpos];
            e->mask = 0;
            for (k = 0; k < NFX; k++)
                if (Q.fx_live[k]) {
                    e->mask |= (uint16_t)(1u << k);
                    e->amt[k] = (uint8_t)(S.fxamt[k] * 255.0f + 0.5f);
                }
            Q.lane_pop[bpos] = 0;
        }
    }
    for (k = 0; k < NFX; k++) {
        int on;
        float a;
        if (live) { on = Q.fx_live[k]; a = S.fxamt[k]; }
        else {
            on = (pat->fx[bpos].mask >> k) & 1u;
            a = on ? pat->fx[bpos].amt[k] / 255.0f : S.fxamt[k];
        }
        Q.fx_on[k] = (uint8_t)on;
        Q.fx_use[k] = a;
        if (on) bits |= (uint16_t)(1u << k);
    }
    fxq_push(t, bits);

    /* 1 = roll, 2 = repeat, 3 = half; the real position keeps running underneath */
    mode = Q.fx_on[FX_ROLL] ? 1 : Q.fx_on[FX_REP] ? 2 : Q.fx_on[FX_HALF] ? 3 : 0;
    if (mode != Q.hold_mode) {
        Q.hold_mode = mode;
        Q.hold_start = (int)Q.tick_count;
        anchor = 1;
    }
    since = (int)Q.tick_count - Q.hold_start;
    rep_len = (int)fx_value(FX_REP);
    ratchet = mode == 1 ? (int)fx_value(FX_ROLL) : 1;
    if (mode == 0 && Q.fx_on[FX_SKIP] && pl_rng_range(&RNG, 1, 100) <= (int)fx_value(FX_SKIP))
        skip = SKIPS[pl_rng_range(&RNG, 0, 4)];    /* like a record that jumps */

    dur = seq_step_samples();
    sw = seq_swing_of(Q.tick_count);
    Q.ring_head = (Q.ring_head + 1) & 15;
    Q.ring_t[Q.ring_head] = t + sw;
    Q.ring_slot[Q.ring_head] = (int8_t)Q.cur_slot;
    for (i = 0; i < NTRK; i++) {
        chan_t *ch = &CH[i];
        track_t *tr = &pat->t[i];
        /* fine units: a track at 1/32 (mul 2) steps twice a tick, its second step half a sixteenth later;
         * e counts its steps since a punch-in started, so the punch-ins keep their meaning in steps */
        int div = trk_div(tr), mul = trk_mul(tr), len = tr->len ? tr->len : STEPS, sub;
        int on_grid = Q.tick_count % (uint32_t)div == 0;
        float sdur = dur / (float)mul;               /* one step of this track (at div 1) */
        for (sub = 0; sub < mul; sub++) {
            int play, fire = on_grid, e = since * mul + sub;
            if (on_grid) {
                ch->pos++;
                if (ch->pos >= len) { ch->pos = 0; ch->loop++; }
            }
            if (sub == 0) Q.ring_pos[Q.ring_head][i] = (int8_t)(on_grid ? ch->pos : -1);
            if (sub == 0 && Q.live_skip[i] == (int)Q.tick_count) {   /* played live a moment ago: not twice */
                Q.live_skip[i] = -1;
                fire = 0;
            }
            if (anchor && sub == 0) ch->apos = ch->pos > 0 ? ch->pos : 0;
            play = ch->pos < 0 ? 0 : ch->pos;
            if (skip) {
                play = ((ch->pos + skip) % len + len) % len;
            } else if (mode == 1) {
                fire = e % div == 0;
                play = ch->apos % len;
            } else if (mode == 2) {
                fire = e % div == 0;
                play = (ch->apos + (e / div) % (rep_len > 0 ? rep_len : 1)) % len;
            } else if (mode == 3) {
                fire = e % (div * 2) == 0;
                play = (ch->apos + e / (div * 2)) % len;
            }
            ch->shown = play;
            if (fire && !Q.sync_silent) {
                const step_t *st = Q.ev_amt ? ev_step(i, tr, play, len) : &tr->s[play];
                if (st && st->on && !ch_silent(i) && (st->met <= 1 || ch->loop % st->met == st->mph) &&
                    (st->prob >= 100 || pl_rng_range(&RNG, 1, 100) <= st->prob)) {
                    uint32_t when = t + sw + pl_f2u((float)sub * sdur + (float)st->dly * sdur / 8.0f);
                    int r = ratchet > 1 ? ratchet : (st->rat > 1 ? st->rat : 1);   /* the live roll beats the step's own */
                    if (r > 1) {                       /* ratchet: r hits inside one step, fading a little */
                        float span = sdur * div / r, fall = ratchet > 1 ? 0.07f : 0.04f;
                        for (k = 0; k < r; k++)
                            seq_trigger(i, st, when + pl_f2u((float)k * span), 1.0f - (float)k * fall);
                    } else {
                        seq_trigger(i, st, when, 1.0f);
                    }
                    Q.hit_at[i][play] = when;
                }
            }
        }
    }
    if (Q.tick_count % 4 == 0) Q.beat_at = t;
    if (SET.sync == 1 && Q.tick_count % 2 == 0) eng_sync_pulse(t);
    if (!seq_following()) {             /* MIDI clock out: 6 ticks a step (start before the first) */
        float span = seq_step_samples() / 6.0f;
        if (Q.tick_count == 0) eng_midi_clock(t, 0xFA);
        for (k = 0; k < 6; k++) eng_midi_clock(t + pl_f2u((float)k * span), 0xF8);
    }
    Q.tick_count++;
}

/* live recording (1.1, as PlayLoop's d-pad drums): the hit is heard at once and lands on the nearest step
 * of its track, the one that sounded a moment ago or the next one; an empty step gets the track's last
 * note, a step already set just plays (the sequencer has it) */
int seq_live_pad(int ch)
{
    uint32_t now = eng_now();
    int32_t best_d = 0x7FFFFFFF;
    int best = -1, k, slot, pos, future = 0;
    track_t *tr = &S.pat[Q.cur_slot].t[ch];
    int div = trk_div(tr), mul = trk_mul(tr), len = tr->len ? tr->len : STEPS;
    step_t *st;
    for (k = 0; k < 16; k++) {
        int32_t d;
        if (Q.ring_slot[k] < 0 || Q.ring_pos[k][ch] < 0) continue;
        d = (int32_t)(Q.ring_t[k] - now);
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best = k; }
    }
    if (Q.tick_count % (uint32_t)div == 0 && !(Q.tick_count % STEPS == 0 && (S.song_on || Q.queued >= 0))) {
        int32_t d = (int32_t)(Q.next_sample + seq_swing_of(Q.tick_count) - now);
        if (d < 0) d = -d;
        if (d < best_d) future = 1;               /* the next step, not scheduled yet */
    }
    if (future) { slot = Q.cur_slot; pos = (CH[ch].pos + 1) % len; }
    else if (best >= 0) {
        slot = Q.ring_slot[best]; pos = Q.ring_pos[best][ch];
        if (mul > 1 && (int32_t)(now - Q.ring_t[best]) > (int32_t)(seq_step_samples() / 4.0f))
            pos = (pos + 1) % len;                /* 1/32: the second step of that sixteenth */
    }
    else { seq_audition(ch, CH[ch].last.snd & 3); return 0; }
    st = &S.pat[slot].t[ch].s[pos];
    if (st->on) return 0;                         /* a note is there already: the sequencer plays it */
    *st = CH[ch].last;
    st->on = 1; st->dly = 0; st->met = 1; st->mph = 0; st->prob = 100; st->rat = 1;
    if (hit_vol) st->vol = hit_vol;               /* how hard it was hit (Launchpad Pro) */
    if (future) Q.live_skip[ch] = (int)Q.tick_count;
    seq_trigger(ch, st, now, 1.0f);
    return 1;
}

void seq_schedule(uint32_t extra)
{
    uint32_t now, horizon;
    if (!Q.playing) return;
    now = eng_now();
    if ((int32_t)(Q.next_sample - (now - pl_f2u(eng_sr() * 0.2f))) < 0) {   /* after a long stall */
        Q.next_sample = now;
        Q.frac = 0.0f;
    }
    horizon = now + Q.look + extra;
    while ((int32_t)(Q.next_sample - horizon) < 0) {
        float acc;
        uint32_t whole;
        float plain = seq_step_samples();
        tick(Q.next_sample);
        whole = ext_step_time(Q.next_sample, plain);   /* following: where the outside clock puts the next step */
        if (whole) { Q.next_sample += whole; Q.frac = 0.0f; continue; }
        acc = Q.frac + plain;
        whole = pl_f2u(acc);
        Q.frac = acc - (float)whole;
        Q.next_sample += whole;
    }
}

/* ------------------------------------------------------------ the fx queue */
/* recorded fx are scheduled ahead like notes; this queue releases them at their time */
static uint32_t fxq_t[32];
static uint16_t fxq_b[32];
static uint8_t fxq_ok[32];
static int fxq_head;
static uint32_t fxq_due_t;
static uint16_t fxq_due;
static int fxq_has;

static void fxq_push(uint32_t t, uint16_t bits)
{
    fxq_head = (fxq_head + 1) & 31;
    fxq_t[fxq_head] = t;
    fxq_b[fxq_head] = bits;
    fxq_ok[fxq_head] = 1;
}

void seq_apply_fx(void)
{
    uint32_t now = eng_now();
    uint16_t bits;
    int n;
    for (n = 0; n < 32; n++) {
        uint32_t t = fxq_t[n];
        if (!fxq_ok[n]) continue;
        if ((int32_t)(t - now) <= 0 && (!fxq_has || (int32_t)(t - fxq_due_t) > 0)) {
            fxq_due_t = t; fxq_due = fxq_b[n]; fxq_has = 1;
        }
    }
    if (!Q.playing) { fxq_due = 0; fxq_has = 0; pl_memset(fxq_ok, 0, sizeof fxq_ok); }
    bits = Q.live_bits ? Q.live_bits : fxq_due;
    Q.shown_bits = bits;
    eng_set_fx(fx_engine_mask(bits));
    eng_set_filter(((bits >> FX_FILTER) & 1u) ? fx_value(FX_FILTER) / 100.0f : 0.0f);
    eng_set_tempo((float)S.bpm);
    eng_set_fx_values(fx_value(FX_CRUSH) / 100.0f, fx_value(FX_TAPE), (int)fx_value(FX_REV),
                      fx_value(FX_FUZZ) / 100.0f, (int)fx_value(FX_ECHO), fx_value(FX_SPEW) / 100.0f,
                      fx_value(FX_RING), (int)fx_value(FX_SWEEP), Q.next_sample, seq_step_samples());
}
