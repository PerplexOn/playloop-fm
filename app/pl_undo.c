/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: undo / redo. As in PlayLoop: only the part that changes is kept (one track, one
 * pattern, one sound, the song, the fx lane, or a roll of the randomizer). The target is copied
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
    uint8_t song[SLOTS];
    fxstep_t lane[STEPS];
    struct { pattern_t pat; sound_t kit[NTRK][4]; shape_t shape[NTRK][4]; } rnd;
} udata_t;

typedef struct {
    uint8_t kind, a, b, fresh;
    uint32_t t, seen;
    udata_t d;
} uent_t;

static uent_t past[UN] PL_POOL, future[UN] PL_POOL, pend_e PL_POOL;
static struct { udata_t d; } tmp_e PL_POOL;
static int npast, nfuture, has_pend;

static int dsize(int kind)
{
    switch (kind) {
    case U_TRACK: return (int)sizeof(track_t);
    case U_PATTERN: return (int)sizeof(pattern_t);
    case U_SOUND: return (int)(sizeof(sound_t) + sizeof(shape_t) + 4);
    case U_SONG: return SLOTS;
    case U_LANE: return (int)sizeof(fxstep_t) * STEPS;
    default: return (int)sizeof(((udata_t *)0)->rnd);
    }
}

static void capture(int kind, int a, int b, udata_t *d)
{
    pl_memset(d, 0, sizeof *d);
    switch (kind) {
    case U_TRACK: d->trk = S.pat[a].t[b]; break;
    case U_PATTERN: d->pat = S.pat[a]; break;
    case U_SOUND: d->snd.v = S.kit[a][b]; d->snd.p = S.shape[a][b]; break;
    case U_SONG: pl_memcpy(d->song, S.song, SLOTS); break;
    case U_LANE: pl_memcpy(d->lane, S.pat[a].fx, sizeof d->lane); break;
    default:
        d->rnd.pat = S.pat[a];
        pl_memcpy(d->rnd.kit, S.kit, sizeof d->rnd.kit);
        pl_memcpy(d->rnd.shape, S.shape, sizeof d->rnd.shape);
    }
}

static void restore(int kind, int a, int b, const udata_t *d)
{
    switch (kind) {
    case U_TRACK: S.pat[a].t[b] = d->trk; break;
    case U_PATTERN: S.pat[a] = d->pat; break;
    case U_SOUND: S.kit[a][b] = d->snd.v; S.shape[a][b] = d->snd.p; kit_send(a, b); break;
    case U_SONG: pl_memcpy(S.song, d->song, SLOTS); break;
    case U_LANE: pl_memcpy(S.pat[a].fx, d->lane, sizeof d->lane); break;
    default:
        S.pat[a] = d->rnd.pat;
        pl_memcpy(S.kit, d->rnd.kit, sizeof d->rnd.kit);
        pl_memcpy(S.shape, d->rnd.shape, sizeof d->rnd.shape);
        kit_send_all();
    }
}

static int changed(const uent_t *e)
{
    capture(e->kind, e->a, e->b, &tmp_e.d);
    return pl_memcmp(&tmp_e.d, &e->d, (size_t)dsize(e->kind)) != 0;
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

void undo_tick(void)
{
    if (has_pend && now_ms - pend_e.seen > SETTLE_MS) flush();
    if (npast && past[npast - 1].fresh && now_ms - past[npast - 1].t > RUN_MS) past[npast - 1].fresh = 0;
}

static int swap(uent_t *from, int *nfrom, uent_t *to, int *nto, char *lab, int cap)
{
    uent_t *e;
    flush();
    if (!*nfrom) return 0;
    e = &from[--*nfrom];
    if (npast) past[npast - 1].fresh = 0;          /* after a jump, new edits start a new step */
    capture(e->kind, e->a, e->b, &tmp_e.d);
    restore(e->kind, e->a, e->b, &e->d);
    e->d = tmp_e.d;
    e->fresh = 0;
    if (*nto == UN) {
        int i;
        for (i = 1; i < UN; i++) to[i - 1] = to[i];
        (*nto)--;
    }
    to[(*nto)++] = *e;
    label(e, lab, cap);
    return 1;
}

int undo_undo(char *lab, int cap) { return swap(past, &npast, future, &nfuture, lab, cap); }
int undo_redo(char *lab, int cap) { return swap(future, &nfuture, past, &npast, lab, cap); }
void undo_reset(void) { npast = nfuture = has_pend = 0; }
