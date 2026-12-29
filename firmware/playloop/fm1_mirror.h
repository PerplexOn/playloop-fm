/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the screen on another device ("mirror"), in the message format of pfkellogg's FM-1 Mirror
 * (github.com/pfkellogg/fm1-mirror), so its apps and the PlayLoop viewer page (github.com/PerplexOn/fm1-mirror)
 * both show it. Our own code; only the format is shared.
 *
 *   viewer -> FM-1   F0 7D 'F' 'S' 00 F7      hello, about once a second (01: send the whole screen again)
 *                    F0 7D 'F' 'S' 02 F7      the sound name (PlayLoop has none: no answer)
 *                    F0 7D 'F' 'L' 01 F7      which firmware is this?
 *   FM-1 -> viewer   F0 7D 'F' 'S' 01 y_lo y_hi x_lo x_hi {count c0 c1 c2} F7
 *                        one row: runs of a count (1..127) and an RGB565 colour as 7 + 7 + 2 bits
 *                    F0 7D 'F' 'L' 01 "PLAYLOOP FM 1.1" 00 F7
 *
 * The rows go out for 3 s after each hello, and only the bytes of a row that changed (x says where the run starts:
 * every viewer of the format places a row's runs from x). Pure functions here (the host test builds them); the
 * FM-1 glue is in fm1_main.c. */
#ifndef FM1_MIRROR_H
#define FM1_MIRROR_H
#include <stdint.h>

#define MIR_W 240u
#define MIR_ROW_MAX (10u + MIR_W * 4u)          /* every pixel its own run */
#define MIR_HOLD_MS 3000u

enum { MIR_NONE, MIR_HELLO, MIR_HELLO_ALL, MIR_SOUND, MIR_INFO, MIR_FAST, MIR_FAST_ALL, MIR_TOUCH, MIR_VIZ };

/* Touch from the viewer (PlayLoop's own): the fingers on the mirrored screen, in screen pixels.
 *   viewer -> FM-1   F0 7D 'F' 'T' n {id x_lo x_hi y_lo y_hi} x n F7    n 0..5 fingers held now, id 0..127 each
 * The whole state each time: on every change and about every 120 ms while a finger is down, a lift a few times. The FM-1 lets go of
 * everything 400 ms after the last one (a message lost or a pulled cable leaves nothing held). A finger presses the key it landed on
 * (the app's to say, ui_touch_keys: the screen as drawn) and keeps it while it moves; its way up or down is a
 * bend (with a punch-in held: its amount, as KNOB 4). */
#define MIR_TOUCH_MAX 5u
#define MIR_TOUCH_HOLD_MS 400u     /* (the viewer says it again every 120 ms) */
typedef struct {
    uint32_t n;
    uint8_t id[MIR_TOUCH_MAX];
    int16_t y[MIR_TOUCH_MAX];
    uint32_t key[MIR_TOUCH_MAX];
} mir_fingers_t;

/* a touch frame (the bytes between F0 and F7) into the fingers: a new one gets the key under it (hit), one that
 * was there keeps its key; returns how far they went up together, in pixels (down negative) */
static int32_t mir_fingers_update(mir_fingers_t *f, const uint8_t *p, uint32_t (*hit)(int x, int y))
{
    mir_fingers_t o = *f;
    uint32_t i, j, n = p[3];
    int32_t up = 0;
    f->n = n;
    for (i = 0; i < n; i++) {
        const uint8_t *q = p + 4 + 5 * i;
        int x = q[1] | q[2] << 7, y = q[3] | q[4] << 7;
        f->id[i] = q[0];
        f->y[i] = (int16_t)y;
        f->key[i] = 0;
        for (j = 0; j < o.n && o.id[j] != q[0]; j++) {}
        if (j < o.n) { f->key[i] = o.key[j]; up += o.y[j] - y; }
        else f->key[i] = hit(x, y);
    }
    return up;
}
static uint32_t mir_fingers_keys(const mir_fingers_t *f)
{
    uint32_t i, k = 0;
    for (i = 0; i < f->n; i++) k |= f->key[i];
    return k;
}

/* The visuals (the viewer page's own, 2.9):
 *   viewer -> FM-1   F0 7D 'F' 'V' 01 F7      about once a second: tell me what plays (for 3 s)
 *   FM-1 -> viewer   F0 7D 'F' 'V' 02 ... F7   on every change (seq_viz in app/pl_seq.c), ahead of the picture */

/* The fast format (PlayLoop's own, the viewer page's default): the 1-bit canvas
 * as it is, 7 bytes in 8, a few rows to a message, and a mark after the last row of a picture, so the viewer
 * shows whole pictures only.
 *   viewer -> FM-1   F0 7D 'F' 'S' 10 F7      hello, fast (11: the whole screen again)
 *   FM-1 -> viewer   F0 7D 'F' 'S' 12 y_lo y_hi rows c0 c1 <packed> F7
 *                        rows y.. (1..8) with the canvas bytes c0..c1 of each (bit 7 the left pixel, set = ink),
 *                        packed as MIDI does: per 7 bytes one byte of their top bits (bit i: byte i), then the 7
 *                    F0 7D 'F' 'S' 13 F7      the picture is whole: show it
 *                    F0 7D 'F' 'S' 14 ink paper F7   the two colours, RGB565 as 7 + 7 + 2 bits each
 *                    F0 7D 'F' 'S' 15 l F7    2.6.2: the colour wheel is on the screen, l its light + 1 (0: it is not);
 *                        the viewer colours those pixels itself (app/pl_color.h) */
#define MIR_FAST_ROWS 8u
#define MIR_FAST_MAX (12u + (MIR_FAST_ROWS * MIR_W / 8u) * 8u / 7u + 8u)

/* a received SysEx frame (the bytes between F0 and F7): which request, or MIR_NONE (not ours) */
static int mir_parse(const uint8_t *p, uint32_t n)
{
    if (n >= 4u && p[0] == 0x7Du && p[1] == 'F' && p[2] == 'T' && p[3] <= MIR_TOUCH_MAX && n == 4u + 5u * p[3])
        return MIR_TOUCH;
    if (n != 4u || p[0] != 0x7Du || p[1] != 'F') return MIR_NONE;
    if (p[2] == 'S')
        return p[3] == 0u ? MIR_HELLO : p[3] == 1u ? MIR_HELLO_ALL : p[3] == 2u ? MIR_SOUND :
               p[3] == 0x10u ? MIR_FAST : p[3] == 0x11u ? MIR_FAST_ALL : MIR_NONE;
    if (p[2] == 'L' && p[3] == 1u) return MIR_INFO;
    if (p[2] == 'V' && p[3] == 1u) return MIR_VIZ;
    return MIR_NONE;
}

/* the bytes c0..c1 (8 pixels each) of one row of a 1-bit canvas (MSB first, set = ink) as a row message from
 * x = 8 * c0; returns its length */
static uint32_t mir_encode_row(uint8_t *m, const uint8_t *row, uint32_t y, uint32_t c0, uint32_t c1,
                               uint16_t ink, uint16_t paper)
{
    uint32_t n = 0, x = c0 * 8u, end = (c1 + 1u) * 8u;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'S'; m[n++] = 1u;
    m[n++] = (uint8_t)(y & 127u); m[n++] = (uint8_t)(y >> 7);
    m[n++] = (uint8_t)(x & 127u); m[n++] = (uint8_t)(x >> 7);
    if (end > MIR_W) end = MIR_W;
    while (x < end) {
        uint32_t on = (row[x >> 3] >> (7u - (x & 7u))) & 1u, run = 1;
        uint16_t c;
        while (x + run < end && run < 127u && ((row[(x + run) >> 3] >> (7u - ((x + run) & 7u))) & 1u) == on) run++;
        c = on ? ink : paper;
        m[n++] = (uint8_t)run;
        m[n++] = (uint8_t)(c & 127u);
        m[n++] = (uint8_t)((c >> 7) & 127u);
        m[n++] = (uint8_t)(c >> 14);
        x += run;
    }
    m[n++] = 0xF7u;
    return n;
}

/* the answer to MIR_INFO: the firmware's name (ASCII, 7-bit), 0, F7; returns its length */
static uint32_t mir_encode_info(uint8_t *m, const char *name, uint32_t max)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'L'; m[n++] = 1u;
    while (*name && n + 2u < max) m[n++] = (uint8_t)(*name++ & 127);
    m[n++] = 0u;
    m[n++] = 0xF7u;
    return n;
}

/* fast: rows y..y+rows-1 of a 1-bit canvas (stride MIR_W / 8), their bytes c0..c1; returns the length */
static uint32_t mir_fast_rows(uint8_t *m, const uint8_t *canvas, uint32_t y, uint32_t rows, uint32_t c0, uint32_t c1)
{
    uint32_t n = 0, r, c, k = 0, hdr = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'S'; m[n++] = 0x12u;
    m[n++] = (uint8_t)(y & 127u); m[n++] = (uint8_t)(y >> 7);
    m[n++] = (uint8_t)rows; m[n++] = (uint8_t)c0; m[n++] = (uint8_t)c1;
    for (r = 0; r < rows; r++)
        for (c = c0; c <= c1; c++) {
            uint8_t b = canvas[(y + r) * (MIR_W / 8u) + c];
            if (k == 0) { hdr = n; m[n++] = 0; }
            m[hdr] |= (uint8_t)((b >> 7) << k);
            m[n++] = (uint8_t)(b & 127u);
            k = k == 6u ? 0u : k + 1u;
        }
    m[n++] = 0xF7u;
    return n;
}

/* Kits (2.0.2, PlayLoop's own): the viewer page saves the kit of the pattern on screen to a file and loads one
 * back, a sound at a time (each fits one SysEx frame; the FM-1 takes 640 bytes in), the viewer waiting for each answer.
 *   viewer -> FM-1   F0 7D 'F' 'K' 01 i F7               sound i (track * 4 + slot, 0..15) of the pattern on screen
 *                    F0 7D 'F' 'K' 03 i <packed> F7      sound i is this (the pattern on screen)
 *                    F0 7D 'F' 'K' 05 F7                 that was all: play the new kit
 *   FM-1 -> viewer   F0 7D 'F' 'K' 02 i pattern <packed> F7   (pattern 1..16)
 *                    F0 7D 'F' 'K' 04 i ok F7            (ok 0: not taken)
 *                    F0 7D 'F' 'K' 06 pattern F7
 * A sound: nparam, the name (12 bytes, 0-padded), nparam floats (IEEE, little end), tune dec tone to (signed),
 * packed 7 in 8 as the fast rows. */
#define MIR_KIT_RAW 128u
#define MIR_KIT_MSG (8u + MIR_KIT_RAW * 8u / 7u + 2u)
enum { MIR_KIT_NONE, MIR_KIT_GET, MIR_KIT_PUT, MIR_KIT_DONE, MIR_SONG_SNAP, MIR_SONG_READ,
       MIR_LIB_READ, MIR_USER_READ, MIR_UP, MIR_COMMIT };
static uint32_t mir_pack7(uint8_t *m, const uint8_t *b, uint32_t n)   /* returns the bytes written */
{
    uint32_t i, o = 0, hdr = 0, k = 0;
    for (i = 0; i < n; i++) {
        if (k == 0) { hdr = o; m[o++] = 0; }
        m[hdr] |= (uint8_t)((b[i] >> 7) << k);
        m[o++] = (uint8_t)(b[i] & 127u);
        k = k == 6u ? 0u : k + 1u;
    }
    return o;
}
static uint32_t mir_unpack7(uint8_t *b, const uint8_t *m, uint32_t n, uint32_t max)   /* returns the bytes */
{
    uint32_t i = 0, o = 0;
    while (i < n && o < max) {
        uint32_t hdr = m[i++], k;
        for (k = 0; k < 7u && i < n && o < max; k++) b[o++] = (uint8_t)(m[i++] | (((hdr >> k) & 1u) << 7));
    }
    return o;
}
/* The song for a WAV (2.0.2): the viewer page reads the song as a save encodes it and plays it itself.
 *   viewer -> FM-1   F0 7D 'F' 'K' 07 F7                  encode it now
 *                    F0 7D 'F' 'K' 09 o0 o1 o2 F7         128 bytes from offset o (7 bits each, low first)
 *   FM-1 -> viewer   F0 7D 'F' 'K' 08 l0 l1 l2 s0 s1 s2 pattern mutes F7   length, sum of the bytes (21 bits),
 *                                                         the pattern on screen 0..15, mutes: bits 0..3, solo + 1 << 4
 *                    F0 7D 'F' 'K' 0A o0 o1 o2 <packed> F7 */
#define MIR_SONG_CHUNK 128u
/* Songs both ways (2.0.2): the same pieces read a library slot or the user sounds, and fill the blob back.
 *   viewer -> FM-1   F0 7D 'F' 'K' 0B slot F7             library slot 1..16 as it lies (head 08: length 0 = empty)
 *                    F0 7D 'F' 'K' 10 F7                  the user sounds and settings (head 08)
 *                    F0 7D 'F' 'K' 0C o0 o1 o2 <packed> F7   these bytes at offset o (the upload)
 *                    F0 7D 'F' 'K' 0E kind slot l0 l1 l2 s0 s1 s2 F7   the upload is whole (length l, sum s):
 *                        kind 1 load it as the song in work (asks on the screen), 2 a restore begins (asks),
 *                        3 it is library slot `slot` (l 0: empty), 4 it is the user sounds, 5 the restore is done
 *   FM-1 -> viewer   F0 7D 'F' 'K' 0D o0 o1 o2 ok F7      a piece taken
 *                    F0 7D 'F' 'K' 0F kind state F7       2 asking (an answer follows), 1 done / yes, 0 no */
static uint32_t mir_xfer_reply(uint8_t *m, uint32_t what, uint32_t a, uint32_t b)   /* 0D: a offset, b ok; 0F: a kind, b state */
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'K'; m[n++] = (uint8_t)what;
    if (what == 0x0Du) { m[n++] = (uint8_t)(a & 127u); m[n++] = (uint8_t)((a >> 7) & 127u); m[n++] = (uint8_t)((a >> 14) & 127u); }
    else m[n++] = (uint8_t)(a & 127u);
    m[n++] = (uint8_t)(b & 127u);
    m[n++] = 0xF7u;
    return n;
}
static uint32_t mir_song_head(uint8_t *m, uint32_t len, uint32_t sum, uint32_t pattern, uint32_t mutes)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'K'; m[n++] = 8u;
    m[n++] = (uint8_t)(len & 127u); m[n++] = (uint8_t)((len >> 7) & 127u); m[n++] = (uint8_t)((len >> 14) & 127u);
    m[n++] = (uint8_t)(sum & 127u); m[n++] = (uint8_t)((sum >> 7) & 127u); m[n++] = (uint8_t)((sum >> 14) & 127u);
    m[n++] = (uint8_t)(pattern & 127u); m[n++] = (uint8_t)(mutes & 127u);
    m[n++] = 0xF7u;
    return n;
}
static uint32_t mir_song_chunk(uint8_t *m, uint32_t off, const uint8_t *b, uint32_t bn)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'K'; m[n++] = 0x0Au;
    m[n++] = (uint8_t)(off & 127u); m[n++] = (uint8_t)((off >> 7) & 127u); m[n++] = (uint8_t)((off >> 14) & 127u);
    n += mir_pack7(m + n, b, bn);
    m[n++] = 0xF7u;
    return n;
}

/* a frame (between F0 and F7): which kit request; *i the sound, *data and *dn its packed bytes */
static int mir_kit_parse(const uint8_t *p, uint32_t n, uint32_t *i, const uint8_t **data, uint32_t *dn)
{
    if (n < 4u || p[0] != 0x7Du || p[1] != 'F' || p[2] != 'K') return MIR_KIT_NONE;
    if (p[3] == 1u && n == 5u && p[4] < 16u) { *i = p[4]; return MIR_KIT_GET; }
    if (p[3] == 3u && n > 5u && p[4] < 16u) { *i = p[4]; *data = p + 5; *dn = n - 5u; return MIR_KIT_PUT; }
    if (p[3] == 5u && n == 4u) return MIR_KIT_DONE;
    if (p[3] == 7u && n == 4u) return MIR_SONG_SNAP;
    if (p[3] == 9u && n == 7u) { *i = (uint32_t)p[4] | ((uint32_t)p[5] << 7) | ((uint32_t)p[6] << 14); return MIR_SONG_READ; }
    if (p[3] == 0x0Bu && n == 5u && p[4] >= 1u && p[4] <= 16u) { *i = p[4]; return MIR_LIB_READ; }
    if (p[3] == 0x10u && n == 4u) return MIR_USER_READ;
    if (p[3] == 0x0Cu && n >= 7u) {
        *i = (uint32_t)p[4] | ((uint32_t)p[5] << 7) | ((uint32_t)p[6] << 14); *data = p + 7; *dn = n - 7u;
        return MIR_UP;
    }
    if (p[3] == 0x0Eu && n == 12u && p[4] >= 1u && p[4] <= 5u) { *i = p[4] | (uint32_t)p[5] << 4; *data = p + 6; *dn = 6u; return MIR_COMMIT; }
    return MIR_KIT_NONE;
}
static uint32_t mir_kit_sound(uint8_t *m, uint32_t i, uint32_t pattern, const uint8_t *raw, uint32_t rn)
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'K'; m[n++] = 2u; m[n++] = (uint8_t)i; m[n++] = (uint8_t)pattern;
    n += mir_pack7(m + n, raw, rn);
    m[n++] = 0xF7u;
    return n;
}
static uint32_t mir_kit_reply(uint8_t *m, uint32_t what, uint32_t a, uint32_t b)   /* 04 i ok, 06 pattern */
{
    uint32_t n = 0;
    m[n++] = 0xF0u; m[n++] = 0x7Du; m[n++] = 'F'; m[n++] = 'K'; m[n++] = (uint8_t)what; m[n++] = (uint8_t)(a & 127u);
    if (what == 4u) m[n++] = (uint8_t)(b & 127u);
    m[n++] = 0xF7u;
    return n;
}

static uint32_t mir_fast_end(uint8_t *m)
{
    m[0] = 0xF0u; m[1] = 0x7Du; m[2] = 'F'; m[3] = 'S'; m[4] = 0x13u; m[5] = 0xF7u;
    return 6u;
}

static uint32_t mir_fast_wheel(uint8_t *m, uint32_t l)
{
    m[0] = 0xF0u; m[1] = 0x7Du; m[2] = 'F'; m[3] = 'S'; m[4] = 0x15u; m[5] = (uint8_t)l; m[6] = 0xF7u;
    return 7u;
}

static uint32_t mir_fast_colours(uint8_t *m, uint16_t ink, uint16_t paper)
{
    m[0] = 0xF0u; m[1] = 0x7Du; m[2] = 'F'; m[3] = 'S'; m[4] = 0x14u;
    m[5] = (uint8_t)(ink & 127u); m[6] = (uint8_t)((ink >> 7) & 127u); m[7] = (uint8_t)(ink >> 14);
    m[8] = (uint8_t)(paper & 127u); m[9] = (uint8_t)((paper >> 7) & 127u); m[10] = (uint8_t)(paper >> 14);
    m[11] = 0xF7u;
    return 12u;
}

#endif
