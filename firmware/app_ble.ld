/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* PlayLoop FM's Bluetooth build (tools/build.py --ble): app.ld's memory map with RAM and pool as they are (nothing
 * of PlayLoop's gives way), and Bluetooth's memory where app.ld leaves SRAM unused:
 *   - .ram_text grows by the radio calibration's RAM code (*.rf.text.cache.L2.rf_trim, .volatile_ram_code: during
 *     the ~500 ms trim the flash must not be read; build.py checks that it reaches nothing in XIP) and takes the BT
 *     libraries' initialised data (the LTO object's .data: copied from XIP with it at every start);
 *   - .bt_bss, behind it in RAMTEXT (whose last 8 KB app.ld keeps for RAM-run debugging, unused in a release): the BT
 *     libraries' and the BLE unit's zeroed data and the BT task stacks (_bt_lo .. _bt_hi, zeroed by fm1_cstart;
 *     the stack-limit window starts at _bt_lo);
 *   - .bt_heap, behind .noinit in NOINIT (which only the boot guard and the crash record use): the BT heap
 *     (_bt2_lo .. _bt2_hi, zeroed by fm1_cstart).
 * The libraries' code and constants in XIP, as Hortator / ORBIT / FM-OS place them (DEADACTIVE, dspaudio; after the
 * AC79 SDK's cpu/wl82/sdk_ld_sfc.c, Apache-2.0). */
MEMORY
{
    XIP    (rx)  : ORIGIN = 0x02000120, LENGTH = 0x8DFBC
    RAMTEXT (rwx): ORIGIN = 0x01C00000, LENGTH = 0x8000
    RAM    (rwx) : ORIGIN = 0x01C08000, LENGTH = 52K
    POOL   (rw)  : ORIGIN = 0x01C15000, LENGTH = 0x5F000
    NOINIT (rw)  : ORIGIN = 0x01C7C000, LENGTH = 0x3D50
}
SECTIONS
{
    .text : {
        KEEP(*(.text.crt0)) *(.text*) *(.rodata*)
        . = ALIGN(4);
        a2dp_source_media_codec_begin = .; KEEP(*(.a2dp_source_media_codec)) a2dp_source_media_codec_end = .;
        a2dp_sink_media_probe_begin = .; KEEP(*(.a2dp_sink_media_probe)) a2dp_sink_media_probe_end = .;
        a2dp_sink_media_codec_begin = .; KEEP(*(.a2dp_sink_media_codec)) a2dp_sink_media_codec_end = .;
        a2dp_event_handler_begin = .; KEEP(*(.a2dp_event_handler)) a2dp_event_handler_end = .;
        sdp_record_item_begin = .; KEEP(*(.sdp_record_item)) sdp_record_item_end = .;
        bt_sleep_begin = .; KEEP(*(.bt_sleep)) bt_sleep_end = .;
        tws_func_stub_begin = .; KEEP(*(.tws_func_stub)) tws_func_stub_end = .;
        tws_sync_channel_begin = .; KEEP(*(.tws_sync_channel)) tws_sync_channel_end = .;
        _sys_event_handler_begin = .; PROVIDE(sys_event_handler_begin = .); KEEP(*(.sys_event.*))
        _sys_event_handler_end = .; PROVIDE(sys_event_handler_end = .);
        lp_target_begin = .; KEEP(*(.lp_target)) lp_target_end = .;
        *(.[a-uw-z]*_code) *(.v[a-np-z]*_code) *(.*_const) *(.LOG_TAG_CONST)
        . = ALIGN(4); _etext = .;
    } > XIP
    .ram_text : { _rt_start = .; KEEP(*(.ram_text*))
                  *(.volatile_ram_code) *(*.rf.text.cache.L2.rf_trim) . = ALIGN(4);
                  _c1_start = .; KEEP(*(.c1_text*)) . = ALIGN(4); _c1_end = .;
                  *lto-llvm*(.data .data.* .sdata .sdata.* .*_data) . = ALIGN(4); _rt_end = .; } > RAMTEXT AT > XIP
    _rt_load = LOADADDR(.ram_text);
    .bt_bss (NOLOAD) : {
        . = ALIGN(8); _bt_lo = .;
        *lto-llvm*(.bss .bss.* .sbss .sbss.* COMMON) *ble.o(.bss .bss.* .sbss .sbss.* COMMON)
        *(.bd_base) *(.*_bulk) *(.*_bss) *(.btstack_pool) *(.bt_bss*) *(.bt_stacks*)
        acl_tx_pool = .; acl_tx_pool_end = .; acl_rx_pool = .; acl_rx_pool_end = .;
        tws_bulk_pool = .; tws_bulk_pool_end = .;
        . = ALIGN(4); _bt_hi = .;
    } > RAMTEXT
    .data : { . = ALIGN(4); _data_start = .; *(.data*) *(.sdata*) *(.*_data) . = ALIGN(4); _data_end = .; } > RAM AT > XIP
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : {
        _bss_start = .; *(.bss*) *(.sbss*) *(COMMON)
        . = ALIGN(4); _bss_end = .;
    } > RAM
    .pool (NOLOAD) : { _pool_start = .; *(.pool*) . = ALIGN(4); _pool_end = .; } > POOL
    .noinit (NOLOAD) : { *(.noinit*) } > NOINIT
    .bt_heap (NOLOAD) : { . = ALIGN(8); _bt2_lo = .; *(.bt_heap*) . = ALIGN(4); _bt2_hi = .; } > NOINIT
    _guard0 = 0x01C74000; _ustack_lo = 0x01C74100; _ustack_top = 0x01C7A000;
    _guard1 = 0x01C7A000; _sstack_lo = 0x01C7A100; _sstack_top = 0x01C7C000;
    /DISCARD/ : { *(.comment) *(.note*) *(.debug*) }
}
