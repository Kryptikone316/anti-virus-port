#include "mini_allegro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

/* ---- palette / color ---- */

static PALETTE g_pal;
static int g_pal_set = 0;
static int g_rgb_lut_ready = 0;

void set_palette(PALETTE pal) {
    memcpy(g_pal, pal, sizeof(PALETTE));
    g_pal_set = 1;
    g_rgb_lut_ready = 0; /* invalidate - rebuilt lazily on next makecol() */
}

void get_palette(PALETTE pal) {
    memcpy(pal, g_pal, sizeof(PALETTE));
}

/* g_pal is stored in real Allegro's native PALETTE convention - 0-63 per
 * channel (VGA 6-bit DAC range), not 0-255 - confirmed directly from the
 * actual antivirus.dat .ani palette bytes (brightest entry sums to 189 =
 * 63*3, i.e. "white" stored as (63,63,63)). This is exactly what
 * animate.c's unmodified load_ani_fp()/set_palette(pal) hands us, byte for
 * byte, with zero conversion of its own - matching real Allegro, where
 * PALETTE/RGB are always 0-63 even though makecol()'s own r/g/b arguments
 * and the final displayed color are always true 0-255. Scale at both real
 * read sites (here and the present-step LUT) rather than changing the
 * storage convention, so it stays a literal match for what set_palette()
 * actually receives. */
#define PAL6_TO_8(v) (((v) * 255 + 31) / 63)

static int makecol_search(int r, int g, int b) {
    int best = 0, best_d = 0x7fffffff, i;
    for (i = 0; i < 256; i++) {
        int dr = r - PAL6_TO_8(g_pal[i].r), dg = g - PAL6_TO_8(g_pal[i].g), db = b - PAL6_TO_8(g_pal[i].b);
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) { best_d = d; best = i; if (d == 0) break; }
    }
    return best;
}

/* makecol() was a real, serious performance bug: a brute-force 256-entry
 * nearest-color search on every single call. draw_trans_sprite() (used for
 * the match-flash animation) calls it once per non-masked PIXEL to
 * requantize the alpha-blended color back to an 8bpp index - during a
 * match, that's potentially millions of searches in one frame on this
 * device's single weak core, easily enough to blow the frame budget and
 * starve the audio feed (confirmed symptom: clean audio for ~2s, then
 * crackling starts right around when the first match/flash animation would
 * fire). The same O(256)-per-call cost also slowed the one-time 24-bit
 * backdrop.pcx quantization at load (307200 pixels).
 *
 * Fix: a 32x32x32 RGB cube, built once per palette (invalidated by
 * set_palette(), which only actually happens 3 times total during init -
 * cheap to rebuild there, and then O(1) for the rest of the program's
 * life). 32768 cells * 256-entry search to build = ~8.4M ops, once; every
 * runtime makecol() call afterward is a handful of shifts and one array
 * read. */
#define RGB_LUT_BITS 5
#define RGB_LUT_SIZE (1 << RGB_LUT_BITS) /* 32 */
static unsigned char g_rgb_lut[RGB_LUT_SIZE * RGB_LUT_SIZE * RGB_LUT_SIZE];

static void build_rgb_lut(void) {
    int ri, gi, bi;
    for (ri = 0; ri < RGB_LUT_SIZE; ri++) {
        int r = ri * 255 / (RGB_LUT_SIZE - 1);
        for (gi = 0; gi < RGB_LUT_SIZE; gi++) {
            int g = gi * 255 / (RGB_LUT_SIZE - 1);
            for (bi = 0; bi < RGB_LUT_SIZE; bi++) {
                int b = bi * 255 / (RGB_LUT_SIZE - 1);
                g_rgb_lut[(ri << (RGB_LUT_BITS * 2)) | (gi << RGB_LUT_BITS) | bi] =
                    (unsigned char)makecol_search(r, g, b);
            }
        }
    }
    g_rgb_lut_ready = 1;
}

int makecol(int r, int g, int b) {
    int ri, gi, bi;
    if (!g_pal_set) return 0;
    if (!g_rgb_lut_ready) build_rgb_lut();
    ri = r * (RGB_LUT_SIZE - 1) / 255;
    gi = g * (RGB_LUT_SIZE - 1) / 255;
    bi = b * (RGB_LUT_SIZE - 1) / 255;
    return g_rgb_lut[(ri << (RGB_LUT_BITS * 2)) | (gi << RGB_LUT_BITS) | bi];
}

/* exposed for main.c's final RGB565 present step - returns true 0-255. */
void mini_allegro_get_palette_rgb(int index, int *r, int *g, int *b) {
    *r = PAL6_TO_8(g_pal[index].r); *g = PAL6_TO_8(g_pal[index].g); *b = PAL6_TO_8(g_pal[index].b);
}

/* ---- bitmaps ---- */

static BITMAP *alloc_bitmap(int w, int h) {
    BITMAP *bp = (BITMAP *)malloc(sizeof(BITMAP));
    int y;
    if (!bp) return NULL;
    bp->w = w; bp->h = h;
    bp->pixels = (unsigned char *)malloc((size_t)w * h);
    bp->line = (unsigned char **)malloc(sizeof(unsigned char *) * h);
    if (!bp->pixels || !bp->line) { free(bp->pixels); free(bp->line); free(bp); return NULL; }
    for (y = 0; y < h; y++) bp->line[y] = bp->pixels + (size_t)y * w;
    bp->clip_x1 = 0; bp->clip_y1 = 0; bp->clip_x2 = w - 1; bp->clip_y2 = h - 1;
    memset(bp->pixels, 0, (size_t)w * h);
    return bp;
}

BITMAP *create_bitmap(int w, int h) { return alloc_bitmap(w, h); }
BITMAP *create_bitmap_ex(int bpp, int w, int h) { (void)bpp; return alloc_bitmap(w, h); }

void destroy_bitmap(BITMAP *bp) {
    if (!bp) return;
    free(bp->pixels);
    free(bp->line);
    free(bp);
}

void clear_bitmap(BITMAP *bp) { clear_to_color(bp, 0); }

void clear_to_color(BITMAP *bp, int color) {
    memset(bp->pixels, color, (size_t)bp->w * bp->h);
}

void set_clip_rect(BITMAP *bp, int x1, int y1, int x2, int y2) {
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 > bp->w - 1) x2 = bp->w - 1;
    if (y2 > bp->h - 1) y2 = bp->h - 1;
    bp->clip_x1 = x1; bp->clip_y1 = y1; bp->clip_x2 = x2; bp->clip_y2 = y2;
}

void putpixel(BITMAP *bp, int x, int y, int color) {
    if (x < bp->clip_x1 || x > bp->clip_x2 || y < bp->clip_y1 || y > bp->clip_y2) return;
    bp->line[y][x] = (unsigned char)color;
}

int getpixel(BITMAP *bp, int x, int y) {
    if (x < 0 || x >= bp->w || y < 0 || y >= bp->h) return -1;
    return bp->line[y][x];
}

void blit(BITMAP *src, BITMAP *dst, int sx, int sy, int dx, int dy, int w, int h) {
    int y;

    /* clip against source bounds */
    if (sx < 0) { dx -= sx; w += sx; sx = 0; }
    if (sy < 0) { dy -= sy; h += sy; sy = 0; }
    if (sx + w > src->w) w = src->w - sx;
    if (sy + h > src->h) h = src->h - sy;

    /* clip against dest clip rect */
    if (dx < dst->clip_x1) { int d = dst->clip_x1 - dx; sx += d; dx += d; w -= d; }
    if (dy < dst->clip_y1) { int d = dst->clip_y1 - dy; sy += d; dy += d; h -= d; }
    if (dx + w - 1 > dst->clip_x2) w = dst->clip_x2 - dx + 1;
    if (dy + h - 1 > dst->clip_y2) h = dst->clip_y2 - dy + 1;

    if (w <= 0 || h <= 0) return;

    for (y = 0; y < h; y++) {
        memmove(dst->line[dy + y] + dx, src->line[sy + y] + sx, (size_t)w);
    }
}

void draw_sprite(BITMAP *dst, BITMAP *src, int x, int y) {
    int px, py;
    for (py = 0; py < src->h; py++) {
        int dy = y + py;
        if (dy < dst->clip_y1 || dy > dst->clip_y2) continue;
        for (px = 0; px < src->w; px++) {
            int dx = x + px;
            unsigned char c;
            if (dx < dst->clip_x1 || dx > dst->clip_x2) continue;
            c = src->line[py][px];
            if (c == MASK_COLOR_8) continue;
            dst->line[dy][dx] = c;
        }
    }
}

static int g_trans_r = 0, g_trans_g = 0, g_trans_b = 0, g_trans_a = 255;

void set_trans_blender(int r, int g, int b, int a) {
    g_trans_r = r; g_trans_g = g; g_trans_b = b; g_trans_a = a;
}

void draw_trans_sprite(BITMAP *dst, BITMAP *src, int x, int y) {
    int px, py;
    (void)g_trans_r; (void)g_trans_g; (void)g_trans_b;
    for (py = 0; py < src->h; py++) {
        int dy = y + py;
        if (dy < dst->clip_y1 || dy > dst->clip_y2) continue;
        for (px = 0; px < src->w; px++) {
            int dx = x + px;
            unsigned char c, oc;
            int nr, ng, nb, or_, og, ob;
            if (dx < dst->clip_x1 || dx > dst->clip_x2) continue;
            c = src->line[py][px];
            if (c == MASK_COLOR_8) continue;
            if (g_trans_a >= 255) { dst->line[dy][dx] = c; continue; }
            oc = dst->line[dy][dx];
            mini_allegro_get_palette_rgb(c, &nr, &ng, &nb);
            mini_allegro_get_palette_rgb(oc, &or_, &og, &ob);
            nr = (nr * g_trans_a + or_ * (255 - g_trans_a)) / 255;
            ng = (ng * g_trans_a + og * (255 - g_trans_a)) / 255;
            nb = (nb * g_trans_a + ob * (255 - g_trans_a)) / 255;
            dst->line[dy][dx] = (unsigned char)makecol(nr, ng, nb);
        }
    }
}

void draw_character_ex(BITMAP *dst, BITMAP *src, int x, int y, int color, int bg) {
    int px, py;
    /* Mono-glyph stencil test is pixel != 0 ("lit"), NOT != MASK_COLOR_8 -
     * confirmed directly from font.pcx's own extracted glyph data (every
     * cell uses exactly {0=background, 1=ink}, matching real Allegro's
     * import_bitmap_font_mono(), which tests getpixel()!=0). (The grid
     * font's cell separator is colour 255, unrelated to a glyph's interior.) */
    for (py = 0; py < src->h; py++) {
        int dy = y + py;
        if (dy < dst->clip_y1 || dy > dst->clip_y2) continue;
        for (px = 0; px < src->w; px++) {
            int dx = x + px;
            unsigned char c;
            if (dx < dst->clip_x1 || dx > dst->clip_x2) continue;
            c = src->line[py][px];
            if (c == 0) { if (bg >= 0) dst->line[dy][dx] = (unsigned char)bg; continue; }
            dst->line[dy][dx] = (unsigned char)color;
        }
    }
}

/* ---- fixed point ---- */

fixed ftofix(double x) { return (fixed)(x * 65536.0); }
double fixtof(fixed x) { return (double)x / 65536.0; }
fixed fmul(fixed a, fixed b) { return (fixed)(((long long)a * (long long)b) >> 16); }

static fixed g_sin_table[256];
static int g_sin_ready = 0;

static void ensure_sin_table(void) {
    int i;
    if (g_sin_ready) return;
    for (i = 0; i < 256; i++) {
        g_sin_table[i] = ftofix(sin(i * (2.0 * 3.14159265358979323846) / 256.0));
    }
    g_sin_ready = 1;
}

fixed fsin(fixed x) {
    int i = fixtoi(x) & 255;
    ensure_sin_table();
    return g_sin_table[i];
}

fixed fcos(fixed x) {
    int i = (fixtoi(x) + 64) & 255;
    ensure_sin_table();
    return g_sin_table[i];
}

/* Simple centered rotate+scale via inverse-transform nearest sampling.
 * Only used for the small 32x16 spinning preview bitmap - exact pivot
 * parity with real Allegro's rotate_scaled_sprite was not chased, this is
 * a cosmetic effect with no gameplay impact. */
void rotate_scaled_sprite(BITMAP *dst, BITMAP *src, int x, int y, fixed angle, fixed scale) {
    double a = -fixtof(angle) * (2.0 * 3.14159265358979323846) / 256.0;
    double s = fixtof(scale);
    double ca = cos(a), sa = sin(a);
    int cx = x + src->w / 2;
    int cy = y + src->h / 2;
    int maxr = (int)(((src->w > src->h ? src->w : src->h) * s) + 2);
    int dx, dy;

    for (dy = -maxr; dy <= maxr; dy++) {
        int py = cy + dy;
        if (py < dst->clip_y1 || py > dst->clip_y2) continue;
        for (dx = -maxr; dx <= maxr; dx++) {
            int px = cx + dx;
            double u, v;
            int sxp, syp;
            unsigned char c;
            if (px < dst->clip_x1 || px > dst->clip_x2) continue;
            if (s <= 0.0001) continue;
            u = (dx * ca - dy * sa) / s;
            v = (dx * sa + dy * ca) / s;
            sxp = (int)(u + src->w / 2.0);
            syp = (int)(v + src->h / 2.0);
            if (sxp < 0 || sxp >= src->w || syp < 0 || syp >= src->h) continue;
            c = src->line[syp][sxp];
            if (c == MASK_COLOR_8) continue;
            dst->line[py][px] = c;
        }
    }
}

/* ---- text ---- */

static void draw_text(BITMAP *bp, const FONT *f, int x, int y, int color, int bg, const char *s) {
    int cx = x;
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        BITMAP *g;
        int idx = ch - 32;
        if (idx < 0 || idx >= 224 || !f->glyph[idx]) { cx += 8; continue; }
        g = f->glyph[idx];
        draw_character_ex(bp, g, cx, y, color, bg);
        cx += g->w;
    }
}

int text_length(const FONT *f, const char *s) {
    int w = 0;
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        int idx = ch - 32;
        if (idx < 0 || idx >= 224 || !f->glyph[idx]) { w += 8; continue; }
        w += f->glyph[idx]->w;
    }
    return w;
}

void textprintf_ex(BITMAP *bp, const FONT *f, int x, int y, int color, int bg, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    draw_text(bp, f, x, y, color, bg, buf);
}

void textprintf_centre_ex(BITMAP *bp, const FONT *f, int x, int y, int color, int bg, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    int w;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    w = text_length(f, buf);
    draw_text(bp, f, x - w / 2, y, color, bg, buf);
}

void rectfill(BITMAP *bp, int x1, int y1, int x2, int y2, int color) {
    int x, y;
    for (y = y1; y <= y2; y++)
        for (x = x1; x <= x2; x++) putpixel(bp, x, y, color);
}

void set_color_conversion(int mode) { (void)mode; }

void destroy_font(FONT *f) {
    int i;
    if (!f) return;
    for (i = 0; i < 224; i++) destroy_bitmap(f->glyph[i]);
    free(f);
}
