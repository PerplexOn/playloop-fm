/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM in the browser: the app as it runs on the FM-1, compiled to WebAssembly with no C
 * library. index.html draws the panel, feeds the controls and plays the audio. */
#include "../app/pl_platform.h"
#include "../app/pl_ui.h"
#include "../app/pl_gfx.h"

#define EXPORT __attribute__((visibility("default")))
#define NSEC 24

/* what the compiler may call for struct copies */
void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}
void *memset(void *d, int c, unsigned long n)
{
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}
void *memmove(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    if (p < q) while (n--) *p++ = *q++;
    else { p += n; q += n; while (n--) *--p = *--q; }
    return d;
}

static uint8_t flash[NSEC][4096];
static int flash_dirty;
static int palette, invert, uboot, rt_writes;
static pl_input_t in;
static float out_l[4096], out_r[4096];
static uint8_t rgba[240 * 240 * 4];

/* (no MIDI, no Bluetooth in the browser) */
void plat_midi_rt(uint8_t st) { (void)st; }
int plat_bt_avail(void) { return 0; }
void plat_bt_enable(int on) { (void)on; }
int plat_bt_state(void) { return 0; }
const char *plat_bt_peer(void) { return ""; }

int plat_flash_read(int s, uint32_t off, void *d, uint32_t n)
{
    uint32_t i;
    if (s < 0 || s >= NSEC || off + n > 4096u) return -1;
    for (i = 0; i < n; i++) ((uint8_t *)d)[i] = flash[s][off + i];
    return 0;
}
int plat_flash_erase(int s)
{
    uint32_t i;
    if (s < 0 || s >= NSEC) return -1;
    for (i = 0; i < 4096u; i++) flash[s][i] = 0xFF;
    flash_dirty = 1;
    return 0;
}
int plat_flash_prog(int s, uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (s < 0 || s >= NSEC || off + n > 4096u) return -1;
    for (i = 0; i < n; i++) flash[s][off + i] &= ((const uint8_t *)src)[i];
    flash_dirty = 1;
    return 0;
}
int plat_flash_prog_rt(int s, uint32_t off, const void *src, uint32_t n)
{
    rt_writes++;
    return plat_flash_prog(s, off, src, n);
}
void plat_uboot(void) { uboot = 1; }
const char *plat_version(void) { return "PLAYLOOP FM 2.0.0 (BROWSER)"; }
void plat_set_palette(int idx, int inv) { palette = idx; invert = inv; }
void plat_set_leds_level(int lv) { (void)lv; }
void plat_set_usb_only(int on) { (void)on; }
int plat_grid_state(void) { return 0; }      /* (no Launchpad or grid in the browser) */
int plat_grid_cols(void) { return 0; }
int plat_grid_room(void) { return 0; }
const char *plat_grid_why(void) { return ""; }
int plat_grid_model(void) { return 0; }
const char *plat_grid_detail(void) { return "off"; }
void plat_grid_send(const uint8_t *m, int n) { (void)m; (void)n; }
void plat_set_screen_safe(int safe) { (void)safe; }
void plat_audio_stats(uint32_t *late, uint32_t *after_flash) { *late = 0; *after_flash = 0; }
int plat_headphones(void) { return 1; }

EXPORT uint8_t *emu_flash(void) { return &flash[0][0]; }
EXPORT int emu_flash_size(void) { return (int)sizeof flash; }
EXPORT int emu_flash_take_dirty(void) { int d = flash_dirty; flash_dirty = 0; return d; }
EXPORT void emu_flash_blank(void) { memset(flash, 0xFF, sizeof flash); }
EXPORT int emu_uboot(void) { int u = uboot; uboot = 0; return u; }

EXPORT void emu_init(float sr, uint32_t ms) { pl_app_init(sr, ms); }

EXPORT void emu_input(uint32_t buttons, uint32_t keys, int master)
{
    in.buttons = buttons;
    in.keys = keys;
    in.master = (uint16_t)master;
}
EXPORT void emu_turn(int enc, int clicks) { if (enc >= 0 && enc < NENC) in.enc[enc] = (int16_t)(in.enc[enc] + clicks); }

EXPORT void emu_frame(uint32_t ms)
{
    int i;
    pl_app_frame(&in, ms);
    for (i = 0; i < NENC; i++) in.enc[i] = 0;
}

/* audio: schedule what falls into this block first, then render it */
EXPORT float *emu_left(void) { return out_l; }
EXPORT float *emu_right(void) { return out_r; }
EXPORT void emu_audio(int n)
{
    int done = 0;
    if (n > 4096) n = 4096;
    seq_schedule((uint32_t)n);
    while (done < n) {
        int k = n - done > 128 ? 128 : n - done;
        pl_app_audio(out_l + done, out_r + done, k);
        done += k;
    }
}

/* the screen as RGBA with the palette */
EXPORT uint8_t *emu_screen(void)
{
    uint16_t ink = PL_PALETTES[palette][invert ? 1 : 0], paper = PL_PALETTES[palette][invert ? 0 : 1];
    int x, y;
    uint8_t c[2][3];
    c[0][0] = (uint8_t)(((paper >> 11) & 31) * 255 / 31); c[0][1] = (uint8_t)(((paper >> 5) & 63) * 255 / 63); c[0][2] = (uint8_t)((paper & 31) * 255 / 31);
    c[1][0] = (uint8_t)(((ink >> 11) & 31) * 255 / 31); c[1][1] = (uint8_t)(((ink >> 5) & 63) * 255 / 63); c[1][2] = (uint8_t)((ink & 31) * 255 / 31);
    for (y = 0; y < 240; y++)
        for (x = 0; x < 240; x++) {
            int b = (g_fb[y * GSTRIDE + (x >> 3)] >> (7 - (x & 7))) & 1;
            uint8_t *p = &rgba[(y * 240 + x) * 4];
            p[0] = c[b][0]; p[1] = c[b][1]; p[2] = c[b][2]; p[3] = 255;
        }
    return rgba;
}
EXPORT uint8_t *emu_leds(void) { return pl_leds; }
EXPORT int emu_playing(void) { return Q.playing; }
