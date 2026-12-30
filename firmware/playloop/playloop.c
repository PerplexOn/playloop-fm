/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM for the M-VAVE FM-1: the platform unit. The hardware layer is header-only
 * (felucca-bsp, MPL-2.0); the app (the app directory's .c files) is compiled as units of its own and linked with this.
 * Build options as Felucca's felucca.c. */
#ifndef PL_VERSION
#define PL_VERSION "2.8.1U"
#endif
#ifndef FELUCCA_ID
#define FELUCCA_ID "FM-1_970"   /* the package identity the installer sees (== the .fwsc marker): MODEL_NUMBER */
#endif
#define FELUCCA_FLASH 1              /* the flash driver: songs, user sounds, settings */
#define FELUCCA_OTA 1                /* the M-UPGRADE update entry: the installer can replace PlayLoop (back to Felucca or stock) */
#define FELUCCA_CDC 0                /* no serial console */
#ifndef FELUCCA_UAC
#define FELUCCA_UAC 1                /* USB audio in on the computer: record PlayLoop over the cable (44.1 kHz) */
#endif
#define FELUCCA_UAC_48K 0            /* (48 kHz needs Felucca's generated FIR: 44.1 only) */
#define FELUCCA_UAC_MIDI_LAST 1      /* audio control, audio streaming, MIDI last: as Felucca 1.8 and the stock
                                      * firmware (iOS shows no audio device with MIDI as interface 1; macOS 13-15
                                      * neither, Felucca #67). bcdDevice 3.90: a host learns the new layout afresh */
#define FELUCCA_USB_PRODUCT "PLAYLOOP FM"
#define FELUCCA_UAC_STEMS 1          /* SETUP > USB STEMS: 6 channels to the computer (K S H P, master L R) */
#define FELUCCA_UAC_RING_ATTR __attribute__((section(".pool"), aligned(4)))   /* (6 KB: in the pool) */
#define FELUCCA_MIDI_IN_MS_ATTR __attribute__((section(".pool"), aligned(4)))   /* (when each MIDI message came: the clock's) */
#define FELUCCA_USB_HOST 1           /* SETUP > USB GRID: the port hosts a Launchpad (as Tapform FM) */
#define FELUCCA_MIRROR 1             /* the screen on another device: rows as SysEx, behind the music (fm1_mirror.h) */
#define MRQ 2048u                    /* its ring, bytes (a power of two; two whole rows at worst) */
#define FM1_CRASH_CTX_N 1u
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define HALF_FRAMES 128u             /* I2S half buffer: 2.9 ms (usb.c sizes its audio ring by it) */

#include <stdint.h>
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_input.h"
#include "fm1_jack.h"
#include "fm1_timer.h"
#define FM1_AUDIO_HOLD 1             /* the sound opens half a second after the start (fm1_main.c) */
#include "fm1_audio.h"
#include "fm1_adc.h"
#include "fm1_batt.h"
#include "fm1_lcd_hw.h"
#if PLAYLOOP_LINK
#define FL_UID 1                     /* the flash's unique ID: the radio's address (fm1_radio.c) */
#endif
#include "fm1_flash.h"
#include "../bsp/chip/libc.c"
#define UH_BIG __attribute__((section(".pool"), aligned(4)))                        /* usb_host.c: the descriptor buffer (the CPU copies into it, no DMA) */
#include "../bsp/chip/usb.c"
#include "../bsp/chip/ota.c"
#include "fm1_trs.c"                         /* the 3.5 mm MIDI IN: the clock (Sync MIDI IN) */

#include "pl_platform.h"
#include "pl_ui.h"
#include "pl_gfx.h"
#include "pl_port.h"
#include "fm1_mirror.h"

extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _pool_start[], _pool_end[], _rt_start[], _rt_end[], _rt_load[];
#if PLAYLOOP_BLE
extern uint32_t _bt_lo[], _bt_hi[], _bt2_lo[], _bt2_hi[];   /* app_ble.ld */
#endif

#include "fm1_main.c"
