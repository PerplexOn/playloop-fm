/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the app's entry points. Every target (the FM-1, the host simulator, the browser
 * emulator) calls these three and implements pl_platform.h. */
#include "pl_ui.h"
#include "pl_gfx.h"
#include "pl_port.h"
#include "pl_platform.h"

int store_boot(void);
void splash_start(uint32_t ms);
int splash_active(void);
int splash_update(uint32_t ms, int any_key);
void splash_overlay(void);

static int first_frame = 1, screen_msg;
static pl_input_t mask_in;               /* controls held when the splash ended: ignored until let go */
static int swallow;

static void demo_pattern(void)
{
    static const uint8_t K[4] = {0, 4, 8, 12}, SN[2] = {4, 12}, H[4] = {2, 6, 10, 14};
    int i;
    for (i = 0; i < 4; i++) S.pat[0].t[0].s[K[i]] = step_default(0);
    for (i = 0; i < 2; i++) S.pat[0].t[1].s[SN[i]] = step_default(1);
    for (i = 0; i < 4; i++) S.pat[0].t[2].s[H[i]] = step_default(2);
}

/* Sync: 0 off, 1 the pulse (Pocket Operator, Volca), only while headphones are plugged in (the left jack channel
 * is the click then); 2 is gone (it was the same as 1 now); 3 FOLLOW an outside MIDI clock (USB); 4 BT LEAD, 5 BT FOLLOW: Bluetooth on, linked to another FM-1, this one
 * sends the clock / follows its clock (the Bluetooth build) */
void sync_apply(void)
{
#ifdef PL_LINK
    if (SET.sync == 4 || SET.sync == 5) SET.sync = 3;      /* (a save from the Bluetooth build) */
    eng_set_sync_out(SET.sync == 1 && plat_headphones());
    {   /* 6 LINK AP, 7 LINK WIFI: the Wi-Fi and Link (the Link build); a change only when it changes */
        static int8_t was = -1;
        int want = SYNC_IS_LINK(SET.sync) ? SET.sync : 0;
        if (want != was) { was = (int8_t)want; plat_lk_enable(want != 0, want == SYNC_LINK_AP); }
    }
#else
    if (SET.sync > 3 && !plat_bt_avail()) SET.sync = 3;   /* (a save from the Bluetooth build) */
    eng_set_sync_out(SET.sync == 1 && plat_headphones());
    plat_bt_enable(SET.sync >= 4);
#endif
}

void pl_app_init(float sample_rate, uint32_t ms)
{
    eng_init(sample_rate);
    PL_DIAG_MARK(5);
    SET.palette = 0; SET.invert = 1;                  /* NIGHT inverted: black on white, as the first start always looked */
    SET.leds = 1; SET.sync = 0;
    SET.rnd_style = 0; SET.rnd_density = 4; SET.lib_open = 0; SET.usb_only = 0; SET.screen_safe = 0; SET.notes_ch = 10;
    SET.algo = ALGO_MORPH;                              /* ALGORITHM: the morph, until FX + ALGORITHM picks an effect */
    pl_memcpy(SET.own, OWN_DEF, sizeof SET.own);
    song_new();
    PL_DIAG_MARK(6);
    if (!store_boot()) demo_pattern();
    PL_DIAG_MARK(7);
    RNG.s ^= ms * 2654435761u + 1u;
    seq_init();
    kit_send_all();
    mix_send();
    sync_apply();
    PL_DIAG_MARK(8);
    colours_apply();
    plat_set_leds_level(SET.leds);
    plat_set_usb_only(SET.usb_only > 3 ? 3 : SET.usb_only);
    plat_set_screen_safe(SET.screen_safe);
    ui_init();
    now_ms = ms;
    splash_start(ms);
    PL_DIAG_MARK(9);
}

static float master_gain(uint16_t pot)   /* the MASTER pot: an audio taper */
{
    float x = (float)pot / 1023.0f;
    return x * x;
}

void pl_app_frame(const pl_input_t *in_raw, uint32_t ms)
{
    pl_input_t in = *in_raw;
    static uint32_t last_ms;
    U.dt = last_ms ? pl_clampf(pl_u2f(ms - last_ms) / 1000.0f, 0.001f, 0.1f) : 0.016f;
    last_ms = ms;
    now_ms = ms;
    {   /* MASTER: in USB ONLY and STEMS only on the speaker and headphones, the computer records the full mix (#14) */
        float g = master_gain(in.master);
        int dac = (SET.usb_only == 1 || SET.usb_only == 2) && SET.sync != 1 && plat_out_dac();   /* (PULSE: its level stays) */
        static int8_t was PL_POOL;                /* the hand-over first, then the two gains: the audio can come between */
        plat_out_hand(g, dac != was);
        was = (int8_t)dac;
        if (!dac) plat_out_gain(1.0f);
        else plat_out_gain(g);
        eng_set_master(dac ? 1.0f : g);
    }
    if (SET.sync == 1) sync_apply();
    if (first_frame) {                           /* C held at power-on: the screen clock SAFE <-> FAST */
        first_frame = 0;
        if (in.keys & (1u << BLACK_KEY[BK_CLEAR])) {
            SET.screen_safe ^= 1u;
            plat_set_screen_safe(SET.screen_safe);
            plat_save_user();
            screen_msg = 1;
        }
    }
    if (splash_active()) {
        int any = in.buttons || in.keys, r, i;
        for (i = 0; i < NENC; i++) any |= in.enc[i] != 0;
        r = splash_update(ms, any);
        if (r == 0) return;
        if (r == 2) {
            swallow = 1; mask_in = in;
            if (screen_msg) { screen_msg = 0; toast(SET.screen_safe ? "SCREEN SAFE (12 MHz)" : "SCREEN FAST (60 MHz)"); }
        }
        pl_memset(&in, 0, sizeof in);
        in.master = in_raw->master;
        ui_frame(&in);
        if (r == 1) splash_overlay();
        return;
    }
    if (swallow) {                               /* the skip press must not edit anything */
        mask_in.buttons &= in.buttons;
        mask_in.keys &= in.keys;
        in.buttons &= ~mask_in.buttons;
        in.keys &= ~mask_in.keys;
        if (!mask_in.buttons && !mask_in.keys) swallow = 0;
    }
    if (U.page == PG_MIX) {                      /* meters only where they are shown: every frame */
        eng_meter_t m;
        float lv[4];
        int r;
        float pk[NTRK];
        eng_meter_levels(&m);
        eng_track_peaks(pk);
        lv[0] = m.out * 0.6f; lv[1] = m.gr * 1.4f; lv[2] = m.heat * 0.7f; lv[3] = m.verb * 0.9f;
        for (r = 0; r < 4; r++) ui_meter_feed(r, pl_clampf(lv[r], 0.0f, 1.0f));
        {   /* the held track: its peak, -48 dB .. 0 */
            int h = tracks_held();
            float a = h >= 0 ? pk[h] : 0.0f;
            ui_meter_feed(4, a > 0.004f ? pl_clampf(1.0f + 6.0206f * pl_log2f(a) / 48.0f, 0.0f, 1.0f) : 0.0f);
        }
        if (frame % 48 == 0) {
            eng_meter(&m);
            g_fmt(U.load_txt, sizeof U.load_txt, "DSP %d%%  MAX %d%%", (int)(m.load_avg * 100.0f + 0.5f),
                  (int)(m.load_peak * 100.0f + 0.5f));
        }
    }
    if (in.battery != U.batt) {                  /* (redrawn when it changes) */
        U.batt = in.battery;
        if (U.page == PG_MIX) U.full_redraw = 1;
    }
    ui_frame(&in);
    grid_pump();                                 /* the Launchpad's lights */
    if (U.page == PG_SETUP && SET.usb_only >= 3) {   /* SETUP shows what the port sees: redraw when it changes */
        static const char *last;
        static char lastw[32];
        const char *d = plat_grid_detail(), *w = plat_grid_why();
        if (d != last || !pl_streq(w, lastw)) { last = d; pl_strncpy(lastw, w, sizeof lastw); ui_mark_dirty(); }
    }
#ifdef PL_LINK
    if (U.page == PG_SETUP && SET.sync >= 3) {       /* the clock's tempo, the Wi-Fi's and Link's state: shown as they change */
        static int16_t last_b = -1;
        static uint32_t last_l = 0xFFFFFFFFu;
        int b = (int)(seq_ext_bpm() + 0.5f);
        uint32_t l = plat_lk_state();
        if (b != last_b || l != last_l) { last_b = (int16_t)b; last_l = l; U.full_redraw = 1; }
    }
    if (plat_radio_rec_dirty()) plat_save_user_later();   /* (the Wi-Fi's record changed: kept with the settings) */
#else
    if (U.page == PG_SETUP && SET.sync >= 3) {       /* the clock's tempo, Bluetooth's state: shown as they change */
        static int16_t last_b = -1;
        static int8_t last_s = -1;
        int b = (int)(seq_ext_bpm() + 0.5f), st = plat_bt_state();
        if (b != last_b || st != last_s) { last_b = (int16_t)b; last_s = (int8_t)st; U.full_redraw = 1; }
    }
#endif
}

void pl_app_audio(float *left, float *right, int n) { eng_render(left, right, n); }
