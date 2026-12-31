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
    /* 2.2: the tonal styles, synths only (see "the tonal styles" below; nothing of the drum fields is read) */
    {.name = "melody"}, {.name = "minimal"}, {.name = "drone"},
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

static int find_factory(const char *name)
{
    int n;
    for (n = 0; n < LAB_NF; n++)
        if (pl_streq(LAB_F[n].name, name)) return n;
    return -1;
}
static int find_synth(const char *name)          /* a synth preset by name ("bell" is also a drum) */
{
    int n;
    for (n = 0; n < LAB_NF; n++)
        if (LAB_F[n].fam == 'T' && pl_streq(LAB_F[n].name, name)) return n;
    return find_factory(name);
}

/* ------------------------------------------------------------ synth lines (2.2)
 * Now and then a roll of everything puts a synth on P (its slot 1; slot 2 a brighter take of it, the morph
 * target; slots 3 and 4 stay the style's percussion). Each style has a few recipes a producer would reach for:
 * a role (what the line does in the groove), a preset, how it is voiced, and the scale. The line is written
 * against the kick that was just rolled, and the gates fit the gaps at the tempo. One key per pattern (the
 * slot's TUNE), so a roll of P alone writes a new line in the same key. */
enum { R_OFFBASS, R_KICKBASS, R_ACID, R_STAB, R_LEAD, R_ARP, R_PAD, R_REESE, R_EUCLID, R_SKANK };
enum { SC_MINOR, SC_DORIAN, SC_PHRYG, SC_PENT, SC_HMINOR, SC_MAJOR, SC_LYDIAN, SC_MIXO, SC_MAJPENT };
static const int8_t SCALES[9][7] = {
    {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10}, {0, 3, 5, 7, 10, 12, 15}, {0, 2, 3, 5, 7, 8, 11},
    {0, 2, 4, 5, 7, 9, 11}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 10}, {0, 2, 4, 7, 9, 12, 14},
};
typedef struct {
    uint8_t role, scale;
    const char *preset;
    int8_t root[2];                      /* the key, semitones from the preset's C */
    int8_t oct;                          /* the line an octave up (12) or down */
    float cut[2], col[2], dec[2], drive, glide;   /* cutoff and decay as factors, colour as values, glide (-1: the preset's) */
    float legato;                        /* the gate: 0.6 short .. 2 tied into the next note */
    uint8_t weight;
} srecipe_t;
typedef struct { const char *style; float p; srecipe_t r[4]; } sstyle_t;

static const sstyle_t SSTYLES[] = {
    {"four", 0.45f, {
        {R_OFFBASS, SC_MINOR, "rubber", {-3, 5}, 0, {0.8f, 1.2f}, {0.22f, 0.4f}, {0.7f, 0.9f}, 0, -1, 0.7f, 4},
        {R_OFFBASS, SC_DORIAN, "fm bass", {-3, 5}, 0, {0.9f, 1.3f}, {0.38f, 0.55f}, {0.8f, 1}, 0, -1, 0.7f, 2},
        {R_STAB, SC_DORIAN, "stab", {-2, 5}, 0, {0.8f, 1.3f}, {0.45f, 0.65f}, {0.8f, 1.1f}, 0, -1, 0.7f, 3},
        {R_ACID, SC_PENT, "acid", {-2, 5}, 0, {0.8f, 1.2f}, {0.05f, 0.2f}, {0.9f, 1.1f}, 0, -1, 1, 3}}},
    {"break", 0.4f, {
        {R_KICKBASS, SC_MINOR, "rubber", {-3, 5}, 0, {0.8f, 1.2f}, {0.25f, 0.4f}, {0.9f, 1.2f}, 0.1f, -1, 1.1f, 4},
        {R_STAB, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.9f, 1.2f}, {0.25f, 0.38f}, {0.7f, 1}, 0, -1, 0.8f, 3},
        {R_ACID, SC_PENT, "acid", {-2, 5}, 0, {0.8f, 1.2f}, {0.05f, 0.2f}, {0.9f, 1.1f}, 0, -1, 1, 2}}},
    {"euclid", 0.45f, {
        {R_EUCLID, SC_PENT, "bell", {-5, 2}, 0, {0.8f, 1}, {0.75f, 0.95f}, {0.5f, 0.8f}, 0, -1, 1.3f, 3},
        {R_EUCLID, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.9f, 1.2f}, {0.25f, 0.4f}, {0.6f, 0.9f}, 0, -1, 1, 3},
        {R_EUCLID, SC_PENT, "fm bass", {-3, 5}, 0, {0.8f, 1.2f}, {0.4f, 0.55f}, {0.8f, 1}, 0, -1, 0.9f, 2}}},
    {"electro", 0.5f, {
        {R_ACID, SC_PENT, "acid", {-2, 5}, 0, {0.8f, 1.2f}, {0.0f, 0.15f}, {0.9f, 1.1f}, 0.05f, -1, 1, 3},
        {R_KICKBASS, SC_PHRYG, "fm bass", {-3, 5}, 0, {1, 1.4f}, {0.45f, 0.6f}, {0.7f, 0.9f}, 0, -1, 0.7f, 3},
        {R_LEAD, SC_PHRYG, "sync", {-5, 2}, 0, {0.9f, 1.2f}, {0.75f, 0.95f}, {0.6f, 0.9f}, 0, -1, 1, 2}}},
    {"hip hop", 0.45f, {
        {R_KICKBASS, SC_DORIAN, "rubber", {-3, 5}, 0, {0.6f, 0.9f}, {0.2f, 0.32f}, {1.6f, 2.2f}, 0, 0.05f, 1.6f, 3},
        {R_STAB, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.7f, 1}, {0.22f, 0.36f}, {0.9f, 1.3f}, 0.05f, -1, 1.2f, 4},
        {R_LEAD, SC_MINOR, "bell", {-5, 0}, 0, {0.6f, 0.9f}, {0.6f, 0.85f}, {0.5f, 0.8f}, 0, -1, 1.2f, 2},
        {R_PAD, SC_DORIAN, "pad", {-3, 4}, 0, {0.6f, 0.9f}, {0.25f, 0.4f}, {0.8f, 1}, 0, -1, 2, 1}}},
    {"glitch", 0.45f, {
        {R_ARP, SC_PENT, "chip", {-5, 2}, 0, {0.5f, 0.9f}, {0.6f, 0.9f}, {0.6f, 1}, 0, -1, 0.6f, 3},
        {R_KICKBASS, SC_PHRYG, "grit", {-3, 5}, 0, {0.8f, 1.3f}, {0.85f, 1}, {0.6f, 0.9f}, 0, -1, 0.7f, 3},
        {R_EUCLID, SC_PHRYG, "bell", {-5, 2}, 0, {0.7f, 1}, {0.85f, 1}, {0.3f, 0.5f}, 0.1f, -1, 0.8f, 2}}},
    {"idm", 0.5f, {
        {R_EUCLID, SC_PENT, "bell", {-5, 2}, 0, {0.8f, 1}, {0.7f, 0.92f}, {0.5f, 0.9f}, 0, -1, 1.2f, 3},
        {R_ARP, SC_DORIAN, "chip", {-5, 2}, 0, {0.4f, 0.7f}, {0.15f, 0.4f}, {0.7f, 1}, 0, -1, 0.7f, 3},
        {R_KICKBASS, SC_DORIAN, "fm bass", {-3, 5}, 0, {0.9f, 1.3f}, {0.38f, 0.55f}, {0.8f, 1.1f}, 0, -1, 0.9f, 2},
        {R_ARP, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.9f, 1.2f}, {0.25f, 0.4f}, {0.4f, 0.6f}, 0, -1, 0.9f, 2}}},
    {"trap", 0.45f, {
        {R_LEAD, SC_HMINOR, "bell", {-5, 2}, 0, {0.7f, 1}, {0.75f, 0.95f}, {0.6f, 0.9f}, 0, -1, 1.2f, 4},
        {R_PAD, SC_MINOR, "pad", {-3, 4}, 0, {0.6f, 0.9f}, {0.25f, 0.4f}, {0.9f, 1.1f}, 0, -1, 2, 2},
        {R_STAB, SC_HMINOR, "brass", {-3, 4}, 0, {0.7f, 1}, {0.55f, 0.7f}, {0.6f, 0.8f}, 0.1f, -1, 0.9f, 2}}},
    {"clicks", 0.4f, {
        {R_EUCLID, SC_PENT, "chip", {-5, 2}, 0, {0.6f, 1}, {0.55f, 0.85f}, {0.2f, 0.35f}, 0, -1, 0.5f, 3},
        {R_KICKBASS, SC_PHRYG, "grit", {-3, 5}, 0, {0.9f, 1.3f}, {0.8f, 1}, {0.3f, 0.5f}, 0, -1, 0.5f, 2},
        {R_LEAD, SC_PENT, "sync", {-5, 2}, 0, {1, 1.3f}, {0.85f, 1}, {0.2f, 0.35f}, 0, -1, 0.5f, 2}}},
    {"dnb", 0.5f, {
        {R_REESE, SC_MINOR, "reese", {-3, 5}, 0, {0.8f, 1.2f}, {0.45f, 0.6f}, {1, 1.3f}, 0.1f, -1, 1.6f, 4},
        {R_PAD, SC_DORIAN, "pad", {-3, 4}, 0, {0.7f, 1}, {0.25f, 0.4f}, {0.9f, 1.1f}, 0, -1, 2, 2},
        {R_STAB, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.9f, 1.2f}, {0.25f, 0.38f}, {0.7f, 1}, 0, -1, 0.9f, 2}}},
    {"dub", 0.55f, {
        {R_KICKBASS, SC_MINOR, "rubber", {-3, 5}, 0, {0.5f, 0.7f}, {0.15f, 0.25f}, {1.6f, 2.2f}, 0, 0.03f, 1.6f, 4},
        {R_SKANK, SC_MINOR, "stab", {-2, 5}, 0, {0.6f, 0.9f}, {0.5f, 0.65f}, {0.5f, 0.7f}, 0, -1, 0.6f, 3},
        {R_SKANK, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.8f, 1.1f}, {0.25f, 0.35f}, {0.5f, 0.7f}, 0, -1, 0.6f, 2}}},
    {"garage", 0.5f, {
        {R_KICKBASS, SC_DORIAN, "fm bass", {-3, 5}, 0, {0.8f, 1.1f}, {0.4f, 0.55f}, {0.9f, 1.2f}, 0, -1, 1, 3},
        {R_STAB, SC_DORIAN, "stab", {-2, 5}, 0, {0.8f, 1.2f}, {0.45f, 0.6f}, {0.7f, 1}, 0, -1, 0.7f, 3},
        {R_STAB, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.9f, 1.2f}, {0.25f, 0.38f}, {0.7f, 1}, 0, -1, 0.8f, 3}}},
    {"footwork", 0.45f, {
        {R_KICKBASS, SC_MINOR, "rubber", {-3, 5}, 0, {0.6f, 0.9f}, {0.2f, 0.32f}, {1.4f, 2}, 0.1f, 0.04f, 1.5f, 3},
        {R_STAB, SC_MINOR, "stab", {-2, 5}, 0, {0.8f, 1.2f}, {0.5f, 0.65f}, {0.5f, 0.7f}, 0, -1, 0.6f, 3},
        {R_PAD, SC_DORIAN, "pad", {-3, 4}, 0, {0.7f, 1}, {0.25f, 0.4f}, {0.8f, 1}, 0, -1, 2, 2}}},
    {"ambient", 0.6f, {
        {R_PAD, SC_DORIAN, "pad", {-3, 4}, 0, {0.6f, 1}, {0.25f, 0.45f}, {1, 1.3f}, 0, -1, 2, 4},
        {R_EUCLID, SC_PENT, "bell", {-5, 2}, 0, {0.6f, 0.9f}, {0.6f, 0.85f}, {1, 1.4f}, 0, -1, 1.6f, 3},
        {R_LEAD, SC_DORIAN, "e.piano", {-5, 2}, 0, {0.7f, 1}, {0.2f, 0.32f}, {1.2f, 1.6f}, 0, -1, 1.8f, 3}}},
};
#define NSSTYLES ((int)(sizeof SSTYLES / sizeof SSTYLES[0]))

static const sstyle_t *sstyle(void)
{
    const char *nm = style_name(SET.rnd_style % NSTYLES);
    int k;
    for (k = 0; k < NSSTYLES; k++) if (pl_streq(SSTYLES[k].style, nm)) return &SSTYLES[k];
    return 0;
}
static int nrecipes(const sstyle_t *ss) { int n = 0; while (n < 4 && ss->r[n].preset) n++; return n; }
static const srecipe_t *syn_rec;                 /* the recipe of the last roll (a roll of P alone keeps it) */

static float rlerp(const float *r) { return r[0] + (r[1] - r[0]) * rndf(); }

/* a style's recipe into P: the synth in slot 1 and a brighter take of it in slot 2 (the morph target) */
static int rnd_synth_kit(void)
{
    const sstyle_t *ss = sstyle();
    const srecipe_t *r;
    int n, k, tot = 0, pick, f;
    if (!ss || rndf() >= ss->p) { syn_rec = 0; return 0; }
    n = nrecipes(ss);
    for (k = 0; k < n; k++) tot += ss->r[k].weight;
    pick = rnd(0, tot - 1);
    for (k = 0; k < n - 1 && pick >= ss->r[k].weight; k++) pick -= ss->r[k].weight;
    r = &ss->r[k];
    f = find_synth(r->preset);
    if (f < 0) { syn_rec = 0; return 0; }
    syn_rec = r;
    {
        sound_t a = lab_factory(f), b;
        float *p = a.p;
        p[8] = pl_clampf(p[8] * rlerp(r->cut), 40.0f, 16000.0f);
        p[5] = pl_clampf(rlerp(r->col), 0.0f, 1.0f);
        p[3] = pl_clampf(p[3] * rlerp(r->dec), 0.02f, 8.0f);
        p[14] = pl_clampf(p[14] + r->drive, 0.0f, 1.0f);
        if (r->glide >= 0.0f) p[11] = r->glide;
        b = a;                                   /* the take it morphs to: open, a little more colour and bite */
        b.p[8] = pl_clampf(p[8] * 2.2f, 40.0f, 16000.0f);
        b.p[5] = pl_clampf(p[5] + 0.15f, 0.0f, 1.0f);
        b.p[14] = pl_clampf(p[14] + 0.15f, 0.0f, 1.0f);
        b.p[10] = pl_clampf(b.p[10] + 0.5f, -4.0f, 6.0f);
        KIT(3, 0) = a;
        KIT(3, 1) = b;
        k = rnd(r->root[0], r->root[1]);
        SHAPE(3, 0).tune = SHAPE(3, 1).tune = (int8_t)k;
        SHAPE(3, 0).dec = SHAPE(3, 1).dec = 0;
        SHAPE(3, 0).tone = SHAPE(3, 1).tone = 0;
        SHAPE(3, 0).to = 1; SHAPE(3, 1).to = 0;
    }
    return 1;
}

/* the recipe that fits a synth already in P's slot 1 (a roll of P alone): the last one, or one by its name */
static const srecipe_t *syn_find(void)
{
    const sstyle_t *ss = sstyle();
    int k;
    if (syn_rec) return syn_rec;
    if (ss) for (k = 0; k < nrecipes(ss); k++) if (pl_streq(ss->r[k].preset, KIT(3, 0).name)) return &ss->r[k];
    return 0;
}

/* a scale degree (any, also below 0 and past the octave) to semitones */
static int deg(int scale, int d)
{
    int n = scale == SC_PENT || scale == SC_MAJPENT ? 5 : 7, o = 0;
    while (d < 0) { d += n; o -= 12; }
    while (d >= n) { d -= n; o += 12; }
    return SCALES[scale][d] + o;
}

/* the gate: the note rings for about legato x the gap to the next one (a synth's decay is its T60, heard to
 * about a third of it); len 1..12 is the decay x 1.3^(len - 6) */
static int8_t fit_gate(const float *p, int gap, float legato)
{
    float step_sec = 15.0f / (float)S.bpm, d = p[3], want;
    if (legato < 1.0f && gap > 2) gap = 2;         /* short parts stay short however far the next note is */
    want = (float)gap * step_sec * legato * 2.5f;
    return (int8_t)pl_clampi(6 + (int)pl_floorf(pl_log2f(want / d) / pl_log2f(1.3f) + 0.5f), 1, 12);
}

static int syn_voff;                             /* the part's place in the mix: basses under the kick, bells up */
static void syn_put(track_t *tr, int s, int pit, int vol, int acc)
{
    step_t x = step_default(3);
    x.pit = (int8_t)pl_clampi(pit, -24, 24);
    x.vol = (int8_t)pl_clampi(vol + syn_voff, 1, 8);
    x.bnd = (int8_t)(acc ? rnd(6, 8) : rnd(2, 4));  /* a synth's bend: how far the note opens the filter */
    x.bln = (int8_t)(acc ? rnd(5, 6) : rnd(5, 7));
    tr->s[s] = x;
}

static const char *const STAB_RH[] = {
    "0010001000100010", "0001001000010010", "1001001000100100", "0010010010000100", "0010001000101000",
    "1000001000100000", "0001000100100010",
};
static const char *const LEAD_RH[] = {
    "1000001000100000", "1000000010010000", "0000100000101000", "1000001000000100", "1001000000100000",
};

static void syn_line(track_t *tr, const srecipe_t *r)
{
    const track_t *kick = &S.pat[Q.cur_slot].t[0];
    int sc = r->scale, s, len = STEPS, dens = SET.rnd_density, o = r->oct, k;
    for (s = 0; s < STEPS; s++) tr->s[s].on = 0;
    syn_voff = r->role == R_OFFBASS || r->role == R_KICKBASS || r->role == R_REESE || r->role == R_ACID ? -1
             : pl_streq(r->preset, "chip") || pl_streq(r->preset, "e.piano") || pl_streq(r->preset, "bell") ? 1 : 0;
    switch (r->role) {
    case R_OFFBASS: {                                 /* the house bass: the off-beats, an answer before the 1 */
        int lift = 2 + 4 * rnd(1, 3);
        for (s = 2; s < STEPS; s += 4) syn_put(tr, s, o, s == 14 ? 7 : 6, s == lift);
        tr->s[lift].pit = (int8_t)(o + (rnd(0, 2) ? 12 : deg(sc, rnd(0, 1) ? 4 : 6)));
        if (rnd(0, 1)) syn_put(tr, 15, o + deg(sc, rnd(0, 1) ? -1 : 2), 5, 0);
        if (dens >= 5 && rnd(0, 1)) syn_put(tr, 7, o, 4, 0);
        break;
    }
    case R_KICKBASS: {                                /* locked to the kick; it moves at the end of the bar */
        int any = 0, last = -1;
        for (s = 0; s < STEPS; s++) if (kick->s[s].on && s < (kick->len ? kick->len : STEPS)) {
            syn_put(tr, s, o, s == 0 ? 7 : 6, s == 0);
            any = 1; last = s;
        }
        if (!any) { syn_put(tr, 0, o, 7, 1); syn_put(tr, 10, o, 6, 0); last = 10; }
        k = rnd(0, 2);                                /* a turn: the 5th, the 7th or the octave, then home */
        s = last >= 10 ? last : rnd(10, 13);
        if (s < 15) {
            syn_put(tr, s, o + (k == 0 ? deg(sc, 4) : k == 1 ? deg(sc, 6) - 12 : 12), 6, 1);
            if (rnd(0, 1) && s + 2 < STEPS) syn_put(tr, s + 2 + rnd(0, 15 - s - 2), o + deg(sc, rnd(0, 1) ? 2 : 3), 5, 0);
        }
        if (dens >= 6) for (s = 1; s < STEPS; s += 2) if (!tr->s[s].on && !tr->s[s - 1].on && rnd(0, 5) == 0) syn_put(tr, s, o, 4, 0);
        break;
    }
    case R_ACID: {                                    /* sixteenths, accents and octave jumps, the 1 always */
        static const int8_t PENT_A[10] = {0, 0, 0, 0, 3, 5, 7, 10, 12, 12};
        float on = 0.45f + dens * 0.05f;
        for (s = 0; s < STEPS; s++) {
            if (s && rndf() > on) continue;
            {
                int nn = sc == SC_PENT ? PENT_A[rnd(0, 9)] : deg(sc, rnd(-1, 4));
                if (nn <= 5 && rnd(0, 4) == 0) nn += 12;          /* the 303's octave jump, never two */
                syn_put(tr, s, o + nn, rnd(0, 2) == 0 ? 8 : 5, rnd(0, 3) == 0);
            }
        }
        tr->s[0].pit = (int8_t)o;
        break;
    }
    case R_STAB: case R_SKANK: {                      /* a chord tone on a rhythm; the last one moves */
        const char *rh = r->role == R_SKANK ? (rnd(0, 1) ? "0000100000001000" : "0010001000100010")
                                            : STAB_RH[rnd(0, (int)(sizeof STAB_RH / sizeof STAB_RH[0]) - 1)];
        /* the chord moves as a producer's would: i to iv, VI or v in the second half, the last hit a colour */
        static const int8_t MOVE[4] = {3, 5, 4, -2};
        int a = deg(sc, rnd(0, 2) ? 0 : 2), b = deg(sc, MOVE[rnd(0, 3)]), c = deg(sc, rnd(0, 1) ? 6 : 4), lastn = -1;
        int moves = r->role == R_STAB && rnd(0, 4) < 3;
        for (s = 0; s < STEPS; s++) if (rh[s] == '1') {
            syn_put(tr, s, o + (moves && s >= 8 ? b : a), 6, s == 0 || rnd(0, 3) == 0);
            lastn = s;
        }
        if (lastn >= 12 && rnd(0, 2) == 0) tr->s[lastn].pit = (int8_t)(o + c);
        break;
    }
    case R_LEAD: {                                    /* a motif, called and answered */
        const char *rh = LEAD_RH[rnd(0, (int)(sizeof LEAD_RH / sizeof LEAD_RH[0]) - 1)];
        int d = rnd(0, 1) ? 0 : 4, n = 0, first = -1;
        for (s = 0; s < 8; s++) if (rh[s] == '1' || (rh[s + 8] == '1' && s >= 4 && rnd(0, 2) == 0)) {
            syn_put(tr, s, o + deg(sc, d), n ? 6 : 7, n == 0);
            if (first < 0) first = s;
            d += rnd(0, 1) ? rnd(-2, -1) : rnd(1, 2);
            d = pl_clampi(d, -2, 7);
            n++;
        }
        for (s = 8; s < STEPS; s++) tr->s[s] = tr->s[s - 8];      /* the answer: the same, its last note home */
        for (s = STEPS - 1; s >= 8; s--) if (tr->s[s].on) { tr->s[s].pit = (int8_t)(o + (rnd(0, 1) ? 0 : deg(sc, 4))); break; }
        if (first < 0) syn_put(tr, 0, o, 7, 1);
        break;
    }
    case R_ARP: {                                     /* a minor-seventh arpeggio, up or up and down, odd lengths */
        static const int8_t LENS[4] = {16, 12, 7, 5};
        int tones[6], nt = 0, up = rnd(0, 1), every = rnd(0, 2) ? 1 : 2;
        tones[nt++] = 0; tones[nt++] = deg(sc, 2); tones[nt++] = deg(sc, 4); tones[nt++] = deg(sc, 6);
        tones[nt++] = 12; tones[nt++] = 12 + deg(sc, 2);
        len = LENS[rnd(0, 3)];
        for (s = 0, k = 0; s < len; s += every, k++) {
            int i = up ? k % nt : (k / (nt - 1)) % 2 ? nt - 1 - k % (nt - 1) : k % (nt - 1);
            if (s && rndf() < 0.15f) continue;
            syn_put(tr, s, o + tones[i], s == 0 ? 7 : 5, s == 0);
            if (pl_streq(r->preset, "chip") && rndf() < 0.1f) tr->s[s].rat = 2;
        }
        break;
    }
    case R_PAD: {                                     /* a chord tone held across the bar, a second one half way */
        syn_put(tr, 0, o + deg(sc, rnd(0, 2) ? 0 : 2), 6, 0);
        if (rnd(0, 2)) syn_put(tr, 8, o + deg(sc, rnd(0, 1) ? 4 : (rnd(0, 1) ? 5 : 6)) - (rnd(0, 1) ? 12 : 0), 5, 0);
        break;
    }
    case R_REESE: {                                   /* long notes that move under the breaks */
        static const int8_t AT[4] = {6, 8, 10, 7};
        int at = AT[rnd(0, 3)];
        syn_put(tr, 0, o, 7, 0);
        syn_put(tr, at, o + (rnd(0, 1) ? deg(sc, 5) - 12 : deg(sc, rnd(0, 1) ? 4 : 6) - 12), 6, 0);
        if (rnd(0, 1)) syn_put(tr, 14, o + deg(sc, -1), 5, 0);
        break;
    }
    default: {                                        /* R_EUCLID: hits spread evenly, a pentatonic walk */
        static const int8_t LENS[4] = {16, 16, 12, 10};
        int hits, rot, d = 0;
        len = LENS[rnd(0, 3)];
        hits = pl_clampi(3 + dens / 2 + rnd(-1, 1), 2, len - 2);
        rot = rnd(0, len - 1);
        for (s = 0; s < len; s++) if ((((s - rot) % len + len) % len * hits) % len < hits) {
            syn_put(tr, s, o + deg(sc, d), d == 0 ? 7 : 5, d == 0);
            d = pl_clampi(d + rnd(-2, 2) + (d < 0 ? 1 : d > 4 ? -1 : 0), -1, 5);   /* a walk that leans home */
        }
        break;
    }
    }
    tr->len = (uint8_t)len;
    {   /* the gates: each note rings into the gap to the next */
        int hit[STEPS], nh = 0, h;
        for (s = 0; s < len; s++) if (tr->s[s].on) hit[nh++] = s;
        for (h = 0; h < nh; h++) {
            int gap = h < nh - 1 ? hit[h + 1] - hit[h] : hit[0] + len - hit[h];
            tr->s[hit[h]].len = fit_gate(KIT(3, 0).p, gap, r->legato);
        }
    }
}


/* ------------------------------------------------------------ the tonal styles (2.2): MELODY, MINIMAL, DRONE
 * Four synths, no drums. One key and one mode for the pattern (every slot's TUNE), a chord for each half bar.
 * MELODY   a soft bass, chords, a small singing tune called and answered, a few sparkles above it.
 * MINIMAL  after Steve Reich's phase pieces: a short cell of marimba-like notes on S, the same cell a step
 *          longer on H, so the two drift apart and meet again; a pulse below, a second cell in an odd length.
 * DRONE    few and very long notes: a root, a fifth, colours above, on slow tracks (a quarter note a step) of
 *          different lengths, so the chord turns slowly. Long attacks, long tails, glide.
 * A roll of everything picks the key, the mode, the chords (and MINIMAL's cell); a roll of one track keeps them,
 * so the new line still fits the others. */
enum { TS_NONE, TS_MELODY, TS_MINIMAL, TS_DRONE };
static int tonal(void)
{
    const char *nm = style_name(SET.rnd_style % NSTYLES);
    return pl_streq(nm, "melody") ? TS_MELODY : pl_streq(nm, "minimal") ? TS_MINIMAL : pl_streq(nm, "drone") ? TS_DRONE : TS_NONE;
}
static int8_t t_sc PL_POOL, t_ch[4] PL_POOL, t_cell[16] PL_POOL, t_clen PL_POOL, t_all PL_POOL, t_have PL_POOL;

static int nearest_tone(int sc, int chord, int d)    /* the chord tone (a degree) nearest to degree d */
{
    int best = chord, j, o;
    for (o = -1; o <= 2; o++)
        for (j = 0; j < 3; j++) {
            int c = chord + 2 * j + o * (sc == SC_MAJPENT || sc == SC_PENT ? 5 : 7);
            if (pl_absf((float)(c - d)) < pl_absf((float)(best - d))) best = c;
        }
    return best;
}

static void t_harmony(int fresh)                    /* the mode, the two chords, the cell */
{
    /* IDM: a dark mode over a pedal, four chords a bar each, moving little (i - VI, i - iv - i - v, phrygian II) */
    static const int8_t IDM_SC[6] = {SC_DORIAN, SC_MINOR, SC_PHRYG, SC_LYDIAN, SC_HMINOR, SC_DORIAN};
    static const int8_t IDM_CH[6][4] = {{0, 0, 5, 5}, {0, 3, 0, 4}, {0, 6, 5, 6}, {0, 1, 0, 6}, {0, 5, 3, 6}, {0, 2, 5, 4}};
    static const int8_t MIN_SC[5] = {SC_MAJPENT, SC_DORIAN, SC_MAJOR, SC_MIXO, SC_LYDIAN};
    static const int8_t DRN_SC[4] = {SC_DORIAN, SC_LYDIAN, SC_MINOR, SC_MIXO};
    static const int8_t PROG[8][2] = {{0, 4}, {0, 3}, {5, 3}, {0, 5}, {3, 0}, {0, 1}, {5, 4}, {3, 4}};
    int k = tonal(), i, prev = -1;
    if (!fresh && t_have) return;
    t_have = 1;
    if (k == TS_MELODY) {
        int j;
        const int8_t *pg = IDM_CH[rnd(0, 5)];
        t_sc = IDM_SC[rnd(0, 5)];
        if (t_sc == SC_PHRYG && rnd(0, 1)) pg = IDM_CH[3];
        for (j = 0; j < 4; j++) t_ch[j] = pg[j];
        return;
    }
    t_sc = k == TS_MINIMAL ? MIN_SC[rnd(0, 4)] : DRN_SC[rnd(0, 3)];
    i = rnd(0, 7);
    t_ch[0] = PROG[i][0]; t_ch[1] = PROG[i][1];
    if (t_sc == SC_MAJPENT) { t_ch[0] = 0; t_ch[1] = rnd(0, 1) ? 3 : 1; }
    {   /* the cell: 8 to 12 steps of four or five notes of the mode, rarely the same twice, a rest or two */
        static const int8_t CL[4] = {12, 12, 10, 8};
        int set[5], n = 5, j;
        t_clen = CL[rnd(0, 3)];
        set[0] = 0;
        for (j = 1; j < n; j++) set[j] = rnd(1, 6) + (rnd(0, 3) == 0 ? 7 : 0);
        for (j = 0; j < t_clen; j++) {
            int d;
            if (j && rnd(0, 5) == 0) { t_cell[j] = -99; continue; }
            do d = set[rnd(0, n - 1)]; while (d == prev && rnd(0, 3));
            t_cell[j] = (int8_t)d; prev = d;
        }
    }
}

/* a style's sound for track t: the preset, then its take for the morph (slot 2), another preset (3) and a
 * darker take (4). The key is every slot's TUNE. */
static void t_voice(int t, const char *const *pre, int npre, float cut, float dec, float atk, float col, float glide,
                    float noise, int key)
{
    int a = rnd(0, npre - 1), b = npre > 1 ? (a + rnd(1, npre - 1)) % npre : a, slot;
    for (slot = 0; slot < 4; slot++) {
        int f = find_synth(pre[slot == 2 ? b : a]);
        sound_t x;
        float *p;
        if (f < 0) continue;
        x = lab_factory(f);
        p = x.p;
        p[8] = pl_clampf(p[8] * cut, 40.0f, 16000.0f);
        p[3] = pl_clampf(p[3] * dec, 0.02f, 8.0f);
        if (atk >= 0.0f) p[2] = atk;
        if (col >= 0.0f) p[5] = col;
        if (glide >= 0.0f) p[11] = glide;
        if (noise >= 0.0f) p[13] = noise;
        if (slot == 1) {                                 /* the morph take: open, a little more colour */
            p[8] = pl_clampf(p[8] * 2.2f, 40.0f, 16000.0f);
            p[5] = pl_clampf(p[5] + 0.2f, 0.0f, 1.0f);
            p[10] = pl_clampf(p[10] + 0.5f, -4.0f, 6.0f);
        } else if (slot == 3) {                          /* darker, rounder */
            p[8] = pl_clampf(p[8] * 0.5f, 40.0f, 16000.0f);
            p[5] = pl_clampf(p[5] - 0.15f, 0.0f, 1.0f);
        }
        KIT(t, slot) = x;
        SHAPE(t, slot).tune = (int8_t)key;
        SHAPE(t, slot).dec = 0;
        SHAPE(t, slot).tone = 0;
        SHAPE(t, slot).to = (int8_t)(slot ^ 1);
    }
}

static void t_kit(int t, int key)
{
    static const char *const MB[3] = {"acid", "fm bass", "reese"}, *const MH[3] = {"pad", "sync", "brass"},
                      *const MM[4] = {"bell", "sync", "e.piano", "stab"}, *const MS[3] = {"bell", "e.piano", "pad"};
    static const char *const NB[2] = {"stab", "fm bass"}, *const NC[3] = {"e.piano", "bell", "chip"},
                      *const NP[2] = {"bell", "chip"};
    static const char *const DB[2] = {"reese", "pad"}, *const DM[2] = {"pad", "sync"},
                      *const DH[3] = {"pad", "sync", "brass"}, *const DP[2] = {"bell", "e.piano"};
    switch (tonal()) {
    case TS_MELODY:
        /* IDM: an acid / FM / reese bass, a slow pad, a bright arp with glide, a sad line above */
        /* no glide anywhere: the notes stay clear */
        if (t == 0) t_voice(t, MB, 3, 0.8f, 0.8f, -1, -1, 0.0f, -1, key);
        else if (t == 1) t_voice(t, MH, 3, 0.45f, 3.0f, 0.4f + rndf() * 0.5f, -1, 0.0f, 0.05f, key);
        else if (t == 2) t_voice(t, MM, 4, 0.9f, 0.5f + rndf() * 0.3f, -1, -1, 0.0f, -1, key);
        else t_voice(t, MS, 3, 0.6f, 1.6f, 0.05f, -1, 0.0f, -1, key);
        break;
    case TS_MINIMAL:                                     /* short and woody: marimba, vibraphone, a soft pulse */
        if (t == 0) t_voice(t, NB, 2, 0.6f, 0.5f, -1, -1, -1, -1, key);
        else if (t == 3) t_voice(t, NP, 2, 0.8f, 0.35f, -1, 0.1f, -1, -1, key);
        else t_voice(t, NC, 3, 0.9f, 0.35f + rndf() * 0.15f, -1, -1, -1, -1, key);
        break;
    default:                                             /* DRONE: slow in, long out, sliding */
        if (t == 0) t_voice(t, DB, 2, 0.45f, 8.0f, 1.2f + rndf(), -1, 0.6f, 0.06f, key);
        else if (t == 1) t_voice(t, DM, 2, 0.5f, 8.0f, 1.5f + rndf(), -1, 0.8f, 0.08f, key);
        else if (t == 2) t_voice(t, DH, 3, 0.4f, 8.0f, 2.0f, -1, 1.0f, 0.12f, key);
        else t_voice(t, DP, 2, 0.6f, 8.0f, 0.3f, 0.2f, -1, 0.05f, key);
        break;
    }
    if (t == 0 && tonal() != TS_DRONE) {             /* the bass sits under the tune */
        int k;
        for (k = 0; k < 4; k++) KIT(0, k).p[17] *= 0.7f;
    }
}

static void tput(track_t *tr, int t, int s, int pit, int vol, int pan)
{
    step_t x = step_default(t);
    x.pit = (int8_t)pl_clampi(pit, PIT_LO, PIT_HI);
    x.vol = (int8_t)pl_clampi(vol, 1, 8);
    x.bnd = (int8_t)rnd(1, 3);                       /* soft: the filter opens only a little */
    x.bln = (int8_t)rnd(5, 7);
    x.pan = (int8_t)pan;
    tr->s[s] = x;
}

static void t_gates(track_t *tr, int t, float legato)
{
    int hit[STEPS], nh = 0, h, s, len = tr->len ? tr->len : STEPS, div = trk_div(tr);
    for (s = 0; s < len; s++) if (tr->s[s].on) hit[nh++] = s;
    for (h = 0; h < nh; h++) {                       /* the next note heard after it (a loop's own notes: in that loop) */
        const step_t *a = &tr->s[hit[h]];
        int gap = len, j;
        for (j = 1; j <= nh; j++) {
            const step_t *b = &tr->s[hit[(h + j) % nh]];
            if (a->met > 1 && b->met > 1 && a->mph != b->mph) continue;
            gap = ((hit[(h + j) % nh] - hit[h]) % len + len) % len;
            if (!gap) gap = len;
            break;
        }
        tr->s[hit[h]].len = fit_gate(KIT(t, 0).p, gap * div, legato);
    }
}

/* MELODY (2.2, IDM): after Aphex Twin, Orbital, Squarepusher. A pedal bass in sixteenths with octave jumps,
 * slides and the odd ratchet; a slow pad led through four chords over four bars; an arp of the mode's colours in
 * an odd length (12 .. 15 against the bass's 16: it turns against the beat, as Orbital's do); above it a sad,
 * slow line or a second arp in eighths. Some notes come only every other round. */
static int ctone(int sc, int c, int d, int dir)      /* the chord tone nearest to d, leaning in dir */
{
    int best = -99, j, o;
    for (o = -1; o <= 2; o++)
        for (j = 0; j < 3; j++) {
            int x = c + 2 * j + o * 7;
            if (dir && (x - d) * dir < 0) continue;
            if (best == -99 || pl_absf((float)(x - d)) < pl_absf((float)(best - d))) best = x;
        }
    return best == -99 ? nearest_tone(sc, c, d) : best;
}
static int pcl(int sc, int d) { return ((deg(sc, d) % 12) + 12) % 12; }
static int is_ct(int d, int c) { int r = ((d - c) % 7 + 7) % 7; return r == 0 || r == 2 || r == 4; }
static int mel_ok(int sc, int d, int c)              /* d sung over chord c: never a half step above one of its tones */
{
    int j;
    for (j = 0; j < 3; j++) if ((pcl(sc, d) - pcl(sc, c + 2 * j) + 12) % 12 == 1) return 0;
    return 1;
}
/* the tune's next note: near the contour's target, a chord tone on a beat (of chord a, and fitting b), steps
 * preferred, no three alike in a row */
static int mel_pick(int lo, int hi, float tg, int prev, int prev2, int a, int b, int strong)
{
    int d, best = lo;
    float bs = 1e9f;
    for (d = lo; d <= hi; d++) {
        float sc_ = pl_absf((float)d - tg);
        if (!mel_ok(t_sc, d, a) || !mel_ok(t_sc, d, b)) continue;
        if (strong && !is_ct(d, a)) continue;
        if (strong && !is_ct(d, b)) sc_ += 0.6f;
        if (prev != -99) {
            int st = d > prev ? d - prev : prev - d;
            if (st > 3) sc_ += (float)(st - 3) * 1.5f;   /* a leap of more than a fourth: rare */
            if (d == prev) sc_ += prev == prev2 ? 4.0f : 0.8f;
        }
        sc_ += rndf() * 0.9f;                        /* the composer's whim */
        if (sc_ < bs) { bs = sc_; best = d; }
    }
    return best;
}
static void mput(track_t *tr, int t, int s, int d, int vol, int met, int mph, int lift)
{
    tput(tr, t, s, deg(t_sc, d) + lift, vol, 1);
    tr->s[s].met = (int8_t)met; tr->s[s].mph = (int8_t)mph;
    tr->s[s].bnd = (int8_t)(vol >= 7 ? 4 : 2);
}

static void t_melody(track_t *tr, int t)
{
    int sc = t_sc, s, b;
    const int8_t *c = t_ch;
    switch (t) {
    case 0: {                                        /* the bass: the root, its octave, the fifth and seventh, sliding */
        static const char *const BR[6] = {"1001001000100100", "1000001010000010", "1000100100001000",
                                          "1001000000100010", "1000000010010000", "1000001000100100"};
        static const int8_t BX[6] = {0, 0, 0, 12, -2, 7 - 12};
        const char *br = BR[rnd(0, 5)];
        for (s = 0; s < STEPS; s++) if (br[s] == '1') {
            int d = s == 0 ? 0 : BX[rnd(0, 5)];
            tput(tr, t, s, d == -2 ? deg(sc, 6) - 12 : d, s % 4 == 0 ? 6 : 5, 0);
            tr->s[s].bnd = (int8_t)rnd(2, 6);
            if (s && rnd(0, 15) == 0) tr->s[s].rat = 2;
            if (s && rnd(0, 5) == 0) { tr->s[s].met = 2; tr->s[s].mph = (int8_t)rnd(0, 1); }
        }
        t_gates(tr, t, 0.9f);
        break;
    }
    case 1: {                                        /* the pad: one voice led through the four chords, slowly */
        int d = c[0] + 2 * rnd(1, 2);
        tr->div = 4;
        for (b = 0; b < 4; b++) { d = ctone(sc, c[b], d, 0); tput(tr, t, b * 4, deg(sc, d), 5, -1); }
        t_gates(tr, t, 2.0f);
        for (b = 0; b < 4; b++) tr->s[b * 4].len = 12;
        break;
    }
    case 2: {                                        /* the arp, in eighths: the mode's colours, an odd length */
        static const int8_t LN[5] = {5, 6, 7, 7, 9};
        static const int8_t POOL[7] = {0, 2, 4, 6, 8, 9, 11};   /* root, 3rd, 5th, 7th, 9th, 3rd up, 5th up */
        int set[5], n = rnd(4, 5), i, j, shape = rnd(0, 3), len = LN[rnd(0, 4)], lift = KIT(t, 0).p[1] < 200.0f ? 12 : 0;
        int8_t cell[16];
        for (i = 0; i < n; i++) {                    /* distinct, sorted */
            int x, dup;
            do { x = POOL[rnd(0, 6)]; dup = 0; for (j = 0; j < i; j++) if (set[j] == x) dup = 1; } while (dup);
            set[i] = x;
        }
        for (i = 1; i < n; i++) for (j = i; j > 0 && set[j - 1] > set[j]; j--) { int x = set[j]; set[j] = set[j - 1]; set[j - 1] = x; }
        for (s = 0; s < len; s++) {
            int k;
            switch (shape) {
            case 0: k = s % n; break;                               /* up */
            case 1: k = s % (2 * n - 2); if (k >= n) k = 2 * n - 2 - k; break;   /* up and down */
            case 2: k = s % 2 ? 1 + (s / 2) % (n - 1) : 0; break;   /* the root between the others (Chime) */
            default: k = (s * 3) % n; break;                        /* leaping thirds of the cell */
            }
            cell[s] = (int8_t)set[k];
        }
        tr->div = 2;
        for (s = 0; s < len; s++) {
            if (s && rnd(0, 3) == 0) continue;       /* gaps: room to breathe */
            tput(tr, t, s, deg(sc, cell[s]) + lift + (shape == 2 && s % 2 == 0 && rnd(0, 1) ? -12 : 0), s == 0 ? 7 : (s % 4 == 0 ? 6 : 5), (s % 2) ? 2 : -2);
            tr->s[s].bnd = (int8_t)rnd(2, 5);
            if (rnd(0, 19) == 0) tr->s[s].rat = 2;
            if (rnd(0, 6) == 0) tr->s[s].prob = 75;
            if (s && tr->s[s].pit <= 19 && rnd(0, 7) == 0) { tr->s[s].pit = (int8_t)(tr->s[s].pit + 12); tr->s[s].met = 2; tr->s[s].mph = 1; }
        }
        tr->len = (uint8_t)len;
        t_gates(tr, t, 0.8f);
        break;
    }
    default:
        if (rnd(0, 9) < 4) break;                    /* often nothing: the arp alone is enough */
        if (rnd(0, 3)) {                             /* a sad slow line in eighths: falling, a step at a time */
            int d = rnd(4, 7), pd = -99, n = rnd(3, 4), k, at = 0;
            tr->div = 2;
            for (k = 0; k < n && at < STEPS; k++) {
                int ch = c[(at * 2 / 8) & 3], nd = mel_pick(1, 9, (float)(d - (k > n / 2 ? 1 : 0)), d, pd, ch, ch, at % 4 == 0);
                pd = d; d = nd;
                tput(tr, t, at, deg(sc, d) + 12, 4, rnd(-2, 2));
                at += rnd(3, 5);
            }
            t_gates(tr, t, 1.6f);
        } else {                                     /* a second arp, slower and shorter: three notes in 10 or 7 */
            int len = rnd(0, 1) ? 10 : 7, k;
            tr->div = 2;
            for (k = 0; k < 3; k++) {
                int at = (k * len) / 3;
                tput(tr, t, at, deg(sc, c[0] + 2 * k + (k == 2 ? 2 : 0)) + 12, 4, k - 1);
            }
            tr->len = (uint8_t)len;
            t_gates(tr, t, 1.2f);
        }
        break;
    }
}

static void t_minimal(track_t *tr, int t)
{
    int sc = t_sc, s, len = STEPS;
    if (t == 1 || t == 2) {                          /* the cell; H a step longer: it drifts a step a loop */
        int up = t == 2 && rnd(0, 2) == 0 ? 12 : 0;   /* the copy now and then an octave up */
        if (!t_all) t_harmony(1);
        len = t_clen + (t == 2);
        for (s = 0; s < t_clen; s++)
            if (t_cell[s] != -99) tput(tr, t, s, deg(sc, t_cell[s]) + up, s == 0 ? 6 : 5, t == 1 ? -2 : 2);
        tr->len = (uint8_t)len;
        t_gates(tr, t, 0.8f);
        return;
    }
    if (t == 0) {                                    /* the pulse: eighths on the root, then the second chord */
        int ev = rnd(0, 2) ? 2 : 4;
        for (s = 0; s < STEPS; s += ev) {
            int c = s < 8 ? t_ch[0] : t_ch[1], d = deg(sc, c);
            if (d > 7) d -= 12;
            tput(tr, t, s, d + (s % 8 == 4 && rnd(0, 2) == 0 ? 7 : 0), s % 8 ? 3 : 4, 0);
        }
        tr->len = STEPS;
        t_gates(tr, t, 0.7f);
        return;
    }
    {   /* a second cell in an odd length, two or three notes high */
        static const int8_t LN[4] = {5, 7, 9, 11};
        int n = rnd(2, 3), k;
        len = LN[rnd(0, 3)];
        for (k = 0; k < n; k++) {
            int at = rnd(0, len - 1);
            tput(tr, t, at, deg(sc, t_ch[0] + 2 * rnd(0, 2)) + 12, rnd(3, 5), rnd(-1, 1) * 3);
        }
        tr->len = (uint8_t)len;
        t_gates(tr, t, 0.9f);
    }
}

static void dput(track_t *tr, int t, int s, int pit, int vol, int pan, int met, int mph)
{
    tput(tr, t, s, pit, vol, pan);
    tr->s[s].met = (int8_t)met; tr->s[s].mph = (int8_t)mph;
}

/* DRONE (2.2): a quarter note a step, lengths 16, 15, 13, 11 (they meet again only after hundreds of bars), and
 * most notes only in one round of two or four: S turns between the fifth and a third or sixth, H sings four
 * colours, one a round (52 quarters a turn), P glints rarely. So nothing comes back for minutes. */
static void t_drone(track_t *tr, int t)
{
    static const int8_t COL[6][4] = {{2, 1, 2, 4}, {6, 4, 2, 1}, {1, 2, 4, 6}, {4, 3, 2, 1}, {8, 6, 4, 2}, {2, 4, 1, 0}};
    int sc = t_sc, len = STEPS, s, k;
    tr->div = 4;
    switch (t) {
    case 0:                                          /* the root, now and then a step aside and back */
        tput(tr, t, 0, deg(sc, 0), 5, 0);
        if (rnd(0, 1)) dput(tr, t, 8, deg(sc, rnd(0, 1) ? 5 : 3) - 12, 4, 0, 4, rnd(1, 3));
        if (rnd(0, 1)) dput(tr, t, 12, deg(sc, 4) - 12, 4, 0, 4, 3);
        break;
    case 1:                                          /* the fifth, then a third or a sixth: one each round */
        len = 15;
        dput(tr, t, 0, deg(sc, 4), 5, -2, 2, 0);
        dput(tr, t, rnd(5, 8), deg(sc, rnd(0, 1) ? 2 : 5), 4, -2, 2, 1);
        break;
    case 2: {                                        /* four colours, one a round */
        const int8_t *cl = COL[rnd(0, 5)];
        int at = rnd(0, 3);
        len = 13;
        for (k = 0; k < 4; k++) {
            dput(tr, t, at, deg(sc, cl[k]) + 12, 4, 2, 4, k);
            at = (at + rnd(3, 4)) % len;
            while (tr->s[at].on) at = (at + 1) % len;
        }
        break;
    }
    default:                                         /* a glint, high, rarely */
        len = 11;
        for (k = 0; k < 3; k++) {
            int at = rnd(0, len - 1);
            if (tr->s[at].on) continue;
            dput(tr, t, at, deg(sc, 2 * rnd(0, 3)) + 12, 3, rnd(-3, 3), 4, rnd(0, 3));
            tr->s[at].prob = 70;
        }
        break;
    }
    tr->len = (uint8_t)len;
    t_gates(tr, t, 2.0f);
    for (s = 0; s < len; s++) if (tr->s[s].on) tr->s[s].len = 12;   /* as long as it goes */
}

static void t_track(int t)
{
    track_t *tr = &S.pat[Q.cur_slot].t[t];
    int s;
    t_harmony(0);
    if (!lab_synth(KIT(t, 0).p)) {                   /* a drum kit still: this track gets its synths */
        t_kit(t, SHAPE(t == 0 ? 1 : 0, 0).tune);
        S.kown[Q.cur_slot] = 1;
        kit_send_slot(Q.cur_slot);
    }
    for (s = 0; s < STEPS; s++) tr->s[s].on = 0;
    tr->len = STEPS;
    tr->div = 1;
    switch (tonal()) {
    case TS_MELODY: t_melody(tr, t); break;
    case TS_MINIMAL: t_minimal(tr, t); break;
    default: t_drone(tr, t); break;
    }
    if (t == NTRK - 1) t_all = 0;                    /* (the roll of everything is through) */
}

static void t_kit_all(int only)
{
    int t, key = only < 0 ? rnd(-5, 6) : SHAPE(only == 0 ? 1 : 0, 0).tune;
    if (only < 0) { t_harmony(1); t_all = 1; }
    if (tonal() == TS_DRONE && only < 0) key = rnd(-5, 2);          /* drones sit low */
    for (t = 0; t < NTRK; t++) if (only < 0 || only == t) t_kit(t, key);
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

    if (tonal()) { t_track(i); return; }         /* MELODY, MINIMAL, DRONE: synths only (2.2) */
    tr->div = 1;                                   /* a drum genre: back to 16ths (2.5.4: after DRONE, a quarter note
                                                    * a step, the tracks stayed four times slower) */
    if (i == 3 && lab_synth(KIT(3, 0).p)) {        /* a synth on P: a line, not percussion */
        const srecipe_t *r = syn_find();
        static const srecipe_t PLAIN = {R_EUCLID, SC_PENT, "", {0, 0}, 0, {1, 1}, {0, 0}, {1, 1}, 0, -1, 1, 1};
        syn_line(tr, r ? r : &PLAIN);
        if (st->swing) for (s = 1; s < STEPS; s += 2) if (tr->s[s].on) tr->s[s].dly = st->swing;
        return;
    }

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


static const int8_t KIT_TO[NTRK][4] = {{2, 3, 0, 1}, {1, 0, 3, 2}, {1, 3, 0, 0}, {2, 3, 0, 1}};

void rnd_kit(int only)                     /* a style's kit: each channel's four slots */
{
    const style_t *st = &STYLES[SET.rnd_style % NSTYLES];
    int i, slot;
    if (tonal()) { t_kit_all(only); S.kown[Q.cur_slot] = 1; kit_send_slot(Q.cur_slot); return; }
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
    if (only < 0) rnd_synth_kit();               /* now and then a synth on P (2.2) */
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
        v.on = 1; v.prob = 100; v.met = 1; v.fill = 0;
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
        v = *m; v.on = 1; v.vol = (int8_t)arg; v.prob = 100; v.met = 1; v.rat = 1; v.dly = 0; v.fill = 0;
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
