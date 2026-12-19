/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the radio of the Link build (PLAYLOOP_LINK=1, tools/build.py --link; fm1_main.c includes it).
 * fm1-base's own radio (firmware/radio, NOTICE.md: Bluetooth and Wi-Fi by Henri David from Optimist, the start and
 * the glue by Charles Vestal), on PlayLoop's platform: this file gives it what fm1-base's platform (device/unity.c,
 * include/plat.h) would, under the names it calls, and runs its part of the main loop.
 *
 * Step 1 of the Link build: the own Bluetooth stack's radio start (calibrated at every start, nothing stored), no
 * advertising (Bluetooth MIDI is not PlayLoop's here: the radio is up for the Wi-Fi that runs on it). */

/* ---- what the radio is built with (fm1-base's switches) */
#define FM1B_BLE 1
#define FM1B_BLE_OWN 1
#define FM1B_BLE_CENTRAL 0
#define FM1B_BLE_MIDI_TIME 0
#define FM1B_BT_AUDIO 0
#define SHIM_WIFI 0
#ifndef FM1B_WIFI
#define FM1B_WIFI 0
#endif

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
#include "plat_uid.h"

/* the store objects: in this step nothing is kept (the address comes from the flash's unique ID at every start, no
 * bond); OBJ_WIFI gets flash of its own with the Wi-Fi */
enum { OBJ_BLE = 1, OBJ_WIFI = 2 };
static int plat_store_load(uint32_t obj, void *dst, uint32_t max) { (void)obj, (void)dst, (void)max; return -1; }
static int plat_store_save(uint32_t obj, const void *src, uint32_t len) { (void)obj, (void)src, (void)len; return 0; }

static uint32_t plat_lock(void) { return irq_save(); }
static void plat_unlock(uint32_t f) { irq_restore(f); }

/* MIDI over Bluetooth is not PlayLoop's here: nothing counted */
static uint32_t plat_midi_count(int port, int out) { (void)port, (void)out; return 0; }
static uint32_t plat_midi_ago(int port, int out) { (void)port, (void)out; return 0xFFFFFFFFu; }

/* 16 bytes unique to this FM-1 (the flash part's factory ID), read once at boot (radio_boot) */
static uint8_t flash_uid[16];
static const uint8_t *plat_chip_uid(void) { return flash_ok ? flash_uid : 0; }

#include "radio.c"

/* ---- PlayLoop's side */
static void radio_boot(void)                      /* at boot, before the interrupts: the ID, the last run's note */
{
    if (flash_ok) {
        uint32_t f = irq_save();
        FL_FAR(fl_uid_ram)(flash_uid);
        irq_restore(f);
    }
    radio_boot_note();
}

static uint8_t radio_wanted = 1;                 /* (step 1: started at every boot, 1.5 s in) */
static void radio_service(void)                   /* the main loop's slice */
{
    if (radio_wanted && ble_state == BLE_OFF && !radio_last_bad && fm1_ms > 1500u) {
        ble_off = 1;                              /* up, not advertising */
        ble_start();
    }
    ble_poll();
}

/* the Bluetooth MIDI sockets PlayLoop's UI asks (none in this build) */
int plat_bt_avail(void) { return 0; }
void plat_bt_enable(int on) { (void)on; }
int plat_bt_state(void) { return 0; }
const char *plat_bt_peer(void) { return ""; }
