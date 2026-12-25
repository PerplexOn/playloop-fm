/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the sound engine (port of PlayLoop's tonic C engine).
 * Four drum channels (K S H P), four sounds each, sample-accurate events from the main loop
 * (a lock-free ring), and the master chain: duck, crush, ring, fuzz, filter, echo, spew, reverb,
 * tape stop / reverse, drive, compressor, soft clip.
 * Threading: eng_render runs in the audio interrupt; everything else is called from the main loop. */
#ifndef PL_ENGINE_H
#define PL_ENGINE_H
#include <stdint.h>

#define ENG_NCH 4
#define ENG_NSND 4
#define ENG_NPARAM 18
#define ENG_NBANK 16                   /* one kit per pattern */

/* master fx mask bits (as the original engine) */
enum {
    FXE_ECHO = 1, FXE_CRUSH = 2, FXE_TAPE = 4, FXE_REV = 8, FXE_SPEW = 16, FXE_RING = 64,
    FXE_FUZZ = 128, FXE_MUTE = 256, FXE_SWEEP = 512, FXE_GATE = 1024
};

typedef struct {
    uint32_t time;              /* engine clock, samples */
    uint8_t ch, snd, mto, kind; /* kind 0 note, 1 duck, 2 sync pulse */
    uint8_t bank;               /* the pattern whose kit plays it */
    uint8_t smk;                /* 2.2: an LFO on the synth's values: two SY_* + 1, 4 bits each (in the padding) */
    int8_t smv[2];              /* their amounts, -100..100 */
    float vol, pitch, decmul, modamt, modrate, pan, xfm, tone, mamt;
} eng_event_t;

void eng_init(float sample_rate);
float eng_sr(void);
uint32_t eng_now(void);                            /* samples rendered so far */

int eng_push(const eng_event_t *e);
void eng_synth_mod(int k0, int v0, int k1, int v1);   /* the next eng_trigger: LFOs on a synth's values (SY_* + 1, 0 none) */                /* 0: the queue was full */
void eng_trigger(int ch, int snd, uint32_t when, float vol, float pitch, float decmul, float modamt,
                 float modrate, float pan, float xfm, float tone, int morph_to, float morph_amt, int bank);
/* where the kits live: sound (bank, ch, snd) is at base + ((bank * 4 + ch) * 4 + snd) * stride, its 18 values
 * at offset; read when a note fires (NULL: the factory kit) */
void eng_set_kit_source(const void *base, int stride, int offset);
void eng_sync_pulse(uint32_t when);
void eng_midi_clock(uint32_t when, uint8_t st);    /* MIDI clock out: F8 / FA at that sample (plat_midi_rt) */
void eng_midi_clock_stop(void);                    /* drop the queued ones, send FC */
void eng_midi_note(uint32_t when, uint32_t len, uint8_t ch, uint8_t note, uint8_t vel);   /* a note out (2.5.4) */

/* master: mask, crank filter -1..1, tempo, per-effect values */
void eng_set_fx(int mask);
void eng_set_filter(float f);
void eng_set_tempo(float bpm);
void eng_set_capture(int on);
void eng_set_fx_values(float crush01, float tape_sec, int rev_16ths, float fuzz01, int echo_16ths,
                       float spew_fb01, float ring_hz, int sweep_16ths, uint32_t anchor, float samples_per_16th);
void eng_set_gate(float mute_sec, float gate_16ths);   /* MUTE's fade; GATE's length, open for its first half */
void eng_set_verb(float pre01, float cut_oct, float tone11);   /* the reverb's page: pre-delay 1 (as built in) .. 0, its low cut
                                                   up or down in octaves, dark -1 .. 1 bright; 1, 0, 0: as before 2.7 */
#define ENG_NCHORD 21
#define ENG_NVOICING 7
int eng_chord(float color, float sub, int8_t *o);  /* the CHORD machine's notes (up to 6, semitones), how many */
void eng_set_mix(float vol_gain, float comp01, float drive01, float verb01);
void eng_set_track(int ch, float gain, float pan, float drive01, float send01);   /* the track mixer: level as a
                                                   gain, pan -1..1, its own drive, its reverb send */
void eng_track_peaks(float *p);                    /* ENG_NCH peaks since the last call (after level and pan) */
void eng_set_master(float gain);                   /* the MASTER pot, 0..1 (applied last) */
float eng_master_now(void);
float eng_master_sm(void);                         /* where it stands: it follows the pot smoothly (about 11 ms) */
/* MASTER moves between the engine and the DAC (USB OUT switched): the DAC's gain while the engine's is on its way, so
 * that the two together are the pot's level all along (#16: the DAC opened at once, the engine was still full) */
#define ENG_HAND 40                                /* halves of 128 it lasts: 116 ms, ten times that smoothing */
static inline float eng_hand_gain(float total, float m) { return m <= total || m < 0.0001f ? 1.0f : total / m; }
void eng_set_stems(int on);                         /* 1: keep each track's voices apart (USB STEMS) */
const float *eng_stem(int c);                      /* track c, mono, the last eng_render call's frames */
int eng_sync_out(void);                            /* 1: the left channel carries sync pulses */
void eng_set_sync_out(int on);                     /* left: sync pulses, right: drums mono */
void sync_apply(void);   /* SET.sync + headphones -> the engine's sync output */

typedef struct { float out, gr, heat, verb, load_peak, load_avg; int over; } eng_meter_t;
void eng_meter(eng_meter_t *m);                    /* load since the last call (and the levels, kept) */
void eng_meter_levels(eng_meter_t *m);             /* peak levels since the last call (each frame) */
void eng_note_load(float busy_fraction);           /* the platform reports how long a render took */

/* render n stereo frames as float, -1..1 after the soft clip (before the MASTER gain) */
void eng_render(float *left, float *right, int n);

/* the sounds the sequencer and the UI expect (factory kit, for an empty start) */
extern const float ENG_FACTORY_KIT[ENG_NCH][ENG_NSND][ENG_NPARAM];

#endif
