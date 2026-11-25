/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: songs, user sounds and settings in flash.
 * The platform gives PL_NSEC 4 KiB sectors (on the FM-1: felucca-bsp's XDATA areas, a firmware's
 * own data, so Felucca's projects and presets stay untouched). Layout:
 *   0, 1   the index, A/B: which sectors hold which song (17 slots: 0 = the autosave, 1..16 the
 *          library), each with its length and CRC; the copy with the newest sequence number wins
 *   2, 3   settings and user sounds, A/B, the same way
 *   4..    the pool: a song takes 1..3 sectors
 * A save writes the song into free sectors (never the ones its old copy holds), then the index into
 * the other copy: a power cut at any point leaves the previous state in charge. */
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

static index_t IDX;
static int idx_copy = -1;                /* the sector the current index lives in */
static uint32_t usr_seq;
static int usr_copy = -1;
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
    s[n] = 0;
}

static int rat_index(int r) { int k; for (k = 0; k < 5; k++) if (RATCHETS[k] == r) return k; return 0; }

static int step_pack(const step_t *s, uint8_t *o)   /* 38 bits in 5 bytes, 1.1: the ratchet in a 6th */
{
    uint32_t lo = 0, hi = 0;
    lo |= (uint32_t)(pl_clampi(s->vol, 1, 8) - 1);
    lo |= (uint32_t)(pl_clampi(s->len, 1, 12) - 1) << 3;
    lo |= (uint32_t)(pl_clampi(s->pit, -24, 24) + 24) << 7;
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
    s->pit = (int8_t)pl_clampi((int)((lo >> 7) & 63u) - 24, -24, 24);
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
static const sound_t *snd_tab[MAXSND];
static int8_t kit_of[SLOTS];

static int factory_of(const sound_t *v)
{
    int n, k;
    for (n = 0; n < LAB_NF; n++) {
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
                for (t = 0; t < ns; t++) if (!pl_memcmp(snd_tab[t], v, sizeof *v)) break;
                if (t == ns) { if (ns == MAXSND) return -1; snd_tab[ns++] = v; }
            }
    w8(&w, ns);
    for (k = 0; k < ns; k++) {
        int f = factory_of(snd_tab[k]);
        if (f >= 0) { w8(&w, 1); w8(&w, f); continue; }
        w8(&w, 0);
        wname(&w, snd_tab[k]->name);
        for (i = 0; i < ENG_NPARAM; i++) wf(&w, snd_tab[k]->p[i]);
    }
    w8(&w, nk);
    for (k = 0; k < nk; k++)
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < 4; s++) {
                const sound_t *v = &S.kit[kits[k]][i][s];
                const shape_t *sh = &S.shape[kits[k]][i][s];
                int t;
                for (t = 0; t < ns; t++) if (!pl_memcmp(snd_tab[t], v, sizeof *v)) break;
                w8(&w, t);
                w8(&w, (uint8_t)sh->tune); w8(&w, (uint8_t)sh->dec); w8(&w, (uint8_t)sh->tone); w8(&w, sh->to);
            }
    for (n = 0; n < SLOTS; n++) w8(&w, kit_of[n] < 0 ? 255 : kit_of[n]);
    w16(&w, used);
    for (n = 0; n < SLOTS; n++) if ((used >> n) & 1u) put_steps_fx(&w, &S.pat[n]);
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
        if (p->t[i].div != 1 && p->t[i].div != 2 && p->t[i].div != 4) p->t[i].div = 1;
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
    S.mix.drive = (uint8_t)pl_clampi(r8(&r), 0, 100); S.mix.verb = (uint8_t)pl_clampi(r8(&r), 0, 100);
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
        static uint16_t snd_at[MAXSND];
        int ns = r8(&r), nk, kits_at;
        uint8_t ref[SLOTS];
        for (k = 0; k < ns && !r.bad; k++) {       /* the sound table: where each one starts */
            snd_at[k] = (uint16_t)r.at;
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
                S.kit[n][i / 4][i % 4] = t < ns ? sound_at(buf, len, snd_at[t]) : lab_factory(lab_first(i / 4) + i % 4);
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
    return r.bad ? -1 : 0;
}

int store_user_encode(uint8_t *buf, int cap)
{
    wbuf_t w = {buf, 0, cap, 0};
    uint32_t m = 0;
    int u, k;
    w8(&w, 'P'); w8(&w, 'L'); w8(&w, 'U'); w8(&w, '1');
    w8(&w, SET.palette); w8(&w, SET.invert); w8(&w, SET.leds); w8(&w, SET.sync);
    w8(&w, SET.rnd_style); w8(&w, SET.rnd_density); w8(&w, SET.lib_open); w8(&w, SET.usb_only);
    for (u = 0; u < NUSER; u++) if (user_used[u]) m |= 1u << u;
    w32(&w, m);
    for (u = 0; u < NUSER; u++) {
        if (!user_used[u]) continue;
        wname(&w, USER[u].name);
        for (k = 0; k < ENG_NPARAM; k++) wf(&w, USER[u].p[k]);
    }
    return w.bad ? -1 : w.n;
}

int store_user_decode(const uint8_t *buf, int len)
{
    rbuf_t r = {buf, len, 0, 0};
    uint32_t m;
    int u, k;
    if (len < 16 || buf[0] != 'P' || buf[1] != 'L' || buf[2] != 'U' || buf[3] != '1') return -1;
    r.at = 4;
    SET.palette = (uint8_t)(r8(&r) % 6); SET.invert = (uint8_t)(r8(&r) & 1); SET.leds = (uint8_t)pl_clampi(r8(&r), 0, 2);
    SET.sync = (uint8_t)pl_clampi(r8(&r), 0, 1);
    SET.rnd_style = (uint8_t)pl_clampi(r8(&r), 0, NSTYLES - 1);
    SET.rnd_density = (uint8_t)pl_clampi(r8(&r), 1, 8);
    SET.lib_open = (uint8_t)pl_clampi(r8(&r), 0, SLOTS);
    SET.usb_only = (uint8_t)(r8(&r) & 1u);  /* (was a spare 0: older saves play on both) */
    m = r32(&r);
    for (u = 0; u < NUSER; u++) {
        user_used[u] = 0;
        if (!((m >> u) & 1u)) continue;
        rname(&r, USER[u].name);
        for (k = 0; k < ENG_NPARAM; k++) USER[u].p[k] = rf(&r);
        if (r.bad) break;
        user_used[u] = 1;
    }
    return r.bad ? -1 : 0;
}

/* ------------------------------------------------------------ the sectors */

static int write_record(int sector, uint32_t magic, uint32_t seq, const uint8_t *data, uint32_t n)
{
    rec_t h;
    if (n > SEC - sizeof h) return -1;
    if (plat_flash_erase(sector)) return -2;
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

static void index_load(void)
{
    index_t a;
    uint32_t sa = 0, sb = 0, na, nb;
    int oka, okb;
    oka = read_record(0, IDX_MAGIC, &sa, (uint8_t *)&a, sizeof a, &na) == 0 && na == sizeof a;
    okb = read_record(1, IDX_MAGIC, &sb, (uint8_t *)&IDX, sizeof IDX, &nb) == 0 && nb == sizeof IDX;
    if (oka && (!okb || newer(sa, sb))) { IDX = a; idx_copy = 0; }
    else if (okb) idx_copy = 1;
    else { pl_memset(&IDX, 0, sizeof IDX); IDX.magic = IDX_MAGIC; idx_copy = -1; }
}

static int index_commit(index_t *nx)
{
    int to = idx_copy == 0 ? 1 : 0, rc;
    nx->magic = IDX_MAGIC;
    nx->seq = IDX.seq + 1u;
    nx->crc = 0;
    rc = write_record(to, IDX_MAGIC, nx->seq, (const uint8_t *)nx, sizeof *nx);
    if (rc) return rc;
    IDX = *nx;
    idx_copy = to;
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

int plat_save_slot(int slot)
{
    index_t nx = IDX;
    slotinfo_t *si = &nx.slot[slot];
    int len = store_song_encode(blob, BLOB_MAX), need, got = 0, sec, k;
    uint8_t pick[MAXSEC];
    if (len < 0 || slot < 0 || slot >= NSLOT) return -1;
    need = (len + (int)SEC - 1) / (int)SEC;
    /* free sectors: in no slot, and not the old copy of this one either (it stays until the commit) */
    for (sec = POOL0; sec < PL_NSEC && got < need; sec++)
        if (sector_free(&IDX, sec, -1)) pick[got++] = (uint8_t)sec;
    if (got < need) {                              /* full: the autosave gives its room to a library save */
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
        if (plat_flash_erase(pick[k])) return -3;
        if (plat_flash_prog(pick[k], 0, blob + k * SEC, n)) return -4;
    }
    si->nsec = (uint8_t)need;
    for (k = 0; k < MAXSEC; k++) si->sec[k] = k < need ? pick[k] : 0;
    si->len = (uint16_t)len;
    si->crc = crc32(blob, (uint32_t)len);
    si->bpm = S.bpm;
    si->pats = (uint8_t)count_pats();
    return index_commit(&nx);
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
    int rc = read_slot(slot);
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
    int len = store_user_encode(blob, (int)(SEC - sizeof(rec_t))), to = usr_copy == 2 ? 3 : 2;
    if (len < 0) return -1;
    if (write_record(to, USR_MAGIC, usr_seq + 1u, blob, (uint32_t)len)) return -2;
    usr_seq++;
    usr_copy = to;
    return 0;
}

/* boot: the index, the settings and user sounds, and the last session's song (0: none) */
int store_boot(void)
{
    uint32_t sa = 0, sb = 0, n;
    int oka, okb;
    index_load();
    oka = read_record(2, USR_MAGIC, &sa, blob, SEC, &n) == 0;
    okb = read_record(3, USR_MAGIC, &sb, blob + SEC, SEC, &n) == 0;
    if (oka && (!okb || newer(sa, sb))) {
        uint32_t m;
        read_record(2, USR_MAGIC, &sa, blob, SEC, &m);
        store_user_decode(blob, (int)m);
        usr_seq = sa; usr_copy = 2;
    } else if (okb) {
        uint32_t m;
        read_record(3, USR_MAGIC, &sb, blob, SEC, &m);
        store_user_decode(blob, (int)m);
        usr_seq = sb; usr_copy = 3;
    }
    if (IDX.slot[0].nsec && plat_load_slot(0) == 0) return 1;
    return 0;
}
