/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the app's state and its modules. One instance, plain globals: the main loop owns
 * all of it; the audio interrupt only ever sees the engine (pl_engine.c). */
#ifndef PL_APP_H
#define PL_APP_H
#include <stdint.h>
#include "pl_engine.h"
#include "pl_math.h"

#define STEPS 16
#define SLOTS 16
#define NTRK 4
#define NUSER 32
#define NAME_N 12

/* ------------------------------------------------------------ the platform (pl_platform.h) */
/* logical buttons (the FM-1's printed labels) */
enum { B_FX, B_SCL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC,
       B_OCTDN, B_OCTUP, NBTN };
/* logical encoders */
enum { E_SELECT, E_ALGO, E_PRESETS, E_K1, E_K2, E_K3, E_K4, NENC };
#define NKEYS 27                         /* note keys, 0 = F3 .. 26 = G5 */

typedef struct {
    uint32_t buttons;                    /* bit per B_* (held) */
    uint32_t keys;                       /* bit per note key (held) */
    int16_t enc[NENC];                   /* clicks since the last frame, + = clockwise */
    uint16_t master;                     /* MASTER pot 0..1023 */
    uint8_t battery;                     /* 0 (nearly empty) .. 3 bars, 4 a USB host, 255 unknown (2.8.1) */
    uint8_t usb;                         /* a host is connected */
} pl_input_t;

/* LED levels, one per control: 41 = 14 buttons then 27 keys */
enum { LED_OFF, LED_GLOW, LED_MID, LED_BREATH, LED_ON };
#define NLEDS (NBTN + NKEYS)
extern uint8_t pl_leds[NLEDS];

/* ------------------------------------------------------------ steps and patterns */
/* a step in 8 bytes (2.9; before: a byte a value, 13): each value has room beyond its range, and nothing but the main
 * loop touches the steps (a write reads and writes the whole word). The song's format is another matter: step_pack */
typedef struct {
    uint32_t on : 1;                     /* a note is set */
    int32_t vol : 5, len : 5;            /* 1..8, 1..12 */
    int32_t pit : 8, bnd : 5, bln : 5;   /* -24..39, -8..8, 1..12 */
    int32_t snd : 3;                     /* 0..3 */
    int32_t dly : 4, pan : 5;            /* 0..7 (eighths of a step late), -4..4 */
    int32_t met : 4, mph : 4;            /* plays on loop mph of every met */
    int32_t prob : 8;                    /* 10..100 % */
    int32_t rat : 4;                     /* ratchet: 1, 2, 3, 4 or 6 hits inside the step (1.1) */
    uint32_t fill : 2;                   /* 0 as ever; 1 FILL: plays only in a fill, 2 NO FILL: not in one (2.9) */
    uint32_t spare : 1;                  /* always 0 (undo compares whole steps) */
} step_t;
_Static_assert(sizeof(step_t) == 8, "step_t: 8 bytes");
extern const int8_t RATCHETS[5];

typedef struct {
    step_t s[STEPS];
    uint8_t len, div;                    /* 1..16 steps; 1, 2, 4 sixteenths per step, DIV_32: two steps a sixteenth */
} track_t;
#define DIV_32 0x82                      /* 1/32 (1.4; older firmware loads it as 1/16) */
static inline int trk_div(const track_t *t) { return t->div == 2 || t->div == 4 ? t->div : 1; }  /* sixteenths a step */
static inline int trk_mul(const track_t *t) { return t->div == DIV_32 ? 2 : 1; }                 /* steps a sixteenth */
static inline int trk_note(const track_t *t) { return t->div == DIV_32 ? 32 : 16 / trk_div(t); } /* 1/n */

/* punch-in effects. Two numbers since 2.8: the KEY (0..NFX-1, the white keys: held, amount, lane, LFO target, ALGORITHM)
 * and the EFFECT on it (FX_*), fx_of(key), any of NFXK; a new song has the first sixteen in this order */
#define NFX 16
enum { FX_REP, FX_ROLL, FX_HALF, FX_SKIP,
       FX_REV, FX_TAPE, FX_ECHO, FX_SPEW,
       FX_FILTER, FX_SWEEP, FX_CRUSH, FX_FUZZ,
       FX_RING, FX_FM, FX_PITCH, FX_MORPH,
       FX_MUTE, FX_GATE, FX_CLIMB, NFXK };

typedef struct { uint16_t mask; uint8_t amt[NFX]; } fxstep_t;   /* a recorded lane step: amounts 0..255 */

typedef struct {
    track_t t[NTRK];
    fxstep_t fx[STEPS];
    uint8_t fx_len;                      /* the punch-in lane's length in its steps, 0: 16 (2.5.4) */
    uint8_t fx_div;                      /* its clock: a step is 2^fx_div 16ths (0..3: 1/16 .. 1/2) */
    uint8_t lfo_off[3];                  /* the song's LFOs that pause in this pattern: a bit each (2.9) */
} pattern_t;

/* ------------------------------------------------------------ sounds */
typedef struct { char name[NAME_N]; float p[ENG_NPARAM]; } sound_t;
typedef struct { int8_t tune, dec, tone, to; } shape_t;        /* -12..12, -8..8, -10..10, 0..3 */

typedef struct { char fam; const char *name; float p[ENG_NPARAM]; } factory_t;
extern const factory_t LAB_F[];
extern const int LAB_NF;

/* ------------------------------------------------------------ effects table */
typedef struct {
    const char *name, *label;            /* "REPEAT", "LENGTH" */
    uint8_t kind;                        /* 0 list, 1 linear, 2 exponential */
    float lo, hi;
    const float *list; uint8_t nlist;
    const char *const *txt;              /* list values as text */
    const char *unit;                    /* after the number */
    uint8_t bi, sign, dec1;              /* filter: low/high; show the sign; one decimal */
    float def;
    uint16_t eng;                        /* the engine's mask bit, 0 = the sequencer plays it */
} fxdef_t;
extern const fxdef_t FXDEF[NFXK];

/* ------------------------------------------------------------ LFOs (1.5): one for all tracks, one per track */
enum { LS_SINE, LS_TRI, LS_RAMP, LS_SQUARE, LS_SH, LS_DRIFT, LS_HIT, NLSHAPE };
/* 2.2: after the effects the synth's own values (a synth's notes only; older firmware reads them as MORPH) */
enum { SY_MACHINE, SY_COLOR, SY_SUB, SY_NOISE, SY_GLIDE, SY_RESO, SY_FENV, SY_DRIVE, NSYT };
enum { LT_OFF, LT_LEVEL, LT_PITCH, LT_PAN, LT_DELAY, LT_DECAY, LT_TONE, LT_CHANCE, LT_FX, LT_SYN = LT_FX + NFX,
       NLTGT = LT_SYN + NSYT };
#define NLFOG (NTRK + 1)                 /* the LFO groups: 0 all tracks; 1..4 K S H P */
#define NLFOS 4                          /* LFOs in each group (2.2; before: one) */
#define NLFO (NLFOG * NLFOS)
#define LFO_N(g, s) ((g) * NLFOS + (s))  /* group g's LFO s */
#define NLRATE 8                         /* 1/16 1/8 1/4 1/2 1 2 4 8 bars, always on the tempo */
typedef struct { uint8_t shape, rate, tgt; int8_t dep; } lfo_t;   /* tgt LT_*; dep -100..100 */

/* ------------------------------------------------------------ the song state (saved) */
typedef struct {
    uint8_t vol, comp, drive, verb;      /* 0..100; verb 101..200: SPACE 1..100 (2.2; older firmware: ROOM 100) */
    uint8_t pre;                         /* the reverb's own page (2.7): pre-delay 0..100, 100 as built in */
    int8_t cut, tone;                    /* its low cut -10..10 (2.5 octaves down, 1.5 up); dark -10 .. 10 bright; 0 as before */
} mix_t;

typedef struct {                         /* 1.3: a track's place in the mix (song-wide) */
    uint8_t lev;                         /* 0..100, 100 = as before */
    int8_t pan;                          /* -8..8 */
    uint8_t drive, verb;                 /* 0..100: its own drive, its reverb send (100 = as before) */
} tmix_t;

typedef struct {
    pattern_t pat[SLOTS];
    uint8_t song[SLOTS];                 /* 0 = empty position, else pattern 1..16 */
    uint8_t song_on;
    uint8_t bpm;
    float fxamt[NFX];                    /* crank positions 0..1 */
    uint8_t fxkey[NFX];                  /* the effect on each key (2.8) */
    mix_t mix;
    float morph;                         /* 0..1, song-wide */
    /* 1.1: every pattern has its own kit; kown[n]: pattern n has one (else it takes the kit in use
     * the first time it plays or is shown) */
    shape_t shape[SLOTS][NTRK][4];
    sound_t kit[SLOTS][NTRK][4];
    uint8_t kown[SLOTS];
    uint8_t swing;                       /* 50 straight .. 75: every second 16th comes late */
    uint8_t rep[SLOTS];                  /* song: how often each position plays, 1..8 */
    tmix_t tmix[NTRK];                   /* the track mixer (MIX, a track key held) */
    lfo_t lfo[NLFO];                     /* 1.5: the LFOs (song-wide) */
    uint8_t fill_every;                  /* 2.9: the last of every 2, 4, 8, 16 bars is a fill; 0: only by hand */
} song_t;

/* the kit of the pattern in use */
#define KIT(ch, snd) (S.kit[Q.cur_slot][(ch)][(snd)])
#define SHAPE(ch, snd) (S.shape[Q.cur_slot][(ch)][(snd)])

typedef struct {                         /* a channel's runtime */
    uint8_t mute;
    int pos, loop, shown, apos;
    step_t last;                         /* the next note: values a new step gets */
} chan_t;

#define PL_NPAL 7                        /* colour palettes, each plain and inverted (pl_platform.h has the colours) */
#define PL_OWN PL_NPAL                   /* SET.palette: the player's own two colours (2.6.2), not inverted */

typedef struct {                         /* settings (saved with the user sounds) */
    uint8_t palette, invert, leds, sync, swing_view, rnd_style, rnd_density, lib_open;
    uint8_t own[2][3];                   /* the own colours, text and back: hue 0..71, saturation 0..20, light 0..20 */
    uint8_t screen_safe;                 /* 1: the panel at 12 MHz (C held at power-on toggles it) */
    uint8_t usb_only;                    /* 1: the device's own output is silent while a computer records over USB */
    uint8_t map_ch;                      /* the MIDI map's channel (2.6): 0 off, 1..16 */
    uint8_t notes_out;                   /* MIDI notes out over USB (2.5.4): 0 off, 1 a channel per track (1-4), 2 GM drums on 10 */
    uint8_t pat_now;                     /* a picked pattern: 0 at the bar line, 1 at the next step (2.5.4) */
    uint8_t algo;                        /* what ALGORITHM turns: a key's effect, ALGO_MORPH (15) the morph (2.6), 16: key 16 when
                                          * something else than MORPH is on it (2.8) */
    uint8_t notes_ch;                    /* notes in (MIDI IN jack, USB from a computer): 0 off, else the channel 1..16 */
} settings_t;

extern song_t S;                         /* the working song */
extern chan_t CH[NTRK];
extern settings_t SET;
/* the Sync knob's order on the screen: OFF, MIDI IN, PULSE, BT OUT, BT IN (SET.sync: 0 off, 1 pulse, 3 MIDI IN, 4 BT OUT, 5 BT IN) */
#ifdef PL_LINK
/* the Link build: OFF, MIDI IN, PULSE, LINK AP (the FM-1 is the access point), LINK WIFI (a network it joined before) */
#define SYNC_LINK_AP 6
#define SYNC_LINK_WIFI 7
#define SYNC_IS_LINK(s) ((s) == SYNC_LINK_AP || (s) == SYNC_LINK_WIFI)
static const uint8_t SYNC_ORDER[5] = {0, 3, 1, 6, 7};
#define SYNC_TOP 4
#else
static const uint8_t SYNC_ORDER[5] = {0, 3, 1, 4, 5};
#define SYNC_TOP (plat_bt_avail() ? 4 : 2)
#endif
static inline int sync_pos(int s) { int i; for (i = 0; i < 5; i++) if (SYNC_ORDER[i] == s) return i; return 0; }
extern sound_t USER[NUSER];
extern uint8_t user_used[NUSER];

/* ------------------------------------------------------------ the sequencer (pl_seq.c) */
typedef struct {
    int playing;
    int cur;                             /* track 0..3 */
    int cur_slot;                        /* pattern 0..15 */
    int queued;                          /* -1 none */
    int song_pos;
    int run_from;
    uint32_t tick_count;
    uint32_t next_sample;
    float frac;
    uint32_t look;                       /* samples ahead */
    uint32_t beat_at;
    int bar_shown;                       /* 0..15, the bar position of the last scheduled step */
    int hold_mode, hold_start;
    /* punch-in */
    uint8_t fx_live[NFX];                /* held now */
    uint8_t fx_on[NFX];                  /* what the sequencer plays at this step */
    float fx_use[NFX];
    uint16_t live_bits, shown_bits;
    int focus_fx;                        /* the effect the knobs bend, -1 */
    int rec_arm, erasing;
    int lane_pop[STEPS];
    /* step animation and hit times */
    uint32_t hit_at[NTRK][STEPS];
    int slot_pop;
    int capture;
    int sync_silent;
    int solo;                            /* the solo track, -1 none (1.1) */
    int song_left;                       /* bars the song position still plays */
    int live_skip[NTRK];                 /* live recording put a note on this tick: not twice (-1) */
    /* the last scheduled ticks, for live recording: when they sound, which pattern, each track's step */
    uint32_t ring_t[16];
    int8_t ring_slot[16], ring_pos[16][NTRK];
    int ring_head;
    /* evolve (the RANDOM page's generative mode): live variations over the pattern, never saved unless kept */
    int ev_amt;                          /* 0 off .. 100 */
    int ev_every;                        /* 0..3: a new variation every 1, 2, 4, 8 bars */
    int ev_face;                         /* the die in the header, 1..6 */
    int ev_fill;                         /* this bar is a fill */
    uint8_t fill_held, fill;             /* a fill held: FILL_* a bit each; this step is in a fill (held, the bar's turn, evolve's) */
    int ev_slot;                         /* the pattern the variation belongs to */
    struct { int8_t op, arg; } ev[NTRK][STEPS];
} seq_t;
extern seq_t Q;

void seq_init(void);
void seq_start(void);
void seq_stop(void);
void seq_toggle(void);
void seq_schedule(uint32_t extra);       /* call often: schedules notes up to Q.look ahead */
extern uint32_t seq_stop_at;             /* stop the sequencer at this 16th (the browser's WAV), 0 never */
void seq_apply_fx(void);                 /* live / recorded fx to the engine, every frame */
float seq_step_samples(void);
/* an outside MIDI clock (Sync FOLLOW, BT FOLLOW; the platform's main loop hands in F8 FA FB FC with their time) */
void seq_clock_in(uint8_t st, uint32_t at);
int seq_following(void);
float seq_ext_bpm(void);                 /* the followed tempo, 0 while no clock comes */
#ifdef PL_LINK
/* Ableton Link (the Link build's platform, firmware/playloop/fm1_radio.c): the session's timeline, its tempo and its
 * start / stop; pl_seq.c places each step at its sixteenth there (SYNC LINK) */
int plat_lk_on(void);                    /* Link runs (Wi-Fi up, an address) */
int plat_lk_peers(void);
float plat_lk_bpm(void);                 /* the session's tempo, 0 not running */
void plat_lk_set_bpm(float bpm);
int plat_lk_playing(void);               /* the session's start / stop */
void plat_lk_set_playing(int on);
int plat_lk_bar_at(int now, uint32_t *at);   /* a run's step 0: the next bar line (now: alone, at once); its sample */
int plat_lk_step_at(uint32_t k, uint32_t *at);   /* step k of the run: its sample */
void plat_lk_enable(int on, int ap);
void plat_save_user_later(void);         /* (pl_ui.c) the settings saved once stopped and idle */     /* SYNC LINK: the Wi-Fi (ap: the FM-1 the access point) and Link */
void plat_lk_caption(char *out, int n);  /* the setup page's line: the network, the session */
uint32_t plat_lk_state(void);            /* changes when that line would */
uint8_t *plat_radio_rec(int *n);         /* the Wi-Fi's record, kept with the settings (pl_store.c) */
int plat_radio_rec_dirty(void);          /* it changed since asked: save the settings */
#endif
void seq_trigger(int ch, const step_t *st, uint32_t when, float vm);
#define SEQ_NO_PIT (-128)
#define PIT_LO (-24)                     /* a step's note, semitones (2.2: up to +39, what its 6 bits hold) */
#define PIT_HI 39
#define KEYS_RANGE 60                    /* the keyboard: five octaves either way (OCT -3..+3) */
void seq_hit_pit(int p);                /* the next audition / live note at this pitch (the keyboard) */
void seq_audition(int ch, int snd);
int ch_silent(int ch);
#define VIZ_MSG (26 + 2 * NFX)
int seq_viz(uint8_t *m);                 /* the visuals' message (the viewer page), up to VIZ_MSG bytes */
void seq_hit_vol(int v);                 /* the next pad hits at volume v 1..8 (0: the track's own) */
void seq_step_put(int ch, int pos);      /* step input: the hit into that step of the pattern in use */
int seq_live_pad(int ch);                /* REC: a pad lands on the nearest step of its track; 1 = placed */                   /* muted, or quiet because another track plays solo */
void seq_enter_slot(int n, int before);  /* pattern n comes up: a pattern without a kit takes before's */
uint32_t seq_swing_of(uint32_t tick);    /* how late that tick plays, samples */
static inline int fx_of(int key) { return S.fxkey[key & 15]; }   /* the effect on a key */
void fx_swap(int key, int d);            /* another effect on it (PRESETS, 2.8) */
#define ALGO_MORPH 15
int algo_key(void);                      /* the key ALGORITHM turns, -1: the morph */
float fx_value(int k);                   /* held: live position, else recorded or live */
float fx_value_of(int k, float a);
int fx_list_index(int k, float a);
void fx_text(int k, char *buf, int cap);
float fx_algo_amount(int k, float v);
extern uint32_t lane_t;                  /* 16ths since this pattern began: the punch-in lane's own clock (2.5.4) */
extern int lane_shown;                   /* the lane's step now (its playhead) */
extern int algo_k;                       /* the effect ALGORITHM has on now (2.6), -1 none */
extern float algo_a;                     /* its amount 0..1 (the effect's own scale) */   /* ALGORITHM at v (0..1, on above 0): the effect's amount, deeper as it turns */
int fx_bend(int k, float delta);         /* move an effect's macro; 1 = a list value changed */
uint16_t fx_engine_mask(uint16_t bits);

/* steps */
step_t step_default(int ch);
void step_place(int idx);                /* a note from CH[cur].last */
int cond_index(const step_t *st);        /* 0..6 in COND */
void cond_set(step_t *st, int c);
extern const int8_t COND[7][2];
/* a step's FILL mark (2.9): one place with the loops, KNOB 4 on STEP: -2 NO FILL, -1 FILL, 0 always, 1..6 as COND */
int when_get(const step_t *st);
void when_set(step_t *st, int w);
static inline int step_asleep(const step_t *st, int fill) { return fill ? st->fill == 2 : st->fill == 1; }
int pattern_has_fill(int slot);
enum { FILL_KEY = 1, FILL_GRID = 2, FILL_MIDI = 4 };   /* who holds it */

/* sounds */
void verb_default(void);                 /* the reverb page's three as before 2.7 */
int verb_pre_ms(void);                  /* what they come to, for the reverb in use (OFF: ROOM's) */
int verb_cut_hz(void);
int mix_verb(void);                     /* the reverb, -100 (SPACE) .. 100 (ROOM) */
void kit_send(int ch, int snd);          /* a sound of the pattern in use to the engine */
void kit_send_slot(int n);               /* pattern n's kit */
void kit_send_all(void);                 /* every pattern's kit */
void kit_default(void);
sound_t lab_factory(int n);
#define LAB_TONE 4                       /* the synth voices' family (T, 2.2) */
int lab_first(int fam);                  /* first factory sound of a family 0..3, LAB_TONE */
int lab_family(char f);
void lab_changed(int ch, int snd);       /* a value moved: mark, send, audition */
void lab_dice(int ch, int snd, int strength);   /* 1 nudge, 2 mix, 3 wild */
void lab_roll(int ch, int snd);                  /* the kit dice: one slot, wide */
void lab_revert(int ch, int snd);
void lab_stash_drop(void);                       /* another song: what VOICE kept aside is not its */
int lab_store_user(int ch, int snd, int slot);  /* -1: no free slot */
int lab_browse(int ch, int snd, int dir);       /* PRESETS: next / previous sound; returns the list index */
void lab_browse_name(int ch, int snd, char *buf, int cap);
int lab_browse_tag(int ch, int snd, char *tag, int cap);

/* the sound lab's 18 values */
typedef struct {
    uint8_t k;                           /* index in sound_t.p */
    const char *name, *info;
    const char *const *list; uint8_t nlist;
    float lo, hi, mul, add; uint8_t zero;
    uint8_t fmt;                         /* 0 hz, 1 ms, 2 pct, 3 semitones, 4 db, 5 one decimal, 6 list, 7 note,
                                            8 signed, one decimal, 9 a chord, 10 its voicing */
    const void *alt;                     /* per mod mode (rate, amount) */
} labp_t;
extern const labp_t LABP[ENG_NPARAM], LABP_S[ENG_NPARAM];   /* a drum's, a synth's (2.2) */
extern const labp_t LABP_C[2];           /* the CHORD machine's COLOR and SUB (2.7) */
extern const char *const CHORD_NAME[], *const VOICING_NAME[];
static inline int lab_chord(const float *p) { return p[0] > 2.5f && p[4] > 3.5f; }
extern const uint8_t LAB_COLS[5][4], LAB_COLS_S[5][4];       /* the edit grid: 255 = empty */
extern const char *const LAB_COLNAME[5], *const LAB_COLNAME_S[5];
static inline int lab_synth(const float *p) { return p[0] > 2.5f; }   /* a synth voice (2.2) */
static inline const labp_t *lab_rows(const float *p) { return lab_synth(p) ? LABP_S : LABP; }
int lab_col(int ch, int snd, int col, int i);          /* the value in that place of the edit grid, 255 empty */
const char *lab_colname(int ch, int snd, int col);
const char *lab_rowname(int ch, int snd, int k);
void lab_set(int ch, int snd, int k, int d);
void lab_text(int ch, int snd, int k, char *buf, int cap);
float lab_frac(int ch, int snd, int k, int *bipolar);

/* shape (tune, decay, tone, morph target) */
void shape_adjust(int ch, int snd, int row, int d);
void shape_text(int ch, int snd, int row, char *buf, int cap);

/* the randomizer */
typedef struct { const char *name; } style_info_t;
extern const int NSTYLES;
const char *style_name(int i);
void rnd_track(int ch);
void rnd_kit(int only);                  /* -1 every channel */
void rnd_new_cuts(void);
/* evolve: the bar line (from the sequencer), the step a track plays now (the pattern's, varied), keep */
void ev_bar(uint32_t bar);
const step_t *ev_step(int ch, const track_t *tr, int play, int len);
int ev_save_new(void);                  /* the variation into the next empty pattern: its slot, -1 none, -2 no room */
int ev_keep(void);                       /* the variation into the pattern; 1 = there was one */
int ev_any(void);                 /* a roll of everything: new hard edits shared by all tracks */

/* undo */
enum { U_NONE, U_TRACK, U_PATTERN, U_SOUND, U_SONG, U_LANE, U_RANDOM, U_LFO };
void undo_touch(int kind, int a, int b); /* before an edit of that target */
const track_t *undo_track_base(int slot, int trk);
void undo_break(void);                   /* the next touch starts a step of its own */   /* the copy before the run of edits on it still going, or 0 */
void undo_tick(void);                    /* every frame: settle what changed */
int undo_undo(char *label, int cap);
int undo_redo(char *label, int cap);
void undo_reset(void);

/* patterns, song */
int pattern_has_notes(int slot);
void pattern_clear(int slot);
void pattern_copy(int dst, int src);
void track_clear(int slot, int ch);
void song_new(void);                     /* an empty song: demo pattern in 1 */
void mix_send(void);
void lfo_default(void);                  /* every LFO off: sine, a bar, depth 50 */
int lfo_any(void);                       /* an LFO aims at something */
int lfo_of_track(int ch);                /* 1 an LFO plays on this track (one of its own or one for all) */
int lfo_group_on(int g);                 /* the LFOs of group g that run in this pattern: a bit each */
int lfo_aimed(int n);                    /* LFO n has a target and a depth (whether it pauses here or not) */
int lfo_paused(int n);                   /* LFO n pauses in the pattern in use (2.9) */
void lfo_pause(int n, int on);
int lfo_tgt_shown(int n, int t);        /* ... and offered now (the synth's values: only with a synth on the track) */
int lfo_tgt_ok(int n, int t);            /* LFO n may aim at t (a track's own: what one track can do) */
float lfo_wave(int n, float pos);        /* LFO n's wave at pos (steps since the start), -1..1 */
float seq_pos_now(void);                 /* where the music is now, in steps; -1 stopped */
int lfo_hit_every(const lfo_t *l);       /* per hit: a new value every 1..4 hits */
extern const uint8_t LFO_RATE[NLRATE];   /* a cycle, in steps */
void tmix_default(void);                 /* every track as before: full level, centre, no drive, full send */

/* persistence (pl_store.c) */
int store_song_size(void);
int store_song_encode(uint8_t *buf, int cap);
int store_song_decode(const uint8_t *buf, int n);
int store_snap(void);                    /* the song encoded for the viewer page: its length (<0: none) */
const uint8_t *store_snap_bytes(void);
int store_slot_raw(int slot);            /* library slot 1..16 into the blob as it lies: its length, 0 empty, <0 bad */
int store_user_raw(void);                /* the user sounds and settings into the blob: its length */
uint8_t *store_upload(void);             /* the blob to fill from the viewer page (no autosave until _end) */
void store_upload_end(void);
int store_blob_max(void);
int store_user_encode(uint8_t *buf, int cap);
int store_user_decode(const uint8_t *buf, int n);

/* misc */
extern pl_rng_t RNG;
extern uint32_t frame;                   /* UI frames since boot */
extern uint32_t now_ms;
void toast(const char *msg);

#endif
