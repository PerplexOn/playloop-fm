/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the randomizer. One weight per 16th note (9 = always, 0 = never); each style has a
 * few variants per channel, its own kit (four sound slots per channel, each a short list of
 * factory sounds) and a sound shape (tune, decay and tone ranges). Transcribed from main.lua.
 * 1.1: ratchets per style, the CLICKS style (hard edits, blips that leap an octave), kick tails that fit
 * the gap to the next kick (hip hop, trap, clicks). */
#include "pl_app.h"
#include "pl_port.h"

typedef struct {
    const char *name;
    const char *w[NTRK];                 /* 0: euclidean */
    const char *alt[NTRK][2];
    int8_t snd[NTRK][3];                 /* 1-based slots, 0 ends */
    float ohat, fill, chance, burst, vary, poly;
    int8_t burst_pitch, burst_hats_only, wide, kbend, walk, jitter, bend, swing;
    int8_t short_lo, short_hi;
    int8_t lvl[NTRK];
    int8_t lens[NTRK][4];                /* 0 ends */
    const char *kit[NTRK][4][3];
    int8_t tune[NTRK][2], dec[NTRK][2], tone[2];
    /* 1.1 */
    float rat_p;                         /* ratchets: chance per note */
    int8_t rat_n[4], rat_on[NTRK];       /* hit counts to pick from (0 ends), which tracks */
    float cut, kfit;                     /* hard edits: chance; kick tails: fraction of the gap */
    int8_t octave;                       /* perc blips leap up an octave */
} style_t;

#define NOFILL 0.0f
static const style_t STYLES[] = {
    {"four",
     {"9001900090019012", "0000900101009002", "1181118111811183", "0203013003020231"},
     {{"9000900090009000", "9000900090009302"}, {"0000900000009000", "0000900200009030"},
      {"0090009000900090", "5959595959595959"}, {"0030003000300033", "3000030000300300"}},
     {{1}, {1, 2}, {1}, {1, 2, 3}}, 0.55f, 0.15f, 0, 0, 0.4f, 0,
     3, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {{0}, {0}, {0}, {0}},
     {{{"kick", "punch", "hard kick"}, {"long kick"}, {"click kick"}, {"sub"}},
      {{"clap", "big clap"}, {"snare", "tight"}, {"rim"}, {"snap"}},
      {{"hat", "pedal"}, {"open hat"}, {"shaker"}, {"ride"}},
      {{"cowbell", "clave"}, {"conga"}, {"bell"}, {"blip"}}},
     {{-1, 1}, {0, 2}, {0, 0}, {-2, 2}}, {{-2, 1}, {-2, 1}, {-3, 0}, {-1, 1}}, {0, 3},
     0, {0}, {0}, 0, 0, 0},
    {"break",
     {"9002003401700210", "0000900203009003", "7172717271727273", "0102002020030122"},
     {{"9000000090200000", "9000002000900100"}, {"0000900000009000", "0000900200009020"},
      {"9090909090909090", "7777777777777777"}, {"0000300000030020", 0}},
     {{1, 2}, {1, 2}, {1}, {1, 2, 3}}, 0.2f, 0.5f, 0.3f, 0, 0.4f, 0,
     3, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {{0}, {0}, {0}, {0}},
     {{{"punch", "kick"}, {"tom"}, {"click kick"}, {"low tom"}},
      {{"crisp", "snare", "tight"}, {"rim"}, {"snap"}, {"brush"}},
      {{"hat", "dust hat"}, {"open hat"}, {"ride"}, {"tick"}},
      {{"conga", "bongo"}, {"clave"}, {"timbale"}, {"wood"}}},
     {{0, 2}, {0, 3}, {0, 1}, {-2, 3}}, {{-3, 0}, {-1, 2}, {-2, 1}, {-1, 1}}, {1, 4},
     0.06f, {2}, {0, 1, 1, 0}, 0, 0, 0},
    {"euclid",
     {0, 0, 0, 0}, {{0}},
     {{0}, {0}, {0}, {0}}, 0.15f, 0.1f, 0, 0, 0.4f, 0,
     3, 0, 1, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {{0}, {0}, {0}, {0}},
     {{{"tom", "kick"}, {"low tom"}, {"boom"}, {"sub"}},
      {{"rim", "snap"}, {"clap"}, {"brush"}, {"crisp"}},
      {{"shaker", "tambo"}, {"tick"}, {"pedal"}, {"hat"}},
      {{"conga", "bongo"}, {"clave", "wood"}, {"bell"}, {"timbale"}}},
     {{-2, 2}, {-1, 2}, {-2, 2}, {-3, 3}}, {{-1, 2}, {-2, 1}, {-2, 2}, {-1, 3}}, {-3, 1},
     0, {0}, {0}, 0, 0, 0},
    {"electro",
     {"9000009000900030", "0000900000009000", "9595959595959595", "0030000300300030"},
     {{"9000000090009000", "9000009000009000"}, {"0000900000009002", 0},
      {"9090909090909090", "9393939393939393"}, {"0300030003000300", 0}},
     {{1, 2}, {1, 2}, {1}, {1, 2, 3}}, 0.1f, NOFILL, 0, 0, 0.4f, 0.4f,
     3, 0, 0, 1, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {{0}, {0}, {0}, {12, 6}},
     {{{"fm kick", "zap kick"}, {"kick"}, {"click kick"}, {"sub"}},
      {{"snare", "crisp"}, {"clap"}, {"noise hit"}, {"snap"}},
      {{"fm hat", "hat"}, {"open hat"}, {"metal"}, {"tick"}},
      {{"blip", "zap"}, {"cowbell"}, {"laser"}, {"clave"}}},
     {{-2, 1}, {0, 2}, {0, 2}, {-3, 3}}, {{0, 3}, {-2, 0}, {-3, 0}, {-1, 2}}, {2, 6},
     0, {0}, {0}, 0, 0, 0},
    {"hip hop",
     {"9020000909000002", "0000900000009020", "9292929292929292", "0000000200000030"},
     {{"9000000090090000", "9000002090000020"}, {"0000900000009000", "0000900200009000"},
      {"9090909090909090", "9090909090909290"}, {"0000002000000200", 0}},
     {{1, 2}, {1, 2}, {1}, {1, 2}}, 0.1f, 0.2f, 0, 0, 0.4f, 0,
     3, 0, 0, 0, 0, 0, 0, 3, 0, 0, {0, -1, -2, 0}, {{0}, {0}, {0}, {0}},
     {{{"boom", "long kick", "kick"}, {"sub"}, {"punch"}, {"grit kick"}},
      {{"lofi", "dirty", "snare"}, {"clap"}, {"rim"}, {"brush"}},
      {{"dust hat", "hat"}, {"open hat"}, {"shaker"}, {"pedal"}},
      {{"bell", "conga"}, {"wood"}, {"rise"}, {"bongo"}}},
     {{-3, 0}, {-2, 0}, {-1, 0}, {-3, 2}}, {{-3, 0}, {0, 2}, {-2, 0}, {0, 2}}, {-6, -2},
     0, {0}, {0}, 0, 0.9f, 0},                   /* kick tails end before the next kick */
    {"glitch",
     {"9000300090020300", "0000900030009040", "3060306036063060", "0302003020300203"},
     {{"9000000300900003", 0}, {"0000900000309000", 0}, {"6060606060606060", 0}, {"3003003003003000", 0}},
     {{1, 3}, {1, 2}, {1, 3}, {1, 2, 3}}, 0.15f, NOFILL, 0.5f, 0.16f, 0.5f, 0.6f,
     3, 0, 1, 0, 0, 0, 1, 0, 1, 4, {0, 0, 0, 0}, {{0}, {16, 12}, {12, 14, 15}, {5, 7, 9, 11}},
     {{{"grit kick", "click kick"}, {"zap kick"}, {"fm kick"}, {"hard kick"}},
      {{"noise hit", "snap"}, {"lofi"}, {"dirty"}, {"trap snare"}},
      {{"tick", "air hat"}, {"metal"}, {"fm hat"}, {"dust hat"}},
      {{"glitch", "laser"}, {"blip"}, {"zap"}, {"rise"}}},
     {{-4, 4}, {-4, 4}, {-6, 6}, {-8, 8}}, {{-4, 2}, {-4, 2}, {-4, 4}, {-3, 3}}, {-2, 6},
     0.14f, {2, 3, 4, 6}, {0, 1, 1, 1}, 0, 0, 0},
    {"idm",
     {"9000300090030020", "0000900020009003", "7373737373737373", "0302020302030202"},
     {{"9000002000300020", 0}, {"0000900000020090", 0}, {"7070737070707373", 0}, {"0230020302030020", 0}},
     {{1, 2}, {1, 2}, {1, 2, 3}, {1, 2, 4}}, 0.15f, NOFILL, 0.5f, 0, 0.5f, 0.7f,
     3, 0, 1, 0, 1, 2, 0, 0, 3, 6, {0, 0, 0, 0}, {{0}, {16, 12}, {11, 13, 15}, {7, 9, 10, 13}},
     {{{"fm kick", "kick"}, {"click kick"}, {"tom"}, {"sub"}},
      {{"rim", "crisp"}, {"snap"}, {"brush"}, {"noise hit"}},
      {{"tick", "fm hat"}, {"pedal"}, {"metal"}, {"air hat"}},
      {{"bell", "blip"}, {"wood"}, {"clave"}, {"glitch"}}},
     {{-2, 2}, {-2, 3}, {-3, 3}, {-5, 5}}, {{-2, 1}, {-3, 1}, {-3, 2}, {-1, 3}}, {-1, 4},
     0.1f, {3, 4, 6}, {0, 1, 1, 1}, 0, 0, 0},
    {"trap",
     {"9000000000900000", "0000000090000000", "9592959295929592", "0000300000000300"},
     {{"9000000090000020", "9000002000900000"}, {"0000000090000002", 0},
      {"9090909090909990", "9292929299929292"}, {"0000000000300000", 0}},
     {{1}, {1, 2}, {1}, {1, 2}}, 0.05f, 0.25f, 0, 0, 0.4f, 0,
     0, 1, 0, 1, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {{0}, {0}, {0}, {0}},
     {{{"sub", "boom"}, {"long kick"}, {"punch"}, {"kick"}},
      {{"trap snare", "big clap"}, {"clap"}, {"snap"}, {"rim"}},
      {{"hat", "tick"}, {"open hat"}, {"pedal"}, {"shaker"}},
      {{"bell", "rise"}, {"blip"}, {"wood"}, {"cowbell"}}},
     {{-4, -1}, {0, 2}, {0, 3}, {-2, 2}}, {{-1, 2}, {-1, 1}, {-3, -1}, {0, 2}}, {-2, 2},
     0.22f, {2, 2, 3, 4}, {0, 0, 1, 0}, 0, 1.4f, 0},   /* hat rolls; the 808 sings up to the next kick */
    {"clicks",                                       /* 1.1, clicks & cuts: sharp artifacts, hard edits */
     {"9000003090000020", "0000900200309002", "9393939393939393", "0302030020302003"},
     {{"9000000090000000", "9000020090002000"}, {"0020900000209030", "0300000903000090"},
      {"3939393939393939", "9333933393339333"}, {"3000302003000302", "0030300300303000"}},
     {{1, 2}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}}, 0, NOFILL, 0.4f, 0, 0.4f, 0.5f,
     3, 0, 1, 0, 0, 1, 0, 0, 1, 2, {0, 0, 0, 0}, {{0}, {16, 15}, {12, 15, 16}, {7, 9, 11, 13}},
     {{{"click kick", "kick"}, {"fm kick"}, {"zap kick"}, {"punch"}},
      {{"noise hit", "snap"}, {"rim"}, {"tight"}, {"lofi"}},
      {{"tick", "air hat"}, {"fm hat"}, {"dust hat"}, {"metal"}},
      {{"blip", "glitch"}, {"clave", "wood"}, {"zap"}, {"bell"}}},
     {{-1, 3}, {0, 6}, {0, 8}, {0, 12}}, {{-5, -2}, {-6, -3}, {-6, -2}, {-5, -1}}, {3, 8},
     0.2f, {2, 3, 4, 6}, {1, 1, 1, 1}, 0.8f, 0.5f, 1},
};
const int NSTYLES = (int)(sizeof STYLES / sizeof STYLES[0]);
const char *style_name(int i) { return STYLES[i < 0 ? 0 : i >= NSTYLES ? NSTYLES - 1 : i].name; }

static const int8_t SCALE[8] = {0, 3, 5, 7, 10, 12, -2, -5};      /* minor pentatonic */
static const int8_t LADDER[8] = {-5, -2, 0, 3, 5, 7, 10, 12};    /* the same notes in order */

static int rnd(int lo, int hi) { return pl_rng_range(&RNG, lo, hi); }
static float rndf(void) { return pl_rng_unit(&RNG); }

static int count8(const int8_t *a, int cap)
{
    int n = 0;
    while (n < cap && a[n]) n++;
    return n;
}

/* hard edits: the same holes in every track of a roll, made once per roll of everything */
static int8_t cut_at[2], cut_len[2], ncuts = -1;
void rnd_new_cuts(void) { ncuts = -1; }

static void euclid_plan(int role, int d, int *hits, int *rot)      /* role 0..3 */
{
    if (role == 0) { *hits = 2 + d / 2; *rot = 0; }
    else if (role == 1) { *hits = 1 + d / 3; *rot = 4; }
    else if (role == 2) { *hits = 4 + d; *rot = rnd(0, 1) * 2; }
    else { *hits = 1 + d / 2; *rot = rnd(0, STEPS - 1); }
}

void rnd_track(int i)
{
    track_t *tr = &S.pat[Q.cur_slot].t[i];
    const style_t *st = &STYLES[SET.rnd_style % NSTYLES];
    step_t base = step_default(i);
    int dens = SET.rnd_density, lvl = st->lvl[i], len = STEPS, use_euclid, hits = 0, rot = 0;
    int nlens = count8(st->lens[i], 4), nsnd = count8(st->snd[i], 3), snd_choice = 0, perc_sound, pitch = 0;
    int degree = rnd(2, 6) - 1, s;                 /* 0-based into LADDER */
    const char *wstr = st->w[i];

    if (nlens && rndf() < st->poly) len = st->lens[i][rnd(0, nlens - 1)];   /* polymeter: hats, perc */
    use_euclid = !st->w[0] || (len != STEPS && i >= 2);
    if (!st->w[0]) {
        euclid_plan(i, dens, &hits, &rot);
    } else if (use_euclid) {
        float f = (i == 2) ? (0.3f + dens * 0.05f) : (0.18f + dens * 0.03f);
        hits = pl_clampi((int)(len * f + 0.5f), 2, len - 1);
        rot = rnd(0, len - 1);
    }
    if (wstr && st->alt[i][0] && rndf() < 0.6f) {
        int na = st->alt[i][1] ? 2 : 1;
        wstr = st->alt[i][rnd(0, na - 1)];
    }
    if (nsnd) snd_choice = st->snd[i][rnd(0, nsnd - 1)];
    perc_sound = snd_choice ? snd_choice : rnd(1, 4);

    for (s = 0; s < STEPS; s++) tr->s[s].on = 0;
    s = 1;
    while (s <= len) {
        int w;
        float p;
        if (use_euclid) w = (((s - 1 - rot) % len + len) % len * hits) % len < hits ? 9 : 0;
        else w = wstr[s - 1] - '0';
        p = (w == 9) ? 1.0f : pl_minf(0.95f, (float)w / 10.0f * (float)dens / 4.0f);
        if (rndf() < p) {
            step_t x = base;
            int beat = (s - 1) % 4;
            if (snd_choice) x.snd = (int8_t)(snd_choice - 1);
            if (i == 2) {                                  /* hi-hat accents */
                int accent = beat == 2 ? 1 : (beat == 0 ? 0 : -2);
                x.vol = (int8_t)pl_clampi(base.vol + accent, 1, 8);
                if (x.snd == 0 && beat == 2 && rndf() < st->ohat) x.snd = 1;
                if (st->wide) x.pan = (int8_t)rnd(-2, 2);
            } else if (w <= 3) {                           /* ghost note */
                x.vol = (int8_t)pl_clampi(base.vol - rnd(2, 3), 1, 8);
            }
            if (i == 3) {                                  /* melodic percussion */
                if (st->walk) {
                    degree = pl_clampi(degree + rnd(-2, 2), 0, 7);
                    pitch = LADDER[degree];
                } else if (rndf() < 0.5f) {
                    pitch = SCALE[rnd(0, 7)];
                    if (st->octave && rndf() < 0.4f) pitch += 12;   /* blips leap up */
                }
                x.pit = (int8_t)pitch;
                x.snd = (int8_t)(perc_sound - 1);
                if (st->bend) x.bnd = (int8_t)rnd(-6, 6);
                if (st->wide) x.pan = (int8_t)rnd(-3, 3);
            }
            if (i == 0 && st->kbend && rndf() < 0.35f) x.bnd = (int8_t)rnd(1, 3);   /* 808 slide down */
            if (st->swing && s % 2 == 0) x.dly = st->swing;                        /* late off-16ths */
            if (st->jitter && i >= 2 && rndf() < 0.3f) x.dly = (int8_t)rnd(0, st->jitter);
            if (st->short_lo && i >= 1) x.len = (int8_t)rnd(st->short_lo, st->short_hi);
            if (w <= 2 && rndf() < st->vary) {             /* only every 2nd loop */
                x.met = 2; x.mph = 1;
            } else if (st->chance > 0.0f && w <= 4 && rndf() < st->chance) {
                static const int8_t CH3[3] = {30, 50, 70};
                x.prob = CH3[rnd(0, 2)];
            }
            if (lvl) x.vol = (int8_t)pl_clampi(x.vol + lvl, 1, 8);
            if (st->rat_p > 0.0f && st->rat_on[i] && s > 1 && rndf() < st->rat_p * (i == 0 ? 0.4f : 1.0f))
                x.rat = st->rat_n[rnd(0, count8(st->rat_n, 4) - 1)];   /* ratchets, never on the one */
            x.on = 1;
            tr->s[s - 1] = x;
            if (st->burst > 0.0f && i >= 1 && (i == 2 || !st->burst_hats_only) && rndf() < st->burst) {
                int n = rnd(1, 3), up = st->burst_pitch, k;  /* stutter: glitch rises, trap rolls */
                for (k = 1; k <= n; k++) {
                    step_t b = x;
                    if (s + k > len) break;
                    b.len = 1;
                    b.vol = (int8_t)pl_clampi(x.vol - k, 1, 8);
                    b.pit = (int8_t)pl_clampi(x.pit + k * up, -24, 24);
                    b.dly = 0; b.met = 1; b.mph = 0;
                    tr->s[s + k - 1] = b;
                }
                s += n;
            }
        }
        s++;
    }
    /* a fill in the last beat: the snare (or perc) runs into the next bar */
    if ((i == 1 || i == 3) && st->fill > 0.0f && len == STEPS && rndf() < st->fill * (i == 1 ? 1.0f : 0.5f)) {
        int n = rnd(2, 4), k;
        for (k = 0; k < n; k++) {
            step_t x = base;
            if (snd_choice) x.snd = (int8_t)((k == n - 1) ? 0 : snd_choice - 1);
            x.vol = (int8_t)pl_clampi(base.vol - (n - 1 - k) + lvl, 2, 8);
            x.len = 2;
            x.on = 1;
            tr->s[STEPS - n + k] = x;
        }
    }
    /* hard edits: the same holes in every track, the note before each one chopped short */
    if (st->cut > 0.0f) {
        int c;
        if (ncuts < 0) {
            ncuts = 0;
            if (rndf() < st->cut) {
                int n = rnd(1, 2);
                for (c = 0; c < n; c++) { cut_at[c] = (int8_t)rnd(3, 14); cut_len[c] = (int8_t)rnd(2, 4); }
                ncuts = (int8_t)n;
            }
        }
        for (c = 0; c < ncuts; c++) {
            int a = cut_at[c], b = pl_mini(len, a + cut_len[c] - 1), k;
            for (k = a; k <= b; k++) tr->s[k - 1].on = 0;
            for (k = a - 1; k >= 1; k--)
                if (tr->s[k - 1].on) {
                    step_t *x = &tr->s[k - 1];
                    x->len = 1; x->met = 1; x->mph = 0; x->prob = 100;
                    break;
                }
        }
    }
    tr->len = (uint8_t)len;
    /* kick tails fit the gap: each kick dies away (-60 dB) about when the next one comes */
    if (i == 0 && st->kfit > 0.0f) {
        int hit[STEPS], nh = 0, h;
        float step_sec = 15.0f / (float)S.bpm;
        for (s = 0; s < len; s++) if (tr->s[s].on) hit[nh++] = s;
        for (h = 0; h < nh; h++) {
            step_t *x = &tr->s[hit[h]];
            int gap = h < nh - 1 ? hit[h + 1] - hit[h] : hit[0] + len - hit[h];
            float d = KIT(0, x->snd & 3).p[3] * pl_powf(1.2f, (float)SHAPE(0, x->snd & 3).dec);
            float want = (float)gap * step_sec * st->kfit;
            if (d > want)
                x->len = (int8_t)pl_clampi(6 + (int)pl_floorf(pl_log2f(want / d) / pl_log2f(1.3f) + 0.5f), 1, 6);
        }
    }
}

static int find_factory(const char *name)
{
    int n;
    for (n = 0; n < LAB_NF; n++)
        if (pl_streq(LAB_F[n].name, name)) return n;
    return -1;
}

static const int8_t KIT_TO[NTRK][4] = {{2, 3, 0, 1}, {1, 0, 3, 2}, {1, 3, 0, 0}, {2, 3, 0, 1}};

void rnd_kit(int only)                     /* a style's kit: each channel's four slots */
{
    const style_t *st = &STYLES[SET.rnd_style % NSTYLES];
    int i, slot;
    for (i = 0; i < NTRK; i++) {
        if (only >= 0 && only != i) continue;
        for (slot = 0; slot < 4; slot++) {
            const char *const *pal = st->kit[i][slot];
            int np = pal[2] ? 3 : pal[1] ? 2 : 1, n = find_factory(pal[rnd(0, np - 1)]);
            shape_t *sh = &SHAPE(i, slot);
            if (n >= 0) KIT(i, slot) = lab_factory(n);
            sh->tune = (int8_t)rnd(st->tune[i][0], st->tune[i][1]);
            sh->dec = (int8_t)rnd(st->dec[i][0], st->dec[i][1]);
            sh->tone = (int8_t)rnd(st->tone[0], st->tone[1]);
            sh->to = KIT_TO[i][slot];
        }
    }
    S.kown[Q.cur_slot] = 1;
    kit_send_slot(Q.cur_slot);
}
