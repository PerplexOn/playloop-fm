/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the radio of the Link build (PLAYLOOP_LINK=1, tools/build.py --link; fm1_main.c includes it).
 * fm1-base's own radio (firmware/radio, NOTICE.md: Bluetooth and Wi-Fi by Henri David from Optimist, the start and
 * the glue by Charles Vestal), on PlayLoop's platform: this file gives it what fm1-base's platform (device/unity.c,
 * include/plat.h) would, under the names it calls, and runs its part of the main loop.
 *
 * What PlayLoop uses of it: Wi-Fi (the FM-1 as the access point, or a station on a network it joined before) and
 * Ableton Link on it, for SYNC LINK (pl_seq.c follows the session's timeline step by step: plat_lk_*). The radio is
 * the own Bluetooth stack's, started with the Wi-Fi (its calibration measured at every start: nothing stored, the
 * sound held for a second meanwhile); it does not advertise (Bluetooth MIDI is not PlayLoop's here). */

/* ---- what the radio is built with (fm1-base's switches) */
#define FM1B_BLE 1
#define FM1B_BLE_OWN 1
#define FM1B_BLE_CENTRAL 0
#define FM1B_BLE_MIDI_TIME 0
#define FM1B_BT_AUDIO 0
#define SHIM_WIFI 0
#define FM1B_WIFI 1                               /* the own Wi-Fi: a WPA2 station, MODE AP, a small IP layer */
#define FM1B_WIFI_OWN 1
#define FM1B_WIFI_AP 1
#define FM1B_WIFI_JANK 0
#define FM1B_WIFI_MEM 0
#define FM1B_USB_NET 0
#define FM1B_LINK 1                               /* Ableton Link on it (link/: GPL-3.0-only) */
#define FM1_RF_WIFI_IQ 1                          /* (fm1_ble_rf.h: the radio's start keeps the Wi-Fi IQ entries) */
#define APP_WIFI_STORE 1                          /* the Wi-Fi record kept with PlayLoop's settings (pl_store.c 'W') */

/* ---- fm1-base's plat.h, the part the radio calls */
#define PLAT_POOL PL_POOL
enum { PORT_USB, PORT_BLE, PORT_TRS, NPORTS };
#define TO_USB (1u << PORT_USB)
#define TO_BLE_HOST (1u << PORT_BLE)
#define TO_BLE_DEV (1u << 3)
#define TO_BLE (TO_BLE_HOST | TO_BLE_DEV)
enum { BLE_OFF, BLE_STARTING, BLE_READY, BLE_FAILED };
enum { BLE_DEV_OFF, BLE_DEV_SCANNING, BLE_DEV_CONNECTING, BLE_DEV_SEARCHING, BLE_DEV_READY };
struct plat_ble_stream {
    int (*peek)(uint32_t *pkt);
    void (*pop)(void);
    int (*mid)(void);
};
int plat_ble_connected(void);
int plat_ble_radio(void);
void plat_ble_start(void);
#include "plat_uid.h"
#include "plat_radio.h"                         /* the Wi-Fi and Link part of fm1-base's plat.h */
#define PLAT_TICKS_PER_US 24u
static uint32_t plat_ticks24(void) { return fm1_ticks(); }
static uint32_t plat_ms(void) { return fm1_ms; }

/* the store objects: Bluetooth keeps nothing (its address comes from the flash's unique ID at every start, no bond);
 * the Wi-Fi record is the app's (APP_WIFI_STORE, below) */
enum { OBJ_BLE = 1, OBJ_WIFI = 2 };
static int plat_store_load(uint32_t obj, void *dst, uint32_t max) { (void)obj, (void)dst, (void)max; return -1; }
static int plat_store_save(uint32_t obj, const void *src, uint32_t len) { (void)obj, (void)src, (void)len; return 0; }
/* the SDK's VM (wifi_own.c own_mac reads its first record at 0xE9000 for the stock MAC): PlayLoop's songs live there,
 * so none: the station's address comes from the flash's unique ID */
static int st_read(uint32_t off, void *dst, uint32_t n) { (void)off, (void)dst, (void)n; return -1; }

/* the Wi-Fi record (wifi_nets.h struct wn_store: the networks kept, their keys, the mode, the access point's name and
 * password): PlayLoop keeps it in its settings (pl_store.c), which load before the radio's first call */
static uint32_t radio_rec[PLAT_WIFI_STORE_SIZE / 4u] PL_POOL;
static volatile uint8_t radio_rec_dirty;
static uint8_t *app_wifi_store(void) { return (uint8_t *)radio_rec; }
static void app_wifi_store_dirty(void) { radio_rec_dirty = 1; }
uint8_t *plat_radio_rec(int *n) { *n = (int)sizeof radio_rec; return (uint8_t *)radio_rec; }
int plat_radio_rec_dirty(void) { int d = radio_rec_dirty; radio_rec_dirty = 0; return d; }

static uint32_t plat_lock(void) { return irq_save(); }
static void plat_unlock(uint32_t f) { irq_restore(f); }

/* MIDI over Bluetooth is not PlayLoop's here: nothing counted */
static uint32_t plat_midi_count(int port, int out) { (void)port, (void)out; return 0; }
static uint32_t plat_midi_ago(int port, int out) { (void)port, (void)out; return 0xFFFFFFFFu; }

/* 16 bytes unique to this FM-1 (the flash part's factory ID), read once at boot (radio_boot) */
static uint8_t flash_uid[16];
static const uint8_t *plat_chip_uid(void) { return flash_ok ? flash_uid : 0; }

#include "radio.c"
#include "wifi_own.c"                            /* Wi-Fi on the own stack, Link on it */

/* ------------------------------------------------------------ PlayLoop's side */
static void radio_boot(void)                      /* at boot, before the interrupts: the ID, the last run's note */
{
    if (flash_ok) {
        uint32_t f = irq_save();
        FL_FAR(fl_uid_ram)(flash_uid);
        irq_restore(f);
    }
    radio_boot_note();
    ble_off = 1;                                  /* the radio up for the Wi-Fi, never advertising */
}

/* ---- the engine's clock against Link's: the audio interrupt notes, each half, when it began (TIMER4) and the engine's
 * sample count then; that half is heard one half later (the DMA plays the other one meanwhile). A Link time is when a
 * beat is heard, so a step's sample is the one heard then */
#define LK_HALF_US (HALF_FRAMES * 1000000u / 44118u)
static uint32_t lk_sample_at(int64_t us)
{
    uint32_t f = irq_save(), t = lk_ref_t, s = lk_ref_s;
    int32_t dt;
    irq_restore(f);
    dt = (int32_t)(plat_link_t24(us) - t) - (int32_t)(LK_HALF_US * PLAT_TICKS_PER_US);
    return s + (uint32_t)(int32_t)((float)dt * (FS_HZ / 24000000.0f));
}

/* ---- the Link sockets pl_seq.c and the UI use (pl_ui.h, PL_LINK) */
#define LK_Q 4000000                              /* the quantum: a bar of four beats, micro-beats */
#define LK_STEP 250000                            /* a step: a sixteenth, micro-beats */
#define LK_LEAD_US 30000                          /* a start this far ahead at the least (the sequencer schedules ahead) */
static int64_t lk_anchor;                         /* the session beat of step 0 of this run */
static uint8_t lk_want;                           /* SYNC LINK: Wi-Fi and Link on */
static uint8_t lk_ap;                             /* ... the FM-1 as the access point (else a station, MODE AUTO) */

int plat_lk_on(void) { return lk_want && plat_link_on(); }
int plat_lk_peers(void) { return plat_lk_on() ? (int)plat_link_peers() : 0; }
float plat_lk_bpm(void) { return plat_lk_on() && plat_link_mpb() > 0 ? 60000000.0f / (float)plat_link_mpb() : 0.0f; }
void plat_lk_set_bpm(float bpm)
{
    if (bpm >= 20.0f && bpm <= 999.0f)
        plat_link_set_tempo((int32_t)(60000000.0f / bpm + 0.5f));
}
int plat_lk_playing(void) { return plat_lk_on() && plat_link_playing(); }
void plat_lk_set_playing(int on) { if (plat_lk_on()) plat_link_set_playing(on); }

/* alone in the session: its timeline moved so that a bar begins at time t (Link's forceBeatAtTime; the later origin
 * wins with peers, so the beat only ever goes forward) */
static int64_t lk_force_bar(int64_t t)
{
    struct lk_node *k = OWN_LK;
    int64_t g = ghost(k, t), b = tl_beats(&k->tl, g), nb = (b / LK_Q + 1) * LK_Q;
    k->tl.ub0 = nb;
    k->tl.t0 = g;
    changed(k, own_us());
    return nb;
}

/* where this run's step 0 is: the next bar line on the session's timeline (now: alone, a bar made to begin at once).
 * 1 and its sample; 0 Link not running */
int plat_lk_bar_at(int now, uint32_t *at)
{
    int64_t t, b;
    if (!plat_lk_on())
        return 0;
    t = plat_link_now() + LK_LEAD_US;
    if (now && !plat_link_peers()) {
        lk_anchor = lk_force_bar(t);
    } else {
        b = plat_link_beat_at(t);
        lk_anchor = b <= 0 ? 0 : (b + LK_Q - 1) / LK_Q * LK_Q;
    }
    *at = lk_sample_at(plat_link_time_at(lk_anchor));
    return 1;
}
/* step k of this run (k sixteenths after its step 0): its sample on the session's timeline now (tempo changes, a
 * session joined: the next steps move with it) */
int plat_lk_step_at(uint32_t k, uint32_t *at)
{
    if (!plat_lk_on())
        return 0;
    *at = lk_sample_at(plat_link_time_at(lk_anchor + (int64_t)k * LK_STEP));
    return 1;
}

/* SYNC LINK on or off; ap: the FM-1 is the access point (else it joins a network kept before) */
void plat_lk_enable(int on, int ap)
{
    lk_want = (uint8_t)(on != 0);
    lk_ap = (uint8_t)(ap != 0);
    plat_wifi_mode(!on ? WIFI_MODE_OFF : ap ? WIFI_MODE_AP : WIFI_MODE_AUTO);
    plat_link_enable(on);
}

/* the setup page's line under SYNC: the network and the session */
void plat_lk_caption(char *out, int n)
{
    char name[40], key[PLAT_WIFI_AP_KEY_MAX];
    int st;
    if (n <= 0)
        return;
    out[0] = 0;
    if (!lk_want)
        return;
    if (plat_ble_radio() == BLE_FAILED) {
        g_fmt(out, n, "Radio failed");
        return;
    }
    if (radio_last_bad && ble_state == BLE_OFF) {
        g_fmt(out, n, "Radio held: last run crashed");
        return;
    }
    if (plat_ble_radio() != BLE_READY) {
        g_fmt(out, n, "Wi-Fi starting");
        return;
    }
    if (plat_link_on()) {
        uint32_t p = plat_link_peers();
        int bpm = (int)(plat_lk_bpm() + 0.5f);
        if (lk_ap && plat_wifi_ap_clients() == 0u) {
            plat_wifi_ap_name(name);
            if (plat_wifi_ap_default_key(key)) g_fmt(out, n, "%s  %s", name, key);
            else g_fmt(out, n, "%s", name);
        } else if (p) {
            g_fmt(out, n, "Link: %d peer%s, %d bpm", (int)p, p == 1u ? "" : "s", bpm);
        } else {
            g_fmt(out, n, "Link: alone, %d bpm", bpm);
        }
        return;
    }
    if (lk_ap) {
        g_fmt(out, n, plat_wifi_ap_state() == WIFI_AP_FAILED ? "Access point failed" : "Access point starting");
        return;
    }
    st = plat_wifi_state();
    if (!plat_wifi_saved(0, name)) g_fmt(out, n, "No network kept");
    else if (st == WIFI_FAILED) g_fmt(out, n, "Wi-Fi: %s", plat_wifi_why());
    else if (st == WIFI_ADDRESS) g_fmt(out, n, "Wi-Fi: address...");
    else if (st == WIFI_JOINING) g_fmt(out, n, "Wi-Fi: joining %s", plat_wifi_ssid());
    else g_fmt(out, n, "Wi-Fi: looking");
}
/* what the caption shows, as a number that changes when it should be drawn again */
uint32_t plat_lk_state(void)
{
    if (!lk_want)
        return 0;
    return (uint32_t)plat_ble_radio() | (uint32_t)plat_wifi_state() << 3 | (uint32_t)plat_link_on() << 6 |
           (plat_link_on() ? plat_link_peers() << 7 | plat_wifi_ap_clients() << 12 |
                             (uint32_t)(plat_lk_bpm() + 0.5f) << 16 : 0u);
}

/* ---- the viewer page's Wi-Fi form (docs/index.html), over USB SysEx; frames as ota_frame_get gives them (F0, F7 off):
 *   page -> FM-1   7D 'F' 'W' 01 ssid_len pass_len <ssid, password: packed 7 bit>   join that network (kept once
 *                                                                                    joined); Sync set to LINK WIFI
 *                  7D 'F' 'W' 03                                                     the state
 *                  7D 'F' 'W' 05                                                     forget every network kept
 *   FM-1 -> page   F0 7D 'F' 'W' 02 rc F7     rc 0 joining, 1 the Wi-Fi is starting (ask again), 2 refused
 *                  F0 7D 'F' 'W' 04 <the setup page's line, then the network and address, packed> F7
 *                  F0 7D 'F' 'W' 06 n F7      n networks forgotten */
static uint32_t radio_reply(uint8_t *m, uint32_t op, const uint8_t *b, uint32_t bn, int packed)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'W'; m[n++] = (uint8_t)op;
    if (packed) n += mir_pack7(m + n, b, bn);
    else while (bn--) m[n++] = *b++ & 127u;
    m[n++] = 0xF7u;
    return n;
}
static uint32_t radio_sysex(const uint8_t *p, uint32_t n, uint8_t *m)   /* the reply's length, 0: not ours */
{
    uint8_t rc;
    if (n < 4u || p[0] != 0x7Du || p[1] != 'F' || p[2] != 'W')
        return 0;
    if (p[3] == 1u && n >= 6u) {
        uint8_t raw[32 + 64];
        char pass[65];
        uint32_t sl = p[4], pl = p[5], got = mir_unpack7(raw, p + 6, n - 6u, sizeof raw), i;
        rc = 2;
        if (sl >= 1u && sl <= 32u && pl <= 63u && got == sl + pl) {
            for (i = 0; i < pl; i++)
                pass[i] = (char)raw[sl + i];
            pass[pl] = 0;
            if (SET.sync != SYNC_LINK_WIFI) {      /* the form means LINK WIFI: Sync there, kept */
                SET.sync = SYNC_LINK_WIFI;
                sync_apply();
                plat_save_user_later();
                ui_mark_dirty();
            }
            {
                int r = plat_wifi_join_ssid(raw, sl, pl ? pass : 0);
                rc = r == 0 ? 0u : r == -3 ? 1u : 2u;
            }
            if (rc == 0u)
                shim_log("join asked from USB");
            for (i = 0; i < sizeof pass; i++)
                pass[i] = 0;
        }
        for (i = 0; i < sizeof raw; i++)
            raw[i] = 0;
        return radio_reply(m, 2u, &rc, 1u, 0);
    }
    if (p[3] == 3u) {
        char t[120], *q;
        uint32_t ip = plat_wifi_addr();
        plat_lk_caption(t, 60);
        if (!t[0])
            g_fmt(t, 60, "Sync is not LINK");
        q = t;
        while (*q) q++;
        if (ip) {
            g_fmt(q, (int)(sizeof t - (uint32_t)(q - t)), "|%s|%d.%d.%d.%d", plat_wifi_ssid(), (int)(ip >> 24),
                  (int)(ip >> 16 & 255u), (int)(ip >> 8 & 255u), (int)(ip & 255u));
        }
        while (*q) q++;
        return radio_reply(m, 4u, (const uint8_t *)t, (uint32_t)(q - t), 1);
    }
    if (p[3] == 5u) {
        char ssid[33];
        uint8_t k = 0;
        while (plat_wifi_saved(0, ssid) && k < 8u) {
            plat_wifi_forget(0);
            k++;
        }
        return radio_reply(m, 6u, &k, 1u, 0);
    }
    return 0;
}

static void radio_service(void)                   /* the main loop's slice */
{
    if (radio_last_bad && ble_state == BLE_OFF)
        return;                                   /* the last radio run crashed: not again by itself (until a restart) */
    ble_poll();
    if (lk_want || own_started)
        wifi_poll();
}

/* the Bluetooth MIDI sockets PlayLoop's UI asks (none in this build) */
int plat_bt_avail(void) { return 0; }
void plat_bt_enable(int on) { (void)on; }
int plat_bt_state(void) { return 0; }
const char *plat_bt_peer(void) { return ""; }
