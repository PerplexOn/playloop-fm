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
    s.dly = 0; s.pan = 0; s.met = 1; s.mph = 0; s.prob = 100;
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
    st.dly = 0; st.met = 1; st.mph = 0; st.prob = 100;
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

float seq_step_samples(void) { return eng_sr() * 60.0f / (float)S.bpm / 4.0f; }

void seq_trigger(int i, const step_t *st, uint32_t when, float vm)
{
    float pit = (float)st->pit, dec = pl_powf(1.3f, (float)(st->len - 6)), amt = (float)st->bnd / 4.0f, xfm = 0.0f;
    const shape_t *k = &S.shape[i][st->snd & 3];
    float tune = k->tune, dk = k->dec, tone = k->tone, m = S.morph;
    int to = k->to;
    if (Q.fx_on[FX_HALF]) { pit += fx_value(FX_HALF); dec *= 2.0f; }
    if (Q.fx_on[FX_FM]) xfm = fx_value(FX_FM) / 100.0f;
    if (Q.fx_on[FX_PITCH]) pit += pl_floorf(fx_value(FX_PITCH) + 0.5f);   /* every voice up or down */
    if (Q.fx_on[FX_MORPH]) m = fx_value(FX_MORPH) / 100.0f;               /* held, not turned */
    if (m > 0.0f && to != st->snd) {
        const shape_t *b = &S.shape[i][to & 3];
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
                    (float)st->pan / 4.0f, xfm, tone / 10.0f, to, m);
    }
}

void seq_audition(int ch, int snd)
{
    step_t st = CH[ch].last;
    st.snd = (int8_t)snd;
    seq_trigger(ch, &st, eng_now(), 1.0f);
}

void kit_send(int ch, int snd) { eng_set_patch(ch, snd, S.kit[ch][snd].p); }
void kit_send_all(void)
{
    int i, s;
    for (i = 0; i < NTRK; i++)
        for (s = 0; s < 4; s++) kit_send(i, s);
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

void kit_default(void)
{
    int i, s;
    for (i = 0; i < NTRK; i++)
        for (s = 0; s < 4; s++) {
            S.kit[i][s] = lab_factory(lab_first(i) + s);
            S.shape[i][s].tune = 0; S.shape[i][s].dec = 0; S.shape[i][s].tone = 0;
            S.shape[i][s].to = KIT_TO[i][s];
        }
}

void mix_send(void)
{
    float v = (float)S.mix.vol / 80.0f;
    eng_set_mix(v > 0.0f ? pl_powf(v, 1.6f) : 0.0f, S.mix.comp / 100.0f, S.mix.drive / 100.0f, S.mix.verb / 100.0f);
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

void pattern_copy(int dst, int src) { S.pat[dst] = S.pat[src]; }

void track_clear(int slot, int ch)
{
    int s;
    for (s = 0; s < STEPS; s++) S.pat[slot].t[ch].s[s].on = 0;
}

void song_new(void)
{
    int n, k;
    for (n = 0; n < SLOTS; n++) { pattern_clear(n); S.song[n] = 0; }
    S.song_on = 0;
    S.bpm = 120;
    for (k = 0; k < NFX; k++) S.fxamt[k] = fx_default_amt(k);
    S.mix.vol = 80; S.mix.comp = 0; S.mix.drive = 0; S.mix.verb = 0;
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
    Q.look = pl_f2u(eng_sr() * 0.06f);
    for (i = 0; i < NTRK; i++) {
        CH[i].mute = 0;
        CH[i].pos = -1; CH[i].loop = 0; CH[i].shown = -1; CH[i].apos = 0;
        CH[i].last = step_default(i);
    }
    for (i = 0; i < STEPS; i++) Q.lane_pop[i] = 99;
    for (i = 0; i < NFX; i++) Q.fx_use[i] = S.fxamt[i];
}

void seq_start(void)
{
    int i;
    for (i = 0; i < NTRK; i++) { CH[i].pos = -1; CH[i].loop = 0; CH[i].shown = -1; }
    Q.tick_count = 0;
    Q.song_pos = Q.run_from;
    Q.hold_mode = 0;
    Q.next_sample = eng_now() + Q.look;
    Q.frac = 0.0f;
    Q.playing = 1;
}

void seq_stop(void) { Q.playing = 0; }
void seq_toggle(void) { if (Q.playing) seq_stop(); else seq_start(); }

static void tick(uint32_t t)
{
    pattern_t *pat;
    int bpos, live, mode, anchor = 0, since, rep_len, ratchet, skip = 0, i, k;
    uint16_t bits = 0;
    float dur;

    if (Q.tick_count % STEPS == 0) {               /* bar line: change pattern here */
        int before = Q.cur_slot;
        if (S.song_on) {
            for (k = 1; k <= SLOTS; k++) {
                int j = (Q.song_pos + k - 1) % SLOTS;   /* 0-based position */
                if (S.song[j] > 0) {
                    Q.song_pos = j + 1;
                    Q.cur_slot = S.song[j] - 1;
                    break;
                }
            }
        } else if (Q.queued >= 0) {
            Q.cur_slot = Q.queued;
            Q.queued = -1;
        }
        if (Q.cur_slot != before) Q.slot_pop = 0;
    }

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
    for (i = 0; i < NTRK; i++) {
        chan_t *ch = &CH[i];
        track_t *tr = &pat->t[i];
        int div = tr->div ? tr->div : 1, len = tr->len ? tr->len : STEPS;
        int on_grid = Q.tick_count % (uint32_t)div == 0, play, fire = on_grid;
        if (on_grid) {
            ch->pos++;
            if (ch->pos >= len) { ch->pos = 0; ch->loop++; }
        }
        if (anchor) ch->apos = ch->pos > 0 ? ch->pos : 0;
        play = ch->pos < 0 ? 0 : ch->pos;
        if (skip) {
            play = ((ch->pos + skip) % len + len) % len;
        } else if (mode == 1) {
            fire = since % div == 0;
            play = ch->apos % len;
        } else if (mode == 2) {
            fire = since % div == 0;
            play = (ch->apos + (since / div) % (rep_len > 0 ? rep_len : 1)) % len;
        } else if (mode == 3) {
            fire = since % (div * 2) == 0;
            play = (ch->apos + since / (div * 2)) % len;
        }
        ch->shown = play;
        if (fire && !Q.sync_silent) {
            step_t *st = &tr->s[play];
            if (st->on && !ch->mute && (st->met <= 1 || ch->loop % st->met == st->mph) &&
                (st->prob >= 100 || pl_rng_range(&RNG, 1, 100) <= st->prob)) {
                uint32_t when = t + pl_f2u((float)st->dly * dur / 8.0f);
                if (ratchet > 1) {                 /* the knob-set ratchet inside one step */
                    float span = dur * div / ratchet;
                    for (k = 0; k < ratchet; k++)
                        seq_trigger(i, st, when + pl_f2u((float)k * span), 1.0f - (float)k * 0.07f);
                } else {
                    seq_trigger(i, st, when, 1.0f);
                }
                Q.hit_at[i][play] = when;
            }
        }
    }
    if (Q.tick_count % 4 == 0) Q.beat_at = t;
    if (SET.sync == 1 && Q.tick_count % 2 == 0) eng_sync_pulse(t);
    Q.tick_count++;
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
        tick(Q.next_sample);
        acc = Q.frac + seq_step_samples();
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
                      fx_value(FX_FUZZ) / 100.0f, (int)fx_value(FX_ECHO), (int)fx_value(FX_GATE),
                      fx_value(FX_RING), (int)fx_value(FX_SWEEP), Q.next_sample, seq_step_samples());
}
