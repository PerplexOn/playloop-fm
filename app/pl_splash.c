/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the boot sequence, 4 s, ink on paper inverted (white on black), as on the Playdate.
 * Sixteen wireframe cubes swirl in from depth and land as the cells of a 4 x 4 grid; on the FM-1
 * each landing lights its white key, the playhead then runs the groove over the keys and plays a
 * little pentatonic run, then on the downbeat (kick and clap) the wordmark appears letter by letter,
 * a small raised FM after it, the two lines under it spaced to its width. Reveal: six bands slide off sideways. Any key skips. */
#include "pl_ui.h"
#include "pl_gfx.h"
#include "pl_port.h"

#define T_REVEAL 178.0f                  /* in 20 ms units: 3.56 s, the app shows through (2.0.2: the finished logo stands 1 s) */
#define T_END 200.0f                     /* 4.0 s */
#define T_CUBES 4.0f
#define FLY 30.0f
#define T_GROOVE 52.0f
#define T_HIT 86.0f
#define CXS 120
#define CYS 70
#define FOC 260.0f
#define HC 11                            /* half cube: a landed cell is 22 px */
#define CP 26
#define GX0 (120 - 51)
#define GY0 18
#define DEP 3

static const uint8_t GROOVE[16] = {1, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, 1};
static const int8_t VX[8] = {-1, 1, 1, -1, -1, 1, 1, -1}, VY[8] = {-1, -1, 1, 1, -1, -1, 1, 1}, VZ[8] = {-1, -1, -1, -1, 1, 1, 1, 1};
static const uint8_t E1[12] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3}, E2[12] = {1, 2, 3, 0, 5, 6, 7, 4, 4, 5, 6, 7};
static float SX[16], SY[16], SZ[16], RY[16], RX[16], DLY[16];
static int TX[16], TY[16];
static float f;                          /* the timeline, 20 ms units */
static uint32_t t0;
static int active;

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
static float ease_out(float t) { float u = 1.0f - t; return 1.0f - u * u * u; }
static float expo_out(float t) { return t >= 1.0f ? 1.0f : 1.0f - pl_exp2f(-10.0f * t); }
static float ease_in(float t) { return t * t * t; }
static float phase(float a, float b) { return clamp01((f - a) / (b - a)); }

void splash_start(uint32_t ms)
{
    int i;
    for (i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        float ang = (float)i / 16.0f * PL_TWO_PI + 0.6f;
        SX[i] = pl_cosf(ang) * 150.0f;
        SY[i] = pl_sinf(ang) * 95.0f;
        SZ[i] = 420.0f + (float)(i % 4) * 45.0f;
        RY[i] = 2.6f + (float)i * 0.31f;
        RX[i] = 1.9f - (float)i * 0.23f;
        DLY[i] = (float)r * 3.0f + (float)c * 1.5f;
        TX[i] = GX0 + c * CP + HC - CXS;
        TY[i] = GY0 + r * CP + HC - CYS;
    }
    t0 = ms;
    f = 0.0f;
    active = 1;
}

int splash_active(void) { return active; }

static void cube(int i, float e)
{
    int PX[8], PY[8], k;
    float inv = 1.0f - e, ay = RY[i] * inv, ax = RX[i] * inv, swirl = inv * inv * 1.3f;
    float bx = SX[i] + ((float)TX[i] - SX[i]) * e, by = SY[i] + ((float)TY[i] - SY[i]) * e;
    float cs = pl_cosf(swirl), ss = pl_sinf(swirl);
    float wx = bx * cs - by * ss, wy = bx * ss + by * cs, wz = SZ[i] * inv;
    float hs = HC * (1.0f + 1.4f * inv), zs = 0.3f + 0.7f * inv;
    float ca = pl_cosf(ay), sa = pl_sinf(ay), cb = pl_cosf(ax), sb = pl_sinf(ax);
    for (k = 0; k < 8; k++) {
        float x = VX[k] * hs, y = VY[k] * hs, z = VZ[k] * hs * zs;
        float x1 = x * ca + z * sa, z1 = -x * sa + z * ca;
        float y1 = y * cb - z1 * sb, z2 = y * sb + z1 * cb;
        float s = FOC / (FOC + wz + z2);
        PX[k] = (int)pl_floorf(CXS + (wx + x1) * s + 0.5f);
        PY[k] = (int)pl_floorf(CYS + (wy + y1) * s + 0.5f);
    }
    for (k = 0; k < 12; k++) g_line(PX[E1[k]], PY[E1[k]], PX[E2[k]], PY[E2[k]], C_PAPER);
}

static void cell_xy(int i, int *x, int *y) { *x = GX0 + (i % 4) * CP; *y = GY0 + (i / 4) * CP; }

static void cell(int x, int y, int filled)      /* a shallow block, front face notched */
{
    int w = 2 * HC;
    g_line(x + DEP, y - DEP, x + w - 1, y - DEP, C_PAPER);
    g_line(x + w - 1 + DEP, y - DEP + 6, x + w - 1 + DEP, y + w - 1 - DEP, C_PAPER);
    g_line(x, y, x + DEP, y - DEP, C_PAPER);
    g_line(x + w - 1, y + w - 1, x + w - 1 + DEP, y + w - 1 - DEP, C_PAPER);
    if (filled) g_fill(x, y, w, w, C_PAPER); else g_rect(x, y, w, w, C_PAPER);
    g_tri(x + w - 6, y, x + w - 1, y, x + w - 1, y + 5, C_INK);
    g_line(x + w - 7, y, x + w - 1, y + 6, C_PAPER);
}

static void reg_mark(int x, int y, int r)
{
    g_fill(x - r, y, 2 * r + 1, 1, C_PAPER);
    g_fill(x, y - r, 1, 2 * r + 1, C_PAPER);
    if (r > 4) g_circle(x, y, r - 3, C_PAPER);
}

static void draw_frame(void)
{
    static const char *WORD = "PLAYLOOP", *TAG = "DRUM MACHINE\nFOR THE FM-1";   /* two lines of 12: the wordmark's width */
    int i, step = f >= T_GROOVE ? (int)((f - T_GROOVE) / 2.0f) : -1;
    float m;
    if (step > 15) step = 15;
    g_clear(C_INK);
    {   /* the version, small, bottom middle (2.0.2): which firmware this is, at a glance */
        const char *v = plat_version();
        char b[16];
        int n = 0;
        while (*v && !(*v >= '0' && *v <= '9')) v++;               /* "PLAYLOOP FM 2.0.2": from the first digit */
        while (*v && *v != ' ' && n < 15) b[n++] = *v++;
        b[n] = 0;
        g_caps_c(b, GW / 2, 225, 1, C_PAPER);
    }
    m = ease_out(phase(0, 12));
    if (m > 0.0f) {
        int r = (int)(8.0f * m + 0.5f);
        reg_mark(12, 12, r); reg_mark(227, 12, r); reg_mark(12, 227, r); reg_mark(227, 227, r);
    }
    for (i = 0; i < 16; i++) {
        float t = clamp01((f - T_CUBES - DLY[i]) / FLY);
        if (t > 0.0f && t < 1.0f) cube(i, ease_out(t));
        else if (t >= 1.0f) {
            int x, y;
            float age = f - (T_CUBES + DLY[i] + FLY);
            cell_xy(i, &x, &y);
            if (age < 2.0f) g_fill(x - 2, y - 2, 2 * HC + 4, 2 * HC + 4, C_PAPER);   /* the landing flash */
            else cell(x, y, step >= i && GROOVE[i]);
        }
    }
    if (step >= 0 && f < T_HIT) {                  /* the playhead: brackets round the step */
        int x, y, w = 2 * HC;
        cell_xy(step, &x, &y);
        g_fill(x - 4, y - 4, 6, 2, C_PAPER); g_fill(x - 4, y - 4, 2, 6, C_PAPER);
        g_fill(x + w - 2, y + w + 2, 6, 2, C_PAPER); g_fill(x + w + 2, y + w - 2, 2, 6, C_PAPER);
    }
    if (f >= T_HIT + 4) {                          /* the wordmark, letter by letter */
        int ws = 4, wx = (GW - (8 * 4 - 1) * ws) / 2, wy = 140;
        for (i = 0; i < 8; i++) {
            float t = phase(T_HIT + 4 + i * 2, T_HIT + 10 + i * 2);
            if (t > 0.0f) {
                char ch[2] = {WORD[i], 0};
                g_caps(ch, wx + i * 4 * ws, wy + (int)((1.0f - expo_out(t)) * 3.0f + 0.5f), ws, C_PAPER);
            }
        }
        {
            int lw = (int)((8 * 4 - 1) * ws * expo_out(phase(T_HIT + 18, T_HIT + 32)) + 0.5f);
            if (lw > 0) g_fill(wx, wy + 5 * ws + 7, lw, 1, C_PAPER);
        }
        {   /* a small FM, raised, after the wordmark (2.0.2) */
            float t = phase(T_HIT + 20, T_HIT + 26);
            if (t > 0.0f) g_caps("FM", wx + (8 * 4 - 1) * ws + 4, wy + (int)((1.0f - expo_out(t)) * 3.0f + 0.5f), 2, C_PAPER);
        }
        {   /* the two lines typed out, spaced to the wordmark's width (2.0.2) */
            int n = (int)((f - (T_HIT + 20)) / 0.6f), k = 0, line = 0, col = 0, w = (8 * 4 - 1) * ws;
            const char *c;
            for (c = TAG; *c && k < n; c++, k++) {
                if (*c == '\n') { line++; col = 0; continue; }
                {
                    char ch[2] = {*c, 0};
                    g_caps(ch, wx + (col * (w - 6) * 2 + 11) / 22, wy + 5 * ws + 14 + line * 14, 2, C_PAPER);   /* 12 a line */
                }
                col++;
            }
        }
    }
}

static void boot_leds(void)
{
    int i, step = f >= T_GROOVE ? (int)((f - T_GROOVE) / 2.0f) : -1;
    for (i = 0; i < NLEDS; i++) pl_leds[i] = LED_OFF;
    for (i = 0; i < 16; i++) {
        float t = (f - T_CUBES - DLY[i]) / FLY;
        uint8_t *l = &pl_leds[NBTN + WHITE_KEY[i]];
        if (t >= 1.0f) *l = LED_GLOW;
        if (t >= 1.0f && f - (T_CUBES + DLY[i] + FLY) < 3.0f) *l = LED_ON;
        if (step >= i && GROOVE[i] && f < T_HIT) *l = LED_MID;
        if (step == i && f < T_HIT) *l = LED_ON;
        if (f >= T_HIT && f < T_HIT + 6) *l = LED_ON;
    }
    if (f >= T_HIT) for (i = 0; i < NBTN; i++) pl_leds[i] = f < T_HIT + 6 ? LED_ON : LED_GLOW;
}

/* returns 0 while the splash owns the screen, 1 while the app shows through (draw it, then
 * splash_overlay), 2 when it is over */
int splash_update(uint32_t ms, int any_key)
{
    f = pl_u2f(ms - t0) / 20.0f;
    if (any_key && f < T_REVEAL) { t0 = ms - pl_f2u(T_REVEAL * 20.0f); f = T_REVEAL; }
    if (f >= T_END) { active = 0; return 2; }
    if (f >= T_REVEAL) return 1;
    boot_leds();
    draw_frame();
    return 0;
}

void splash_overlay(void)                    /* six bands slide off to alternating sides */
{
    float a = f - T_REVEAL;
    int b;
    for (b = 0; b < 6; b++) {
        float t = ease_in(clamp01((a - b * 1.5f) / 13.0f));
        if (t < 1.0f) {
            int dir = (b % 2 == 0) ? -1 : 1, x = (int)pl_floorf(dir * t * 250.0f + 0.5f);
            g_fill(x, b * 40, GW, 40, C_INK);
        }
    }
}
