/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: songs, user sounds and settings in flash.
 * The platform gives PL_NSEC 4 KiB sectors (on the FM-1: felucca-bsp's XDATA areas, a firmware's
 * own data, so Felucca's projects and presets stay untouched). Layout:
 *   0, 1   the index: which sectors hold which song (17 slots: 0 = the autosave, 1..16 the
 *          library), each with its length and CRC. A sector holds 16 index records, 256 bytes each,
 *          appended one after the other; the record with the newest sequence number in either sector
 *          wins (1.1 and older wrote one record at the start: read the same way)
 *   2, 3   settings and user sounds, A/B, the same way
 *   4..    the pool: a song takes 1..3 sectors
 * A save writes the song into free sectors (never the ones its old copy holds), then the index into
 * the next free record: a power cut at any point leaves the previous state in charge.
 * The background autosave (store_bg_*): while the song plays, an erase would stop the audio (every
 * interrupt off for 8..20 ms), so the autosave then only programs sectors erased beforehand, one page per
 * call, with plat_flash_prog_rt (the FM-1 fits each page between two audio halves). store_prep_step erases
 * those sectors ahead, while everything is stopped and quiet. */
#include "pl_ui.h"
#include "pl_port.h"

#define SEC 4096u
#define PL_NSEC 24
#define POOL0 4
#define NSLOT 17
#define MAXSEC 3
#define BLOB_MAX (MAXSEC * SEC)

int plat_flash_read(int sector, uint32_t off, void *dst, uint32_t n);
int plat_flash_erase(int sector);
int plat_flash_prog(int sector, uint32_t off, const void *src, uint32_t n);

typedef struct { uint8_t nsec, sec[MAXSEC]; uint16_t len; uint8_t bpm, pats; uint32_t crc; } slotinfo_t;
typedef struct { uint32_t magic, seq; slotinfo_t slot[NSLOT]; uint32_t crc; } index_t;
typedef struct { uint32_t magic, seq, len, crc; } rec_t;

#define IDX_MAGIC 0x58494C50u            /* "PLIX" */
#define USR_MAGIC 0x52534C50u            /* "PLSR" */

int plat_flash_prog_rt(int sector, uint32_t off, const void *src, uint32_t n);   /* 0 ok, 1 not now, <0 error */

#define IREC 256u                        /* one index record: rec_t + index_t, in one flash page */
#define NIREC ((int)(SEC / IREC))

static index_t IDX;
static int idx_copy = -1;                /* the sector the current index lives in */
static int idx_next;                     /* the next unused record in it */
static uint32_t blank;                   /* bit per sector: known to be erased */
typedef char irec_fits[(sizeof(rec_t) + sizeof(index_t) <= IREC) ? 1 : -1];
static uint32_t usr_seq;
static int usr_copy = -1;
static uint32_t usr_crc PL_POOL, usr_len PL_POOL;   /* what the newest record holds: the same again is not written */
static uint8_t blob[BLOB_MAX] PL_POOL;

static uint32_t crc32(const void *p, uint32_t n)
{
    static const uint32_t T[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    const uint8_t *b = (const uint8_t *)p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

/* ------------------------------------------------------------ encoding */

typedef struct { uint8_t *p; int n, cap, bad; } wbuf_t;
static void w8(wbuf_t *w, int v) { if (w->n < w->cap) w->p[w->n++] = (uint8_t)v; else w->bad = 1; }
static void w16(wbuf_t *w, int v) { w8(w, v & 255); w8(w, (v >> 8) & 255); }
static void w32(wbuf_t *w, uint32_t v) { w16(w, (int)(v & 0xFFFFu)); w16(w, (int)(v >> 16)); }
static void wf(wbuf_t *w, float f) { union { float f; uint32_t u; } x; x.f = f; w32(w, x.u); }
static void wname(wbuf_t *w, const char *s)
{
    int n = (int)pl_strlen(s), i;
    if (n > NAME_N - 1) n = NAME_N - 1;
    w8(w, n);
    for (i = 0; i < n; i++) w8(w, s[i]);
}

typedef struct { const uint8_t *p; int n, at, bad; } rbuf_t;
static int r8(rbuf_t *r) { if (r->at < r->n) return r->p[r->at++]; r->bad = 1; return 0; }
static int r16(rbuf_t *r) { int a = r8(r); return a | r8(r) << 8; }
static uint32_t r32(rbuf_t *r) { uint32_t a = (uint32_t)r16(r); return a | (uint32_t)r16(r) << 16; }
static float rf(rbuf_t *r)
{
    union { float f; uint32_t u; } x;
    x.u = r32(r);
    if (!(x.f == x.f)) x.f = 0.0f;               /* NaN */
    return x.f;
}
static void rname(rbuf_t *r, char *s)
{
    int n = r8(r), i;
    if (n > NAME_N - 1) { r->bad = 1; n = NAME_N - 1; }
    for (i = 0; i < n; i++) s[i] = (char)r8(r);
    for (; i < NAME_N; i++) s[i] = 0;            /* (to the end: kits are compared as bytes) */
}

static int rat_index(int r) { int k; for (k = 0; k < 5; k++) if (RATCHETS[k] == r) return k; return 0; }

static int step_pack(const step_t *s, uint8_t *o)   /* 38 bits in 5 bytes, 1.1: the ratchet in a 6th */
{
    uint32_t lo = 0, hi = 0;
    lo |= (uint32_t)(pl_clampi(s->vol, 1, 8) - 1);
    lo |= (uint32_t)(pl_clampi(s->len, 1, 12) - 1) << 3;
    lo |= (uint32_t)(pl_clampi(s->pit, PIT_LO, PIT_HI) + 24) << 7;   /* 2.2: up to +39 (older firmware reads +24) */
    lo |= (uint32_t)(pl_clampi(s->bnd, -8, 8) + 8) << 13;
    lo |= (uint32_t)(pl_clampi(s->bln, 1, 12) - 1) << 18;
    lo |= (uint32_t)(s->snd & 3) << 22;
    lo |= (uint32_t)pl_clampi(s->dly, 0, 7) << 24;
    lo |= (uint32_t)(pl_clampi(s->pan, -4, 4) + 4) << 27;
    hi |= (uint32_t)cond_index(s);
    hi |= (uint32_t)(pl_clampi(s->prob, 10, 100) / 10 - 1) << 3;
    o[0] = (uint8_t)lo; o[1] = (uint8_t)(lo >> 8); o[2] = (uint8_t)(lo >> 16); o[3] = (uint8_t)(lo >> 24);
    o[4] = (uint8_t)(hi | ((lo >> 31) << 7));
    o[5] = (uint8_t)rat_index(s->rat);
    return 6;
}
static void step_unpack(const uint8_t *o, step_t *s, int v2)
{
    uint32_t lo = o[0] | (uint32_t)o[1] << 8 | (uint32_t)o[2] << 16 | (uint32_t)(o[3] & 0x7F) << 24 | (uint32_t)(o[4] >> 7) << 31;
    uint32_t hi = o[4] & 0x7Fu;
    s->on = 1;
    s->vol = (int8_t)((lo & 7u) + 1);
    s->len = (int8_t)pl_clampi((int)((lo >> 3) & 15u) + 1, 1, 12);
    s->pit = (int8_t)pl_clampi((int)((lo >> 7) & 63u) - 24, PIT_LO, PIT_HI);
    s->bnd = (int8_t)pl_clampi((int)((lo >> 13) & 31u) - 8, -8, 8);
    s->bln = (int8_t)pl_clampi((int)((lo >> 18) & 15u) + 1, 1, 12);
    s->snd = (int8_t)((lo >> 22) & 3u);
    s->dly = (int8_t)((lo >> 24) & 7u);
    s->pan = (int8_t)pl_clampi((int)((lo >> 27) & 15u) - 4, -4, 4);
    cond_set(s, (int)(hi & 7u));
    s->prob = (int8_t)(pl_clampi((int)((hi >> 3) & 15u), 0, 9) * 10 + 10);
    s->rat = v2 ? RATCHETS[pl_clampi(o[5], 0, 4)] : 1;
}

static int pattern_used(const pattern_t *p)
{
    int i, s;
    for (i = 0; i < NTRK; i++) {
        if (p->t[i].len != STEPS || p->t[i].div != 1) return 1;
        for (s = 0; s < STEPS; s++) if (p->t[i].s[s].on) return 1;
    }
    for (s = 0; s < STEPS; s++) if (p->fx[s].mask) return 1;
    return 0;
}

/* 1.1 (PLS2): one kit per pattern. The distinct sounds of the saved kits go into a table once (a factory
 * sound as its number), each distinct kit once (16 sound numbers and 16 shapes), and every pattern names
 * its kit. A pattern saved without one takes the kit in use when it comes up. */
#define MAXSND 255
/* the table of sounds, while a song is written (which of the kits' 256: pattern, track, sound) or read (where each
 * starts in the bytes): never both at once, so one place for the two (2.9: -1 KB) */
static union { uint8_t kit[MAXSND]; uint16_t at[MAXSND]; } snd_tab;
static const sound_t *snd_of(int t) { return &S.kit[0][0][0] + snd_tab.kit[t]; }
static int8_t kit_of[SLOTS];

static int factory_of(const sound_t *v)
{
    int n, k;
    for (n = 0; n < LAB_NF; n++) {
        if (LAB_F[n].fam == 'T') break;           /* a synth (2.2) goes in whole: older versions have no number for it */
        if (!pl_streq(LAB_F[n].name, v->name)) continue;
        for (k = 0; k < ENG_NPARAM; k++) if (LAB_F[n].p[k] != v->p[k]) break;
        if (k == ENG_NPARAM) return n;
    }
    return -1;
}
static int same_kit(int a, int b)
{
    return !pl_memcmp(S.kit[a], S.kit[b], sizeof S.kit[a]) && !pl_memcmp(S.shape[a], S.shape[b], sizeof S.shape[a]);
}

static void put_lfo(wbuf_t *w, const lfo_t *l)
{
    w8(w, l->shape); w8(w, l->rate); w8(w, l->tgt); w8(w, (uint8_t)l->dep);
}
static void get_lfo(rbuf_t *r, int n)
{
    lfo_t *l = &S.lfo[n];
    l->shape = (uint8_t)pl_clampi(r8(r), 0, NLSHAPE - 1);
    l->rate = (uint8_t)pl_clampi(r8(r), 0, NLRATE - 1);
    l->tgt = (uint8_t)pl_clampi(r8(r), 0, NLTGT - 1);
    l->dep = (int8_t)pl_clampi((int8_t)r8(r), -100, 100);
    if (!lfo_tgt_ok(n, l->tgt)) l->tgt = LT_OFF;      /* (a mix effect on a track's own: not any more) */
}

static void put_steps_fx(wbuf_t *w, const pattern_t *p)
{
    int i, s, k;
    uint16_t fm = 0;
    for (i = 0; i < NTRK; i++) {
        uint16_t m = 0;
        w8(w, p->t[i].len); w8(w, p->t[i].div);
        for (s = 0; s < STEPS; s++) if (p->t[i].s[s].on) m |= (uint16_t)(1u << s);
        w16(w, m);
        for (s = 0; s < STEPS; s++)
            if (p->t[i].s[s].on) {
                uint8_t o[6];
                step_pack(&p->t[i].s[s], o);
                for (k = 0; k < 6; k++) w8(w, o[k]);
            }
    }
    for (s = 0; s < STEPS; s++) if (p->fx[s].mask) fm |= (uint16_t)(1u << s);
    w16(w, fm);
    for (s = 0; s < STEPS; s++) {
        if (!p->fx[s].mask) continue;
        w16(w, p->fx[s].mask);
        for (k = 0; k < NFX; k++) if ((p->fx[s].mask >> k) & 1u) w8(w, p->fx[s].amt[k]);
    }
}

int store_song_encode(uint8_t *buf, int cap)
{
    wbuf_t w = {buf, 0, cap, 0};
    int i, s, n, k, nk = 0, ns = 0, kits[SLOTS];
    uint16_t used = 0;
    w8(&w, 'P'); w8(&w, 'L'); w8(&w, 'S'); w8(&w, '2');
    w8(&w, S.bpm); w8(&w, S.song_on); w8(&w, (int)(S.morph * 255.0f + 0.5f));
    w8(&w, S.mix.vol); w8(&w, S.mix.comp); w8(&w, S.mix.drive); w8(&w, S.mix.verb);
    w8(&w, S.swing);
    for (n = 0; n < SLOTS; n++) w8(&w, S.song[n]);
    for (n = 0; n < SLOTS; n++) w8(&w, S.rep[n]);
    for (k = 0; k < NFX; k++) w8(&w, (int)(S.fxamt[k] * 255.0f + 0.5f));
    for (n = 0; n < SLOTS; n++) if (pattern_used(&S.pat[n])) used |= (uint16_t)(1u << n);
    /* the kits worth keeping: of the patterns in use and the one on screen, each distinct one once */
    for (n = 0; n < SLOTS; n++) {
        kit_of[n] = -1;
        if (!S.kown[n] || !(((used >> n) & 1u) || n == Q.cur_slot)) continue;
        for (k = 0; k < nk; k++) if (same_kit(kits[k], n)) break;
        if (k == nk) kits[nk++] = n;
        kit_of[n] = (int8_t)k;
    }
    /* their sounds, each distinct one once */
    for (k = 0; k < nk; k++)
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) {
                const sound_t *v = &S.kit[kits[k]][i][s];
                int t;
                for (t = 0; t < ns; t++) if (!pl_memcmp(snd_of(t), v, sizeof *v)) break;
                if (t == ns) { if (ns == MAXSND) return -1; snd_tab.kit[ns++] = (uint8_t)(v - &S.kit[0][0][0]); }
            }
    w8(&w, ns);
    for (k = 0; k < ns; k++) {
        int f = factory_of(snd_of(k));
        if (f >= 0) { w8(&w, 1); w8(&w, f); continue; }
        w8(&w, 0);
        wname(&w, snd_of(k)->name);
        for (i = 0; i < ENG_NPARAM; i++) wf(&w, snd_of(k)->p[i]);
    }
    w8(&w, nk);
    for (k = 0; k < nk; k++)
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) {
                const sound_t *v = &S.kit[kits[k]][i][s];
                const shape_t *sh = &S.shape[kits[k]][i][s];
                int t;
                for (t = 0; t < ns; t++) if (!pl_memcmp(snd_of(t), v, sizeof *v)) break;
                w8(&w, t);
                w8(&w, (uint8_t)sh->tune); w8(&w, (uint8_t)sh->dec); w8(&w, (uint8_t)sh->tone); w8(&w, sh->to);
            }
    for (n = 0; n < SLOTS; n++) w8(&w, kit_of[n] < 0 ? 255 : kit_of[n]);
    w16(&w, used);
    for (n = 0; n < SLOTS; n++) if ((used >> n) & 1u) put_steps_fx(&w, &S.pat[n]);
    w8(&w, 'M');                                   /* 1.3: the track mixer, at the end (older versions stop before it) */
    for (i = 0; i < NTRK; i++) {
        w8(&w, S.tmix[i].lev); w8(&w, (uint8_t)S.tmix[i].pan); w8(&w, S.tmix[i].drive); w8(&w, S.tmix[i].verb);
    }
    w8(&w, 'L');                                   /* 1.5: the LFOs (older versions stop before them): each group's first */
    for (i = 0; i < NLFOG; i++) put_lfo(&w, &S.lfo[LFO_N(i, 0)]);
    w8(&w, 'N');                                   /* 2.2: the other three of each group (older versions stop before) */
    for (i = 0; i < NLFOG; i++) for (n = 1; n < NLFOS; n++) put_lfo(&w, &S.lfo[LFO_N(i, n)]);
    w8(&w, 'W');                                   /* 2.5.4: each pattern's punch-in lane length and clock */
    for (n = 0; n < SLOTS; n++) { w8(&w, S.pat[n].fx_len); w8(&w, S.pat[n].fx_div); }
    w8(&w, 'V');                                   /* 2.7: the reverb's page */
    w8(&w, S.mix.pre); w8(&w, (uint8_t)S.mix.cut); w8(&w, (uint8_t)S.mix.tone);
    w8(&w, 'K');                                   /* 2.8: the effect on each key */
    for (k = 0; k < NFX; k++) w8(&w, S.fxkey[k]);
    for (n = k = 0; n < SLOTS; n++) k |= S.pat[n].lfo_off[0] | S.pat[n].lfo_off[1] | S.pat[n].lfo_off[2];
    if (k) {                                       /* 2.9: the LFOs that pause in each pattern (only when one does) */
        w8(&w, 'Q');
        for (n = 0; n < SLOTS; n++) for (i = 0; i < 3; i++) w8(&w, S.pat[n].lfo_off[i]);
    }
    for (n = 0, used = 0; n < SLOTS; n++) if (pattern_has_fill(n)) used |= (uint16_t)(1u << n);
    if (used || S.fill_every) {                    /* 2.9: fills (only when there are any): how often, the patterns with marks, */
        w8(&w, 'F'); w8(&w, S.fill_every); w16(&w, used);   /* then their steps, 2 bits each (older firmware plays them all) */
        for (n = 0; n < SLOTS; n++)
            for (i = 0; ((used >> n) & 1u) && i < NTRK * STEPS; i += 4) {
                const step_t *st = &S.pat[n].t[i / STEPS].s[i % STEPS];
                for (s = k = 0; s < 4; s++) if (st[s].on) k |= (int)st[s].fill << (2 * s);
                w8(&w, k);
            }
    }
    return w.bad ? -1 : w.n;
}

static void read_shape(rbuf_t *r, shape_t *sh)
{
    sh->tune = (int8_t)pl_clampi((int8_t)r8(r), -12, 12);
    sh->dec = (int8_t)pl_clampi((int8_t)r8(r), -8, 8);
    sh->tone = (int8_t)pl_clampi((int8_t)r8(r), -10, 10);
    sh->to = (int8_t)(r8(r) & 3);
}
static void read_sound(rbuf_t *r, sound_t *v)
{
    int k;
    rname(r, v->name);
    for (k = 0; k < ENG_NPARAM; k++) v->p[k] = rf(r);
}

static void get_steps_fx(rbuf_t *r, pattern_t *p, int v2)
{
    int i, s, k;
    uint16_t fm;
    for (i = 0; i < NTRK; i++) {
        uint16_t m;
        p->t[i].len = (uint8_t)pl_clampi(r8(r), 1, STEPS);
        p->t[i].div = (uint8_t)r8(r);
        if (p->t[i].div != 1 && p->t[i].div != 2 && p->t[i].div != 4 && p->t[i].div != DIV_32) p->t[i].div = 1;
        m = (uint16_t)r16(r);
        for (s = 0; s < STEPS; s++)
            if ((m >> s) & 1u) {
                uint8_t o[6] = {0};
                for (k = 0; k < (v2 ? 6 : 5); k++) o[k] = (uint8_t)r8(r);
                step_unpack(o, &p->t[i].s[s], v2);
            }
    }
    fm = (uint16_t)r16(r);
    for (s = 0; s < STEPS; s++) {
        if (!((fm >> s) & 1u)) continue;
        p->fx[s].mask = (uint16_t)r16(r);
        for (k = 0; k < NFX; k++) if ((p->fx[s].mask >> k) & 1u) p->fx[s].amt[k] = (uint8_t)r8(r);
    }
}

static sound_t sound_at(const uint8_t *buf, int len, int at)
{
    rbuf_t r = {buf, len, at, 0};
    sound_t v;
    if (r8(&r) == 1) return lab_factory(r8(&r));
    read_sound(&r, &v);
    return v;
}

int store_song_decode(const uint8_t *buf, int len)
{
    rbuf_t r = {buf, len, 0, 0};
    int i, s, n, k, v2, first = -1;
    uint16_t used;
    if (len < 8 || buf[0] != 'P' || buf[1] != 'L' || buf[2] != 'S' || (buf[3] != '1' && buf[3] != '2')) return -1;
    v2 = buf[3] == '2';
    r.at = 4;
    song_new();
    S.bpm = (uint8_t)pl_clampi(r8(&r), 40, 240);
    S.song_on = (uint8_t)(r8(&r) != 0);
    S.morph = r8(&r) / 255.0f;
    S.mix.vol = (uint8_t)pl_clampi(r8(&r), 0, 100); S.mix.comp = (uint8_t)pl_clampi(r8(&r), 0, 100);
    S.mix.drive = (uint8_t)pl_clampi(r8(&r), 0, 100); S.mix.verb = (uint8_t)pl_clampi(r8(&r), 0, 200);
    if (v2) S.swing = (uint8_t)pl_clampi(r8(&r), 50, 75);
    for (n = 0; n < SLOTS; n++) S.song[n] = (uint8_t)pl_clampi(r8(&r), 0, SLOTS);
    if (v2) for (n = 0; n < SLOTS; n++) S.rep[n] = (uint8_t)pl_clampi(r8(&r), 1, 8);
    for (k = 0; k < NFX; k++) S.fxamt[k] = r8(&r) / 255.0f;
    if (!v2) {                                     /* 1.0: one kit for the whole song, every pattern a copy */
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) read_shape(&r, &S.shape[0][i][s]);
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) read_sound(&r, &S.kit[0][i][s]);
        for (n = 1; n < SLOTS; n++) {
            pl_memcpy(S.kit[n], S.kit[0], sizeof S.kit[n]);
            pl_memcpy(S.shape[n], S.shape[0], sizeof S.shape[n]);
        }
    } else {
        int ns = r8(&r), nk, kits_at;
        uint8_t ref[SLOTS];
        for (k = 0; k < ns && !r.bad; k++) {       /* the sound table: where each one starts */
            snd_tab.at[k] = (uint16_t)r.at;
            if (r8(&r) == 1) r8(&r);
            else { int nl = r8(&r); r.at += nl + ENG_NPARAM * 4; }
        }
        nk = r8(&r);
        kits_at = r.at;
        r.at += nk * NTRK * 4 * 5;
        for (n = 0; n < SLOTS; n++) ref[n] = (uint8_t)r8(&r);
        if (r.at > len) return -1;
        for (n = 0; n < SLOTS; n++) {
            rbuf_t kr = {buf, len, 0, 0};
            if (ref[n] >= nk) continue;
            kr.at = kits_at + ref[n] * NTRK * 4 * 5;
            for (i = 0; i < NTRK * 4; i++) {
                int t = r8(&kr);
                S.kit[n][i / 4][i % 4] = t < ns ? sound_at(buf, len, snd_tab.at[t]) : lab_factory(lab_first(i / 4) + i % 4);
                read_shape(&kr, &S.shape[n][i / 4][i % 4]);
            }
            S.kown[n] = 1;
            if (first < 0) first = n;
        }
        for (n = 0; n < SLOTS; n++) {              /* the rest: a copy of the first, taken over later */
            if (ref[n] < nk) continue;
            S.kown[n] = 0;
            if (first >= 0) {
                pl_memcpy(S.kit[n], S.kit[first], sizeof S.kit[n]);
                pl_memcpy(S.shape[n], S.shape[first], sizeof S.shape[n]);
            }
        }
    }
    used = (uint16_t)r16(&r);
    for (n = 0; n < SLOTS && !r.bad; n++)
        if ((used >> n) & 1u) {
            get_steps_fx(&r, &S.pat[n], v2);
            if (!v2) S.kown[n] = 1;                /* 1.0: each used pattern keeps a copy of the kit */
        }
    if (!v2 || first < 0) S.kown[0] = 1;
    if (!r.bad && r.at + 1 + NTRK * 4 <= len && buf[r.at] == 'M') {   /* 1.3: the track mixer (else: as before) */
        r.at++;
        for (i = 0; i < NTRK; i++) {
            S.tmix[i].lev = (uint8_t)pl_clampi(r8(&r), 0, 100);
            S.tmix[i].pan = (int8_t)pl_clampi((int8_t)r8(&r), -8, 8);
            S.tmix[i].drive = (uint8_t)pl_clampi(r8(&r), 0, 100);
            S.tmix[i].verb = (uint8_t)pl_clampi(r8(&r), 0, 100);
        }
    }
    if (!r.bad && r.at + 1 + NLFOG * 4 <= len && buf[r.at] == 'L') {   /* 1.5: the LFOs (else: all off): each group's first */
        r.at++;
        for (i = 0; i < NLFOG; i++) get_lfo(&r, LFO_N(i, 0));
        if (!r.bad && r.at + 1 + NLFOG * (NLFOS - 1) * 4 <= len && buf[r.at] == 'N') {   /* 2.2: the others (else: off) */
            r.at++;
            for (i = 0; i < NLFOG; i++) for (n = 1; n < NLFOS; n++) get_lfo(&r, LFO_N(i, n));
            if (!r.bad && r.at + 1 + SLOTS * 2 <= len && buf[r.at] == 'W') {   /* 2.5.4: lane lengths (else 16, 1/16) */
                r.at++;
                for (n = 0; n < SLOTS; n++) {
                    int l = r8(&r), d = r8(&r);
                    S.pat[n].fx_len = (uint8_t)(l > STEPS ? 0 : l);
                    S.pat[n].fx_div = (uint8_t)(d & 3);
                }
                if (!r.bad && r.at + 4 <= len && buf[r.at] == 'V') {   /* 2.7: the reverb's page (else as before) */
                    r.at++;
                    S.mix.pre = (uint8_t)pl_clampi(r8(&r), 0, 100);
                    S.mix.cut = (int8_t)pl_clampi((int8_t)r8(&r), -10, 10);
                    S.mix.tone = (int8_t)pl_clampi((int8_t)r8(&r), -10, 10);
                    if (!r.bad && r.at + 1 + NFX <= len && buf[r.at] == 'K') {   /* 2.8: the keys' effects (else in their order) */
                        r.at++;
                        for (k = 0; k < NFX; k++) { int e = r8(&r); if (e < NFXK) S.fxkey[k] = (uint8_t)e; }
                        if (!r.bad && r.at + 1 + SLOTS * 3 <= len && buf[r.at] == 'Q') {   /* 2.9: LFOs that pause (else none) */
                            r.at++;
                            for (n = 0; n < SLOTS; n++) for (i = 0; i < 3; i++) S.pat[n].lfo_off[i] = (uint8_t)r8(&r);
                        }
                        if (!r.bad && r.at + 4 <= len && buf[r.at] == 'F') {   /* 2.9: fills (else none) */
                            r.at++;
                            k = r8(&r);
                            S.fill_every = (uint8_t)(k == 2 || k == 4 || k == 8 || k == 16 ? k : 0);
                            used = (uint16_t)r16(&r);
                            for (n = 0; n < SLOTS; n++)
                                for (i = 0; ((used >> n) & 1u) && i < NTRK * STEPS; i += 4) {
                                    step_t *st = &S.pat[n].t[i / STEPS].s[i % STEPS];
                                    int b = r8(&r);
                                    for (s = 0; s < 4; s++) if (st[s].on && ((b >> (2 * s)) & 3) < 3) st[s].fill = (uint32_t)(b >> (2 * s)) & 3u;
                                }
                        }
                    }
                }
            }
        }
    }
    return r.bad ? -1 : 0;
}

int store_user_encode(uint8_t *buf, int cap)
{
    wbuf_t w = {buf, 0, cap, 0};
    uint32_t m = 0;
    int u, k;
    w8(&w, 'P'); w8(&w, 'L'); w8(&w, 'U'); w8(&w, '1');
    w8(&w, (uint8_t)(SET.palette | 0x80u)); w8(&w, SET.invert); w8(&w, SET.leds); w8(&w, SET.sync >= 3 ? SET.sync + 3 : SET.sync);
    w8(&w, SET.rnd_style); w8(&w, SET.rnd_density); w8(&w, SET.lib_open); w8(&w, (uint8_t)((SET.usb_only == 1) | SET.screen_safe << 1 | (SET.usb_only == 2) << 2 | ((SET.notes_ch + 7) % 17) << 3));
    for (u = 0; u < NUSER; u++) if (user_used[u]) m |= 1u << u;
    w32(&w, m);
    for (u = 0; u < NUSER; u++) {
        if (!user_used[u]) continue;
        wname(&w, USER[u].name);
        for (k = 0; k < ENG_NPARAM; k++) wf(&w, USER[u].p[k]);
    }
    w8(&w, 'A'); w8(&w, SET.algo);                 /* 2.6: what ALGORITHM turns (older firmware stops before it) */
    w8(&w, 'P'); w8(&w, SET.pat_now);              /* 2.5.4: patterns switch at once */
    w8(&w, 'O'); w8(&w, SET.notes_out);            /* 2.5.4: notes out */
    w8(&w, 'C'); w8(&w, SET.map_ch);               /* 2.6: the MIDI map's channel */
#ifdef PL_LINK
    {   /* the Link build: the Wi-Fi's record (its networks, the access point's name and password), last: a firmware
         * without it stops at the tag */
        int n, i;
        const uint8_t *rec = plat_radio_rec(&n);
        w8(&w, 'W'); w8(&w, 1);
        for (i = 0; i < n; i++) w8(&w, rec[i]);
    }
#endif
    w8(&w, 'H'); w8(&w, SET.own[0][0]);            /* 2.6.2: the own colours, after the Wi-Fi's record: 2.6.1 reads that and stops here */
    for (k = 1; k < 6; k++) w8(&w, SET.own[k / 3][k % 3]);
    return w.bad ? -1 : w.n;
}

int store_user_decode(const uint8_t *buf, int len)
{
    rbuf_t r = {buf, len, 0, 0};
    uint32_t m;
    int u, k;
    if (len < 16 || buf[0] != 'P' || buf[1] != 'L' || buf[2] != 'U' || buf[3] != '1') return -1;
    r.at = 4;
    {   /* bit 7: the current palette list. Older saves: 0 PLAYDATE, 1 PAPER (both NIGHT, the other way round), 2 NIGHT,
         * 3 AMBER, 4 MINT (TEAL), 5 BLUEPRINT (BLUE) */
        static const uint8_t OLD[6] = {0, 0, 0, 1, 2, 3};
        int p = r8(&r), inv = r8(&r) & 1;
        if (p & 0x80) p &= 0x7F;
        else { int flip = p < 2; p = OLD[p % 6]; if (flip) inv ^= 1; }
        SET.palette = (uint8_t)(p == PL_OWN ? PL_OWN : p % PL_NPAL); SET.invert = (uint8_t)(p == PL_OWN ? 0 : inv);
    }
    SET.leds = (uint8_t)pl_clampi(r8(&r), 0, 2);
    {   /* (the test builds stored 3 and 4 for the upside-down pulses: now the only kind; 2.0's FOLLOW, BT LEAD,
         * BT FOLLOW are stored as 6..8) */
#ifdef PL_LINK
        int sy = pl_clampi(r8(&r), 0, 10);         /* (9, 10: LINK AP, LINK WIFI) */
#else
        int sy = pl_clampi(r8(&r), 0, 8);
#endif
        SET.sync = (uint8_t)(sy >= 6 ? sy - 3 : sy == 5 ? 0 : sy > 2 ? sy - 2 : sy);
        if (SET.sync == 2) SET.sync = 1;              /* (PHONES is gone: PULSE is that now) */
    }
    SET.rnd_style = (uint8_t)pl_clampi(r8(&r), 0, NSTYLES - 1);
    SET.rnd_density = (uint8_t)pl_clampi(r8(&r), 1, 8);
    SET.lib_open = (uint8_t)pl_clampi(r8(&r), 0, SLOTS);
    {   /* (was a spare 0: older saves play on both, at the fast screen clock) */
        int b = r8(&r);
        SET.usb_only = (uint8_t)((b & 4) ? 2 : (b & 1));
        SET.screen_safe = (uint8_t)((b >> 1) & 1);
        SET.notes_ch = (uint8_t)(((b >> 3) + 10) % 17);   /* (bits 3..7, kept so that older saves, 0 there, get 10) */
    }
    m = r32(&r);
    for (u = 0; u < NUSER; u++) {
        user_used[u] = 0;
        if (!((m >> u) & 1u)) continue;
        rname(&r, USER[u].name);
        for (k = 0; k < ENG_NPARAM; k++) USER[u].p[k] = rf(&r);
        if (r.bad) break;
        user_used[u] = 1;
    }
    SET.algo = ALGO_MORPH;
    SET.pat_now = 0;
    SET.notes_out = 0;
    SET.map_ch = 0;
    pl_memcpy(SET.own, OWN_DEF, sizeof SET.own);
    while (!r.bad && r.at + 2 <= len) {             /* tagged bytes after the sounds (2.5.3 on) */
        int tag = buf[r.at++], v = r8(&r);
        if (tag == 'A') SET.algo = (uint8_t)(v > 16 ? ALGO_MORPH : v);
        else if (tag == 'P') SET.pat_now = (uint8_t)(v != 0);
        else if (tag == 'O') SET.notes_out = (uint8_t)(v > 2 ? 0 : v);
        else if (tag == 'H') {
            if (r.at + 5 > len) break;
            SET.own[0][0] = (uint8_t)(v % 72);
            for (k = 1; k < 6; k++) SET.own[k / 3][k % 3] = (uint8_t)pl_clampi(r8(&r), 0, k % 3 ? 20 : 71);
        }
        else if (tag == 'C') SET.map_ch = (uint8_t)(v > 16 ? 0 : v);
#ifdef PL_LINK
        else if (tag == 'W' && v == 1) {           /* the Wi-Fi's record (the Link build) */
            int n, i;
            uint8_t *rec = plat_radio_rec(&n);
            if (r.at + n > len) break;
            for (i = 0; i < n; i++) rec[i] = buf[r.at + i];
            r.at += n;
        }
#endif
        else break;
    }
    return r.bad ? -1 : 0;
}

/* ------------------------------------------------------------ the sectors */

static int write_record(int sector, uint32_t magic, uint32_t seq, const uint8_t *data, uint32_t n)
{
    rec_t h;
    if (n > SEC - sizeof h) return -1;
    if (!((blank >> sector) & 1u) && plat_flash_erase(sector)) return -2;
    blank &= ~(1u << sector);
    if (n && plat_flash_prog(sector, sizeof h, data, n)) return -3;
    h.magic = magic; h.seq = seq; h.len = n; h.crc = crc32(data, n);
    return plat_flash_prog(sector, 0, &h, sizeof h) ? -4 : 0;   /* the header last: it commits */
}

static int read_record(int sector, uint32_t magic, uint32_t *seq, uint8_t *data, uint32_t cap, uint32_t *n)
{
    rec_t h;
    if (plat_flash_read(sector, 0, &h, sizeof h)) return -1;
    if (h.magic != magic || h.len > cap || h.len > SEC - sizeof h) return -1;
    if (plat_flash_read(sector, sizeof h, data, h.len)) return -1;
    if (crc32(data, h.len) != h.crc) return -1;
    *seq = h.seq;
    *n = h.len;
    return 0;
}

static int newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

static int is_blank(const uint8_t *p, uint32_t n)
{
    while (n--) if (*p++ != 0xFFu) return 0;
    return 1;
}

static void bg_cancel(void);

/* both index sectors, every record; the newest valid one wins */
static void index_load(void)
{
    static uint8_t r[IREC];
    uint32_t best = 0;
    int sec, k, found = 0;
    idx_copy = -1;
    idx_next = 0;
    pl_memset(&IDX, 0, sizeof IDX);
    IDX.magic = IDX_MAGIC;
    for (sec = 0; sec < 2; sec++) {
        int last = -1;
        for (k = 0; k < NIREC; k++) {
            const rec_t *h = (const rec_t *)(const void *)r;
            if (plat_flash_read(sec, (uint32_t)k * IREC, r, IREC)) { last = NIREC - 1; break; }
            if (!is_blank(r, IREC)) last = k;
            if (h->magic == IDX_MAGIC && h->len == sizeof(index_t) &&
                crc32(r + sizeof(rec_t), h->len) == h->crc && (!found || newer(h->seq, best))) {
                pl_memcpy(&IDX, r + sizeof(rec_t), sizeof IDX);
                best = h->seq;
                found = 1;
                idx_copy = sec;
            }
        }
        if (last < 0) blank |= 1u << sec;
        if (idx_copy == sec) idx_next = last + 1;    /* (a record cut off by a power loss is skipped) */
    }
}

/* the place for the next index record: 0 ok; 1 the other sector needs an erase first (and erase = 0 says
 * not now); <0 error */
static int index_place(int erase, int *sec, int *slot)
{
    if (idx_copy >= 0 && idx_next < NIREC) { *sec = idx_copy; *slot = idx_next; return 0; }
    *sec = idx_copy == 0 ? 1 : 0;
    *slot = 0;
    if ((blank >> *sec) & 1u) return 0;
    if (!erase) return 1;
    if (plat_flash_erase(*sec)) return -2;
    blank |= 1u << *sec;
    return 0;
}

static void index_record(uint8_t *r, index_t *nx)
{
    rec_t h;
    nx->magic = IDX_MAGIC;
    nx->seq = IDX.seq + 1u;
    nx->crc = 0;
    pl_memset(r, 0xFF, IREC);
    pl_memcpy(r + sizeof h, nx, sizeof *nx);
    h.magic = IDX_MAGIC; h.seq = nx->seq; h.len = sizeof *nx; h.crc = crc32(nx, sizeof *nx);
    pl_memcpy(r, &h, sizeof h);
}

static void index_done(const index_t *nx, int sec, int slot)
{
    IDX = *nx;
    idx_copy = sec;
    idx_next = slot + 1;
}

static int index_commit(index_t *nx)
{
    static uint8_t r[IREC];
    int sec, slot, rc;
    bg_cancel();
    rc = index_place(1, &sec, &slot);
    if (rc) return rc;
    index_record(r, nx);
    blank &= ~(1u << sec);
    if (plat_flash_prog(sec, (uint32_t)slot * IREC + sizeof(rec_t), r + sizeof(rec_t), sizeof *nx)) return -3;
    if (plat_flash_prog(sec, (uint32_t)slot * IREC, r, sizeof(rec_t))) return -4;   /* the header last: it commits */
    index_done(nx, sec, slot);
    return 0;
}

static int sector_free(const index_t *x, int sec, int except_slot)
{
    int s, k;
    for (s = 0; s < NSLOT; s++) {
        if (s == except_slot) continue;
        for (k = 0; k < x->slot[s].nsec; k++) if (x->slot[s].sec[k] == sec) return 0;
    }
    return 1;
}

static int count_pats(void)
{
    int n, c = 0;
    for (n = 0; n < SLOTS; n++) c += pattern_has_notes(n);
    return c;
}

/* free sectors for a song of need sectors, erased ones first; 0 when there are not enough */
static int pick_sectors(int need, uint8_t *pick, int erased_only)
{
    int got = 0, sec, pass;
    for (pass = 0; pass < 2 && got < need; pass++) {
        if (pass && erased_only) break;
        for (sec = POOL0; sec < PL_NSEC && got < need; sec++) {
            int b = (int)((blank >> sec) & 1u);
            if ((pass ? !b : b) && sector_free(&IDX, sec, -1)) pick[got++] = (uint8_t)sec;
        }
    }
    return got == need;
}

static void slot_fill(slotinfo_t *si, int need, const uint8_t *pick, int len)
{
    int k;
    si->nsec = (uint8_t)need;
    for (k = 0; k < MAXSEC; k++) si->sec[k] = k < need ? pick[k] : 0;
    si->len = (uint16_t)len;
    si->crc = crc32(blob, (uint32_t)len);
    si->bpm = S.bpm;
    si->pats = (uint8_t)count_pats();
}

int plat_save_slot(int slot)
{
    index_t nx;
    int len, need, k;
    uint8_t pick[MAXSEC];
    bg_cancel();
    nx = IDX;
    len = store_song_encode(blob, BLOB_MAX);
    if (len < 0 || slot < 0 || slot >= NSLOT) return -1;
    need = (len + (int)SEC - 1) / (int)SEC;
    /* free sectors: in no slot, and not the old copy of this one either (it stays until the commit) */
    if (!pick_sectors(need, pick, 0)) {            /* full: the autosave gives its room to a library save */
        if (slot != 0 && IDX.slot[0].nsec) {
            index_t drop = IDX;
            drop.slot[0].nsec = 0;
            if (index_commit(&drop) == 0) return plat_save_slot(slot);
        }
        return -2;
    }
    for (k = 0; k < need; k++) {
        uint32_t n = (uint32_t)(len - k * (int)SEC);
        if (n > SEC) n = SEC;
        if (!((blank >> pick[k]) & 1u) && plat_flash_erase(pick[k])) return -3;
        blank &= ~(1u << pick[k]);
        if (plat_flash_prog(pick[k], 0, blob + k * SEC, n)) return -4;
    }
    slot_fill(&nx.slot[slot], need, pick, len);
    if (slot != 0) nx.slot[0] = nx.slot[slot];    /* the autosave is this song too: power-on brings back what was saved */
    return index_commit(&nx);
}

/* the autosave becomes library slot n (the same sectors, only the index changes): after loading a song, so the
 * next power-on opens it and not the one before */
int store_autosave_is(int slot)
{
    index_t nx = IDX;
    if (slot <= 0 || slot >= NSLOT || !IDX.slot[slot].nsec) return -1;
    if (!pl_memcmp(&IDX.slot[0], &IDX.slot[slot], sizeof IDX.slot[0])) return 0;
    bg_cancel();
    nx.slot[0] = nx.slot[slot];
    return index_commit(&nx);
}

/* ------------------------------------------------------------ the background autosave */

static struct {
    int on, result, need, len, isec, islot;
    uint32_t at;                         /* bytes written: the song, then the index body, then its header */
    uint8_t pick[MAXSEC];
    index_t nx;
    uint8_t rec[IREC];
} BG;

static int xfer_hold PL_POOL;                  /* the viewer page fills the blob: no autosave meanwhile */

static void bg_cancel(void)
{
    if (!BG.on) return;
    BG.on = 0;
    BG.result = -9;                      /* the sectors it touched stay as they are: free, not erased */
    if (BG.at > (uint32_t)BG.len && BG.isec == idx_copy && idx_next <= BG.islot)
        idx_next = BG.islot + 1;         /* its index record was begun: the next one goes after it */
}

/* start an autosave that needs no erase: 0 started, 1 not possible now (no erased room), <0 error */
int store_bg_start(void)
{
    int len, need, sec, slot;
    if (BG.on) return 0;
    if (xfer_hold) return 1;                     /* (the viewer page is filling the blob) */
    len = store_song_encode(blob, BLOB_MAX);
    if (len < 0) return -1;
    need = (len + (int)SEC - 1) / (int)SEC;
    if (!pick_sectors(need, BG.pick, 1)) return 1;
    if (index_place(0, &sec, &slot)) return 1;
    BG.need = need;
    BG.len = len;
    BG.isec = sec;
    BG.islot = slot;
    BG.nx = IDX;
    slot_fill(&BG.nx.slot[0], need, BG.pick, len);
    index_record(BG.rec, &BG.nx);
    BG.at = 0;
    BG.result = 1;
    BG.on = 1;
    return 0;
}

/* 32 bytes: 1 still running, 0 done, <0 failed (or cancelled by another save or load) */
int store_bg_step(void)
{
    uint32_t total = (uint32_t)BG.len, body = sizeof(index_t), sec_off, n;
    int sec, rc;
    const uint8_t *src;
    if (!BG.on) return BG.result;
    if (BG.at < total) {                                   /* the song, sector by sector */
        sec = BG.pick[BG.at / SEC];
        sec_off = BG.at % SEC;
        n = total - BG.at;
        src = blob + BG.at;
    } else if (BG.at < total + body) {                     /* the index record's body */
        sec = BG.isec;
        sec_off = BG.islot * IREC + sizeof(rec_t) + (BG.at - total);
        n = total + body - BG.at;
        src = BG.rec + sizeof(rec_t) + (BG.at - total);
    } else {                                               /* and its header: the commit */
        sec = BG.isec;
        sec_off = BG.islot * IREC;
        n = sizeof(rec_t);
        src = BG.rec;
    }
    if (n > 32u - (sec_off & 31u)) n = 32u - (sec_off & 31u);   /* 32 bytes: one short write between two renders */
    if (n > SEC - sec_off) n = SEC - sec_off;
    blank &= ~(1u << sec);
    rc = plat_flash_prog_rt(sec, sec_off, src, n);
    if (rc == 1) return 1;                                 /* not now: the next frame */
    if (rc) { BG.on = 0; BG.result = -4; return BG.result; }
    if (BG.at >= total + body) {
        index_done(&BG.nx, BG.isec, BG.islot);
        BG.on = 0;
        BG.result = 0;
        return 0;
    }
    BG.at += n;
    return 1;
}

int store_bg_busy(void) { return BG.on; }

/* the viewer page's WAV export (2.0.2): the song as a save has it, in the blob, read out in pieces. An autosave
 * on its way already holds it there (the song of a moment ago); its length, else <0 */
int store_snap(void) { return BG.on ? BG.len : store_song_encode(blob, BLOB_MAX); }
const uint8_t *store_snap_bytes(void) { return blob; }

/* songs to and from the viewer page (2.0.2): a library slot as it lies in flash (0: empty, <0 unreadable), the
 * user sounds and settings, and the blob to write into (an upload: no autosave meanwhile) */
static int read_slot(int slot);
int store_slot_raw(int slot)
{
    int rc;
    if (slot <= 0 || slot >= NSLOT) return -1;
    if (!IDX.slot[slot].nsec) return 0;
    bg_cancel();
    rc = read_slot(slot);
    return rc ? -1 : (int)IDX.slot[slot].len;
}
int store_user_raw(void) { bg_cancel(); return store_user_encode(blob, (int)(SEC - sizeof(rec_t))); }
uint8_t *store_upload(void) { bg_cancel(); xfer_hold = 1; return blob; }
void store_upload_end(void) { xfer_hold = 0; }
int store_blob_max(void) { return BLOB_MAX; }

/* while stopped and quiet: erase one sector the next background autosave can use; 1 erased one, 0 all set */
int store_prep_step(void)
{
    int sec, other = idx_copy == 0 ? 1 : 0;
    if (BG.on) return 0;
    if (idx_copy >= 0 && !((blank >> other) & 1u)) sec = other;   /* the next index sector (the newest is in idx_copy) */
    else if (usr_copy >= 0 && !((blank >> (usr_copy == 2 ? 3 : 2)) & 1u)) sec = usr_copy == 2 ? 3 : 2;   /* the next settings record (2.2) */
    else {
        for (sec = POOL0; sec < PL_NSEC; sec++)
            if (!((blank >> sec) & 1u) && sector_free(&IDX, sec, -1)) break;
        if (sec >= PL_NSEC) return 0;
    }
    if (plat_flash_erase(sec)) return 0;
    blank |= 1u << sec;
    return 1;
}

static int read_slot(int slot)
{
    const slotinfo_t *si = &IDX.slot[slot];
    int k;
    if (slot < 0 || slot >= NSLOT || !si->nsec || si->len > BLOB_MAX) return -1;
    for (k = 0; k < si->nsec; k++) {
        uint32_t n = si->len - (uint32_t)k * SEC;
        if (n > SEC) n = SEC;
        if (plat_flash_read(si->sec[k], 0, blob + k * SEC, n)) return -2;
    }
    if (crc32(blob, si->len) != si->crc) return -3;
    return 0;
}

int plat_load_slot(int slot)
{
    int rc;
    bg_cancel();
    rc = read_slot(slot);
    if (rc) return rc;
    return store_song_decode(blob, IDX.slot[slot].len);
}

int plat_delete_slot(int slot)
{
    index_t nx = IDX;
    if (slot < 0 || slot >= NSLOT || !IDX.slot[slot].nsec) return -1;
    pl_memset(&nx.slot[slot], 0, sizeof nx.slot[slot]);
    return index_commit(&nx);
}

int plat_slot_info(int slot, int *bpm, int *pats)
{
    if (slot < 0 || slot >= NSLOT || !IDX.slot[slot].nsec) return 0;
    *bpm = IDX.slot[slot].bpm;
    *pats = IDX.slot[slot].pats;
    return 1;
}

int plat_save_user(void)
{
    int len, to = usr_copy == 2 ? 3 : 2;
    uint32_t crc;
    bg_cancel();
    len = store_user_encode(blob, (int)(SEC - sizeof(rec_t)));
    if (len < 0) return -1;
    crc = crc32(blob, (uint32_t)len);
    if (usr_copy >= 0 && crc == usr_crc && (uint32_t)len == usr_len) return 0;   /* unchanged (2.2): no erase, no click */
    if (write_record(to, USR_MAGIC, usr_seq + 1u, blob, (uint32_t)len)) return -2;
    usr_seq++;
    usr_copy = to;
    usr_crc = crc;
    usr_len = (uint32_t)len;
    return 0;
}

/* boot: the index, the settings and user sounds, and the last session's song (0: none) */
int store_boot(void)
{
    uint32_t sa = 0, sb = 0, n;
    int oka, okb, sec;
    index_load();
    for (sec = POOL0; sec < PL_NSEC; sec++) {      /* which free sectors are erased already */
        static uint8_t r[256];
        uint32_t off;
        if (!sector_free(&IDX, sec, -1)) continue;
        for (off = 0; off < SEC; off += sizeof r)
            if (plat_flash_read(sec, off, r, sizeof r) || !is_blank(r, sizeof r)) break;
        if (off >= SEC) blank |= 1u << sec;
    }
    oka = read_record(2, USR_MAGIC, &sa, blob, SEC, &n) == 0;
    okb = read_record(3, USR_MAGIC, &sb, blob + SEC, SEC, &n) == 0;
    if (oka && (!okb || newer(sa, sb))) {
        uint32_t m;
        read_record(2, USR_MAGIC, &sa, blob, SEC, &m);
        usr_crc = crc32(blob, m); usr_len = m;
        store_user_decode(blob, (int)m);
        usr_seq = sa; usr_copy = 2;
    } else if (okb) {
        uint32_t m;
        read_record(3, USR_MAGIC, &sb, blob, SEC, &m);
        usr_crc = crc32(blob, m); usr_len = m;
        store_user_decode(blob, (int)m);
        usr_seq = sb; usr_copy = 3;
    }
    if (IDX.slot[0].nsec && plat_load_slot(0) == 0) return 1;
    return 0;
}
