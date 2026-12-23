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
    shape_t *k = &SHAPE(ch, snd);
    int8_t *v = row == 0 ? &k->tune : row == 1 ? &k->dec : row == 2 ? &k->tone : &k->to;
    int before = *v;
    if (row == 3) *v = (int8_t)(((*v + (d > 0 ? 1 : -1)) % 4 + 4) % 4);   /* the own sound: no morph */
    else *v = (int8_t)pl_clampi(*v + d, SH_LO[row], SH_HI[row]);
    if (*v != before && !Q.playing) seq_audition(ch, snd);
}

void shape_text(int ch, int snd, int row, char *buf, int cap)
{
    const shape_t *k = &SHAPE(ch, snd);
    if (row == 3) {
        if (k->to == snd) pl_strncpy(buf, "off", (size_t)cap);
        else pl_strncpy(buf, KIT(ch, k->to & 3).name, (size_t)cap);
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
    if ((row->k == 5 || row->k == 6) && lab_chord(p)) return &LABP_C[row->k - 5];
    if (row->alt) return &((const labp_t *)row->alt)[pl_clampi((int)p[4], 0, 2)];
    return row;
}

int lab_col(int ch, int snd, int col, int i)
{
    const float *p = KIT(ch, snd).p;
    col = pl_clampi(col, 0, 4);
    return (lab_synth(p) ? LAB_COLS_S : LAB_COLS)[col][i & 3];
}
const char *lab_colname(int ch, int snd, int col)
{
    return (lab_synth(KIT(ch, snd).p) ? LAB_COLNAME_S : LAB_COLNAME)[pl_clampi(col, 0, 4)];
}
const char *lab_rowname(int ch, int snd, int k) { return spec(&lab_rows(KIT(ch, snd).p)[k], KIT(ch, snd).p)->name; }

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
    sound_t *v = &KIT(ch, snd);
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

static void morph_fit(int ch, int snd);
static int strip_eq(const char *a, const char *b);

/* VOICE between a drum and a synth (2.7, #9): the sound it leaves is kept aside, so turning back brings it back with
 * all its edits; what both kinds have (attack, decay, drive, eq, level) goes along each way. Two sounds, the last two. */
static struct { sound_t v; const sound_t *of; } stash[2] PL_POOL;
static uint8_t stash_i PL_POOL;
void lab_stash_drop(void) { stash[0].of = stash[1].of = 0; }

static const uint8_t BOTH[6] = {2, 3, 14, 15, 16, 17};
static float both_fit(float x, int k, int synth)   /* inside what the other kind takes */
{
    const labp_t *r = &(synth ? LABP_S : LABP)[k];
    if (r->zero && x < r->lo) return 0.0f;
    if (k == 15 && x <= 0.0f) return x;
    return pl_clampf(x, r->lo, r->hi);
}
static void voice_swap(int ch, int snd, int to)
{
    sound_t *v = &KIT(ch, snd), old = *v;
    int synth = to == 3, j, i;
    for (i = 0; i < 2; i++)
        if (stash[i].of == v && lab_synth(stash[i].v.p) == synth && strip_eq(stash[i].v.name, v->name)) break;
    if (i < 2) {                                   /* it was that kind before: as it was, with what was turned since */
        sound_t was = stash[i].v;
        pl_memcpy(v->p, was.p, sizeof v->p);
        for (j = 0; j < 6; j++)
            if (old.p[BOTH[j]] != both_fit(was.p[BOTH[j]], BOTH[j], !synth)) v->p[BOTH[j]] = both_fit(old.p[BOTH[j]], BOTH[j], synth);
    } else {                                       /* new to it: its first sound for the rest */
        sound_t f = lab_factory(synth ? lab_first(LAB_TONE) : lab_first(ch) + snd);
        pl_memcpy(v->p, f.p, sizeof v->p);
        for (j = 0; j < 6; j++) v->p[BOTH[j]] = both_fit(old.p[BOTH[j]], BOTH[j], synth);
        for (i = 0; i < 2; i++) if (stash[i].of == v) break;
        if (i == 2) { i = stash_i; stash_i ^= 1; }
    }
    stash[i].v = old;
    stash[i].of = v;
    if (!synth) v->p[0] = (float)to;
}
void lab_set(int ch, int snd, int k, int d)
{
    float *p = KIT(ch, snd).p;
    const labp_t *row = &lab_rows(p)[k];
    float before = p[k];
    if (k == 0) {                                  /* the voice: a drum's wave, or a synth (2.2) */
        int to = pl_clampi((int)(p[0] + 0.5f) + d, 0, 3), was = lab_synth(p);
        if ((to == 3) != was) voice_swap(ch, snd, to);   /* the other kind */
        else {
            p[0] = (float)to;
        }
        if (p[0] != before) { morph_fit(ch, snd); lab_changed(ch, snd); }
        return;
    }
    if (row->list) {
        p[k] = (float)pl_clampi((int)(p[k] + 0.5f) + d, 0, row->nlist - 1);
        if (k == 4 && p[k] != before && !lab_synth(p)) {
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
    const float *p = KIT(ch, snd).p;
    const labp_t *row = &lab_rows(p)[k], *sp = spec(row, p);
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
    case 7: {                                      /* a note: C3, F#2 (and the cents when it is off the keys) */
        static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        float m = 69.0f + 12.0f * pl_log2f(x / 440.0f);
        int n = (int)pl_floorf(m + 0.5f), c = (int)pl_floorf((m - (float)n) * 100.0f + 0.5f);
        if (c) g_fmt(buf, cap, "%s%d%+d", NN[(n % 12 + 12) % 12], n / 12 - 1, c);
        else g_fmt(buf, cap, "%s%d", NN[(n % 12 + 12) % 12], n / 12 - 1);
        break;
    }
    case 9: pl_strncpy(buf, CHORD_NAME[pl_clampi((int)(x * (float)(ENG_NCHORD - 1) + 0.5f), 0, ENG_NCHORD - 1)], (size_t)cap); break;
    case 10: pl_strncpy(buf, VOICING_NAME[pl_clampi((int)(x * (float)(ENG_NVOICING - 1) + 0.5f), 0, ENG_NVOICING - 1)], (size_t)cap); break;
    case 8: {                                      /* signed, one decimal: +2.5 */
        int t = (int)pl_floorf(x * 10.0f + 0.5f), a = t < 0 ? -t : t;
        if (t == 0) pl_strncpy(buf, "0", (size_t)cap);
        else g_fmt(buf, cap, "%c%d.%d", t < 0 ? '-' : '+', a / 10, a % 10);
        break;
    }
    default: {
        int t = (int)(x * 10.0f + 0.5f);
        g_fmt(buf, cap, "%d.%d", t / 10, t % 10);
    }
    }
}

float lab_frac(int ch, int snd, int k, int *bipolar)
{
    const float *p = KIT(ch, snd).p;
    const labp_t *row = &lab_rows(p)[k], *sp = spec(row, p);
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
/* a sound's place in the list. Two sounds can share a name (P08 and T06 are both "bell"): then the one with
 * the very same values, else the one of the same kind (a drum or a synth voice), else the first */
static int list_find(const sound_t *s)
{
    int i, n = list_len(), first = -1, kind = -1;
    for (i = 0; i < n; i++) {
        sound_t v = list_get(i, 0, 0);
        if (!strip_eq(s->name, v.name)) continue;
        if (!pl_memcmp(v.p, s->p, sizeof v.p)) return i;
        if (first < 0) first = i;
        if (kind < 0 && lab_synth(v.p) == lab_synth(s->p)) kind = i;
    }
    return kind >= 0 ? kind : first;
}

/* a slot that has just become a synth: its morph goes to another synth of the track, if there is one
 * (else the engine morphs it to its own open take) */
static void morph_fit(int ch, int snd)
{
    int k;
    if (!lab_synth(KIT(ch, snd).p) || lab_synth(KIT(ch, SHAPE(ch, snd).to & 3).p)) return;
    for (k = 1; k < 4; k++)
        if (lab_synth(KIT(ch, (snd + k) & 3).p)) { SHAPE(ch, snd).to = (int8_t)((snd + k) & 3); return; }
}

int lab_browse(int ch, int snd, int dir)
{
    int n = list_len(), i = list_find(&KIT(ch, snd));
    if (i < 0) i = lab_first(ch) - (dir > 0 ? 1 : 0);
    i = ((i + dir) % n + n) % n;
    KIT(ch, snd) = list_get(i, 0, 0);
    morph_fit(ch, snd);
    kit_send(ch, snd);
    if (!Q.playing) seq_audition(ch, snd);
    return i;
}

void lab_browse_name(int ch, int snd, char *buf, int cap)
{
    int i = list_find(&KIT(ch, snd));
    char tag[8];
    if (i < 0) { pl_strncpy(buf, KIT(ch, snd).name, (size_t)cap); return; }
    list_get(i, tag, sizeof tag);
    g_fmt(buf, cap, "%s %s", tag, KIT(ch, snd).name);
}

int lab_browse_tag(int ch, int snd, char *tag, int cap)   /* its place in the list (K10, U03), 0 if not there */
{
    int i = list_find(&KIT(ch, snd));
    if (i < 0) return 0;
    list_get(i, tag, cap);
    return 1;
}

void lab_revert(int ch, int snd)
{
    int i = list_find(&KIT(ch, snd));
    KIT(ch, snd) = i >= 0 ? list_get(i, 0, 0) : lab_factory(lab_first(ch) + snd);
    kit_send(ch, snd);
    if (!Q.playing) seq_audition(ch, snd);
}

int lab_store_user(int ch, int snd, int slot)
{
    sound_t *v = &KIT(ch, snd);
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

static float clamp_row(const labp_t *rows, int k, float v)   /* inside what the parameter allows */
{
    const labp_t *r = &rows[k];
    if (r->list || r->lo >= r->hi) return v;
    return pl_clampf(v, r->lo, r->hi);
}

static void wild(int fam, float *p, float wide)    /* every value new, inside what the family uses (+ wide) */
{
    int ids[24], n = family_list(fam, ids), k, j, ns = 0, same[24];
    const labp_t *rows = fam == LAB_TONE ? LABP_S : LABP;
    for (k = 0; k < ENG_NPARAM; k++) {
        float lo = LAB_F[ids[0]].p[k], hi = lo;
        for (j = 1; j < n; j++) {
            float v = LAB_F[ids[j]].p[k];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        if (wide > 0.0f && hi > lo) {              /* past the family's edges, a share of its span */
            if (lo > 0.0f && hi / lo > 3.0f) { float r = pl_powf(hi / lo, wide); lo /= r; hi *= r; }
            else { float d = (hi - lo) * wide; lo -= d; hi += d; }
            if (k != 4 && k != 0 && k != 7 && (k != 10 || fam == LAB_TONE)) { lo = clamp_row(rows, k, lo); hi = clamp_row(rows, k, hi); }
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

/* the kit dice (2.0.2, held ENV on SOUND): one slot made from anywhere in its track's family, and a bit beyond.
 * Each slot draws its own recipe: a preset pushed hard, two presets crossed, or every value new (wild). Perc,
 * hats and snares sometimes cross with another family (a tom-ish perc, a metallic snare); a kick stays a kick.
 * Faders roll over most of their range and the morph target is one of the other slots. No audition: 16 at once. */
static const float CROSS[NTRK] = {0.0f, 0.12f, 0.12f, 0.3f};

void lab_roll(int ch, int snd)
{
    sound_t *v = &KIT(ch, snd);
    shape_t *k = &SHAPE(ch, snd);
    int syn = lab_synth(v->p), fam = syn ? LAB_TONE : ch;   /* a synth slot stays a synth (2.2) */
    int ids[24], n = family_list(fam, ids), r = pl_rng_range(&RNG, 0, 99), j;
    const float *a = LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p;
    const labp_t *rows = syn ? LABP_S : LABP;
    if (r < 25) {                                  /* a preset, pushed hard */
        pl_memcpy(v->p, a, sizeof v->p);
        for (j = 0; j < ENG_NPARAM; j++) {
            const labp_t *row = &rows[j];
            if (!row->list && j != 17 && pl_rng_unit(&RNG) < 0.6f && !(j == 15 && v->p[j] <= 0.0f))
                v->p[j] = step_val(spec(row, v->p), v->p[j], pl_rng_range(&RNG, -8, 8));
        }
    } else if (r < 55) {                           /* two crossed, now and then with another family */
        const float *b;
        if (!syn && pl_rng_unit(&RNG) < CROSS[ch]) {
            int of = pl_rng_range(&RNG, 1, 3), oi[24], on;
            if (of == ch) of = ch == 3 ? 1 : 3;
            on = family_list(of, oi);
            b = LAB_F[oi[pl_rng_range(&RNG, 0, on - 1)]].p;
        } else {
            b = LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p;
        }
        blend(v->p, a, b, 0.2f + 0.6f * pl_rng_unit(&RNG));
        for (j = 0; j < ENG_NPARAM; j++) {
            const labp_t *row = &rows[j];
            if (!row->list && j != 17 && pl_rng_unit(&RNG) < 0.35f && !(j == 15 && v->p[j] <= 0.0f))
                v->p[j] = step_val(spec(row, v->p), v->p[j], pl_rng_range(&RNG, -4, 4));
        }
    } else {                                       /* every value new, a little past the family */
        wild(fam, v->p, 0.3f);
    }
    v->p[17] = pl_clampf(v->p[17], 0.6f, 1.2f);
    if (syn) {                                     /* a synth that you hear and that stays a note */
        v->p[0] = 3.0f;
        v->p[1] = a[1];                            /* its note: a preset's C */
        v->p[8] = pl_clampf(v->p[8], 120.0f, 12000.0f);
        v->p[9] = pl_clampf(v->p[9], 0.5f, 8.0f);
    } else if (ch == 0) {                                 /* a kick you hear, that ends */
        v->p[1] = pl_clampf(v->p[1], 32.0f, 160.0f);
        v->p[3] = pl_clampf(v->p[3], 0.08f, 2.0f);
    }
    pl_strncpy(v->name, "dice", NAME_N);
    for (j = 0; j < 3; j++) {
        int8_t *x = j == 0 ? &k->tune : j == 1 ? &k->dec : &k->tone;
        int lo = SH_LO[j] * 3 / 4, hi = SH_HI[j] * 3 / 4;
        if (ch == 0 && j == 0) { lo = -7; hi = 5; }   /* a kick keeps its floor */
        if (syn && j == 0) { lo = 0; hi = 0; }       /* a synth keeps its key: the notes are the steps' */
        *x = (int8_t)pl_rng_range(&RNG, lo, hi);
    }
    k->to = (int8_t)((snd + pl_rng_range(&RNG, 1, 3)) & 3);
}

void lab_dice(int ch, int snd, int str)            /* 1 nudge, 2 mix of two presets, 3 wild */
{
    sound_t *v = &KIT(ch, snd);
    shape_t *k = &SHAPE(ch, snd);
    int r, syn = lab_synth(v->p), fam = syn ? LAB_TONE : ch;
    const labp_t *rows = syn ? LABP_S : LABP;
    float note = v->p[1];
    if (str == 2) {
        int ids[24], n = family_list(fam, ids);
        blend(v->p, LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p, LAB_F[ids[pl_rng_range(&RNG, 0, n - 1)]].p,
              pl_rng_unit(&RNG));
    } else if (str == 3) {
        wild(fam, v->p, 0.0f);
    }
    if (syn) { v->p[0] = 3.0f; v->p[1] = note; }   /* a synth stays one, on its note */
    if (str < 3) {                                 /* a little drift on the continuous values */
        int j;
        for (j = 0; j < ENG_NPARAM; j++) {
            const labp_t *row = &rows[j];
            if (!row->list && j != 17 && !(syn && j == 1) && pl_rng_unit(&RNG) < (str == 1 ? 0.4f : 0.3f)) {
                float x = v->p[j];
                if (!(j == 15 && x <= 0.0f)) v->p[j] = step_val(spec(row, v->p), x, pl_rng_range(&RNG, -3, 3));
            }
        }
    }
    if (str > 1) pl_strncpy(v->name, "dice", NAME_N);
    for (r = 0; r < 3; r++) {                      /* the faders roll too */
        int8_t *x = r == 0 ? &k->tune : r == 1 ? &k->dec : &k->tone;
        int nv;
        if (syn && r == 0) continue;               /* a synth's tune: the notes are the steps' */
        if (str == 1) nv = *x + pl_rng_range(&RNG, -1, 1);
        else if (str == 2) nv = pl_rng_range(&RNG, -3, 3);
        else nv = pl_rng_range(&RNG, SH_LO[r] / 2, SH_HI[r] / 2);
        *x = (int8_t)pl_clampi(nv, SH_LO[r], SH_HI[r]);
    }
    if (str == 3) k->to = (int8_t)pl_rng_range(&RNG, 0, 3);
    lab_changed(ch, snd);
}
