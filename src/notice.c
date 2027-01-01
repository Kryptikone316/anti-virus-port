#include "notice.h"

#include "font5x7.h"

#include <string.h>

#define SCALE 2
#define CELL_W (6 * SCALE)
#define CELL_H (11 * SCALE)

void notice_draw(unsigned short *fb, int w, int h, const char *const *lines) {
    int count = 0, i, y;
    while (lines[count]) count++;
    memset(fb, 0, (size_t)w * h * sizeof(*fb));
    y = (h - count * CELL_H) / 2;
    for (i = 0; i < count; i++, y += CELL_H) {
        const char *s = lines[i];
        int x = (w - (int)strlen(s) * CELL_W) / 2;
        for (; *s; s++, x += CELL_W) {
            const unsigned char *row = font5x7_glyph(*s);
            int r, c, dx, dy;
            if (!row) continue;
            for (r = 0; r < 7; r++)
                for (c = 0; c < 5; c++) {
                    if (!(row[r] & (16 >> c))) continue;
                    for (dy = 0; dy < SCALE; dy++)
                        for (dx = 0; dx < SCALE; dx++) {
                            int px = x + c * SCALE + dx, py = y + r * SCALE + dy;
                            if (px >= 0 && px < w && py >= 0 && py < h) fb[py * w + px] = 0xFFFF;
                        }
                }
        }
    }
}
