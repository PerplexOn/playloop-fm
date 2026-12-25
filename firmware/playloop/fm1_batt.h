/* SPDX-License-Identifier: GPL-3.0-only */
/* The battery's bars (2.8.1). The way and the numbers are fm1-base's (device/plat_fm1.c, device/batt_filter.h, MPL-2.0,
 * Charles Vestal and contributors): ADC channel 3, ten readings a second averaged over 16; the stock firmware's
 * thresholds, a level moves once the reading is 4 past its own. The FM-1 has no charger line: a USB host is all it
 * can tell of a cable. */
#pragma once
#include <stdint.h>
static inline int32_t batt_filter(int32_t *acc, int32_t b)   /* the average, rounded; acc 0: the first reading */
{
    *acc = *acc ? *acc - (*acc >> 4) + (b << 4) : b << 8;
    return (*acc + 128) >> 8;
}
static inline int batt_level(int bars, int32_t raw)          /* 0..3 from the bars shown so far, -1: none yet */
{
    static const int16_t AT[3] = {531, 561, 591};
    if (bars < 0) return (raw >= AT[0]) + (raw >= AT[1]) + (raw >= AT[2]);
    while (bars < 3 && raw >= AT[bars] + 4) bars++;
    while (bars > 0 && raw < AT[bars - 1] - 4) bars--;
    return bars;
}
