/* USB OUT switched while playing (2.8, #16): MASTER moves between the engine and the DAC. Speaker and headphones must
 * stay at the pot's level; the audio interrupt's arithmetic (firmware/playloop/fm1_main.c) on a steady tone.
 * Build: cc -O2 -std=gnu99 -I../app handover_test.c ../app/pl_engine.c ../app/pl_data.c -lm -o /tmp/ho */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "pl_app.h"
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }
static float kit[ENG_NBANK][ENG_NCH][ENG_NSND][ENG_NPARAM], L[128], R[128];
static float d0 = 1.0f;
static double level(float dac, int hand, float total)   /* one half: its peak after the DAC's gain */
{
    int i; double pk = 0; float m = eng_master_sm(), dm, gn = d0;
    eng_render(L, R, 128);
    dm = (eng_master_sm() - m) / 128.0f;
    for (i = 0; i < 128; i++) {
        double a;
        m += dm;
        gn = hand ? eng_hand_gain(total, m) : d0 + (dac - d0) * (float)i / 128.0f;
        a = fabs((double)L[i] * gn); if (a > pk) pk = a;
    }
    d0 = hand ? gn : dac;
    return pk;
}
static void settle(float dac, float eng) { int i; eng_set_master(eng); for (i = 0; i < 400; i++) level(dac, 0, 0); }
int main(void)
{
    static const float P[18] = {3, 1046.5f, 0, 8, 0, 0, 0, 0, 18000, 0.7f, 0, 0, 8, 0, 0, 0, 0, 1}, G[4] = {0.04f, 0.25f, 0.6f, 1.0f};
    int bad = 0, g, dir, fix, k;
    eng_init(44100); eng_set_kit_source(kit, sizeof(float) * ENG_NPARAM, 0); memcpy(kit[0][3][0], P, sizeof P); eng_set_mix(1, 0, 0, 0);
    for (g = 0; g < 4; g++) for (dir = 0; dir < 2; dir++) for (fix = 0; fix < 2; fix++) {
        double before = 0, hi = 0, lo = 9, x;
        if (dir) settle(1.0f, G[g]); else settle(G[g], 1.0f);
        eng_trigger(3, 0, eng_now() + 8, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0);
        for (k = 0; k < 30; k++) { x = level(dir ? 1.0f : G[g], 0, 0); if (k > 20 && x > before) before = x; }
        eng_set_master(dir ? 1.0f : G[g]);
        for (k = 0; k < 60; k++) { x = level(dir ? G[g] : 1.0f, fix && k < ENG_HAND, G[g]); if (x > hi) hi = x; if (x < lo) lo = x; }
        printf("MASTER %3.0f%% %s %s: loudest %.2f x, quietest %.2f x\n", (double)G[g] * 100, dir ? "to the DAC  " : "to the engine", fix ? "handed over" : "as before  ", hi / before, lo / before);
        if (fix && (hi > before * 1.12 || lo < before * 0.75)   /* (the tone itself fades a fifth meanwhile) */) bad++;
    }
    printf("%d problems\n", bad);
    return bad != 0;
}
