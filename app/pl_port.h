/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: build-target glue shared by every module (device, host simulator, browser). */
#ifndef PL_PORT_H
#define PL_PORT_H
#include <stdint.h>
#include <stddef.h>

/* large zero-initialised buffers: the FM-1 links them into its POOL region (firmware/app.ld) */
#ifdef PL_FM1
#define PL_POOL __attribute__((section(".pool"), aligned(4)))
#else
#define PL_POOL __attribute__((aligned(4)))
#endif

/* the audio's hottest code (the voices, 2.2): on the FM-1 it runs from RAM, not through the flash cache, so the UI's
 * code cannot push it out and a render never waits for the flash (firmware/app.ld puts .ram_dsp behind the flash
 * driver). RAM and flash code are further apart than a direct call reaches: XIP code calls it through PL_FAR, and it
 * calls nothing outside RAM (tools/build.py checks). The Bluetooth build has no room left there: flash, as before. */
#if defined(PL_FM1) && !PLAYLOOP_BLE
#define PL_HOT __attribute__((section(".ram_dsp"), noinline, used))
static inline void *pl_far(void *p) { void *volatile q = p; return q; }
#define PL_FAR(fn) ((__typeof__(&fn))pl_far((void *)&fn))
#else
#define PL_HOT
#define PL_FAR(fn) (fn)
#endif

/* no C library on the device: the few routines the app needs */
static inline void pl_memset(void *d, int v, size_t n)
{
    uint8_t *p = (uint8_t *)d;
    while (n--) *p++ = (uint8_t)v;
}
static inline void pl_memcpy(void *d, const void *s, size_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    while (n--) *p++ = *q++;
}
static inline int pl_memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = (const uint8_t *)a, *q = (const uint8_t *)b;
    while (n--) {
        if (*p != *q) return *p < *q ? -1 : 1;
        p++; q++;
    }
    return 0;
}
static inline size_t pl_strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
static inline void pl_strncpy(char *d, const char *s, size_t cap)   /* always terminated */
{
    size_t i = 0;
    if (!cap) return;
    while (i + 1 < cap && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}
static inline int pl_streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* compiler barrier for the rings between the main loop and the audio interrupt */
#define PL_BARRIER() __asm__ volatile("" ::: "memory")

#endif
