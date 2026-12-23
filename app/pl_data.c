/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the constant tables, transcribed from PlayLoop's main.lua: the 48 factory sounds,
 * the sound lab's value specs, the punch-in effects and the randomizer's eight styles. */
#include "pl_app.h"

/* family, name, then wave, freq, oAtk, oDec, mMode, mRate, mAmt, fMode, nFreq, nQ, nShape, nAtk,
 * nDec, mix, dist, eqFreq, eqGain, level */
const factory_t LAB_F[] = {
    {'K', "kick", {0, 52, 0, 0.45f, 0, 0.1f, 30, 0, 3000, 0.7f, 0, 0, 0.03f, 0.08f, 0.35f, 90, 3, 1}},
    {'K', "long kick", {0, 46, 0, 1.4f, 0, 0.16f, 20, 0, 2000, 0.7f, 0, 0, 0.02f, 0.04f, 0.2f, 60, 3, 1}},
    {'K', "zap kick", {1, 55, 0, 0.5f, 0, 0.5f, 44, 0, 2000, 0.7f, 0, 0, 0.02f, 0, 0.5f, 100, 2, 0.9f}},
    {'K', "tom", {0, 95, 0, 0.6f, 0, 0.25f, 12, 0, 1500, 0.7f, 0, 0, 0.03f, 0.06f, 0.15f, 0, 0, 0.9f}},
    {'K', "punch", {0, 55, 0, 0.5f, 0, 0.06f, 36, 0, 4000, 0.7f, 0, 0, 0.015f, 0.12f, 0.45f, 100, 2, 1}},
    {'K', "sub", {0, 42, 0, 1, 0, 0.2f, 12, 0, 1000, 0.7f, 0, 0, 0.01f, 0, 0.1f, 50, 4, 1}},
    {'K', "hard kick", {0, 58, 0, 0.35f, 0, 0.04f, 48, 1, 2500, 1, 0, 0, 0.01f, 0.1f, 0.85f, 120, 3, 0.85f}},
    {'K', "click kick", {1, 70, 0, 0.18f, 0, 0.02f, 30, 2, 5000, 0.8f, 0, 0, 0.005f, 0.2f, 0.2f, 0, 0, 1}},
    {'K', "low tom", {0, 75, 0, 0.7f, 0, 0.3f, 10, 0, 1200, 0.7f, 0, 0, 0.03f, 0.05f, 0.1f, 0, 0, 0.95f}},
    {'K', "fm kick", {0, 50, 0, 0.4f, 1, 75, 0.6f, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.3f, 0, 0, 0.95f}},
    {'K', "boom", {0, 38, 0, 2.5f, 0, 0.3f, 18, 0, 800, 0.7f, 0, 0, 0.05f, 0.03f, 0.25f, 60, 4, 1}},
    {'K', "grit kick", {2, 50, 0, 0.4f, 0, 0.08f, 30, 0, 3000, 0.7f, 0, 0, 0.02f, 0.05f, 0.9f, 200, 3, 0.8f}},
    {'S', "snare", {1, 185, 0, 0.22f, 0, 0.12f, 8, 2, 1800, 0.8f, 0, 0, 0.3f, 0.55f, 0.3f, 220, 3, 0.9f}},
    {'S', "clap", {0, 200, 0, 0.05f, 0, 0.1f, 0, 1, 1300, 1.8f, 2, 0, 0.35f, 1, 0.3f, 1200, 3, 1}},
    {'S', "rim", {0, 430, 0, 0.07f, 1, 1180, 0.2f, 2, 3000, 0.8f, 0, 0, 0.04f, 0.2f, 0.5f, 0, 0, 0.9f}},
    {'S', "dirty", {0, 165, 0, 0.3f, 2, 2500, 0.3f, 0, 6000, 0.9f, 1, 0, 0.28f, 0.5f, 0.55f, 200, 2, 0.85f}},
    {'S', "crisp", {1, 190, 0, 0.15f, 0, 0.05f, 6, 2, 2500, 0.7f, 0, 0, 0.25f, 0.65f, 0.25f, 6000, 3, 0.9f}},
    {'S', "brush", {0, 200, 0, 0.05f, 0, 0.05f, 0, 1, 4000, 0.6f, 1, 0.03f, 0.25f, 0.95f, 0.1f, 0, 0, 1.4f}},
    {'S', "snap", {0, 1200, 0, 0.02f, 0, 0.01f, 12, 1, 2200, 2.5f, 0, 0, 0.06f, 0.9f, 0.2f, 0, 0, 0.9f}},
    {'S', "big clap", {0, 200, 0, 0.05f, 0, 0.1f, 0, 1, 1100, 1.5f, 2, 0, 0.6f, 1, 0.35f, 1500, 3, 1}},
    {'S', "lofi", {1, 220, 0, 0.12f, 2, 1500, 0.4f, 0, 3000, 0.8f, 0, 0, 0.18f, 0.6f, 0.7f, 800, 4, 0.8f}},
    {'S', "tight", {1, 240, 0, 0.08f, 0, 0.03f, 10, 2, 3500, 0.9f, 0, 0, 0.09f, 0.55f, 0.4f, 0, 0, 0.9f}},
    {'S', "noise hit", {0, 200, 0, 0.02f, 0, 0.01f, 0, 0, 5000, 0.7f, 0, 0, 0.35f, 1, 0.6f, 0, 0, 0.75f}},
    {'S', "trap snare", {1, 210, 0, 0.18f, 0, 0.04f, 14, 1, 4500, 0.9f, 0, 0, 0.22f, 0.7f, 0.45f, 5000, 4, 0.85f}},
    {'H', "hat", {0, 5300, 0, 0.06f, 1, 7900, 0.5f, 2, 7500, 1.2f, 0, 0, 0.08f, 0.7f, 0, 9000, 3, 0.7f}},
    {'H', "open hat", {0, 5300, 0, 0.5f, 1, 7900, 0.5f, 2, 7500, 1.2f, 0, 0, 0.6f, 0.7f, 0, 9000, 3, 0.65f}},
    {'H', "shaker", {0, 1000, 0, 0.01f, 0, 0.1f, 0, 1, 5500, 1.6f, 1, 0.02f, 0.1f, 1, 0, 0, 0, 0.8f}},
    {'H', "ride", {0, 3100, 0, 1.2f, 1, 4770, 0.6f, 2, 6000, 1, 0, 0, 0.7f, 0.3f, 0, 8000, 2, 0.5f}},
    {'H', "fm hat", {0, 6000, 0, 0.04f, 1, 9200, 0.7f, 2, 8000, 1, 0, 0, 0.05f, 0.75f, 0, 10000, 3, 0.7f}},
    {'H', "tick", {0, 8000, 0, 0.015f, 0, 0.01f, 0, 2, 9000, 1, 0, 0, 0.02f, 0.9f, 0, 0, 0, 0.75f}},
    {'H', "pedal", {0, 5300, 0, 0.04f, 1, 7900, 0.5f, 1, 7000, 1.5f, 0, 0.005f, 0.12f, 0.75f, 0, 0, 0, 0.85f}},
    {'H', "crash", {0, 3700, 0, 1.8f, 1, 5900, 0.8f, 2, 5000, 0.8f, 0, 0.005f, 1.8f, 0.75f, 0.1f, 9000, 3, 0.45f}},
    {'H', "tambo", {0, 7000, 0, 0.02f, 1, 9500, 0.4f, 1, 9000, 2, 2, 0, 0.15f, 0.9f, 0, 0, 0, 0.7f}},
    {'H', "air hat", {0, 1000, 0, 0.01f, 0, 0.1f, 0, 2, 9500, 0.7f, 0, 0, 0.07f, 1, 0, 0, 0, 0.95f}},
    {'H', "metal", {2, 3200, 0, 0.3f, 1, 4510, 1.2f, 1, 6500, 3, 0, 0, 0.2f, 0.4f, 0.2f, 0, 0, 0.55f}},
    {'H', "dust hat", {0, 5000, 0, 0.05f, 2, 8000, 0.6f, 1, 6000, 1.2f, 0, 0, 0.07f, 0.8f, 0.5f, 0, 0, 0.6f}},
    {'P', "cowbell", {1, 540, 0, 0.35f, 1, 800, 0.25f, 1, 800, 1, 0, 0, 0.01f, 0, 0.35f, 800, 4, 0.7f}},
    {'P', "conga", {0, 220, 0, 0.35f, 0, 0.08f, 7, 0, 2500, 0.7f, 0, 0, 0.02f, 0.06f, 0.1f, 0, 0, 0.9f}},
    {'P', "zap", {2, 300, 0, 0.3f, 0, 0.35f, 40, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.3f, 0, 0, 0.6f}},
    {'P', "clave", {0, 1800, 0, 0.09f, 0, 0.02f, 5, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.2f, 0, 0, 0.8f}},
    {'P', "bongo", {0, 330, 0, 0.2f, 0, 0.05f, 5, 0, 2500, 0.7f, 0, 0, 0.01f, 0.05f, 0.1f, 0, 0, 0.9f}},
    {'P', "blip", {1, 880, 0, 0.08f, 0, 0.01f, 12, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.2f, 0, 0, 0.7f}},
    {'P', "laser", {2, 1200, 0, 0.25f, 0, 0.25f, 48, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.3f, 0, 0, 0.55f}},
    {'P', "bell", {0, 660, 0, 0.9f, 1, 1520, 0.8f, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0, 0, 0, 0.95f}},
    {'P', "wood", {1, 1050, 0, 0.06f, 0, 0.01f, 4, 1, 1500, 2, 0, 0, 0.01f, 0.05f, 0.2f, 0, 0, 0.85f}},
    {'P', "timbale", {1, 420, 0, 0.4f, 0, 0.05f, 5, 1, 3000, 1, 0, 0, 0.05f, 0.25f, 0.2f, 0, 0, 0.8f}},
    {'P', "rise", {0, 180, 0, 0.5f, 0, 0.4f, -24, 0, 2000, 0.7f, 0, 0, 0.01f, 0, 0.2f, 0, 0, 0.8f}},
    {'P', "glitch", {2, 2000, 0, 0.05f, 2, 6000, 1.5f, 1, 3000, 4, 0, 0, 0.04f, 0.5f, 0.8f, 0, 0, 0.6f}},
    /* 2.2: synth voices (VOICE synth). wave 3, freq (a C), attack, decay, MACHINE (dual pulse tone bits chord), colour, sub,
     * filter, cutoff, reso, envelope (octaves), glide, filter decay, noise, drive, eq hz, eq db, level */
    {'T', "rubber", {3, 65.41f, 0, 0.55f, 0, 0.32f, 0.45f, 0, 280, 2.4f, 3.2f, 0, 0.16f, 0, 0.35f, 90, 3, 0.85f}},
    {'T', "acid", {3, 65.41f, 0, 0.4f, 0, 0.12f, 0, 0, 230, 7.5f, 4.5f, 0.06f, 0.2f, 0, 0.55f, 0, 0, 0.8f}},
    {'T', "sync", {3, 130.81f, 0.004f, 1.1f, 0, 0.9f, 0.2f, 0, 3800, 1.3f, 1.2f, 0.03f, 0.45f, 0, 0.3f, 2500, 3, 0.8f}},
    {'T', "reese", {3, 65.41f, 0.01f, 1.6f, 0, 0.5f, 0.35f, 0, 700, 1.6f, 1.2f, 0.1f, 0.9f, 0, 0.5f, 0, 0, 0.85f}},
    {'T', "brass", {3, 130.81f, 0.025f, 1, 2, 0.62f, 0, 0, 5000, 0.8f, 1, 0, 0.35f, 0, 0.25f, 1800, 2, 0.85f}},
    {'T', "bell", {3, 523.25f, 0, 2.4f, 2, 0.9f, 0, 0, 9000, 0.7f, 0, 0, 1, 0, 0, 0, 0, 0.9f}},
    {'T', "fm bass", {3, 65.41f, 0, 0.45f, 2, 0.48f, 0.35f, 0, 1800, 1.2f, 1.5f, 0, 0.12f, 0, 0.45f, 0, 0, 0.9f}},
    {'T', "e.piano", {3, 261.63f, 0.002f, 1.6f, 2, 0.3f, 0, 0, 4500, 0.7f, 0.5f, 0, 0.7f, 0, 0.1f, 0, 0, 0.95f}},
    {'T', "pad", {3, 130.81f, 0.7f, 4, 1, 0.3f, 0.25f, 0, 1100, 1.4f, 1.2f, 0, 2.5f, 0.03f, 0.15f, 3000, 2, 0.9f}},
    {'T', "stab", {3, 130.81f, 0, 0.4f, 1, 0.55f, 0.2f, 0, 1500, 3.2f, 2.6f, 0, 0.16f, 0, 0.35f, 0, 0, 0.85f}},
    {'T', "chip", {3, 523.25f, 0, 0.3f, 3, 0.68f, 0.3f, 0, 12000, 0.7f, 0, 0, 0.2f, 0, 0, 0, 0, 0.7f}},
    {'T', "grit", {3, 65.41f, 0, 0.5f, 3, 0.95f, 0.5f, 0, 1900, 3, 2.2f, 0, 0.2f, 0, 0.6f, 0, 0, 0.85f}},
    /* 2.7: the CHORD machine (4): colour the chord (n / 20: CHORDS), sub its voicing (n / 6) */
    {'T', "dub chord", {3, 130.81f, 0, 0.5f, 4, 0.6f, 0, 0, 520, 2.6f, 2.4f, 0, 0.18f, 0, 0.3f, 0, 0, 0.9f}},
    {'T', "jazz keys", {3, 130.81f, 0.003f, 1.4f, 4, 0.55f, 0.6666667f, 0, 1300, 0.8f, 1.3f, 0, 0.6f, 0, 0.1f, 0, 0, 0.9f}},
    {'T', "warm pad", {3, 130.81f, 0.6f, 4, 4, 0.75f, 0.8333333f, 0, 800, 1, 1, 0, 2.5f, 0.02f, 0.1f, 0, 0, 0.95f}},
};
const int LAB_NF = (int)(sizeof LAB_F / sizeof LAB_F[0]);

/* ------------------------------------------------------------ the sound lab's values */
static const char *const L_WAVE[] = {"sine", "tri", "saw", "synth"};   /* synth (2.2): the voice of PL_SYNTH */
static const char *const L_SWAVE[] = {"dual", "pulse", "tone", "bits", "chord"};
/* the CHORD machine (2.7): the names of pl_engine.c's CHORDS and voicings */
const char *const CHORD_NAME[ENG_NCHORD] = {"5", "maj", "min", "sus2", "sus4", "6", "min6", "7", "maj7", "min7", "9", "maj9",
    "min9", "add9", "maj7#11", "min11", "13", "maj13", "min13", "dim7", "4ths"};
const char *const VOICING_NAME[ENG_NVOICING] = {"close", "inv 1", "inv 2", "inv 3", "open", "wide", "bass"};
static const char *const L_MOD[] = {"sweep", "fm", "noise"};
static const char *const L_FILT[] = {"low", "band", "high"};
static const char *const L_SHAPE[] = {"exp", "linear", "clap"};
#define ST12 1.0594631f            /* 2^(1/12) */
#define ST6 1.1224620f             /* 2^(1/6) */
/* rate and amount: per mod mode (sweep, fm, noise) */
static const labp_t RATE_ALT[3] = {
    {5, "RATE", "speed of the mod", 0, 0, 0.005f, 1.5f, 1.15f, 0, 0, 1, 0},
    {5, "RATE", "speed of the mod", 0, 0, 20, 12000, ST6, 0, 0, 0, 0},
    {5, "RATE", "speed of the mod", 0, 0, 20, 12000, ST6, 0, 0, 0, 0},
};
static const labp_t AMT_ALT[3] = {
    {6, "AMOUNT", "depth of the mod", 0, 0, -48, 72, 0, 1, 0, 3, 0},
    {6, "AMOUNT", "depth of the mod", 0, 0, 0, 3, 0, 0.05f, 0, 2, 0},
    {6, "AMOUNT", "depth of the mod", 0, 0, 0, 3, 0, 0.05f, 0, 2, 0},
};
const labp_t LABP[ENG_NPARAM] = {
    {0, "WAVE", "sine, triangle, saw, or a synth", L_WAVE, 4, 0, 3, 0, 0, 0, 6, 0},
    {1, "PITCH", "body frequency in hz", 0, 0, 20, 9000, ST12, 0, 0, 0, 0},
    {2, "ATTACK", "fade in of the body", 0, 0, 0.001f, 0.3f, 1.25f, 0, 1, 1, 0},
    {3, "DECAY", "length of the body", 0, 0, 0.01f, 4, 1.12f, 0, 0, 1, 0},
    {4, "MOD", "pitch sweep, fm or noise", L_MOD, 3, 0, 2, 0, 0, 0, 6, 0},
    {5, "RATE", "speed of the mod", 0, 0, 0, 0, 0, 0, 0, 0, RATE_ALT},
    {6, "AMOUNT", "depth of the mod", 0, 0, 0, 0, 0, 0, 0, 0, AMT_ALT},
    {7, "FILTER", "noise filter type", L_FILT, 3, 0, 2, 0, 0, 0, 6, 0},
    {8, "CUTOFF", "noise filter in hz", 0, 0, 60, 16000, ST6, 0, 0, 0, 0},
    {9, "RESO", "filter resonance", 0, 0, 0.3f, 6, 1.12f, 0, 0, 5, 0},
    {10, "SHAPE", "noise envelope", L_SHAPE, 3, 0, 2, 0, 0, 0, 6, 0},
    {11, "ATTACK", "fade in of the noise", 0, 0, 0.001f, 0.3f, 1.25f, 0, 1, 1, 0},
    {12, "DECAY", "length of the noise", 0, 0, 0.005f, 4, 1.12f, 0, 0, 1, 0},
    {13, "NOISE", "body to noise", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {14, "DRIVE", "saturation", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {15, "EQ HZ", "eq band in hz", 0, 0, 40, 12000, ST6, 0, 0, 0, 0},
    {16, "EQ DB", "eq boost or cut", 0, 0, -12, 12, 0, 1, 0, 4, 0},
    {17, "LEVEL", "volume of the sound", 0, 0, 0, 1.5f, 0, 0.05f, 0, 2, 0},
};
/* the edit grid: five columns along the signal path (indexes into LABP, 255 = empty) */
const uint8_t LAB_COLS[5][4] = {
    {0, 1, 2, 3}, {4, 6, 5, 255}, {13, 7, 8, 9}, {10, 11, 12, 255}, {15, 16, 14, 17},
};
const char *const LAB_COLNAME[5] = {"OSC", "MOD", "NOISE", "ENV", "OUT"};

/* a synth voice's 18 values (2.2): the same places, read as a synth (VOICE back to saw: a drum again) */
const labp_t LABP_S[ENG_NPARAM] = {
    {0, "VOICE", "a drum or a synth", L_WAVE, 4, 0, 3, 0, 0, 0, 6, 0},
    {1, "NOTE", "the note it plays", 0, 0, 16, 4200, ST12, 0, 0, 7, 0},
    {2, "ATTACK", "fade in", 0, 0, 0.001f, 2, 1.25f, 0, 1, 1, 0},
    {3, "DECAY", "length of the note", 0, 0, 0.02f, 8, 1.12f, 0, 0, 1, 0},
    {4, "MACHINE", "saws, pulses, fm tone, bits, chord", L_SWAVE, 5, 0, 4, 0, 0, 0, 6, 0},
    {5, "COLOR", "detune then sync, width, fm or crush", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {6, "SUB", "an octave below", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {7, "FILTER", "low, band or high pass", L_FILT, 3, 0, 2, 0, 0, 0, 6, 0},
    {8, "CUTOFF", "filter in hz", 0, 0, 40, 16000, ST6, 0, 0, 0, 0},
    {9, "RESO", "filter resonance", 0, 0, 0.5f, 12, 1.12f, 0, 0, 5, 0},
    {10, "ENV", "filter envelope, octaves", 0, 0, -4, 6, 0, 0.25f, 0, 8, 0},
    {11, "GLIDE", "slide into the next note", 0, 0, 0.005f, 1, 1.25f, 0, 1, 1, 0},
    {12, "F.DECAY", "length of the filter envelope", 0, 0, 0.01f, 4, 1.12f, 0, 0, 1, 0},
    {13, "NOISE", "noise into the filter", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {14, "DRIVE", "saturation", 0, 0, 0, 1, 0, 0.05f, 0, 2, 0},
    {15, "EQ HZ", "eq band in hz", 0, 0, 40, 12000, ST6, 0, 0, 0, 0},
    {16, "EQ DB", "eq boost or cut", 0, 0, -12, 12, 0, 1, 0, 4, 0},
    {17, "LEVEL", "volume of the sound", 0, 0, 0, 1.5f, 0, 0.05f, 0, 2, 0},
};
const labp_t LABP_C[2] = {
    {5, "CHORD", "which chord, on the note", 0, 0, 0, 1, 0, 0.05f, 0, 9, 0},
    {6, "VOICING", "how its notes are laid out", 0, 0, 0, 1, 0, 0.16666667f, 0, 10, 0},
};
const uint8_t LAB_COLS_S[5][4] = {
    {0, 1, 4, 5}, {6, 13, 11, 255}, {7, 8, 9, 10}, {2, 3, 12, 255}, {15, 16, 14, 17},
};
const char *const LAB_COLNAME_S[5] = {"OSC", "MORE", "FILTER", "ENV", "OUT"};

/* ------------------------------------------------------------ punch-in effects */
static const float L_REP[] = {1, 2, 3, 4, 6, 8};
static const float L_ROLL[] = {1, 2, 3, 4, 6};
static const float L_REV[] = {1, 2, 4, 8, 16};
static const float L_ECHO[] = {1, 2, 3, 4, 6};
static const float L_SWEEP[] = {32, 16, 8, 4, 2};
static const char *const T_SWEEP[] = {"2 bar", "1 bar", "1/2", "1/4", "1/8"};
static const float L_GATE[] = {2, 4.0f / 3.0f, 1, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f};
static const char *const T_GATE[] = {"1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T"};
const fxdef_t FXDEF[NFXK] = {
    /* name     label      kind lo   hi    list    n  txt      unit     bi sg d1  def  engine */
    {"REPEAT", "length",  0, 0, 0, L_REP, 6, 0, "/16", 0, 0, 0, 2, 0},
    {"ROLL", "ratchet",   0, 0, 0, L_ROLL, 5, 0, "x", 0, 0, 0, 1, 0},
    {"HALF", "tape",      1, -24, 0, 0, 0, 0, "st", 0, 0, 0, -12, 0},
    {"SKIP", "chance",    1, 10, 100, 0, 0, 0, "%", 0, 0, 0, 50, 0},
    {"REVERSE", "length", 0, 0, 0, L_REV, 5, 0, "/16", 0, 0, 0, 4, FXE_REV},
    {"TAPE", "brake",     1, 0.1f, 2.0f, 0, 0, 0, "s", 0, 0, 1, 0.6f, FXE_TAPE},
    {"ECHO", "time",      0, 0, 0, L_ECHO, 5, 0, "/16", 0, 0, 0, 3, FXE_ECHO},
    {"SPEW", "feedback",  1, 0, 125, 0, 0, 0, "%", 0, 0, 0, 90, FXE_SPEW},   /* 1.1: replaces GATE */
    {"FILTER", "cutoff",  1, -100, 100, 0, 0, 0, "", 1, 0, 0, -60, 0},
    {"SWEEP", "rate",     0, 0, 0, L_SWEEP, 5, T_SWEEP, "", 0, 0, 0, 8, FXE_SWEEP},
    {"CRUSH", "grit",     1, 0, 100, 0, 0, 0, "%", 0, 0, 0, 18, FXE_CRUSH},
    {"FUZZ", "gain",      1, 0, 100, 0, 0, 0, "%", 0, 0, 0, 50, FXE_FUZZ},
    {"RING", "pitch",     2, 30, 2000, 0, 0, 0, "hz", 0, 0, 0, 220, FXE_RING},
    {"FM", "amount",      1, 2, 100, 0, 0, 0, "%", 0, 0, 0, 25, 0},
    {"PITCH", "shift",    1, -24, 24, 0, 0, 0, "st", 0, 1, 0, 12, 0},
    {"MORPH", "depth",    1, 0, 100, 0, 0, 0, "%", 0, 0, 0, 100, 0},
    /* 2.8: on no key until one is given them */
    {"MUTE", "fade",      1, 0, 2, 0, 0, 0, "s", 0, 0, 1, 0, FXE_MUTE},
    {"GATE", "chop",      0, 0, 0, L_GATE, 6, T_GATE, "", 0, 0, 0, 1, FXE_GATE},
    {"CLIMB", "a beat",   1, -12, 12, 0, 0, 0, "st", 0, 1, 0, 4, 0},
};
