/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * Copyright (C) 2026 Adrien Tibi (Recursive Field Instruments)
 * Ported from Melodee; source revisions and MPL permission: see NOTICE.
 * Modified 2026 by PerplexOn (FM-OS): MULTI mode, several devices at once (see below). */
/* USB MIDI host on USB0 (FELUCCA_USB_HOST), included by usb.c after the SIE helpers and ep1_take.
 *
 * The port is either the computer-facing device (usb.c) or, when usb_host_switch(1) is called, the host of a class
 * compliant USB-MIDI controller, alone or behind a hub. The initial state is always device mode, so
 * the update paths always work. Switching happens in the main loop (usb_host_task); usb.up is 0 while the port is a host.
 *
 *   main loop (usb_host_task)   waits for a device, resets the bus, and enumerates it with blocking EP0 transfers
 *                         (hub: powers the ports, resets those with something on them, and tries each device
 *                         until one has a USB-MIDI streaming interface). Failed direct probes wait for unplug;
 *                         idle hubs are polled for downstream connection changes. The ISR does nothing until uh.run.
 *   TIMER5 (uh_poll)      once uh.run is 1 the SIE is the ISR's alone: optional IN and OUT endpoints share host
 *                         EP1 in separate directions. IN is asked for a packet (ReqPkt), read when RxPktRdy, and its channel / clock events
 *                         go to the same ring as USB and TRS MIDI (source 1). A stall or a run of errors sets
 *                         uh.fault; the main loop then resets the bus and looks for a device again.
 *
 * Register sequences follow the AC79 SDK's USB0 host code (usb_h_sie_init, usb_h_chirp_and_reset, usb0_h_ep_read,
 * usb_ctlXfer): EP0 data moves through ep0buf / EP0_CNT as in the device driver, the target is FADDR (USB0 has no
 * per-endpoint function address), RXMAXP is 0xFF as everywhere in this firmware. Not driven: VBUS (the port
 * needs outside power, e.g. a powered hub), low-speed devices. OUT drains the existing MIDI output queue only
 * after the target ACKs; no SysEx/editor traffic is sent to attached devices.
 * Host OUT has SIE-model coverage; physical validation of this port is pending: see docs/USB_HOST.md.
 *
 * (FM-OS) MULTI mode, usb_host_multi(1) before the host starts: up to UH_NDEV devices, directly or behind one
 * hub, at the same time. USB0 has one function address (FADDR) for all endpoints, so the devices take turns:
 * each gets its own host endpoint (1..3, so its data toggles stay its own), and TIMER5 runs one transaction at a
 * time (uh_mpoll): set FADDR and INDEX, start an OUT (if its ring has data) or an IN, wait for the answer (ACK /
 * data / NAK limit / error), then the next device. IN and OUT are programmed as bulk with a NAK limit so an idle
 * device hands the bus on; a request still pending after a few ms is withdrawn (ReqPkt cleared, FIFO flushed),
 * the ring keeps the data. Roles by vendor: Novation (0x1235) is a grid (the first one reads midi_out_q, the
 * second uh_g2), anything else is a MIDI device (the first one reads uh_mn: notes and clock, usb_host_note_try).
 * The hub stays polled while devices run: the main loop holds TIMER5 at a turn boundary for each EP0 transfer.
 * Input sources: grid 1 -> 1, grid 2 -> 3, a MIDI device -> 4. The one-device path above is unchanged. */
#if FELUCCA_USB_HOST
#include "usb_host_desc.h"

enum { S_DEVCTL = 15, S_TXTYPE = 24, S_TXINTERVAL = 25, S_RXTYPE = 26, S_RXINTERVAL = 27 };
enum { UH_MSG_NONE, UH_MSG_ON, UH_MSG_OFF, UH_MSG_MIDI, UH_MSG_NOMIDI, UH_MSG_LOW, UH_MSG_LOST, UH_MSG_CHANGE };
#define UH_FIRST_ADDR 1u
#define UH_MAX_ERRORS 16u

static uint8_t uh_rx[64 + 4] __attribute__((aligned(4)));
static uint8_t uh_cfg[320];                                  /* a configuration, cut short if longer */
static struct {
    uint8_t want;                                       /* requested mode (main loop) */
    uint8_t on;                                         /* the port is a host */
    volatile uint8_t run;                               /* TIMER5 owns the active MIDI endpoints */
    volatile uint8_t fault;                             /* TIMER5 -> main loop: reset the bus and look again */
    uint8_t seen, next_addr, dev, tried;
    uint8_t hub_addr, hub_mps, hub_ports, hub_poll_port;
    uint8_t in_ep, out_mps, tx_count, tx_errors, line_idle;
    uint8_t msg;                                        /* one UH_MSG_* for the application */
    volatile uint8_t errors;
    uint32_t t_ms, retry_ms;
    uint32_t tx_ms, hub_poll_ms;
    volatile uint32_t pkts, events;
    uint32_t tried_ms;                                  /* (Awake) a failed direct probe: when, to try again */
    uint8_t fail_at;                                    /* (Awake) the probe step that failed, for the screen */
    int8_t fail_r;                                      /* (Awake) and its result: -1 no answer, -2 stall, -3 timeout */
    uint8_t retries;                                    /* (Awake) re-probes of a silent device since it attached */
    uint8_t multi, multi_want;                          /* (FM-OS) several devices at once (see above) */
    uint16_t vid, pid;                                  /* (multi) the probed device's vendor and product */
    volatile uint8_t hold;                              /* (multi) main loop -> TIMER5: start nothing, EP0 is mine */
    volatile uint8_t mbusy;                             /* (multi) TIMER5: 0 idle, 1 OUT, 2 IN, 3 IN withdrawn */
    uint8_t mslot;                                      /* (multi) the turn: device * 2 + (0 OUT, 1 IN) */
    volatile uint8_t mdead;                             /* (multi) TIMER5 -> main loop: a device failed (bit per slot) */
    uint32_t mt0;
} uh;

/* ---------------------------------------------- (multi) the devices --- */
#define UH_NDEV 3u
#define UH_NAKLIM 3u                                    /* bulk NAK limit: 2^(3-1) = 4 frames, then the next device */
#define UH_WITHDRAW_MS 6u                               /* a request still pending: withdraw it */
enum { UH_ROLE_MIDI, UH_ROLE_GRID };
typedef struct {
    volatile uint8_t alive;
    uint8_t addr, port, hep, role, gi;                  /* port 0: the root port; hep: host endpoint 1..3 */
    uint8_t in_ep, out_ep, out_mps;
    uint8_t tx_count, tx_errors, errors;
    uint32_t tx_first;                                  /* the first unanswered try of the data at the ring's head */
    uint16_t vid, pid;
} uh_dev_t;
static uh_dev_t ud[UH_NDEV];
static uint8_t ud_rx[UH_NDEV][64 + 4] __attribute__((aligned(4)));
static uint8_t ud_tx[UH_NDEV][64] __attribute__((aligned(4)));
typedef struct { uint32_t q[MQ]; volatile uint32_t r, w; } uh_ring_t;
static uh_ring_t uh_g2, uh_mn;                          /* the second grid's LEDs (main loop), notes and clock (audio ISR) */

static int uh_dev_grid(uint32_t g)                      /* the device index of grid g, -1 none */
{
    uint32_t k;
    for (k = 0; k < UH_NDEV; k++)
        if (ud[k].alive && ud[k].role == UH_ROLE_GRID && ud[k].gi == g) return (int)k;
    return -1;
}
static int uh_dev_midi(void)                            /* the MIDI device that gets the notes, -1 none */
{
    uint32_t k;
    for (k = 0; k < UH_NDEV; k++)
        if (ud[k].alive && ud[k].role == UH_ROLE_MIDI && ud[k].out_ep) return (int)k;
    return -1;
}
/* the ring a device reads: 0 midi_out_q, 1 uh_g2, 2 uh_mn, -1 none (only the first MIDI device gets notes) */
static int uh_dev_ring(uint32_t k)
{
    if (!ud[k].out_ep) return -1;
    if (ud[k].role == UH_ROLE_GRID) return ud[k].gi == 0 ? 0 : ud[k].gi == 1 ? 1 : -1;
    return uh_dev_midi() == (int)k ? 2 : -1;
}
static uint32_t uh_ring_len(int ring)
{
    return ring == 0 ? mo_w - mo_r : ring == 1 ? uh_g2.w - uh_g2.r : uh_mn.w - uh_mn.r;
}
static uint32_t uh_ring_at(int ring, uint32_t i)
{
    return ring == 0 ? midi_out_q[(mo_r + i) % MQ] : ring == 1 ? uh_g2.q[(uh_g2.r + i) % MQ] : uh_mn.q[(uh_mn.r + i) % MQ];
}
static void uh_ring_take(int ring, uint32_t n)
{
    RING_PUBLISH();
    if (ring == 0) mo_r += n;
    else if (ring == 1) uh_g2.r += n;
    else uh_mn.r += n;
}
static void uh_ring_drop(int ring)
{
    if (ring == 0) mo_r = mo_w;
    else if (ring == 1) uh_g2.r = uh_g2.w;
    else if (ring == 2) uh_mn.r = uh_mn.w;
}
static int uh_ring_try(uh_ring_t *q, uint32_t pkt)
{
    if (q->w - q->r >= MQ) return 0;
    q->q[q->w % MQ] = pkt;
    RING_PUBLISH();
    q->w++;
    return 1;
}

/* (multi, main loop before the host starts) several devices: takes effect when the host mode starts */
static void usb_host_multi(uint32_t on) { uh.multi_want = on != 0; }
/* notes and clock to the MIDI device (from the audio ISR, the only producer): 0 = none there, or full */
static int usb_host_note_try(uint32_t pkt) { return uh.multi && uh.run && uh_dev_midi() >= 0 ? uh_ring_try(&uh_mn, pkt) : 0; }
/* the second grid's messages (main loop): 0 = no second grid, or full */
static int usb_host_grid2_try(uint32_t pkt) { int k = uh.multi && uh.run ? uh_dev_grid(1) : -1; return k >= 0 && ud[k].out_ep ? uh_ring_try(&uh_g2, pkt) : 0; }
static uint32_t usb_host_grid2_room(void) { int k = uh.multi && uh.run ? uh_dev_grid(1) : -1; return k >= 0 && ud[k].out_ep ? MQ - (uh_g2.w - uh_g2.r) : 0u; }
/* what is there: grids (with output) and MIDI devices */
static void usb_host_count(uint32_t *grids, uint32_t *midis)
{
    uint32_t k;
    *grids = *midis = 0;
    if (!uh.multi) { *grids = uh.run ? 1u : 0u; return; }
    for (k = 0; k < UH_NDEV; k++)
        if (ud[k].alive) { if (ud[k].role == UH_ROLE_GRID) (*grids)++; else (*midis)++; }
}

/* Main-loop request only. usb_host_task performs the actual mode transition. */
static void usb_host_switch(uint32_t on) { if (!usb.detached) uh.want = on != 0; }
static uint32_t usb_host_active(void) { return uh.on; }
static uint32_t usb_host_connected(void) { return uh.multi ? uh_dev_grid(0) >= 0 : uh.run; }   /* (multi: a grid) */
static uint32_t usb_host_message(void)
{
    uint32_t msg = uh.msg;
    uh.msg = UH_MSG_NONE;
    return msg;
}

/* ------------------------------------------------ main loop: control --- */
static void uh_wait(uint32_t ms)                        /* main loop only */
{
    uint32_t t = fm1_ms;
    while (fm1_ms - t < ms)
        fm1_wdt_feed();
}

/* CSR0 (host) until want_set bits are all set and want_clr are all clear: >= 0 the CSR0, < 0 a stall / error / timeout */
static int uh_csr0(uint32_t want_set, uint32_t want_clr)
{
    uint32_t t = fm1_ms, v;
    for (;;) {
        v = sie_rd(S_CSR0);
        if (v & 0x04u) {                                /* RxStall */
            sie_wr(S_CSR0, 0);
            return -2;
        }
        if (v & 0x10u) {                                /* Error: no answer */
            sie_wr(S_CSR0, 0);
            return -1;
        }
        if ((v & want_set) == want_set && !(v & want_clr))
            return (int)v;
        if (fm1_ms - t > 500u)
            return -3;
        fm1_wdt_feed();
    }
}

/* One control transfer to `addr`: SETUP, the IN data stage if any, the status stage. Bytes read, or < 0.
 * Only requests without an OUT data stage (every one used here). */
static int uh_ctl(uint8_t addr, uint8_t rt, uint8_t rq, uint16_t val, uint16_t idx, uint16_t len, uint8_t *out,
                  uint8_t mps)
{
    uint32_t got = 0, n, i;
    int r;
    sie_wr(S_FADDR, addr);
    sie_wr(S_INDEX, 0);
    ep0buf[0] = rt;
    ep0buf[1] = rq;
    ep0buf[2] = (uint8_t)val;
    ep0buf[3] = (uint8_t)(val >> 8);
    ep0buf[4] = (uint8_t)idx;
    ep0buf[5] = (uint8_t)(idx >> 8);
    ep0buf[6] = (uint8_t)len;
    ep0buf[7] = (uint8_t)(len >> 8);
    fm1_usb_ep0_send(ep0buf, 8);
    sie_wr(S_CSR0, 0x0Au);                              /* SetupPkt | TxPktRdy */
    r = uh_csr0(0, 0x02u);
    if (r < 0)
        return r;
    if (len && (rt & 0x80u)) {
        while (got < len) {
            sie_wr(S_CSR0, 0x20u);                      /* ReqPkt */
            r = uh_csr0(0x01u, 0);
            if (r < 0)
                return r;
            n = sie_rd(S_COUNT0);
            if (n > 64u)
                n = 64u;
            fm1_usb_rx_sync();
            for (i = 0; i < n && got + i < len; i++)
                out[got + i] = ep0buf[i];
            sie_wr(S_CSR0, 0);                          /* RxPktRdy done */
            got += n;
            if (n < mps)
                break;
        }
        if (got > len)
            got = len;
        sie_wr(S_CSR0, 0x42u);                          /* status: StatusPkt | TxPktRdy (zero-length OUT) */
        r = uh_csr0(0, 0x02u);
    } else {
        sie_wr(S_CSR0, 0x60u);                          /* status: StatusPkt | ReqPkt (zero-length IN) */
        r = uh_csr0(0x01u, 0);
        if (r >= 0)
            sie_wr(S_CSR0, 0);
    }
    return r < 0 ? r : (int)got;
}

/* ---------------------------------------------------- enumeration --- */
static int uh_hub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval, uh_midi_t *m);
static int uh_mhub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval);

/* The device at address 0 (just reset): give it an address, read its configuration, and if it has a USB-MIDI
 * streaming interface select it. 1 = found, 0 = no (including a hub below depth 0 and a device that fails). */
static int uh_probe(uint8_t depth, uh_midi_t *m)
{
    uint8_t d8[8], mps, cls, addr = uh.next_addr++;
    uint32_t total;
    int r;
    r = uh_ctl(0, 0x80, 6, 0x0100, 0, 8, d8, 8);        /* GET_DESCRIPTOR(device), first 8 bytes */
    if (r < 8) { uh.fail_at = 1; uh.fail_r = (int8_t)r; return 0; }
    mps = d8[7] == 16u || d8[7] == 32u || d8[7] == 64u ? d8[7] : 8u;
    cls = d8[4];
    if ((r = uh_ctl(0, 0x00, 5, addr, 0, 0, 0, mps)) < 0) { uh.fail_at = 2; uh.fail_r = (int8_t)r; return 0; }   /* SET_ADDRESS */
    uh_wait(10);                                        /* the device settles to its new address */
    uh.vid = uh.pid = 0;
    if (uh.multi && cls != 9u) {                        /* (multi) the vendor decides the role */
        uint8_t d18[18];
        if (uh_ctl(addr, 0x80, 6, 0x0100, 0, 18, d18, mps) >= 12) {
            uh.vid = (uint16_t)(d18[8] | d18[9] << 8);
            uh.pid = (uint16_t)(d18[10] | d18[11] << 8);
        }
    }
    r = uh_ctl(addr, 0x80, 6, 0x0200, 0, 9, uh_cfg, mps);
    if (r < 9) { uh.fail_at = 3; uh.fail_r = (int8_t)r; return 0; }
    total = (uint32_t)(uh_cfg[2] | uh_cfg[3] << 8);
    if (total > sizeof uh_cfg)
        total = sizeof uh_cfg;
    if (total > 9u) {
        r = uh_ctl(addr, 0x80, 6, 0x0200, 0, (uint16_t)total, uh_cfg, mps);
        if (r < 9) { uh.fail_at = 4; uh.fail_r = (int8_t)r; return 0; }
        total = (uint32_t)r;
    }
    if (cls == 9u)                                      /* a hub */
        return depth == 0u ? (uh.multi ? uh_mhub_probe(addr, mps, uh_cfg[5]) : uh_hub_probe(addr, mps, uh_cfg[5], m)) : 0;
    if (!uh_parse_midi(uh_cfg, total, m)) { uh.fail_at = 5; uh.fail_r = (int8_t)(total > 127u ? 127 : total); return 0; }
    if ((r = uh_ctl(addr, 0x00, 9, m->cfg, 0, 0, 0, mps)) < 0) { uh.fail_at = 6; uh.fail_r = (int8_t)r; return 0; }   /* SET_CONFIGURATION */
    if (m->alt && (r = uh_ctl(addr, 0x01, 11, m->alt, m->iface, 0, 0, mps)) < 0) { uh.fail_at = 7; uh.fail_r = (int8_t)r; return 0; }   /* SET_INTERFACE */
    uh.dev = addr;
    return 1;
}

/* Probe only this downstream port; keep the hub and the other devices configured. Each port reuses its
 * address on reconnect, so repeated hot-plugs cannot exhaust the USB address space. */
static int uh_hub_port_probe(uint8_t p, uint32_t st, uh_midi_t *m)
{
    uint8_t b[4], addr = uh.hub_addr, mps = uh.hub_mps;
    uint32_t t;
    if (!(st & 0x0001u) || (st & 0x0200u))              /* nothing there, or low speed */
        return 0;
    if (uh_ctl(addr, 0x23, 3, 4, p, 0, 0, mps) < 0)    /* SET_FEATURE(PORT_RESET) */
        return 0;
    t = fm1_ms;
    for (;;) {
        if (uh_ctl(addr, 0xA3, 0, 0, p, 4, b, mps) >= 4 && (b[2] & 0x10u))   /* C_PORT_RESET */
            break;
        if (fm1_ms - t > 500u)
            return 0;
        uh_wait(10);
    }
    uh_ctl(addr, 0x23, 1, 20, p, 0, 0, mps);            /* CLEAR_FEATURE(C_PORT_RESET) */
    if (uh_ctl(addr, 0xA3, 0, 0, p, 4, b, mps) < 4 || !(b[0] & 0x02u))   /* enabled? */
        return 0;
    uh_wait(20);                                        /* reset recovery */
    uh.next_addr = (uint8_t)(UH_FIRST_ADDR + p);
    return uh_probe(1, m);
}

/* Read and acknowledge connection changes, including disconnects and unsupported devices. An unresponsive
 * hub is left alone until root unplug/replug, rather than repeating a blocking control timeout forever. */
static int uh_hub_status(uint8_t p, uint8_t *b)
{
    if (uh_ctl(uh.hub_addr, 0xA3, 0, 0, p, 4, b, uh.hub_mps) < 4 ||
        ((b[2] & 1u) && uh_ctl(uh.hub_addr, 0x23, 1, 16, p, 0, 0, uh.hub_mps) < 0)) {
        uh.hub_addr = 0;
        return 0;
    }
    return 1;
}

/* Configure and power the root hub once. After the initial scan, idle polling uses connection-change bits. */
static int uh_hub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval, uh_midi_t *m)
{
    uint8_t b[16], ports, p;                            /* (the hub descriptor is 9 bytes with <= 7 ports) */
    uint32_t good;
    if (uh_ctl(addr, 0x00, 9, cfgval, 0, 0, 0, mps) < 0)
        return 0;
    if (uh_ctl(addr, 0xA0, 6, 0x2900, 0, 9, b, mps) < 7)   /* hub descriptor */
        return 0;
    ports = b[2] > 7u ? 7u : b[2];
    good = (uint32_t)b[5] * 2u;                         /* bPwrOn2PwrGood, in 2 ms */
    for (p = 1; p <= ports; p++)
        uh_ctl(addr, 0x23, 3, 8, p, 0, 0, mps);         /* SET_FEATURE(PORT_POWER) */
    uh_wait((good < 100u ? 100u : good) + 100u);        /* power good, then the devices announce themselves */
    uh.hub_addr = addr;
    uh.hub_mps = mps;
    uh.hub_ports = ports;
    uh.hub_poll_port = 1;
    uh.hub_poll_ms = fm1_ms;
    for (p = 1; p <= ports; p++) {
        if (!uh_hub_status(p, b))
            return 0;
        if (uh_hub_port_probe(p, (uint32_t)(b[0] | b[1] << 8), m))
            return 1;
    }
    return 0;
}

/* ------------------------------------- (multi) devices: main loop --- */
static void uh_fail(void);
static uint8_t uh_pfail[8];                             /* per hub port: failed probes (0xFF: not MIDI, never again) */
static uint32_t uh_pfail_ms[8];

/* TIMER5 starts nothing more and finishes what it started: EP0 is the main loop's. 0 = it did not finish in time. */
static int uh_mhold(void)
{
    uint32_t t = fm1_ms;
    uh.hold = 1;
    RING_PUBLISH();
    while (uh.mbusy) {
        if (fm1_ms - t > 50u) { uh.hold = 0; return 0; }
        fm1_wdt_feed();
    }
    return 1;
}
static void uh_mfree(void) { RING_PUBLISH(); uh.hold = 0; }

/* a device's own host endpoint (1..3): bulk both ways with a NAK limit, its data toggles cleared */
static void uh_mstart_ep(uint32_t k)
{
    const uh_dev_t *d = &ud[k];
    sie_wr(S_FADDR, d->addr);
    sie_wr(S_INDEX, d->hep);
    if (d->in_ep) {
        fm1_usb_ep_rxbuf(d->hep, ud_rx[k]);
        sie_wr(S_RXMAXP, 0xFF);
        sie_wr(S_RXCSR1, 0x90);                         /* clear data toggle, flush */
        sie_wr(S_RXCSR2, 0);
        sie_wr(S_RXTYPE, (uint32_t)(2u << 4 | d->in_ep));   /* bulk also for an interrupt endpoint: the NAK limit applies */
        sie_wr(S_RXINTERVAL, UH_NAKLIM);
    }
    if (d->out_ep) {
        fm1_usb_ep_txbuf(d->hep, ud_tx[k]);
        sie_wr(S_TXMAXP, 0xFF);
        sie_wr(S_TXCSR1, 0x48);                         /* ClrDataTog | FlushFIFO */
        sie_wr(S_TXCSR2, 0x20);
        sie_wr(S_TXTYPE, (uint32_t)(2u << 4 | d->out_ep));
        sie_wr(S_TXINTERVAL, UH_NAKLIM);
    }
    fm1_usb_ep_enable(1u << d->hep);
}

/* the device just probed (uh.dev, uh.vid) joins: 1 = added */
static int uh_madd(uint8_t port, const uh_midi_t *m)
{
    uint32_t k, g;
    uh_dev_t *d;
    for (k = 0; k < UH_NDEV && ud[k].alive; k++) {}
    if (k == UH_NDEV) return 0;
    d = &ud[k];
    *d = (uh_dev_t){0};
    d->addr = uh.dev;
    d->port = port;
    d->hep = (uint8_t)(k + 1u);
    d->vid = uh.vid;
    d->pid = uh.pid;
    d->role = uh.vid == 0x1235u ? UH_ROLE_GRID : UH_ROLE_MIDI;   /* Novation: a Launchpad */
    for (g = 0; d->role == UH_ROLE_GRID && uh_dev_grid(g) >= 0; g++) {}
    d->gi = (uint8_t)g;
    d->in_ep = m->in_ep;
    d->out_ep = m->out_ep;
    d->out_mps = (uint8_t)(m->out_mps > 64u ? 64u : m->out_mps);
    if (d->role == UH_ROLE_MIDI) d->in_ep = 0;          /* (nobody listens to a MIDI device yet: its turn stays free) */
    uh_mstart_ep(k);
    if (port < 8u) uh_pfail[port] = 0;
    midi_links++;
    RING_PUBLISH();
    d->alive = 1;
    return 1;
}

/* (main loop, TIMER5 held) a device leaves: its ring is emptied, the app releases what it held */
static void uh_mremove(uint32_t k)
{
    int ring = uh_dev_ring(k);
    ud[k].alive = 0;
    if (ring >= 0) uh_ring_drop(ring);
    RING_PUBLISH();
    midi_usb_lost = 1;
}

static int uh_mport_dev(uint8_t p)
{
    uint32_t k;
    for (k = 0; k < UH_NDEV; k++)
        if (ud[k].alive && ud[k].port == p) return (int)k;
    return -1;
}

/* probe what sits on hub port p and add it; a failure is noted for a retry (unless it is not MIDI) */
static int uh_mport_try(uint8_t p, uint32_t st)
{
    uh_midi_t m;
    uh.fail_at = 0;
    if (uh_hub_port_probe(p, st, &m) && uh_madd(p, &m)) return 1;
    if (p < 8u) {
        uh_pfail[p] = uh.fail_at == 5u ? 0xFFu : (uint8_t)(uh_pfail[p] + 1u);
        uh_pfail_ms[p] = fm1_ms;
    }
    return 0;
}

/* the root hub: configure, power, then every port (port order = grid order: the lower port is grid 1) */
static int uh_mhub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval)
{
    uint8_t b[16], ports, p;
    uint32_t good;
    if (uh_ctl(addr, 0x00, 9, cfgval, 0, 0, 0, mps) < 0)
        return 0;
    if (uh_ctl(addr, 0xA0, 6, 0x2900, 0, 9, b, mps) < 7)
        return 0;
    ports = b[2] > 7u ? 7u : b[2];
    good = (uint32_t)b[5] * 2u;
    for (p = 1; p <= ports; p++)
        uh_ctl(addr, 0x23, 3, 8, p, 0, 0, mps);
    uh_wait((good < 100u ? 100u : good) + 100u);
    uh.hub_addr = addr;
    uh.hub_mps = mps;
    uh.hub_ports = ports;
    uh.hub_poll_port = 1;
    uh.hub_poll_ms = fm1_ms;
    for (p = 1; p <= ports; p++) {
        uh_pfail[p] = 0;
        if (!uh_hub_status(p, b))
            return 0;
        if ((b[0] & 1u) && !(b[1] & 2u))
            (void)uh_mport_try(p, (uint32_t)(b[0] | b[1] << 8));
    }
    return 1;
}

static uint32_t uh_malive(void)
{
    uint32_t k, n = 0;
    for (k = 0; k < UH_NDEV; k++) n += ud[k].alive;
    return n;
}

/* a device (or a hub) is on the line: reset the bus, take what is there */
static void uh_mconnect(void)
{
    uh_midi_t m;
    if (sie_rd(S_DEVCTL) & 0x20u) {
        if (!uh.tried) uh.msg = UH_MSG_LOW;
        uh.tried = 1;
        return;
    }
    sie_wr(S_POWER, 0x08u);
    uh_wait(30);
    sie_wr(S_POWER, 0);
    uh_wait(30);
    uh.next_addr = UH_FIRST_ADDR;
    uh.fail_at = 0;
    uh.hub_addr = 0;
    if (uh_probe(0, &m) && !uh.hub_addr) (void)uh_madd(0, &m);
    if (uh.hub_addr || uh_malive()) {
        uh.errors = 0;
        uh.fault = 0;
        uh.mbusy = 0;
        uh.mdead = 0;
        RING_PUBLISH();
        uh.run = 1;                                     /* TIMER5 takes turns (and watches the line) */
        uh.msg = uh_malive() ? UH_MSG_CHANGE : UH_MSG_NOMIDI;
        uh.tried = 0;
    } else {
        if (!uh.tried) uh.msg = UH_MSG_NOMIDI;
        uh.tried = 1;
        uh.tried_ms = fm1_ms;
    }
}

static void uh_mtask(uint32_t now)
{
    uint8_t b[4], p;
    uint32_t k;
    if (uh.mdead) {                                     /* TIMER5 gave up on a device */
        if (!uh_mhold()) return;
        for (k = 0; k < UH_NDEV; k++)
            if (uh.mdead & (1u << k)) {
                uh_mremove(k);
                if (ud[k].port < 8u) { uh_pfail[ud[k].port] = 1; uh_pfail_ms[ud[k].port] = now; }
            }
        uh.mdead = 0;
        uh_mfree();
        uh.msg = UH_MSG_CHANGE;
        if (!uh.hub_addr && !uh_malive()) uh_fail();    /* the only device, directly: start over as the one-device path does */
        return;
    }
    if ((int32_t)(now - uh.t_ms) < 20 || (int32_t)(now - uh.retry_ms) < 0)
        return;
    uh.t_ms = now;
    if (!uh.run) {
        if (!fm1_usb_line()) {
            uh.seen = 0;
            if (uh.line_idle < 5u) uh.line_idle++;
            if (uh.line_idle >= 5u) { uh.tried = 0; uh.retries = 0; uh.hub_addr = 0; }
            return;
        }
        uh.line_idle = 0;
        if (uh.tried && uh.fail_at != 5u && uh.retries < 5u && (uint32_t)(now - uh.tried_ms) >= 2000u) {
            uh.tried = 0;                               /* a device still starting (a Launchpad's intro): ask again */
            uh.retries++;
        }
        if (uh.tried) return;
        if (uh.seen < 5u) { uh.seen++; return; }
        uh.seen = 0;
        uh_mconnect();
        return;
    }
    if (!uh.hub_addr || !uh.hub_ports || (uint32_t)(now - uh.hub_poll_ms) < 100u)
        return;
    uh.hub_poll_ms = now;
    p = uh.hub_poll_port;
    uh.hub_poll_port = p == uh.hub_ports ? 1u : (uint8_t)(p + 1u);
    if (!uh_mhold()) return;
    if (uh_hub_status(p, b)) {
        int at = uh_mport_dev(p);
        uint32_t conn = (b[0] & 1u) && !(b[1] & 2u);
        if (b[2] & 1u) {                                /* a change: whatever was there is gone */
            if (at >= 0) { uh_mremove((uint32_t)at); uh.msg = UH_MSG_CHANGE; at = -1; }
            uh_pfail[p] = 0;
            if (conn) {
                uh_wait(100);                           /* a new device settles before its port reset */
                if (uh_hub_status(p, b) && uh_mport_try(p, (uint32_t)(b[0] | b[1] << 8))) uh.msg = UH_MSG_CHANGE;
                else if (!uh.msg) uh.msg = UH_MSG_NOMIDI;
            }
        } else if (conn && at < 0 && uh_pfail[p] && uh_pfail[p] < 6u && now - uh_pfail_ms[p] >= 2000u) {
            if (uh_mport_try(p, (uint32_t)(b[0] | b[1] << 8))) uh.msg = UH_MSG_CHANGE;   /* it was still starting */
        }
    }
    uh_mfree();
}

/* Host EP1 has independent RX/TX DMA slots. Both target endpoints belong to this device and alternate setting. */
static void uh_start_ep(const uh_midi_t *m)
{
    sie_wr(S_FADDR, uh.dev);
    sie_wr(S_INDEX, 1);
    uh.in_ep = m->in_ep;
    uh.out_mps = (uint8_t)m->out_mps;
    uh.tx_count = uh.tx_errors = 0;
    uh.line_idle = 0;
    if (m->in_ep) {
        fm1_usb_ep_rxbuf(1, uh_rx);
        sie_wr(S_RXMAXP, 0xFF);
        sie_wr(S_RXCSR1, 0x90);                         /* clear data toggle, flush */
        sie_wr(S_RXCSR2, 0);
        sie_wr(S_RXTYPE, (uint32_t)(m->in_type << 4 | m->in_ep));
        sie_wr(S_RXINTERVAL, m->in_type == 3u ? m->in_interval : 0u);
        sie_wr(S_RXCSR1, 0x20u);                        /* ReqPkt */
    }
    if (m->out_ep) {
        fm1_usb_ep_txbuf(1, ep1tx);
        sie_wr(S_TXMAXP, 0xFF);                         /* AC79 USB0's DMA maximum, as in the device driver */
        sie_wr(S_TXCSR1, 0x48);                         /* ClrDataTog | FlushFIFO, only at endpoint start */
        sie_wr(S_TXCSR2, 0x20);                         /* MODE: TX half of a bidirectional endpoint */
        sie_wr(S_TXTYPE, (uint32_t)(m->out_type << 4 | m->out_ep));
        sie_wr(S_TXINTERVAL, m->out_type == 3u ? m->out_interval : 0u);
    }
    fm1_usb_ep_enable(1u << 1);
    uh.errors = 0;
    uh.fault = 0;
    midi_links++;
    RING_PUBLISH();
    uh.run = 1;
}

/* Stop admitting output before discarding queued notes. The app consumes midi_usb_lost to release USB
 * input owners and arrange output cleanup, including a packet with an uncertain ACK. */
static void uh_session_end(void)
{
    uh.run = 0;
    uh.out_mps = 0;
    uh.tx_count = 0;
    mo_r = mo_w;
    {                                                   /* (multi) every device and ring */
        uint32_t k;
        for (k = 0; k < UH_NDEV; k++) ud[k].alive = 0;
        uh_g2.r = uh_g2.w;
        uh_mn.r = uh_mn.w;
        uh.mbusy = 0;
        uh.mdead = 0;
        uh.hold = 0;
    }
    RING_PUBLISH();
    midi_usb_lost = 1;
}

/* the controller's port as a host with nothing attached yet */
static void uh_host_up(void)
{
    usb.timeouts = 0;
    fm1_usb_reset();
    uh_wait(25);
    fm1_usb_host_attach(ep0buf);
    uh_wait(25);
    sie_wr(S_INTRUSBE, 0);
    sie_wr(S_INTRTX1E, 0);
    sie_wr(S_INTRTX2E, 0);
    sie_wr(S_INTRRX1E, 0);
    sie_wr(S_INTRRX2E, 0);
    fm1_usb_ep_enable(0x1Fu);
    sie_wr(S_FADDR, 0);
    sie_wr(S_DEVCTL, 0x03u);                            /* session + host request */
    uh.seen = 0;
    uh.line_idle = 0;
    uh.hub_addr = 0;
    uh.multi = uh.multi_want;                           /* (multi) chosen when the host starts */
}

/* a device is on the line: reset the bus and find the MIDI endpoint */
static void uh_connect(void)
{
    uh_midi_t m;
    if (sie_rd(S_DEVCTL) & 0x20u) {                     /* low speed (FSDev is bit 6, LSDev bit 5) */
        if (!uh.tried)
            uh.msg = UH_MSG_LOW;                        /* said once per attach, as NO MIDI is */
        uh.tried = 1;
        return;
    }
    sie_wr(S_POWER, 0x08u);                             /* bus reset */
    uh_wait(30);
    sie_wr(S_POWER, 0);
    uh_wait(30);
    uh.next_addr = UH_FIRST_ADDR;
    uh.fail_at = 0;
    if (uh_probe(0, &m)) {
        uh_start_ep(&m);
        uh.msg = UH_MSG_MIDI;
        uh.tried = 0;
    } else {
        if (!uh.tried)
            uh.msg = UH_MSG_NOMIDI;                     /* said once per attach */
        uh.tried = 1;
        uh.tried_ms = fm1_ms;                           /* (Awake: tried again in 2 s, see usb_host_task) */
    }
}

/* Main loop. usb_host_switch requests the mode; this finds and keeps a controller. */
static void usb_host_task(uint32_t now)
{
    if (usb.detached)
        return;
    if (uh.want != uh.on) {
        usb.up = 0;                                     /* TIMER5 leaves the SIE to this context */
        RING_PUBLISH();
        usb.config = 0;
        usb.suspended = 0;
        uh_session_end();
        uh.fault = 0;
        uh.tried = 0;
        if (uh.want) {
#if FELUCCA_UAC
            uac_stream(0);
#endif
#if FELUCCA_UAC_OUT
            uo_stream(0);
#endif
#if FELUCCA_CDC
            cdc.dtr = cdc.e0_rx = cdc.rx_pend = 0;
#endif
#if FELUCCA_OTA
            so_r = so_w;
            sx_collect = sx_ready = sx_busy = 0;
#endif
#if FELUCCA_MIRROR
            mr_r = mr_w;
            tx_mid = 0;
#endif
            usb.sx_on = 0;
            fm1_usb_off();
            uh.on = 1;
            RING_PUBLISH();
            uh_host_up();
            uh.retry_ms = now;
            uh.msg = UH_MSG_ON;
        } else {
            uh.on = 0;
            RING_PUBLISH();
            fm1_usb_off();
            usb_retry_ms = now - 1000u;                 /* usb_retry makes the port a device again at once */
            uh.msg = UH_MSG_OFF;
        }
        return;
    }
    if (!uh.on)
        return;
    if (uh.fault) {                                     /* stall, or the controller stopped answering (TIMER5 cleared run) */
        uh_session_end();
        uh.fault = 0;
        uh_host_up();
        uh.retry_ms = now + 500u;
        uh.msg = UH_MSG_LOST;
        return;
    }
    if (uh.multi) {
        uh_mtask(now);
        return;
    }
    if (uh.run)
        return;
    if ((int32_t)(now - uh.t_ms) < 20 || (int32_t)(now - uh.retry_ms) < 0)
        return;
    uh.t_ms = now;
    if (!fm1_usb_line()) {
        uh.seen = 0;
        if (uh.line_idle < 5u) uh.line_idle++;
        if (uh.line_idle >= 5u) {                       /* debounce root disconnect while idle too */
            uh.tried = 0;
            uh.retries = 0;
            uh.hub_addr = 0;
        }
        return;
    }
    uh.line_idle = 0;
    /* (Awake) a device that did not answer while it was still starting (a Launchpad powered up together with
     * the line plays its intro first): probe it again every 2 s instead of waiting for a replug */
    if (uh.tried && !uh.hub_addr && uh.fail_at != 5u && uh.retries < 5u && (uint32_t)(now - uh.tried_ms) >= 2000u) {
        uh.tried = 0;                                   /* (a device without MIDI is not asked again: as before) */
        uh.retries++;
    }
    if (uh.tried) {
        if (uh.hub_addr && uh.hub_ports && (uint32_t)(now - uh.hub_poll_ms) >= 100u) {
            uint8_t b[4], p = uh.hub_poll_port;
            uh_midi_t m;
            uh.hub_poll_ms = now;
            uh.hub_poll_port = p == uh.hub_ports ? 1u : (uint8_t)(p + 1u);
            if (uh_hub_status(p, b) && (b[2] & 1u) && (b[0] & 1u) && !(b[1] & 2u)) {
                uh_wait(100);                          /* newly attached device settles before port reset */
                if (uh_hub_status(p, b) && uh_hub_port_probe(p, (uint32_t)(b[0] | b[1] << 8), &m)) {
                    uh_start_ep(&m);
                    uh.msg = UH_MSG_MIDI;
                    uh.tried = 0;
                }
            }
        }
        return;                                        /* direct failures wait for root unplug/replug */
    }
    if (uh.seen < 5u) {                                 /* 100 ms of a steady line before the bus reset */
        uh.seen++;
        return;
    }
    uh.seen = 0;
    uh_connect();
}

/* ------------------------------------------------------ TIMER5 ISR --- */
static void uh_fail(void)
{
    uh.run = 0;
    uh.mbusy = 0;
    uh.fault = 1;
}

/* Retain ring slots and the DMA buffer until ACK. A NAK or transient error retries the same data toggle;
 * a stall, repeated errors or 500 ms without completion hands recovery to the main loop. Never wait here. */
static void uh_tx_poll(void)
{
    uint32_t csr = sie_rd(S_TXCSR1), n = 0;
    if (uh.tx_count) {
        if ((csr & 0x20u) || fm1_ms - uh.tx_ms >= 500u) {
            uh_fail();
            return;
        }
        if (csr & 0x84u) {                              /* Error / NAK timeout */
            if ((csr & 4u) && ++uh.tx_errors >= UH_MAX_ERRORS) {
                uh_fail();
                return;
            }
            sie_wr(S_TXCSR1, 0x01u);                    /* retry retained FIFO, preserving data toggle */
            return;
        }
        if (csr & 0x03u) return;                        /* TxPktRdy / FIFONotEmpty: no ACK yet */
        RING_PUBLISH();
        mo_r += uh.tx_count;
        uh.tx_count = uh.tx_errors = 0;
    }
    while (mo_r + n / 4u != mo_w && n + 4u <= uh.out_mps) {
        uint32_t p = midi_out_q[(mo_r + n / 4u) % MQ];
        ep1tx[n] = (uint8_t)p;
        ep1tx[n + 1] = (uint8_t)(p >> 8);
        ep1tx[n + 2] = (uint8_t)(p >> 16);
        ep1tx[n + 3] = (uint8_t)(p >> 24);
        n += 4u;
    }
    if (!n) return;
    uh.tx_count = (uint8_t)(n / 4u);
    uh.tx_ms = fm1_ms;
    fm1_usb_ep_send(1, ep1tx, n);
    sie_wr(S_TXCSR1, 0x01u);
}

static void uh_poll(void)
{
    uint32_t csr, n, i;
    if (!fm1_usb_line()) {
        /* EOP also drives SE0 briefly. Require 8 ms of idle samples, not one sample during a packet. */
        if (++uh.line_idle >= 16u) uh_fail();
        return;
    }
    uh.line_idle = 0;
    sie_wr(S_INDEX, 1);
    if (uh.out_mps) uh_tx_poll();
    if (!uh.run || !uh.in_ep) return;
    csr = sie_rd(S_RXCSR1);
    if (csr & 0x40u) {                                  /* RxStall: the endpoint is gone */
        uh_fail();
        return;
    }
    if (csr & 0x0Cu) {                                  /* Error / DataError: no usable answer */
        if (++uh.errors >= UH_MAX_ERRORS) {
            uh_fail();
            return;
        }
        sie_wr(S_RXCSR1, 0x20u);                        /* the flags clear (written 0) and the request goes again; the
                                                         * data toggle stays: it is reset when the endpoint starts only */
        return;
    }
    if (csr & 0x01u) {                                  /* a packet is in uh_rx */
        n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
        if (n > 64u)
            n = 64u;
        fm1_usb_rx_sync();
#ifndef FELUCCA_LOADER
        if (MQ - (mi_w - mi_r) < EP1_ROOM)
            return;                                     /* ring too full: the packet stays, retried next poll */
#endif
        for (i = 0; i + 3u < n; i += 4u) {
            uint32_t p = uh_midi_ok((uint32_t)uh_rx[i] | (uint32_t)uh_rx[i + 1] << 8 |
                                    (uint32_t)uh_rx[i + 2] << 16 | (uint32_t)uh_rx[i + 3] << 24);
            if (p) {
                midi_enqueue(p, 1u);
                uh.events++;
            }
        }
        uh.pkts++;
        uh.errors = 0;
        sie_wr(S_RXCSR1, 0x10u);                        /* release the packet */
        sie_wr(S_RXCSR1, 0x20u);                        /* and ask for the next */
        return;
    }
    if (!(csr & 0x20u))                                 /* nothing pending: ask */
        sie_wr(S_RXCSR1, 0x20u);
}
/* ------------------------------------------- (multi) TIMER5: turns --- */
static void uh_mdev_fail(uint32_t k)
{
    ud[k].alive = 0;
    uh.mdead |= (uint8_t)(1u << k);
    uh.mbusy = 0;
}

/* the transaction in flight: 1 = still waiting, 0 = done (the next turn may start) */
static int uh_mcheck(void)
{
    uint32_t k = uh.mslot >> 1, csr, n, i, age = fm1_ms - uh.mt0;
    uh_dev_t *d = &ud[k];
    if (!d->alive) { uh.mbusy = 0; return 0; }
    sie_wr(S_INDEX, d->hep);
    if (uh.mbusy == 1) {                                /* OUT */
        csr = sie_rd(S_TXCSR1);
        if (csr & 0x20u) { uh_mdev_fail(k); return 0; }  /* stall */
        if (csr & 0x04u) {                              /* error: the same packet, the same toggle again */
            if (++d->tx_errors >= UH_MAX_ERRORS) { uh_mdev_fail(k); return 0; }
            sie_wr(S_TXCSR1, 0x01u);
            return 1;
        }
        if ((csr & 0x80u) || ((csr & 0x03u) && age >= UH_WITHDRAW_MS)) {   /* NAK limit, or no answer yet */
            sie_wr(S_TXCSR1, 0x08u);                    /* flush: not acknowledged, so the ring keeps it (and the toggle) */
            d->tx_count = 0;
            uh.mbusy = 0;
            if (fm1_ms - d->tx_first >= 500u) uh_mdev_fail(k);
            return 0;
        }
        if (csr & 0x03u) return 1;
        uh_ring_take(uh_dev_ring(k), d->tx_count);      /* ACK */
        d->tx_count = d->tx_errors = 0;
        d->tx_first = 0;
        uh.mbusy = 0;
        return 0;
    }
    csr = sie_rd(S_RXCSR1);                             /* IN */
    if (csr & 0x40u) { uh_mdev_fail(k); return 0; }
    if (csr & 0x01u) {
        n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
        if (n > 64u) n = 64u;
        fm1_usb_rx_sync();
#ifndef FELUCCA_LOADER
        if (MQ - (mi_w - mi_r) < EP1_ROOM)
            return 1;                                   /* ring too full: this turn waits for the main loop */
#endif
        for (i = 0; i + 3u < n; i += 4u) {
            uint32_t pk = uh_midi_ok((uint32_t)ud_rx[k][i] | (uint32_t)ud_rx[k][i + 1] << 8 |
                                     (uint32_t)ud_rx[k][i + 2] << 16 | (uint32_t)ud_rx[k][i + 3] << 24);
            if (pk) {
                midi_enqueue(pk, d->role == UH_ROLE_MIDI ? 4u : d->gi == 0 ? 1u : 3u);
                uh.events++;
            }
        }
        uh.pkts++;
        d->errors = 0;
        sie_wr(S_RXCSR1, 0x10u);                        /* release it */
        uh.mbusy = 0;
        return 0;
    }
    if (csr & 0x04u) {                                  /* error */
        if (++d->errors >= UH_MAX_ERRORS) { uh_mdev_fail(k); return 0; }
        sie_wr(S_RXCSR1, 0);
        uh.mbusy = 0;
        return 0;
    }
    if ((csr & 0x08u) || uh.mbusy == 3) {               /* NAK limit (nothing to say), or withdrawn and nothing came */
        sie_wr(S_RXCSR1, 0);
        uh.mbusy = 0;
        return 0;
    }
    if (age >= UH_WITHDRAW_MS) {                        /* still asking: withdraw, look once more next tick */
        sie_wr(S_RXCSR1, 0);
        uh.mbusy = 3;
    }
    return 1;
}

static void uh_mpoll(void)
{
    uint32_t i, s, k, n;
    if (!fm1_usb_line()) {
        if (++uh.line_idle >= 16u) uh_fail();
        return;
    }
    uh.line_idle = 0;
    if (uh.mbusy && uh_mcheck()) return;
    if (uh.hold) return;                                /* the main loop wants EP0 */
    for (i = 1; i <= 2u * UH_NDEV; i++) {
        uh_dev_t *d;
        int ring;
        s = (uh.mslot + i) % (2u * UH_NDEV);
        k = s >> 1;
        d = &ud[k];
        if (!d->alive) continue;
        if (!(s & 1u)) {                                /* OUT: what its ring holds */
            uint32_t len;
            ring = uh_dev_ring(k);
            if (ring < 0 || !(len = uh_ring_len(ring))) continue;
            sie_wr(S_FADDR, d->addr);
            sie_wr(S_INDEX, d->hep);
            for (n = 0; n / 4u < len && n + 4u <= d->out_mps; n += 4u) {
                uint32_t pk = uh_ring_at(ring, n / 4u);
                ud_tx[k][n] = (uint8_t)pk;
                ud_tx[k][n + 1] = (uint8_t)(pk >> 8);
                ud_tx[k][n + 2] = (uint8_t)(pk >> 16);
                ud_tx[k][n + 3] = (uint8_t)(pk >> 24);
            }
            if (!n) continue;
            d->tx_count = (uint8_t)(n / 4u);
            if (!d->tx_first) d->tx_first = fm1_ms ? fm1_ms : 1u;
            fm1_usb_ep_send(d->hep, ud_tx[k], n);
            sie_wr(S_TXCSR1, 0x01u);
            uh.mbusy = 1;
        } else {                                        /* IN */
            if (!d->in_ep) continue;
            sie_wr(S_FADDR, d->addr);
            sie_wr(S_INDEX, d->hep);
            sie_wr(S_RXCSR1, 0x20u);                    /* ReqPkt */
            uh.mbusy = 2;
        }
        uh.mslot = (uint8_t)s;
        uh.mt0 = fm1_ms;
        return;
    }
}
#endif /* FELUCCA_USB_HOST */
