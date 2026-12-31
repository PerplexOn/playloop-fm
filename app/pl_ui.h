/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the interface (pl_ui.c input and pages, pl_draw.c pictures). */
#ifndef PL_UI_H
#define PL_UI_H
#include "pl_color.h"
#include "pl_app.h"

/* pages, in the order OCT- / OCT+ walk them */
enum { PG_STEP, PG_TRACK, PG_PITCH, PG_GROOVE, PG_SOUND, PG_SYNTH, PG_RANDOM, PG_FX, PG_MIX, PG_PATTERN, PG_SONG,
       PG_LIB, PG_SETUP, PG_LFO, PG_MIDI, PG_COLOR, PG_VERB, NPAGES };   /* (PG_TRACK: the TRACKS overview, HOME again from STEP) */

/* the black keys, left to right: tracks K S H P, sounds 1..4, MUTE, CLEAR, UNDO */
enum { BK_K, BK_S, BK_H, BK_P, BK_S1, BK_S2, BK_S3, BK_S4, BK_MUTE, BK_CLEAR, BK_UNDO, NBK };
extern const uint8_t WHITE_KEY[16];      /* note key index of white key n */
extern const uint8_t BLACK_KEY[NBK];     /* note key index of black key n */
int tracks_held(void);
int ui_lfo_sel(void);                    /* LFO: the one the knobs set (LFO_N(group, row)) */
int ui_lfo_grp(void);                    /* LFO: the tab, 0 all tracks, 1..4 K S H P (a track key held: that one) */
int ui_stepin(void);                     /* step input: REC on while it stands, on a step page or the keyboard */
int ui_stepin_pos(void);                 /* step input: the write position on the selected track */
int ui_lfo_row(void);                    /* LFO: the row in that tab, 0..3 */
int ui_lfo_pick(void);                   /* LFO: the one picked with K S H P (0: none, all tracks) */                   /* TRACKS: the track whose pad is held, -1 none */

enum { OV_NONE, OV_TEMPO, OV_MORPH, OV_PRESET, OV_ASK, OV_PICK };

typedef struct {
    int page;
    int sub;                             /* SYNTH: column 0..4 */
    int cursor;                          /* step 0..15 under the knobs */
    uint16_t held_steps;                 /* white keys held on a step page */
    uint32_t steps_t;                    /* since when (the first of them) */
    uint16_t step_had[1];
    int sel_slot;                        /* SONG: the selected position 0..15 */
    int lib_sel;                         /* LIB: the selected slot 0..15 */
    int fx_row;                          /* FX page: the row the knobs bend */
    int help;                            /* 0 = closed, else page 1.. */
    int overlay;
    uint32_t overlay_until;
    char toast[40];
    uint32_t toast_at;
    int toast_on;
    char ask_title[24], ask_a[32], ask_b[32];
    int ask_kind, ask_arg;
    /* hold-to-confirm actions (CLEAR, LIB load) */
    int hold_kind;                       /* 0 none */
    uint32_t hold_from;
    int hold_arg;
    float hold_frac;
    /* dice escalation */
    int16_t dice_n;                      /* dice taps in a row (1 nudge .. 3 wild), of: */
    int8_t dice_tag;                     /* -1 the sound dice; slot * 4 + track: the humanize dice (no RAM to spare) */
    uint32_t dice_at;
    uint32_t rolled_at;
    /* animations */
    int pop[STEPS], ghost[STEPS];
    float dt;                            /* seconds since the last frame (springs) */
    float kb_x[4], kb_v[4];              /* the knob bars, gliding to their values */
    int kb_page;
    float zh[3], zv[3];                  /* focus zones (header, knob bar, keystrip): heights on springs */
    uint32_t hdr_focus_t, kb_focus_t, ks_focus_t;   /* when each zone was last asked for */
    int kb_last, bk_last;                /* the knob turned last, the black key pressed last */
    int nav, nav_sel;                    /* the page map (HOME held): open, the slot picked */
    uint32_t ov_t0;                      /* when the current full-screen layer came up */
    uint32_t swap_t;                     /* a punch-in key got another effect, when (2.8) */
    float meter_pk[5];                   /* peak hold (MIX: level comp drive reverb, then the held track) */
    uint32_t meter_pk_t[5];
    float bpm_roll;
    int uboot_left;
    uint32_t last_edit;                  /* autosave: the song changed at this time */
    int dirty;
    uint32_t last_input;                 /* any key, button or encoder */
    int bg;                              /* a background autosave is running (store_bg_step) */
    uint32_t bg_try_at, prep_at;
    eng_meter_t meter;
    float meter_disp[5];
    uint8_t batt;                        /* the battery, as pl_input_t's (2.8.1) */
    char load_txt[24];
    int full_redraw;
    int pad_flash[NTRK];                 /* a track pad was hit: its letter flashes */
} ui_t;
extern ui_t U;

void ui_init(void);
void ui_frame(const pl_input_t *in);
enum { NAV_EMPTY = -1, NAV_TEMPO = -2, NAV_HELP = -3 };
extern const int8_t NAV_SLOT[16];         /* the page map: a page, the tempo, the help, or nothing */
const char *nav_info(int slot);           /* one line: what you do there */
const char *page_button(int p, int *twice); /* the button that goes to p; *twice: 1 its second press, 2 a pair */
const char *page_again(int p);            /* what pressing that button again does here, or "" */
int ui_fx_held(void);
float ui_algo_v(void);                  /* ALGORITHM on an effect: 0 off, up to 1 (2.6) */
int ui_keys(void);                      /* the keyboard is on (SCL again on PITCH) */
int ui_keys_oct(void);
int ui_keys_last(void);                 /* the last key it played, -1 */                    /* the FX button is down */
void ui_meter_feed(int r, float level);  /* a meter peak this frame: fast up, smooth fall, peak hold */
void ui_spring(float *x, float *v, float target, float omega, float dt);
void ui_draw(void);
void ui_leds(void);
uint32_t ui_touch_keys(int x, int y);       /* the key under a finger on the mirrored screen (bit), or 0 */
void ui_touch_at(int n, int x, int y);     /* n fingers down, the first at x, y: the colour wheel follows it */
void ui_touch_bend(int px);                 /* a finger's way up (px): a held punch-in's amount */
void ui_mark_dirty(void);
const char *page_name(int p);
int ui_rec_armed(void);

/* platform services the UI calls (pl_platform.h implements them per target) */
void plat_uboot(void);                   /* enter the update mode (never returns on the device) */
int plat_save_slot(int slot);            /* 0 = autosave, 1..16 library: write the working song; 0 ok */
int store_bg_start(void);                /* the autosave while playing: 0 started, 1 not now */
int store_bg_step(void);                 /* one flash page: 1 running, 0 done, <0 failed */
int store_bg_busy(void);
int store_prep_step(void);               /* stopped and idle: erase one sector ahead; 1 did */
int plat_load_slot(int slot);            /* read it back into S; 0 ok */
int store_autosave_is(int slot);         /* the autosave = library slot n (index only), 0 ok */
int plat_delete_slot(int slot);
int plat_slot_info(int slot, int *bpm, int *pats);   /* 1 = the slot holds a song */
int plat_save_user(void);                /* settings and user sounds */
const char *plat_version(void);
void plat_set_colours(uint16_t ink, uint16_t paper);   /* RGB565 */
void colours_apply(void);                  /* SET's palette to the screen */
int own_too_close(void);                   /* the own colours: 1, 2: too close to read, the text is shown black, white */
int own_sel(void);                         /* the one the COLORS page turns: 0 text, 1 back */
extern const uint8_t OWN_DEF[2][3];
int page_cell(int p);
/* the COLORS page: the wheel left (pl_color.h), the knobs' cards right, the two chips under the wheel */
#define OWN_CX 146
#define OWN_CH 46
#define OWN_CY(r) (18 + (r) * OWN_CH)
#define OWN_CHIPY 160
void plat_set_leds_level(int lv);        /* 0 off, 1 dim, 2 bright */
void plat_audio_stats(uint32_t *late, uint32_t *after_flash);   /* audio halves late since start; of those after a flash write */
void plat_set_screen_safe(int safe);    /* 1: the panel at 12 MHz (SAFE), 0: 60 MHz */
void plat_out_hand(float total, int start);   /* the pot's level, each frame; start: MASTER moves over now (2.8, #16) */
int plat_out_dac(void);                 /* 1: the DAC has a gain of its own */
void plat_out_gain(float g);              /* MASTER on the speaker and headphones alone (2.5.4: USB ONLY and STEMS
                                         * record the full mix); 0: the platform can't, the engine applies it */
void plat_set_usb_only(int mode);      /* 0 BOTH, 1 ONLY (speaker silent while USB records), 2 STEMS (6 channels),
                                         * 3 GRID (the port hosts a Launchpad; no computer meanwhile) */

/* the Launchpad: the target (USB host) */
/* Bluetooth MIDI (the --ble build; else plat_bt_avail() is 0): the FM-1 connects by itself to another FM-1
 * (FOMAJAM) and keeps the link; MIDI clock goes both ways over it */
int plat_bt_avail(void);
void plat_bt_enable(int on);
int plat_bt_state(void);                 /* 0 off, 1 starting, 2 looking, 3 connecting, 4 connected, 5 failed */
const char *plat_bt_peer(void);          /* the linked device's name ("" none) */
void plat_midi_rt(uint8_t st);           /* MIDI clock / start / stop out (from the audio interrupt): USB and Bluetooth */
int plat_grid_state(void);               /* 0 off, 1 looking for one, 2 connected */
const char *plat_grid_detail(void);
const char *plat_grid_why(void);
int plat_grid_model(void);               /* 0 Mini MK3 (or unknown), 1 Pro MK3, 2 Launchpad X, 3 a pad controller, 4 a monome grid, 5 an older Launchpad (S, Mini MK1) */
int plat_grid_cols(void);                /* a monome grid: 8 or 16 columns, 0 until it has answered */
void grid_mono_key(int x, int y, int down);   /* a monome key (pl_mono.h) */
const char *grid_pad_line(void);         /* a pad controller: what its last pad sent (SETUP shows it) */        /* the failed step, "" when none */     /* what the port sees, a short line for SETUP */
int plat_grid_room(void);                /* free output slots, USB-MIDI packets (0: not connected) */
void plat_grid_send(const uint8_t *msg, int n);   /* 3 bytes, or a SysEx F0 .. F7 */
/* the Launchpad: the app (pl_grid.c) */
void grid_event(uint8_t status, uint8_t d1, uint8_t d2);   /* a pad or button, from the target's main loop */
void grid_pump(void);                    /* the LEDs that changed, once a frame */
/* what its pads do (pl_ui.c) */
void ui_grid_step(int w);                /* a step of the current track: set / clear */
void ui_grid_track(int ch);
void ui_grid_pattern(int w);             /* a pattern: queued to the bar line while playing, at once when stopped */
void ui_grid_mute(int ch);
void ui_grid_len(int ch, int len);       /* a track's length, 1..16 (its pad held + a step) */
void ui_grid_fx(int k, int on);          /* a punch-in, held on any page */
void ui_fill(int who, int on);           /* a fill, held (FILL_*) */
void ui_grid_morph(int on, float level); /* morph held at level; off: back to where it was */
void ui_grid_amount(int on, float level);/* the held punch-in's amount at level; 0: let go (it stays), -1: let go, back */
void ui_grid_play(void);
void ui_grid_pad(int ch, int vel);       /* a track's sound, as its black key (REC armed: recorded); vel 1..8, 0: the track's own */
int ui_kit_out(int i, uint8_t *raw, int cap);   /* sound i (track * 4 + slot) of the pattern on screen, as bytes */
int ui_kit_in(int i, const uint8_t *raw, int n);  /* 1: taken */
void ui_kit_in_done(void);               /* the kit came in whole: play it */
/* songs from the viewer page (2.0.2), the bytes in the store's blob. kind 1: this song in place of the one in work,
 * 2: a backup over the whole library. Both ask on the screen first (ENV: yes); ui_xfer_state: 2 asking, 1 yes, 0 no */
int ui_xfer_ask(int kind, int len);
int ui_xfer_state(void);
int ui_xfer_slot(int slot, int len);     /* restore, once said yes: library slot 1..16 is this song (len 0: empty) */
int ui_xfer_user(int len);               /* restore: the user sounds and settings */
void ui_xfer_done(void);                 /* restore: that was all */
int ui_pattern_held(void);               /* PATTERNS: the pattern key held, -1 none */
void ui_notes_in(uint8_t status, uint8_t note, uint8_t vel);
int ui_map_in(uint8_t status, uint8_t d1, uint8_t d2);   /* the MIDI map (SET.map_ch): 1 taken, 0 not on its channel */   /* a note from MIDI IN or a computer (SET.notes_ch) */
extern uint8_t notes_last[3];            /* the last note in: note, velocity, track * 4 + sound + 1 (0: none yet) */
void ui_grid_padmode(void);              /* pad controller: toggle punch-ins / finger drumming */
void ui_grid_undo(int redo);             /* undo (0) or redo (1), as the FM-1's UNDO */
void ui_grid_patdice(void);              /* the whole pattern and the kit rolled, as ARP held on RANDOM */
void ui_grid_kitdice(void);              /* the whole kit rolled wide, as ENV held on SOUND */
void ui_grid_rec(void);                  /* REC on / off, as the FM-1's REC */
const uint8_t *ui_fx_pixels(void);       /* a punch-in's scene now, 24 x 24 (1 lit), or 0 (pl_draw.c) */
float ui_fx_clock(int fx);               /* its animation clock (pl_draw.c; NFX: the morph layer) */

#endif
