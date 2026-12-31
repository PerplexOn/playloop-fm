/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM host simulator: runs the app exactly as the FM-1 does (60 UI frames a second, the
 * audio rendered in 128-frame halves between them), driven by a script, and writes screenshots
 * (PPM + the LEDs), a WAV of the output and the flash image.
 *   sim SCRIPT [OUTDIR]
 * Script lines:  wait MS | down CTRL | up CTRL | tap CTRL [MS] | turn ENC CLICKS | pot 0..1023 |
 *                shot NAME | wav FILE|off | flash load|save FILE | echo TEXT | stat | tmix | songmode | note ST N V
 * CTRL: PLAY REC FX SCL ENV LFO EDIT GLO HOME SAVE ARP SEQ OCT- OCT+ | w1..w16 (white keys) |
 *       K S H P S1 S2 S3 S4 MUTE CLEAR UNDO (black keys);  ENC: SELECT ALGO PRESETS K1 K2 K3 K4 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../app/pl_platform.h"
#include "../app/pl_ui.h"
#include "../app/pl_mk1.h"
#include "../app/pl_gfx.h"
#include "../firmware/playloop/fm1_mirror.h"

#define SR 44100
#define NSEC 24
static uint8_t flash[NSEC][4096];
static uint16_t col_ink, col_paper = 0xFFFF;
static int erases, rt_writes, play_erases;
static uint8_t scratch[16384];
int store_song_encode(uint8_t *buf, int cap);

int plat_flash_read(int s, uint32_t off, void *d, uint32_t n)
{
    if (s < 0 || s >= NSEC || off + n > 4096) return -1;
    memcpy(d, &flash[s][off], n);
    return 0;
}
int plat_flash_erase(int s)
{
    if (s < 0 || s >= NSEC) return -1;
    memset(flash[s], 0xFF, 4096);
    erases++;
    if (Q.playing) play_erases++;
    return 0;
}
int plat_flash_prog(int s, uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (s < 0 || s >= NSEC || off + n > 4096) return -1;
    for (i = 0; i < n; i++) flash[s][off + i] &= ((const uint8_t *)src)[i];   /* NOR: only 1 -> 0 */
    return 0;
}
int plat_flash_prog_rt(int s, uint32_t off, const void *src, uint32_t n)
{
    rt_writes++;
    return plat_flash_prog(s, off, src, n);
}
void plat_uboot(void) { printf("[uboot requested]\n"); }
const char *plat_version(void) { return "PLAYLOOP FM 2.8.1 (SIM)"; }
void plat_set_colours(uint16_t i, uint16_t p) { col_ink = i; col_paper = p; }
void plat_set_leds_level(int lv) { (void)lv; }
/* the Launchpad (SETUP > USB GRID): connected at once; programmer mode and RGB SysEx land in lp[] (as Tapform FM) */
static int grid_want, lp_prog_seen, sim_model, sim_cols;
static uint8_t mono_lv[16][8];                /* a monome grid's levels (model 4), x, y */
static int mono_sent;

static uint32_t lp[100];
static float sim_out_gain = 1.0f;               /* MASTER on the speaker alone (USB ONLY, STEMS) */
static float sim_hand_t; static int sim_hand;
int plat_out_dac(void) { return 1; }
void plat_out_gain(float g) { sim_out_gain = g; }
void plat_out_hand(float total, int start) { sim_hand_t = total; if (start) sim_hand = ENG_HAND; }
void plat_set_usb_only(int on) { grid_want = on == 3; if (!grid_want) lp_prog_seen = 0; }
int plat_grid_cols(void) { return sim_model == 4 ? sim_cols : 0; }
int plat_grid_state(void) { return grid_want ? 2 : 0; }
int plat_grid_room(void) { return grid_want ? 56 : 0; }
const char *plat_grid_why(void) { return ""; }
int plat_grid_model(void) { return sim_model; }
const char *plat_grid_detail(void) { return grid_want ? "connected" : "off"; }
void plat_grid_send(const uint8_t *m, int n)
{
    int i;
    if (sim_model == 4) {                      /* a monome grid: level sets only (0x18 x y level) */
        if (n != 4 || m[0] != 0x18 || m[1] >= sim_cols || m[2] > 7 || m[3] > 15) { printf("bad monome word %02x n=%d\n", m[0], n); exit(1); }
        mono_lv[m[1]][m[2]] = m[3];
        mono_sent++;
        return;
    }
    if (sim_model == 5) {                      /* an older Launchpad: its LED's red and green, 0..3 each, as a colour */
        if (n != 3 || (m[1] | m[2]) & 0x80) { printf("bad MK1 message\n"); exit(1); }
        if (m[0] == 0xB0 && m[1] == 0) { if (!m[2]) memset(lp, 0, sizeof lp); return; }
        i = mk1_idx(m[0], m[1]);
        if (!i || (m[2] & 0x4C) != 0x0C) { printf("bad MK1 LED %02x %d %d\n", m[0], m[1], m[2]); exit(1); }
        lp[i] = (uint32_t)((m[2] & 3) * 42) << 16 | (uint32_t)((m[2] >> 4 & 3) * 42) << 8;
        return;
    }
    if (n == 9 && m[0] == 0xF0 && m[5] == 0x0D && m[6] == 0x0E && m[7] == 1) { lp_prog_seen = 1; memset(lp, 0, sizeof lp); return; }
    if (n >= 8 && m[0] == 0xF0 && m[6] == 0x03) {
        for (i = 7; i + 5 < n; i += 5) {
            if (m[i] != 3 || m[i + 1] >= 100) { printf("bad LED entry\n"); exit(1); }
            lp[m[i + 1]] = (uint32_t)m[i + 2] << 16 | (uint32_t)m[i + 3] << 8 | m[i + 4];
        }
        if (m[n - 1] != 0xF7) { printf("bad SysEx end\n"); exit(1); }
        for (i = 1; i < n - 1; i++) if (m[i] & 0x80) { printf("SysEx byte >= 0x80\n"); exit(1); }
    }
}
/* the Launchpad as it lights: the top row, 8 x 8 pads and the right column, 24 px a pad */
static void lpshot(const char *dir, const char *name)
{
    char path[256];
    FILE *f;
    int x, y;
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n216 216\n255\n");
    for (y = 0; y < 216; y++)
        for (x = 0; x < 216; x++) {
            int c = x / 24, r = y / 24, note = (9 - r) * 10 + c + 1;
            unsigned char p[3] = {20, 20, 23};
            if (x % 24 >= 2 && x % 24 < 22 && y % 24 >= 2 && y % 24 < 22 && !(r == 0 && c == 8)) {
                uint32_t v = lp[note];
                p[0] = (unsigned char)(40 + ((v >> 16) & 127) * 215 / 127);
                p[1] = (unsigned char)(40 + ((v >> 8) & 127) * 215 / 127);
                p[2] = (unsigned char)(40 + (v & 127) * 215 / 127);
            }
            fwrite(p, 1, 3, f);
        }
    fclose(f);
}
void plat_set_screen_safe(int safe) { (void)safe; }
void plat_audio_stats(uint32_t *late, uint32_t *after_flash) { *late = 0; *after_flash = 0; }

/* MIDI clock out (plat_midi_rt): counted; an outside clock in (xclock BPM [bt | jit MS]; xdrop N loses ticks): ideal ticks, handed to
 * seq_clock_in each frame with their exact time (USB: the FM-1 stamps them) or the frame's (bt: as Bluetooth
 * bursts deliver them); xstart / xstop; xcheck: each step against the outside tick it belongs to */
static int rt_f8, rt_fa, rt_fc;
static int notes_on, notes_off;                 /* MIDI notes out: counted (notes) */
static uint32_t nout_last;
void plat_midi_msg(uint32_t m) { if ((m & 0xF0u) == 0x90u) { notes_on++; nout_last = m; } else notes_off++; }
void plat_midi_rt(uint8_t st) { if (st == 0xF8) rt_f8++; else if (st == 0xFA) rt_fa++; else if (st == 0xFC) rt_fc++; }
static double x_bpm, x_next;              /* samples */
static int x_bt, x_run;
static double x_jit;                      /* xclock BPM jit MS: each tick stamped up to MS late (uniform) */
static unsigned x_rng = 1u;
static int x_drop;                         /* xdrop N: the next N ticks are lost (an overrun) */
static long x_n;
static double x_at[1 << 15];
static long st_n, st_chk;
static double st_at[1 << 15];
static long st_k[1 << 15];                  /* each step's number (tick_count): a restart may jump to a bar line */
static int st_head = -1;
static uint32_t st_tc;

static int sim_bt, sim_bt_on;            /* bt 1: as the Bluetooth build (linked at once when on) */
int plat_bt_avail(void) { return sim_bt; }
void plat_bt_enable(int on) { sim_bt_on = on && sim_bt; }
int plat_bt_state(void) { return sim_bt_on ? 4 : 0; }
const char *plat_bt_peer(void) { return sim_bt_on ? "FOMAJAM 1A2B" : ""; }

#ifdef PL_LINK
/* the Link build's session, simulated (sim_link: build.sh): a timeline (beat 0 at sample lk_s0, lk_bpm), its peers and its
 * start / stop, as fm1_radio.c gives them from link.c. lk on BPM PEERS | lk off | lk play 1|0 (a peer's start / stop) |
 * lk tempo BPM (a peer's change: the beat now kept) | lk check MS: each step since against its sixteenth on the
 * timeline (MS: the limit), and the run's step 0 against the bar line */
static int lk_on_, lk_peers_, lk_play_, lk_want_;
static double lk_bpm_ = 120.0, lk_s0_, lk_anchor_;
static long lk_chk_;
static uint8_t lk_rec_[336];
static double lk_spb(void) { return 60.0 * SR / lk_bpm_; }
static double lk_beat(double s) { return (s - lk_s0_) / lk_spb(); }
static double lk_at(double b) { return lk_s0_ + b * lk_spb(); }
int plat_lk_on(void) { return lk_on_ && lk_want_; }
int plat_lk_peers(void) { return plat_lk_on() ? lk_peers_ : 0; }
float plat_lk_bpm(void) { return plat_lk_on() ? (float)lk_bpm_ : 0.0f; }
static void lk_tempo(double bpm) { double b = lk_beat((double)eng_now()); lk_bpm_ = bpm; lk_s0_ = (double)eng_now() - b * lk_spb(); }
void plat_lk_set_bpm(float bpm) { if (plat_lk_on()) lk_tempo((double)bpm); }
int plat_lk_playing(void) { return plat_lk_on() && lk_play_; }
void plat_lk_set_playing(int on) { if (plat_lk_on()) lk_play_ = on; }
int plat_lk_bar_at(int now, uint32_t *at)
{
    double t = (double)eng_now() + 0.03 * SR, b;
    if (!plat_lk_on()) return 0;
    b = lk_beat(t);
    if (now && !lk_peers_) {                    /* alone: a bar made to begin at once */
        lk_anchor_ = (double)((long)(b / 4.0) + 1) * 4.0;
        lk_s0_ = t - lk_anchor_ * lk_spb();
    } else {
        lk_anchor_ = b <= 0.0 ? 0.0 : (double)(long)((b + 3.999999) / 4.0) * 4.0;
    }
    *at = (uint32_t)(lk_at(lk_anchor_) + 0.5);
    printf("lk: run starts at beat %.0f (%s), %.1f ms from now\n", lk_anchor_, now && !lk_peers_ ? "alone: at once" : "the next bar",
           (lk_at(lk_anchor_) - (double)eng_now()) * 1000.0 / SR);
    return 1;
}
int plat_lk_step_at(uint32_t k, uint32_t *at)
{
    if (!plat_lk_on()) return 0;
    *at = (uint32_t)(lk_at(lk_anchor_ + (double)k * 0.25) + 0.5);
    return 1;
}
void plat_lk_enable(int on, int ap) { (void)ap; lk_want_ = on; }
void plat_lk_caption(char *out, int n) { snprintf(out, (size_t)n, "Link: %d peers, %d bpm", plat_lk_peers(), (int)(plat_lk_bpm() + 0.5f)); }
uint32_t plat_lk_state(void) { return (uint32_t)plat_lk_on() | (uint32_t)lk_peers_ << 1; }
uint8_t *plat_radio_rec(int *n) { *n = (int)sizeof lk_rec_; return lk_rec_; }
int plat_radio_rec_dirty(void) { return 0; }
#endif

int sim_hp = 0;
static int stems_watch;
static float stem_pk[4];
int plat_headphones(void) { return sim_hp; }

static pl_input_t in = {.battery = 255};
static uint32_t ms;
static FILE *wavf;
static long wav_frames;
static char outdir[256] = ".";

static void wav_begin(const char *fn)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", outdir, fn);
    wavf = fopen(p, "wb");
    if (!wavf) { fprintf(stderr, "cannot write %s\n", p); return; }
    fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data\0\0\0\0", 1, 44, wavf);
    wav_frames = 0;
}
static void wav_end(void)
{
    uint32_t v;
    if (!wavf) return;
    v = (uint32_t)(36 + wav_frames * 4); fseek(wavf, 4, SEEK_SET); fwrite(&v, 4, 1, wavf);
    v = (uint32_t)(wav_frames * 4); fseek(wavf, 40, SEEK_SET); fwrite(&v, 4, 1, wavf);
    fclose(wavf);
    wavf = 0;
}

static mir_fingers_t fingers;              /* a finger on the mirrored screen (touch X Y, touch -), as the FM-1 takes it */
static int touch_up;
static void touch(int x, int y)
{
    uint8_t m[9] = {0x7D, 'F', 'T', 1, 0, (uint8_t)(x & 127), (uint8_t)(x >> 7), (uint8_t)(y & 127), (uint8_t)(y >> 7)};
    if (x < 0) m[3] = 0;
    touch_up += mir_fingers_update(&fingers, m, ui_touch_keys);
    ui_touch_at(x >= 0, x, y);
}
static double audio_acc;
static float peak;
static void run_ms(uint32_t dt)
{
    uint32_t end = ms + dt;
    while (ms < end) {
        float L[128], R[128];
        int i;
        /* audio for one ~16.7 ms frame, in halves of 128 as the I2S takes them */
        audio_acc += SR / 60.0;
        while (audio_acc >= 128.0) {
            audio_acc -= 128.0;
            pl_app_audio(L, R, 128);
            if (stems_watch) {                    /* the stems' peaks (STEMS), and the sum against the bus */
                int c, j;
                for (c = 0; c < 4; c++) for (j = 0; j < 128; j++) {
                    float v = eng_stem(c)[j]; if (v < 0) v = -v;
                    if (v > stem_pk[c]) stem_pk[c] = v;
                }
            }
            for (i = 0; i < 128; i++) {
                if (L[i] > peak) peak = L[i];
                if (-L[i] > peak) peak = -L[i];
                if (wavf) {
                    int16_t s[2] = {(int16_t)(L[i] * 32767.0f), (int16_t)(R[i] * 32767.0f)};
                    fwrite(s, 2, 2, wavf);
                    wav_frames++;
                }
            }
        }
        ms += 17;
        if (x_bpm > 0.0) {                       /* the outside clock's ticks of this frame */
            double now = (double)eng_now();
            while (x_next <= now) {
                if (x_run) x_at[x_n++ & 32767] = x_next;
                if (x_drop > 0) x_drop--; else { double j = 0.0; if (x_jit > 0.0) { x_rng = x_rng * 1103515245u + 12345u; j = (double)((x_rng >> 8) & 0xFFFF) / 65536.0 * x_jit * SR / 1000.0; }
                  seq_clock_in(0xF8, x_bt ? (uint32_t)now : (uint32_t)(x_next + j)); }
                x_next += SR * 60.0 / x_bpm / 24.0;
            }
        }
        if (Q.playing && Q.tick_count != st_tc) {   /* the steps scheduled since: their times */
            long pend = (long)((Q.ring_head - st_head) & 15), j = 0;
            while (st_head != Q.ring_head) {
                st_head = (st_head + 1) & 15;
                st_k[st_n & 32767] = (long)Q.tick_count - pend + j++;
                st_at[st_n++ & 32767] = (double)Q.ring_t[st_head];
            }
        }
        st_tc = Q.tick_count;
        {
            pl_input_t v = in;
            v.keys |= mir_fingers_keys(&fingers);
            if (touch_up) ui_touch_bend(touch_up);
            touch_up = 0;
            pl_app_frame(&v, ms);
        }
        memset(in.enc, 0, sizeof in.enc);
    }
}

/* the notes as they fire (seq_trigger): hitlog N prints the next N */
static int hit_log;
void sim_hit(int ch, uint32_t when, float vol, float pit, float pan, float xfm, float morph)
{
    if (hit_log <= 0) return;
    hit_log--;
    printf("%7.1f ms ", (double)when * 1000.0 / SR);
    printf("hit %c vol %.2f pit %+.0f pan %+.2f fm %.2f morph %.2f\n", "KSHP"[ch & 3], (double)vol, (double)pit, (double)pan, (double)xfm, (double)morph);
}

static void shot(const char *name)
{
    char p[512];
    FILE *f;
    int x, y, i;
    uint16_t ink = col_ink, paper = col_paper;
    snprintf(p, sizeof p, "%s/%s.ppm", outdir, name);
    f = fopen(p, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", p); return; }
    fprintf(f, "P6\n240 240\n255\n");
    for (y = 0; y < 240; y++)
        for (x = 0; x < 240; x++) {
            int bit = (g_fb[y * GSTRIDE + (x >> 3)] >> (7 - (x & 7))) & 1;
            uint16_t c = bit ? ink : paper;
            if (pl_wheel) (void)pl_wheel_px(x, y, bit, pl_wheel - 1, &c);
            uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
    snprintf(p, sizeof p, "%s/%s.leds", outdir, name);
    f = fopen(p, "w");
    if (!f) return;
    for (i = 0; i < NLEDS; i++) fprintf(f, "%d ", pl_leds[i]);
    fprintf(f, "\n%u %u\n", in.buttons, in.keys);
    fclose(f);
}

static const char *const BTN[NBTN] = {"FX", "SCL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"};
static const char *const BLK[NBK] = {"K", "S", "H", "P", "S1", "S2", "S3", "S4", "MUTE", "CLEAR", "UNDO"};
static const char *const ENC[NENC] = {"SELECT", "ALGO", "PRESETS", "K1", "K2", "K3", "K4"};

static int ctrl(const char *n, int *is_key)   /* bit index; *is_key 1 = note key */
{
    int i;
    for (i = 0; i < NBTN; i++) if (!strcmp(n, BTN[i])) { *is_key = 0; return i; }
    for (i = 0; i < NBK; i++) if (!strcmp(n, BLK[i])) { *is_key = 1; return BLACK_KEY[i]; }
    if (n[0] == 'w') { i = atoi(n + 1); if (i >= 1 && i <= 16) { *is_key = 1; return WHITE_KEY[i - 1]; } }
    fprintf(stderr, "unknown control %s\n", n);
    exit(2);
}

static void set(const char *n, int down)
{
    int k, b = ctrl(n, &k);
    uint32_t *m = k ? &in.keys : &in.buttons;
    if (down) *m |= 1u << b; else *m &= ~(1u << b);
}

int main(int argc, char **argv)
{
    FILE *sf;
    char line[256];
    if (argc < 2) { fprintf(stderr, "usage: sim SCRIPT [OUTDIR]\n"); return 1; }
    if (argc > 2) snprintf(outdir, sizeof outdir, "%s", argv[2]);
    memset(flash, 0xFF, sizeof flash);
    mkdir(outdir, 0755);
    mkdir("out", 0755);       /* the scripts keep flash images there */
    sf = fopen(argv[1], "r");
    if (!sf) { perror(argv[1]); return 1; }
    in.master = 800;
    ms = 1000;
    {   /* a flash image given first ('flash load' before anything else) */
        long pos = ftell(sf);
        if (fgets(line, sizeof line, sf) && !strncmp(line, "flash load ", 11)) {
            FILE *ff;
            line[strcspn(line, "\r\n")] = 0;
            ff = fopen(line + 11, "rb");
            if (ff) { fread(flash, 1, sizeof flash, ff); fclose(ff); }
        } else {
            fseek(sf, pos, SEEK_SET);
        }
    }
    pl_app_init(SR, ms);
    while (fgets(line, sizeof line, sf)) {
        char cmd[32], a[64], b[64], arg3[64], arg4[64];
        int n;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        a[0] = b[0] = arg3[0] = arg4[0] = 0;
        n = sscanf(line, "%31s %63s %63s %63s %63s", cmd, a, b, arg3, arg4);
        if (n < 1) continue;
        if (!strcmp(cmd, "wait")) run_ms((uint32_t)atoi(a));
        else if (!strcmp(cmd, "down")) { set(a, 1); run_ms(17); }
        else if (!strcmp(cmd, "up")) { set(a, 0); run_ms(17); }
        else if (!strcmp(cmd, "tap")) { set(a, 1); run_ms(n > 2 ? (uint32_t)atoi(b) : 80); set(a, 0); run_ms(34); }
        else if (!strcmp(cmd, "turn")) {
            int i, c = atoi(b);
            for (i = 0; i < NENC; i++) if (!strcmp(a, ENC[i])) in.enc[i] = (int16_t)c;
            run_ms(17);
        } else if (!strcmp(cmd, "pot")) in.master = (uint16_t)atoi(a);
        else if (!strcmp(cmd, "hp")) sim_hp = atoi(a);
        else if (!strcmp(cmd, "bt")) sim_bt = atoi(a);
        else if (!strcmp(cmd, "xclock")) { x_bpm = atof(a); x_bt = !strcmp(b, "bt"); x_jit = !strcmp(b, "jit") ? atof(arg3) : 0.0; if (x_next < (double)eng_now()) x_next = (double)eng_now(); }
        else if (!strcmp(cmd, "xstart")) {        /* a leader's start: its first tick with it */
            x_next = (double)eng_now(); x_n = 0; x_run = 1;
            seq_clock_in(0xFA, (uint32_t)x_next);
            st_n = 0; st_chk = 0; st_head = Q.ring_head; st_tc = Q.tick_count;
        }
        else if (!strcmp(cmd, "xdrop")) x_drop = atoi(a);
        else if (!strcmp(cmd, "xstop")) { seq_clock_in(0xFC, eng_now()); x_run = 0; }
        else if (!strcmp(cmd, "midiclk")) printf("clock out: FA %d F8 %d FC %d\n", rt_fa, rt_f8, rt_fc);
        else if (!strcmp(cmd, "xcheck")) {        /* the steps since the last xcheck, after the first 3 s */
            long k, k1 = st_n;
            double mx = 0, sum = 0; long cnt = 0;
            for (k = st_chk; k < k1; k++) {
                long tk = st_k[k & 32767] * 6;    /* step k: the outside tick 6k (from 0: the start's) */
                double e;
                if (tk >= x_n || x_at[tk & 32767] - x_at[0] < SR * 3.0) continue;
                e = st_at[k & 32767] - x_at[tk & 32767];
                if (e < 0) e = -e;
                if (e > mx) mx = e;
                sum += e; cnt++;
                if (getenv("XDBG")) printf("step %ld err %.1f ms\n", k, (st_at[k & 32767] - x_at[tk & 32767]) / SR * 1000.0);
            }
            st_chk = k1;
            printf("xcheck: ext %.1f bpm, followed %.1f, steps off by avg %.2f ms, max %.2f ms (%ld steps)\n", x_bpm,
                   (double)seq_ext_bpm(), cnt ? sum / cnt / SR * 1000.0 : 0.0, mx / SR * 1000.0, cnt);
            if (a[0] && mx / SR * 1000.0 > atof(a)) { printf("xcheck: FAIL, more than %s ms off\n", a); return 1; }   /* xcheck MS: a limit */
        }
#ifdef PL_LINK
        else if (!strcmp(cmd, "lk")) {
            if (!strcmp(a, "on")) { lk_on_ = 1; lk_bpm_ = n > 2 ? atof(b) : 120.0; lk_peers_ = n > 3 ? atoi(arg3) : 0; lk_s0_ = (double)eng_now() - 1.37 * lk_spb(); }
            else if (!strcmp(a, "off")) lk_on_ = 0;
            else if (!strcmp(a, "play")) lk_play_ = atoi(b);
            else if (!strcmp(a, "tempo")) lk_tempo(atof(b));
            else if (!strcmp(a, "state")) printf("lk: playing %d, seq %d, song %d bpm, session %.1f bpm, sync %d\n", lk_play_, Q.playing, S.bpm, lk_bpm_, SET.sync);
            else if (!strcmp(a, "check")) {     /* each step scheduled since: off its sixteenth by how much */
                long k, k1 = st_n, cnt = 0;
                double mx = 0, sum = 0;
                for (k = lk_chk_; k < k1; k++) {
                    double e = st_at[k & 32767] - lk_at(lk_anchor_ + (double)st_k[k & 32767] * 0.25);
                    if (st_at[k & 32767] < (double)eng_now() - 4.0 * SR) continue;
                    if (getenv("XDBG")) printf("step %ld (k %ld) err %.2f ms\n", k, st_k[k & 32767], e / SR * 1000.0);
                    if (e < 0) e = -e;
                    if (e > mx) mx = e;
                    sum += e; cnt++;
                }
                lk_chk_ = k1;
                printf("lk check: %ld steps, off by avg %.2f ms, max %.2f ms\n", cnt, cnt ? sum / cnt / SR * 1000.0 : 0.0, mx / SR * 1000.0);
                if (b[0] && mx / SR * 1000.0 > atof(b)) { printf("lk check: FAIL, more than %s ms off\n", b); return 1; }
            }
            else if (!strcmp(a, "mark")) { lk_chk_ = st_n; }   /* (the steps before: not checked) */
        }
#endif
        else if (!strcmp(cmd, "shot")) shot(a);
        else if (!strcmp(cmd, "wav")) { if (!strcmp(a, "off")) wav_end(); else wav_begin(a); }
        else if (!strcmp(cmd, "flash") && !strcmp(a, "save")) {
            FILE *ff = fopen(b, "wb");
            if (!ff) { fprintf(stderr, "cannot write %s\n", b); continue; }
            fwrite(flash, 1, sizeof flash, ff);
            fclose(ff);
        } else if (!strcmp(cmd, "echo")) printf("%s\n", line + 5);
        else if (!strcmp(cmd, "steps")) {        /* the current track's steps as a row: . note, number = vol */
            int i, t = a[0] ? atoi(a) : Q.cur;
            char row[17];
            for (i = 0; i < 16; i++) { const step_t *st = &S.pat[Q.cur_slot].t[t].s[i]; row[i] = st->on ? (char)('0' + st->vol) : '.'; }
            row[16] = 0;
            printf("slot %d track %d: %s len=%d 1/%d\n", Q.cur_slot + 1, t, row, S.pat[Q.cur_slot].t[t].len, trk_note(&S.pat[Q.cur_slot].t[t]));
        }
        else if (!strcmp(cmd, "hitlog")) hit_log = atoi(a);
        else if (!strcmp(cmd, "songtrip")) {     /* the song out to bytes and back in (what a save and a load do) */
            static uint8_t sb[1 << 17];
            int len = store_song_encode(sb, (int)sizeof sb), r = len > 0 ? store_song_decode(sb, len) : -2;
            printf("songtrip: %d bytes, decode %d\n", len, r);
        }
        else if (!strcmp(cmd, "songout")) {      /* the song as the viewer page gets it for a WAV, to a file */
            int len = store_snap();
            FILE *f = fopen(a, "wb");
            if (f && len > 0) { fwrite(store_snap_bytes(), 1, (size_t)len, f); }
            if (f) fclose(f);
            printf("songout: %d bytes\n", len);
        }
        else if (!strcmp(cmd, "songin") || !strcmp(cmd, "libput") || !strcmp(cmd, "userput")) {
            /* the viewer page's upload: songin FILE (asks to load it), libput N FILE (restore: slot N, "-" empty),
             * userput FILE (restore: user sounds) */
            const char *fn = cmd[0] == 'l' ? b : a;
            uint8_t *bl = store_upload();
            int len = 0, r;
            FILE *f = strcmp(fn, "-") ? fopen(fn, "rb") : 0;
            if (f) { len = (int)fread(bl, 1, (size_t)store_blob_max(), f); fclose(f); }
            if (cmd[0] == 's') r = ui_xfer_ask(1, len);
            else if (cmd[0] == 'l') r = ui_xfer_slot(atoi(a), len);
            else r = ui_xfer_user(len);
            printf("%s: %d bytes, %d\n", cmd, len, r);
        }
        else if (!strcmp(cmd, "libout") || !strcmp(cmd, "userout")) {   /* libout N FILE: a slot as it lies; userout FILE */
            int len = cmd[0] == 'l' ? store_slot_raw(atoi(a)) : store_user_raw();
            FILE *f = fopen(cmd[0] == 'l' ? b : a, "wb");
            if (f && len > 0) fwrite(store_snap_bytes(), 1, (size_t)len, f);
            if (f) fclose(f);
            printf("%s: %d bytes\n", cmd, len);
        }
        else if (!strcmp(cmd, "xarm")) printf("xarm: %d\n", ui_xfer_ask(2, 0));
        else if (!strcmp(cmd, "xstate")) printf("xstate: %d\n", ui_xfer_state());
        else if (!strcmp(cmd, "loadslot")) printf("loadslot: %d\n", plat_load_slot(atoi(a)));
        else if (!strcmp(cmd, "xdone")) { ui_xfer_done(); printf("xdone\n"); }
        else if (!strcmp(cmd, "lib")) {     /* the library: each slot's tempo and patterns, or - */
            int k, bp, pt; printf("lib");
            for (k = 1; k <= 16; k++) { if (plat_slot_info(k, &bp, &pt)) printf(" %d:%d/%d", k, bp, pt); else printf(" %d:-", k); }
            printf("\n");
        }
        else if (!strcmp(cmd, "kitsave") || !strcmp(cmd, "kitload")) {   /* the viewer page's kit file, as bytes */
            static uint8_t kb[16][128];
            static int kn[16];
            int i, ok = 0;
            if (cmd[3] == 's') for (i = 0; i < 16; i++) kn[i] = ui_kit_out(i, kb[i], 128);
            else { for (i = 0; i < 16; i++) ok += ui_kit_in(i, kb[i], kn[i]); ui_kit_in_done(); }
            printf("%s %d bytes a sound%s\n", cmd, kn[0], cmd[3] == 'l' ? (ok == 16 ? ", 16 taken" : ", not all taken") : "");
        }
        else if (!strcmp(cmd, "rollsyn")) {  /* rollsyn [0|1]: roll everything (2.2) until P has a synth (1) or not (0) */
            int want = a[0] ? atoi(a) : 1, nr, tk;
            for (nr = 0; nr < 200; nr++) {
                rnd_new_cuts(); rnd_kit(-1);
                for (tk = 0; tk < NTRK; tk++) rnd_track(tk);
                if (lab_synth(KIT(3, 0).p) == want) break;
            }
            printf("rolled %d x\n", nr + 1);
        }
        else if (!strcmp(cmd, "syn")) {      /* P's line: the sound, the key, each note's pitch / gate / bend */
            int i;
            const track_t *tr = &S.pat[Q.cur_slot].t[3];
            printf("%-8s %-8s key %+d len %2d |", style_name(SET.rnd_style), lab_synth(KIT(3, 0).p) ? KIT(3, 0).name : "(perc)",
                   SHAPE(3, 0).tune, tr->len);
            for (i = 0; i < 16; i++) { const step_t *x = &tr->s[i]; if (x->on) printf(" %d:%+d/%d/%d", i, x->pit, x->len, x->bnd); }
            printf("\n");
        }
        else if (!strcmp(cmd, "mix")) printf("mix vol %d comp %d drive %d verb %d (%+d)\n", S.mix.vol, S.mix.comp, S.mix.drive, S.mix.verb, mix_verb());
        else if (!strcmp(cmd, "tonal")) {    /* every track: its sound, length, clock, each note's pitch / gate (2.2) */
            int i, t;
            printf("%s\n", style_name(SET.rnd_style));
            for (t = 0; t < NTRK; t++) {
                const track_t *tr = &S.pat[Q.cur_slot].t[t];
                printf("  %c %-8s%s key %+d len %2d /%d |", "KSHP"[t], KIT(t, 0).name, lab_synth(KIT(t, 0).p) ? "" : " !drum",
                       SHAPE(t, 0).tune, tr->len, trk_div(tr));
                for (i = 0; i < 16; i++) { const step_t *x = &tr->s[i]; if (x->on) { printf(" %d:%+d/%d", i, x->pit, x->len); if (x->met > 1) printf("@%d%d", x->met, x->mph); } }
                printf("\n");
            }
        }
        else if (!strcmp(cmd, "kitdump")) {  /* the current kit: per sound pitch, decay, mod, noise, cutoff, tune/dec/tone */
            int t, k;
            for (t = 0; t < NTRK; t++) for (k = 0; k < 4; k++) {
                const sound_t *v = &KIT(t, k); const shape_t *h = &SHAPE(t, k);
                printf("snd %d %d %.1f %.3f %.0f %.2f %.0f %d %d %d\n", t, k, (double)v->p[1], (double)v->p[3], (double)v->p[4], (double)v->p[13], (double)v->p[8], h->tune, h->dec, h->tone);
            }
        }
        else if (!strcmp(cmd, "psnd")) {     /* a sound's 18 values as the lab shows them: psnd TRACK SOUND */
            int t = atoi(a) & 3, k = atoi(b) & 3, i; char v[24];
            printf("psnd %s:", KIT(t, k).name);
            for (i = 0; i < ENG_NPARAM; i++) { lab_text(t, k, i, v, sizeof v); printf(" %s=%s", lab_rowname(t, k, i), v); }
            printf("\n");
        }
        else if (!strcmp(cmd, "verb")) printf("verb %+d pre %d (%d ms) cut %+d (%d hz) tone %+d\n", mix_verb(), S.mix.pre, verb_pre_ms(), S.mix.cut, verb_cut_hz(), S.mix.tone);
        else if (!strcmp(cmd, "kits")) {     /* each pattern's kit: a checksum, and whether it has its own */
            int nn; printf("kits");
            for (nn = 0; nn < SLOTS; nn++) {
                const uint8_t *q = (const uint8_t *)S.kit[nn]; uint32_t h = 2166136261u; size_t i;
                for (i = 0; i < sizeof S.kit[nn]; i++) h = (h ^ q[i]) * 16777619u;
                printf(" %02d:%04x%s", nn + 1, (unsigned)(h & 0xFFFF), S.kown[nn] ? "" : "-");
            }
            printf("\n");
        }
        else if (!strcmp(cmd, "fxbits")) printf("fx shown %04x\n", Q.shown_bits);
        else if (!strcmp(cmd, "note")) {     /* note STATUS NOTE VEL (hex status): MIDI IN, as the jack or USB gives it */
            ui_notes_in((uint8_t)strtol(a, 0, 16), (uint8_t)atoi(b), (uint8_t)atoi(arg3));
            printf("note %s %s %s -> last %d %d %d sel %c\n", a, b, arg3, notes_last[0], notes_last[1], notes_last[2], "KSHP"[Q.cur]);
        }
        else if (!strcmp(cmd, "lfo")) { int k; for (k = 0; k < NLFO; k++) printf("lfo %d: shape %d rate %d tgt %d dep %d\n", k, S.lfo[k].shape, S.lfo[k].rate, S.lfo[k].tgt, S.lfo[k].dep); }
        else if (!strcmp(cmd, "stepv")) {        /* the current track's notes: step:vol/pitch/delay/pan */
            int i, t = a[0] ? atoi(a) : Q.cur;
            printf("track %d:", t);
            for (i = 0; i < 16; i++) {
                const step_t *st = &S.pat[Q.cur_slot].t[t].s[i];
                if (st->on) printf(" %d:%d/%d/%d/%d", i + 1, st->vol, st->pit, st->dly, st->pan);
            }
            printf("\n");
        }
        else if (!strcmp(cmd, "setstep")) {      /* setstep T I [SND]: a default note on track T (0..3), step I (0..15) of the pattern in use */
            step_t *st = &S.pat[Q.cur_slot].t[atoi(a) & 3].s[atoi(b) & 15];
            *st = step_default(atoi(a) & 3);
            if (n >= 4) st->snd = (int8_t)(atoi(arg3) & 3);
            if (n >= 5) st->pit = (int8_t)atoi(arg4);
        }
        else if (!strcmp(cmd, "tag")) {          /* tag T S: that slot's place in the sound list (K10, T06) */
            char t[8];
            if (!lab_browse_tag(atoi(a) & 3, atoi(b) & 3, t, sizeof t)) { t[0] = 45; t[1] = 0; }
            printf("tag %s\n", t);
        }
        else if (!strcmp(cmd, "setsnd")) {       /* setsnd T S NAME: a factory sound (by name) into slot S of track T */
            int f;
            char *u;
            for (u = arg3; *u; u++) if (*u == '_') *u = ' ';   /* sub_bass: "sub bass" */
            for (f = 0; f < LAB_NF; f++) if (!strcmp(LAB_F[f].name, arg3)) break;
            if (f < LAB_NF) { KIT(atoi(a) & 3, atoi(b) & 3) = lab_factory(f); kit_send_all(); }
            else printf("no sound %s\n", arg3);
        }
        else if (!strcmp(cmd, "fill")) {         /* a big song: every step of every pattern, a kit of its own each */
            int nn, t, i, k;
            for (nn = 0; nn < SLOTS; nn++) {
                S.kown[nn] = 1;
                for (t = 0; t < NTRK; t++) {
                    for (i = 0; i < 16; i++) { step_t *st = &S.pat[nn].t[t].s[i]; st->on = 1; st->vol = (uint8_t)(1 + (i * 7 + nn) % 7); }
                    if (nn < 4) for (k = 0; k < 4; k++) S.kit[nn][t][k].p[1] += 0.001f * (float)(nn + 1);
                }
            }
            ui_mark_dirty();
            printf("song bytes: %d\n", store_song_encode(scratch, sizeof scratch));
        }
        else if (!strcmp(cmd, "lp")) {      /* lp NOTE 1|0: a pad (11..88) or a button (CC 19..89, 91..98) */
            int d1 = atoi(a), on = n >= 3 ? atoi(b) : 1, cc = d1 % 10 == 9 || d1 > 90;
            uint8_t mk[3];
            if (sim_model == 5) { if (mk1_led(d1, on ? 127 : 0, mk)) grid_event(mk[0], mk[1], mk[2]); }   /* (as the MK1 sends it) */
            else
            grid_event((uint8_t)(cc ? 0xB0 : on ? 0x90 : 0x80), (uint8_t)d1, (uint8_t)(on ? 127 : 0));
        }
        else if (!strcmp(cmd, "model")) sim_model = atoi(a);
        else if (!strcmp(cmd, "mono")) { sim_model = atoi(a) ? 4 : 0; sim_cols = atoi(a); memset(mono_lv, 0, sizeof mono_lv); mono_sent = 0; }   /* mono 16|8|0: a monome grid of that many columns */
        else if (!strcmp(cmd, "mkey")) grid_mono_key(atoi(a), atoi(b), n >= 4 ? atoi(arg3) : 1);   /* mkey X Y 1|0 */
        else if (!strcmp(cmd, "mdump")) {          /* the grid's levels, a row a line (0..9 a..f), and how many words went out */
            int x, y;
            printf("mono %d cols, %d words\n", sim_cols, mono_sent);
            for (y = 0; y < 8; y++) { for (x = 0; x < sim_cols; x++) putchar("0123456789abcdef"[mono_lv[x][y]]); putchar('\n'); }
        }
        else if (!strcmp(cmd, "pad")) grid_event((uint8_t)(atoi(b) ? 0x99 : 0x89), (uint8_t)atoi(a), (uint8_t)(atoi(b) ? (n >= 4 ? atoi(arg3) : 100) : 0));   /* pad NOTE 1|0, ch 10 */
        else if (!strcmp(cmd, "lpshot")) lpshot(outdir, a);
        else if (!strcmp(cmd, "song")) { int k; printf("song"); for (k = 0; k < SLOTS; k++) printf(" %d", S.song[k]); printf(" | page %d\n", U.page); }
        else if (!strcmp(cmd, "padat")) grid_event(0xA9, (uint8_t)atoi(a), (uint8_t)atoi(b));   /* padat NOTE PRESSURE */
        else if (!strcmp(cmd, "chanat")) grid_event(0xD9, (uint8_t)atoi(a), 0);                    /* chanat PRESSURE */
        else if (!strcmp(cmd, "fxamt")) printf("fxamt %.2f\n", (double)S.fxamt[atoi(a) % NFX]);
        else if (!strcmp(cmd, "cur")) printf("cur track %d\n", Q.cur);                              /* the selected track 0..3 */
        else if (!strcmp(cmd, "fills")) {    /* the marks of the pattern in use, a row each: . empty, x plays, F only in a fill, n not in one */
            int tk, sk; printf("fills");
            for (tk = 0; tk < NTRK; tk++) { printf(" "); for (sk = 0; sk < STEPS; sk++) { const step_t *st = &S.pat[Q.cur_slot].t[tk].s[sk]; printf("%c", !st->on ? '.' : "xFn?"[st->fill]); } }
            printf(" every %d now %d held %d\n", S.fill_every, Q.fill, Q.fill_held);
        }
        else if (!strcmp(cmd, "lfooff")) {   /* the LFOs that pause: PATTERN:its LFOs (0..19), and how many run here */
            int sn, k, c = 0; printf("lfooff");
            for (sn = 0; sn < SLOTS; sn++) for (k = 0; k < NLFO; k++) if ((S.pat[sn].lfo_off[k >> 3] >> (k & 7)) & 1) printf(" %d:%d", sn + 1, k);
            for (k = 0; k < NLFOG; k++) { int m = lfo_group_on(k); while (m) { c += m & 1; m >>= 1; } }
            printf(" run %d\n", c);
        }
        else if (!strcmp(cmd, "lfosel")) printf("lfo tab %d row %d\n", ui_lfo_grp(), ui_lfo_row() + 1);   /* LFO: the tab (0 all) and row */
        else if (!strcmp(cmd, "len")) { int tt; printf("len"); for (tt = 0; tt < NTRK; tt++) printf(" %d", S.pat[Q.cur_slot].t[tt].len); printf("\n"); }   /* the tracks' lengths */
        else if (!strcmp(cmd, "helpp")) printf("help %d\n", U.help);   /* the help page shown, 0 none */
        else if (!strcmp(cmd, "keylast")) printf("keylast %d\n", ui_keys_last());   /* keyboard: the last key played */
        else if (!strcmp(cmd, "page")) printf("page %d\n", U.page);   /* the page shown (PG_*) */
        else if (!strcmp(cmd, "batt")) in.battery = (uint8_t)atoi(a);   /* 0..3 bars, 4 USB, 255 not known */
        else if (!strcmp(cmd, "fxkeys")) { int k; printf("fxkeys"); for (k = 0; k < NFX; k++) printf(" %s:%.2f", FXDEF[fx_of(k)].name, (double)S.fxamt[k]); printf("\n"); }
        else if (!strcmp(cmd, "fxon")) { int k; printf("fxon algo %d", algo_k); for (k = 0; k < NFX; k++) if ((Q.shown_bits >> k) & 1u) printf(" %d", k + 1); printf("\n"); }   /* the effects at work now */
        else if (!strcmp(cmd, "lane")) { int fk, st; printf("lane"); for (st = 0; st < STEPS; st++) { printf(" "); for (fk = 0; fk < NFX; fk++) if ((S.pat[Q.cur_slot].fx[st].mask >> fk) & 1u) printf("%d", fk + 1); if (!S.pat[Q.cur_slot].fx[st].mask) printf("."); } printf("\n"); }
        else if (!strcmp(cmd, "where")) printf("where slot %d step %d swing %d bpm %d\n", Q.cur_slot + 1, (int)(Q.tick_count % STEPS), S.swing, S.bpm);   /* the pattern playing, its step */
        else if (!strcmp(cmd, "midi")) {   /* midi ST D1 D2 (hex status, decimal data): as from a computer or the jack */
            uint8_t mst = (uint8_t)strtol(a, 0, 16), m1 = (uint8_t)atoi(b), m2 = (uint8_t)atoi(arg3);
            if (!ui_map_in(mst, m1, m2) && (mst & 0xE0u) == 0x80u) ui_notes_in(mst, m1, m2);
        }
        else if (!strcmp(cmd, "morph")) printf("morph %.2f\n", (double)S.morph);
        else if (!strcmp(cmd, "notes")) printf("notes on %d off %d last %02X %d %d\n", notes_on, notes_off, nout_last & 0xFFu, (int)(nout_last >> 8 & 0x7Fu), (int)(nout_last >> 16 & 0x7Fu));   /* MIDI notes out */
        else if (!strcmp(cmd, "outgain")) printf("outgain usb %d engine %.2f speaker %.2f\n", SET.usb_only, (double)eng_master_now(), (double)sim_out_gain);
        else if (!strcmp(cmd, "lanepos")) printf("lanepos %d of %d, 1/%d\n", lane_shown + 1, S.pat[Q.cur_slot].fx_len ? S.pat[Q.cur_slot].fx_len : STEPS, 16 >> (S.pat[Q.cur_slot].fx_div & 3));   /* the lane's playhead */
        else if (!strcmp(cmd, "settings")) printf("settings pal %d inv %d leds %d algo %d\n", SET.palette, SET.invert, SET.leds, SET.algo);
        else if (!strcmp(cmd, "lit")) {   /* the buttons lit fully (LED_ON), after the LEDs are worked out */
            int lb; ui_leds(); printf("lit %d", U.page);
            for (lb = 0; lb < NBTN; lb++) if (pl_leds[lb] == LED_ON) printf(" %s", BTN[lb]);
            printf("\n");
        }
        else if (!strcmp(cmd, "slotleds")) {   /* the keys 1..4: their light levels (0 off .. 4 on) */
            int sk; ui_leds(); printf("slotleds");
            for (sk = 0; sk < 4; sk++) printf(" %d", pl_leds[NBTN + BLACK_KEY[BK_S1 + sk]]);
            printf("\n");
        }
        else if (!strcmp(cmd, "colours")) printf("colours pal %d ink %04X paper %04X own %d %d %d / %d %d %d wheel %d\n", SET.palette, col_ink, col_paper,
            SET.own[0][0], SET.own[0][1], SET.own[0][2], SET.own[1][0], SET.own[1][1], SET.own[1][2], pl_wheel);
        else if (!strcmp(cmd, "held")) printf("held %d\n", tracks_held());   /* the track key held, -1 none */
        else if (!strcmp(cmd, "touchmap")) {   /* the key under each pixel (bit index, -1: none), for a picture of the touch areas */
            int tx, ty; printf("touchmap\n");
            for (ty = 0; ty < 240; ty++) { for (tx = 0; tx < 240; tx++) { uint32_t kb = ui_touch_keys(tx, ty); int kbit = -1; while (kb) { kbit++; kb >>= 1; } printf("%d ", kbit); } printf("\n"); }
        }
        else if (!strcmp(cmd, "fxlive")) { int k; printf("fxlive"); for (k = 0; k < NFX; k++) if (Q.fx_live[k]) printf(" %d", k + 1); printf("\n"); }   /* the punch-ins held now */
        else if (!strcmp(cmd, "ev")) {      /* evolve: the changes in force, per track, and the die */
            int t, k, c[NTRK] = {0};
            for (t = 0; t < NTRK; t++) for (k = 0; k < STEPS; k++) c[t] += Q.ev[t][k].op != 0;
            printf("ev amt %d every %d face %d fill %d ops K%d S%d H%d P%d\n", Q.ev_amt, 1 << Q.ev_every, Q.ev_face,
                   Q.ev_fill, c[0], c[1], c[2], c[3]);
        }
        else if (!strcmp(cmd, "touch")) { if (a[0] == '-' || n < 3) touch(-1, 0); else touch(atoi(a), atoi(b)); }
        else if (!strcmp(cmd, "pal")) { const uint16_t *p = PL_PALETTES[atoi(a) % PL_NPAL]; col_ink = p[atoi(b) & 1]; col_paper = p[!(atoi(b) & 1)]; }   /* look only (no UI): pal INDEX INVERT */
        else if (!strcmp(cmd, "stems")) { stems_watch = 1; eng_set_stems(atoi(a)); stem_pk[0] = stem_pk[1] = stem_pk[2] = stem_pk[3] = 0; }
        else if (!strcmp(cmd, "stempk")) printf("stems K %.3f S %.3f H %.3f P %.3f\n", (double)stem_pk[0], (double)stem_pk[1], (double)stem_pk[2], (double)stem_pk[3]);
        else if (!strcmp(cmd, "pat")) {           /* the notes of patterns 1 and 2 (K S H P), and what plays */
            int sl, t, st;
            printf("t=%u slot=%d song_pos=%d |", ms, Q.cur_slot, Q.song_pos);
            for (sl = 0; sl < 2; sl++) {
                printf(" P%d:", sl + 1);
                for (t = 0; t < 4; t++) {
                    unsigned m = 0;
                    for (st = 0; st < 16; st++) if (S.pat[sl].t[t].s[st].on) m |= 1u << st;
                    printf(" %04x/%d", m, S.pat[sl].t[t].len);
                }
            }
            printf(" | pos:");
            for (t = 0; t < 4; t++) printf(" %d", CH[t].pos);
            printf(" tick%%16=%u\n", Q.tick_count % 16u);
        }
        else if (!strcmp(cmd, "songmode")) { /* song mode: on, position, the pattern playing, the song */
            int sn;
            printf("song on=%d pos=%d slot=%d song=", S.song_on, Q.song_pos, Q.cur_slot + 1);
            for (sn = 0; sn < SLOTS; sn++) printf("%d%s", S.song[sn], sn < SLOTS - 1 ? "," : "\n");
        }
        else if (!strcmp(cmd, "tmix")) {     /* the track mixer: level pan drive reverb, K S H P */
            int c;
            printf("tmix");
            for (c = 0; c < NTRK; c++) printf(" %c=%d/%d/%d/%d", "KSHP"[c], S.tmix[c].lev, S.tmix[c].pan, S.tmix[c].drive, S.tmix[c].verb);
            printf("\n");
        }
        else if (!strcmp(cmd, "stat")) printf("t=%u playing=%d page=%d slot=%d bpm=%d peak=%.3f erases=%d play_erases=%d rt=%d bg=%d dirty=%d toast='%s'\n", ms, Q.playing, U.page,
                                            Q.cur_slot, S.bpm, (double)peak, erases, play_erases, rt_writes, U.bg, U.dirty, U.toast_on ? U.toast : "");
        else { fprintf(stderr, "bad line: %s\n", line); return 2; }
    }
    wav_end();
    fclose(sf);
    return 0;
}
