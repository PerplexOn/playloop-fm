/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the FM-1 side. Boot, the two interrupts (TIMER5 10 kHz: key scan, ms, USB;
 * ALNK0: audio), the screen (1-bit canvas -> RGB565, only the rows that changed), the LEDs, the
 * flash, the USB update entry. Built on Felucca's base: felucca-bsp's chip layer and FM-1 board
 * code, and the boot order, boot-loop guard, storage hooks and update hooks of Felucca's main.c,
 * storage_hw.c and ota_hw.c (GPL-3.0-only, (C) Leo Kuroshita, Hugelton Instruments). */

/* ------------------------------------------------------------ the panel (Felucca panel.c defaults) */
/* matrix button id per logical button (FX SCL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+);
 * matrix encoder per role (SELECT ALGORITHM PRESETS KNOB1..4): measured on hardware by Felucca */
static const uint8_t PANEL_BTN[NBTN] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0, 1};
static const uint8_t PANEL_ENC[NENC] = {0, 1, 6, 2, 3, 4, 5};

/* ------------------------------------------------------------ boot guard, diagnostics */
#define BOOTGUARD_MAGIC 0x504C4231u          /* "PLB1" */
/* Not static, and volatile: .noinit holds whatever the last run (or power-on) left. A file-local object let
 * the compiler assume its zero start value and fold the magic check into a one-byte flag, so power-on noise
 * read as "two failed boots" and every start went straight to UBOOT (bsp/chip/fm1_irq.h, fm1_crash). */
volatile struct { uint32_t magic, pending, failed; } pl_bootguard __attribute__((section(".noinit")));
#define bootguard pl_bootguard
static volatile uint32_t audio_halves, audio_late, audio_max_us, audio_last_us, audio_t0, late_flash;
static volatile uint8_t in_audio;
static volatile uint32_t t5_nested_ticks;
static uint8_t flash_ok;
#if PLAYLOOP_LINK
static volatile uint8_t radio_quiet;        /* the radio calibrates: no render, no flash read (fm1_radio.c) */
static volatile uint32_t lk_ref_t, lk_ref_s;   /* each half: its start (TIMER4) and the engine's samples then (fm1_radio.c) */
#endif

/* ------------------------------------------------------------ audio */
#define HALF_WORDS (HALF_FRAMES * 2u)
#define FS_HZ 44117.647f                     /* 24 MHz / 544: the I2S clock (Felucca audio.c DAC_TICKS) */
#define OUT_SCALE 4194176.0f                 /* full scale -> 24-bit at -6 dBFS, as Felucca (Q15 << 7) */
static int32_t abuf[2u * HALF_WORDS] __attribute__((aligned(4)));
static float aL[HALF_FRAMES], aR[HALF_FRAMES];
#if FELUCCA_UAC
static int32_t uac_tmp[HALF_WORDS];
static uint32_t stem_w[HALF_FRAMES * 3u] PL_POOL;   /* the stems packed for the ring: 6 x 16 bit a frame */
#endif
/* SETUP > USB OUT: USB ONLY silences the DAC (speaker and headphones: one output, no speaker switch is known)
 * while a computer records over USB audio. The gain ramps over one half (2.9 ms), Q7. */
static volatile uint8_t usb_only;
/* the DAC's gain, Q10 (2.5.5: MASTER rides here in ONLY and STEMS), each kept as 1024 minus it: the pool starts
 * at 0, full (RAM is short) */
static int32_t dac_cut PL_POOL;
static volatile int32_t out_cut PL_POOL;
static float hand_m0 PL_POOL;                    /* the engine's gain where this half begins */
static volatile float hand_total PL_POOL;        /* MASTER moving between the engine and the DAC (#16) */
static volatile uint8_t hand_left PL_POOL;       /* halves to go */
static int32_t gain_q10(float g) { return (int32_t)(g <= 0.0f ? 0.0f : g >= 1.0f ? 1024.0f : g * 1024.0f + 0.5f); }
int plat_out_dac(void) { return FELUCCA_UAC; }
void plat_out_gain(float g) { out_cut = 1024 - gain_q10(g); }
void plat_out_hand(float total, int start)
{
    hand_total = total;
    if (start) hand_left = ENG_HAND;
}
/* USB: 0 BOTH (the device plays, the computer records the mix), 1 ONLY (the device silent while it records),
 * 2 STEMS (the device plays; the computer records 6 channels: K S H P and the master; re-enumerates) */
static volatile uint8_t host_on, host_want;   /* the Launchpad: the port hosts it (SETUP > USB GRID) */
void plat_set_usb_only(int mode)
{
    host_want = (uint8_t)(mode == 3);
    usb_only = (uint8_t)(mode == 1);
    eng_set_stems(mode == 2);
    usb_stems_switch(mode == 2, fm1_ms);
}

/* headphone jack: PB5 bounces ~150 ms per plug; the state counts once it has held for 100 ms */
int plat_headphones(void)
{
    static uint8_t state, cand;
    static uint32_t since;
    uint8_t raw = (uint8_t)fm1_hp_in();
    if (raw != cand) { cand = raw; since = fm1_ms; }
    else if (cand != state && fm1_ms - since >= 100u) state = cand;
    return state;
}

static void audio_silence(void)              /* IRQs off: the DMA would loop stale audio (buzz) */
{
    uint32_t i;
    for (i = 0; i < 2u * HALF_WORDS; i++) abuf[i] = 0;
}

void fm1_alnk0_irq(void)                     /* via isr_alnk0 (bsp/chip/fm1_isr.S) */
{
    uint8_t p;
    uint32_t t0;
    in_audio = 1;                            /* TIMER5 nests from here on */
    p = fm1_audio_pending();
    t0 = fm1_ticks();
    audio_t0 = t0;                           /* (a flash write waits for a render to end and must be done before the next) */
    t5_nested_ticks = 0;
    fm1_audio_ack_aux(p);
    if (p & FM1_AUDIO_HALF) {
        uint32_t half = fm1_audio_free_half(), i, us;
        int32_t *o = &abuf[half * HALF_WORDS];
#if PLAYLOOP_LINK
        lk_ref_t = t0;
        lk_ref_s = eng_now();
#endif
#if FELUCCA_UAC
        hand_m0 = eng_master_sm();
        uac_render_start();
#endif
#if PLAYLOOP_LINK
        if (radio_quiet) for (i = 0; i < HALF_FRAMES; i++) aL[i] = aR[i] = 0.0f;
        else
#endif
        pl_app_audio(aL, aR, (int)HALF_FRAMES);
        {   /* sync on: the left channel is only the pulse, sent at full scale (+6 dB over the music) */
            float sl = eng_sync_out() ? 2.0f * OUT_SCALE : OUT_SCALE;
            for (i = 0; i < HALF_FRAMES; i++) {
                o[2u * i] = (int32_t)(aL[i] * sl);
                o[2u * i + 1u] = (int32_t)(aR[i] * OUT_SCALE);
            }
        }
#if FELUCCA_UAC
        if (uac.feed && usb_stems) {         /* the stems: K S H P mono (-6 dB, before the bus), the master L R */
            const float *sk = eng_stem(0), *ss = eng_stem(1), *sh = eng_stem(2), *sp = eng_stem(3);
            const float sc = OUT_SCALE / 256.0f;
            for (i = 0; i < HALF_FRAMES; i++) {
                int32_t ml = o[2u * i] * 2, mr = o[2u * i + 1u] * 2;
                ml = ml > 8388607 ? 8388607 : ml < -8388607 ? -8388607 : ml;
                mr = mr > 8388607 ? 8388607 : mr < -8388607 ? -8388607 : mr;
                stem_w[3u * i] = (uint32_t)(uint16_t)uac_s16((int32_t)(sk[i] * sc)) |
                                 (uint32_t)(uint16_t)uac_s16((int32_t)(ss[i] * sc)) << 16;
                stem_w[3u * i + 1u] = (uint32_t)(uint16_t)uac_s16((int32_t)(sh[i] * sc)) |
                                      (uint32_t)(uint16_t)uac_s16((int32_t)(sp[i] * sc)) << 16;
                stem_w[3u * i + 2u] = (uint32_t)(uint16_t)uac_in16(ml) | (uint32_t)(uint16_t)uac_in16(mr) << 16;
            }
            uac_tap_words(stem_w, HALF_FRAMES);
        } else if (uac.feed) {               /* the USB audio input wants full-scale 24 bit */
            for (i = 0; i < HALF_WORDS; i++) {
                int32_t v = o[i] * 2;
                uac_tmp[i] = v > 8388607 ? 8388607 : v < -8388607 ? -8388607 : v;
            }
            uac_tap(uac_tmp, HALF_FRAMES);
        }
        {
            int32_t g1 = (usb_only && uac.feed) ? 0 : 1024 - out_cut, g0 = 1024 - dac_cut;
            if (hand_left && g1) {             /* on its way: sample by sample what the engine has not taken yet */
                float m = hand_m0, dm = (eng_master_sm() - hand_m0) * (1.0f / (float)HALF_FRAMES), tot = hand_total;
                int32_t g = 0;
                hand_left--;
                for (i = 0; i < HALF_FRAMES; i++) {
                    m += dm;
                    g = gain_q10(eng_hand_gain(tot, m));
                    o[2u * i] = ((o[2u * i] >> 4) * g) >> 6;
                    o[2u * i + 1u] = ((o[2u * i + 1u] >> 4) * g) >> 6;
                }
                dac_cut = 1024 - g;
            } else if (g0 != g1 || g1 != 1024) {      /* (the USB taps above have the full mix: only the DAC is turned) */
                for (i = 0; i < HALF_FRAMES; i++) {
                    int32_t g = (g0 * (int32_t)(HALF_FRAMES - i) + g1 * (int32_t)i) / (int32_t)HALF_FRAMES;
                    o[2u * i] = ((o[2u * i] >> 4) * g) >> 6;    /* (24 bit: 20 x 11 bits, no 64-bit products, CPU.md) */
                    o[2u * i + 1u] = ((o[2u * i + 1u] >> 4) * g) >> 6;
                }
                dac_cut = 1024 - g1;
            }
        }
#endif
        fm1_audio_ack_half();
        audio_halves++;
        us = (fm1_ticks() - t0 - t5_nested_ticks) / FM1_TICKS_PER_US;
        if (us > audio_max_us) audio_max_us = us;
        audio_last_us = us;
        eng_note_load((float)(int32_t)us / (float)(int32_t)(HALF_FRAMES * 1000000u / 44118u));
        if (fm1_audio_free_half() != half) audio_late++;
    }
    in_audio = 0;
}
extern void isr_alnk0(void);

/* ------------------------------------------------------------ TIMER5: scan, ms, USB */
void fm1_timer5_irq(void)
{
    static uint32_t sub, owed, last, acc;
    uint32_t t0 = fm1_ticks(), usb_due = sub % 5u == 0u;
    fm1_timer5_ack();
    fm1_input_tick();
    acc += t0 - last;                        /* milliseconds from the 24 MHz TIMER4 */
    last = t0;
    while (acc >= 1000u * FM1_TICKS_PER_US) {
        acc -= 1000u * FM1_TICKS_PER_US;
        fm1_ms++;
    }
    if (usb_due) owed |= 1u;                 /* 2 kHz: all USB SIE traffic lives here */
    if (++sub == 10u) sub = 0;
    if (in_audio) {                          /* nested in the render: only the audio stream */
#if FELUCCA_UAC
        if (usb_due) uac_service();
#endif
        t5_nested_ticks += fm1_ticks() - t0;
        return;
    }
    if (owed & 1u) usb_poll();
    owed = 0;
    trs_midi_poll();
}
extern void isr_timer5(void);

/* ------------------------------------------------------------ the screen */
/* ST7789 240 x 240 on SPI1 (bsp/boards/fm1/fm1_lcd_hw.h); RGB565 sent high byte first. Polled DMA, the
 * source in RAM. The canvas is compared with what the panel shows (8-row bands, byte columns) and
 * only the changed boxes go out; while one box's DMA runs the next is converted. */
#define BAND 8
static uint8_t fb_shown[GH * GSTRIDE];          /* (RAM: the pool is the big buffers') */
static uint16_t strip[2][GW * BAND] PL_POOL;
static uint8_t lcd_busy;
static uint8_t lcd_small[8];
static uint16_t pal_ink = 0x0000, pal_paper = 0xEF7D;
static uint8_t lcd_full = 1;

static void lcd_sync(void)
{
    if (!lcd_busy) return;
    fm1_lcd_wait();
    fm1_lcd_deselect();
    lcd_busy = 0;
}
static void lcd_cmd(uint8_t c)
{
    lcd_sync();
    fm1_lcd_send_cmd(c);
    fm1_lcd_wait();
    fm1_lcd_deselect();
}
static void lcd_data(const void *p, uint32_t n)
{
    if (!n) return;
    lcd_sync();
    fm1_lcd_send_data(p, n);
    lcd_busy = 1;
}
static void lcd_data_wait(const void *p, uint32_t n) { lcd_data(p, n); lcd_sync(); }
static void lcd_window(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    lcd_sync();
    lcd_small[0] = (uint8_t)(x0 >> 8); lcd_small[1] = (uint8_t)x0;
    lcd_small[2] = (uint8_t)(x1 >> 8); lcd_small[3] = (uint8_t)x1;
    lcd_cmd(0x2A);
    lcd_data_wait(lcd_small, 4);
    lcd_small[4] = (uint8_t)(y0 >> 8); lcd_small[5] = (uint8_t)y0;
    lcd_small[6] = (uint8_t)(y1 >> 8); lcd_small[7] = (uint8_t)y1;
    lcd_cmd(0x2B);
    lcd_data_wait(lcd_small + 4, 4);
    lcd_cmd(0x2C);
}
static void lcd_init(void)
{
    static const uint8_t colmod = 0x55, madctl = 0x00;
    fm1_lcd_hw_init();
    fm1_delay_ms(50);
    lcd_cmd(0x01);                           /* SWRESET */
    fm1_delay_ms(150);
    lcd_cmd(0x11);                           /* SLPOUT */
    fm1_delay_ms(120);
    lcd_cmd(0x3A); lcd_small[0] = colmod; lcd_data_wait(lcd_small, 1);   /* RGB565 */
    lcd_cmd(0x36); lcd_small[0] = madctl; lcd_data_wait(lcd_small, 1);   /* top-left origin, RGB */
    lcd_cmd(0x21);                           /* INVON: IPS */
    lcd_cmd(0x13);                           /* NORON */
    lcd_cmd(0x29);                           /* DISPON */
    fm1_lcd_baud(4);                         /* 12 MHz, as Felucca */
}
static inline uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }

/* send the canvas, while the next frame is drawn (h1's way): lcd_begin compares the canvas with what the
 * panel shows (8-row bands, byte columns), copies the changed boxes into fb_shown and queues them;
 * lcd_pump hands the panel one box whenever it has taken the last, converted from fb_shown (which the
 * drawing does not touch) into the free strip while the other one goes out. A frame costs the longer
 * of drawing and sending, not their sum, and the main loop (the sequencer) never waits for the panel. */
static uint8_t q_c0[GH / BAND], q_c1[GH / BAND], q_band[GH / BAND];
static uint8_t q_n, q_at, q_ready;           /* boxes queued, the next to send, strip[q_sb] holds it */
static uint8_t mir_c0[GH], mir_c1[GH];       /* the mirror: per row the bytes still to send, c0..c1 (c0 255: clean) */
static uint8_t q_sb;

static int lcd_done(void) { return (FM1_LCD_SPI_CON & 0x8000u) != 0u; }

static uint8_t wheel_lit PL_POOL;            /* pl_wheel of the picture being sent (pl_color.h) */
static void q_convert(uint32_t k)            /* box k into the free strip */
{
    uint16_t ink = swap16(pal_ink), paper = swap16(pal_paper), *px = strip[q_sb];
    uint32_t y0 = q_band[k] * BAND, y, c, x;
    for (y = y0; y < y0 + BAND; y++) {
        const uint8_t *a = &fb_shown[y * GSTRIDE];
        for (c = q_c0[k]; c <= q_c1[k]; c++) {
            uint8_t v = a[c];
            for (x = 0; x < 8u; x++) *px++ = (v & (0x80u >> x)) ? ink : paper;
        }
        if (wheel_lit && y > WHEEL_Y - WHEEL_R && y < WHEEL_Y + WHEEL_R) {   /* the colour wheel's pixels of this row */
            uint32_t x0 = q_c0[k] * 8u, x1 = q_c1[k] * 8u + 8u;
            uint16_t col, *row = px - (x1 - x0);
            for (x = x0; x < x1 && x < WHEEL_X + WHEEL_R; x++)
                if (pl_wheel_px((int)x, (int)y, (a[x >> 3] >> (7u - (x & 7u))) & 1, wheel_lit - 1, &col)) row[x - x0] = swap16(col);
        }
    }
    q_ready = 1;
}

static void lcd_pump(void)
{
    if (lcd_busy) {
        if (!lcd_done()) return;
        lcd_sync();                          /* (returns at once: done) */
    }
    if (q_at >= q_n) return;
    if (!q_ready) q_convert(q_at);
    {
        uint32_t k = q_at, w = (q_c1[k] - q_c0[k] + 1u) * 8u, y0 = q_band[k] * BAND;
        lcd_window(q_c0[k] * 8u, y0, q_c0[k] * 8u + w - 1u, y0 + BAND - 1u);
        lcd_data(strip[q_sb], w * BAND * 2u);
        q_sb ^= 1u;
        q_ready = 0;
        q_at++;
        if (q_at < q_n) q_convert(q_at);     /* the next box while this one goes out */
    }
}

static int lcd_idle(void) { return q_at >= q_n && !(lcd_busy && !lcd_done()); }

static void lcd_drain(void)                  /* everything queued out (other screens, the update) */
{
    while (q_at < q_n || lcd_busy) {
        lcd_pump();
        if (q_at >= q_n) lcd_sync();
    }
}

static void lcd_begin(void)                  /* the canvas is a finished frame: queue what changed */
{
    uint32_t band;
    lcd_drain();
    q_n = q_at = q_ready = 0;
    if (wheel_lit != pl_wheel) { wheel_lit = pl_wheel; lcd_full = 1; }
    for (band = 0; band < GH / BAND; band++) {
        uint32_t y0 = band * BAND, y, c0 = GSTRIDE, c1 = 0, c;
        for (y = y0; y < y0 + BAND; y++) {
            const uint8_t *a = &g_fb[y * GSTRIDE], *b = &fb_shown[y * GSTRIDE];
            uint32_t r0 = GSTRIDE, r1 = 0;
            for (c = 0; c < GSTRIDE; c++)
                if (lcd_full || a[c] != b[c]) {
                    if (c < r0) r0 = c;
                    if (c > r1) r1 = c;
                }
            if (r0 > r1) continue;
            if (r0 < c0) c0 = r0;
            if (r1 > c1) c1 = r1;
            if (r0 < mir_c0[y]) mir_c0[y] = (uint8_t)r0;     /* the mirror sends just these bytes of the row (again) */
            if (r1 > mir_c1[y]) mir_c1[y] = (uint8_t)r1;
        }
        if (c0 > c1) continue;
        for (y = y0; y < y0 + BAND; y++)
            for (c = c0; c <= c1; c++) fb_shown[y * GSTRIDE + c] = g_fb[y * GSTRIDE + c];
        q_band[q_n] = (uint8_t)band; q_c0[q_n] = (uint8_t)c0; q_c1[q_n] = (uint8_t)c1; q_n++;
    }
    lcd_full = 0;
    lcd_pump();
}

static void lcd_flush(void) { lcd_begin(); lcd_drain(); }   /* (start-up and diagnostic screens) */

/* the panel's clock: 60 MHz (fm1-base, h1; ~44 effective) or, SAFE, Felucca's and M-VAVE's 12 */
static uint8_t lcd_safe;
void plat_set_screen_safe(int safe)
{
    lcd_drain();
    lcd_safe = (uint8_t)(safe != 0);
    fm1_lcd_baud(lcd_safe ? 4u : 0u);
    lcd_full = 1;
}

void plat_set_colours(uint16_t ink, uint16_t paper)
{   /* (2.6.2: the colours, no index: a limit here had shown the seventh palette, BONE, as NIGHT) */
    if (ink == pal_ink && paper == pal_paper) return;
    pal_ink = ink;
    pal_paper = paper;
    lcd_full = 1;
}

static void lcd_solid(uint16_t c)            /* crash and update screens */
{
    uint32_t i;
    lcd_drain();
    for (i = 0; i < GW * BAND; i++) strip[0][i] = swap16(c);
    lcd_window(0, 0, GW - 1u, GH - 1u);
    for (i = 0; i < GH / BAND; i++) lcd_data_wait(strip[0], GW * BAND * 2u);
    lcd_full = 1;
}

/* ------------------------------------------------------------ the mirror: the screen on another device */
/* fm1_mirror.h has the format. While a viewer says hello (within MIR_HOLD_MS), the rows lcd_begin marked go out
 * from fb_shown (the finished frame; only lcd_begin changes it) into felucca-bsp's mirror ring, which the USB poll
 * sends after the notes and the installer's SysEx. A full ring: the row waits, nothing is lost. */
static uint8_t mir_on;
static uint8_t mir_fast;                     /* the viewer asked for the fast format */
static uint8_t mir_open;                     /* fast: rows sent since the last mark */
static uint16_t mir_ink = 1u, mir_paper = 1u;   /* fast: the colours the viewer has (1, 1: none yet) */
static uint8_t mir_wheel PL_POOL;            /* fast: the colour wheel the viewer shows (wheel_lit; 255: not told yet) */
static uint8_t mir_s0[GH], mir_s1[GH];       /* fast: the picture on its way, per row the bytes c0..c1 (c0 255: none) */
static uint8_t mir_sending;                  /* fast: rows of it are left to send */
static uint32_t mir_seen, mir_next;
static uint8_t mir_msg[MIR_ROW_MAX];

static int mir_put(const uint8_t *b, uint32_t n)   /* a whole frame into the ring, or 0: no room */
{
    uint32_t w = mr_w, i;
    if (!usb.config || MRQ - (w - mr_r) < n) return 0;
    for (i = 0; i < n; i++) mr_q[(w + i) % MRQ] = b[i];
    RING_PUBLISH();                          /* the bytes before the index: the poll sends whole frames */
    mr_w = w + n;
    return 1;
}

static mir_fingers_t fingers;                  /* the viewer's fingers on the screen (fm1_mirror.h), and when it said so */
static uint32_t touch_at;
static int snap_len PL_POOL;
static uint8_t xfer_wait PL_POOL;                  /* a question about a song from the viewer is up: its kind */                       /* the song for a WAV: its length (fm1_mirror.h) */
static int32_t touch_up;                       /* their way up since the last frame, in pixels */
#if PLAYLOOP_LINK
static uint32_t radio_sysex(const uint8_t *p, uint32_t n, uint8_t *m);   /* (fm1_radio.c) */
#endif
static void mir_rx(uint32_t m)               /* a viewer's request (else the frame stays for ota_service) */
{
    const uint8_t *p;
    uint32_t n, i;
    int r;
    if (!ota_frame_get(&p, &n)) return;
#if PLAYLOOP_LINK
    {   /* the viewer page's Wi-Fi form (fm1_radio.c) */
        uint32_t rn = radio_sysex(p, n, mir_msg);
        if (rn) { ota_frame_done(); (void)mir_put(mir_msg, rn); return; }
    }
#endif
    {   /* kits to and from the viewer page */
        uint32_t ki = 0, dn = 0;
        const uint8_t *d = 0;
        int k = mir_kit_parse(p, n, &ki, &d, &dn);
        if (k != MIR_KIT_NONE) {
            static uint8_t raw[MIR_KIT_RAW] PL_POOL;   /* (RAM is tight: in the pool) */
            uint32_t rn;
            if (k == MIR_KIT_GET) {
                rn = (uint32_t)ui_kit_out((int)ki, raw, (int)sizeof raw);
                ota_frame_done();
                (void)mir_put(mir_msg, mir_kit_sound(mir_msg, ki, (uint32_t)Q.cur_slot + 1u, raw, rn));
            } else if (k == MIR_KIT_PUT) {
                int ok;
                rn = mir_unpack7(raw, d, dn, sizeof raw);
                ok = ui_kit_in((int)ki, raw, (int)rn);
                ota_frame_done();
                (void)mir_put(mir_msg, mir_kit_reply(mir_msg, 4u, ki, (uint32_t)ok));
            } else if (k == MIR_SONG_SNAP) {      /* the song for a WAV: encoded, its length and sum */
                int len = store_snap(), j, mu = 0;
                snap_len = len < 0 ? 0 : len;
                uint32_t sum = 0;
                const uint8_t *b = store_snap_bytes();
                ota_frame_done();
                if (len < 0) len = 0;
                for (j = 0; j < len; j++) sum += b[j];
                for (j = 0; j < NTRK; j++) if (CH[j].mute) mu |= 1 << j;
                if (Q.solo >= 0 && Q.solo < NTRK) mu |= (Q.solo + 1) << 4;
                (void)mir_put(mir_msg, mir_song_head(mir_msg, (uint32_t)len, sum & 0x1FFFFFu, (uint32_t)Q.cur_slot, (uint32_t)mu));
            } else if (k == MIR_LIB_READ || k == MIR_USER_READ) {   /* a library slot, the user sounds: to read */
                int len = k == MIR_LIB_READ ? store_slot_raw((int)ki) : store_user_raw(), j;
                uint32_t sum = 0;
                const uint8_t *b = store_snap_bytes();
                ota_frame_done();
                if (len < 0) len = 0;
                snap_len = len;
                for (j = 0; j < len; j++) sum += b[j];
                (void)mir_put(mir_msg, mir_song_head(mir_msg, (uint32_t)len, sum & 0x1FFFFFu, ki, 0u));
            } else if (k == MIR_UP) {             /* a piece of a song coming in */
                uint8_t *b = store_upload();
                uint32_t room = (uint32_t)store_blob_max(), got;
                int ok = ki < room;
                if (ok) { got = mir_unpack7(b + ki, d, dn, room - ki); ok = got > 0u; }
                ota_frame_done();
                (void)mir_put(mir_msg, mir_xfer_reply(mir_msg, 0x0Du, ki, (uint32_t)ok));
            } else if (k == MIR_COMMIT) {         /* it came in whole: what it is */
                uint32_t kind = ki & 15u, slot = ki >> 4, len = d[0] | (uint32_t)d[1] << 7 | (uint32_t)d[2] << 14;
                uint32_t want = d[3] | (uint32_t)d[4] << 7 | (uint32_t)d[5] << 14, sum = 0, j;
                const uint8_t *b = store_snap_bytes();
                int st = 0;
                ota_frame_done();
                if (len > (uint32_t)store_blob_max()) len = 0;
                for (j = 0; j < len; j++) sum += b[j];
                if ((sum & 0x1FFFFFu) != want) { store_upload_end(); st = 0; }   /* (spoilt on the way) */
                else if (xfer_wait == kind && kind <= 2u) st = 2;
                else if (kind == 1u || kind == 2u) {
                    st = ui_xfer_ask((int)kind, (int)len) ? 2 : 0;
                    if (st) xfer_wait = (uint8_t)kind;
                }
                else if (kind == 3u) st = ui_xfer_slot((int)slot, (int)len);
                else if (kind == 4u) st = ui_xfer_user((int)len);
                else { ui_xfer_done(); st = 1; }
                if (!st && kind <= 2u) store_upload_end();
                (void)mir_put(mir_msg, mir_xfer_reply(mir_msg, 0x0Fu, kind, (uint32_t)st));
            } else if (k == MIR_SONG_READ) {      /* a piece of it */
                int len = snap_len;
                uint32_t bn = ki < (uint32_t)len ? (uint32_t)len - ki : 0u;
                ota_frame_done();
                if (bn > MIR_SONG_CHUNK) bn = MIR_SONG_CHUNK;
                (void)mir_put(mir_msg, mir_song_chunk(mir_msg, ki, store_snap_bytes() + ki, bn));
            } else {
                ota_frame_done();
                ui_kit_in_done();
                (void)mir_put(mir_msg, mir_kit_reply(mir_msg, 6u, (uint32_t)Q.cur_slot + 1u, 0u));
            }
            return;
        }
    }
    r = mir_parse(p, n);
    if (r == MIR_NONE) return;
    if (r == MIR_TOUCH) {                        /* the viewer's fingers: input_read presses the keys under them */
        if (m - touch_at >= MIR_TOUCH_HOLD_MS) fingers.n = 0;      /* (stale: all new) */
        touch_up += mir_fingers_update(&fingers, p, ui_touch_keys);
        ui_touch_at(p[3], p[5] | p[6] << 7, p[7] | p[8] << 7);   /* (none down: p[3] is 0) */
        touch_at = m;
        ota_frame_done();
        return;
    }
    ota_frame_done();
    if (r == MIR_FAST || r == MIR_FAST_ALL) {
        if (!mir_on || !mir_fast) r = MIR_FAST_ALL;
        if (r == MIR_FAST_ALL) {                 /* (a new viewer: the colours too, and a picture from scratch) */
            mir_ink = mir_paper = 1u; mir_wheel = 0xFFu;
            mir_sending = 0;
            for (i = 0; i < GH; i++) { mir_s0[i] = 0xFFu; mir_s1[i] = 0u; }
        }
        mir_fast = 1;
        r = r == MIR_FAST_ALL ? MIR_HELLO_ALL : MIR_HELLO;
    } else if (r == MIR_HELLO || r == MIR_HELLO_ALL) {
        if (mir_fast) r = MIR_HELLO_ALL;
        mir_fast = 0;
    }
    if (r == MIR_HELLO || r == MIR_HELLO_ALL) {
        if (!mir_on || r == MIR_HELLO_ALL)
            for (i = 0; i < GH; i++) { mir_c0[i] = 0u; mir_c1[i] = GSTRIDE - 1u; }
        mir_on = 1;
        mir_seen = m;
    } else if (r == MIR_INFO) {
        (void)mir_put(mir_msg, mir_encode_info(mir_msg, plat_version(), sizeof mir_msg));
    }
}

/* the fast format: every changed row from the top, a few to a message, as many as the ring takes; when none is
 * left, the mark that the picture is whole. A picture is the rows changed when the last one was whole: what changes
 * while it goes waits for the next, so a screen that never rests still gets its marks. Called right after
 * lcd_begin, so a picture goes out as it was drawn (what does not fit in the ring follows from fb_shown, perhaps a
 * frame newer) */
typedef char mir_fast_fits[MIR_FAST_MAX <= MIR_ROW_MAX ? 1 : -1];   /* (its messages use mir_msg) */

static void mir_fast_pump(void)
{
    uint32_t y;
    if (!mir_sending && !mir_open) {         /* the last picture is whole: the changes since then make the next */
        for (y = 0; y < GH; y++) {
            mir_s0[y] = mir_c0[y]; mir_s1[y] = mir_c1[y];
            if (mir_c0[y] != 0xFFu) mir_sending = 1;
            mir_c0[y] = 0xFFu; mir_c1[y] = 0u;   /* (what changes while it goes is the next picture's) */
        }
        if (mir_ink != pal_ink || mir_paper != pal_paper || mir_wheel != wheel_lit) mir_sending = 1;
        if (!mir_sending) return;
    }
    if (mir_ink != pal_ink || mir_paper != pal_paper) {
        if (!mir_put(mir_msg, mir_fast_colours(mir_msg, pal_ink, pal_paper))) return;
        mir_ink = pal_ink;
        mir_paper = pal_paper;
        mir_open = 1;
    }
    if (mir_wheel != wheel_lit) {
        if (!mir_put(mir_msg, mir_fast_wheel(mir_msg, wheel_lit))) return;
        mir_wheel = wheel_lit;
        mir_open = 1;
    }
    for (y = 0; mir_sending && y < GH;) {
        uint32_t k, c0, c1;
        if (mir_s0[y] == 0xFFu) { y++; continue; }
        c0 = mir_s0[y]; c1 = mir_s1[y];
        for (k = 1; k < MIR_FAST_ROWS && y + k < GH && mir_s0[y + k] != 0xFFu; k++) {
            if (mir_s0[y + k] < c0) c0 = mir_s0[y + k];
            if (mir_s1[y + k] > c1) c1 = mir_s1[y + k];
        }
        if (!mir_put(mir_msg, mir_fast_rows(mir_msg, fb_shown, y, k, c0, c1))) return;
        for (; k > 0; k--, y++) { mir_s0[y] = 0xFFu; mir_s1[y] = 0u; }
        mir_open = 1;
    }
    mir_sending = 0;
    if (mir_open && mir_put(mir_msg, mir_fast_end(mir_msg))) mir_open = 0;
}

static void mir_pump(uint32_t m)             /* a few changed rows per pass */
{
    uint32_t k;
    if (xfer_wait && ui_xfer_state() != 2 &&     /* the question on the screen was answered: tell the viewer */
        mir_put(mir_msg, mir_xfer_reply(mir_msg, 0x0Fu, xfer_wait, (uint32_t)ui_xfer_state()))) xfer_wait = 0;
    if (!mir_on) return;
    if (!usb.config || m - mir_seen > MIR_HOLD_MS) {
        mir_on = 0;
        mir_ink = mir_paper = 1u; mir_wheel = 0xFFu;            /* the next viewer is sent the colours */
        return;
    }
    if (mir_fast) { mir_fast_pump(); return; }
    for (k = 0; k < 4u; k++) {
        uint32_t i, y = 0;
        for (i = 0; i < GH; i++) {
            y = (mir_next + i) % GH;
            if (mir_c0[y] != 0xFFu) break;
        }
        if (i >= GH) return;
        if (!mir_put(mir_msg, mir_encode_row(mir_msg, &fb_shown[y * GSTRIDE], y, mir_c0[y], mir_c1[y], pal_ink, pal_paper)))
            return;
        mir_c0[y] = 0xFFu;
        mir_c1[y] = 0u;
        mir_next = (y + 1u) % GH;
    }
}

#ifdef PL_DIAG
/* Diagnostic build: each start-up stage draws one square (6 per row, stage 1 at the top left), so a photo
 * of the screen says where the start stops. Squares come from a RAM row (as felucca-bsp's hwtest draws);
 * square 2 alone comes from the pool, the buffer the app's screen uses. */
static uint16_t diag_row[40];                    /* (the squares are 33 wide) */
static void diag_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c, int from_pool)
{
    uint32_t i;
    uint16_t *src = from_pool ? strip[0] : diag_row;
    c = swap16(c);
    for (i = 0; i < w; i++) src[i] = c;
    lcd_window(x, y, x + w - 1u, y + h - 1u);
    for (i = 0; i < h; i++) lcd_data_wait(src, w * 2u);
}
void plat_diag(int stage)
{
    static const uint16_t C[6] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F};
    uint32_t k = (uint32_t)(stage - 1), x = 6u + (k % 6u) * 39u, y = 6u + (k / 6u) * 39u;
    fm1_wdt_feed();
    diag_rect(x, y, 33, 33, C[k % 6u], stage == 2);
    fm1_delay_ms(150);
}
#endif

/* ------------------------------------------------------------ LEDs */
static uint8_t led_col[NLEDS], led_bit[NLEDS];
static uint8_t leds_level = 1;

static void leds_map(void)
{
    uint32_t id, p, r;
    for (id = 0; id < NLEDS; id++) {
        uint32_t mid = id < NBTN ? PANEL_BTN[id] : 14u + (id - NBTN);   /* matrix id */
        for (p = 0; p < FM1_NCOL; p++)
            for (r = 1; r < 5u; r++)
                if (FM1_KEYMAP[r][p] == (int8_t)mid) { led_col[id] = (uint8_t)p; led_bit[id] = (uint8_t)(1u << r); }
    }
}

void plat_set_leds_level(int lv)
{
    leds_level = (uint8_t)(lv < 0 ? 0 : lv > 2 ? 2 : lv);
    fm1_led_dim_level(leds_level == 1);      /* DIM: the low glow; BRIGHT: the high one */
}

static void leds_out(void)
{
    uint8_t on[FM1_NCOL] = {0}, dim[FM1_NCOL] = {0}, mid[FM1_NCOL] = {0}, br[FM1_NCOL] = {0};
    uint32_t i;
    for (i = 0; i < NLEDS; i++) {
        uint8_t c = led_col[i], b = led_bit[i];
        switch (pl_leds[i]) {
        case LED_ON: on[c] |= b; break;
        case LED_MID: mid[c] |= b; if (leds_level) dim[c] |= b; break;
        case LED_BREATH: br[c] |= b; break;
        case LED_GLOW: if (leds_level) dim[c] |= b; break;
        default: break;
        }
    }
    for (i = 0; i < FM1_NCOL; i++) {         /* byte writes: the scan reads them any time */
        fm1_led[i] = on[i];
        fm1_led_dim[i] = dim[i];
        fm1_led_mid[i] = mid[i];
        fm1_led_breath[i] = br[i];
    }
}

/* ------------------------------------------------------------ input */
static pl_input_t inp;
static int32_t pot_sm = 800 * 16;

static int32_t batt_acc PL_POOL;                 /* fm1_batt.h */
static uint32_t batt_at PL_POOL;
static int8_t batt_bars PL_POOL;
static void input_read(uint32_t ms)
{
    static uint32_t pot_at;
    uint32_t i, b = fm1_in.buttons;
    inp.buttons = 0;
    for (i = 0; i < NBTN; i++)
        if ((b >> PANEL_BTN[i]) & 1u) inp.buttons |= 1u << i;
    inp.keys = fm1_in.notes & ((1u << NKEYS) - 1u);
    if (ms - touch_at < MIR_TOUCH_HOLD_MS) {  /* the viewer's fingers: the keys they landed on, and their bend */
        inp.keys |= mir_fingers_keys(&fingers);
        if (touch_up) ui_touch_bend(touch_up);
    }
    touch_up = 0;
    for (i = 0; i < NENC; i++) inp.enc[i] = (int16_t)fm1_enc_take(PANEL_ENC[i]);
    if (ms - pot_at >= 40u) {                /* the MASTER pot: polled, smoothed */
        int32_t a = fm1_adc_read(FM1_ADC_MASTER);
        pot_at = ms;
        if (a >= 0) pot_sm += (a * 16 - pot_sm) / 4;
        inp.master = (uint16_t)(pot_sm / 16);
    }
    inp.usb = usb.config != 0;
    if (ms - batt_at >= 100u) {              /* the battery (2.8.1): not on the pot's reading's heels, the converter is one */
        int32_t a = fm1_adc_read(FM1_ADC_BATT);
        batt_at = ms;
        if (a > 0) batt_bars = (int8_t)batt_level(batt_bars, batt_filter(&batt_acc, a));
    }
    inp.battery = usb.config ? 4u : batt_bars < 0 ? 255u : (uint8_t)batt_bars;
}

/* ------------------------------------------------------------ flash: 24 sectors in the XDATA areas */
/* felucca-bsp FL_XDATA0 (0x93000..0x97000, 4 sectors) and FL_XDATA1 from 0xE8000 (20 sectors; Felucca keeps
 * its FM6 voice bank in 0xE7000): "a firmware's own data", outside Felucca's store */
static uint32_t sector_off(int s) { return s < 4 ? 0x93000u + (uint32_t)s * 4096u : 0xE8000u + (uint32_t)(s - 4) * 4096u; }

int plat_flash_read(int s, uint32_t off, void *dst, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    uint32_t a;
    if (!flash_ok || s < 0 || s >= 24 || off + n > 4096u) return -1;
    a = sector_off(s) + off;
    while (n) {                              /* 256-byte IRQ-off windows: the audio keeps up */
        uint32_t k = n > 256u ? 256u : n, f = irq_save();
        int rc = FL_FAR(fl_read_ram)(a, d, k);
        irq_restore(f);
        if (rc) return rc;
        a += k; d += k; n -= k;
    }
    return 0;
}

int plat_flash_erase(int s)
{
    uint32_t took, f, a;
    int rc;
    if (!flash_ok || s < 0 || s >= 24) return -1;
    a = sector_off(s);
    if (!FL_XDATA_OK(a, 4096u)) return -8;
    f = irq_save();
    audio_silence();                         /* the erase stops everything for ~20 ms: silence, not a buzz */
    fm1__led_lines(0);                       /* (and no column stuck lit) */
    rc = FL_FAR(fl_erase4k_ram)(a, &took);
    irq_restore(f);
    return rc;
}

/* what a 32-byte program takes on this chip, everything off included (0: not measured yet). Learned from
 * every write: a slower one raises it at once, faster ones lower it slowly. */
static uint32_t chunk_us;
static void chunk_learn(uint32_t took)
{
    if (took + 100u > chunk_us) chunk_us = took + 100u;
    else chunk_us -= (chunk_us - took - 100u) / 16u;
}

/* a save while the audio runs (2.2): each 32-byte write waits for the gap after a render and goes in only when it
 * is sure to end before the next audio interrupt, as the background autosave does (plat_flash_prog_rt). Before, the
 * writes went out back to back; one that landed just before an interrupt delayed that render, and with heavy voices
 * (four synths, long reverb) the half came late: a click. Should the audio not run, or no gap come within a few
 * halves (a render as long as the half), it writes anyway. Returns with the interrupts off (f), ready to write. */
static uint32_t prog_gap(int *audio_seen)
{
    const uint32_t half_us = HALF_FRAMES * 1000000u / 44118u, margin = 300u;
    uint32_t f, h, t0, el, tries;
    for (tries = 0; *audio_seen && chunk_us + margin < half_us && tries < 8u; tries++) {
        h = audio_halves;
        t0 = fm1_ticks();
        f = irq_save();
        el = (fm1_ticks() - audio_t0) / FM1_TICKS_PER_US;   /* still in this half's gap, with room? write now */
        if (el + chunk_us + margin <= half_us) return f;
        irq_restore(f);
        while (audio_halves == h)            /* the end of the next render */
            if (fm1_ticks() - t0 > 4000u * FM1_TICKS_PER_US) { *audio_seen = 0; break; }   /* no audio: no wait */
    }
    return irq_save();
}

int plat_flash_prog(int s, uint32_t off, const void *src, uint32_t n)
{
    static uint8_t bounce[256] __attribute__((aligned(4)));   /* the source must be in RAM */
    const uint8_t *p = (const uint8_t *)src;
    uint32_t a;
    int audio_seen = 1;
    if (!flash_ok || s < 0 || s >= 24 || off + n > 4096u) return -1;
    a = sector_off(s) + off;
    if (!FL_XDATA_OK(a, n)) return -8;
    while (n) {                              /* 32 bytes at a time: short IRQ-off windows, and each one timed */
        uint32_t k = 32u - (a & 31u), i, f, t0, took;
        int rc;
        if (k > n) k = n;
        for (i = 0; i < k; i++) bounce[i] = p[i];
        f = prog_gap(&audio_seen);
        fm1__led_lines(0);                   /* (no LED column stays lit meanwhile) */
        t0 = fm1_ticks();
        rc = FL_FAR(fl_prog_ram)(a, bounce, k, &took);
        took = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
        irq_restore(f);
        if (rc) return rc;
        chunk_learn(took);
        a += k; p += k; n -= k;
    }
    return 0;
}

/* a write while the audio runs (the background autosave): at most 32 bytes, only in the gap between the end
 * of a render and the next audio interrupt, and only if it is sure to be done before that interrupt. A NOR
 * program stops every interrupt (the flash cannot serve code meanwhile), so a write that spilled over the
 * next half would delay its render and the DMA would play a half twice: a click. Here no interrupt ever
 * waits for the flash. If the chip is too slow for the gap, nothing is written while playing and the
 * autosave waits for the stop. 1 = not now (try again later), 0 written */
int plat_flash_prog_rt(int s, uint32_t off, const void *src, uint32_t n)
{
    static uint8_t bounce[32] __attribute__((aligned(4)));
    static uint32_t late_mark;
    static uint8_t check;
    const uint32_t half_us = HALF_FRAMES * 1000000u / 44118u, margin = 300u;
    uint32_t a, h, t0, i, f, took = 0, el;
    int rc;
    if (!flash_ok || s < 0 || s >= 24 || n == 0 || n > 32u || off + n > 4096u || (off & 255u) + n > 256u) return -1;
    a = sector_off(s) + off;
    if (!FL_XDATA_OK(a, n)) return -8;
    if (check) {                             /* the last write: did a half come late after all? be slower */
        check = 0;
        if (audio_late != late_mark) { late_flash++; chunk_us += 200u; }
    }
#if FELUCCA_UAC
    if (uac.feed) return 1;                  /* USB audio streams: its 1 ms packets would miss the write */
#endif
    if (!chunk_us || chunk_us + margin >= half_us) return 1;   /* not measured yet (a stopped save does) / too slow */
    for (i = 0; i < n; i++) bounce[i] = ((const uint8_t *)src)[i];
    h = audio_halves;
    t0 = fm1_ticks();
    while (audio_halves == h)                /* wait for the end of a render */
        if (fm1_ticks() - t0 > 4000u * FM1_TICKS_PER_US) return 1;
    f = irq_save();
    el = (fm1_ticks() - audio_t0) / FM1_TICKS_PER_US;   /* since this half's interrupt */
    if (el + chunk_us + margin > half_us) { irq_restore(f); return 1; }   /* a long render: no room */
    fm1__led_lines(0);                       /* (no LED column stays lit meanwhile) */
    late_mark = audio_late;
    t0 = fm1_ticks();
    rc = FL_FAR(fl_prog_ram)(a, bounce, n, &took);
    took = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
    irq_restore(f);
    check = 1;
    chunk_learn(took);
    return rc;
}

void plat_audio_stats(uint32_t *late, uint32_t *flash) { *late = audio_late; *flash = late_flash; }

/* ------------------------------------------------------------ the update (ota.c hooks, Felucca ota_hw.c) */
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { fm1_wdt_feed(); }
static int ota_in_area(uint32_t off, uint32_t n) { return FL_IN(off, n, OTA_AREA, OTA_AREA + OTA_AREA_LEN); }
static int ota_erase(uint32_t off)
{
    uint32_t took;
    if (!ota_in_area(off, 0x1000u) || (off & 0xFFFu)) return -8;
    audio_silence();
    return fl_erase4k(off, &took);
}
static int ota_prog(uint32_t off, const void *p, uint32_t n)
{
    if (!ota_in_area(off, n)) return -8;
    return fl_write(off, (const uint8_t *)p, n);
}
static int ota_fread(uint32_t off, void *p, uint32_t n)
{
    uint8_t *d = (uint8_t *)p;
    while (n) {
        uint32_t k = n > 256u ? 256u : n, f = irq_save();
        int rc = FL_FAR(fl_read_ram)(off, d, k);
        irq_restore(f);
        if (rc) return rc;
        off += k; d += k; n -= k;
    }
    return 0;
}
static void ota_show(uint32_t step, int32_t code)   /* the steps as a bar; a failure: the whole bar inverted */
{
    pl_wheel = 0;
    g_clear(C_INK);
    g_caps("UPDATE", 72, 92, 4, C_PAPER);
    g_rect(20, 130, 200, 16, C_PAPER);
    if (step < 9u) g_fill(22, 132, (int)(step * 196u / 6u), 12, C_PAPER);
    else g_caps(code == 1 ? "OK" : "FAILED", 20, 156, 3, C_PAPER);
    lcd_full = 1;
    lcd_flush();
    if (step >= 9u) fm1_delay_ms(1500);
}
static void ota_commit(const uint8_t *parm)
{
    bootguard.pending = 0;                   /* an intentional reset */
    usb_detach();
    fm1_delay_ms(30);
    fm1_enter_update(parm);
}

/* ------------------------------------------------------------ platform services */
/* ------------------------------------------------------------ the Launchpad (USB host), as Tapform FM */
/* SETUP > USB GRID asks, the main loop switches (after 20 ms). The pads come in through the MIDI input ring. */
int plat_grid_state(void) { return !host_on ? 0 : usb_host_connected() ? 2 : 1; }
static uint8_t grid_msg;                     /* the driver's last word: UH_MSG_* */
static uint8_t mono_k, mono_w;               /* a monome grid on the port (pl_mono.h): 1 FTDI, 2 CDC; 8 / 16 columns, 0 until it answers */
/* (No data line up: whether the port has 5 V cannot be told. LDO5V_DET, P33 0xA1 bit 5, reads 0 on an FM-1 with a
 * charger on its port, 2026-12-22.) */
/* THE USB LINE TEST (a test build, not for main): with GRID on and no data line up, once a second each line gets the
 * port's own pull-up for 2 ms and both are read. L: as found, A: D+ pulled, B: D- pulled, each D+ then D-.
 *   A10 B01  both lines free: nothing that pulls them, so no device is wired to them
 *   A11 B11  the two are tied together (a charger's data contacts)      A00 / B00  something holds that line down
 * N: how often a line was seen up since GRID went on; R: how often the port was set up again (every 5 s) */
static uint8_t lt_l PL_POOL, lt_a PL_POOL, lt_b PL_POOL;
static uint16_t lt_n PL_POOL, lt_r PL_POOL;
static uint8_t pw_boot[4];
static void line_test(uint32_t m)
{
    static uint32_t at PL_POOL, up PL_POOL;
    static uint8_t was PL_POOL;
    uint32_t io;
    if (!host_on) { at = up = m; lt_n = lt_r = 0; lt_l = lt_a = lt_b = 0; was = 0; return; }
    if (usb_host_connected()) return;
    if (fm1_usb_line()) { lt_l = (uint8_t)fm1_usb_line(); if (!was && lt_n < 999u) lt_n++; was = 1; at = up = m; return; }
    was = 0;
    if (m - at < 1000u) return;
    at = m;
    if (m - up >= 5000u) { up = m; if (lt_r < 999u) lt_r++; uh_host_up(); return; }
    lt_l = (uint8_t)fm1_usb_line();
    io = FM1_USB_IO_CON0;
    FM1_USB_IO_CON0 = io | 0x40u; fm1_delay_ms(2); lt_a = (uint8_t)fm1_usb_line();
    FM1_USB_IO_CON0 = io; fm1_delay_ms(2);
    FM1_USB_IO_CON0 = io | 0x80u; fm1_delay_ms(2); lt_b = (uint8_t)fm1_usb_line();
    FM1_USB_IO_CON0 = io;
    ui_mark_dirty();
}
const char *plat_grid_detail(void)
{
    if (!host_want) return "off";
    if (!host_on) return "switching";
    if (usb_host_connected()) {
        static const char *const NAME[3] = {"Mini MK3", "Pro MK3", "X"};
        static char b[24];
        if (mono_k) return mono_w >= 16 ? "monome 128" : mono_w ? "monome 64" : "monome";
        if (plat_grid_model() == 3) {            /* not a Launchpad: a pad controller (SMC-PAD and the like) */
            g_fmt(b, sizeof b, "pads %d:%d", (int)uh.vid, (int)uh.pid);
            return b;
        }
        if (plat_grid_model() == 5) return uh.pid < 0x0030u ? "S" : "Mini MK1";
        if (uh.vid == 0x1235u && (uh.pid == 0x0113u || plat_grid_model())) return NAME[plat_grid_model()];
        g_fmt(b, sizeof b, "pid %d", (int)uh.pid);   /* not one we know: Mini MK3's way, and the number to report */
        return b;
    }
    if (grid_msg == UH_MSG_LOW) return "low speed device";
    if (grid_msg == UH_MSG_NOMIDI && fm1_usb_line()) return uh.hub[0].addr ? "hub, no MIDI dev" : "device, no MIDI";
    if (grid_msg == UH_MSG_LOST) return "lost, retrying";
    if (!fm1_usb_line()) {                    /* (the USB line test, below) */
        static char t[32] PL_POOL;
        g_fmt(t, sizeof t, "%d%d A%d%d B%d%d R%d", lt_l >> 1 & 1, lt_l & 1, lt_a >> 1 & 1, lt_a & 1, lt_b >> 1 & 1, lt_b & 1, (int)lt_r);
        return t;
    }
    return uh.hub[0].addr ? "hub, waiting" : "line up, asking";
}
int plat_grid_model(void)                    /* 0 Mini MK3 (and unknown Novation), 1 Pro MK3, 2 Launchpad X,
                                              * 5 an older one (S, Mini MK1), 3 any other MIDI device: a pad controller (M-VAVE SMC-PAD) */
{
    if (mono_k) return 4;                    /* a monome grid: serial, whatever its vendor */
    if (uh.vid && uh.vid != 0x1235u) return 3;
    if (uh.vid == 0x1235u && uh.pid == 0x0123u) return 1;
    if (uh.vid == 0x1235u && uh.pid == 0x0103u) return 2;
    if (uh.vid == 0x1235u && ((uh.pid >= 0x0020u && uh.pid <= 0x002Fu) || (uh.pid >= 0x0036u && uh.pid <= 0x0045u)))
        return 5;                            /* (16 each: the device ID set in its bootloader; the reference has the S's,
                                              * the Mini's counted the same way from its 0x36) */
    return 0;
}
const char *plat_grid_why(void)              /* the failed step, for a report: step, result, class, EP0 size, length */
{
    static char b[32];
    if (!host_on || usb_host_connected()) return "";
    if (!fm1_usb_line()) {
        static char t2[32] PL_POOL;
        g_fmt(t2, sizeof t2, "USB TEST 1  N%d P%d%d", (int)lt_n, pw_boot[1], pw_boot[2]);
        return t2;
    }
    if (!uh.d_step) return "";
    g_fmt(b, sizeof b, "step %d r%d c%d m%d l%d", uh.d_step, uh.d_err, uh.d_cls, uh.d_mps0, uh.d_len);
    return b;
}
int plat_grid_cols(void) { return mono_k ? mono_w : 0; }
int plat_grid_room(void) { return host_on && usb_host_connected() ? (int)midi_out_room() : 0; }
void plat_grid_send(const uint8_t *b, int n)  /* one channel message (3 bytes) or a whole SysEx, to the port
                                              * that takes programmer mode: the MIDI port (Mini MK3 / X: cable 1,
                                              * after DAW; Pro MK3: cable 0, before DIN and DAW) */
{
    uint32_t cab = plat_grid_model() == 1 || plat_grid_model() == 3 || plat_grid_model() == 5 ? 0x00u : 0x10u;
    if (!host_on) return;
    if (mono_k) {                            /* a monome grid: a level set (0x18 x y level) as one serial word */
        if (n == 4 && b[0] == 0x18u) (void)midi_out_try(0x18u | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24);
        return;
    }
    if (b[0] != 0xF0u) {
        (void)midi_out_try(cab | (uint32_t)(b[0] >> 4) | (uint32_t)b[0] << 8 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 24);
        return;
    }
    while (n > 0) {                          /* SysEx: CIN 4 while more follows, then 5 / 6 / 7 with 1 / 2 / 3 bytes */
        int k = n > 3 ? 3 : n;
        uint32_t cin = n > 3 ? 4u : (uint32_t)(4 + k), p = cab | cin, i;
        for (i = 0; i < (uint32_t)k; i++) p |= (uint32_t)b[i] << (8u * (i + 1u));
        (void)midi_out_try(p);
        b += k;
        n -= k;
    }
}

static void host_service(uint32_t m)
{
    static uint32_t sw_ms;
    static uint8_t sw_wait;
    if (host_want != host_on) {
        if (!sw_wait) { sw_wait = 1; sw_ms = m; }
        else if (m - sw_ms >= 20u) {
            sw_wait = 0;
            host_on = host_want;
            usb_host_switch(host_on);
        }
    }
    usb_host_task(m);
    line_test(m);
    {   /* a monome grid came or went: all dark, and ask its size */
        uint32_t mw = 0, mh = 0, mk = host_on ? usb_host_mono(&mw, &mh) : 0;
        if (mk != mono_k) {
            mono_k = (uint8_t)mk;
            mono_w = 0;
            if (mk) { (void)midi_out_try(0x19u); (void)midi_out_try(0x05u); }
        }
        if (mono_k && !mono_w && mw) mono_w = (uint8_t)(mw >= 16u ? 16u : 8u);
    }
    {
        uint32_t msg = usb_host_message();
        if (msg == UH_MSG_ON || msg == UH_MSG_OFF) grid_msg = 0;
        else if (msg) grid_msg = (uint8_t)msg;
    }
    if (midi_usb_lost) midi_usb_lost = 0;
    if (midi_in_overflow) { mi_r = mi_w; midi_in_overflow = 0; }
    while (mi_r != mi_w) {                   /* the input ring: the Launchpad's pads (else drained) */
        uint32_t p = midi_in_q[mi_r % MQ], at = midi_in_ms[mi_r % MQ];
        uint8_t src = midi_in_source[mi_r % MQ];
        RING_PUBLISH();
        mi_r++;
        if ((p & 15u) == 0xFu) {             /* clock / start / continue / stop: Sync MIDI IN (its time, in samples) */
            seq_clock_in((uint8_t)(p >> 8), eng_now() - (uint32_t)((float)(fm1_ms - at) * (FS_HZ / 1000.0f)));
            continue;
        }
        if (((p & 15u) == 8u || (p & 15u) == 9u || (p & 15u) == 11u)
            && (src == 2u || (src == 1u && (!host_on || plat_grid_model() == 3)))
            && ui_map_in((uint8_t)(p >> 8), (uint8_t)(p >> 16), (uint8_t)(p >> 24)))
            continue;                        /* the MIDI map (2.6): a computer, the jack, or a controller hosted in DRUM */
        if (((p & 15u) == 8u || (p & 15u) == 9u) && (src == 2u || (src == 1u && !host_on))) {
            /* a note from the MIDI IN jack, or from a computer (device mode; a hosted grid keeps its own) */
            ui_notes_in((uint8_t)(p >> 8), (uint8_t)(p >> 16), (uint8_t)(p >> 24));
            continue;
        }
        if (host_on && src == 1u) grid_event((uint8_t)(p >> 8), (uint8_t)(p >> 16), (uint8_t)(p >> 24));
        else if (host_on && src == 5u && mono_k)          /* a monome key: x, y (bit 7 down) */
            grid_mono_key((int)((p >> 16) & 0xFFu), (int)((p >> 24) & 0x7Fu), (int)((p >> 31) & 1u));
    }
}

#if PLAYLOOP_LINK
const char *plat_version(void) { return "PLAYLOOP FM " PL_VERSION " LINK"; }   /* (the viewer page shows its Wi-Fi form) */
#else
const char *plat_version(void) { return "PLAYLOOP FM " PL_VERSION; }
#endif

/* The supplies as M-VAVE's firmware sets them, before anything loads them (fm1-base's device/main_fm1.c, its order;
 * felucca-bsp's fm1_sys.h says why): VDC14 1.60 V, SYSVDD 1.38 V, then the 1.3 V supply from its linear regulator onto the
 * DC-DC. The boot loader leaves them low; under sustained Wi-Fi the CPU then jumped to a wrong address (fm1-base #133: the
 * same calls suggested by Charles Vestal). pw_boot: the registers as found (the air test shows them) */
#if PL_AIRTEST
static uint8_t pw_boot[4];                       /* ANA_CON0 (bit 2 linear, bit 3 DC-DC), VDC14, SYSVDD, WLDO12_AUTO */
static void power_read(uint8_t *b)
{
    b[0] = fm1_p33_read(FM1_P3_ANA_CON0);
    b[1] = (uint8_t)fm1_vdc14();
    b[2] = (uint8_t)fm1_sysvdd();
    b[3] = fm1_p33_read(FM1_P3_WLDO12_AUTO);
}
#endif
static void power_setup(void)
{
    uint32_t f = irq_save(), i;
#if PL_AIRTEST
    power_read(pw_boot);
#endif
#if !PL_NO_POWER
    for (i = 0; i < 3u; i++) {                   /* (read back: a raise that did not take is tried again) */
        fm1_vdc14_raise(7);
        fm1_sysvdd_raise(15);
        if (fm1_vdc14() == 7u && fm1_sysvdd() == 15u) break;
    }
    (void)fm1_power_stock();
#else
    (void)i;
#endif
    irq_restore(f);
}

#if PLAYLOOP_BLE
#include "fm1_ble.c"
#elif PLAYLOOP_LINK
#include "fm1_radio.c"
#else
int plat_bt_avail(void) { return 0; }        /* (the plain build: no Bluetooth) */
void plat_bt_enable(int on) { (void)on; }
int plat_bt_state(void) { return 0; }
const char *plat_bt_peer(void) { return ""; }
#endif
/* MIDI clock out (from the audio interrupt, the only producer of USB MIDI out in device mode): over USB while no
 * grid is hosted, and over the Bluetooth link (the Bluetooth build) */
void plat_midi_rt(uint8_t st)
{
    uint32_t p = 0x0Fu | (uint32_t)st << 8;
#if PLAYLOOP_BLE
    bt_out_isr(p);
#endif
    if (host_on || host_want) return;        /* (the grid's port: only the main loop sends there) */
    (void)midi_out_try(p);
}

/* MIDI notes out (2.5.4, from the audio interrupt as the clock): USB only, while no grid is hosted. The out
 * ring holds 64 messages and is sent before the mirror's frames; a note on waits for room, an off never: an on
 * that finds less than a quarter of the ring free is left out, so offs and the clock always fit */
void plat_midi_msg(uint32_t m)
{
    if (host_on || host_want) return;
    if ((m & 0xF0u) == 0x90u && midi_out_room() < 16u) return;
    (void)midi_out_try((m >> 4 & 15u) | m << 8);
}

void plat_uboot(void)
{
    fm1_audio_stop();
    g_clear(C_INK);
    g_caps("UPDATE MODE", 32, 108, 3, C_PAPER);
    lcd_full = 1;
    lcd_flush();
    usb_detach();
    fm1_delay_ms(30);
    bootguard.pending = 0;
    fm1_enter_uboot();
}

static void fm1_fault(const fm1_crash_t *c)  /* a fault: the record survives, the screen says so, reset */
{
    char b[16];
    fm1_audio_stop();
    g_noclip();
    g_clear(C_INK);
    g_caps("PLAYLOOP CRASH", 8, 8, 3, C_PAPER);
    g_fmt(b, sizeof b, "VEC %d", (int)c->vec);
    g_caps(b, 8, 40, 2, C_PAPER);
    {
        static const char H[] = "0123456789ABCDEF";
        uint32_t i, v = c->pc;
        b[0] = 'P'; b[1] = 'C'; b[2] = ' ';
        for (i = 0; i < 8u; i++) b[3 + i] = H[(v >> (28u - 4u * i)) & 15u];
        b[11] = 0;
        g_caps(b, 8, 60, 2, C_PAPER);
    }
    lcd_full = 1;
    lcd_flush();
    fm1_delay_ms(3000);
    fm1_reboot();
}

/* ------------------------------------------------------------ main */
/* The click at power-on: the converter has only just got its supply when the first samples come, and it is heard
 * settling. Melodee's finding (Kerem Kilic, GPL-3.0-only): 50 ms of silence are too few, about half a second is enough. */
#define SND_OPEN_MS 500u
static void pl_fm1_main(void)
{
    uint32_t last_frame = 0, snd_held = 1;
    power_setup();
    fm1_audio_hold();                        /* before anything else: no click at power-on (2.8.1, below) */
    {
        uint32_t f = irq_save(), id = FL_FAR(fl_jedec_ram)();
        flash_ok = id == 0x856014u || id == 0xB36014u;   /* Puya P25Q80 / UC25HQ80 (units since autumn 2026) */
        irq_restore(f);
    }
#ifdef PL_DIAG
    lcd_init();                              /* the screen first, so every later stage can show */
    lcd_solid(0x0000);
    fm1_lcd_backlight(1);
    plat_diag(1);
    plat_diag(2);
#endif
    if (flash_ok) ota_boot_cleanup();        /* what an interrupted update left behind */
    PL_DIAG_MARK(3);
#ifndef PL_DIAG
    lcd_init();
    lcd_solid(0x0000);
    fm1_lcd_backlight(1);
#endif
    fm1_input_init();
    fm1_adc_init();
    leds_map();
    (void)fm1_adc_read(FM1_ADC_MASTER);      /* (the first conversion after the pin setup: dropped) */
    {
        int32_t a = fm1_adc_read(FM1_ADC_MASTER);
        if (a >= 0) pot_sm = a * 16;
        batt_bars = -1;
        inp.master = (uint16_t)(pot_sm / 16);
    }
    PL_DIAG_MARK(4);
#if PLAYLOOP_LINK
    radio_boot();                            /* the flash's ID, the last radio run's note */
#endif
#if PLAYLOOP_BLE
    bt_bind();                               /* the radio's trim (a flash scan; the radio stays off) */
#endif
    pl_app_init(FS_HZ, 0);
    audio_silence();
    fm1_audio_init(abuf, HALF_WORDS, isr_alnk0, 3);
    PL_DIAG_MARK(10);
    usb_start();
    trs_midi_init();
    PL_DIAG_MARK(11);
    fm1_timer5_start(isr_timer5, 4);         /* above ALNK0 (3): the scan nests into the render */
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    PL_DIAG_MARK(12);
#ifdef PL_DIAG
    {   /* 13: the timer runs, 14: the audio interrupt renders, 15: one app frame and the LEDs; then the app */
        uint32_t t0 = fm1_ms, e0 = eng_now(), i;
        for (i = 0; i < 400000u && fm1_ms - t0 < 200u; i++) fm1_wdt_feed();
        if (fm1_ms - t0 >= 200u) plat_diag(13);
        for (i = 0; i < 400000u && eng_now() == e0; i++) { fm1_wdt_feed(); fm1_delay_ms(1); }
        if (eng_now() != e0) plat_diag(14);
        input_read(fm1_ms);
        pl_app_frame(&inp, fm1_ms);
        leds_out();
        plat_diag(15);
        fm1_delay_ms(5000);
        fm1_wdt_feed();
        lcd_full = 1;
    }
#endif

    for (;;) {
        uint32_t m = fm1_ms;
        fm1_wdt_feed();
        if (snd_held && m >= SND_OPEN_MS) {      /* the converter has settled on silence: now it may be heard */
            snd_held = 0;
            fm1_audio_open();
        }
        host_service(m);                         /* the Launchpad, when the port hosts it */
#if PLAYLOOP_LINK
        radio_service();                         /* the radio's start and its part of the loop (fm1_radio.c) */
#endif
#if PLAYLOOP_BLE
        bt_service();                            /* the radio's slice, the link, MIDI clock both ways */
#endif
        usb_retry(m);
        if (m > 30000u && bootguard.pending) {   /* it runs: the next boot is not a loop */
            bootguard.pending = 0;
            bootguard.failed = 0;
        }
        mir_rx(m);                               /* a mirror viewer's hello (before the installer looks) */
        ota_service();                           /* the installer's handshake */
        if (usb.ota_req) {                       /* and its update: commits and resets, or comes back */
            usb.ota_req = 0;
            lcd_drain();
            if (flash_ok) ota_session();
            lcd_full = 1;
        }
        if (usb.uboot_req) plat_uboot();         /* SysEx F0 22 24 35 7D F7 from the host */
        lcd_pump();
        if (m - last_frame >= 16u && lcd_idle()) {   /* up to 60 frames a second, as fast as the panel takes them */
            last_frame = m;
            input_read(m);
            pl_app_frame(&inp, m);
            leds_out();
            lcd_begin();
            if (mir_fast) mir_pump(m);           /* the picture as it was drawn */
        } else {
            seq_schedule(0);
            mir_pump(m);
        }
    }
}

void fm1_cstart(void)
{
    uint32_t *s, *d;
    fm1_cpu1_stop();                             /* a second core left running by another firmware */
    fm1_time_init();
    fm1_reset_reason();
#ifdef PL_DIAG
    fm1_wdt_arm(0x0F);                           /* 32 s: time to read the screen */
#else
    fm1_wdt_arm(0x0D);
#endif
    if (bootguard.magic != BOOTGUARD_MAGIC) {
        bootguard.magic = BOOTGUARD_MAGIC;
        bootguard.failed = 0;
        bootguard.pending = 0;
    }
    if (bootguard.pending) bootguard.failed++;
    bootguard.pending = 1;
    if (bootguard.failed >= 2u) {                /* two boots that never got going: the update mode */
        bootguard.failed = 0;
        bootguard.pending = 0;
        fm1_enter_uboot();
    }
    fm1_irq_init();
    for (d = _bss_start; d < _bss_end; d++) *d = 0;
    for (d = _pool_start; d < _pool_end; d++) *d = 0;
#if PLAYLOOP_BLE
    for (d = _bt_lo; d < _bt_hi; d++) *d = 0;    /* the Bluetooth memory outside RAM and pool (app_ble.ld) */
    for (d = _bt2_lo; d < _bt2_hi; d++) *d = 0;
#endif
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++) *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++) *d = *s;   /* the flash driver, run from RAM */
    fm1_mailbox_clear();
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    pl_fm1_main();
    for (;;)
        ;
}
