/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the sound lab. A sound is a recipe of 18 numbers the engine reads on every hit;
 * the shape (tune, decay, tone, morph target) sits on top of it per sound slot. */
#include "pl_app.h"
#include "pl_port.h"
#include "pl_gfx.h"

/* ------------------------------------------------------------ shape */

static const int8_t SH_LO[4] = {-12, -8, -10, 0}, SH_HI[4] = {12, 8, 10, 3};

void shape_adjust(int ch, int snd, int row, int d)
{
    shape_t *k = &S.shape[ch][snd];
    int8_t *v = row == 0 ? &k->tune : row == 1 ? &k->dec : row == 2 ? &k->tone : &k->to;
    int before = *v;
    if (row == 3) *v = (int8_t)(((*v + (d > 0 ? 1 : -1)) % 4 + 4) % 4);   /* the own sound: no morph */
    else *v = (int8_t)pl_clampi(*v + d, SH_LO[row], SH_HI[row]);
    if (*v != before && !Q.playing) seq_audition(ch, snd);
}

void shape_text(int ch, int snd, int row, char *buf, int cap)
{
    const shape_t *k = &S.shape[ch][snd];
    if (row == 3) {
        if (k->to == snd) pl_strncpy(buf, "off", (size_t)cap);
        else pl_strncpy(buf, S.kit[ch][k->to & 3].name, (size_t)cap);
        return;
    }
    if (row == 1) {                                /* decay as a percentage: 1.2 ^ dec */
        g_fmt(buf, cap, "%d%%", (int)(100.0f * pl_powf(1.2f, (float)k->dec) + 0.5f));
        return;
    }
    {
        int v = row == 0 ? k->tune : k->tone;
        if (v == 0) pl_strncpy(buf, "0", (size_t)cap);
        else g_fmt(buf, cap, "%+d", v);
    }
}

/* ------------------------------------------------------------ the 18 values */

static const labp_t *spec(const labp_t *row, const float *p)   /* rate and amount follow the mod mode */
{
    if (row->alt) return &((const labp_t *)row->alt)[pl_clampi((int)p[4], 0, 2)];
    return row;
}

static float step_val(const labp_t *sp, float x, int d)
{
    float y;
    if (sp->add > 0.0f) return pl_clampf(x + d * sp->add, sp->lo, sp->hi);
    if (sp->zero && x < sp->lo) return d > 0 ? sp->lo : 0.0f;   /* a fade of 0 starts at the shortest */
    y = x * pl_powf(sp->mul, (float)d);
    if (sp->zero && y < sp->lo) return 0.0f;
    return pl_clampf(y, sp->lo, sp->hi);
}

void lab_changed(int ch, int snd)
{
    sound_t *v = &S.kit[ch][snd];
    int n = (int)pl_strlen(v->name);
    if (n == 0 || v->name[n - 1] != '*') {
        if (n > NAME_N - 2) n = NAME_N - 2;
        v->name[n] = '*';
        v->name[n + 1] = 0;
    }
    kit_send(ch, snd);
    if (!Q.playing) seq_audition(ch, snd);
}

static const float MODE_RA[3][2] = {{0.1f, 24}, {0, 0.4f}, {3000, 0.4f}};   /* rate, amount on a mode change */

void lab_set(int ch, int snd, int k, int d)
{
    float *p = S.kit[ch][snd].p;
    const labp_t *row = &LABP[k];
    float before = p[k];
    if (row->list) {
        p[k] = (float)pl_clampi((int)(p[k] + 0.5f) + d, 0, row->nlist - 1);
        if (k == 4 && p[k] != before) {
            const float *m = MODE_RA[(int)p[k]];
            p[5] = m[0] > 0.0f ? m[0] : pl_clampf(p[1] * 1.5f, 20.0f, 12000.0f);
            p[6] = m[1];
        }
    } else {
        float x = p[k];
        if (k == 15 && x <= 0.0f) x = 1000.0f;     /* an eq that was off starts in the middle */
        p[k] = step_val(spec(row, p), x, d);
    }
    if (p[k] != before) lab_changed(ch, snd);
}

static void fmt_hz(char *b, int cap, float v)
{
    if (v >= 1000.0f) {
        int t = (int)(v / 100.0f + 0.5f);
        g_fmt(b, cap, "%d.%dk", t / 10, t % 10);
    } else {
        g_itoa((int)(v + 0.5f), b);
    }
}
static void fmt_ms(char *b, int cap, float v)
{
    if (v <= 0.0f) { pl_strncpy(b, "0", (size_t)cap); return; }
    if (v < 1.0f) g_fmt(b, cap, "%dms", (int)(v * 1000.0f + 0.5f));
    else {
        int t = (int)(v * 100.0f + 0.5f);
        g_fmt(b, cap, "%d.%02ds", t / 100, t % 100);
    }
}

void lab_text(int ch, int snd, int k, char *buf, int cap)
{
    const float *p = S.kit[ch][snd].p;
    const labp_t *row = &LABP[k], *sp = spec(row, p);
    float x = p[k];
    if (row->list) { pl_strncpy(buf, row->list[pl_clampi((int)(x + 0.5f), 0, row->nlist - 1)], (size_t)cap); return; }
    if (k == 15 && p[16] == 0.0f) { pl_strncpy(buf, "off", (size_t)cap); return; }
    switch (sp->fmt) {
    case 0: fmt_hz(buf, cap, x); break;
    case 1: fmt_ms(buf, cap, x); break;
    case 2:
        if (x <= 0.0f) pl_strncpy(buf, "off", (size_t)cap);
        else g_fmt(buf, cap, "%d%%", (int)(x * 100.0f + 0.5f));
        break;
    case 3: g_fmt(buf, cap, "%+dst", (int)(x < 0 ? x - 0.5f : x + 0.5f)); break;
    case 4:
        if (x == 0.0f) pl_strncpy(buf, "off", (size_t)cap);
        else g_fmt(buf, cap, "%+ddb", (int)(x < 0 ? x - 0.5f : x + 0.5f));
        break;
    default: {
        int t = (int)(x * 10.0f + 0.5f);
        g_fmt(buf, cap, "%d.%d", t / 10, t % 10);
    }
    }
}

float lab_frac(int ch, int snd, int k, int *bipolar)
{
    const float *p = S.kit[ch][snd].p;
    const labp_t *row = &LABP[k], *sp = spec(row, p);
    float x = p[k];
    *bipolar = 0;
    if (row->list) return x / (float)(row->nlist - 1);
    if (sp->lo < 0.0f) { *bipolar = 1; return x / (x < 0.0f ? -sp->lo : sp->hi); }
    if (sp->add > 0.0f) return (x - sp->lo) / (sp->hi - sp->lo);
    if (x <= 0.0f) return 0.0f;
    return pl_clampf(pl_log2f(x / sp->lo) / pl_log2f(sp->hi / sp->lo), 0.0f, 1.0f);
}

/* ------------------------------------------------------------ the bank: factory then user */

static int list_len(void)
{
    int n = LAB_NF, u;
    for (u = 0; u < NUSER; u++) n += user_used[u] != 0;
    return n;
}
static sound_t list_get(int i, char *tag, int cap)   /* i over the factory sounds, then the used user slots */
{
    int u;
    if (i < LAB_NF) {
        int fam = lab_family(LAB_F[i].fam), j = i - lab_first(fam) + 1;
        if (tag) g_fmt(tag, cap, "%c%02d", LAB_F[i].fam, j);
        return lab_factory(i);
    }
    i -= LAB_NF;
    for (u = 0; u < NUSER; u++)
        if (user_used[u] && i-- == 0) {
            if (tag) g_fmt(tag, cap, "U%02d", u + 1);
            return USER[u];
        }
    return lab_factory(0);
}
static int strip_eq(const char *a, const char *b)   /* names equal, ignoring the edit mark */
{
    while (*a && *a != '*' && *a == *b) { a++; b++; }
    return (*a == 0 || *a == '*') && (*b == 0 || *b == '*');
}
static int list_find(const char *name)
{
    int i, n = list_len();
    for (i = 0; i < n; i++) {
        sound_t v = list_get(i, 0, 0);
        if (strip_eq(name, v.name)) return i;
    }
    return -1;
}

int lab_browse(int ch, int snd, int dir)
{
    int n = list_len(), i = list_find(S.kit[ch][snd].name);
    if (i < 0) i = lab_first(ch) - (dir > 0 ? 1 : 0);
    i = ((i + dir) % n + n) % n;
    S.kit[ch][snd] = list_get(i, 0, 0);
    kit_send(ch, snd);
    if (!Q.playing) seq_audition(ch, snd);
    return i;
}

void lab_browse_name(int ch, int snd, char *buf, int cap)
{
    int i = list_find(S.kit[ch][snd].name);
    char tag[8];
    if (i < 0) { pl_strncpy(buf, S.kit[ch][snd].name, (size_t)cap); return; }
    list_get(i, tag, sizeof tag);
    g_fmt(buf, cap, "%s %s", tag, S.kit[ch][snd].name);
}

void lab_revert(int ch, int snd)
{
    int i = list_find(S.kit[ch][snd].name);
    S.kit[ch][snd] = i >= 0 ? list_get(i, 0, 0) : lab_factory(lab_first(ch) + snd);
    kit_send(ch, snd);
    if (!Q.playing) seq_audition(ch, snd);
}

int lab_store_user(int ch, int snd, int slot)
{
    sound_t *v = &S.kit[ch][snd];
    if (slot < 0) {
        for (slot = 0; slot < NUSER && user_used[slot]; slot++)
            ;
        if (slot >= NUSER) return -1;
    }
    g_fmt(v->name, NAME_N, "user %02d", slot + 1);
    USER[slot] = *v;
    user_used[slot] = 1;
    return slot;
}

/* ------------------------------------------------------------ dice */

static float rnd_between(float lo, float hi)       /* spread wide: log */
{
    float t = pl_rng_unit(&RNG);
    if (lo > 0.0f && hi / lo > 3.0f) return lo * pl_powf(hi / lo, t);
    return lo + (hi - lo) * t;
}

static void blend(float *o, const float *a, const float *b, float t)   /* switches flip half way */
{
    const float *h = t < 0.5f ? a : b;
    int k;
    for (k = 0; k < ENG_NPARAM; k++) {
        float x = a[k], y = b[k];
        if (k == 0 || k == 4 || k == 7 || k == 10 || ((k == 5 || k == 6) && a[4] != b[4])) o[k] = h[k];
        else if ((k == 1 || k == 3 || k == 5 || k == 8 || k == 12) && x > 0.0f && y > 0.0f) o[k] = x * pl_powf(y / x, t);
        else o[k] = x + (y - x) * t;
    }
    if (a[16] == 0.0f || b[16] == 0.0f) o[15] = a[16] == 0.0f ? b[15] : a[15];
}

static int family_list(int fam, int *out)
{
    int n, c = 0;
    for (n = 0; n < LAB_NF; n++)
        if (lab_family(LAB_F[n].fam) == fam) out[c++] = n;
    return c;
}

static void wild(int fam, float *p)                /* every value new, inside what the family uses */
{
    int ids[24], n = family_list(fam, ids), k, j, ns = 0, same[24];
    for (k = 0; k < ENG_NPARAM; k++) {
        float lo = LAB_F[ids[0]].p[k], hi = lo;
        for (j = 1; j < n; j++) {
            float v = LAB_F[ids[j]].p[k];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        p[k] = rnd_between(lo, hi);
    }
    {
        static const int SW[4] = {0, 4, 7, 10};
        for (j = 0; j < 4; j++) p[SW[j]] = LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p[SW[j]];
    }
    for (j = 0; j < n; j++)                        /* rate and amount from sounds with the same mod */
        if (LAB_F[ids[j]].p[4] == p[4]) same[ns++] = ids[j];
    if (ns) {
        for (k = 5; k <= 6; k++) {
            float lo = LAB_F[same[0]].p[k], hi = lo;
            for (j = 1; j < ns; j++) {
                float v = LAB_F[same[j]].p[k];
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            p[k] = rnd_between(lo, hi);
        }
    }
    p[17] = pl_clampf(p[17], 0.6f, 1.2f);          /* no silent or blasting dice */
}

void lab_dice(int ch, int snd, int str)            /* 1 nudge, 2 mix of two presets, 3 wild */
{
    sound_t *v = &S.kit[ch][snd];
    shape_t *k = &S.shape[ch][snd];
    int r;
    if (str == 2) {
        int ids[24], n = family_list(ch, ids);
        blend(v->p, LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p, LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p,
              pl_rng_unit(&RNG));
    } else if (str == 3) {
        wild(ch, v->p);
    }
    if (str < 3) {                                 /* a little drift on the continuous values */
        int j;
        for (j = 0; j < ENG_NPARAM; j++) {
            const labp_t *row = &LABP[j];
            if (!row->list && j != 17 && pl_rng_unit(&RNG) < (str == 1 ? 0.4f : 0.3f)) {
                float x = v->p[j];
                if (!(j == 15 && x <= 0.0f)) v->p[j] = step_val(spec(row, v->p), x, pl_rng_range(&RNG, -3, 3));
            }
        }
    }
    if (str > 1) pl_strncpy(v->name, "dice", NAME_N);
    for (r = 0; r < 3; r++) {                      /* the faders roll too */
        int8_t *x = r == 0 ? &k->tune : r == 1 ? &k->dec : &k->tone;
        int nv;
        if (str == 1) nv = *x + pl_rng_range(&RNG, -1, 1);
        else if (str == 2) nv = pl_rng_range(&RNG, -3, 3);
        else nv = pl_rng_range(&RNG, SH_LO[r] / 2, SH_HI[r] / 2);
        *x = (int8_t)pl_clampi(nv, SH_LO[r], SH_HI[r]);
    }
    if (str == 3) k->to = (int8_t)pl_rng_range(&RNG, 0, 3);
    lab_changed(ch, snd);
}
