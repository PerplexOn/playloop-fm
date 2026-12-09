/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: a monome grid in the Launchpad's grid language (the app's half; pl_grid.c and the simulator).
 * A monome grid has pads only: x 0..15 from the left, y 0..7 from the top, one brightness level 0..15.
 * Its left 8 x 8 are the Launchpad's pads (steps, track, mute, punch-ins, drum pads, the amount slider). A 16 x 8
 * grid also has a right half with the frame's jobs: column 9 is the morph column (as the Launchpad's right column),
 * and its first six pads play / stop, arm REC, switch the patterns view, roll the kit, undo and redo. An 8 x 8 grid leaves those to the FM-1's
 * keys (PLAY, REC; morph has its knob). A grid index here is the Launchpad's: a pad 11..88 (row * 10 + column, row 1
 * at the bottom), the morph column 19..89, play 91, REC 92, undo 93, redo 94, the patterns view 95 and the kit dice 96. */
#pragma once

#define MONO_PLAY 91
#define MONO_REC 92
#define MONO_KIT 96                          /* the Launchpad's Drums button: roll the kit */
#define MONO_UNDO 93                         /* the Launchpad's left and right arrows: undo, redo */
#define MONO_REDO 94
#define MONO_PATS 95                         /* the Launchpad's Session button: the patterns view */

/* x, y on a grid w columns wide -> the Launchpad's index, 0 for a pad that has no job */
static inline int mono_idx(int x, int y, int w)
{
    if (y < 0 || y > 7 || x < 0 || x >= w || x > 15) return 0;
    if (x < 8) return (8 - y) * 10 + x + 1;
    if (x == 8) return (8 - y) * 10 + 9;
    if (x == 9 && y < 2) return MONO_PLAY + y;
    if (x == 9 && y == 2) return MONO_PATS;
    if (x == 9 && y == 3) return MONO_KIT;
    if (x == 9 && y == 4) return MONO_UNDO;
    if (x == 9 && y == 5) return MONO_REDO;
    return 0;
}
/* the other way, for LEDs: 1 when the grid has a pad for the index */
static inline int mono_xy(int idx, int w, int *x, int *y)
{
    int c = idx % 10, r = idx / 10;
    if (idx >= 91 && idx <= 92) { *x = 9; *y = idx - 91; return w >= 10; }
    if (idx == MONO_PATS) { *x = 9; *y = 2; return w >= 10; }
    if (idx == MONO_KIT) { *x = 9; *y = 3; return w >= 10; }
    if (idx == MONO_UNDO || idx == MONO_REDO) { *x = 9; *y = idx - MONO_UNDO + 4; return w >= 10; }
    if (r < 1 || r > 8 || c < 1 || c > 9) return 0;
    *x = c - 1;
    *y = 8 - r;
    return *x < w;
}
/* a Launchpad colour (r, g, b 0..127) -> the grid's brightness 0..15 (off, then 2..15: a dim pad still shows) */
static inline int mono_level(uint32_t rgb)
{
    int r = (int)((rgb >> 16) & 127u), g = (int)((rgb >> 8) & 127u), b = (int)(rgb & 127u), v = r > g ? r : g;
    if (b > v) v = b;
    return v == 0 ? 0 : 2 + (v * 13 + 63) / 127;
}
