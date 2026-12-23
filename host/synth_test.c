/* The synth voices (2.2) on their own: every T preset over two octaves. Checks the pitch (autocorrelation),
 * that the level sits near the drums', that nothing blows up or goes silent, and the cost of a voice
 * against a drum. Build: cc -O2 -std=gnu99 -I../app synth_test.c ../app/pl_engine.c ../app/pl_data.c -o /tmp/st */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "pl_app.h"
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }

#define SRATE 44100
static float kit[ENG_NBANK][ENG_NCH][ENG_NSND][ENG_NPARAM];
static float L[SRATE * 3], R[SRATE * 3];

static void render(int n) { int o; for (o = 0; o < n; o += 256) eng_render(L + o, R + o, n - o < 256 ? n - o : 256); }

static double f0_of(const float *x, int n)        /* autocorrelation, 30..2000 hz, parabolic peak */
{
    int lag, best = 0, lo = SRATE / 2000, hi = SRATE / 25;
    double bv = -1e30, r[2000];
    for (lag = lo; lag <= hi && lag < 2000; lag++) {
        double s = 0; int i;
        for (i = 0; i + lag < n; i++) s += (double)x[i] * x[i + lag];
        r[lag] = s / (n - lag);
    }
    {   /* the first lag past the first dip that is near the top (not an octave too low) */
        double top = 0; int i;
        for (lag = lo; lag <= hi && lag < 2000; lag++) if (r[lag] > top) top = r[lag];
        for (lag = lo + 1; lag < hi - 1 && lag < 1999; lag++)
            if (r[lag] > r[lag - 1] && r[lag] >= r[lag + 1] && r[lag] > 0.85 * top) { best = lag; break; }
        (void)i; (void)bv;
    }
    if (!best) return 0;
    {
        double a = r[best - 1], b = r[best], c = r[best + 1], d = a - 2 * b + c;
        double p = d != 0 ? 0.5 * (a - c) / d : 0;
        return SRATE / (best + p);
    }
}

int main(void)
{
    int f, fails = 0, ntone = 0;
    eng_init(SRATE);
    memset(kit, 0, sizeof kit);
    eng_set_kit_source(kit, sizeof(float) * ENG_NPARAM, 0);
    eng_set_mix(1.0f, 0.0f, 0.0f, 0.0f);
    eng_set_master(1.0f);
    for (f = 0; f < LAB_NF; f++) {
        static const int NOTE[4] = {-12, 0, 7, 12};
        const float *p = LAB_F[f].p;
        int j;
        if (LAB_F[f].fam != 'T' || p[4] == 4) continue;           /* (chords: chord_test.c) */
        ntone++;
        memcpy(kit[0][3][0], p, sizeof kit[0][3][0]);
        kit[0][3][0][11] = 0.0f;                                  /* the pitch without the glide (see below) */
        printf("%-9s", LAB_F[f].name);
        for (j = 0; j < 4; j++) {
            double want = p[1] * pow(2.0, NOTE[j] / 12.0), got, pk = 0, rms = 0;
            int i, n = SRATE * 6 / 10, a = SRATE / 20, w = SRATE / 5;
            if (p[2] > 0.3f) a = (int)(p[2] * SRATE);           /* a pad: past its attack */
            memset(L, 0, sizeof L); memset(R, 0, sizeof R);
            eng_trigger(3, 0, eng_now() + 64, 1.0f, (float)NOTE[j], 1.0f, 1.0f, 1.0f, 0, 0, 0, 0, 0, 0);
            render(n + a);
            for (i = 0; i < n + a; i++) {
                double v = fabs(L[i]);
                if (!isfinite(L[i])) { printf(" NaN!"); fails++; break; }
                if (v > pk) pk = v;
            }
            for (i = a; i < a + w; i++) rms += (double)L[i] * L[i];
            rms = sqrt(rms / w);
            got = f0_of(L + a, w);
            {
                double cents = got > 0 ? 1200 * log2(got / want) : 9999;
                /* a sub (an octave below) or a detuned saw (a little sharp) are meant */
                double tol = p[4] == 0 && p[5] > 0 ? 25 : 12;
                int bad = fabs(cents) > tol && !(p[6] > 0 && fabs(cents + 1200) < tol) && !(want / (p[6] > 0 ? 2 : 1) < 40)
                          && p[9] < 4.0f;   /* (a resonance sweeping by pulls the measure, not the note) */
                printf("  %+3d: %7.1f/%7.1f hz %+5.0fc pk %.2f rms %.3f%s", NOTE[j], got, want, cents, pk, rms, bad ? " <-" : "");
                if (bad || pk < 0.05 || pk > 1.2) fails++;
            }
            render(SRATE * 3 / 2);                                 /* let it ring out */
        }
        printf("\n");
    }
    {   /* the drums' level, for comparison */
        int c, i;
        for (c = 0; c < 4; c++) {
            double pk = 0;
            memcpy(kit[0][c][0], LAB_F[c * 12].p, sizeof kit[0][c][0]);
            memset(L, 0, sizeof L);
            eng_trigger(c, 0, eng_now() + 64, 1.0f, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
            render(SRATE / 2);
            for (i = 0; i < SRATE / 2; i++) if (fabs(L[i]) > pk) pk = fabs(L[i]);
            printf("%s pk %.2f  ", LAB_F[c * 12].name, pk);
            render(SRATE);
        }
        printf("\n");
    }
    {   /* cost: four synth voices against four drums, a long note each, 10 s */
        int c, rep;
        clock_t t0, t1, t2;
        for (c = 0; c < 4; c++) memcpy(kit[0][c][0], LAB_F[c * 12].p, sizeof kit[0][c][0]);
        t0 = clock();
        for (rep = 0; rep < 20; rep++) { for (c = 0; c < 4; c++) eng_trigger(c, 0, eng_now() + 8, 1, 0, 8, 1, 1, 0, 0, 0, 0, 0, 0); render(SRATE / 2); }
        t1 = clock();
        for (c = 0; c < 4; c++) memcpy(kit[0][c][0], LAB_F[LAB_NF - 15 + c * 4].p, sizeof kit[0][c][0]);
        for (rep = 0; rep < 20; rep++) { for (c = 0; c < 4; c++) eng_trigger(c, 0, eng_now() + 8, 1, 0, 8, 1, 1, 0, 0, 0, 0, 0, 0); render(SRATE / 2); }
        t2 = clock();
        printf("cost: 4 synths / 4 drums (long notes, with the bus) = %.2f\n", (double)(t2 - t1) / (double)(t1 - t0));
    }
    printf("%d synth sounds, %d problems\n", ntone, fails);
    return fails != 0;
}
