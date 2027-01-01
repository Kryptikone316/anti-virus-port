/* Minimal Allegro-4 API subset, reimplemented from scratch for the SF3500
 * port (no real Allegro anywhere in this build). Covers exactly the calls
 * antivirus's own game logic (board.c/pill.c/game.c/animate.c) makes -
 * see the port's README for the audit that produced this list.
 *
 * Single global 8bpp palette-indexed color model, same as the original
 * engine actually ran (confirmed: load_pcx is always called with pal=NULL
 * in antivirus.cpp, and only load_ani_fp's set_palette() calls ever
 * activate a palette - every PCX asset in antivirus.dat was authored
 * against that one shared palette). Final RGB565 conversion happens once,
 * at present time, same pattern as the TinySTG port.
 */
#ifndef MINI_ALLEGRO_H
#define MINI_ALLEGRO_H

/* Real Allegro's monolithic <allegro.h> transitively pulls in the standard
 * headers (NULL, malloc, memcpy, ...) that game code written against it
 * tends to rely on without including directly - animate.c is exactly that
 * case (only #includes <allegro.h> and "animate.h", uses NULL/malloc/free
 * unguarded). Keep that same transitive-include convention here instead of
 * patching the original game source. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- palette / color ---- */

typedef struct { unsigned char r, g, b; } RGB;
typedef RGB PALETTE[256];

/* As in Allegro: palette index 0 (magenta in this game) is the transparent colour of 8 bit sprites. */
#define MASK_COLOR_8 0

int makecol(int r, int g, int b);
void set_palette(PALETTE pal);
void get_palette(PALETTE pal);
void mini_allegro_get_palette_rgb(int index, int *r, int *g, int *b);

/* ---- bitmaps ---- */

typedef struct BITMAP {
    int w, h;
    unsigned char *pixels;   /* w*h bytes, owned */
    unsigned char **line;    /* h row pointers into pixels */
    int clip_x1, clip_y1, clip_x2, clip_y2; /* inclusive */
} BITMAP;

BITMAP *create_bitmap(int w, int h);
BITMAP *create_bitmap_ex(int bpp, int w, int h); /* bpp ignored - always 8bpp */
void destroy_bitmap(BITMAP *bp);
void clear_bitmap(BITMAP *bp);
void clear_to_color(BITMAP *bp, int color);
void set_clip_rect(BITMAP *bp, int x1, int y1, int x2, int y2);

void blit(BITMAP *src, BITMAP *dst, int sx, int sy, int dx, int dy, int w, int h);
void draw_sprite(BITMAP *dst, BITMAP *src, int x, int y);
void draw_trans_sprite(BITMAP *dst, BITMAP *src, int x, int y);
void draw_character_ex(BITMAP *dst, BITMAP *src, int x, int y, int color, int bg);
void set_trans_blender(int r, int g, int b, int a);

void putpixel(BITMAP *bp, int x, int y, int color);
int getpixel(BITMAP *bp, int x, int y);

/* ---- fixed point + rotate (only used for the spinning preview bottle) ---- */

typedef int fixed;
#define itofix(x) ((fixed)(x) << 16)
#define fixtoi(x) (((x) + 0x8000) >> 16)
fixed ftofix(double x);
double fixtof(fixed x);
fixed fmul(fixed a, fixed b);
fixed fsin(fixed x); /* x in Allegro's 256-units-per-turn convention */
fixed fcos(fixed x);

void rotate_scaled_sprite(BITMAP *dst, BITMAP *src, int x, int y, fixed angle, fixed scale);

/* ---- samples ---- */

typedef struct {
    int bits;     /* 8 or 16 */
    int stereo;   /* 0 or 1 */
    int freq;     /* native rate, Hz */
    int len;      /* length in frames */
    void *data;   /* raw PCM, native format */
    short *mix_pcm;  /* lazily-built 48kHz stereo S16 version, owned by mixer.c */
    int mix_frames;
} SAMPLE;

void play_sample(SAMPLE *sp, int vol, int pan, int freq_pct, int loop);
void destroy_sample(SAMPLE *sp);

/* ---- fonts / text ---- */

typedef struct {
    BITMAP *glyph[224]; /* index 0 == ASCII 32 (space) */
} FONT;

void destroy_font(FONT *f);
void textprintf_ex(BITMAP *bp, const FONT *f, int x, int y, int color, int bg, const char *fmt, ...);
void textprintf_centre_ex(BITMAP *bp, const FONT *f, int x, int y, int color, int bg, const char *fmt, ...);
int text_length(const FONT *f, const char *s);
void rectfill(BITMAP *bp, int x1, int y1, int x2, int y2, int color);

/* ---- memory-backed PACKFILE (only used by animate.c's load_ani path) ---- */

typedef struct {
    const unsigned char *buf;
    int len;
    int pos;
} PACKFILE;

PACKFILE *pack_fopen(const char *fn, const char *mode);
void pack_fclose(PACKFILE *f);
int pack_fread(void *p, int n, PACKFILE *f);
int pack_getc(PACKFILE *f);
long pack_igetl(PACKFILE *f);

/* Write-side stubs - animate.c's save_ani()/save_ani_fp() reference these
 * but nothing in the game ever calls save_ani (confirmed: only load_ani is
 * used), and our PACKFILE is a read-only memory view, so these just need
 * to exist for the linker. */
int pack_putc(int c, PACKFILE *f);
int pack_fwrite(const void *p, int n, PACKFILE *f);
long pack_iputl(long l, PACKFILE *f);

/* ---- asset loaders (resolve "antivirus.dat#member" paths) ---- */

BITMAP *load_pcx(const char *fn, PALETTE pal);
SAMPLE *load_wav(const char *fn);
FONT *load_font(const char *fn, PALETTE pal, void *param);

/* No-op: our load_pcx never does any color-depth conversion (single global
 * 8bpp palette model throughout - see this header's top comment), so the
 * conversion-mode toggle board.c brackets its load_pcx() call with has
 * nothing to do. */
#define COLORCONV_NONE  0
#define COLORCONV_TOTAL 1
void set_color_conversion(int mode);

/* Real engine hooks game.c calls directly to control the background music
 * module (position 32 = the level-complete section of the tune, position 0
 * = restart the main theme, stop = game truly over) - implemented in
 * mixer.c against our pre-rendered OGG tracks instead of a live XM/DUMB
 * player (this source tree ships with NCDS_DUMB undefined, so the real
 * upstream Linux build never played any tracker music at all; these calls
 * were dead on arrival there - we wire them to something real instead). */
void ncds_set_position(unsigned long pos);
void ncds_stop_music(void);

#ifdef __cplusplus
}
#endif

#endif
