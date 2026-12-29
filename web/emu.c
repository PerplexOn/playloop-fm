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
static uint16_t col_ink, col_paper = 0xFFFF;
static int uboot, rt_writes;
static pl_input_t in = {.battery = 255};           /* (a browser has none: not shown) */
static float out_l[4096], out_r[4096];
static uint8_t rgba[240 * 240 * 4];

/* (no MIDI, no Bluetooth in the browser) */
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }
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
const char *plat_version(void) { return "PLAYLOOP FM 2.8.1 (BROWSER)"; }
void plat_set_colours(uint16_t i, uint16_t p) { col_ink = i; col_paper = p; }
void plat_set_leds_level(int lv) { (void)lv; }
void plat_set_usb_only(int on) { (void)on; }
int plat_out_dac(void) { return 0; }
void plat_out_gain(float g) { (void)g; }
void plat_out_hand(float total, int start) { (void)total; (void)start; }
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
    uint16_t ink = col_ink, paper = col_paper, w;
    int x, y;
    uint8_t c[2][3];
    c[0][0] = (uint8_t)(((paper >> 11) & 31) * 255 / 31); c[0][1] = (uint8_t)(((paper >> 5) & 63) * 255 / 63); c[0][2] = (uint8_t)((paper & 31) * 255 / 31);
    c[1][0] = (uint8_t)(((ink >> 11) & 31) * 255 / 31); c[1][1] = (uint8_t)(((ink >> 5) & 63) * 255 / 63); c[1][2] = (uint8_t)((ink & 31) * 255 / 31);
    for (y = 0; y < 240; y++)
        for (x = 0; x < 240; x++) {
            int b = (g_fb[y * GSTRIDE + (x >> 3)] >> (7 - (x & 7))) & 1;
            uint8_t *p = &rgba[(y * 240 + x) * 4];
            p[0] = c[b][0]; p[1] = c[b][1]; p[2] = c[b][2]; p[3] = 255;
            if (pl_wheel && pl_wheel_px(x, y, b, pl_wheel - 1, &w)) {
                p[0] = (uint8_t)((w >> 11) * 255 / 31); p[1] = (uint8_t)(((w >> 5) & 63) * 255 / 63); p[2] = (uint8_t)((w & 31) * 255 / 31);
            }
        }
    return rgba;
}
EXPORT uint8_t *emu_leds(void) { return pl_leds; }
EXPORT int emu_playing(void) { return Q.playing; }
EXPORT uint8_t *emu_viz(void) { static uint8_t m[VIZ_MSG]; seq_viz(m); return m; }   /* as the FM-1 sends it */

/* ------------------------------------------------------------ the WAV export (the viewer page, 2.0.2)
 * The FM-1's song (as a save encodes it) is played here, in a fresh instance, as fast as it renders. Loopable:
 * the page renders a whole loop first (its reverb and echo tails) and keeps the second, so the end runs on into
 * the start. emu_export_buf takes the song; emu_export_start returns how many 16ths a loop is and starts it. */
static uint8_t xbuf[1 << 15];
static uint32_t gcd_u(uint32_t a, uint32_t b) { while (b) { uint32_t t = a % b; a = b; b = t; } return a; }
static uint32_t lcm_u(uint32_t a, uint32_t b) { return a / gcd_u(a, b) * b; }

EXPORT uint8_t *emu_export_buf(void) { return xbuf; }
EXPORT int emu_export_size(void) { return (int)sizeof xbuf; }

/* one loop of the pattern, in half 16ths: every track back on its step 1 (its every-2nd/4th-loop notes too),
 * the LFOs with a shape that repeats back at their start, whole bars; at most 32 bars */
static uint32_t pattern_loop(int slot)
{
    const pattern_t *pat = &S.pat[slot];
    uint32_t L = 32u, T = 32u, i, s;
    for (i = 0; i < NTRK; i++) {
        const track_t *tr = &pat->t[i];
        uint32_t len = tr->len ? tr->len : STEPS, met = 1u, per;
        for (s = 0; s < len; s++) if (tr->s[s].on && tr->s[s].met > (int)met) met = (uint32_t)tr->s[s].met;
        per = len * (uint32_t)trk_div(tr) * 2u / (uint32_t)trk_mul(tr) * met;
        T = lcm_u(T, per);
    }
    L = T;
    for (i = 0; i < NLFO; i++) {
        const lfo_t *l = &S.lfo[i];
        if (l->tgt == LT_OFF || !l->dep || l->shape == LS_SH || l->shape == LS_DRIFT || l->shape >= LS_HIT) continue;
        L = lcm_u(L, (uint32_t)LFO_RATE[l->rate % NLRATE] * 2u);
    }
    if (L > 32u * 32u) L = T > 32u * 32u ? 32u * 4u : T;   /* (too long with the LFOs: the tracks' loop) */
    return L / 2u;
}

/* len: the bytes in emu_export_buf. song 1: the song's chain once from its start, then the sequencer stops (the
 * page lets it ring out); 0: pattern slot, on and on (the page keeps its second loop). mutes as the FM-1 sent
 * them (bits 0..3, solo + 1 << 4). Returns the 16ths of the chain or of a loop (<= 0: not a song) */
EXPORT int emu_export_start(int len, int song, int slot, int mutes)
{
    uint32_t ticks = 0;
    int i;
    if (len <= 0 || len > (int)sizeof xbuf || store_song_decode(xbuf, len) != 0) return -1;
    seq_stop();
    if (slot < 0 || slot >= SLOTS) slot = 0;
    if (song) for (i = 0; i < SLOTS; i++) if (S.song[i] > 0) ticks += (uint32_t)(S.rep[i] ? S.rep[i] : 1) * STEPS;
    if (song && !ticks) return -2;
    S.song_on = (uint8_t)(song != 0);
    if (!song) ticks = pattern_loop(slot);
    seq_stop_at = song ? ticks : 0u;
    Q.cur_slot = slot; Q.queued = -1; Q.run_from = 0; Q.ev_amt = 0;
    for (i = 0; i < NTRK; i++) CH[i].mute = (uint8_t)((mutes >> i) & 1);
    Q.solo = ((mutes >> 4) & 7) ? ((mutes >> 4) & 7) - 1 : -1;
    seq_enter_slot(slot, 0);
    kit_send_all();
    mix_send();
    eng_set_master(1.0f);
    seq_start();
    return (int)ticks;
}
/* the song in emu_export_buf: its chain's 16ths (0: no chain), -1 not a song */
EXPORT int emu_export_info(int len)
{
    int i, t = 0;
    if (len <= 0 || len > (int)sizeof xbuf || store_song_decode(xbuf, len) != 0) return -1;
    for (i = 0; i < SLOTS; i++) if (S.song[i] > 0) t += (S.rep[i] ? S.rep[i] : 1) * STEPS;
    return t;
}
EXPORT int emu_export_bpm(void) { return S.bpm; }
/* the patterns with something in them (as a save counts them), a bit each */
EXPORT int emu_export_used(void)
{
    int n, i, k, used = 0;
    for (n = 0; n < SLOTS; n++) {
        const pattern_t *p = &S.pat[n];
        for (i = 0; i < NTRK; i++) {
            if (p->t[i].len != STEPS || p->t[i].div != 1) used |= 1 << n;
            for (k = 0; k < STEPS; k++) if (p->t[i].s[k].on) used |= 1 << n;
        }
        for (k = 0; k < STEPS; k++) if (p->fx[k].mask) used |= 1 << n;
    }
    return used;
}
/* where the first 16th sounds (from the next sample rendered), and a 16th, in samples */
EXPORT int emu_export_lead(void) { return (int)(Q.next_sample - eng_now()); }
EXPORT float emu_export_step(void) { return seq_step_samples(); }
/* render n (<= 4096) into emu_left / emu_right: the frames the FM-1 runs, every 256 samples */
EXPORT void emu_export_audio(int n)
{
    int done = 0;
    if (n > 4096) n = 4096;
    while (done < n) {
        int k = n - done > 256 ? 256 : n - done, j = 0;
        seq_apply_fx();
        seq_schedule((uint32_t)k);
        while (j < k) { int m = k - j > 128 ? 128 : k - j; pl_app_audio(out_l + done + j, out_r + done + j, m); j += m; }
        done += k;
    }
}
