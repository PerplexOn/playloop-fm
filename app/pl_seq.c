/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the sequencer, the punch-in effects, sounds and undo. A port of PlayLoop's
 * main.lua (the parts that are not drawing). Notes are scheduled ahead of the engine's clock and
 * played sample-accurately by pl_engine.c. */
#include "pl_app.h"
#include "pl_port.h"
#include "pl_gfx.h"

static void fxq_push(uint32_t t, uint16_t bits);

song_t S PL_POOL;
uint32_t lane_t PL_POOL;
int lane_shown PL_POOL;
int algo_k PL_POOL;
float algo_a PL_POOL;
chan_t CH[NTRK];
static struct { int8_t mode, quiet; int start; } TH[NTRK] PL_POOL;
static int8_t G_ap[NTRK] PL_POOL, G_quiet[NTRK] PL_POOL;   /* the punch-in's anchor, worked out for all tracks at once */   /* each track's roll/repeat/half: since when (1.5);
                                                   quiet: a punch-in's roll or repeat leaves it out (2.1.1) */
settings_t SET;
sound_t USER[NUSER] PL_POOL;
/* a note that fires: what the LFOs do to it (seq_trigger reads HM while hm_on) */
typedef struct { float vol, pit, pan, dec, tone, fx[3]; int8_t sk[2], sv[2]; } hitmod_t;   /* sk: SY_* + 1, sv -100..100
                                                   (two synth values a note: the first two LFOs that aim at one) */
static hitmod_t HM PL_POOL;
static uint8_t hm_on PL_POOL;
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
    s.on = 1; s.fill = 0; s.spare = 0;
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

int when_get(const step_t *st) { return st->fill ? -(int)st->fill : cond_index(st); }
void when_set(step_t *st, int w)
{
    w = pl_clampi(w, -2, 6);
    cond_set(st, w < 0 ? 0 : w);
    st->fill = (uint32_t)(w < 0 ? -w : 0);
}
int pattern_has_fill(int slot)
{
    int i, s;
    for (i = 0; i < NTRK; i++) for (s = 0; s < STEPS; s++) if (S.pat[slot].t[i].s[s].on && S.pat[slot].t[i].s[s].fill) return 1;
    return 0;
}

void step_place(int idx)
{
    step_t st = CH[Q.cur].last;
    undo_touch(U_TRACK, Q.cur_slot, Q.cur);
    st.on = 1;
    st.dly = 0; st.met = 1; st.mph = 0; st.prob = 100; st.rat = 1; st.fill = 0;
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

float fx_value(int k)                            /* k: a key */
{
    return fx_value_of(fx_of(k), Q.fx_live[k] ? S.fxamt[k] : Q.fx_use[k]);
}
/* keys and effects (2.8). An effect can sit on several keys: the one pressed last wins, else the first that is on;
 * with none on, the last one that was (an echo's tail keeps its time) */
static uint8_t fx_last[NFXK] PL_POOL;            /* its key + 1 */
static int fx_key_in(int e, uint32_t bits)
{
    int k;
    if (Q.focus_fx >= 0 && Q.focus_fx < NFX && Q.fx_live[Q.focus_fx] && fx_of(Q.focus_fx) == e && ((bits >> Q.focus_fx) & 1u)) k = Q.focus_fx;
    else for (k = 0; k < NFX && !(((bits >> k) & 1u) && fx_of(k) == e); k++) {}
    if (k == NFX) return -1;
    fx_last[e] = (uint8_t)(k + 1);
    return k;
}
/* what the viewer page's visuals follow (seq_viz): each track's last note, a counter so none is missed */
static uint8_t viz[NTRK][3] PL_POOL;             /* counter << 2 | sound, level, note */
static void viz_note(int ch, int snd, float v, float pit)
{
    viz[ch][0] = (uint8_t)((((viz[ch][0] >> 2) + 1) & 31) << 2 | (snd & 3));
    viz[ch][1] = (uint8_t)pl_clampi((int)(v * 127.0f + 0.5f), 1, 127);
    viz[ch][2] = (uint8_t)pl_clampi(60 + (int)pl_floorf(pit + 0.5f), 0, 127);
}
static int fx_key_on(int e)                      /* its key at this step, -1: off */
{
    uint32_t bits = 0;
    int k;
    for (k = 0; k < NFX; k++) if (Q.fx_on[k]) bits |= 1u << k;
    return fx_key_in(e, bits);
}
static float key_value(int k) { return fx_value_of(fx_of(k), Q.fx_live[k] ? S.fxamt[k] : Q.fx_use[k]); }
static float fx_default_amt(int k);
static float eff_value(int e, uint32_t bits)     /* an effect's value for the engine */
{
    int k = fx_key_in(e, bits);
    if (k < 0) { k = fx_last[e] - 1; if (k >= 0 && fx_of(k) != e) k = -1; }
    if (k < 0) for (k = NFX - 1; k >= 0 && fx_of(k) != e; k--) {}
    return k < 0 ? fx_value_of(e, fx_default_amt(e)) : key_value(k);
}
void fx_keys_default(void) { int k; for (k = 0; k < NFX; k++) { S.fxkey[k] = (uint8_t)k; S.fxamt[k] = fx_default_amt(k); } }
void fx_swap(int key, int d)
{
    static int8_t was_k PL_POOL;                 /* (key + 1, what was on it: turned back within a hold it has its amount again) */
    static uint8_t was_e PL_POOL;
    static float was_a PL_POOL;
    int e = fx_of(key);
    if (was_k != key + 1) { was_k = (int8_t)(key + 1); was_e = (uint8_t)e; was_a = S.fxamt[key]; }
    e = ((e + d) % NFXK + NFXK) % NFXK;
    S.fxkey[key] = (uint8_t)e;
    S.fxamt[key] = e == was_e ? was_a : fx_default_amt(e);
}
int algo_key(void) { return SET.algo == ALGO_MORPH ? -1 : SET.algo > 15 ? 15 : SET.algo; }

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

/* ALGORITHM on an effect (2.6): turned up, the effect goes deeper. REPEAT and HALF the other way round
 * (shorter repeats, lower tape), FILTER from the middle (open) down to a closed low pass, PITCH from the
 * middle up */
float fx_algo_amount(int key, float v)
{
    int k = fx_of(key);
    v = pl_clampf(v, 0.0f, 1.0f);
    switch (k) {
    case FX_REP: case FX_HALF: return 1.0f - v;
    case FX_FILTER: return 0.5f - 0.5f * v;
    case FX_PITCH: case FX_CLIMB: return 0.5f + 0.5f * v;
    default: return v;
    }
}

void fx_text(int key, char *buf, int cap)
{
    int k = fx_of(key);
    const fxdef_t *d = &FXDEF[k];
    float a = Q.fx_live[key] ? S.fxamt[key] : Q.fx_use[key], v = fx_value_of(k, a);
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
    int e = fx_of(k);
    float before = fx_value_of(e, S.fxamt[k]);
    S.fxamt[k] = pl_clampf(S.fxamt[k] + delta, 0.0f, 1.0f);
    if (e == FX_PITCH || e == FX_CLIMB) {            /* on whole semitones */
        float span = FXDEF[e].hi - FXDEF[e].lo;
        S.fxamt[k] = pl_floorf(S.fxamt[k] * span + 0.5f) / span;
    }
    return FXDEF[e].kind == 0 && fx_value_of(e, S.fxamt[k]) != before;
}

uint16_t fx_engine_mask(uint16_t bits)
{
    uint16_t m = 0;
    int k;
    for (k = 0; k < NFX; k++)
        if ((bits >> k) & 1u) m |= FXDEF[fx_of(k)].eng;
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
#ifdef PL_LINK
int seq_following(void) { return SET.sync == 3 || SET.sync == 5 || SYNC_IS_LINK(SET.sync); }
float seq_ext_bpm(void)
{
    if (SYNC_IS_LINK(SET.sync)) return plat_lk_bpm();
    return seq_following() && X.live && X.k >= 2u && X.t > 0.0f ? eng_sr() * 60.0f / (X.t * 24.0f) : 0.0f;
}
#else
int seq_following(void) { return SET.sync == 3 || SET.sync == 5; }
float seq_ext_bpm(void) { return seq_following() && X.live && X.k >= 2u && X.t > 0.0f ? eng_sr() * 60.0f / (X.t * 24.0f) : 0.0f; }
#endif

float seq_step_samples(void)
{
#ifdef PL_LINK
    if (SYNC_IS_LINK(SET.sync) && plat_lk_bpm() > 0.0f) return eng_sr() * 15.0f / plat_lk_bpm();
#endif
    if (seq_following() && X.k >= 2u && X.t > 0.0f) return X.t * 6.0f;   /* (the last tempo, also when it stopped coming) */
    return eng_sr() * 60.0f / (float)S.bpm / 4.0f;
}

void seq_clock_in(uint8_t st, uint32_t at)
{
#ifdef PL_LINK
    if (SYNC_IS_LINK(SET.sync)) { X.live = 0; X.k = 0; return; }   /* (Link: the session's timeline, no MIDI clock) */
#endif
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
            /* Repeated timestamps (Bluetooth bursts) can end the learning at a zero tick: a plain positive gap then
             * starts it anew, else the loop stays on zero for good (PR #3, zentreq). Any source: only a stuck clock. */
            if (X.t <= 0.0f && d > 0) X.k = 0;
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
#ifdef PL_LINK
    if (SYNC_IS_LINK(SET.sync)) {        /* Link: the step's sixteenth on the session's timeline (tick_count: the step to come) */
        uint32_t at;
        if (!plat_lk_step_at(Q.tick_count, &at)) return 0u;
        d = pl_clampf((float)(int32_t)(at - prev), plain * 0.5f, plain * 1.5f);   /* (a jump: caught up over steps) */
        return pl_f2u(d < 1.0f ? 1.0f : d);
    }
#endif
    if (!seq_following() || !X.live || X.k < 2u || X.t <= 0.0f) return 0u;
    if ((int32_t)(eng_now() - X.last) > (int32_t)eng_sr()) { X.live = 0; X.k = 0; return 0u; }   /* gone */
    want = X.p + ((float)(Q.tick_count * 6u + 1u) - (float)X.n) * X.t;   /* (tick_count: the step to come) */
    d = want - (float)(int32_t)(prev - X.base);
    d = pl_clampf(d, plain * 0.75f, plain * 1.25f);
    return pl_f2u(d < 1.0f ? 1.0f : d);
}

static float climb_pit PL_POOL;                  /* CLIMB (2.8): the loop's pitch at this step, 0: off */
void seq_trigger(int i, const step_t *st, uint32_t when, float vm)
{
    float pit = (float)st->pit, dec = pl_powf(1.3f, (float)(st->len - 6)), amt = (float)st->bnd / 4.0f, xfm = 0.0f;
    const shape_t *k = &SHAPE(i, st->snd & 3);
    float tune = k->tune, dk = k->dec, tone = k->tone, m = S.morph;
    int to = k->to;
    {
        int f = fx_key_on(FX_HALF);
        if (f >= 0) { pit += key_value(f); dec *= 2.0f; }
        if ((f = fx_key_on(FX_FM)) >= 0) xfm = key_value(f) / 100.0f;
        if ((f = fx_key_on(FX_PITCH)) >= 0) pit += pl_floorf(key_value(f) + 0.5f);   /* every voice up or down */
        if ((f = fx_key_on(FX_MORPH)) >= 0) m = key_value(f) / 100.0f;               /* held, not turned */
        pit += climb_pit;                        /* CLIMB: as far as it has come */
    }
    if (hm_on) {                                 /* the LFOs on this note */
        pit += pl_floorf(HM.pit + 0.5f);
        dec *= pl_exp2f(HM.dec);
        tone = pl_clampf(tone + HM.tone, -10.0f, 10.0f);
        if (HM.fx[0] >= 0.0f) xfm = fx_value_of(FX_FM, HM.fx[0]) / 100.0f;
        if (HM.fx[1] >= 0.0f) pit += pl_floorf(fx_value_of(FX_PITCH, HM.fx[1]) + 0.5f);
        if (HM.fx[2] >= 0.0f) m = fx_value_of(FX_MORPH, HM.fx[2]) / 100.0f;
    }
    if (m > 0.0f && to != st->snd && lab_synth(KIT(i, st->snd & 3).p) && !lab_synth(KIT(i, to & 3).p)) {
        /* a synth towards a drum morphs to its own open take (pl_engine.c): its tune stays, no drift */
    } else if (m > 0.0f && to != st->snd) {
        const shape_t *b = &SHAPE(i, to & 3);
        tune += (b->tune - tune) * m;
        dk += (b->dec - dk) * m;
        tone += (b->tone - tone) * m;
    } else {
        m = 0.0f;
    }
    {
        float v = (float)st->vol / 8.0f, pan = (float)st->pan / 4.0f;
        if (hm_on) {
            v = pl_clampf(((float)st->vol + HM.vol) / 8.0f, 0.0f, 1.0f);
            pan = pl_clampf(pan + HM.pan, -1.0f, 1.0f);
            if (v < 0.02f) return;                 /* turned all the way down */
        }
        viz_note(i, st->snd, v * vm, pit + tune);
#ifdef PL_SIM
        { extern void sim_hit(int ch, uint32_t when, float vol, float pit, float pan, float xfm, float morph); sim_hit(i, when, v, pit, pan, xfm, m); }
#endif
        if (SET.notes_out) {                       /* MIDI notes out (2.5.4): a channel per track with its note, or GM drums */
            static const uint8_t GM[NTRK] = {36, 38, 42, 39};
            int note = SET.notes_out == 2 ? GM[i & 3] : pl_clampi(60 + (int)pl_floorf(pit + tune + 0.5f), 0, 127);
            float gate = pl_clampf(dec * pl_powf(1.2f, dk), 0.25f, 4.0f) * 0.5f * seq_step_samples();
            eng_midi_note(when, pl_f2u(gate), (uint8_t)(SET.notes_out == 2 ? 9 : i), (uint8_t)note,
                          (uint8_t)pl_clampi((int)(v * vm * 127.0f + 0.5f), 1, 127));
        }
        if (hm_on) eng_synth_mod(HM.sk[0], HM.sv[0], HM.sk[1], HM.sv[1]);
        eng_trigger(i, st->snd, when, v * pl_exp2f(0.5f * pl_log2f(v)) * vm /* (vol/8)^1.5 */,
                    pit + tune, dec * pl_powf(1.2f, dk), amt, pl_powf(1.3f, (float)(st->bln - 6)),
                    pan, xfm, tone / 10.0f, to, m, Q.cur_slot);
    }
}

static int8_t hit_vol;                           /* a velocity pad's hit: its volume 1..8 (0: the track's own) */
void seq_hit_vol(int v) { hit_vol = (int8_t)(v < 0 ? 0 : v > 8 ? 8 : v); }
static int8_t hit_pit = SEQ_NO_PIT;              /* the keyboard's note (semitones, SEQ_NO_PIT: the track's own) */
void seq_hit_pit(int p) { hit_pit = (int8_t)(p == SEQ_NO_PIT ? SEQ_NO_PIT : pl_clampi(p, -KEYS_RANGE, KEYS_RANGE)); }

void seq_audition(int ch, int snd)
{
    step_t st = CH[ch].last;
    st.snd = (int8_t)snd;
    if (hit_vol) st.vol = hit_vol;
    if (hit_pit != SEQ_NO_PIT) st.pit = hit_pit;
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
    pl_memset(&v, 0, sizeof v);                    /* (the name's bytes after its end too: a kit compares and saves
                                                    * as bytes; left as they were, the stack's leftovers came along) */
    n = pl_clampi(n, 0, LAB_NF - 1);
    pl_strncpy(v.name, LAB_F[n].name, NAME_N);
    for (k = 0; k < ENG_NPARAM; k++) v.p[k] = LAB_F[n].p[k];
    return v;
}

int lab_family(char f) { return f == 'K' ? 0 : f == 'S' ? 1 : f == 'H' ? 2 : f == 'T' ? LAB_TONE : 3; }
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

int mix_verb(void) { return S.mix.verb <= 100 ? S.mix.verb : -(pl_clampi(S.mix.verb, 101, 200) - 100); }

void verb_default(void) { S.mix.pre = 100; S.mix.cut = 0; S.mix.tone = 0; }
int verb_pre_ms(void) { return (S.mix.pre * (mix_verb() < 0 ? 94 : 47) + 50) / 100; }   /* (the shortest line, pl_engine.c) */
static float verb_cut_oct(void) { return (float)S.mix.cut * (S.mix.cut > 0 ? 0.15f : 0.25f); }
int verb_cut_hz(void)
{
    float f = (mix_verb() < 0 ? 400.0f : 90.0f) * pl_exp2f(verb_cut_oct());
    int r = f < 200.0f ? 5 : f < 1000.0f ? 10 : 50;
    return (int)(f / (float)r + 0.5f) * r;
}
void mix_send(void)
{
    float v = (float)S.mix.vol / 80.0f;
    int c;
    eng_set_mix(v > 0.0f ? pl_powf(v, 1.6f) : 0.0f, S.mix.comp / 100.0f, S.mix.drive / 100.0f, mix_verb() / 100.0f);
    eng_set_verb(S.mix.pre / 100.0f, verb_cut_oct(), (float)S.mix.tone * 0.1f);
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

/* ------------------------------------------------------------ LFOs (1.5)
 * One for all tracks (0) and one per track (1..4). The wave runs on the step count, so it stays on the beat and
 * on an outside clock; it is read when a note fires (level, pitch, pan, delay, decay, tone, chance and the effects
 * that act on the notes: FM, PITCH, MORPH; a track's own LFO only on that track), at each step for the effects that
 * switch (REPEAT, ROLL, HALF, SKIP, REVERSE, TAPE, ECHO, SPEW, SWEEP: on in the top of the wave, the depth says how
 * often, at their own setting) and all the time for the ones that sweep (FILTER, CRUSH, FUZZ, RING: the LFO moves
 * the amount itself, the depth says how far). A punch-in held by hand wins. */
const uint8_t LFO_RATE[NLRATE] = {1, 2, 4, 8, 16, 32, 64, 128};
static uint8_t hit_cnt[NLFO][NTRK] PL_POOL;     /* per hit: each track's hits since the last new value */
static int16_t hit_val[NLFO][NTRK] PL_POOL;    /* thousandths, -1000..1000 */

/* per hit: a new value each Nth hit. The rate knob, from where it stood (1 bar: each hit, as before 2.5.3) up:
 * every 2nd, 3rd, 4th */
int lfo_hit_every(const lfo_t *l) { return l->rate > 4 ? l->rate - 3 : 1; }

void lfo_default(void)
{
    int i;
    for (i = 0; i < NLFO; i++) { S.lfo[i].shape = LS_SINE; S.lfo[i].rate = 4; S.lfo[i].tgt = LT_OFF; S.lfo[i].dep = 50; }
}
/* the LFOs are the song's; each pattern says which of them pause while it plays (2.9; none at first) */
int lfo_paused(int n) { return S.pat[Q.cur_slot].lfo_off[n >> 3] >> (n & 7) & 1; }
void lfo_pause(int n, int on)
{
    uint8_t *b = &S.pat[Q.cur_slot].lfo_off[n >> 3], m = (uint8_t)(1u << (n & 7));
    *b = (uint8_t)(on ? *b | m : *b & ~m);
}
int lfo_aimed(int n) { return S.lfo[n].tgt != LT_OFF && S.lfo[n].dep != 0 && lfo_tgt_ok(n, S.lfo[n].tgt); }
static int lfo_on(int n) { return lfo_aimed(n) && !lfo_paused(n); }
int lfo_any(void) { int n; for (n = 0; n < NLFO; n++) if (lfo_on(n)) return 1; return 0; }
int lfo_group_on(int g) { int s, m = 0; for (s = 0; s < NLFOS; s++) if (lfo_on(LFO_N(g, s))) m |= 1 << s; return m; }
int lfo_of_track(int ch) { return lfo_group_on(0) || lfo_group_on(ch + 1); }

static float lfo_rnd(uint32_t a)                 /* the same for the same a: S+H repeats as the music does */
{
    a = a * 2654435761u ^ 0x9E3779B9u;
    a ^= a >> 15; a *= 0x2C1B3C6Du; a ^= a >> 12; a *= 0x297A2D39u; a ^= a >> 15;
    return (float)(a & 0xFFFFu) / 32767.5f - 1.0f;
}

float lfo_wave(int n, float pos)
{
    const lfo_t *l = &S.lfo[n];
    float ph = pos / (float)LFO_RATE[l->rate % NLRATE], c = pl_floorf(ph), f = ph - c;
    uint32_t g = (uint32_t)(n / NLFOS), sl = (uint32_t)(n % NLFOS), sd = g * 7919u + sl * 104729u;   /* (slot 1: as before 2.2) */
    uint32_t k = (uint32_t)(int32_t)c + sd;
    switch (l->shape) {
    case LS_SINE: return pl_fsin01(f);
    case LS_TRI: return f < 0.25f ? f * 4.0f : f < 0.75f ? 2.0f - f * 4.0f : f * 4.0f - 4.0f;
    case LS_RAMP: return 1.0f - 2.0f * f;
    case LS_SQUARE: return f < 0.5f ? 1.0f : -1.0f;
    case LS_SH: return lfo_rnd(k);
    case LS_DRIFT: {
        float a = lfo_rnd(k), b = lfo_rnd(k + 1u), u = f * f * (3.0f - 2.0f * f);
        return a + (b - a) * u;
    }
    default: return lfo_rnd((uint32_t)(int32_t)pl_floorf(pos) * 31u + sd + 17u);   /* per hit */
    }
}

float seq_pos_now(void)
{
    float dur;
    if (!Q.playing) return -1.0f;
    dur = seq_step_samples();
    if (dur < 1.0f) return -1.0f;
    return (float)Q.tick_count - (float)(int32_t)(Q.next_sample - eng_now()) / dur;
}

/* a track's own LFO aims only at what can be done on one track: the notes, and of the effects REPEAT, ROLL, SKIP
 * (its steps) and FM, PITCH, MORPH (its notes). The others work on the whole mix: the LFO for all tracks. */
int lfo_tgt_ok(int n, int t)
{
    int k;
    if (t < 0 || t >= NLTGT) return 0;
    if (n < NLFOS || t < LT_FX || t >= LT_SYN) return 1;
    k = fx_of(t - LT_FX);
    return k == FX_REP || k == FX_ROLL || k == FX_SKIP || k == FX_FM || k == FX_PITCH || k == FX_MORPH;
}

static int kit_has_synth(int ch)
{
    int s;
    for (s = 0; s < 4; s++) if (lab_synth(KIT(ch, s).p)) return 1;
    return 0;
}
int lfo_tgt_shown(int n, int t)
{
    int i;
    if (!lfo_tgt_ok(n, t)) return 0;
    if (t < LT_SYN) return 1;
    if (n >= NLFOS) return kit_has_synth(n / NLFOS - 1);
    for (i = 0; i < NTRK; i++) if (kit_has_synth(i)) return 1;
    return 0;
}

static int fx_sweeps(int k) { return k == FX_FILTER || k == FX_PITCH || k == FX_CRUSH || k == FX_FUZZ || k == FX_RING || k == FX_FM || k == FX_MORPH; }
static int fx_on_notes(int k) { return k == FX_FM || k == FX_PITCH || k == FX_MORPH; }

/* LFO n on effect k at pos: on or off, and the amount (0..1) */
static int lfo_fx(int n, int key, float pos, float *amt)   /* (key: whose effect) */
{
    int k = fx_of(key);
    float w = lfo_wave(n, pos), d = (float)S.lfo[n].dep / 100.0f, ad = d < 0.0f ? -d : d, u;
    if (k == FX_FILTER || k == FX_PITCH) { *amt = 0.5f + 0.5f * w * d; return 1; }   /* (the middle: none) */
    u = ((d < 0.0f ? -w : w) + 1.0f) * 0.5f;
    if (fx_sweeps(k)) { *amt = u * ad; return *amt > 0.01f; }
    *amt = S.fxamt[key];
    return u > 1.0f - ad;
}

/* the effects an LFO switches at this step (and where they sweep the notes: none, those are per hit) */
static int lfo_step_fx(int k, float pos, float *amt)
{
    int n, on = 0;
    float a;
    if (fx_sweeps(fx_of(k))) return 0;
    for (n = 0; n < NLFOS; n++)                  /* the LFOs for all tracks (a track's own: its steps, in tick); */
        if (lfo_on(n) && S.lfo[n].tgt == LT_FX + k && lfo_fx(n, k, pos, &a)) {   /* two on one: either, the more */
            if (!on || a > *amt) *amt = a;
            on = 1;
        }
    return on;
}


static void lfo_hit(int ch, float pos, int *prob, int *dly)
{
    static const uint8_t NOTE_FX[3] = {FX_FM, FX_PITCH, FX_MORPH};
    int i, n, ns = 0;
    float p = (float)*prob, dl = (float)*dly;
    HM.vol = HM.pit = HM.pan = HM.dec = HM.tone = 0.0f;
    HM.fx[0] = HM.fx[1] = HM.fx[2] = -1.0f;
    HM.sk[0] = HM.sk[1] = 0;
    for (i = 0; i < 2 * NLFOS; i++) {            /* the ones for all tracks, then the track's own: they add up */
        const lfo_t *l;
        float m;
        n = i < NLFOS ? i : LFO_N(ch + 1, i - NLFOS);
        if (!lfo_on(n)) continue;
        l = &S.lfo[n];
        if (l->tgt >= LT_FX && l->tgt < LT_SYN) {
            int k = l->tgt - LT_FX, j;
            float a;
            for (j = 0; j < 3; j++)
                if (NOTE_FX[j] == fx_of(k) && (lfo_fx(n, k, pos, &a) || fx_of(k) == FX_MORPH) && a > HM.fx[j]) HM.fx[j] = a;   /* MORPH: its low
                     * end too (2.0.1 let the knob's morph through there: a jump at the bottom of each wave) */
            continue;
        }
        if (l->shape == LS_HIT) {                   /* a new value every hit, or every 2nd, 3rd, 4th (2.5.3, #10) */
            int ev = lfo_hit_every(l);
            if (hit_cnt[n][ch] % ev == 0) hit_val[n][ch] = (int16_t)pl_rng_range(&RNG, -1000, 1000);
            hit_cnt[n][ch] = (uint8_t)((hit_cnt[n][ch] + 1) % ev);
            m = (float)hit_val[n][ch] / 1000.0f;
        } else m = lfo_wave(n, pos);
        m *= (float)l->dep / 100.0f;
        if (l->tgt >= LT_SYN) {                    /* a synth's own value, for this note (the engine moves it) */
            int sk = l->tgt - LT_SYN + 1, j;
            for (j = 0; j < ns; j++) if (HM.sk[j] == sk) break;   /* the same value twice: they add up */
            if (j < ns) HM.sv[j] = (int8_t)pl_clampi(HM.sv[j] + (int)(m * 100.0f), -100, 100);
            else if (ns < 2) { HM.sk[ns] = (int8_t)sk; HM.sv[ns] = (int8_t)pl_clampi((int)(m * 100.0f), -100, 100); ns++; }
            continue;
        }
        switch (l->tgt) {
        case LT_LEVEL: HM.vol += m * 8.0f; break;
        case LT_PITCH: HM.pit += m * 12.0f; break;
        case LT_PAN: HM.pan += m; break;
        case LT_DELAY: dl += m * 8.0f; break;
        case LT_DECAY: HM.dec += m * 2.0f; break;
        case LT_TONE: HM.tone += m * 10.0f; break;
        default: p += m * 100.0f; break;           /* LT_CHANCE */
        }
    }
    *prob = pl_clampi((int)(p + 0.5f), 0, 100);
    *dly = pl_clampi((int)(dl + 0.5f), 0, 7);
    hm_on = 1;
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
    S.pat[slot].fx_len = S.pat[slot].fx_div = 0;
    pl_memset(S.pat[slot].lfo_off, 0, sizeof S.pat[slot].lfo_off);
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
    int n;
    for (n = 0; n < SLOTS; n++) { pattern_clear(n); S.song[n] = 0; S.rep[n] = 1; }
    S.song_on = 0;
    S.swing = 50;
    S.bpm = 120;
    fx_keys_default();
    S.mix.vol = 80; S.mix.comp = 0; S.mix.drive = 0; S.mix.verb = 0;
    verb_default();
    lab_stash_drop();
    tmix_default();
    lfo_default();
    S.morph = 0.0f;
    S.fill_every = 0;
    kit_default();
}

/* ------------------------------------------------------------ the sequencer */

void seq_init(void)
{
    int i;
    pl_memset(&Q, 0, sizeof Q);
    Q.queued = -1;
    Q.focus_fx = -1;
    algo_k = -1;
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
    lane_t = 0;
    Q.song_pos = Q.run_from;
    Q.song_left = 0;
    Q.hold_mode = 0;
    pl_memset(TH, 0, sizeof TH);
    Q.next_sample = eng_now() + Q.look;
    Q.frac = 0.0f;
    Q.playing = 1;
}

/* start (PLAY, or a song loaded while it plays). Following an outside clock that runs: not from step 1 at once,
 * which would lose the leader's count (the steps were placed by it, and slid away for seconds: 1.4.3), but on the
 * leader's next bar line, every track on its step 1 there (silent until then, at most a bar) */
#ifdef PL_LINK
/* SYNC LINK: a run starts on the session's bar line (alone: at once, the bar made to begin there), step 1 on it;
 * the session's start / stop and tempo followed, and ours given to it (Link's start / stop sync, quantum 4) */
static uint8_t lk_play_seen, lk_bpm_sent;
static int link_start(int now)
{
    uint32_t at;
    if (!plat_lk_bar_at(now, &at)) return 0;
    start_here();
    Q.next_sample = at;
    return 1;
}
static void link_poll(void)
{
    int p;
    if (!SYNC_IS_LINK(SET.sync) || !plat_lk_on()) { lk_play_seen = 0; lk_bpm_sent = 0; return; }
    {   /* the tempo: a turn of ours goes to the session, the session's comes to the song (whole bpm) */
        int b = (int)(plat_lk_bpm() + 0.5f);
        if (!lk_bpm_sent && !plat_lk_peers()) plat_lk_set_bpm((float)S.bpm);   /* (alone: the song's) */
        else if (lk_bpm_sent && S.bpm != lk_bpm_sent) plat_lk_set_bpm((float)S.bpm);
        else if (b >= 40 && b <= 240 && b != S.bpm) S.bpm = (uint8_t)b;
        lk_bpm_sent = S.bpm;
    }
    p = plat_lk_playing();
    if (p != lk_play_seen) {
        lk_play_seen = (uint8_t)p;
        if (p && !Q.playing) link_start(0);
        else if (!p && Q.playing) seq_stop();
    }
}
#endif

void seq_start(void)
{
#ifdef PL_LINK
    if (SYNC_IS_LINK(SET.sync) && link_start(0)) return;   /* (a song loaded while it plays: on the next bar) */
#endif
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
    Q.fill = 0;
}
#ifdef PL_LINK
void seq_toggle(void)
{
    if (SYNC_IS_LINK(SET.sync) && plat_lk_on()) {   /* PLAY / STOP: ours and the session's */
        if (Q.playing) seq_stop();
        else link_start(1);
        lk_play_seen = Q.playing;
        plat_lk_set_playing(Q.playing);
        return;
    }
    if (Q.playing) seq_stop(); else seq_start();
}
#else
void seq_toggle(void) { if (Q.playing) seq_stop(); else seq_start(); }
#endif

static void tick(uint32_t t)
{
    pattern_t *pat;
    int sR, sC, sP, sH, sS;                      /* the keys of ROLL, CLIMB, REPEAT, HALF, SKIP at this step */
    static int8_t loop_was PL_POOL;              /* REPEAT or CLIMB: one after the other starts afresh */
    int bpos, live, mode, anchor = 0, rep_len, ratchet, skip = 0, i, k, lane_first;
    uint32_t sw;
    uint16_t bits = 0;
    float dur;

    if (Q.queued >= 0 && SET.pat_now && !S.song_on && Q.tick_count % STEPS != 0) {   /* at once: on this step */
        int before = Q.cur_slot;                   /* (the tracks run on where they are, 2.5.4) */
        Q.cur_slot = Q.queued;
        Q.queued = -1;
        Q.slot_pop = 0;
        seq_enter_slot(Q.cur_slot, before);
        lane_t = 0;
    }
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
            lane_t = 0;
        }
    }

    if (Q.tick_count % STEPS == 0) ev_bar(Q.tick_count / STEPS);   /* evolve: a new variation, a fill */
    Q.fill = Q.fill_held || (Q.ev_amt && Q.ev_fill) || (S.fill_every && (Q.tick_count / STEPS) % S.fill_every == S.fill_every - 1u);

    /* punch-in automation: record the held fx, erase, or play the lane back */
    pat = &S.pat[Q.cur_slot];
    Q.bar_shown = (int)(Q.tick_count % STEPS);
    {   /* the lane runs on its own clock and length (2.5.4): bpos is its step; a step of /4 spans four 16ths, the
         * first of them clears what a held effect records, the others add to it */
        uint32_t ld = 1u << (pat->fx_div & 3u), ll = pat->fx_len ? pat->fx_len : STEPS;
        bpos = (int)((lane_t / ld) % ll);
        lane_first = lane_t % ld == 0u;
        lane_shown = bpos;
        lane_t++;
    }
    live = Q.live_bits != 0;
    if (Q.rec_arm) {
        if (Q.erasing) {
            if (pat->fx[bpos].mask) Q.lane_pop[bpos] = 0;
            pat->fx[bpos].mask = 0;
        } else if (live) {
            fxstep_t *e = &pat->fx[bpos];
            if (lane_first) e->mask = 0;
            for (k = 0; k < NFX; k++)
                if (Q.fx_live[k]) {
                    e->mask |= (uint16_t)(1u << k);
                    e->amt[k] = (uint8_t)(S.fxamt[k] * 255.0f + 0.5f);
                } else if (k == algo_k) {          /* ALGORITHM turned up: recorded as a held one is */
                    e->mask |= (uint16_t)(1u << k);
                    e->amt[k] = (uint8_t)(algo_a * 255.0f + 0.5f);
                }
            Q.lane_pop[bpos] = 0;
        } else if (algo_k >= 0) {                   /* only ALGORITHM: into the lane, beside what is there */
            fxstep_t *e = &pat->fx[bpos];
            e->mask |= (uint16_t)(1u << algo_k);
            e->amt[algo_k] = (uint8_t)(algo_a * 255.0f + 0.5f);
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
        if (!Q.fx_live[k] && k == algo_k) { on = 1; a = algo_a; }   /* ALGORITHM on it: over the lane and LFOs */
        else if (!Q.fx_live[k] && lfo_step_fx(k, (float)Q.tick_count, &a)) on = 1;   /* an LFO switches it */
        Q.fx_on[k] = (uint8_t)on;
        Q.fx_use[k] = a;
        if (on) bits |= (uint16_t)(1u << k);
    }
    fxq_push(t, bits);

    /* 1 = roll, 2 = repeat, 3 = half; the real position keeps running underneath */
    sR = fx_key_in(FX_ROLL, bits); sC = fx_key_in(FX_CLIMB, bits); sP = fx_key_in(FX_REP, bits);
    sH = fx_key_in(FX_HALF, bits); sS = fx_key_in(FX_SKIP, bits);
    mode = sR >= 0 ? 1 : sC >= 0 || sP >= 0 ? 2 : sH >= 0 ? 3 : 0;
    if (mode != Q.hold_mode || (mode == 2 && loop_was != (sC >= 0))) {
        Q.hold_mode = mode;
        Q.hold_start = (int)Q.tick_count;
        anchor = 1;
    }
    loop_was = (int8_t)(sC >= 0);
    rep_len = sP >= 0 ? (int)key_value(sP) : 1;
    climb_pit = 0.0f;
    if (mode == 2 && sC >= 0) {                    /* CLIMB (2.8): an eighth loops, each step a bit higher (or lower), two octaves at most */
        rep_len = 2;
        climb_pit = pl_clampf(pl_floorf(key_value(sC) + 0.5f) * 0.25f * (float)((int)Q.tick_count - Q.hold_start), -24.0f, 24.0f);
    }
    ratchet = mode == 1 ? (int)key_value(sR) : 1;
    if (mode == 0 && sS >= 0 && pl_rng_range(&RNG, 1, 100) <= (int)key_value(sS))
        skip = SKIPS[pl_rng_range(&RNG, 0, 4)];    /* like a record that jumps */

    /* a punch-in ROLL or REPEAT holds on to what sounds where it starts (2.1.1): the tracks with a note there.
     * Where none has one, the last moment something sounded, the same moment for all tracks; before, each
     * track went back to its own last note, so the kick (mostly the latest) rolled under everything. */
    if (anchor && (mode == 1 || mode == 2)) {
        int gd[NTRK], dmin = 0x7FFF;
        for (i = 0; i < NTRK; i++) {
            const track_t *tr = &pat->t[i];
            int len = tr->len ? tr->len : STEPS, div = trk_div(tr), mul = trk_mul(tr), j, w;
            int p0 = CH[i].pos;
            if (Q.tick_count % (uint32_t)div == 0) p0 = p0 + 1 >= len ? 0 : p0 + 1;
            if (p0 < 0) p0 = 0;
            w = mode == 2 ? (rep_len > 0 ? rep_len : 1) : 1;
            gd[i] = 0x7FFF; G_ap[i] = (int8_t)p0;
            for (j = 0; j < w && j < len; j++) if (pat->t[i].s[(p0 + j) % len].on) { gd[i] = 0; break; }
            if (gd[i]) for (j = 1; j < len; j++)
                if (tr->s[(p0 - j + len) % len].on) { gd[i] = j * div * 2 / mul; G_ap[i] = (int8_t)((p0 - j + len) % len); break; }
            if (gd[i] < dmin) dmin = gd[i];
        }
        for (i = 0; i < NTRK; i++) G_quiet[i] = (int8_t)(gd[i] != dmin);
    }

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
        int tmode = mode, tskip = skip, trep = rep_len, trat = ratchet, tanchor, tsince;
        float sdur = dur / (float)mul;               /* one step of this track (at div 1) */
        if (mode == 0 && !skip) {                    /* the track's own LFOs: a roll, repeat or skip on its steps */
            int sl;                                  /* (the first one that is on now wins) */
            for (sl = 0; sl < NLFOS && tmode == 0 && !tskip; sl++) {
                int n = LFO_N(i + 1, sl), tk = S.lfo[n].tgt - LT_FX, tg;
                float a;
                if (!lfo_on(n) || tk < 0 || tk >= NFX) continue;
                tg = fx_of(tk);
                if ((tg == FX_ROLL || tg == FX_REP || tg == FX_SKIP) && lfo_fx(n, tk, (float)Q.tick_count, &a)) {
                    if (tg == FX_ROLL) { tmode = 1; trat = (int)fx_value_of(FX_ROLL, a); }
                    else if (tg == FX_REP) { tmode = 2; trep = (int)fx_value_of(FX_REP, a); }
                    else if (pl_rng_range(&RNG, 1, 100) <= (int)fx_value_of(FX_SKIP, a)) tskip = SKIPS[pl_rng_range(&RNG, 0, 4)];
                }
            }
        }
        tanchor = tmode != TH[i].mode || (anchor && tmode == mode);
        if (tanchor) { TH[i].mode = (int8_t)tmode; TH[i].start = (int)Q.tick_count; TH[i].quiet = 0; }
        tsince = (int)Q.tick_count - TH[i].start;
        for (sub = 0; sub < mul; sub++) {
            int play, fire = on_grid, e = tsince * mul + sub;
            if (on_grid) {
                ch->pos++;
                if (ch->pos >= len) { ch->pos = 0; ch->loop++; }
            }
            if (sub == 0) Q.ring_pos[Q.ring_head][i] = (int8_t)(on_grid ? ch->pos : -1);
            if (sub == 0 && Q.live_skip[i] == (int)Q.tick_count) {   /* played live a moment ago: not twice */
                Q.live_skip[i] = -1;
                fire = 0;
            }
            if (sub == 0 && tanchor) {               /* where a roll or a repeat holds on: here, unless that is
                                                      * silent for this track: then its last note before (1.5) */
                int p0 = ch->pos > 0 ? ch->pos : 0, w = tmode == 2 ? (trep > 0 ? trep : 1) : 1, j, hit = 0;
                for (j = 0; j < w && j < len; j++) if (tr->s[(p0 + j) % len].on) { hit = 1; break; }
                ch->apos = p0;
                if (anchor && tmode == mode && (tmode == 1 || tmode == 2)) {   /* the punch-in: all tracks alike */
                    ch->apos = G_ap[i];
                    TH[i].quiet = G_quiet[i];
                } else if (!hit && (tmode == 1 || tmode == 2))   /* a track's own LFO: its last note */
                    for (j = 1; j < len; j++) if (tr->s[(p0 - j + len) % len].on) { ch->apos = (p0 - j + len) % len; break; }
            }
            play = ch->pos < 0 ? 0 : ch->pos;
            if (tskip) {
                play = ((ch->pos + tskip) % len + len) % len;
            } else if (tmode == 1) {
                fire = e % div == 0;
                play = ch->apos % len;
            } else if (tmode == 2) {
                fire = e % div == 0;
                play = (ch->apos + (e / div) % (trep > 0 ? trep : 1)) % len;
            } else if (tmode == 3) {
                fire = e % (div * 2) == 0;
                play = (ch->apos + e / (div * 2)) % len;
            }
            ch->shown = play;
            if (fire && tmode == mode && (tmode == 1 || tmode == 2) && TH[i].quiet) fire = 0;
            if (fire && !Q.sync_silent) {
                const step_t *st = Q.ev_amt ? ev_step(i, tr, play, len) : &tr->s[play];
                int prob = st ? st->prob : 100, dly = st ? st->dly : 0;
                if (st && st->on && !step_asleep(st, Q.fill) && lfo_of_track(i)) lfo_hit(i, (float)Q.tick_count + (float)sub / (float)mul, &prob, &dly);
                if (st && st->on && !step_asleep(st, Q.fill) && !ch_silent(i) && (st->met <= 1 || ch->loop % st->met == st->mph) &&
                    (prob >= 100 || pl_rng_range(&RNG, 1, 100) <= prob)) {
                    uint32_t when = t + sw + pl_f2u((float)sub * sdur + (float)dly * sdur / 8.0f);
                    int r = trat > 1 ? trat : (st->rat > 1 ? st->rat : 1);   /* the live roll beats the step's own */
                    if (r > 1) {                       /* ratchet: r hits inside one step, fading a little */
                        float span = sdur * div / r, fall = trat > 1 ? 0.07f : 0.04f;
                        for (k = 0; k < r; k++)
                            seq_trigger(i, st, when + pl_f2u((float)k * span), 1.0f - (float)k * fall);
                    } else {
                        seq_trigger(i, st, when, 1.0f);
                    }
                    Q.hit_at[i][play] = when;
                }
                hm_on = 0;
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

/* a hit written into a step: the track's last note, as hard as it was hit, at the keyboard's pitch */
static void step_put(step_t *st, int ch)
{
    *st = CH[ch].last;
    st->on = 1; st->dly = 0; st->met = 1; st->mph = 0; st->prob = 100; st->rat = 1; st->fill = 0;
    if (hit_vol) st->vol = hit_vol;               /* how hard it was hit (Launchpad Pro) */
    if (hit_pit != SEQ_NO_PIT) {                /* the note the keyboard played; past a step's range an octave nearer */
        int p = hit_pit;
        while (p > PIT_HI) p -= 12;
        while (p < PIT_LO) p += 12;
        st->pit = (int8_t)p;
    }
}

/* step input (2.2): the hit goes into step pos of the pattern in use, over what was there */
void seq_step_put(int ch, int pos)
{
    step_put(&S.pat[Q.cur_slot].t[ch].s[pos], ch);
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
    step_put(st, ch);
    if (future) Q.live_skip[ch] = (int)Q.tick_count;
    seq_trigger(ch, st, now, 1.0f);
    return 1;
}

uint32_t seq_stop_at PL_POOL;                        /* (the viewer's WAV of a song: stop at this 16th, 0 never) */

void seq_schedule(uint32_t extra)
{
    uint32_t now, horizon;
#ifdef PL_LINK
    link_poll();
#endif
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
        if (seq_stop_at && Q.tick_count >= seq_stop_at) { Q.playing = 0; break; }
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

static float lfo_amt[4] PL_POOL;                /* FILTER CRUSH FUZZ RING as an LFO sets them now, -1: not */
static float fx_now(int e, int j, uint32_t bits) { return lfo_amt[j] >= 0.0f ? fx_value_of(e, lfo_amt[j]) : eff_value(e, bits); }
/* F0 7D 'F' 'V' 02 playing pattern bpm_lo bpm_hi sixteenth fx x 3 {counter << 2 | sound, level, note} x K S H P
 * {effect, how far its knob is, 0..127} x the effects that sound F7   (fx: a bit per FX_* that sounds, 7 to a byte);
 * returns its length, VIZ_MSG at most */
int seq_viz(uint8_t *m)
{
    uint32_t fx = 0, bits = 0;
    int k, n = 0;
    for (k = 0; k < NFX; k++) if (Q.fx_on[k]) { bits |= 1u << k; fx |= 1u << fx_of(k); }
    m[n++] = 0xF0; m[n++] = 0x7D; m[n++] = 'F'; m[n++] = 'V'; m[n++] = 2;
    m[n++] = Q.playing ? 1 : 0;
    m[n++] = (uint8_t)(Q.cur_slot & 15);
    m[n++] = (uint8_t)(S.bpm & 127); m[n++] = (uint8_t)(S.bpm >> 7 & 127);
    m[n++] = (uint8_t)(Q.tick_count & 15u);
    for (k = 0; k < 3; k++) m[n++] = (uint8_t)(fx >> (7 * k) & 127u);
    for (k = 0; k < NTRK * 3; k++) m[n++] = viz[k / 3][k % 3];
    for (k = 0; k < NFXK; k++) if (fx >> k & 1u) {
        int key = fx_key_in(k, bits), j = k == FX_FILTER ? 0 : k == FX_CRUSH ? 1 : k == FX_FUZZ ? 2 : k == FX_RING ? 3 : -1;
        float a = Q.fx_live[key] ? S.fxamt[key] : Q.fx_use[key];
        if (j >= 0 && lfo_amt[j] >= 0.0f) a = lfo_amt[j];
        m[n++] = (uint8_t)k; m[n++] = (uint8_t)pl_clampi((int)(a * 127.0f + 0.5f), 0, 127);
    }
    m[n++] = 0xF7;
    return n;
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
    if (algo_k >= 0) bits |= (uint16_t)(1u << algo_k);   /* ALGORITHM: at once, also while stopped */
    {   /* the LFOs that sweep an effect on the mix: now, not by the step (a hand on it wins) */
        static const uint8_t SW[4] = {FX_FILTER, FX_CRUSH, FX_FUZZ, FX_RING};
        float pos = seq_pos_now(), a;
        int j, k;
        for (j = 0; j < 4; j++) lfo_amt[j] = -1.0f;
        if (pos >= 0.0f) for (k = 0; k < NFX; k++) {
            for (j = 0; j < 4 && SW[j] != fx_of(k); j++) {}
            if (j == 4 || Q.fx_live[k] || k == algo_k) continue;
            {   /* (the mix: only the LFOs for all tracks; two on one effect: the more) */
                int aim = 0, on = 0;   /* (n: the outer one) */
                for (n = 0; n < NLFOS; n++)
                    if (lfo_on(n) && S.lfo[n].tgt == LT_FX + k) {
                        aim = 1;
                        if (lfo_fx(n, k, pos, &a) && a > lfo_amt[j]) { lfo_amt[j] = a; on = 1; }
                    }
                if (on) bits |= (uint16_t)(1u << k);
                else if (aim) bits &= (uint16_t)~(1u << k);
            }
        }
        for (j = 0; j < 4; j++) {                  /* (the same effect held on another key, or on ALGORITHM: that one) */
            k = fx_key_in(SW[j], bits);
            if (k >= 0 && (Q.fx_live[k] || k == algo_k)) lfo_amt[j] = -1.0f;
        }
    }
    Q.shown_bits = bits;
    eng_set_fx(fx_engine_mask(bits));
    eng_set_filter(fx_key_in(FX_FILTER, bits) >= 0 ? fx_now(FX_FILTER, 0, bits) / 100.0f : 0.0f);
    eng_set_tempo((float)S.bpm);
    eng_set_gate(eff_value(FX_MUTE, bits), eff_value(FX_GATE, bits));
    /* (2.8: the grid starts at a two-bar line; it was the next step's time, which moves on with each step: SWEEP stood
     * nearly still) */
    eng_set_fx_values(fx_now(FX_CRUSH, 1, bits) / 100.0f, eff_value(FX_TAPE, bits), (int)eff_value(FX_REV, bits),
                      fx_now(FX_FUZZ, 2, bits) / 100.0f, (int)eff_value(FX_ECHO, bits), eff_value(FX_SPEW, bits) / 100.0f,
                      fx_now(FX_RING, 3, bits), (int)eff_value(FX_SWEEP, bits),
                      Q.next_sample - pl_f2u((float)(Q.tick_count % 32u) * seq_step_samples()), seq_step_samples());
}
