# firmware/radio – the radio for the Link build (`tools/build.py --link`)

Copied unchanged, for PlayLoop FM's Ableton Link build. The normal build does not compile anything here.

| Here | From | Licence |
| --- | --- | --- |
| `link/link.c`, `link.h`, `link_own.c` | fm1-base `link/` | GPL-3.0-only |
| `wifi/*` | fm1-base `wifi/` | MPL-2.0 |
| `bt/ble/*` | fm1-base `bt/ble/` | MPL-2.0 |
| `device/radio.c`, `wifi_own.c`, `wifi_own_ap.c`, `wifi_own_tune.c`, `bt_own.c`, `bt_own_central.c`, `fm1_wifi_wlc.h`, `shim_lock.c`, `bt_own_stream.h`, `ble_peers_none.c` | fm1-base `device/` | MPL-2.0 |
| `device/plat_uid.h` | fm1-base `include/` | MPL-2.0 |
| `device/plat_radio.h` | fm1-base `include/plat.h`, its Wi-Fi and Link part (lines 341-557) | MPL-2.0 |
| `chip/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_rf_cal.h`, `fm1_rf_regs.h`, `fm1_wifi.h`, `ble_rf_tables_v15.h` | felucca-bsp `chip/` | as stated in each file's SPDX line |

- fm1-base: https://github.com/charlesvestal/fm1-base, commit `3039770` (2026-11-25), Charles Vestal and contributors
- felucca-bsp: https://github.com/hugelton/felucca-bsp, commit `fdd709f` (the bsp that fm1-base `3039770` uses)

Changed here (marked "PlayLoop FM" in the file): `device/wifi_own.c` (`OWN_UDP_MAX`, `OWN_TX_MAX` overridable) and
`device/wifi_own_tune.c` (`WT_FAST_W0` overridable), for the air test build (`tools/build.py --link --airtest`). With
nothing overridden they build exactly as fm1-base's.

Each file keeps its own SPDX line and copyright. MPL-2.0 files stay MPL-2.0 (the full text is in `LICENSES/`).
A firmware built with `link/` is GPL-3.0-only as a whole.

Credits: Henri David (the Link port in C and the Optimist Bluetooth / Wi-Fi stacks), Charles Vestal (fm1-base),
Leo Kuroshita / Hügelton Instruments (felucca-bsp). The Link protocol is Ableton's. Ableton Link is a
trademark of Ableton AG; this firmware is not made or endorsed by Ableton.

Later fm1-base fixes taken in (2026-12-20, their diffs applied unchanged to these files): `1c579ee` (the station's
DHCP keeps asking: wifi/wifi_ip.c, wifi_ip.h), `13c7b41` (the handshake's last message sent again when the AP asks:
device/wifi_own.c, wifi/wifi_ip.c, wifi/wifi_sta.c), `e635cda` (bt_own's diagnostic lines stop at their buffer's
end: device/bt_own.c, device/radio.c).
