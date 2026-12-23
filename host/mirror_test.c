/* SPDX-License-Identifier: GPL-3.0-only
 * The mirror's messages (firmware/playloop/fm1_mirror.h): every row comes back as it was, decoded the way
 * FM-1 Mirror's screen.rs does; the requests are told apart. `./mirror_test out.bin` also writes a full screen
 * as messages (for the viewer page's test). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../firmware/playloop/fm1_mirror.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint16_t screen[MIR_W * MIR_W];

static uint32_t last_x0, last_x1;
static int apply(const uint8_t *m, uint32_t n)   /* screen.rs Screen::apply */
{
    uint32_t y, x, i, k;
    if (n < 10u || m[0] != 0xF0u || m[1] != 0x7Du || m[2] != 'F' || m[3] != 'S' || m[4] != 1u || m[n - 1u] != 0xF7u)
        return 0;
    y = m[5] | (uint32_t)m[6] << 7;
    x = m[7] | (uint32_t)m[8] << 7;
    last_x0 = x;
    if (y >= MIR_W || (n - 10u) % 4u) return 0;
    for (i = 9; i + 4u <= n - 1u; i += 4u) {
        uint16_t c = (uint16_t)(m[i + 1] | m[i + 2] << 7 | m[i + 3] << 14);
        for (k = 0; k < m[i]; k++, x++)
            if (x < MIR_W) screen[y * MIR_W + x] = c;
    }
    last_x1 = x;
    return 1;
}

static uint32_t test_hit(int x, int y) { return 1u << ((x / 60) + 4 * (y / 60)); }

int main(int argc, char **argv)
{
    static uint8_t row[MIR_W / 8], msg[MIR_ROW_MAX];
    uint32_t y, x, t, n, i;
    const uint16_t ink = 0xF81F, paper = 0x07E0;   /* bits in all three groups */
    FILE *out = argc > 1 ? fopen(argv[1], "wb") : NULL;
    srand(7);
    for (t = 0; t < 2000u; t++) {
        y = t % MIR_W;
        for (i = 0; i < sizeof row; i++)
            row[i] = t % 5u == 0 ? 0x55 : t % 5u == 1 ? 0 : t % 5u == 2 ? 0xFF : (uint8_t)rand();
        {   /* the whole row, or only some bytes of it: those are drawn and the rest stays as it was */
            uint32_t c0 = t % 3u ? 0u : (uint32_t)rand() % 30u, c1 = t % 3u ? 29u : c0 + (uint32_t)rand() % (30u - c0);
            static uint16_t before[MIR_W];
            memcpy(before, &screen[y * MIR_W], sizeof before);
            n = mir_encode_row(msg, row, y, c0, c1, ink, paper);
            CHECK(n <= MIR_ROW_MAX);
            for (i = 1; i + 1u < n; i++) CHECK(msg[i] < 0x80u);   /* SysEx data: 7-bit */
            CHECK(apply(msg, n));
            CHECK(last_x0 == c0 * 8u && last_x1 == (c1 + 1u) * 8u);
            for (x = 0; x < MIR_W; x++)
                CHECK(screen[y * MIR_W + x] == (x >> 3 >= c0 && x >> 3 <= c1
                          ? (((row[x >> 3] >> (7u - (x & 7u))) & 1u) ? ink : paper) : before[x]));
            if (t % 3u) CHECK(c0 == 0u && c1 == 29u);
            if (out && t >= 2000u - MIR_W) { n = mir_encode_row(msg, row, y, 0, 29, ink, paper); fwrite(msg, 1, n, out); }
        }
    }
    for (i = 0; i < sizeof row; i++) row[i] = 0x55;
    CHECK(mir_encode_row(msg, row, 0, 0, 29, ink, paper) == MIR_ROW_MAX);
    {
        static const uint8_t h0[] = {0x7D, 'F', 'S', 0}, h1[] = {0x7D, 'F', 'S', 1}, s2[] = {0x7D, 'F', 'S', 2},
                             in[] = {0x7D, 'F', 'L', 1}, up[] = {0x22, 0x24, 0x35, 0x7F}, l5[] = {0x7D, 'F', 'S', 0, 0};
        CHECK(mir_parse(h0, 4) == MIR_HELLO);
        CHECK(mir_parse(h1, 4) == MIR_HELLO_ALL);
        CHECK(mir_parse(s2, 4) == MIR_SOUND);
        CHECK(mir_parse(in, 4) == MIR_INFO);
        CHECK(mir_parse(up, 4) == MIR_NONE);
        CHECK(mir_parse(l5, 5) == MIR_NONE);
    }
    {   /* the fast format: rows back as they were, the marks */
        static uint8_t canvas[MIR_W * MIR_W / 8], got[MIR_W * MIR_W / 8], fm[MIR_FAST_MAX];
        static const uint8_t f0[] = {0x7D, 'F', 'S', 0x10}, f1[] = {0x7D, 'F', 'S', 0x11};
        uint32_t yy, rows, c0, c1, j, k, b = 0;
        FILE *fo = argc > 2 ? fopen(argv[2], "wb") : NULL;
        CHECK(mir_parse(f0, 4) == MIR_FAST);
        CHECK(mir_parse(f1, 4) == MIR_FAST_ALL);
        for (i = 0; i < sizeof canvas; i++) canvas[i] = (uint8_t)rand();
        for (t = 0; t < 3000u; t++) {
            yy = (uint32_t)rand() % MIR_W;
            rows = 1u + (uint32_t)rand() % MIR_FAST_ROWS;
            if (yy + rows > MIR_W) rows = MIR_W - yy;
            c0 = (uint32_t)rand() % 30u; c1 = c0 + (uint32_t)rand() % (30u - c0);
            if (t % 7u == 0) { c0 = 0; c1 = 29; rows = MIR_FAST_ROWS; yy = (t / 7u * 8u) % MIR_W; }
            n = mir_fast_rows(fm, canvas, yy, rows, c0, c1);
            CHECK(n <= MIR_FAST_MAX);
            for (i = 1; i + 1u < n; i++) CHECK(fm[i] < 0x80u);
            CHECK(fm[4] == 0x12u && (uint32_t)(fm[5] | fm[6] << 7) == yy && fm[7] == rows && fm[8] == c0 && fm[9] == c1 && fm[n - 1u] == 0xF7u);
            for (j = 0, k = 10; j < rows * (c1 - c0 + 1u); j++) {   /* unpack */
                uint32_t g = j % 7u;
                if (g == 0) b = k++;
                got[(yy + j / (c1 - c0 + 1u)) * 30u + c0 + j % (c1 - c0 + 1u)] = (uint8_t)(fm[k++] | ((fm[b] >> g) & 1u) << 7);
            }
            CHECK(k == n - 1u);
            for (j = 0; j < rows; j++) CHECK(!memcmp(&got[(yy + j) * 30u + c0], &canvas[(yy + j) * 30u + c0], c1 - c0 + 1u));
        }
        n = mir_fast_wheel(fm, 13);                    /* 2.6.2: the colour wheel, its light + 1 */
        if (n != 7 || fm[4] != 0x15 || fm[5] != 13 || fm[6] != 0xF7) { printf("wheel message FAIL\n"); return 1; }
        n = mir_fast_colours(fm, 0xF81F, 0x07E0);
        CHECK(n == 12u && (fm[5] | fm[6] << 7 | fm[7] << 14) == 0xF81Fu + 0 * n && (fm[8] | fm[9] << 7 | fm[10] << 14) == 0x07E0);
        CHECK(mir_fast_end(fm) == 6u && fm[4] == 0x13u && fm[5] == 0xF7u);
        if (fo) {   /* a whole picture for the viewer's test: colours, rows, mark */
            for (i = 0; i < sizeof canvas; i++) canvas[i] = (uint8_t)(i / 30u == 80u ? 0x55 : rand());
            fwrite(fm, 1, mir_fast_colours(fm, 0xF81F, 0x07E0), fo);
            for (yy = 0; yy < MIR_W; yy += MIR_FAST_ROWS) fwrite(fm, 1, mir_fast_rows(fm, canvas, yy, MIR_FAST_ROWS, 0, 29), fo);
            fwrite(fm, 1, mir_fast_end(fm), fo);
            fclose(fo);
            fo = fopen("fast-canvas.bin", "wb");
            if (fo) { fwrite(canvas, 1, sizeof canvas, fo); fclose(fo); }
        }
    }
    n = mir_encode_info(msg, "PLAYLOOP FM 1.1", sizeof msg);
    CHECK(n == 5u + 15u + 2u && msg[n - 2u] == 0 && msg[n - 1u] == 0xF7u && !memcmp(msg + 5, "PLAYLOOP FM 1.1", 15));
    {   /* the viewer's fingers: a key each where it lands, kept while it moves; the way up */
        static const uint8_t t1[] = {0x7D, 'F', 'T', 1, 7, 10, 0, 0x48, 1};                          /* 7 at (10, 200) */
        static const uint8_t t2[] = {0x7D, 'F', 'T', 2, 7, 90, 0, 0x34, 1, 9, 0x6F, 1, 3, 0};   /* 7 to (90, 180), 9 at (239, 3) */
        static const uint8_t t0[] = {0x7D, 'F', 'T', 0};
        static const uint8_t bad[] = {0x7D, 'F', 'T', 1, 7, 10, 0, 0x48};
        mir_fingers_t f = {0};
        CHECK(mir_parse(t1, sizeof t1) == MIR_TOUCH && mir_parse(t2, sizeof t2) == MIR_TOUCH);
        CHECK(mir_parse(t0, sizeof t0) == MIR_TOUCH && mir_parse(bad, sizeof bad) == MIR_NONE);
        CHECK(mir_fingers_update(&f, t1, test_hit) == 0 && mir_fingers_keys(&f) == test_hit(10, 200));
        CHECK(mir_fingers_update(&f, t2, test_hit) == 20);
        CHECK(mir_fingers_keys(&f) == (test_hit(10, 200) | test_hit(239, 3)));
        CHECK(mir_fingers_update(&f, t0, test_hit) == 0 && mir_fingers_keys(&f) == 0u);
    }
    {   /* kits (2.0.2): a sound out packed, read back; the requests */
        uint8_t raw[89], back[MIR_KIT_RAW], m[MIR_KIT_MSG];
        uint32_t k, dn = 0, si = 99;
        const uint8_t *d = 0;
        static const uint8_t g[] = {0x7D, 'F', 'K', 1, 5}, pu[] = {0x7D, 'F', 'K', 3, 15, 0, 1}, dd[] = {0x7D, 'F', 'K', 5};
        static const uint8_t bad[] = {0x7D, 'F', 'K', 1, 16};
        for (i = 0; i < sizeof raw; i++) raw[i] = (uint8_t)(i * 37u + 200u);
        n = mir_kit_sound(m, 5, 3, raw, sizeof raw);
        CHECK(n <= MIR_KIT_MSG && m[0] == 0xF0u && m[4] == 2u && m[5] == 5u && m[6] == 3u && m[n - 1u] == 0xF7u);
        for (k = 1; k < n - 1u; k++) CHECK(m[k] < 0x80u);
        CHECK(mir_unpack7(back, m + 7, n - 8u, sizeof back) == sizeof raw && !memcmp(back, raw, sizeof raw));
        CHECK(mir_kit_parse(g, sizeof g, &si, &d, &dn) == MIR_KIT_GET && si == 5u);
        CHECK(mir_kit_parse(pu, sizeof pu, &si, &d, &dn) == MIR_KIT_PUT && si == 15u && dn == 2u && d == pu + 5);
        CHECK(mir_kit_parse(dd, sizeof dd, &si, &d, &dn) == MIR_KIT_DONE);
        CHECK(mir_kit_parse(bad, sizeof bad, &si, &d, &dn) == MIR_KIT_NONE && mir_parse(g, sizeof g) == MIR_NONE);
        n = mir_kit_reply(m, 4u, 7u, 1u);
        CHECK(n == 8u && m[4] == 4u && m[5] == 7u && m[6] == 1u && m[7] == 0xF7u);
        CHECK(mir_kit_reply(m, 6u, 3u, 0u) == 7u);
    }
    {   /* the song for a WAV (2.0.2): the requests, the head, a piece back as it went */
        uint8_t m[MIR_KIT_MSG + 4u], raw[MIR_SONG_CHUNK], back[MIR_SONG_CHUNK];
        uint32_t si = 0, dn = 0;
        const uint8_t *d = 0;
        static const uint8_t sn[] = {0x7D, 'F', 'K', 7}, rd[] = {0x7D, 'F', 'K', 9, 0x05, 0x02, 0x01};
        CHECK(mir_kit_parse(sn, sizeof sn, &si, &d, &dn) == MIR_SONG_SNAP);
        CHECK(mir_kit_parse(rd, sizeof rd, &si, &d, &dn) == MIR_SONG_READ && si == (5u | 2u << 7 | 1u << 14));
        n = mir_song_head(m, 12046u, 0x1ABCDEu, 15u, 0x23u);
        CHECK(n == 14u && m[4] == 8u && (m[5] | m[6] << 7 | m[7] << 14) == 12046u && (m[8] | m[9] << 7 | (uint32_t)m[10] << 14) == 0x1ABCDEu);
        CHECK(m[11] == 15u && m[12] == 0x23u && m[13] == 0xF7u);
        for (i = 0; i < sizeof raw; i++) raw[i] = (uint8_t)(i * 91u + 7u);
        n = mir_song_chunk(m, 300u, raw, sizeof raw);
        CHECK(n <= sizeof m && m[4] == 0x0Au && (m[5] | m[6] << 7) == 300u && m[n - 1u] == 0xF7u);
        for (i = 1; i < n - 1u; i++) CHECK(m[i] < 0x80u);
        CHECK(mir_unpack7(back, m + 8, n - 9u, sizeof back) == sizeof raw && !memcmp(back, raw, sizeof raw));
    }
    {   /* songs both ways (2.0.2): a library slot, the user sounds, a piece in, what it is; the answers */
        uint8_t m[16];
        uint32_t si = 0, dn = 0;
        const uint8_t *d = 0;
        static const uint8_t lr[] = {0x7D, 'F', 'K', 0x0B, 16}, l0[] = {0x7D, 'F', 'K', 0x0B, 0}, ur[] = {0x7D, 'F', 'K', 0x10};
        static const uint8_t up[] = {0x7D, 'F', 'K', 0x0C, 0, 1, 0, 0x7F, 1, 2};
        static const uint8_t cm[] = {0x7D, 'F', 'K', 0x0E, 3, 12, 1, 2, 0, 4, 5, 0}, c9[] = {0x7D, 'F', 'K', 0x0E, 9, 1, 0, 0, 0, 0, 0, 0};
        CHECK(mir_kit_parse(lr, sizeof lr, &si, &d, &dn) == MIR_LIB_READ && si == 16u);
        CHECK(mir_kit_parse(l0, sizeof l0, &si, &d, &dn) == MIR_KIT_NONE);
        CHECK(mir_kit_parse(ur, sizeof ur, &si, &d, &dn) == MIR_USER_READ);
        CHECK(mir_kit_parse(up, sizeof up, &si, &d, &dn) == MIR_UP && si == 128u && d == up + 7 && dn == 3u);
        CHECK(mir_kit_parse(cm, sizeof cm, &si, &d, &dn) == MIR_COMMIT && (si & 15u) == 3u && (si >> 4) == 12u && d == cm + 6 && d[0] == 1u);
        CHECK(mir_kit_parse(c9, sizeof c9, &si, &d, &dn) == MIR_KIT_NONE);
        n = mir_xfer_reply(m, 0x0Du, 300u, 1u);
        CHECK(n == 10u && m[4] == 0x0Du && (m[5] | m[6] << 7) == 300u && m[8] == 1u && m[9] == 0xF7u);
        n = mir_xfer_reply(m, 0x0Fu, 1u, 2u);
        CHECK(n == 8u && m[4] == 0x0Fu && m[5] == 1u && m[6] == 2u && m[7] == 0xF7u);
    }
    if (out) fclose(out);
    printf(fails ? "mirror: %d failed\n" : "mirror: ok\n", fails);
    return fails != 0;
}
