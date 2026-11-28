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
    n = mir_encode_info(msg, "PLAYLOOP FM 1.1", sizeof msg);
    CHECK(n == 5u + 15u + 2u && msg[n - 2u] == 0 && msg[n - 1u] == 0xF7u && !memcmp(msg + 5, "PLAYLOOP FM 1.1", 15));
    if (out) fclose(out);
    printf(fails ? "mirror: %d failed\n" : "mirror: ok\n", fails);
    return fails != 0;
}
