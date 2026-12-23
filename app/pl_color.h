/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the player's own two colours (2.6.2) and the colour wheel they are picked on.
 * The canvas is 1 bit, so the wheel's colours are put in where the canvas becomes colours: the FM-1's panel driver,
 * the simulator, the browser and (docs/index.html, the same sums) the viewer page ask pl_wheel_px for the pixels in it.
 * A colour is hue 0..71 (5 degrees a step, 0 red at the top, clockwise), saturation 0..20 and light 0..20 (5 % a step). */
#ifndef PL_COLOR_H
#define PL_COLOR_H
#include <stdint.h>

#define WHEEL_X 72
#define WHEEL_Y 88
#define WHEEL_R 62                       /* the pixels nearer than this to the middle */

/* hue 0..6, saturation and light 0..1, to RGB565 */
static inline uint16_t pl_hsv565(float h, float s, float v)
{
    float c[3];
    int i, r, g, b;
    for (i = 0; i < 3; i++) {            /* each channel: a trapezoid around its own hue (red 0, green 2, blue 4) */
        float d = h - 2.0f * (float)i, k;
        if (d < 0.0f) d = -d;
        if (d > 3.0f) d = 6.0f - d;
        k = 2.0f - d;
        k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
        c[i] = v * (1.0f - s + s * k);
    }
    r = (int)(c[0] * 31.0f + 0.5f); g = (int)(c[1] * 63.0f + 0.5f); b = (int)(c[2] * 31.0f + 0.5f);
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* a point beside the middle: its hue 0..6 (an arctangent good to 0.3 degrees) */
static inline float pl_wheel_hue(int dx, int dy)
{
    float ax = (float)(dx < 0 ? -dx : dx), ay = (float)(dy < 0 ? -dy : dy), r, a;
    if (dx == 0 && dy == 0) return 0.0f;
    r = ax < ay ? ax / ay : ay / ax;
    a = r * (0.9724f - 0.1919f * r * r) * 0.95492966f;   /* 0..0.75: in sixths of a turn */
    if (ax > ay) a = 1.5f - a;           /* from the vertical */
    if (dy > 0) a = 3.0f - a;            /* the lower half */
    if (dx < 0) a = 6.0f - a;            /* the left half */
    return a >= 6.0f ? 0.0f : a;
}

/* how far a point is from the middle (no square root in this build: a guess and one Newton step, good to 0.3 %) */
static inline float pl_wheel_len(int dx, int dy)
{
    float ax = (float)(dx < 0 ? -dx : dx), ay = (float)(dy < 0 ? -dy : dy), g;
    if (dx == 0 && dy == 0) return 0.0f;
    g = ax > ay ? ax + 0.4f * ay : ay + 0.4f * ax;
    return 0.5f * (g + (ax * ax + ay * ay) / g);
}

/* pixel x, y with the canvas bit: 1 and *c its colour in the wheel, else 0. light 0..20: the wheel's; the canvas
 * draws only the two marks in it, black on a light wheel, white on a dark one */
static inline int pl_wheel_px(int x, int y, int bit, int light, uint16_t *c)
{
    int dx = x - WHEEL_X, dy = y - WHEEL_Y, d = dx * dx + dy * dy;
    if (d >= WHEEL_R * WHEEL_R) return 0;
    if (bit) { *c = light >= 11 ? 0x0000u : 0xFFFFu; return 1; }
    {
        float s = pl_wheel_len(dx, dy) * (1.0f / (float)(WHEEL_R - 1));
        *c = pl_hsv565(pl_wheel_hue(dx, dy), s > 1.0f ? 1.0f : s, (float)light * 0.05f);
    }
    return 1;
}

extern uint8_t pl_wheel;                 /* the wheel is on the screen: its light + 1, else 0 (pl_draw.c) */

#endif
