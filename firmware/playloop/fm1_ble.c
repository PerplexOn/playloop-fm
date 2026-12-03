/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: Bluetooth MIDI, the platform's side (only in the --ble build, PLAYLOOP_BLE=1; fm1_main.c includes it).
 * The Bluetooth unit (firmware/ble) is Hortator's BLE MIDI by DEADACTIVE, built on Felucca by Leo Kuroshita, as
 * ORBIT 0.10.B (dspaudio) ports it behind ble_api.h and FM-OS carries it; here with Hortator's host role back on.
 * PlayLoop FM is the central: it looks for another FM-1 that shows up as a BLE-MIDI device (FM-OS, FOMAJAM, another
 * PlayLoop FM), connects by itself, and connects again whenever the link drops. Over the link: MIDI clock, start and
 * stop, both ways (Sync BT OUT sends them, BT IN follows them). Nothing is saved: the address is new at every start
 * (the other side keeps no pairing), the radio trim is looked up in the flash at every start, as FM-OS does. */
#include "ble_api.h"

/* ---- MIDI out: one producer (the audio interrupt), one consumer (the main loop) */
#define BT_OUT_Q 32u
#define BT_CLOCK_ROOM 8u                     /* clocks stop at 8 queued: a busy loop builds no stale clock backlog */
static uint32_t bt_out_q[BT_OUT_Q] __attribute__((section(".bt_bss")));
static volatile uint32_t bt_out_w, bt_out_r, bt_out_drops;
static volatile uint8_t bt_out_on;           /* linked */

static void bt_out_isr(uint32_t pkt)
{
    uint32_t used = bt_out_w - bt_out_r;
    if (!bt_out_on) return;
    if (used >= BT_OUT_Q || ((pkt & 0xFFFFu) == 0xF80Fu && used >= BT_CLOCK_ROOM)) { bt_out_drops++; return; }
    bt_out_q[bt_out_w % BT_OUT_Q] = pkt & ~0xF0u;   /* cable 0 */
    RING_PUBLISH();
    bt_out_w++;
}

/* ---- the radio trim and the address: kept in RAM only (see above) */
static uint8_t bt_rf[68] __attribute__((section(".bt_bss")));
static uint8_t bt_rf_valid, bt_addr[6], bt_addr_valid;

/* ---- the platform callbacks (ble_api.h) */
#include "ble/ble_vm.c"
static uint32_t bt_ms(void) { return fm1_ms; }
static void bt_wdt(void) { fm1_wdt_feed(); }
static void bt_reboot(void) { fm1_reboot(); for (;;) ; }
static void bt_audio_stop(void) { fm1_audio_stop(); }
static void bt_irq_attach(uint32_t n, void (*h)(void), uint32_t prio)
{
    fm1_guard_unlock_top();                  /* the vector table sits in the write-protected top */
    fm1_irq_attach(n, h, prio);
    fm1_guard_lock_top();
}
static void bt_irq_mask(uint32_t n) { fm1_irq_mask(n); }
static void bt_irq_unmask(uint32_t n) { fm1_irq_unmask(n); }
static uint32_t bt_irq_is_masked(uint32_t n) { return !(FM1_ICFG(n) & (1u << ((n & 7u) * 4u))); }
static void bt_stack_window(void) { fm1_guard_stack_floor((uint32_t)(uintptr_t)_bt_lo); }   /* the task stacks there */
static int bt_flash_read(uint32_t off, void *buf, uint32_t n)   /* the stock config store's area only */
{
    if (!flash_ok || !buf || !n || off < 0xE5000u || off >= 0xFC000u || n > 0xFC000u - off) return -1;
    return ota_fread(off, buf, n);
}
static int bt_rf_get(uint8_t rec[68])
{
    if (!bt_rf_valid || !ble_vm_rf_ok(bt_rf)) return 0;
    pl_memcpy(rec, bt_rf, 68);
    return 1;
}
static void bt_rf_keep(const uint8_t rec[68])
{
    if (ble_vm_rf_ok(rec)) {
        pl_memcpy(bt_rf, rec, 68);
        bt_rf_valid = 1;
    }
}
static void bt_mac(uint8_t addr[6])          /* a random static address, new at every start */
{
    if (!bt_addr_valid) {
        uint32_t i, x = fm1_ticks() ^ fm1_ms * 2654435761u;
        for (i = 0; i < 68u; i++) x = (x ^ bt_rf[i]) * 16777619u;
        for (i = 0; i < 6u; i++) {
            x = x * 1103515245u + 12345u;
            bt_addr[i] = (uint8_t)(x >> 16);
        }
        bt_addr[0] |= 0xC0u;
        bt_addr[5] |= 0xC0u;
        bt_addr_valid = 1;
    }
    pl_memcpy(addr, bt_addr, 6);
}

static uint8_t bt_ok;                         /* bound: the build can do Bluetooth on this FM-1 */
static uint8_t bt_want, bt_started;

/* at power-on, before the audio starts: the stock trim (a flash scan), else recovery values; then bind (binding
 * never starts the radio) */
static void bt_bind(void)
{
    static const ble_platform_t platform = {
        bt_ms, bt_wdt, bt_reboot, bt_audio_stop, bt_irq_attach, bt_irq_mask, bt_irq_unmask, bt_irq_is_masked,
        bt_stack_window, bt_flash_read, bt_mac, bt_rf_get, bt_rf_keep
    };
    uint8_t buf[512], rec[68];                /* (at power-on: on the stack) */
    uint32_t off, i;
    int scanned = 1;
    if (!flash_ok) return;
    for (off = 0xE5000u; off < 0xFC000u; off += sizeof buf - 71u) {   /* overlapping windows: no record split */
        uint32_t n = 0xFC000u - off < sizeof buf ? 0xFC000u - off : sizeof buf;
        fm1_wdt_feed();
        if (bt_flash_read(off, buf, n)) { scanned = 0; break; }
        for (i = 0; i + 72u <= n; i++)
            if (ble_vm_rf_trim(buf + i, 72, rec)) bt_rf_keep(rec);
        if (n < sizeof buf) break;
    }
    if (scanned && !bt_rf_get(rec)) {        /* no stock trim left (another firmware's data on it): recovery values */
        ble_vm_rf_fallback(rec);
        bt_rf_keep(rec);
    }
    bt_mac(rec);
    bt_ok = (uint8_t)ble_configure(&platform);
}

/* the other FM-1: a BLE-MIDI device with one of these names (FM-OS "FM-OS FM-1", FOMAJAM "FOMAJAM 1A2B", another
 * PlayLoop FM's Bluetooth build does not advertise) */
static int bt_is_fm1(const char *n)
{
    static const char *const P[2] = {"FM-OS", "FOMAJAM"};
    int k, i;
    for (k = 0; k < 2; k++) {
        for (i = 0; P[k][i] && n[i] == P[k][i]; i++) ;
        if (!P[k][i]) return 1;
    }
    return 0;
}

/* ---- the main loop: the radio's slice, the link kept, clock in and out */
static void bt_service(void)
{
    uint32_t pkt, budget = BT_OUT_Q;
    ble_ui_slot_t sl;
    int up;
    if (!bt_ok) return;
    if (bt_want && !bt_started && fm1_ms > 2000u) {   /* (switched on, or on from the settings: once the audio runs) */
        ble_ui_role(0);                      /* the central (before the start: in force at once) */
        ble_user_start();
        bt_started = 1;
    }
    ble_service();
    if (!bt_started) return;
    up = ble_ui_slot(0, &sl) && sl.st == BLE_UI_LS_UP;
    {   /* no target, or the one we had gone for 30 s: the strongest FM-1 around (looked for continuously until then) */
        static const uint8_t Z[6];
        static uint32_t lost_at;
        int has = pl_memcmp(sl.addr, Z, 6) != 0;
        if (up || !has) lost_at = fm1_ms;
        if (!up && has && fm1_ms - lost_at > 30000u) { ble_ui_slot_target(0, Z, 0); has = 0; }
        if (!up && !has) {
            ble_ui_dev_t d;
            uint32_t i, n = ble_ui_devs();
            for (i = 0; i < n; i++)
                if (ble_ui_dev(i, &d) && d.midi && bt_is_fm1(d.name)) {
                    ble_ui_slot_target(0, d.addr, d.type);
                    lost_at = fm1_ms;
                    break;
                }
        }
        ble_ui_scan_want(up ? 0 : has ? 1 : 2);
    }
    {
        uint32_t f = irq_save();
        bt_out_on = (uint8_t)up;
        if (!up) bt_out_r = bt_out_w;
        irq_restore(f);
    }
    while (ble_midi_take(&pkt))              /* from the other FM-1: its clock (Sync BT IN); the rest is dropped */
        if ((pkt & 15u) == 0xFu) seq_clock_in((uint8_t)(pkt >> 8), eng_now());
    while (up && budget--) {
        int got;
        uint32_t f = irq_save();
        got = bt_out_r != bt_out_w;
        if (got) { pkt = bt_out_q[bt_out_r % BT_OUT_Q]; bt_out_r++; }
        irq_restore(f);
        if (!got) break;
        ble_midi_out_pkt(pkt);
    }
}

/* ---- the app's side (pl_ui.h) */
int plat_bt_avail(void) { return bt_ok; }
void plat_bt_enable(int on)
{
    if (!bt_ok || (on != 0) == bt_want) return;
    bt_want = (uint8_t)(on != 0);
    if (!bt_want && bt_started) {
        ble_user_stop();
        bt_started = 0;                      /* (on again: ble_user_start wants the links back) */
    }
}
int plat_bt_state(void)                      /* 0 off, 1 starting, 2 looking, 3 connecting, 4 connected, 5 failed */
{
    ble_ui_slot_t sl;
    if (!bt_ok || !bt_want) return 0;
    switch (ble_get_status()) {
    case BLE_STATUS_FAILED: return 5;
    case BLE_STATUS_OFF: case BLE_STATUS_STOPPING: return 0;
    default: break;
    }
    if (!ble_ui_slot(0, &sl)) return 1;
    if (sl.st == BLE_UI_LS_UP) return 4;
    if (sl.st != BLE_UI_LS_IDLE) return 3;
    return ble_started() ? 2 : 1;
}
const char *plat_bt_peer(void)
{
    static ble_ui_slot_t sl;
    if (!bt_ok || !ble_ui_slot(0, &sl) || sl.st != BLE_UI_LS_UP) return "";
    sl.name[23] = 0;
    return sl.name;
}
