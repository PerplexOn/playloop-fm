/* the colour wheel's pixels as the FM-1 makes them (app/pl_color.h), RGB565, light 0..20: for wheel_test.mjs */
#include <stdio.h>
#include "../app/pl_color.h"
int main(void)
{
    int l, x, y;
    for (l = 0; l <= 20; l += 5)
        for (y = 0; y < 240; y++) for (x = 0; x < 240; x++) {
            uint16_t c = 0;
            int in = pl_wheel_px(x, y, 0, l, &c);
            putchar(in); putchar(c & 255); putchar(c >> 8);
        }
    return 0;
}
