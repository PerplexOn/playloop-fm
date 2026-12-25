/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the sound engine. A port of PlayLoop's tonic engine (Playdate C) to the FM-1,
 * with these changes for the hardware and for the sound:
 *  - every voice runs at the full rate (the Playdate ran kick, snare and perc at half rate and
 *    interpolated: audible imaging on bright sounds);
 *  - the saw is band-limited (PolyBLEP);
 *  - a voice that is retriggered while it still sounds hands its tail to a fade-out slot (3 ms),
 *    so rolls, ratchets and quick repeats no longer click;
 *  - the reverb is a stereo feedback delay network (4 lines, Householder matrix, damping, input
 *    diffusion and a low cut) instead of three combs and an allpass in mono at 11 kHz;
 *  - the echo ping-pongs left / right from one line;
 *  - tape stop reads the capture with Hermite (4-point) interpolation;
 *  - no libm, no double: the AC79's FPU is single precision. */
#include "pl_engine.h"
#include "pl_math.h"
#include "pl_port.h"

#define BLK 64                       /* the bus is built in blocks; events split them */
#define QSIZE 128
#define PEND 64
#define VOICE_OFF 0.0006f            /* -64 dB: a voice part is finished */
#define FADE_S 0.003f                /* retrigger fade of the old tail */

/* ------------------------------------------------------------ patches */

typedef struct {
    uint8_t wave, mmode, fmode, nshape;
    float freq, oatk, odec, mrate, mamt, nfreq, nq, natk, ndec, mix, dist, eqfreq, eqgain, level;
    float ngain;                     /* noise level match to the Playdate build (see put_patch) */
    float fenv;                      /* a synth voice: the filter envelope, octaves */
} patch_t;
/* A synth voice (2.2, wave 3, PL_SYNTH) reads the same 18 values another way: mmode its machine (CHORD: see CHORDS; DUAL two
 * saws that turn into a sync sweep, PULSE two drifting pulses, TONE phase-modulated sines, BITS a chip that
 * crumbles), mrate the colour (what moves within the machine), mamt the sub, nfreq / nq / fmode the filter,
 * fenv its envelope, natk the glide, ndec the filter decay, mix the noise. */
#define PL_SYNTH 3

/* the factory kit (the same sounds as the Playdate build): wave, freq, oAtk, oDec, mMode, mRate,
 * mAmt, fMode, nFreq, nQ, nShape, nAtk, nDec, mix, dist, eqFreq, eqGain, level */
const float ENG_FACTORY_KIT[ENG_NCH][ENG_NSND][ENG_NPARAM] = {
    {   /* K: kick, long kick, zap kick, tom */
        {0,   52, 0, 0.45f, 0, 0.10f, 30, 0, 3000, 0.7f, 0, 0, 0.03f, 0.08f, 0.35f,  90, 3, 1.00f},
        {0,   46, 0, 1.40f, 0, 0.16f, 20, 0, 2000, 0.7f, 0, 0, 0.02f, 0.04f, 0.20f,  60, 3, 1.00f},
        {1,   55, 0, 0.50f, 0, 0.50f, 44, 0, 2000, 0.7f, 0, 0, 0.02f, 0.00f, 0.50f, 100, 2, 0.90f},
        {0,   95, 0, 0.60f, 0, 0.25f, 12, 0, 1500, 0.7f, 0, 0, 0.03f, 0.06f, 0.15f,   0, 0, 0.90f},
    },
    {   /* S: snare, clap, rim, dirty */
        {1,  185, 0, 0.22f, 0, 0.12f,  8, 2, 1800, 0.8f, 0, 0, 0.30f, 0.55f, 0.30f, 220, 3, 0.90f},
        {0,  200, 0, 0.05f, 0, 0.10f,  0, 1, 1300, 1.8f, 2, 0, 0.35f, 1.00f, 0.30f, 1200, 3, 1.00f},
        {0,  430, 0, 0.07f, 1, 1180, 0.20f, 2, 3000, 0.8f, 0, 0, 0.04f, 0.20f, 0.50f,   0, 0, 0.90f},
        {0,  165, 0, 0.30f, 2, 2500, 0.30f, 0, 6000, 0.9f, 1, 0, 0.28f, 0.50f, 0.55f, 200, 2, 0.85f},
    },
    {   /* H: hat, open hat, shaker, ride */
        {0, 5300, 0, 0.06f, 1, 7900, 0.50f, 2, 7500, 1.2f, 0, 0,     0.08f, 0.70f, 0, 9000, 3, 0.70f},
        {0, 5300, 0, 0.50f, 1, 7900, 0.50f, 2, 7500, 1.2f, 0, 0,     0.60f, 0.70f, 0, 9000, 3, 0.65f},
        {0, 1000, 0, 0.01f, 0, 0.10f, 0,    1, 5500, 1.6f, 1, 0.02f, 0.10f, 1.00f, 0,    0, 0, 0.80f},
        {0, 3100, 0, 1.20f, 1, 4770, 0.60f, 2, 6000, 1.0f, 0, 0,     0.70f, 0.30f, 0, 8000, 2, 0.50f},
    },
    {   /* P: cowbell, conga, zap, clave */
        {1,  540, 0, 0.35f, 1,  800, 0.25f, 1,  800, 1.0f, 0, 0, 0.01f, 0.00f, 0.35f, 800, 4, 0.70f},
        {0,  220, 0, 0.35f, 0, 0.08f, 7,    0, 2500, 0.7f, 0, 0, 0.02f, 0.06f, 0.10f,   0, 0, 0.90f},
        {2,  300, 0, 0.30f, 0, 0.35f, 40,   0, 2000, 0.7f, 0, 0, 0.01f, 0.00f, 0.30f,   0, 0, 0.60f},
        {0, 1800, 0, 0.09f, 0, 0.02f, 5,    0, 2000, 0.7f, 0, 0, 0.01f, 0.00f, 0.20f,   0, 0, 0.80f},
    },
};

/* one kit per pattern (1.1): every note names its bank, so a pattern change sounds right from its first
 * hit. The 18 values are read where the app keeps them (eng_set_kit_source: no copy, 17 KB of RAM saved)
 * and turned into a patch when the note fires. A value is one 32-bit word: an edit cannot tear it. */
static const uint8_t *kit_src;
static int kit_stride, kit_off;
static void make_patch(patch_t *o, int ch, const float *a);
static void kit_get(patch_t *o, int b, int c, int s)
{
    if (!kit_src) { make_patch(o, c, ENG_FACTORY_KIT[c][s]); return; }
    make_patch(o, c, (const float *)(const void *)(kit_src + (b * ENG_NCH * ENG_NSND + c * ENG_NSND + s) * kit_stride + kit_off));
}

static float SR = 44100.0f, INV_SR = 1.0f / 44100.0f;

/* ------------------------------------------------------------ events */

static eng_event_t queue[QSIZE];
static volatile uint32_t q_write, q_read;
static eng_event_t pend[PEND];
static int n_pend;
static volatile uint32_t g_clock;

int eng_push(const eng_event_t *e)
{
    uint32_t w = q_write, next = (w + 1u) & (QSIZE - 1u);
    if (next == q_read) return 0;
    queue[w] = *e;
    PL_BARRIER();
    q_write = next;
    return 1;
}

uint32_t eng_now(void) { return g_clock; }
float eng_sr(void) { return SR; }

/* ------------------------------------------------------------ voice */

static pl_rng_t noise_rng = {0x12345678u};
static inline __attribute__((always_inline)) float white(void)
{
    uint32_t x = noise_rng.s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    noise_rng.s = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

typedef struct {
    int active;
    uint32_t ctr;
    int wave;
    float phase, inc, f0;
    float oenv, oatkinc, ocoef; int oatt;
    float xidx, xphase, xinc;
    int fmode; float a1, a2, a3, k, ic1, ic2;
    union {                          /* a drum's mod and noise, or a synth's oscillators and filter (RAM) */
        struct {
            int mmode; float mamt, menv, mcoef, mphase, minc, mlp, mlpcoef;
            int nshape, natt; float nenv, natkinc, ncoef, nmaincoef, nlin;
            int clapn, clapctr, claplen;
        };
        struct {
            int sw;                  /* the machine: dual, pulse, tone, bits, chord */
            float ph2, ph3, det, subph, color, sub, nmix;
            float fenv, fcoef, famt, fbase;   /* filter: envelope 1 -> 0 (per 8 samples), octaves, cutoff / SR */
            float tgt, gcoef;        /* glide: the increment it goes to, per sample */
            float drift, lfo, mfb;   /* drift, the pulse's own PWM, the tone's feedback */
        };
    };
    float go, gn, drive, comp;
    int eqon; float b0, b1, b2, ea1, ea2, z1, z2;
    float gl, gr;
    float fade, fadestep;            /* tails: 1 -> 0 over FADE_S */
} voice_t;

static voice_t voices[ENG_NCH], tails[ENG_NCH];

static void voice_out(voice_t *v, const patch_t *p, const eng_event_t *e);
static void synth_trigger(voice_t *v, const patch_t *p, const eng_event_t *e);
static void voice_trigger(voice_t *v, voice_t *tail, const patch_t *p, const eng_event_t *e)
{
    float pr = pl_exp2f(e->pitch * (1.0f / 12.0f));
    float dm = e->decmul < 0.05f ? 0.05f : e->decmul;
    float mr = e->modrate < 0.05f ? 0.05f : e->modrate;
    float fc, g, go, gn;

    /* the old note fades out instead of being cut off mid-cycle */
    if (v->active && (v->wave == PL_SYNTH ? v->oenv * v->go : v->oenv * v->go + v->nenv * v->gn) > VOICE_OFF * 4.0f) {
        *tail = *v;
        tail->fade = 1.0f;
        tail->fadestep = 1.0f / (FADE_S * SR);
    }
    if (p->wave == PL_SYNTH) { synth_trigger(v, p, e); return; }

    v->ctr = 0;
    v->wave = p->wave;
    v->f0 = p->freq * pr * INV_SR;
    if (v->f0 > 0.45f) v->f0 = 0.45f;
    v->inc = v->f0;
    v->phase = 0.0f;

    if (p->oatk > 0.0005f) { v->oatt = 1; v->oenv = 0.0f; v->oatkinc = 1.0f / (p->oatk * SR); }
    else { v->oatt = 0; v->oenv = 1.0f; }
    v->ocoef = pl_t60coef(p->odec * dm, SR);

    v->mmode = p->mmode;
    v->mamt = p->mamt * e->modamt;
    v->menv = 1.0f;
    v->mcoef = pl_expf(-6.908f * 8.0f / (p->mrate * mr * SR));   /* per 8 samples */
    v->mphase = 0.0f;
    v->minc = p->mrate * pr * mr * INV_SR;
    if (v->minc > 0.45f) v->minc = 0.45f;
    v->mlp = 0.0f;
    v->mlpcoef = 1.0f - pl_expf(-PL_TWO_PI * p->mrate * mr * INV_SR);

    v->xidx = e->xfm;
    v->xphase = 0.0f;
    v->xinc = v->f0 * 2.76f;
    if (v->xinc > 0.45f) v->xinc = 0.45f;

    fc = p->nfreq * pl_exp2f(e->pitch * (1.0f / 24.0f));
    if (fc < 30.0f) fc = 30.0f;
    if (fc > 16000.0f) fc = 16000.0f;
    if (fc > 0.42f * SR) fc = 0.42f * SR;
    g = pl_tanf(PL_PI * fc * INV_SR);
    v->k = 1.0f / (p->nq < 0.3f ? 0.3f : p->nq);
    v->a1 = 1.0f / (1.0f + g * (g + v->k));
    v->a2 = g * v->a1;
    v->a3 = g * v->a2;
    v->ic1 = v->ic2 = 0.0f;
    v->fmode = p->fmode;

    v->nshape = p->nshape;
    if (p->natk > 0.0005f) { v->natt = 1; v->nenv = 0.0f; v->natkinc = 1.0f / (p->natk * SR); }
    else { v->natt = 0; v->nenv = 1.0f; }
    v->nmaincoef = pl_t60coef(p->ndec * dm, SR);
    v->ncoef = v->nmaincoef;
    v->nlin = 1.0f / ((p->ndec * dm < 0.001f ? 0.001f : p->ndec * dm) * SR);
    v->clapn = 0;
    if (p->nshape == 2) {              /* three short bursts, then the tail: 11 ms apart */
        v->clapn = 3;
        v->claplen = (int)(0.011f * SR);
        v->clapctr = v->claplen;
        v->ncoef = pl_t60coef(0.02f, SR);
    }

    go = 2.0f * (1.0f - p->mix); if (go > 1.0f) go = 1.0f;
    gn = 2.0f * p->mix;          if (gn > 1.0f) gn = 1.0f;
    v->go = go * e->vol;
    v->gn = gn * e->vol * p->ngain;
    voice_out(v, p, e);
}

static void voice_out(voice_t *v, const patch_t *p, const eng_event_t *e)   /* drive, eq, pan, level */
{
    float pan;
    if (p->dist > 0.001f) {
        v->drive = 1.0f + p->dist * p->dist * 24.0f;
        v->comp = 1.0f / pl_ftanh(v->drive);
    } else {
        v->drive = 0.0f;
        v->comp = 1.0f;
    }

    v->eqon = (p->eqgain != 0.0f && p->eqfreq > 0.0f);
    if (v->eqon) {
        float ef = p->eqfreq > 0.45f * SR ? 0.45f * SR : p->eqfreq;
        float A = pl_exp2f(p->eqgain * (3.3219281f / 40.0f));   /* 10^(g/40) */
        float w0 = PL_TWO_PI * ef * INV_SR;
        float alpha = pl_sinf(w0) / (2.0f * 0.9f);
        float cs = pl_cosf(w0);
        float a0 = 1.0f + alpha / A;
        v->b0 = (1.0f + alpha * A) / a0;
        v->b1 = (-2.0f * cs) / a0;
        v->b2 = (1.0f - alpha * A) / a0;
        v->ea1 = (-2.0f * cs) / a0;
        v->ea2 = (1.0f - alpha / A) / a0;
        v->z1 = v->z2 = 0.0f;
    }

    pan = e->pan;
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    v->gl = p->level * (pan > 0.0f ? 1.0f - pan : 1.0f);
    v->gr = p->level * (pan < 0.0f ? 1.0f + pan : 1.0f);
    v->fade = 1.0f;
    v->fadestep = 0.0f;
    v->active = 1;
}

/* ---- the synth voice (2.2): two oscillators and a sub into a filter with its own envelope, then the amp.
 * Pitch, length, the step's bend (filter envelope) and rate (filter decay), tone, FM and morph all act on it. */
static void synth_trigger(voice_t *v, const patch_t *p, const eng_event_t *e)
{
    float pr = pl_exp2f(e->pitch * (1.0f / 12.0f));
    float dm = e->decmul < 0.05f ? 0.05f : e->decmul;
    float mr = e->modrate < 0.05f ? 0.05f : e->modrate;
    float tgt = p->freq * pr * INV_SR, was = v->inc;
    int glide = p->natk > 0.002f && v->active && v->wave == PL_SYNTH && was > 0.0f;
    if (tgt > 0.45f) tgt = 0.45f;
    v->ctr = 0;
    v->wave = PL_SYNTH;
    v->sw = p->mmode;
    v->f0 = tgt;
    v->tgt = tgt;
    v->inc = glide ? was : tgt;
    v->gcoef = glide ? pl_expf(-1.0f / (p->natk * SR)) : 0.0f;
    if (!glide) {                                  /* the second oscillator starts anywhere: no two notes alike */
        v->phase = v->subph = v->ph3 = v->mfb = 0.0f;
        v->ph2 = 0.5f + 0.5f * white();
        v->lfo = 0.5f + 0.5f * white();
        v->drift = white() * 0.0015f;
        if (p->mmode == 4) {                       /* a chord: every note starts somewhere else (together they would click) */
            v->ph3 = 0.5f + 0.5f * white(); v->subph = 0.5f + 0.5f * white(); v->mfb = 0.5f + 0.5f * white();
        }
    } else if (p->mmode == 4) v->mfb = pl_wrap01(v->mfb + 1.0f);   /* (a glide out of TONE: its feedback was signed) */
    v->color = p->mrate;
    v->det = p->mmode == 0 ? pl_exp2f((p->mrate < 0.5f ? p->mrate * 2.0f : 1.0f) * (0.3f / 12.0f))  /* up to 30 cents */
           : pl_exp2f(0.07f / 12.0f);                                                             /* pulses: 7 cents */
    v->sub = p->mamt;
    v->nmix = p->mix * 0.7f;

    if (p->oatk > 0.0005f) { v->oatt = 1; v->oenv = 0.0f; v->oatkinc = 1.0f / (p->oatk * SR); }
    else { v->oatt = 0; v->oenv = 1.0f; }
    v->ocoef = pl_t60coef(p->odec * dm, SR);

    v->fbase = p->nfreq * pl_exp2f(e->pitch * (1.0f / 24.0f)) * INV_SR;   /* half the key */
    v->famt = p->fenv * e->modamt;
    v->fenv = 1.0f;
    v->fcoef = pl_t60coef(p->ndec * mr, SR * 0.125f);
    v->k = 1.0f / (p->nq < 0.5f ? 0.5f : p->nq);
    v->fmode = p->fmode;
    v->ic1 = v->ic2 = 0.0f;
    v->ctr = 0;

    v->xidx = e->xfm;
    v->xphase = 0.0f;
    v->xinc = tgt * 2.76f;
    if (v->xinc > 0.45f) v->xinc = 0.45f;

    v->go = e->vol * 0.8f;
    v->gn = 0.0f;
    voice_out(v, p, e);
}

/* PolyBLEP residual for a unit step at phase t (0..1), increment dt */
static inline float polyblep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

/* The voice runs in short passes, each a tight loop without decisions inside (the oscillator once
 * per mod mode and wave, the noise once per filter), then drive and EQ when they are on. */
static inline __attribute__((always_inline))
void osc_pass(voice_t *v, float *out, int n, const int mmode, const int wave)
{
    const float f0 = v->f0, mamt = v->mamt, mcoef = v->mcoef, minc = v->minc, mlpcoef = v->mlpcoef;
    const float xidx = v->xidx, xinc = v->xinc, oatkinc = v->oatkinc, ocoef = v->ocoef, go = v->go;
    uint32_t ctr = v->ctr;
    float phase = v->phase, inc = v->inc, oenv = v->oenv;
    float menv = v->menv, mphase = v->mphase, mlp = v->mlp, xphase = v->xphase;
    int oatt = v->oatt, i;
    const int xon = xidx != 0.0f;
    for (i = 0; i < n; i++) {
        float pm = 0.0f, o;
        if (mmode == 0) {
            if ((ctr & 7u) == 0u) {
                inc = f0 * pl_exp2f(mamt * menv * (1.0f / 12.0f));
                if (inc > 0.45f) inc = 0.45f;
                menv *= mcoef;
            }
        } else if (mmode == 1) {
            pm = mamt * pl_fsin01(mphase);
            mphase += minc;
            if (mphase >= 1.0f) mphase -= 1.0f;
        } else {
            mlp += mlpcoef * (white() - mlp);
            pm = mamt * mlp * 4.0f;
        }
        ctr++;
        if (xon) {
            pm += xidx * pl_fsin01(xphase);
            xphase += xinc;
            if (xphase >= 1.0f) xphase -= 1.0f;
        }
        if (wave == 0) {
            o = pl_fsin01(pl_wrap01(phase + pm));
        } else if (wave == 1) {
            float x = pl_wrap01(phase + pm + 0.25f) - 0.5f;
            o = 1.0f - 4.0f * (x < 0.0f ? -x : x);
        } else {
            float t = pl_wrap01(phase + pm + 0.5f);
            o = 2.0f * t - 1.0f - polyblep(t, inc);
        }
        phase += inc;
        if (phase >= 1.0f) phase -= 1.0f;
        if (oatt) {
            oenv += oatkinc;
            if (oenv >= 1.0f) { oenv = 1.0f; oatt = 0; }
        } else {
            oenv *= ocoef;
        }
        out[i] = o * oenv * go;
    }
    v->ctr = ctr;
    v->phase = phase; v->inc = inc; v->oenv = oenv; v->oatt = oatt;
    v->menv = menv; v->mphase = mphase; v->mlp = mlp; v->xphase = xphase;
}

static inline __attribute__((always_inline))
void noise_pass(voice_t *v, float *out, int n, const int fmode, const int add)
{
    const float a1 = v->a1, a2 = v->a2, a3 = v->a3, k = v->k, gn = v->gn;
    const float natkinc = v->natkinc, nlin = v->nlin, nmaincoef = v->nmaincoef;
    const int nshape = v->nshape, claplen = v->claplen;
    float ic1 = v->ic1, ic2 = v->ic2, nenv = v->nenv, ncoef = v->ncoef;
    int natt = v->natt, clapn = v->clapn, clapctr = v->clapctr, i;
    for (i = 0; i < n; i++) {
        float in = white();
        float v3 = in - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        float nz, y;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        nz = fmode == 0 ? v2 : (fmode == 1 ? v1 : in - k * v1 - v2);
        if (natt) {
            nenv += natkinc;
            if (nenv >= 1.0f) { nenv = 1.0f; natt = 0; }
        } else if (nshape == 1) {
            nenv -= nlin;
            if (nenv < 0.0f) nenv = 0.0f;
        } else {
            nenv *= ncoef;
        }
        if (clapn) {
            if (--clapctr <= 0) {
                nenv = 1.0f;
                clapctr = claplen;
                if (--clapn == 0) ncoef = nmaincoef;
            }
        }
        y = nz * nenv * gn;
        out[i] = add ? out[i] + y : y;
    }
    v->ic1 = ic1; v->ic2 = ic2; v->nenv = nenv; v->ncoef = ncoef;
    v->natt = natt; v->clapn = clapn; v->clapctr = clapctr;
}

/* ---- CHORD (2.7): the machine that plays up to six saws at once, a chord on the note: which one is the colour's
 * value (21 steps), how it is laid out the sub's (7 steps). One filter, one amp for all of them: a voice's cost, not
 * six. The phases sit where the other machines keep their oscillators, PWM and feedback: no RAM of its own. */
static const int8_t CHORDS[ENG_NCHORD][6] = {      /* semitones, upwards; 0 after the first: the end */
    {0, 7, 12}, {0, 4, 7, 12}, {0, 3, 7, 12}, {0, 2, 7, 12}, {0, 5, 7, 12}, {0, 4, 7, 9}, {0, 3, 7, 9},
    {0, 4, 7, 10}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 4, 7, 10, 14}, {0, 4, 7, 11, 14}, {0, 3, 7, 10, 14},
    {0, 4, 7, 14}, {0, 4, 7, 11, 14, 18}, {0, 3, 7, 10, 14, 17}, {0, 4, 10, 14, 21}, {0, 4, 7, 11, 14, 21},
    {0, 3, 7, 10, 14, 21}, {0, 3, 6, 9}, {0, 5, 10, 15, 20},
};
static inline __attribute__((always_inline))      /* (inside the voices' loop: that runs from RAM, out of a call's reach of the flash) */
int chord_notes(float color, float sub, int8_t *o)   /* its notes, how many */
{
    const int8_t *c = CHORDS[pl_clampi((int)(color * (float)(ENG_NCHORD - 1) + 0.5f), 0, ENG_NCHORD - 1)];
    int v = pl_clampi((int)(sub * (float)(ENG_NVOICING - 1) + 0.5f), 0, ENG_NVOICING - 1), n = 1, j;
    o[0] = 0;
    while (n < 6 && c[n]) { o[n] = c[n]; n++; }
    if (v >= 1 && v <= 3) { for (j = 0; j < v && j < n; j++) o[j] = (int8_t)(o[j] + 12); }   /* inversions: the lowest go up */
    else if (v == 4) o[1] = (int8_t)(o[1] + 12);                       /* open: the second note an octave up */
    else if (v == 5) { for (j = 1; j < n; j += 2) o[j] = (int8_t)(o[j] + 12); }              /* wide: every other one */
    else if (v == 6) o[0] = -12;                                       /* bass: the root an octave down */
    for (j = 1; j < n; j++) {                      /* (never the same note twice: two saws in unison may cancel) */
        int i;
        for (i = 0; i < j; i++) if (o[i] == o[j]) { o[j] = (int8_t)(o[j] + 12); i = -1; }
    }
    return n;
}
int eng_chord(float color, float sub, int8_t *o) { return chord_notes(color, sub, o); }   /* (for the screen) */

/* The machines. Each runs into the same saturated filter and amp; the filter envelope (F.DECAY) also
 * moves the timbre inside the machine (the sync's ratio, the tone's index), so a note opens and settles.
 * All drift a little (a slow random walk, about 2 cents), as two analogue oscillators would. */
static inline __attribute__((always_inline))
void synth_pass(voice_t *v, float *out, int n, const int sw)
{
    const int fmode = v->fmode;
    const float tgt = v->tgt, gcoef = v->gcoef, det = v->det, c = v->color, sub = v->sub, nmix = v->nmix;
    const float xidx = v->xidx, xinc = v->xinc, oatkinc = v->oatkinc, ocoef = v->ocoef, go = v->go, k = v->k;
    const float fbase = v->fbase, famt = v->famt, fcoef = v->fcoef;
    /* DUAL: the second saw comes in up to half the colour, the sync voice past it */
    const float dmix = c < 0.5f ? c * 2.0f : 1.0f, smix = c > 0.5f ? (c - 0.5f) * 2.0f : 0.0f;
    const float dnorm = 1.0f / (1.0f + 0.55f * dmix);
    float cp[6], cr[6], ci[6], cg = 0.0f;          /* CHORD: phases, ratios, increments, level */
    int cn = 0;
    /* PULSE: width from the colour, its own slow PWM; BITS: tri to pulse, then the crumble */
    const float pw0 = 0.5f - 0.36f * c;
    const float bpw = c < 0.6f ? 0.5f : c < 0.8f ? 0.25f : 0.125f, bsteps = (float)(int)(32.0f - 26.0f * c), binv = 1.0f / bsteps;
    float phase = v->phase, ph2 = v->ph2, ph3 = v->ph3, subph = v->subph, inc = v->inc, oenv = v->oenv, xphase = v->xphase;
    float a1 = v->a1, a2 = v->a2, a3 = v->a3, ic1 = v->ic1, ic2 = v->ic2, fenv = v->fenv;
    float drift = v->drift, lfo = v->lfo, mfb = v->mfb;
    float dr = 1.0f + drift, ratio = 1.0f, idx1 = 0.0f, idx2 = 0.0f, pw = pw0;
    uint32_t ctr = v->ctr;
    int oatt = v->oatt, i;
    const int xon = xidx != 0.0f;
    if (sw == 4) {
        static const float CENT[6] = {0.0f, 0.0013f, -0.0013f, 0.002f, -0.002f, 0.0007f};   /* a hair apart: alive, not out of tune */
        int8_t no[6];
        int j;
        cn = chord_notes(c, sub, no);
        cp[0] = v->phase; cp[1] = v->ph2; cp[2] = v->ph3; cp[3] = v->subph; cp[4] = v->lfo; cp[5] = v->mfb;
        for (j = 0; j < 6; j++) { cr[j] = j < cn ? pl_exp2f((float)no[j] * (1.0f / 12.0f) + CENT[j]) : 0.0f; ci[j] = pl_minf(inc * dr * cr[j], 0.45f); }
        cg = cn > 5 ? 0.35f : cn > 4 ? 0.38f : cn > 3 ? 0.425f : 0.49f;
    } else {   /* the timbre as it stands (a pass can start between two updates) */
        float te = 0.35f + 0.65f * fenv;
        ratio = 1.0f + smix * 6.0f * te;
        pw = pw0 + 0.08f * pl_fsin01(lfo);
        idx1 = c * 1.25f * te;
        idx2 = (c > 0.55f ? (c - 0.55f) * 1.6f : 0.0f) * te * te;
    }
    for (i = 0; i < n; i++) {
        float pm = 0.0f, o, t, v1, v2, v3, y, ii;
        if ((ctr & 7u) == 0u) {                    /* every 8 samples: filter, drift, the machine's timbre */
            float fc = fbase * pl_exp2f(famt * fenv), g, te = 0.35f + 0.65f * fenv;
            if (fc > 0.42f) fc = 0.42f;
            if (fc < 0.0007f) fc = 0.0007f;
            g = pl_tanf(PL_PI * fc);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            fenv *= fcoef;
            drift = drift * 0.9995f + white() * 0.00004f;
            dr = 1.0f + drift;
            if (sw == 4) { int j; for (j = 0; j < cn; j++) ci[j] = pl_minf(inc * dr * cr[j], 0.45f); }
            if (sw == 0) ratio = 1.0f + smix * 6.0f * te;
            if (sw == 1) {
                lfo += 0.00011f;                   /* about 0.6 hz */
                if (lfo >= 1.0f) lfo -= 1.0f;
                pw = pw0 + 0.08f * pl_fsin01(lfo);
            }
            if (sw == 2) {
                idx1 = c * 1.25f * te;
                idx2 = (c > 0.55f ? (c - 0.55f) * 1.6f : 0.0f) * te * te;
            }
        }
        ctr++;
        if (gcoef > 0.0f) inc = tgt + (inc - tgt) * gcoef;
        ii = inc * dr;
        if (xon) {
            pm = xidx * pl_fsin01(xphase);
            xphase += xinc;
            if (xphase >= 1.0f) xphase -= 1.0f;
        }
        t = pm != 0.0f ? pl_wrap01(phase + pm) : phase;
        if (sw == 0) {                             /* DUAL: two saws, then a resonant sync voice */
            float i2 = ii * det;
            o = 2.0f * t - 1.0f - polyblep(t, ii);
            o = (o + dmix * (2.0f * ph2 - 1.0f - polyblep(ph2, i2))) * dnorm;
            ph2 += i2;
            if (ph2 >= 1.0f) ph2 -= 1.0f;
            if (smix > 0.0f) o = o * (1.0f - 0.75f * smix) + smix * 1.3f * pl_fsin01(pl_wrap01(t * ratio)) * (1.0f - t);
        } else if (sw == 1) {                      /* PULSE: two, a few cents apart, both breathing */
            float i2 = ii * det, t2 = t - pw, u2 = ph2 - (1.0f - pw);
            if (t2 < 0.0f) t2 += 1.0f;
            if (u2 < 0.0f) u2 += 1.0f;
            o = (t < pw ? 1.0f : -1.0f) + polyblep(t, ii) - polyblep(t2, ii);
            o += 0.7f * ((ph2 < 1.0f - pw ? 1.0f : -1.0f) + polyblep(ph2, i2) - polyblep(u2, i2));
            o *= 0.6f;
            ph2 += i2;
            if (ph2 >= 1.0f) ph2 -= 1.0f;
        } else if (sw == 2) {                      /* TONE: a sine, a fed-back modulator, a bright one at 3 */
            float m = pl_fsin01(pl_wrap01(t + 0.18f * c * mfb));
            float m2 = idx2 > 0.0f ? pl_fsin01(ph3) : 0.0f;
            mfb = m;
            o = pl_fsin01(pl_wrap01(t + idx1 * m + idx2 * m2));
            ph3 += ii * 3.0f;
            if (ph3 >= 1.0f) ph3 -= 1.0f;
        } else if (sw == 4) {                      /* CHORD: a saw a note */
            int j;
            o = 0.0f;
            for (j = 0; j < cn; j++) {
                float u = xon ? pl_wrap01(cp[j] + pm) : cp[j], d = ci[j];
                o += 2.0f * u - 1.0f - polyblep(u, d);
                cp[j] += d;
                if (cp[j] >= 1.0f) cp[j] -= 1.0f;
            }
            o *= cg;
        } else {                                   /* BITS: a 4-bit triangle, a stepped pulse, fewer steps per cycle */
            float tq = pl_floorf(t * bsteps) * binv, x = tq + 0.25f, q;
            if (x >= 1.0f) x -= 1.0f;
            x -= 0.5f;
            q = pl_floorf((1.0f - 4.0f * (x < 0.0f ? -x : x)) * 7.5f + 0.5f) * (1.0f / 7.5f);
            o = c < 0.4f ? q : (c < 0.55f ? 0.5f * q + 0.4f * (tq < bpw ? 1.0f : -1.0f) : (tq < bpw ? 0.8f : -0.8f));
        }
        if (sw != 4 && sub > 0.0f) {
            float s = pl_fsin01(subph);
            o += sub * (sw == 3 ? (s < 0.0f ? -0.7f : 0.7f) : s);
            subph += ii * 0.5f;
            if (subph >= 1.0f) subph -= 1.0f;
        }
        if (nmix > 0.0f) o += nmix * white();
        phase += ii;
        if (phase >= 1.0f) phase -= 1.0f;
        o = pl_ftanh(o * 1.25f);                   /* into the filter warm */
        v3 = o - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        y = fmode == 0 ? v2 : (fmode == 1 ? v1 : o - k * v1 - v2);
        if (oatt) {
            oenv += oatkinc;
            if (oenv >= 1.0f) { oenv = 1.0f; oatt = 0; }
        } else {
            oenv *= ocoef;
        }
        out[i] = y * oenv * go;
    }
    v->phase = phase; v->ph2 = ph2; v->ph3 = ph3; v->subph = subph; v->inc = inc; v->oenv = oenv; v->oatt = oatt;
    v->xphase = xphase; v->a1 = a1; v->a2 = a2; v->a3 = a3; v->ic1 = ic1 + 1e-20f; v->ic2 = ic2; v->fenv = fenv;
    v->drift = drift; v->lfo = lfo; v->mfb = mfb;
    v->ctr = ctr;
    if (sw == 4) { v->phase = cp[0]; v->ph2 = cp[1]; v->ph3 = cp[2]; v->subph = cp[3]; v->lfo = cp[4]; v->mfb = cp[5]; }
}

PL_HOT static void voice_post(voice_t *v, float *out, int n);
PL_HOT static void voice_core(voice_t *v, float *out, int n)
{
    const int oscon = v->go > 0.0f, noiseon = v->gn > 0.0f;
    int i;
    if (v->wave == PL_SYNTH) {
        switch (v->sw) {                         /* the wave a constant: each case its own tight loop */
        case 0: synth_pass(v, out, n, 0); break;
        case 1: synth_pass(v, out, n, 1); break;
        case 2: synth_pass(v, out, n, 2); break;
        case 4: synth_pass(v, out, n, 4); break;
        default: synth_pass(v, out, n, 3); break;
        }
        voice_post(v, out, n);
        if (!v->oatt && v->oenv * v->go < VOICE_OFF) v->active = 0;
        return;
    }
    if (oscon) {
        switch (v->mmode * 3 + v->wave) {      /* constants: each case is its own tight loop */
        case 0: osc_pass(v, out, n, 0, 0); break;
        case 1: osc_pass(v, out, n, 0, 1); break;
        case 2: osc_pass(v, out, n, 0, 2); break;
        case 3: osc_pass(v, out, n, 1, 0); break;
        case 4: osc_pass(v, out, n, 1, 1); break;
        case 5: osc_pass(v, out, n, 1, 2); break;
        case 6: osc_pass(v, out, n, 2, 0); break;
        case 7: osc_pass(v, out, n, 2, 1); break;
        default: osc_pass(v, out, n, 2, 2); break;
        }
    } else {
        v->ctr += (uint32_t)n;
    }
    if (noiseon) {
        switch (v->fmode * 2 + oscon) {
        case 0: noise_pass(v, out, n, 0, 0); break;
        case 1: noise_pass(v, out, n, 0, 1); break;
        case 2: noise_pass(v, out, n, 1, 0); break;
        case 3: noise_pass(v, out, n, 1, 1); break;
        case 4: noise_pass(v, out, n, 2, 0); break;
        default: noise_pass(v, out, n, 2, 1); break;
        }
    } else if (!oscon) {
        for (i = 0; i < n; i++) out[i] = 0.0f;
    }
    voice_post(v, out, n);
    if (noiseon && !v->natt && v->clapn == 0 && v->nenv * v->gn < VOICE_OFF) v->gn = 0.0f;
    if (oscon && !v->oatt && v->oenv * v->go < VOICE_OFF) v->go = 0.0f;
    if (!v->oatt && !v->natt && v->clapn == 0 && v->oenv * v->go < VOICE_OFF && v->nenv * v->gn < VOICE_OFF)
        v->active = 0;
}

PL_HOT static void voice_post(voice_t *v, float *out, int n)   /* drive, then eq */
{
    int i;
    if (v->drive > 0.0f) {
        const float drive = v->drive, comp = v->comp;
        for (i = 0; i < n; i++) out[i] = pl_ftanh(out[i] * drive) * comp;
    }
    if (v->eqon) {
        const float b0 = v->b0, b1 = v->b1, b2 = v->b2, ea1 = v->ea1, ea2 = v->ea2;
        float z1 = v->z1, z2 = v->z2;
        for (i = 0; i < n; i++) {
            float x = out[i];
            float y = b0 * x + z1;
            z1 = b1 * x - ea1 * y + z2;
            z2 = b2 * x - ea2 * y;
            out[i] = y;
        }
        v->z1 = z1 + 1e-20f; v->z2 = z2;
    }
}

static float vtmp[BLK];

PL_HOT static void voice_render(voice_t *v, float *L, float *R, int n)
{
    const float gl = v->gl, gr = v->gr;
    int i;
    voice_core(v, vtmp, n);
    if (v->fadestep > 0.0f) {                      /* a tail: ramps down, then it is done */
        float f = v->fade, fs = v->fadestep;
        for (i = 0; i < n; i++) {
            float y = vtmp[i] * f;
            L[i] += y * gl;
            R[i] += y * gr;
            f -= fs;
            if (f <= 0.0f) { f = 0.0f; fs = 0.0f; }
        }
        v->fade = f;
        if (f <= 0.0f) v->active = 0;
        return;
    }
    for (i = 0; i < n; i++) {
        L[i] += vtmp[i] * gl;
        R[i] += vtmp[i] * gr;
    }
}

/* ------------------------------------------------------------ master state */

static volatile int fx_mask;
static volatile float fx_filter, fx_tempo = 120.0f, fx_crush = 0.18f, fx_tape_sec = 0.6f, fx_fuzz = 0.5f;
static volatile int fx_rev_div = 4, fx_echo_div = 3, fx_swp_div = 8;
static volatile float fx_spew_fb = 0.9f;          /* spew: loop feedback, past 1 it sings by itself */
static volatile float fx_ring_hz = 220.0f, fx_step = 5512.5f;
static volatile uint32_t fx_anchor;
static volatile int cap_on, sync_on;
static volatile float sync_level = -0.95f;         /* the pulse goes down (the Pocket Operators count that edge) */
static volatile float mx_vol = 1.0f, mx_comp, mx_drive, mx_verb, mx_master = 1.0f;

/* meters */
static volatile float mt_out, mt_gr, mt_heat, mt_verb, mt_load, mt_busy, mt_span;
static volatile int mt_over;

static volatile float fx_mute_sec PL_POOL, fx_gate_len PL_POOL;   /* MUTE's fade, GATE's length in 16ths (2.8) */
static float cut_g PL_POOL;                        /* how far the two have shut the sound: 0 open .. 1 silent */
static float mute_g PL_POOL;

static float duck = 1.0f;
static float cr_l, cr_r;
static int cr_ctr;
static float filt_sm;
static float fic1l, fic2l, fic1r, fic2r;
static int fmode_was PL_POOL;                      /* the filter's mode in the block before */
static float fz_m, rg_m, rg_c = 1.0f, rg_s;
static float fz_a PL_POOL;                         /* the fuzz amount now (an LFO moves it: glides) */
static float master_sm = 1.0f;

static float kl[BLK], kr[BLK], ml[BLK], mr[BLK];
/* the track mixer (1.3): each track's level, pan, drive and reverb send, set from the song; the send bus feeds
 * the reverb when a send is below full (the tracks after the kick ducked by the kick's duck, per segment: RAM) */
static volatile uint8_t tk_gain[ENG_NCH] = {255, 255, 255, 255}, tk_drv[ENG_NCH];   /* bytes, not floats: RAM */
static volatile uint8_t tk_send[ENG_NCH] = {255, 255, 255, 255};
static volatile int8_t tk_pan[ENG_NCH];                    /* -127..127 */
static volatile float tk_pk[ENG_NCH];
static float tk_gl[ENG_NCH] PL_POOL, tk_gr[ENG_NCH] PL_POOL;   /* the gains now: glide to the set ones (no clicks) */
static float vk[BLK];

/* the stems (USB STEMS): each track's voices on their own, mono, before the bus (duck, effects, master), for one
 * eng_render call of up to STEM_N frames. Only while asked for: the voices then go through a scratch pair first. */
#define STEM_N 128  /* one FM-1 half; the host sim renders in pieces of 128 too */
static float stem_m[ENG_NCH][STEM_N] PL_POOL;
static float st_l[BLK], st_r[BLK];                     /* (RAM: the pool is full) */
static volatile int stems_on;
static int stem_off;
void eng_set_stems(int on) { stems_on = on != 0; }
const float *eng_stem(int c) { return stem_m[c & (ENG_NCH - 1)]; }

/* sync pulses: their own lane, never delayed by notes */
#define CKQ 32
static uint32_t ck_time[CKQ];
static volatile uint32_t ck_write, ck_read;
static int clk_at = -1, clk_left;

/* MIDI clock out (2.0): start and the 24 ticks a beat, scheduled ahead like the notes, sent from here when their
 * block comes (plat_midi_rt: USB and Bluetooth); a stop drops what is still queued and sends stop at once */
#define MRQ 32
static uint32_t mr_time[MRQ] PL_POOL;
static uint8_t mr_st[MRQ] PL_POOL;
static volatile uint32_t mr_write PL_POOL, mr_read PL_POOL;   /* (RAM is short: the pool, the same SRAM) */
static volatile uint8_t mr_stop PL_POOL;
void plat_midi_rt(uint8_t st);

/* MIDI notes out (2.5.4): note on and its note off, each at its sample, sent when their block comes
 * (plat_midi_msg). Not a queue but a few slots, looked through each block: offs come later than the ons after
 * them. A full house drops a note whole (on and off), never an off alone; stop sends the offs still waiting */
#define MNQ 48
static uint32_t mn_time[MNQ] PL_POOL;
static uint32_t mn_msg[MNQ] PL_POOL;               /* status | d1 << 8 | d2 << 16; 0: free */
void plat_midi_msg(uint32_t msg);
#define CLKLEN_S 0.010f                            /* 10 ms: survives the jack's coupling caps */

/* ---- echo: one mono line, ping-pong taps at d (left) and 2d (right) */
#define ECN 40000                                  /* 0.9 s at 44.1 kHz, 16 bit (80 KB) */
static int16_t ec_buf[ECN] PL_POOL;
static uint32_t ec_w, ec_quiet = ECN * 2u;
static float ec_lp;
#define EC_SCALE 8000.0f
static uint32_t ec_d PL_POOL, ec_o PL_POOL;          /* the delay now, and the one fading out */
static float ec_x PL_POOL;                           /* the fade: 0..1 (1: none) */
#define EC_MONO 0.45f   /* a long time (no room for the right tap): the repeat on both sides, each from one
                        * line. As loud as the ping-pong (2.0.0: about 5 dB louder above 3/16 at 120 BPM) */
#define EC_RD(w, dd) ((float)ec_buf[(w) >= (dd) ? (w) - (dd) : (w) + ECN - (dd)] * (1.0f / EC_SCALE))

/* ---- spew (1.1, in the spirit of Dedalus): a short feedback delay at half rate, 16 bit, with a dark
 * band-limited loop and a soft clip inside. Every hit rolls a new loop length, 5 to 15 ms; the knob
 * pushes the feedback past 100 %, the loop then howls and the clip keeps it bounded. Above ~90 % a slow
 * wow bends the repeats. Costs nothing while off and quiet. */
#define SPN 2048                                   /* 93 ms at 22 kHz (4 KB) */
static int16_t sp_buf[SPN];
static uint32_t sp_w, sp_quiet = SPN * 2u, sp_rng = 0x9E3779B9u;
static float sp_lp, sp_hp, sp_acc, sp_pv, sp_ov, sp_send, sp_fb, sp_c = 1.0f, sp_s;
static float sp_dl = 220.0f, sp_dt = 220.0f;
static int sp_ph;
static volatile int sp_hit;

/* ---- capture of the finished mix for tape stop and reverse: stereo, 16 bit */
#ifndef PL_CAPN
#define PL_CAPN 45056                              /* 1.02 s at 44.1 kHz (176 KB): tape stop's 2 s brake lags 1 s */
#endif
#define CAPS 8000.0f
static int16_t cap[PL_CAPN * 2] PL_POOL;
static uint32_t cap_w, cap_count;
static int tape_on, rev_on, last_mode;
static float tape_lag, tape_el, fx_mix;
static uint32_t rev_anchor, rev_k;

static inline int16_t to_cap(float x)
{
    float v = x * CAPS;
    if (v > 32767.0f) v = 32767.0f;
    if (v < -32768.0f) v = -32768.0f;
    return (int16_t)v;
}
static inline float cap_at(uint32_t i, int side) { return (float)cap[(i % PL_CAPN) * 2u + (uint32_t)side]; }

/* lag samples behind the newest captured one (cw - 1), Hermite between its neighbours */
static inline float cap_read_back(uint32_t cw, int side, float lag)
{
    uint32_t whole = pl_f2u(lag), i0 = cw - 1u - whole;
    float f = lag - (float)whole;
    float xm1 = cap_at(i0 + 1u, side), x0 = cap_at(i0, side), x1 = cap_at(i0 - 1u, side), x2 = cap_at(i0 - 2u, side);
    float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return (((c3 * f + c2) * f + c1) * f + x0) * (1.0f / CAPS);
}

/* ---- reverb: a 4-line FDN at half rate, stereo out */
#define RV_N 4
#define RV_MAX 1801
static const int rv_len[RV_N] = {1031, 1327, 1523, 1801};       /* at 22.05 kHz: 47 .. 82 ms */
static int16_t rv_line[RV_N][RV_MAX] PL_POOL;   /* 16 bit, x RV_SCALE: 14 KB */
#define RV_SCALE 16384.0f
static int rv_pos[RV_N];
static float rv_lp[RV_N], rv_g[RV_N];
#define AP1 142
#define AP2 107
static float rv_ap1[AP1], rv_ap2[AP2];
static int rv_p1, rv_p2;
static float rv_sm, rv_hp, rv_hpx, rv_acc, rv_l0, rv_r0, rv_l1, rv_r1, rv_decay_for = -1.0f;
static float rv_mph[RV_N] PL_POOL;                 /* SPACE (2.2): the lines' slow wobble */
static int rv_space_for PL_POOL;                   /* (0 ROOM, 1 SPACE; the decay is set again on any change) */
static int rv_mode PL_POOL;                        /* the mode the lines hold now (1 + space; 0 empty): a change clears them */
static float rv_lpi PL_POOL;                       /* SPACE: the input's low-pass before the quarter rate */
static float rv_h2 PL_POOL, rv_h2x PL_POOL;        /* SPACE: the low cut's second pole */
static int rv_tick;
static volatile float rv_pre PL_POOL, rv_cut PL_POOL, rv_tone PL_POOL;   /* 2.7, its own page: how much sooner the wash comes
                                                    * (0 as before .. 1 at once), the low cut (octaves), dark -1 .. 1 bright */

static void rv_set_decay(float amt, int space)     /* RT60 0.4 .. 3.4 s with the amount; SPACE 3 .. 25 s */
{
    float rt = space ? 3.0f + amt * amt * 22.0f : 0.4f + amt * amt * 3.0f, sr2 = SR * (space ? 0.25f : 0.5f);
    int i;
    for (i = 0; i < RV_N; i++)                     /* g = 10^(-3 len / (rt sr)) */
        rv_g[i] = pl_exp2f(-3.0f * 3.3219281f * (float)rv_len[i] / (rt * sr2));
    rv_decay_for = amt;
    rv_space_for = space;
}

static inline float allpass(float *buf, int *pos, int len, float x, float g)
{
    float b = buf[*pos];
    float y = b - g * x;
    buf[*pos] = x + g * y + 1e-20f;
    if (++*pos >= len) *pos = 0;
    return y;
}

/* compressor */
static float c_env, c_gain = 1.0f, c_target = 1.0f;
static float c_sd PL_POOL, c_ss PL_POOL, c_rat = 1.0f;           /* the compressor hears the drums: their share of the mix (2.2) */
static float dr_xl PL_POOL, dr_xr PL_POOL, dr_gl PL_POOL, dr_gr PL_POOL;         /* drive: the last input and its antiderivative, per side */
static float dr_l1 PL_POOL, dr_l2 PL_POOL, dr_r1 PL_POOL, dr_r2 PL_POOL;         /* drive: the last two outputs, for the top-end lift */
static float dr_pl PL_POOL, dr_pr PL_POOL, dr_ql PL_POOL, dr_qr PL_POOL;         /* drive: the bass taken out before, put back after */
static float c_hl PL_POOL, c_hxl PL_POOL, c_hr PL_POOL, c_hxr PL_POOL;          /* compressor: its ears' low cut */
/* the antiderivative of pl_ftanh: x^2/18 + 4/3 ln(1 + x^2/3) inside +-3, |x| + c beyond (continuous, as is
 * its slope); the drive takes the slope between two samples of it, which keeps its overtones from folding */
static inline float drive_G(float x)
{
    float ax = pl_absf(x), x2;
    if (ax >= 3.0f) return ax - 0.65160977f;
    x2 = x * x;
    return x2 * (1.0f / 18.0f) + 0.92419624f * pl_log2f(1.0f + x2 * (1.0f / 3.0f));   /* 4/3 ln 2 */
}

/* the safety net (1.1): should a value ever turn into NaN or infinity (an unstable filter), every state
 * that feeds back is cleared, so the engine heals within one block instead of staying silent */
static inline int not_finite(float x)
{
    union { float f; uint32_t i; } u;
    u.f = x;
    return (u.i & 0x7F800000u) == 0x7F800000u;
}
static void panic_reset(void)
{
    pl_memset(voices, 0, sizeof voices);
    pl_memset(tails, 0, sizeof tails);
    fz_m = rg_m = rg_s = 0.0f; rg_c = 1.0f;
    pl_memset(ec_buf, 0, sizeof ec_buf); ec_lp = 0.0f;
    pl_memset(sp_buf, 0, sizeof sp_buf);
    sp_lp = sp_hp = sp_acc = sp_pv = sp_ov = sp_send = sp_fb = sp_s = 0.0f; sp_c = 1.0f; sp_ph = 0;
    pl_memset(cap, 0, sizeof cap);
    tape_lag = tape_el = fx_mix = 0.0f;
    duck = 1.0f; cr_l = cr_r = 0.0f; filt_sm = 0.0f;
    fic1l = fic2l = fic1r = fic2r = 0.0f;
    pl_memset(rv_line, 0, sizeof rv_line); pl_memset(rv_ap1, 0, sizeof rv_ap1); pl_memset(rv_ap2, 0, sizeof rv_ap2);
    pl_memset(rv_lp, 0, sizeof rv_lp);
    rv_sm = rv_hp = rv_hpx = rv_acc = rv_l0 = rv_r0 = rv_l1 = rv_r1 = 0.0f;
    c_env = 0.0f; c_gain = c_target = 1.0f;
    /* (2.2) the states added since: one NaN left in any of them would be back in the next block, for good */
    rv_lpi = rv_h2 = rv_h2x = 0.0f; rv_mode = 0;
    dr_xl = dr_xr = dr_gl = dr_gr = dr_l1 = dr_l2 = dr_r1 = dr_r2 = 0.0f;
    dr_pl = dr_pr = dr_ql = dr_qr = 0.0f;
    c_hl = c_hxl = c_hr = c_hxr = 0.0f;
    pl_memset(tk_gl, 0, sizeof tk_gl); pl_memset(tk_gr, 0, sizeof tk_gr);
}

/* ------------------------------------------------------------ morph and tone */

static void morph_patch(patch_t *o, const patch_t *a, const patch_t *b, float t)
{
    const patch_t *h = t < 0.5f ? a : b;
    float af, bf;
    if ((a->wave == PL_SYNTH) != (b->wave == PL_SYNTH)) { *o = *h; return; }   /* a drum and a synth: the half way */
    o->fenv = pl_lerpf(a->fenv, b->fenv, t);
    o->wave = h->wave; o->mmode = h->mmode; o->fmode = h->fmode; o->nshape = h->nshape;
    o->freq = pl_lerplog(a->freq, b->freq, t);
    o->oatk = pl_lerpf(a->oatk, b->oatk, t);
    o->odec = pl_lerplog(a->odec, b->odec, t);
    o->mrate = a->wave == PL_SYNTH ? pl_lerpf(a->mrate, b->mrate, t) : pl_lerplog(a->mrate, b->mrate, t);
    o->mamt = pl_lerpf(a->mamt, b->mamt, t);
    o->nfreq = pl_lerplog(a->nfreq, b->nfreq, t);
    o->nq = pl_lerpf(a->nq, b->nq, t);
    o->natk = pl_lerpf(a->natk, b->natk, t);
    o->ndec = pl_lerplog(a->ndec, b->ndec, t);
    o->mix = pl_lerpf(a->mix, b->mix, t);
    o->dist = pl_lerpf(a->dist, b->dist, t);
    af = a->eqgain != 0.0f ? a->eqfreq : b->eqfreq;   /* an EQ that is off has no frequency */
    bf = b->eqgain != 0.0f ? b->eqfreq : a->eqfreq;
    o->eqfreq = pl_lerplog(af, bf, t);
    o->eqgain = pl_lerpf(a->eqgain, b->eqgain, t);
    o->level = pl_lerpf(a->level, b->level, t);
    o->ngain = pl_lerpf(a->ngain, b->ngain, t);
}

static void tone_patch(patch_t *o, float t)        /* bright opens the noise filter, adds bite */
{
    t = pl_clampf(t, -1.0f, 1.0f);
    if (o->wave == PL_SYNTH) {                     /* a synth: the filter, two octaves either way */
        o->nfreq *= pl_exp2f(t * 2.0f);
        if (o->eqfreq > 0.0f) o->eqfreq *= pl_exp2f(t);
        if (t > 0.0f) o->dist = pl_minf(1.0f, o->dist + t * 0.15f);
        return;
    }
    o->nfreq *= pl_exp2f(t * 1.5f);
    if (o->eqfreq > 0.0f) o->eqfreq *= pl_exp2f(t);
    o->mamt *= 1.0f + 0.5f * t;
    o->mix = pl_clampf(o->mix + t * 0.12f, 0.0f, 1.0f);
    if (t > 0.0f) o->dist += t * 0.2f;
    if (o->dist > 1.0f) o->dist = 1.0f;
}

/* an LFO on a synth's own value (2.2; on CHORD the machine's sweep takes it in too): v -1..1 across the value's whole range */
static void synth_mod(patch_t *o, int k, float v)
{
    switch (k) {
    case 0: o->mmode = (uint8_t)pl_clampi((int)((float)o->mmode + v * 3.0f + (v < 0.0f ? -0.5f : 0.5f)), 0, o->mmode > 3 ? 4 : 3); break;
    case 1: o->mrate = pl_clampf(o->mrate + v, 0.0f, 1.0f); break;
    case 2: o->mamt = pl_clampf(o->mamt + v, 0.0f, 1.0f); break;
    case 3: o->mix = pl_clampf(o->mix + v, 0.0f, 1.0f); break;
    case 4: o->natk = pl_clampf(o->natk + v * 0.5f, 0.0f, 1.0f); break;
    case 5: o->nq = pl_clampf(o->nq * pl_exp2f(v * 3.0f), 0.5f, 12.0f); break;
    case 6: o->fenv = pl_clampf(o->fenv + v * 5.0f, -4.0f, 6.0f); break;
    default: o->dist = pl_clampf(o->dist + v * 0.6f, 0.0f, 1.0f); break;
    }
}

static void fire_event(const eng_event_t *e)
{
    patch_t p;
    if (e->kind == 1) { duck = 0.2f; return; }
    if (e->ch >= ENG_NCH || e->snd >= ENG_NSND || e->bank >= ENG_NBANK) return;
    kit_get(&p, e->bank, e->ch, e->snd);
    if (e->smk && p.wave == PL_SYNTH) {            /* the LFOs on the synth's own values: this note */
        if (e->smk & 15) synth_mod(&p, (e->smk & 15) - 1, (float)e->smv[0] / 100.0f);
        if (e->smk >> 4) synth_mod(&p, (e->smk >> 4) - 1, (float)e->smv[1] / 100.0f);
    }
    if ((e->mamt > 0.001f && e->mto != e->snd) || e->tone != 0.0f) {
        patch_t t = p;
        if (e->mamt > 0.001f && e->mto != e->snd && e->mto < ENG_NSND) {
            patch_t b;
            kit_get(&b, e->bank, e->ch, e->mto);
            if (p.wave == PL_SYNTH && b.wave != PL_SYNTH) {   /* a synth towards a drum: towards its own open take */
                b = p;
                b.nfreq = pl_minf(p.nfreq * 2.5f, 16000.0f);
                b.mrate = pl_minf(p.mrate + 0.3f, 1.0f);
                b.dist = pl_minf(p.dist + 0.2f, 1.0f);
                b.fenv = pl_minf(p.fenv + 1.0f, 6.0f);
            }
            morph_patch(&t, &p, &b, e->mamt > 1.0f ? 1.0f : e->mamt);
        }
        if (e->tone != 0.0f) tone_patch(&t, e->tone);
        voice_trigger(&voices[e->ch], &tails[e->ch], &t, e);
    } else {
        voice_trigger(&voices[e->ch], &tails[e->ch], &p, e);
    }
    sp_hit = 1;                                    /* spew: the next block rolls a new loop length */
}

/* ------------------------------------------------------------ the bus */

static inline float grid_phase(float len)          /* 0..1 inside a grid-locked cycle, at this block */
{
    int32_t rel = (int32_t)(g_clock - fx_anchor);
    float r = (float)rel, p = r - len * pl_floorf(r / len);
    return p / len;
}

static void svf_low(float *x, int n, float *s1, float *s2, float a1, float a2, float a3)
{
    float c1 = *s1, c2 = *s2;
    int i;
    for (i = 0; i < n; i++) {
        float v3 = x[i] + 1e-18f - c2;
        float v1 = a1 * c1 + a2 * v3;
        float v2 = c2 + a2 * c1 + a3 * v3;
        c1 = 2.0f * v1 - c1;
        c2 = 2.0f * v2 - c2;
        x[i] = v2;
    }
    *s1 = c1; *s2 = c2;
}

static void svf_high(float *x, int n, float *s1, float *s2, float a1, float a2, float a3, float k)
{
    float c1 = *s1, c2 = *s2;
    int i;
    for (i = 0; i < n; i++) {
        float in = x[i];
        float v3 = in + 1e-18f - c2;
        float v1 = a1 * c1 + a2 * v3;
        float v2 = c2 + a2 * c1 + a3 * v3;
        c1 = 2.0f * v1 - c1;
        c2 = 2.0f * v2 - c2;
        x[i] = in - k * v1 - v2;
    }
    *s1 = c1; *s2 = c2;
}

static void render_block(float *outl, float *outr, int n)
{
    float *L = kl, *R = kr;
    int pos = 0, c, i, mask, fmode;
    float ftg, fa1 = 0.0f, fa2 = 0.0f, fa3 = 0.0f, fk, step, tempo, drv, cmp, vamt;
    float pk_out = 0.0f, pk_gr = 0.0f, pk_heat = 0.0f, pk_verb = 0.0f;
    const float filt_k = 0.0542582f * (float)n / 64.0f * 44100.0f * INV_SR;

    if (mr_stop) {                                 /* stop: what is queued goes, stop goes out */
        mr_stop = 0;
        mr_read = mr_write;
        plat_midi_rt(0xFC);
        for (i = 0; i < MNQ; i++) {                /* the notes: the offs at once, the ons not at all */
            uint32_t m = mn_msg[i];
            if (m && (m & 0xF0u) == 0x80u) plat_midi_msg(m);
            mn_msg[i] = 0;
        }
    }
    for (c = 0; c < 2; c++)                        /* the notes due in this block: the offs first, then the ons */
        for (i = 0; i < MNQ; i++) {
            uint32_t m = mn_msg[i];
            if (!m || ((m & 0xF0u) == 0x90u) != (c == 1) || (int32_t)(mn_time[i] - g_clock) >= n) continue;
            plat_midi_msg(m);
            mn_msg[i] = 0;
        }
    while (mr_read != mr_write) {                  /* the clock's due messages (block-accurate: 2.9 ms) */
        int32_t dt = (int32_t)(mr_time[mr_read] - g_clock);
        if (dt >= n) break;
        plat_midi_rt(mr_st[mr_read]);
        PL_BARRIER();
        mr_read = (mr_read + 1u) & (MRQ - 1u);
    }
    clk_at = -1;
    while (ck_read != ck_write) {                  /* the next pulse: in this block, or long due */
        int32_t dt = (int32_t)(ck_time[ck_read] - g_clock);
        if (dt >= n) break;
        if (clk_at < 0) clk_at = dt < 0 ? 0 : dt;
        ck_read = (ck_read + 1u) & (CKQ - 1u);
        if (dt >= 0) break;
    }
    for (i = 0; i < n; i++) kl[i] = kr[i] = ml[i] = mr[i] = vk[i] = 0.0f;
    c_sd = c_ss = 0.0f;

    while (pos < n) {                              /* voices, split at each event's sample */
        int next = n;
        for (i = 0; i < n_pend;) {
            int32_t dt = (int32_t)(pend[i].time - (g_clock + (uint32_t)pos));
            if (dt <= 0) {
                if (pend[i].kind == 2) clk_at = pos;
                else fire_event(&pend[i]);
                pend[i] = pend[--n_pend];
            } else {
                if (dt < next - pos) next = pos + dt;
                i++;
            }
        }
        for (c = 0; c < ENG_NCH; c++) {          /* each track through the scratch: level, drive, pan, send */
            float *dl = c == 0 ? kl : ml, *dr = c == 0 ? kr : mr, *dv = vk;
            float g = (float)tk_gain[c] * (1.0f / 255.0f), pn = (float)tk_pan[c] * (1.0f / 127.0f), dv01 = (float)tk_drv[c] * (1.0f / 255.0f);
            float snd = (float)tk_send[c] * (1.0f / 255.0f) * (c == 0 ? 1.0f : duck), gl, gr, pk = tk_pk[c];
            int m = next - pos, j, stem = stems_on && stem_off + n <= STEM_N;
            float *sm = stem ? &stem_m[c][stem_off + pos] : 0;
            gl = g * (pn > 0.0f ? 1.0f - pn : 1.0f);
            gr = g * (pn < 0.0f ? 1.0f + pn : 1.0f);
            if (!tails[c].active && !voices[c].active) {
                if (stem) for (j = 0; j < m; j++) sm[j] = 0.0f;
                tk_gl[c] = gl; tk_gr[c] = gr;      /* silent: no glide needed */
                continue;
            }
            for (j = 0; j < m; j++) st_l[j] = st_r[j] = 0.0f;
            if (tails[c].active) PL_FAR(voice_render)(&tails[c], st_l, st_r, m);
            if (voices[c].active) PL_FAR(voice_render)(&voices[c], st_l, st_r, m);
            if (dv01 > 0.001f) {                   /* the track's own drive, before its level */
                float gi = 0.5f + dv01 * 5.5f, dout = 1.0f / pl_ftanh(gi);
                for (j = 0; j < m; j++) { st_l[j] = pl_ftanh(st_l[j] * gi) * dout; st_r[j] = pl_ftanh(st_r[j] * gi) * dout; }
            }
            {
            float cl = tk_gl[c], cr = tk_gr[c];
            const int syn = voices[c].wave == PL_SYNTH;
            for (j = 0; j < m; j++) {
                float l, r, a;
                cl += (gl - cl) * 0.004f;          /* (about 6 ms) */
                cr += (gr - cr) * 0.004f;
                l = st_l[j] * cl; r = st_r[j] * cr;
                a = pl_absf(l) > pl_absf(r) ? pl_absf(l) : pl_absf(r);
                dl[pos + j] += l;
                dr[pos + j] += r;
                dv[pos + j] += (l + r) * snd;
                if (a > pk) pk = a;
                if (stem) sm[j] = (st_l[j] + st_r[j]) * 0.5f * g;
                if (syn) c_ss += a; else c_sd += a;
            }
            tk_gl[c] = cl; tk_gr[c] = cr;
            }
            tk_pk[c] = pk;
        }
        pos = next;
    }

    mask = fx_mask;
    ftg = fx_filter;
    if (mask & FXE_SWEEP) {                        /* sweep: the low-pass swings with the beat */
        float st = fx_step < 1000.0f ? 1000.0f : fx_step;
        float ph = grid_phase(st * (float)(fx_swp_div < 1 ? 1 : fx_swp_div));
        float cc = 0.5f - 0.5f * pl_fsin01(pl_wrap01(ph + 0.25f));
        ftg = -0.9f + 0.7f * cc;
    }
    filt_sm += filt_k * (ftg - filt_sm);
    fmode = filt_sm < -0.04f ? 1 : (filt_sm > 0.04f ? 2 : 0);
    fk = (mask & FXE_SWEEP) ? 0.35f : 1.0f / 1.6f;
    if (fmode) {
        float fc = fmode == 1 ? 16000.0f * pl_exp2f(filt_sm * 6.5f) : 40.0f * pl_exp2f(filt_sm * 7.0f), g;
        if (fc > 0.45f * SR) fc = 0.45f * SR;
        g = pl_tanf(PL_PI * fc * INV_SR);
        fa1 = 1.0f / (1.0f + g * (g + fk));
        fa2 = g * fa1;
        fa3 = g * fa2;
    } else {
        fic1l = fic2l = fic1r = fic2r = 0.0f;
    }
    tempo = fx_tempo < 30.0f ? 30.0f : fx_tempo;
    drv = pl_clampf(mx_drive, 0.0f, 1.0f);
    cmp = pl_clampf(mx_comp, 0.0f, 1.0f);
    vamt = pl_clampf(pl_absf(mx_verb), 0.0f, 1.0f);   /* below zero: SPACE */
    step = fx_step < 1000.0f ? 1000.0f : fx_step;

    {   /* bus: kick dry, everything else ducked by the kick */
        float d = duck;
        const float dk = 0.00025f * 44100.0f * INV_SR;
        for (i = 0; i < n; i++) {
            d += (1.0f - d) * dk;
            L[i] = kl[i] + ml[i] * d;
            R[i] = kr[i] + mr[i] * d;
        }
        duck = d;
    }

    if (mask & FXE_CRUSH) {                        /* crush: sample and hold plus coarse steps */
        float ca = pl_clampf(fx_crush, 0.0f, 1.0f);
        int hold = 2 + (int)(ca * 22.0f), cc = cr_ctr;
        float q = 24.0f - ca * 20.0f, iq = 1.0f / q, cl = cr_l, crr = cr_r;
        for (i = 0; i < n; i++) {
            if (--cc <= 0) {
                cc = hold;
                cl = (float)(int32_t)(L[i] * q) * iq;
                crr = (float)(int32_t)(R[i] * q) * iq;
            }
            L[i] = cl;
            R[i] = crr;
        }
        cr_ctr = cc; cr_l = cl; cr_r = crr;
    }

    if ((mask & FXE_RING) || rg_m > 0.0f) {        /* ring mod: the carrier turns a pointer */
        float tg = (mask & FXE_RING) ? 1.0f : 0.0f, m = rg_m;
        float hz = pl_clampf(fx_ring_hz, 20.0f, 4000.0f);
        float w = PL_TWO_PI * hz * INV_SR;
        float cw = 1.0f - w * w * 0.5f, sw = w - w * w * w * (1.0f / 6.0f);
        float cc = rg_c, sn = rg_s, r;
        for (i = 0; i < n; i++) {
            float nc = cc * cw - sn * sw, g;
            m += (tg - m) * 0.005f;
            sn = sn * cw + cc * sw;
            cc = nc;
            g = 1.0f + m * (sn * 1.4f - 1.0f);
            L[i] *= g;
            R[i] *= g;
        }
        r = 1.5f - 0.5f * (cc * cc + sn * sn);     /* keep the pointer on the circle */
        rg_c = cc * r; rg_s = sn * r;
        rg_m = (tg == 0.0f && m < 0.0005f) ? 0.0f : m;
    }

    if ((mask & FXE_FUZZ) || fz_m > 0.0f) {        /* fuzz: hard clip, cheap and nasty */
        float tg = (mask & FXE_FUZZ) ? 1.0f : 0.0f, m = fz_m;
        float a, gn;
        fz_a += (pl_clampf(fx_fuzz, 0.0f, 1.0f) - fz_a) * 0.15f;
        a = fz_a; gn = 2.0f + a * a * 60.0f;
        for (i = 0; i < n; i++) {
            float l = L[i] * gn, r = R[i] * gn;
            m += (tg - m) * 0.005f;
            l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
            r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
            L[i] += (l * 0.55f - L[i]) * m;
            R[i] += (r * 0.55f - R[i]) * m;
        }
        fz_m = (tg == 0.0f && m < 0.0005f) ? 0.0f : m;
    }

    if (fmode == 1 && fmode_was == 0) {            /* the low-pass comes in: from where the signal is (else it
                                                    * starts at zero: a click each time a sweep passes the middle) */
        fic1l = fic1r = 0.0f;
        fic2l = L[0]; fic2r = R[0];
    }
    fmode_was = fmode;
    if (fmode == 1) {                              /* the morphing filter */
        svf_low(L, n, &fic1l, &fic2l, fa1, fa2, fa3);
        svf_low(R, n, &fic1r, &fic2r, fa1, fa2, fa3);
    } else if (fmode == 2) {
        svf_high(L, n, &fic1l, &fic2l, fa1, fa2, fa3, fk);
        svf_high(R, n, &fic1r, &fic2r, fa1, fa2, fa3, fk);
    }

    if ((mask & FXE_ECHO) || ec_quiet < ECN) {     /* echo: ping-pong, rings out on its own */
        int send = (mask & FXE_ECHO) != 0;
        int ediv = fx_echo_div < 1 ? 1 : fx_echo_div;
        uint32_t tgt = pl_f2u((float)ediv * step), w = ec_w;
        float lp = ec_lp, pk = 0.0f, sg = send ? 0.5f : 0.0f, x = ec_x;
        if (tgt > ECN - 2u) tgt = ECN - 2u;
        if (tgt < 1u) tgt = 1u;
        if (ec_d == 0u) { ec_d = tgt; x = 1.0f; }   /* (the first time) */
        if (x >= 1.0f && (tgt > ec_d + 256u || ec_d > tgt + 256u)) {   /* a new time: the old tap fades out, the new in */
            ec_o = ec_d; ec_d = tgt; x = 0.0f;
        }
        for (i = 0; i < n; i++) {
            float yd, yr, fb, wv, q;
            int ppn = 2u * ec_d <= ECN - 2u;
            if (x >= 1.0f && (i & 15) == 0 && ec_d != tgt) ec_d += ec_d < tgt ? 1u : (uint32_t)-1;   /* small moves:
                                                    * a sample at a time (the tempo as it follows a clock) */
            yd = EC_RD(w, ec_d);
            yr = ppn ? EC_RD(w, 2u * ec_d) : yd;
            fb = yr * (ppn ? 0.3025f : 0.55f);
            yr *= ppn ? 0.55f : EC_MONO;
            yd *= ppn ? 1.0f : EC_MONO;
            if (x < 1.0f) {                        /* fading: the old time too */
                int ppo = 2u * ec_o <= ECN - 2u;
                float od = EC_RD(w, ec_o), orr = ppo ? EC_RD(w, 2u * ec_o) : od;
                float ofb = orr * (ppo ? 0.3025f : 0.55f);
                orr *= ppo ? 0.55f : EC_MONO;
                od *= ppo ? 1.0f : EC_MONO;
                yd = od + (yd - od) * x;
                yr = orr + (yr - orr) * x;
                fb = ofb + (fb - ofb) * x;
                x += 1.0f / 1024.0f;
            }
            lp += 0.4f * (fb - lp);
            wv = (L[i] + R[i]) * sg + lp;
            q = wv * EC_SCALE;
            q = q > 32767.0f ? 32767.0f : (q < -32767.0f ? -32767.0f : q);
            ec_buf[w] = (int16_t)q;
            if (++w >= ECN) w = 0;
            if (pl_absf(wv) > pk) pk = pl_absf(wv);
            L[i] += yd * 0.7f;
            R[i] += yr * 0.7f;
        }
        ec_w = w; ec_lp = lp; ec_x = x > 1.0f ? 1.0f : x;
        if (pk < 0.0002f && !send) ec_quiet += (uint32_t)n; else ec_quiet = 0;
        if (ec_quiet >= ECN) { pl_memset(ec_buf, 0, sizeof ec_buf); ec_lp = 0.0f; }
    }

    if ((mask & FXE_SPEW) || sp_quiet < SPN * 2u) {   /* spew: feedback delay, half rate */
        int on = (mask & FXE_SPEW) != 0, ph = sp_ph, wow;
        float fset = pl_clampf(fx_spew_fb, 0.0f, 1.25f);
        float tgs = on ? 0.25f : 0.0f;             /* (two samples of L + R) / 4 */
        float tgf = on ? fset : (fset < 0.7f ? fset : 0.7f);   /* let go: it dies away */
        float dl = sp_dl, dt, lp = sp_lp, hp = sp_hp, acc = sp_acc, pv = sp_pv, ov = sp_ov;
        float sg = sp_send, fb = sp_fb, wc = sp_c, sn = sp_s, pk = 0.0f, r;
        const float wsw = 0.000228f;               /* wow: a 0.8 Hz pointer at 22 kHz */
        uint32_t sw_ = sp_w;
        if (sp_hit) {                              /* a hit: 5..15 ms */
            sp_hit = 0;
            sp_rng ^= sp_rng << 13; sp_rng ^= sp_rng >> 17; sp_rng ^= sp_rng << 5;
            sp_dt = (0.005f + 0.010f * (float)(sp_rng >> 8) * (1.0f / 16777216.0f)) * SR * 0.5f;
        }
        dt = sp_dt;
        wow = fb > 0.9f || tgf > 0.9f;             /* the pointer only turns when it bends */
        for (i = 0; i < n; i++) {
            float o;
            acc += L[i] + R[i];
            if (++ph >= 2) {
                float wpos, fr, a, b, dd, x, ax;
                uint32_t whole;
                ph = 0;
                sg += (tgs - sg) * 0.01f;
                fb += (tgf - fb) * 0.002f;
                dl += (dt - dl) * 0.05f;           /* glides to a new length in about a millisecond */
                wpos = dl;
                if (wow) {
                    float nc = wc - sn * wsw, wd = fb > 0.9f ? (fb - 0.9f) * 0.03f : 0.0f;   /* up to ~1 % */
                    sn += wc * wsw; wc = nc;
                    wpos *= 1.0f + wd * sn;
                }
                whole = pl_f2u(wpos);
                fr = wpos - (float)whole;
                a = sp_buf[(sw_ - whole) & (SPN - 1u)];
                b = sp_buf[(sw_ - whole - 1u) & (SPN - 1u)];
                dd = (a + (b - a) * fr) * (1.0f / 8000.0f);
                lp += 0.55f * (dd - lp);            /* ~2.8 kHz: the repeats get darker */
                hp += 0.03f * (lp - hp);           /* ~100 Hz: no kick build-up */
                x = (lp - hp) * fb + acc * sg;
                x = x > 1.5f ? 1.5f : (x < -1.5f ? -1.5f : x);
                x -= x * x * x * (4.0f / 27.0f);   /* soft clip: tops out at 1 */
                sp_buf[sw_ & (SPN - 1u)] = (int16_t)(x * 8000.0f);
                sw_++;
                ax = pl_absf(x);
                if (ax > pk) pk = ax;
                acc = 0.0f;
                pv = ov; ov = dd * 0.8f;
            }
            o = pv + (ov - pv) * (float)(ph + 1) * 0.5f;
            L[i] += o;
            R[i] += o;
        }
        r = 1.5f - 0.5f * (wc * wc + sn * sn);       /* keep the wow pointer on the circle */
        sp_c = wc * r; sp_s = sn * r;
        sp_w = sw_; sp_lp = lp; sp_hp = hp; sp_acc = acc; sp_pv = pv; sp_ov = ov;
        sp_send = sg; sp_fb = fb; sp_ph = ph; sp_dl = dl;
        if (pk < 0.0002f && !on) sp_quiet += (uint32_t)n; else sp_quiet = 0;
        if (sp_quiet >= SPN * 2u) {                /* rung out: clear, then sleep */
            pl_memset(sp_buf, 0, sizeof sp_buf);
            sp_lp = sp_hp = sp_acc = sp_pv = sp_ov = sp_send = sp_fb = 0.0f;
        }
    }

    if (drv > 0.001f) {                            /* drive: antiderivative anti-aliasing (ADAA, first order) */
        float gi = (1.0f + drv * 7.0f) * 0.5f;
        float dout = 1.0f / pl_ftanh(gi) * (1.0f + drv * 0.15f);
        float xl = dr_xl, xr = dr_xr, gl = dr_gl, gr = dr_gr, l1 = dr_l1, l2 = dr_l2, r1 = dr_r1, r2 = dr_r2;
        float pl = dr_pl, pr = dr_pr, ql = dr_ql, qr = dr_qr;
        const float ea = 0.1f;                    /* the slope between samples dulls the top (cos(pi f / fs)): */
        /* (2.2) the bass goes in 8 dB lower and is lifted back after: kick and bass keep their weight, but no longer
         * intermodulate with everything above them (the mush of a driven mix); the top saturates as before */
        const float bk = 0.0214f * 44100.0f * INV_SR, ba = 0.6f;   /* ~150 Hz */
        for (i = 0; i < n; i++) {                  /* a 3-tap lift puts it back to about 12 kHz */
            float a, b, ga, gb, da, db, l, r, h;
            pl += bk * (L[i] - pl); pr += bk * (R[i] - pr);
            a = (L[i] - ba * pl) * gi; b = (R[i] - ba * pr) * gi;
            ga = drive_G(a); gb = drive_G(b); da = a - xl; db = b - xr;
            l = (da > 1e-3f || da < -1e-3f) ? (ga - gl) / da : pl_ftanh(0.5f * (a + xl));
            r = (db > 1e-3f || db < -1e-3f) ? (gb - gr) / db : pl_ftanh(0.5f * (b + xr));
            xl = a; xr = b; gl = ga; gr = gb;
            h = pl_absf(a) - pl_absf(l);
            L[i] = ((1.0f + 2.0f * ea) * l1 - ea * (l + l2)) * dout + ba * ql;   /* the bass back: 1 / (1 - ba LP) */
            R[i] = ((1.0f + 2.0f * ea) * r1 - ea * (r + r2)) * dout + ba * qr;
            ql += bk * (L[i] - ql); qr += bk * (R[i] - qr);
            l2 = l1; l1 = l; r2 = r1; r1 = r;
            if (h > pk_heat) pk_heat = h;
        }
        dr_xl = xl; dr_xr = xr; dr_gl = gl; dr_gr = gr; dr_l1 = l1; dr_l2 = l2; dr_r1 = r1; dr_r2 = r2;
        dr_pl = pl; dr_pr = pr; dr_ql = ql; dr_qr = qr;
    } else {
        dr_xl = dr_xr = dr_gl = dr_gr = dr_l1 = dr_l2 = dr_r1 = dr_r2 = 0.0f;
        dr_pl = dr_pr = dr_ql = dr_qr = 0.0f;
    }

    if (cmp > 0.001f) {                            /* stereo-linked compressor */
        float thr = 1.0f - cmp * 0.7f, ex = 1.0f - 1.0f / (1.5f + cmp * 6.5f), make;
        float env = c_env, gain = c_gain, tgt = c_target;
        const float ka = 0.0075f * 44100.0f * INV_SR, kr2 = 0.00016f * 44100.0f * INV_SR, kg = 0.02f * 44100.0f * INV_SR;
        float rat = c_rat;
        if (c_sd + c_ss > 1e-6f) {                 /* drums only: 1, exactly as before the synths */
            float t = c_sd / (c_sd + c_ss);
            rat += (t - rat) * (t < rat ? 0.6f : 0.15f);
        }
        c_rat = rat;
        /* its make-up is the drum bus's: the synths' share of the mix does not push the output clip. (2.2) The make-up
         * is what the curve takes from a full-scale peak, plus 1 dB: before, it gave up to 4 dB more than that and
         * pushed the mix into the soft clip (the mush with COMP and DRIVE up) */
        make = 1.0f + (pl_exp2f(-ex * pl_log2f(thr)) * 1.12f - 1.0f) * rat;
        {
        float hl = c_hl, hxl = c_hxl, hr = c_hr, hxr = c_hxr;
        const float hc = 1.0f - 0.0128f * 44100.0f * INV_SR;   /* its ears cut below ~90 Hz: a sub no longer pumps the mix */
        for (i = 0; i < n; i++) {
            float al, ar, a, g;
            hl = hc * (hl + L[i] - hxl); hxl = L[i];
            hr = hc * (hr + R[i] - hxr); hxr = R[i];
            al = pl_absf(hl) * rat; ar = pl_absf(hr) * rat;
            a = al > ar ? al : ar;
            env += (a - env) * (a > env ? ka : kr2);          /* 3 ms / 140 ms */
            if ((i & 15) == 0)
                tgt = env > thr ? pl_exp2f(ex * pl_log2f(thr / env)) : 1.0f;
            gain += (tgt - gain) * kg;
            g = gain * make;
            L[i] *= g;
            R[i] *= g;
            if (1.0f - gain > pk_gr) pk_gr = 1.0f - gain;
        }
        c_hl = hl; c_hxl = hxl; c_hr = hr; c_hxr = hxr;
        }
        c_env = env; c_gain = gain; c_target = tgt;
    } else {
        c_gain = 1.0f;
    }

    /* the reverb (2.2: after drive and compressor, a return as on a desk): its tail is neither crushed by the drive
     * nor pumped by the compressor, and a full SPACE no longer turns the whole mix to mush through them. Tape stop
     * and reverse come after it, so they still take the tail along */
    if (vamt > 0.0f || rv_sm > 0.0005f) {          /* reverb: FDN at half rate (SPACE: a quarter), stereo */
        float sm = rv_sm, acc = rv_acc, l0 = rv_l0, r0 = rv_r0, l1 = rv_l1, r1 = rv_r1;
        float hp = rv_hp, hpx = rv_hpx, lpi = rv_lpi, h2 = rv_h2, h2x = rv_h2x, wet, damp, apg, hpc, inmix, irate, dry, early;
        int ph = rv_tick, space = mx_verb < 0.0f, rate, j, io[RV_N], et[4];
        float fr[RV_N];
        int sends = (tk_send[0] & tk_send[1] & tk_send[2] & tk_send[3]) != 255;
        if (sm == 0.0f || rv_mode != 1 + space) {  /* from silence, or the other mode: no old tail (at another rate) */
            pl_memset(rv_line, 0, sizeof rv_line);
            pl_memset(rv_ap1, 0, sizeof rv_ap1);
            pl_memset(rv_ap2, 0, sizeof rv_ap2);
            pl_memset(rv_lp, 0, sizeof rv_lp);
            l0 = r0 = l1 = r1 = acc = hp = hpx = lpi = h2 = h2x = 0.0f;
            ph = 0;
            rv_mode = 1 + space;
        }
        /* SPACE (2.2): the same lines run at a quarter of the rate, so each is twice as long (94 .. 163 ms): a hall,
         * not a room. A long tail (up to 25 s), a dense start, the lines wobbling a few samples (no metal ring), the
         * low end kept out, and turned up the dry signal steps back: the notes sink into the wash. No extra memory,
         * and half the work of ROOM. */
        rate = space ? 4 : 2;
        irate = space ? 0.25f : 0.5f;
        damp = space ? 0.5f : 0.55f;
        apg = space ? 0.75f : 0.6f;
        hpc = space ? 0.853f : 0.976f;             /* low cut ~170 Hz; SPACE 400 Hz at 12 dB an octave (two poles) */
        inmix = space ? 0.5f : 0.35f;
        if (rv_cut != 0.0f) hpc = 1.0f / (1.0f + (1.0f / hpc - 1.0f) * pl_exp2f(rv_cut));
        if (rv_tone < 0.0f) damp *= 1.0f + 0.75f * rv_tone;
        else if (rv_tone > 0.0f) damp += (0.97f - damp) * rv_tone;
        early = rv_pre;
        for (j = 0; j < 4; j++) {                  /* the early taps: two a side, the first after the pre-delay, the second half
                                                    * way to where the lines come in by themselves */
            static const float SPR[4] = {1.0f, 1.09f, 0.0f, 0.0f};
            float t0 = (1.0f - early) * (float)rv_len[0], t = j < 2 ? t0 * SPR[j] : 0.5f * (t0 + (float)rv_len[0]) * (j == 2 ? 1.0f : 1.13f);
            et[j] = pl_clampi((int)t, j < 2 ? 1 + 7 * j : 40, rv_len[j] - 1);
        }
        if (pl_absf(rv_decay_for - vamt) > 0.01f || rv_space_for != space) rv_set_decay(vamt, space);
        wet = space ? 1.2f + 1.6f * sm : 0.9f;
        if (space) {                               /* the wobble: 1 .. 9 samples early, 0.1 .. 0.25 Hz, once a block */
            for (j = 0; j < RV_N; j++) {
                float mp = rv_mph[j] + 0.0000095f * (float)(j + 2) * (float)n * irate, tri, off;
                if (mp >= 1.0f) mp -= 1.0f;
                rv_mph[j] = mp;
                tri = mp < 0.5f ? mp * 2.0f : 2.0f - mp * 2.0f;
                off = 1.0f + tri * 8.0f;
                io[j] = (int)off;
                fr[j] = 1.0f - (off - (float)io[j]);
            }
        } else {
            for (j = 0; j < RV_N; j++) { io[j] = 0; fr[j] = 1.0f; }
        }
        dry = 1.0f - 0.5f * sm * sm;               /* SPACE full: the dry signal 6 dB down */
        for (i = 0; i < n; i++) {
            float src = sends ? vk[i] : L[i] + R[i];   /* all sends full: the bus as before (with its effects) */
            if (space) { lpi += 0.4f * (src - lpi); src = lpi; }   /* (~3 kHz: nothing above the quarter rate's reach) */
            acc += src;
            if (++ph >= rate) {                    /* everything slow runs here */
                float in, x, d[RV_N], s, y[RV_N];
                ph = 0;
                sm += (vamt - sm) * 0.004f * (float)rate * 0.5f;
                dry = 1.0f - 0.5f * sm * sm;
                in = acc * 0.5f * irate;
                acc = 0.0f;
                hp = hpc * (hp + in - hpx);        /* no muddy kick tails */
                hpx = in;
                x = hp;
                if (space) {                       /* SPACE: no bass in the hall at all, the low mids thinned */
                    h2 = hpc * (h2 + x - h2x);
                    h2x = x;
                    x = h2;
                }
                x = allpass(rv_ap1, &rv_p1, AP1, x, apg);
                x = allpass(rv_ap2, &rv_p2, AP2, x, apg);
                s = 0.0f;
                for (j = 0; j < RV_N; j++) {
                    int a2 = rv_pos[j] + io[j], b2;
                    float o;
                    if (a2 >= rv_len[j]) a2 -= rv_len[j];
                    b2 = a2 + 1; if (b2 >= rv_len[j]) b2 -= rv_len[j];
                    o = ((float)rv_line[j][a2] + ((float)rv_line[j][b2] - (float)rv_line[j][a2]) * (1.0f - fr[j])) * (1.0f / RV_SCALE);
                    rv_lp[j] += damp * (o - rv_lp[j]);    /* damping: the tail darkens */
                    d[j] = rv_lp[j];
                    s += d[j];
                }
                s *= 0.5f;                         /* Householder: y = d - (2/N) sum(d) */
                for (j = 0; j < RV_N; j++) {
                    float q;
                    y[j] = (d[j] - s) * rv_g[j];
                    q = (y[j] + x * inmix) * RV_SCALE;
                    rv_line[j][rv_pos[j]] = (int16_t)(q > 32767.0f ? 32767.0f : q < -32767.0f ? -32767.0f : q);
                    if (++rv_pos[j] >= rv_len[j]) rv_pos[j] = 0;
                }
                l0 = l1; r0 = r1;
                l1 = (d[0] + d[2] - d[1] * 0.5f) * sm * wet;
                r1 = (d[1] + d[3] - d[2] * 0.5f) * sm * wet;
                if (early > 0.0f) {                /* (read past the write heads: what came in et samples ago) */
                    float e[4];
                    for (j = 0; j < 4; j++) {
                        int a2 = rv_pos[j] - et[j];
                        if (a2 < 0) a2 += rv_len[j];
                        e[j] = (float)rv_line[j][a2] * (1.0f / RV_SCALE);
                    }
                    l1 += (e[0] + 0.7f * e[2]) * sm * wet * pl_minf(early * 4.0f, 1.0f) * 0.9f;
                    r1 += (e[1] + 0.7f * e[3]) * sm * wet * pl_minf(early * 4.0f, 1.0f) * 0.9f;
                }
                if (pl_absf(l1) > pk_verb) pk_verb = pl_absf(l1);
            }
            {
                float t = (float)(ph + 1) * irate;     /* glide between the slow outputs */
                if (space) { L[i] *= dry; R[i] *= dry; }
                L[i] += l0 + (l1 - l0) * t;
                R[i] += r0 + (r1 - r0) * t;
            }
        }
        if (vamt == 0.0f && sm < 0.0005f) { sm = 0.0f; rv_mode = 0; }
        rv_sm = sm; rv_acc = acc; rv_l0 = l0; rv_r0 = r0; rv_l1 = l1; rv_r1 = r1; rv_tick = ph;
        rv_hp = hp; rv_hpx = hpx; rv_lpi = lpi; rv_h2 = h2; rv_h2x = h2x;
    }

    /* tape stop and reverse (2.2: last, after the reverb): they take the whole sound, the hall's tail included */
    {   /* capture the mix for tape stop and reverse, only while they may be asked for */
        uint32_t cw0 = cap_w;
        int capnow = cap_on || (mask & (FXE_TAPE | FXE_REV)) || fx_mix > 0.0f;
        int want_tape = (mask & FXE_TAPE) != 0, want_rev = (mask & FXE_REV) != 0;
        float target;
        if (capnow) {
            uint32_t ci = cw0 % PL_CAPN;
            for (i = 0; i < n; i++) {
                int16_t *cp = &cap[ci * 2u];
                cp[0] = to_cap(L[i]);
                cp[1] = to_cap(R[i]);
                if (++ci >= PL_CAPN) ci = 0;
            }
            cap_w = cw0 + (uint32_t)n;
            if (cap_count < PL_CAPN) cap_count += (uint32_t)n;
        } else {
            cap_count = 0;                         /* what is left in there is old */
        }
        if (want_tape && !tape_on) { tape_on = 1; tape_lag = 0.0f; tape_el = 0.0f; }
        if (!want_tape) tape_on = 0;
        if (want_rev && !rev_on) { rev_on = 1; rev_anchor = cw0 + 1u; rev_k = 0; }
        if (!want_rev) rev_on = 0;
        if (tape_on) last_mode = 1; else if (rev_on) last_mode = 2;
        target = (tape_on || rev_on) ? 1.0f : 0.0f;
        if (target > 0.0f || fx_mix > 0.0f) {
            float tape_len = (fx_tape_sec < 0.05f ? 0.05f : fx_tape_sec) * SR, mixv = fx_mix;
            int rdiv = fx_rev_div < 1 ? 1 : fx_rev_div;
            uint32_t rev_len = pl_f2u((float)rdiv * SR * 15.0f / tempo);
            const float mk = 0.01f * 44100.0f * INV_SR;
            if (rev_len > PL_CAPN - 2048u) rev_len = PL_CAPN - 2048u;
            if (rev_len < 512u) rev_len = 512u;
            if (last_mode == 1) {                  /* tape: the platter slows down linearly */
                float inv = 1.0f / tape_len;
                for (i = 0; i < n; i++) {
                    uint32_t cw = cw0 + (uint32_t)i + 1u;
                    float rate, g;
                    mixv += (target - mixv) * mk;
                    if (mixv <= 0.0005f) { mixv = 0.0f; continue; }
                    rate = 1.0f - tape_el * inv;
                    if (rate < 0.0f) rate = 0.0f;
                    tape_lag += 1.0f - rate;
                    tape_el += 1.0f;
                    if (tape_lag > (float)(PL_CAPN - 8)) tape_lag = (float)(PL_CAPN - 8);
                    g = rate * 6.0f; if (g > 1.0f) g = 1.0f;
                    if (tape_lag + 4.0f >= pl_u2f(cap_count)) g = 0.0f;   /* older than the capture */
                    L[i] += (cap_read_back(cw, 0, tape_lag) * g - L[i]) * mixv;
                    R[i] += (cap_read_back(cw, 1, tape_lag) * g - R[i]) * mixv;
                }
            } else {                               /* reverse: the last chunk backwards, re-anchored */
                for (i = 0; i < n; i++) {
                    uint32_t cw = cw0 + (uint32_t)i + 1u, idx;
                    float w = 1.0f / CAPS;
                    mixv += (target - mixv) * mk;
                    if (mixv <= 0.0005f) { mixv = 0.0f; continue; }
                    if (rev_k >= rev_len) { rev_k = 0; rev_anchor = cw; }
                    idx = (rev_anchor - 1u - rev_k) % PL_CAPN;
                    if (rev_k < 256u) w = (float)rev_k * (1.0f / (256.0f * CAPS));
                    if (rev_len - rev_k < 256u) w = (float)(rev_len - rev_k) * (1.0f / (256.0f * CAPS));
                    if (cw - rev_anchor + rev_k + 1u >= cap_count) w = 0.0f;   /* not captured */
                    L[i] += ((float)cap[idx * 2u] * w - L[i]) * mixv;
                    R[i] += ((float)cap[idx * 2u + 1u] * w - R[i]) * mixv;
                    rev_k++;
                }
            }
            fx_mix = mixv;
        }
    }

    if (not_finite(L[n - 1]) || not_finite(R[n - 1]) || not_finite(c_env)) {   /* see panic_reset */
        panic_reset();
        for (i = 0; i < n; i++) L[i] = R[i] = 0.0f;
    }

    if ((mask & (FXE_MUTE | FXE_GATE)) || cut_g > 0.0f || mute_g > 0.0f) {   /* MUTE and GATE (2.8): last, tails and all */
        const float slew = 1.0f / (0.0015f * SR), up = 1.0f / (0.004f * SR);
        float ms = fx_mute_sec, mstep = ms * SR < 0.004f * SR ? up : 1.0f / (ms * SR), len, ph = 0.0f, dp = 0.0f;
        int gate = (mask & FXE_GATE) != 0, mute = (mask & FXE_MUTE) != 0;
        if (gate) {
            len = (fx_step < 1000.0f ? 1000.0f : fx_step) * (fx_gate_len < 0.25f ? 1.0f : fx_gate_len);
            ph = grid_phase(len); dp = 1.0f / len;
        }
        for (i = 0; i < n; i++) {
            float g;
            if (gate) {                            /* open for its first half */
                float to = ph < 0.5f ? 0.0f : 1.0f;
                cut_g += pl_clampf(to - cut_g, -slew, slew);
                ph += dp; if (ph >= 1.0f) ph -= 1.0f;
            } else cut_g = cut_g > slew ? cut_g - slew : 0.0f;
            if (mute) mute_g = mute_g + mstep < 1.0f ? mute_g + mstep : 1.0f;
            else mute_g = mute_g > up ? mute_g - up : 0.0f;
            g = (1.0f - cut_g) * (1.0f - mute_g) * (1.0f - mute_g);
            L[i] *= g; R[i] *= g;
        }
    }

    {   /* volume, soft clip, MASTER, out */
        float vol = mx_vol, ms = master_sm, mt = mx_master;
        const float mk = 0.002f * 44100.0f * INV_SR;
        if (sync_on) {                             /* left: sync pulses, right: the drums in mono */
            int cl = clk_left, clen = (int)(CLKLEN_S * SR);
            for (i = 0; i < n; i++) {
                float m = (L[i] + R[i]) * 0.5f * vol;
                ms += (mt - ms) * mk;
                if (pl_absf(m) > pk_out) pk_out = pl_absf(m);
                if (i == clk_at) cl = clen;
                outl[i] = cl > 0 ? sync_level : 0.0f;
                if (cl > 0) cl--;
                outr[i] = pl_ftanh(m * 0.6f) * 0.9766f * ms;
            }
            clk_left = cl;
        } else {
            clk_left = 0;
            for (i = 0; i < n; i++) {
                float l = L[i] * vol, r = R[i] * vol, a = pl_absf(l) > pl_absf(r) ? pl_absf(l) : pl_absf(r);
                ms += (mt - ms) * mk;
                if (a > pk_out) pk_out = a;
                outl[i] = pl_ftanh(l * 0.6f) * 0.9766f * ms;
                outr[i] = pl_ftanh(r * 0.6f) * 0.9766f * ms;
            }
        }
        master_sm = ms;
    }
    if (pk_out > mt_out) mt_out = pk_out;
    if (pk_gr > mt_gr) mt_gr = pk_gr;
    if (pk_heat > mt_heat) mt_heat = pk_heat;
    if (pk_verb > mt_verb) mt_verb = pk_verb;
    g_clock += (uint32_t)n;
}

void eng_render(float *left, float *right, int n)
{
    int done = 0;
    while (q_read != q_write && n_pend < PEND) {
        pend[n_pend++] = queue[q_read];
        PL_BARRIER();
        q_read = (q_read + 1u) & (QSIZE - 1u);
    }
    while (done < n) {
        int k = n - done;
        if (k > BLK) k = BLK;
        stem_off = done;
        render_block(left + done, right + done, k);
        done += k;
    }
}

/* ------------------------------------------------------------ main-loop side */

static void make_patch(patch_t *o, int ch, const float *a)
{
    patch_t p;
    if (a[0] > 2.5f) {                             /* a synth voice (see PL_SYNTH) */
        p.wave   = PL_SYNTH;
        p.freq   = pl_clampf(a[1], 16.0f, 4200.0f);
        p.oatk   = pl_clampf(a[2], 0.0f, 2.0f);
        p.odec   = pl_clampf(a[3], 0.01f, 8.0f);
        p.mmode  = (uint8_t)pl_clampf(a[4], 0, 4);
        p.mrate  = pl_clampf(a[5], 0.0f, 1.0f);
        p.mamt   = pl_clampf(a[6], 0.0f, 1.0f);
        p.fmode  = (uint8_t)pl_clampf(a[7], 0, 2);
        p.nfreq  = pl_clampf(a[8], 30.0f, 16000.0f);
        p.nq     = pl_clampf(a[9], 0.5f, 12.0f);
        p.fenv   = pl_clampf(a[10], -4.0f, 6.0f);
        p.nshape = 0;
        p.natk   = pl_clampf(a[11], 0.0f, 1.0f);
        p.ndec   = pl_clampf(a[12], 0.005f, 4.0f);
        p.mix    = pl_clampf(a[13], 0.0f, 1.0f);
        p.dist   = pl_clampf(a[14], 0.0f, 1.0f);
        p.eqfreq = pl_clampf(a[15], 0.0f, 16000.0f);
        p.eqgain = pl_clampf(a[16], -18.0f, 18.0f);
        p.level  = pl_clampf(a[17], 0.0f, 1.5f);
        p.ngain  = 1.0f;
        *o = p;
        return;
    }
    p.fenv   = 0.0f;
    p.wave   = (uint8_t)pl_clampf(a[0], 0, 2);
    p.freq   = pl_clampf(a[1], 10.0f, 12000.0f);
    p.oatk   = pl_clampf(a[2], 0.0f, 1.0f);
    p.odec   = pl_clampf(a[3], 0.003f, 6.0f);
    p.mmode  = (uint8_t)pl_clampf(a[4], 0, 2);
    p.mrate  = pl_clampf(a[5], 0.002f, 16000.0f);
    p.mamt   = pl_clampf(a[6], -48.0f, 72.0f);
    p.fmode  = (uint8_t)pl_clampf(a[7], 0, 2);
    p.nfreq  = pl_clampf(a[8], 30.0f, 16000.0f);
    p.nq     = pl_clampf(a[9], 0.3f, 8.0f);
    p.nshape = (uint8_t)pl_clampf(a[10], 0, 2);
    p.natk   = pl_clampf(a[11], 0.0f, 1.0f);
    p.ndec   = pl_clampf(a[12], 0.003f, 6.0f);
    p.mix    = pl_clampf(a[13], 0.0f, 1.0f);
    p.dist   = pl_clampf(a[14], 0.0f, 1.0f);
    p.eqfreq = pl_clampf(a[15], 0.0f, 16000.0f);
    p.eqgain = pl_clampf(a[16], -18.0f, 18.0f);
    p.level  = pl_clampf(a[17], 0.0f, 1.5f);
    /* The Playdate build ran kick, snare and perc sounds that are not bright at half the rate: their
     * low- and band-passed noise had twice the power density in band (+3 dB). The kits were voiced
     * with that, so it is kept: those sounds' noise is +3 dB here. (High-passed noise came out the
     * same either way.) */
    {
        int full = (p.mix > 0.3f && p.fmode != 0 && p.nfreq >= 5000.0f) || (p.mix < 0.7f && p.freq >= 3000.0f);
        p.ngain = (ch != 2 && !full && p.fmode != 2) ? 1.41421356f : 1.0f;
    }
    *o = p;
}

void eng_set_kit_source(const void *base, int stride, int offset)
{
    kit_stride = stride;
    kit_off = offset;
    PL_BARRIER();
    kit_src = (const uint8_t *)base;
}

void eng_init(float sample_rate)
{
    SR = sample_rate > 8000.0f ? sample_rate : 44100.0f;
    INV_SR = 1.0f / SR;
    rv_set_decay(0.0f, 0);
}

static uint8_t sm_k PL_POOL;
static int8_t sm_v[2] PL_POOL;
void eng_synth_mod(int k0, int v0, int k1, int v1)
{
    sm_k = (uint8_t)((k0 & 15) | (k1 & 15) << 4);
    sm_v[0] = (int8_t)v0; sm_v[1] = (int8_t)v1;
}
void eng_trigger(int ch, int snd, uint32_t when, float vol, float pitch, float decmul, float modamt,
                 float modrate, float pan, float xfm, float tone, int morph_to, float morph_amt, int bank)
{
    eng_event_t e;
    e.time = when;
    e.kind = 0;
    e.bank = (uint8_t)(bank < 0 || bank >= ENG_NBANK ? 0 : bank);
    e.ch = (uint8_t)ch;
    e.snd = (uint8_t)snd;
    e.vol = vol; e.pitch = pitch; e.decmul = decmul; e.modamt = modamt; e.modrate = modrate;
    e.pan = pan; e.xfm = xfm; e.tone = tone;
    e.mto = (uint8_t)(morph_to < 0 || morph_to >= ENG_NSND ? snd : morph_to);
    e.mamt = morph_amt;
    e.smk = sm_k; e.smv[0] = sm_v[0]; e.smv[1] = sm_v[1];
    sm_k = 0;
    eng_push(&e);
}

void eng_sync_pulse(uint32_t when)
{
    uint32_t w = ck_write, next = (w + 1u) & (CKQ - 1u);
    if (next == ck_read) return;
    ck_time[w] = when;
    PL_BARRIER();
    ck_write = next;
}

void eng_midi_clock(uint32_t when, uint8_t st)
{
    uint32_t w = mr_write, next = (w + 1u) & (MRQ - 1u);
    if (next == mr_read) return;
    mr_time[w] = when;
    mr_st[w] = st;
    PL_BARRIER();
    mr_write = next;
}
void eng_midi_clock_stop(void) { mr_stop = 1; }

/* a note out (main loop; the audio interrupt reads the slots): on at `when`, off `len` samples later. A slot
 * is written whole before its message word makes it count */
void eng_midi_note(uint32_t when, uint32_t len, uint8_t ch, uint8_t note, uint8_t vel)
{
    int i, a = -1, b = -1;
    for (i = 0; i < MNQ && b < 0; i++) if (!mn_msg[i]) { if (a < 0) a = i; else b = i; }
    if (b < 0) return;                             /* (full: the whole note goes) */
    mn_time[a] = when;
    mn_time[b] = when + (len < 1u ? 1u : len);
    PL_BARRIER();
    mn_msg[b] = 0x80u | (ch & 15u) | (uint32_t)(note & 127u) << 8 | 64u << 16;
    PL_BARRIER();
    mn_msg[a] = 0x90u | (ch & 15u) | (uint32_t)(note & 127u) << 8 | (uint32_t)(vel < 1 ? 1 : vel & 127u) << 16;
}

void eng_set_fx(int mask) { fx_mask = mask; }
void eng_set_filter(float f) { fx_filter = f; }
void eng_set_tempo(float bpm) { fx_tempo = bpm; }
void eng_set_capture(int on) { cap_on = on != 0; }
void eng_set_sync_out(int on) { sync_on = on != 0; }
int eng_sync_out(void) { return sync_on; }
void eng_set_fx_values(float crush01, float tape_sec, int rev_16ths, float fuzz01, int echo_16ths,
                       float spew_fb, float ring_hz, int sweep_16ths, uint32_t anchor, float samples_per_16th)
{
    fx_crush = crush01; fx_tape_sec = tape_sec; fx_rev_div = rev_16ths; fx_fuzz = fuzz01;
    fx_echo_div = echo_16ths; fx_spew_fb = spew_fb; fx_ring_hz = ring_hz; fx_swp_div = sweep_16ths;
    fx_anchor = anchor; fx_step = samples_per_16th;
}
void eng_set_track(int ch, float gain, float pan, float drive01, float send01)
{
    if (ch < 0 || ch >= ENG_NCH) return;
    tk_gain[ch] = (uint8_t)(pl_clampf(gain, 0.0f, 1.0f) * 255.0f + 0.5f);
    tk_pan[ch] = (int8_t)(pl_clampf(pan, -1.0f, 1.0f) * 127.0f + (pan < 0.0f ? -0.5f : 0.5f));
    tk_drv[ch] = (uint8_t)(pl_clampf(drive01, 0.0f, 1.0f) * 255.0f + 0.5f);
    tk_send[ch] = (uint8_t)(pl_clampf(send01, 0.0f, 1.0f) * 255.0f + 0.5f);
}

void eng_track_peaks(float *p)
{
    int c;
    for (c = 0; c < ENG_NCH; c++) { p[c] = tk_pk[c]; tk_pk[c] = 0.0f; }
}

void eng_set_gate(float mute_sec, float gate_16ths) { fx_mute_sec = mute_sec; fx_gate_len = gate_16ths; }
void eng_set_verb(float pre01, float cut_oct, float tone11) { rv_pre = 1.0f - pre01; rv_cut = cut_oct; rv_tone = tone11; }
void eng_set_mix(float vol_gain, float comp01, float drive01, float verb01)
{
    mx_vol = vol_gain; mx_comp = comp01; mx_drive = drive01; mx_verb = verb01;
}
void eng_set_master(float gain) { mx_master = gain; }
float eng_master_now(void) { return mx_master; }
float eng_master_sm(void) { return master_sm; }

void eng_note_load(float ld)
{
    if (ld < 0.0f || ld > 4.0f) return;
    if (ld > mt_load) mt_load = ld;
    if (ld > 1.0f) mt_over++;
    mt_busy += ld;
    mt_span += 1.0f;
}

void eng_meter_levels(eng_meter_t *m)
{
    m->out = mt_out; m->gr = mt_gr; m->heat = mt_heat; m->verb = mt_verb;
    mt_out = mt_gr = mt_heat = mt_verb = 0.0f;
}

void eng_meter(eng_meter_t *m)
{
    m->out = mt_out; m->gr = mt_gr; m->heat = mt_heat; m->verb = mt_verb;
    m->load_peak = mt_load;
    m->load_avg = mt_span > 0.0f ? mt_busy / mt_span : 0.0f;
    m->over = mt_over;
    mt_load = mt_busy = mt_span = 0.0f;
    mt_over = 0;
}
