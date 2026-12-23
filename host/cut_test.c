/* MUTE, GATE and SWEEP on the bus (2.8): MUTE is silent, also the tails, and comes back; GATE is open for the first
 * half of each length and shut for the second; SWEEP goes all the way with the grid seq_apply_fx gives it.
 * Build: cc -O2 -std=gnu99 -I../app cut_test.c ../app/pl_engine.c ../app/pl_data.c -lm -o /tmp/cut */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "pl_app.h"
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }
static float kit[ENG_NBANK][ENG_NCH][ENG_NSND][ENG_NPARAM], L[44100 * 4], R[44100 * 4];
static const float STEP = 5512.5f;
static uint32_t t0;
static void run(int n, float *l, float *r, int swp)
{
    int o;
    for (o = 0; o < n; o += 128) {               /* as the main loop does: the grid's start, from the next step's time */
        uint32_t k = (uint32_t)((float)(eng_now() - t0) / STEP) + 2u, next = t0 + (uint32_t)((float)k * STEP);
        eng_set_fx_values(0, 0.6f, 4, 0, 3, 0.9f, 220, swp, next - (uint32_t)((float)(k % 32u) * STEP), STEP);
        eng_render(l + o, r + o, n - o < 128 ? n - o : 128);
    }
}
static double rms(const float *x, int n) { double s = 0; int i; for (i = 0; i < n; i++) s += (double)x[i] * x[i]; return sqrt(s / n); }
int main(void)
{
    static const float P[18] = {3, 130.81f, 0, 8, 0, 0.3f, 0, 0, 12000, 0.7f, 0, 0, 4, 0, 0, 0, 0, 1};
    static const float LEN[3] = {2, 1, 0.5f};
    int bad = 0, j, i;
    double a, b, lo = 9, hi = 0;
    eng_init(44100); eng_set_kit_source(kit, sizeof(float) * ENG_NPARAM, 0); eng_set_master(1);
    memcpy(kit[0][3][0], P, sizeof P);
    eng_set_mix(1, 0, 0, -0.5f);
    t0 = eng_now();
    eng_trigger(3, 0, eng_now() + 8, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
    run(22050, L, R, 8); a = rms(L + 11025, 11025);
    eng_set_gate(0, 1); eng_set_fx(FXE_MUTE); run(4410, L, R, 8); b = rms(L + 1000, 3000);
    printf("open %.3f, MUTE %.6f", a, b); if (a < 0.05 || b > 1e-6) bad++;
    eng_set_fx(0); run(4410, L, R, 8); b = rms(L + 1000, 3000);
    printf(", again %.3f\n", b); if (b < a * 0.5) bad++;
    eng_set_gate(1.0f, 1); eng_set_fx(FXE_MUTE); run(44100, L, R, 8);
    printf("MUTE, a second's fade: %.3f %.3f %.4f\n", rms(L, 2000), rms(L + 22050, 2000), rms(L + 42000, 2000));
    if (rms(L + 22050, 2000) < 0.01 || rms(L + 42000, 2000) > 0.01) bad++;
    eng_set_fx(0); run(8820, L, R, 8);
    for (j = 0; j < 3; j++) {
        double on = 0, off = 0; int no = 0, nf = 0;
        eng_set_gate(0, LEN[j]); eng_set_fx(FXE_GATE);
        eng_trigger(3, 0, eng_now() + 8, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0); run(2048, L, R, 8);
        { uint32_t s = eng_now(); run(44100, L, R, 8);
          for (i = 0; i < 44100; i++) { double ph = fmod((double)(s + (uint32_t)i - t0), (double)LEN[j] * STEP) / (LEN[j] * STEP);
              if (ph > 0.1 && ph < 0.48) { on += (double)L[i] * L[i]; no++; } else if (ph > 0.6 && ph < 0.98) { off += (double)L[i] * L[i]; nf++; } } }
        on = sqrt(on / no); off = sqrt(off / nf);
        printf("GATE %.1f sixteenths: open %.3f shut %.6f\n", (double)LEN[j], on, off); if (on < 0.05 || off > 1e-4) bad++;
        eng_set_fx(0); run(4410, L, R, 8);
    }
    eng_set_mix(1, 0, 0, 0); eng_set_fx(FXE_SWEEP); run(44100, L, R, 8);
    eng_trigger(3, 0, eng_now() + 8, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
    run(44100 * 2, L, R, 8);
    for (i = 2000; i + 1000 < 88200; i += 1000) {   /* its brightness: the differences against the level */
        double d = 0, s = 0; int k;
        for (k = 0; k < 1000; k++) { double e = L[i + k + 1] - L[i + k]; d += e * e; s += (double)L[i + k] * L[i + k]; }
        d = sqrt(d / (s + 1e-9)); if (d < lo) lo = d; if (d > hi) hi = d;
    }
    printf("SWEEP: darkest %.4f brightest %.4f\n", lo, hi); if (hi < lo * 3) bad++;
    printf("%d problems\n", bad);
    return bad != 0;
}
