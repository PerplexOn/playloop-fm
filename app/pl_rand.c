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
    {"dnb",                                          /* 1.3: two-step, ghost snares, rolls */
     {"9000000002900000", "0000900200009002", "7272727272727272", "0002000300020030"},
     {{"9000000000909000", "9020000000900000"}, {"0000900000009000", "0000900300009030"},
      {"9090909090909090", "7777777777777777"}, {"0000003000000300", 0}},
     {{1, 2}, {1, 2}, {1}, {1, 2}}, 0.15f, 0.4f, 0.2f, 0, 0.4f, 0,
     3, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0, -1, -1}, {{0}, {0}, {0}, {0}},
     {{{"punch", "kick"}, {"click kick"}, {"hard kick"}, {"sub"}},
      {{"crisp", "snare", "tight"}, {"rim"}, {"snap"}, {"noise hit"}},
      {{"hat", "tick"}, {"ride"}, {"shaker"}, {"open hat"}},
      {{"conga", "bongo"}, {"clave"}, {"timbale"}, {"blip"}}},
     {{0, 2}, {1, 4}, {0, 2}, {-2, 3}}, {{-3, 0}, {-2, 1}, {-3, 0}, {-1, 1}}, {2, 5},
     0.12f, {2, 3}, {0, 1, 1, 0}, 0, 0, 0},
    {"dub",                                          /* 1.3: one drop and steppers, air for the echo */
     {"9000000090000000", "0000000090000000", "0030003000300030", "0000020000000200"},
     {{"9000900090009000", "0000000090000000"}, {"0000900000009000", "0000000090000030"},
      {"0090009000900090", "3030303030303030"}, {"0200000002000000", 0}},
     {{1, 2}, {1, 2}, {1, 2}, {1, 2}}, 0.3f, 0.1f, 0.2f, 0, 0.3f, 0,
     3, 0, 1, 0, 0, 0, 0, 2, 0, 0, {0, 0, -1, 0}, {{0}, {0}, {0}, {0}},
     {{{"boom", "long kick"}, {"sub"}, {"kick"}, {"tom"}},
      {{"rim", "snap"}, {"snare"}, {"clap"}, {"brush"}},
      {{"hat", "shaker"}, {"open hat"}, {"tambo"}, {"pedal"}},
      {{"wood", "bell"}, {"conga"}, {"rise"}, {"clave"}}},
     {{-3, 0}, {-1, 2}, {-1, 1}, {-3, 2}}, {{0, 3}, {0, 3}, {-1, 2}, {0, 3}}, {-5, -1},
     0, {0}, {0}, 0, 0, 0},
    {"garage",                                       /* 1.3: two-step, shuffled hats, skipped kicks */
     {"9000000002090000", "0000900030009003", "3939393939393939", "0030000300030000"},
     {{"9000000000900000", "9000002000090000"}, {"0000900000009000", "0000900200009020"},
      {"0090009000900090", "9393939393939393"}, {"0300030000300300", 0}},
     {{1, 2}, {1, 2}, {1, 2}, {1, 2}}, 0.25f, 0.3f, 0.2f, 0, 0.4f, 0,
     3, 0, 0, 0, 0, 0, 0, 5, 0, 0, {0, 0, -1, -1}, {{0}, {0}, {0}, {0}},
     {{{"kick", "punch"}, {"sub"}, {"long kick"}, {"click kick"}},
      {{"clap", "snare"}, {"rim"}, {"snap"}, {"tight"}},
      {{"hat", "shaker"}, {"open hat"}, {"tick"}, {"tambo"}},
      {{"bell", "wood"}, {"conga"}, {"blip"}, {"clave"}}},
     {{-1, 1}, {0, 2}, {0, 2}, {-2, 3}}, {{-2, 1}, {-1, 1}, {-3, 0}, {-1, 1}}, {0, 3},
     0.05f, {2}, {0, 0, 1, 0}, 0, 0, 0},
    {"footwork",                                     /* 1.3: juke, dotted kicks, stuttered claps */
     {"9002009002009020", "0000000090000000", "3030303030303030", "0000300300003003"},
     {{"9009009009000900", "9000090000900900"}, {"0000000090000300", "0000900000009000"},
      {"0303030303030303", "9090909090909090"}, {"0300003000300003", 0}},
     {{1, 2}, {1, 2}, {1}, {1, 2, 3}}, 0.1f, 0.3f, 0.3f, 0, 0.5f, 0.3f,
     3, 0, 0, 0, 0, 2, 0, 0, 0, 0, {0, 0, -1, -1}, {{0}, {0}, {0}, {0}},
     {{{"boom", "sub"}, {"long kick"}, {"kick"}, {"punch"}},
      {{"clap", "big clap"}, {"snap"}, {"trap snare"}, {"rim"}},
      {{"hat", "tick"}, {"pedal"}, {"open hat"}, {"shaker"}},
      {{"rise", "zap"}, {"blip"}, {"wood"}, {"conga"}}},
     {{-3, 0}, {0, 2}, {0, 2}, {-3, 3}}, {{-1, 2}, {-2, 0}, {-3, 0}, {-1, 1}}, {-2, 2},
     0.25f, {2, 3, 4}, {0, 1, 0, 1}, 0, 0.9f, 0},
    {"ambient",                                      /* 1.3, ambient & minimal: sparse, soft, wide */
     {"5000000030000000", "0000000020000000", "2020202020202020", "1001001000100100"},
     {{"5000000000000000", "3000000000300000"}, {"0000000000000000", "0000000030000000"},
      {"0020002000200020", "1111111111111111"}, {"0100100010001000", 0}},
     {{1, 2}, {1, 2}, {1, 2}, {1, 2, 3}}, 0.3f, NOFILL, 0.4f, 0, 0.6f, 0.5f,
     3, 0, 1, 0, 1, 2, 0, 0, 0, 0, {-1, -1, -1, 0}, {{0}, {0}, {12, 14, 15}, {5, 7, 9, 11}},
     {{{"sub", "boom"}, {"tom"}, {"low tom"}, {"long kick"}},
      {{"rim", "brush"}, {"snap"}, {"tight"}, {"noise hit"}},
      {{"tick", "air hat"}, {"shaker"}, {"ride"}, {"pedal"}},
      {{"bell", "blip"}, {"wood"}, {"clave"}, {"rise"}}},
     {{-3, 0}, {-2, 2}, {-2, 2}, {-5, 5}}, {{1, 4}, {0, 3}, {0, 3}, {1, 4}}, {-6, -2},
     0, {0}, {0}, 0, 0, 0},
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

/* ------------------------------------------------------------ evolve
 * A drummer, not a dice: every 1, 2, 4 or 8 bars the pattern gets a few small changes, as a layer over it
 * (the saved notes stay, edits are heard at once). Ghost notes come and go, a kick slips a step, hats
 * ratchet or thin out, accents move; the kick on 1 stays. The changes half carry over and half fade, and
 * now and then it all comes home to the pattern as written; the last bar of a phrase may be a fill. */
enum { EV_NONE, EV_GHOST, EV_DROP, EV_FROM_L, EV_FROM_R, EV_RAT, EV_ACC };

static int ev_has_notes(const track_t *tr, int len)
{
    int s;
    for (s = 0; s < len; s++) if (tr->s[s].on) return 1;
    return 0;
}

/* one change on track i (0 if none fitted) */
static int ev_mutate(const pattern_t *pat, int i)
{
    const track_t *tr = &pat->t[i];
    int len = tr->len ? tr->len : STEPS, tries, s;
    if (!ev_has_notes(tr, len)) return 0;
    for (tries = 0; tries < 6; tries++) {
        int kind = rnd(0, 99);
        s = rnd(0, len - 1);
        if (Q.ev[i][s].op != EV_NONE) continue;
        if (i == 0 && s == 0) continue;                       /* the kick on 1 holds the floor */
        if (tr->s[s].on) {                                    /* a note: thin, ratchet, accent, slip */
            if (i == 0 ? kind < 45 : i == 2 ? kind < 25 : kind < 30) {   /* slip one step (kick, perc) or drop */
                int d = rnd(0, 1) ? 1 : -1, t = (s + d + len) % len;
                if ((i == 0 || i == 3) && !tr->s[t].on && Q.ev[i][t].op == EV_NONE && !(i == 0 && t == 0)) {
                    Q.ev[i][s].op = EV_DROP;
                    Q.ev[i][t].op = d > 0 ? EV_FROM_L : EV_FROM_R;
                    return 1;
                }
                if (i != 0 || rnd(0, 2) == 0) { Q.ev[i][s].op = EV_DROP; return 1; }
            } else if (kind < 70 && (i == 2 || (i == 1 && s >= len - 4) || i == 3)) {
                Q.ev[i][s].op = EV_RAT;                       /* hats roll, a snare flams at the bar's end */
                Q.ev[i][s].arg = (int8_t)(i == 2 && rnd(0, 2) == 0 ? 3 : 2);
                return 1;
            } else {
                Q.ev[i][s].op = EV_ACC;
                Q.ev[i][s].arg = (int8_t)(rnd(0, 1) ? 2 : -2);
                return 1;
            }
        } else {                                              /* a rest: a ghost note */
            int near = tr->s[(s + len - 1) % len].on || tr->s[(s + 1) % len].on;
            if (i == 0 && (s % 2 == 0 || rnd(0, 2))) continue;       /* a ghost kick only off the beat, seldom */
            if (i == 1 && !near && rnd(0, 1)) continue;               /* snare ghosts hug the backbeat */
            Q.ev[i][s].op = EV_GHOST;
            Q.ev[i][s].arg = (int8_t)(i == 0 ? rnd(3, 4) : rnd(2, 3));
            return 1;
        }
    }
    return 0;
}

static const int EV_WEIGHT[NTRK] = {15, 30, 35, 20};          /* K S H P: where changes go */

void ev_bar(uint32_t bar)
{
    const pattern_t *pat = &S.pat[Q.cur_slot];
    int every = 1 << Q.ev_every, phrase = every < 4 ? 4 : every * 2, i, s, n;
    if (!Q.ev_amt) { Q.ev_fill = 0; return; }
    if (Q.ev_slot != Q.cur_slot) { pl_memset(Q.ev, 0, sizeof Q.ev); Q.ev_slot = Q.cur_slot; }
    /* the last bar of a phrase: a fill, the more evolve the likelier */
    Q.ev_fill = (int)(bar % (uint32_t)phrase) == phrase - 1 && Q.ev_amt >= 20 && rnd(1, 100) <= Q.ev_amt;
    if (bar == 0 || bar % (uint32_t)every) return;
    /* home now and then (less, the more evolve); else half the changes carry on */
    if (rnd(1, 100) <= 30 - Q.ev_amt / 5) pl_memset(Q.ev, 0, sizeof Q.ev);
    else
        for (i = 0; i < NTRK; i++)
            for (s = 0; s < STEPS; s++)
                if (Q.ev[i][s].op != EV_NONE && rnd(0, 1)) {
                    int o = Q.ev[i][s].op;
                    Q.ev[i][s].op = EV_NONE;
                    if (o == EV_FROM_L || o == EV_FROM_R) {   /* a slip goes back as a whole */
                        int len = pat->t[i].len ? pat->t[i].len : STEPS, f = (s + (o == EV_FROM_L ? -1 : 1) + len) % len;
                        if (Q.ev[i][f].op == EV_DROP) Q.ev[i][f].op = EV_NONE;
                    }
                }
    n = 1 + Q.ev_amt * 6 / 100;
    while (n-- > 0) {
        int r = rnd(0, 99), t = 0;
        while (t < NTRK - 1 && r >= EV_WEIGHT[t]) { r -= EV_WEIGHT[t]; t++; }
        if (CH[t].mute) continue;
        ev_mutate(pat, t);
    }
    {   /* the die shows a new face */
        int f = Q.ev_face;
        while (f == Q.ev_face) f = rnd(1, 6);
        Q.ev_face = f;
    }
}

/* the note before s on the track (a ghost's model), or 0 */
static const step_t *ev_model(const track_t *tr, int s, int len)
{
    int k;
    for (k = 1; k <= len; k++) { const step_t *m = &tr->s[(s - k + len * 2) % len]; if (m->on) return m; }
    return 0;
}

const step_t *ev_step(int ch, const track_t *tr, int play, int len)
{
    static step_t v;
    const step_t *o = &tr->s[play];
    int op = Q.ev_slot == Q.cur_slot ? Q.ev[ch][play].op : EV_NONE, arg = Q.ev[ch][play].arg;
    if (Q.ev_fill && play >= len - 4 && (ch == 1 || ch == 2)) {   /* a fill: the snare builds, the hats roll */
        const step_t *m = o->on ? o : ev_model(tr, play, len);
        if (!m) return o;
        v = *m;
        v.on = 1; v.prob = 100; v.met = 1;
        if (ch == 1) { v.vol = (int8_t)pl_clampi(3 + (play - (len - 4)) * 2, 1, 8); v.rat = play == len - 1 ? 2 : 1; }
        else if (o->on) v.rat = 2;
        else return o;
        return &v;
    }
    switch (op) {
    case EV_DROP: return 0;
    case EV_GHOST: {
        const step_t *m;
        if (o->on) return o;                                  /* (a note came since) */
        if (!(m = ev_model(tr, play, len))) return o;
        v = *m; v.on = 1; v.vol = (int8_t)arg; v.prob = 100; v.met = 1; v.rat = 1; v.dly = 0;
        return &v;
    }
    case EV_FROM_L: case EV_FROM_R: {
        const step_t *m = &tr->s[(play + (op == EV_FROM_L ? -1 : 1) + len) % len];
        return m->on && !o->on ? m : o;
    }
    case EV_RAT:
        if (!o->on) return o;
        v = *o; v.rat = (int8_t)arg;
        return &v;
    case EV_ACC:
        if (!o->on) return o;
        v = *o; v.vol = (int8_t)pl_clampi(o->vol + arg, 1, 8);
        return &v;
    default:
        return o;
    }
}

int ev_any(void)
{
    int i, s;
    if (!Q.ev_amt || Q.ev_slot != Q.cur_slot) return 0;
    for (i = 0; i < NTRK; i++) for (s = 0; s < STEPS; s++) if (Q.ev[i][s].op != EV_NONE) return 1;
    return 0;
}

static int ev_commit(int dst, int clear)
{
    const pattern_t *src = &S.pat[Q.cur_slot];
    pattern_t *out;
    static step_t nt[STEPS];
    int i, s;
    if (!ev_any()) return 0;
    if (dst != Q.cur_slot) pattern_copy(dst, Q.cur_slot);   /* a new pattern: the notes and the kit, then the variation on top */
    out = &S.pat[dst];
    for (i = 0; i < NTRK; i++) {
        const track_t *tr = &src->t[i];
        int len = tr->len ? tr->len : STEPS, f = Q.ev_fill;
        Q.ev_fill = 0;                                        /* a fill is a moment, not the pattern */
        for (s = 0; s < STEPS; s++) {
            const step_t *e = s < len ? ev_step(i, tr, s, len) : &tr->s[s];
            if (e) nt[s] = *e;
            else { nt[s] = tr->s[s]; nt[s].on = 0; }
        }
        Q.ev_fill = f;
        for (s = 0; s < STEPS; s++) out->t[i].s[s] = nt[s];
    }
    if (clear) pl_memset(Q.ev, 0, sizeof Q.ev);
    return 1;
}

int ev_keep(void) { return ev_commit(Q.cur_slot, 1); }

int ev_save_new(void)                                         /* -1: nothing to keep, -2: no free pattern */
{
    int k, dst = -1;                                          /* the variation if one runs, else the pattern as it is
                                                               * (a roll on the RANDOM page, kept as a new pattern) */
    if (!ev_any() && !pattern_has_notes(Q.cur_slot)) return -1;
    for (k = 1; k < SLOTS; k++) {
        int c = (Q.cur_slot + k) % SLOTS;
        if (!pattern_has_notes(c)) { dst = c; break; }
    }
    if (dst < 0) return -2;
    undo_touch(U_PATTERN, dst, 0);
    if (ev_any()) ev_commit(dst, 0);
    else pattern_copy(dst, Q.cur_slot);
    return dst;
}
