/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: undo / redo. As in PlayLoop: only the part that changes is kept (one track, one
 * pattern, one sound, the song, the fx lane, or a roll of the randomizer). 1.1: a pattern and a roll keep
 * the pattern's own kit with it; a sound is one of a pattern's kit (a = pattern * 4 + track). The target is copied
 * before an edit; once the edits pause it is kept if it really changed. Quick runs of edits on
 * the same target fold into one step. Four steps back, four forward. */
#include "pl_app.h"
#include "pl_port.h"
#include "pl_gfx.h"

#define UN 4
#define RUN_MS 400u                      /* edits this close on one target are one step */
#define SETTLE_MS 60u

typedef union {
    track_t trk;
    pattern_t pat;
    struct { sound_t v; shape_t p; } snd;
    struct { uint8_t song[SLOTS], rep[SLOTS]; } song;
    fxstep_t lane[STEPS];
    lfo_t lfo[NLFO];
    struct { pattern_t pat; sound_t kit[NTRK][4]; shape_t shape[NTRK][4]; uint8_t kown; } rnd;
} udata_t;

typedef struct {
    uint8_t kind, a, b, fresh;
    uint32_t t, seen;
    udata_t d;
} uent_t;

/* one store for both ways (2.6.0: -10 KB): the steps back from the front, the steps forward from the end. Undo and
 * redo only move a step from one side to the other and a new edit drops the forward ones, so together they are
 * never more than UN and the sides never meet */
static uent_t step[UN] PL_POOL, pend_e PL_POOL;
#define past step
#define FWD(i) (UN - 1 - (i))                      /* where the i-th step forward is */
static int npast, nfuture, has_pend;

static int dsize(int kind)
{
    switch (kind) {
    case U_TRACK: return (int)sizeof(track_t);
    case U_SOUND: return (int)(sizeof(sound_t) + sizeof(shape_t) + 4);
    case U_SONG: return 2 * SLOTS;
    case U_LANE: return (int)sizeof(fxstep_t) * STEPS;
    case U_LFO: return (int)sizeof(lfo_t) * NLFO;
    default: return (int)sizeof(((udata_t *)0)->rnd);
    }
}

/* (copies, not struct assignment: the stored bytes are the live bytes, padding included, so changed() can
 * compare them in place) */
static void capture(int kind, int a, int b, udata_t *d)
{
    pl_memset(d, 0, sizeof *d);
    switch (kind) {
    case U_TRACK: pl_memcpy(&d->trk, &S.pat[a].t[b], sizeof d->trk); break;
    case U_SOUND: pl_memcpy(&d->snd.v, &S.kit[a >> 2][a & 3][b], sizeof d->snd.v);
                  pl_memcpy(&d->snd.p, &S.shape[a >> 2][a & 3][b], sizeof d->snd.p); break;
    case U_SONG: pl_memcpy(d->song.song, S.song, SLOTS); pl_memcpy(d->song.rep, S.rep, SLOTS); break;
    case U_LANE: pl_memcpy(d->lane, S.pat[a].fx, sizeof d->lane); break;
    case U_LFO: pl_memcpy(d->lfo, S.lfo, sizeof d->lfo); break;
    default:                                   /* U_PATTERN, U_RANDOM: the pattern and its kit */
        pl_memcpy(&d->rnd.pat, &S.pat[a], sizeof d->rnd.pat);
        pl_memcpy(d->rnd.kit, S.kit[a], sizeof d->rnd.kit);
        pl_memcpy(d->rnd.shape, S.shape[a], sizeof d->rnd.shape);
        d->rnd.kown = S.kown[a];
    }
}

static int changed(const uent_t *e)        /* in place (1.5: no second copy, RAM is short) */
{
    const udata_t *d = &e->d;
    int a = e->a, b = e->b;
    switch (e->kind) {
    case U_TRACK: return pl_memcmp(&S.pat[a].t[b], &d->trk, sizeof d->trk) != 0;
    case U_SOUND: return pl_memcmp(&S.kit[a >> 2][a & 3][b], &d->snd.v, sizeof d->snd.v) != 0 ||
                         pl_memcmp(&S.shape[a >> 2][a & 3][b], &d->snd.p, sizeof d->snd.p) != 0;
    case U_SONG: return pl_memcmp(S.song, d->song.song, SLOTS) != 0 || pl_memcmp(S.rep, d->song.rep, SLOTS) != 0;
    case U_LANE: return pl_memcmp(S.pat[a].fx, d->lane, sizeof d->lane) != 0;
    case U_LFO: return pl_memcmp(S.lfo, d->lfo, sizeof d->lfo) != 0;
    default:
        return pl_memcmp(&S.pat[a], &d->rnd.pat, sizeof d->rnd.pat) != 0 || pl_memcmp(S.kit[a], d->rnd.kit, sizeof d->rnd.kit) != 0 ||
               pl_memcmp(S.shape[a], d->rnd.shape, sizeof d->rnd.shape) != 0 || S.kown[a] != d->rnd.kown;
    }
}

static void label(const uent_t *e, char *buf, int cap)
{
    static const char TR[4] = {'K', 'S', 'H', 'P'};
    switch (e->kind) {
    case U_TRACK: g_fmt(buf, cap, "steps %c", TR[e->b & 3]); break;
    case U_PATTERN: g_fmt(buf, cap, "pattern %d", e->a + 1); break;
    case U_SOUND: g_fmt(buf, cap, "sound %c%d", TR[e->a & 3], e->b + 1); break;
    case U_SONG: pl_strncpy(buf, "song", (size_t)cap); break;
    case U_LANE: pl_strncpy(buf, "fx lane", (size_t)cap); break;
    case U_LFO: pl_strncpy(buf, "LFOs", (size_t)cap); break;
    default: pl_strncpy(buf, "random", (size_t)cap);
    }
}

static void flush(void)                    /* keep the waiting copy if its target changed */
{
    if (has_pend && changed(&pend_e)) {
        int i;
        pend_e.t = now_ms;
        pend_e.fresh = 1;
        if (npast == UN) {
            for (i = 1; i < UN; i++) past[i - 1] = past[i];
            npast--;
        }
        past[npast++] = pend_e;
        nfuture = 0;
    }
    has_pend = 0;
}

void undo_touch(int kind, int a, int b)
{
    if (kind == U_SOUND) a = Q.cur_slot * 4 + (a & 3);   /* a sound of the pattern in use */
    if (npast) {
        uent_t *top = &past[npast - 1];
        if (top->fresh && top->kind == kind && top->a == a && top->b == b && now_ms - top->t <= RUN_MS) {
            top->t = now_ms;                       /* still the same run of edits */
            has_pend = 0;
            return;
        }
    }
    if (has_pend && pend_e.kind == kind && pend_e.a == a && pend_e.b == b) {
        pend_e.seen = now_ms;
        return;
    }
    if (has_pend) flush();
    pend_e.kind = (uint8_t)kind; pend_e.a = (uint8_t)a; pend_e.b = (uint8_t)b;
    pend_e.seen = now_ms;
    pend_e.fresh = 0;
    capture(kind, a, b, &pend_e.d);
    has_pend = 1;
}

/* the copy taken before the run of edits on this track that is still going (and the run kept going):
 * the humanize dice rolls each tap of a series from it, so the taps do not pile up. 0: none. */
const track_t *undo_track_base(int slot, int trk)
{
    if (has_pend && pend_e.kind == U_TRACK && pend_e.a == slot && pend_e.b == trk) {
        pend_e.seen = now_ms;
        return &pend_e.d.trk;
    }
    if (npast) {
        uent_t *top = &past[npast - 1];
        if (top->kind == U_TRACK && top->a == slot && top->b == trk) {
            top->fresh = 1;                        /* the run goes on: the next edit folds into it */
            top->t = now_ms;
            return &top->d.trk;
        }
    }
    return 0;
}

/* end the run of edits going on: the next undo_touch takes a copy of its own (a step of its own) */
void undo_break(void)
{
    if (has_pend) flush();
    if (npast) past[npast - 1].fresh = 0;
}

void undo_tick(void)
{
    if (has_pend && now_ms - pend_e.seen > SETTLE_MS) flush();
    if (npast && past[npast - 1].fresh && now_ms - past[npast - 1].t > RUN_MS) past[npast - 1].fresh = 0;
}

static void xchg(void *p, void *q, size_t n)
{
    uint8_t *a = (uint8_t *)p, *b = (uint8_t *)q, t;
    while (n--) { t = *a; *a++ = *b; *b++ = t; }
}

/* swap the target with its kept copy, in place (1.5: no third copy) */
static void exchange(int kind, int a, int b, udata_t *d)
{
    switch (kind) {
    case U_TRACK: xchg(&S.pat[a].t[b], &d->trk, sizeof d->trk); break;
    case U_SOUND: xchg(&S.kit[a >> 2][a & 3][b], &d->snd.v, sizeof d->snd.v);
                  xchg(&S.shape[a >> 2][a & 3][b], &d->snd.p, sizeof d->snd.p); break;
    case U_SONG: xchg(S.song, d->song.song, SLOTS); xchg(S.rep, d->song.rep, SLOTS); break;
    case U_LANE: xchg(S.pat[a].fx, d->lane, sizeof d->lane); break;
    case U_LFO: xchg(S.lfo, d->lfo, sizeof d->lfo); break;
    default:
        xchg(&S.pat[a], &d->rnd.pat, sizeof d->rnd.pat);
        xchg(S.kit[a], d->rnd.kit, sizeof d->rnd.kit);
        xchg(S.shape[a], d->rnd.shape, sizeof d->rnd.shape);
        xchg(&S.kown[a], &d->rnd.kown, 1);
        kit_send_slot(a);
    }
}

static int swap(int fwd, char *lab, int cap)
{
    int from, to;
    uent_t *e;
    flush();
    if (!(fwd ? nfuture : npast)) return 0;
    if (fwd) { from = FWD(--nfuture); to = npast; }
    else { from = --npast; to = FWD(nfuture); }
    if (npast) past[npast - 1].fresh = 0;          /* after a jump, new edits start a new step */
    e = &step[from];
    exchange(e->kind, e->a, e->b, &e->d);          /* the live state and the kept one change places */
    e->fresh = 0;
    label(e, lab, cap);
    if (to != from) pl_memcpy(&step[to], e, sizeof *e);
    if (fwd) npast++;
    else nfuture++;
    return 1;
}

int undo_undo(char *lab, int cap) { return swap(0, lab, cap); }
int undo_redo(char *lab, int cap) { return swap(1, lab, cap); }
void undo_reset(void) { npast = nfuture = has_pend = 0; }
