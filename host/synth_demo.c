/* A listening demo of the synth voices (2.2): each T preset plays two bars over a kick and a hat, then the next.
 * Build: cc -O2 -std=gnu99 -I../app synth_demo.c ../app/pl_engine.c ../app/pl_data.c -lm -o /tmp/synth_demo
 * Run:   /tmp/synth_demo out.wav   (16-bit stereo, 44.1 kHz) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pl_app.h"
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }

#define SRATE 44100
#define STEP (SRATE * 60 / 120 / 4)               /* 16ths at 120 bpm */
static float kit[ENG_NBANK][ENG_NCH][ENG_NSND][ENG_NPARAM];

/* two bars of 16ths per kind: a note (semitones from the preset's C) or -99 for a rest, and a length */
static const int BASS[32] = {0, -99, 0, 12, -99, 0, 10, -99, 0, -99, 7, 0, -99, 3, 5, 7,
                             0, -99, 0, 12, -99, 0, 10, 12, -99, 15, 12, 10, 7, -99, 5, 3};
static const int LEAD[32] = {0, -99, -99, 7, -99, -99, 10, -99, 12, -99, 10, 7, -99, 5, -99, 3,
                             0, -99, -99, 7, -99, -99, 12, -99, 15, -99, 14, 12, -99, 10, 7, -99};
static const int SLOW[32] = {0, -99, -99, -99, -99, -99, -99, -99, 3, -99, -99, -99, -99, -99, -99, -99,
                             -2, -99, -99, -99, -99, -99, -99, -99, 5, -99, -99, -99, -99, -99, 7, -99};

static void put16(FILE *f, float x)
{
    int v = (int)(x * 32767.0f);
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    fputc(v & 255, f); fputc((v >> 8) & 255, f);
}

int main(int argc, char **argv)
{
    static float L[256], R[256];
    FILE *f;
    int t, nt = 0, frames = 0;
    if (argc < 2) return 1;
    f = fopen(argv[1], "wb");
    if (!f) return 1;
    fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data\0\0\0\0", 1, 44, f);
    eng_init(SRATE);
    memset(kit, 0, sizeof kit);
    eng_set_kit_source(kit, sizeof(float) * ENG_NPARAM, 0);
    eng_set_mix(1.0f, 0.3f, 0.0f, 0.25f);
    eng_set_master(0.9f);
    eng_set_track(0, 0.8f, 0, 0, 0);
    eng_set_track(2, 0.5f, 0.2f, 0, 0.1f);
    eng_set_track(3, 1.0f, 0, 0, 0.35f);
    memcpy(kit[0][0][0], LAB_F[0].p, sizeof kit[0][0][0]);          /* kick */
    memcpy(kit[0][2][0], LAB_F[24].p, sizeof kit[0][2][0]);         /* hat */
    for (t = 0; t < LAB_NF; t++) {
        const float *p = LAB_F[t].p;
        const int *seq;
        int s;
        if (LAB_F[t].fam != 'T') continue;
        memcpy(kit[0][3][0], p, sizeof kit[0][3][0]);
        seq = p[1] < 100.0f ? BASS : (p[2] > 0.3f ? SLOW : LEAD);
        fprintf(stderr, "T%02d %s\n", ++nt, LAB_F[t].name);
        for (s = 0; s < 32; s++) {
            uint32_t now = eng_now() + 16;
            int o;
            if (s % 4 == 0) eng_trigger(0, 0, now, 1.0f, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
            if (s % 2 == 1) eng_trigger(2, 0, now, s % 4 == 3 ? 0.8f : 0.4f, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
            if (seq[s] != -99) {
                float acc = (s % 8 == 0 || s % 8 == 3) ? 1.0f : 0.6f;     /* an accent on the filter, as Bend does */
                eng_trigger(3, 0, now, 0.9f, (float)seq[s], seq == SLOW ? 1.0f : 0.8f, acc, 1, 0, 0, 0, 0, 0, 0);
            }
            for (o = 0; o < STEP; o += 256) {
                int k = STEP - o < 256 ? STEP - o : 256, i;
                eng_render(L, R, k);
                for (i = 0; i < k; i++) { put16(f, L[i]); put16(f, R[i]); }
                frames += k;
            }
        }
    }
    {   /* ring out */
        int o;
        for (o = 0; o < SRATE * 2; o += 256) {
            int i;
            eng_render(L, R, 256);
            for (i = 0; i < 256; i++) { put16(f, L[i]); put16(f, R[i]); }
            frames += 256;
        }
    }
    {
        uint32_t d = (uint32_t)frames * 4, r = d + 36;
        fseek(f, 4, SEEK_SET); fwrite(&r, 4, 1, f);
        fseek(f, 40, SEEK_SET); fwrite(&d, 4, 1, f);
    }
    fclose(f);
    return 0;
}
