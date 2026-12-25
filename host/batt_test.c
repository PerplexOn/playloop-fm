/* The battery's bars (firmware/playloop/fm1_batt.h, 2.8.1). Build: cc -O2 -std=gnu99 batt_test.c -o /tmp/batt */
#include <stdio.h>
#include "../firmware/playloop/fm1_batt.h"
int main(void)
{
    int32_t acc = 0; int bars = -1, last, v, i, bad = 0, moves = 0, at[4] = {0}, k = 0;
    bars = batt_level(bars, batt_filter(&acc, 640)); if (bars != 3) bad++;
    for (v = 640; v > 500; v--) for (i = 0; i < 40; i++) {          /* running down, the reading 10 counts noisy */
        last = bars; bars = batt_level(bars, batt_filter(&acc, v + (i * 7) % 21 - 10));
        if (bars != last) { moves++; if (k < 4) at[k++] = v; if (bars != last - 1) bad++; }
    }
    printf("down: %d moves, at %d %d %d, ends at %d\n", moves, at[0], at[1], at[2], bars);
    if (moves != 3 || bars != 0) bad++;                             /* a bar goes once: no flicker */
    for (i = 0; i < 300; i++) bars = batt_level(bars, batt_filter(&acc, 640));
    if (bars != 3) bad++;
    for (i = 0; i < 5; i++) if (batt_level(bars, batt_filter(&acc, 480)) == 0) bad++;   /* a loud half second is no empty battery */
    acc = 0; if (batt_level(-1, batt_filter(&acc, 520)) != 0 || batt_level(-1, 545) != 1 || batt_level(-1, 575) != 2) bad++;
    printf("%d problems\n", bad);
    return bad != 0;
}
