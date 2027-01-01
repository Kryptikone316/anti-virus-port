/* Loader for antivirus.dat - a real (uncompressed-outer, LZSS-inner) Allegro
 * 4 datafile. Format confirmed byte-for-byte against the real Allegro 4.4
 * source (src/file.c, src/datafile.c, src/lzss.c) and verified by actually
 * decompressing every object in the real antivirus.dat and checking the
 * result against the expected PCX/RIFF/ANI magic bytes - see the port's
 * notes for the extraction script. Layout:
 *   [4B F_NOPACK_MAGIC "slh."] [4B "ALL."] [4B object count]
 *   per object: either
 *     DAT_PROPERTY('prop') [4B subtype tag] [4B size] [size bytes]  (attaches
 *       to the next real object - we only care about DAT_NAME ('NAME'))
 *   or
 *     [4B type tag, e.g. "PCX ", "WAV ", "ANI\x15"]
 *     [4B size1][4B size2 (signed)]
 *       size2 >= 0: stored raw, size1==size2 bytes follow verbatim
 *       size2 <  0: LZSS compressed, size1 = compressed bytes that follow,
 *                   -size2 = real decompressed length
 * Every PCX/WAV object's decompressed bytes are a byte-exact standard
 * PCX/RIFF-WAVE file (this game's assets were never converted to Allegro's
 * own native bitmap/sample format, just kept "original format" and LZSS
 * packed) - so once decompressed we hand them to a plain PCX/WAV decoder,
 * no Allegro-specific bitmap format needed at all.
 */
#include "mini_allegro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- LZSS -- */

#define LZSS_N 4096
#define LZSS_F 18
#define LZSS_THRESHOLD 2

static unsigned char *lzss_decompress(const unsigned char *src, int srclen, int dstlen) {
    unsigned char *text_buf = (unsigned char *)malloc(LZSS_N + LZSS_F - 1);
    unsigned char *out = (unsigned char *)malloc(dstlen);
    int r = LZSS_N - LZSS_F;
    int pos = 0, outlen = 0;
    unsigned flags = 0;

    if (!text_buf || !out) { free(text_buf); free(out); return NULL; }
    memset(text_buf, 0, LZSS_N + LZSS_F - 1);

    while (outlen < dstlen) {
        int c;
        flags >>= 1;
        if ((flags & 256) == 0) {
            if (pos >= srclen) break;
            c = src[pos++];
            flags = (unsigned)c | 0xFF00u;
        }
        if (flags & 1) {
            if (pos >= srclen) break;
            c = src[pos++];
            text_buf[r++] = (unsigned char)c;
            r &= (LZSS_N - 1);
            out[outlen++] = (unsigned char)c;
        } else {
            int i, j, k;
            if (pos + 1 >= srclen) break;
            i = src[pos++];
            j = src[pos++];
            i |= ((j & 0xF0) << 4);
            j = (j & 0x0F) + LZSS_THRESHOLD;
            for (k = 0; k <= j && outlen < dstlen; k++) {
                c = text_buf[(i + k) & (LZSS_N - 1)];
                text_buf[r++] = (unsigned char)c;
                r &= (LZSS_N - 1);
                out[outlen++] = (unsigned char)c;
            }
        }
    }
    free(text_buf);
    return out;
}

/* --------------------------------------------------------- datafile index -- */

#define DAT_TAG(a,b,c,d) (((unsigned)(unsigned char)(a) << 24) | ((unsigned)(unsigned char)(b) << 16) | \
                           ((unsigned)(unsigned char)(c) << 8) | (unsigned)(unsigned char)(d))
#define DAT_PROPERTY_TAG DAT_TAG('p','r','o','p')
#define DAT_NAME_TAG     DAT_TAG('N','A','M','E')

typedef struct {
    char name[64];
    long data_off;   /* offset of the raw/compressed payload, in g_dat_buf */
    int size1, size2;
} DatEntry;

static unsigned char *g_dat_buf = NULL;
static long g_dat_len = 0;
static DatEntry *g_entries = NULL;
static int g_entry_count = 0;

static unsigned rd32(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | (unsigned)p[3];
}

/* The game always refers to assets as ".../antivirus.dat#member" - we don't
 * care about the directory prefix at all, just open the player's copy of the
 * datafile in gamedata/. */
#define DAT_PATH "gamedata/antivirus.dat"

static int ensure_dat_loaded(void) {
    FILE *f;
    long pos;
    unsigned magic1, magic2, count;
    int c;

    if (g_dat_buf) return 1;

    f = fopen(DAT_PATH, "rb");
    if (!f) { fprintf(stderr, "datafile: cannot open %s\n", DAT_PATH); return 0; }
    fseek(f, 0, SEEK_END);
    g_dat_len = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_dat_buf = (unsigned char *)malloc(g_dat_len);
    if (!g_dat_buf || fread(g_dat_buf, 1, g_dat_len, f) != (size_t)g_dat_len) {
        fprintf(stderr, "datafile: read failed\n");
        fclose(f);
        return 0;
    }
    fclose(f);

    pos = 0;
    magic1 = rd32(g_dat_buf + pos); pos += 4;
    magic2 = rd32(g_dat_buf + pos); pos += 4;
    if (magic1 != 0x736C682Eu || magic2 != DAT_TAG('A','L','L','.')) {
        fprintf(stderr, "datafile: bad header\n");
        return 0;
    }
    count = rd32(g_dat_buf + pos); pos += 4;

    g_entries = (DatEntry *)malloc(sizeof(DatEntry) * count);
    g_entry_count = 0;

    {
        char pending_name[64];
        pending_name[0] = 0;

        for (c = 0; c < (int)count; ) {
            unsigned type = rd32(g_dat_buf + pos); pos += 4;
            if (type == DAT_PROPERTY_TAG) {
                unsigned subtype = rd32(g_dat_buf + pos); pos += 4;
                unsigned size = rd32(g_dat_buf + pos); pos += 4;
                if (subtype == DAT_NAME_TAG) {
                    unsigned n = size < sizeof(pending_name) - 1 ? size : sizeof(pending_name) - 1;
                    memcpy(pending_name, g_dat_buf + pos, n);
                    pending_name[n] = 0;
                }
                pos += size;
            } else {
                int size1 = (int)rd32(g_dat_buf + pos); pos += 4;
                int size2 = (int)rd32(g_dat_buf + pos); pos += 4;
                DatEntry *e = &g_entries[g_entry_count++];
                strncpy(e->name, pending_name, sizeof(e->name) - 1);
                e->name[sizeof(e->name) - 1] = 0;
                e->data_off = pos;
                e->size1 = size1;
                e->size2 = size2;
                pos += (size2 < 0) ? size1 : size1;
                pending_name[0] = 0;
                c++;
            }
        }
    }

    return 1;
}

/* Returns a freshly malloc'd decompressed buffer; caller frees. */
static unsigned char *find_and_decompress(const char *member, int *out_len) {
    int i;
    if (!ensure_dat_loaded()) return NULL;
    for (i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].name, member) == 0) {
            DatEntry *e = &g_entries[i];
            if (e->size2 < 0) {
                int raw_len = -e->size2;
                unsigned char *out = lzss_decompress(g_dat_buf + e->data_off, e->size1, raw_len);
                if (out_len) *out_len = raw_len;
                return out;
            } else {
                unsigned char *out = (unsigned char *)malloc(e->size1);
                if (out) memcpy(out, g_dat_buf + e->data_off, e->size1);
                if (out_len) *out_len = e->size1;
                return out;
            }
        }
    }
    fprintf(stderr, "datafile: member not found: %s\n", member);
    return NULL;
}

static const char *member_of(const char *fn) {
    const char *h = strrchr(fn, '#');
    return h ? h + 1 : fn;
}

/* ------------------------------------------------------------ pack_fopen -- */

PACKFILE *pack_fopen(const char *fn, const char *mode) {
    unsigned char *buf;
    int len;
    PACKFILE *pf;
    (void)mode;
    buf = find_and_decompress(member_of(fn), &len);
    if (!buf) return NULL;
    pf = (PACKFILE *)malloc(sizeof(PACKFILE));
    pf->buf = buf;
    pf->len = len;
    pf->pos = 0;
    return pf;
}

void pack_fclose(PACKFILE *f) {
    if (!f) return;
    free((void *)f->buf);
    free(f);
}

int pack_fread(void *p, int n, PACKFILE *f) {
    int avail = f->len - f->pos;
    int take = n < avail ? n : avail;
    if (take <= 0) return 0;
    memcpy(p, f->buf + f->pos, take);
    f->pos += take;
    return take;
}

int pack_getc(PACKFILE *f) {
    if (f->pos >= f->len) return -1;
    return f->buf[f->pos++];
}

int pack_putc(int c, PACKFILE *f) { (void)f; return c; }
int pack_fwrite(const void *p, int n, PACKFILE *f) { (void)p; (void)f; return n; }
long pack_iputl(long l, PACKFILE *f) { (void)f; return l; }

long pack_igetl(PACKFILE *f) {
    unsigned char b[4];
    if (f->pos + 4 > f->len) return -1;
    memcpy(b, f->buf + f->pos, 4);
    f->pos += 4;
    /* Allegro's intel (little-endian) getl */
    return (long)((unsigned)b[0] | ((unsigned)b[1] << 8) | ((unsigned)b[2] << 16) | ((unsigned)b[3] << 24));
}

/* ----------------------------------------------------------------- PCX -- */

static BITMAP *decode_pcx(const unsigned char *d, int len, PALETTE pal) {
    int xmin, ymin, xmax, ymax, w, h, bytes_per_line, nplanes, rowraw;
    BITMAP *bp;
    int y;
    const unsigned char *p;

    if (len < 128 || d[0] != 0x0A) return NULL;

    xmin = d[4] | (d[5] << 8);
    ymin = d[6] | (d[7] << 8);
    xmax = d[8] | (d[9] << 8);
    ymax = d[10] | (d[11] << 8);
    nplanes = d[65];
    bytes_per_line = d[66] | (d[67] << 8);
    w = xmax - xmin + 1;
    h = ymax - ymin + 1;
    if (w <= 0 || h <= 0 || bytes_per_line <= 0) return NULL;
    if (nplanes != 1 && nplanes != 3) { fprintf(stderr, "pcx: unsupported NPlanes=%d\n", nplanes); return NULL; }

    bp = create_bitmap(w, h);
    if (!bp) return NULL;

    /* NPlanes==3 is a 24-bit RGB PCX (antivirus.dat's backdrop.pcx is one -
     * everything else in this game is NPlanes==1, palette-indexed). Real
     * Allegro's load_pcx quantizes a truecolor source down to whatever
     * color depth is currently active when loading into an 8bpp game - we
     * do the same here, against whatever palette is already active (the
     * virus .ani loads, earlier in main.c's init order, are what actually
     * establish it - same real Allegro behavior, not a workaround). */
    rowraw = bytes_per_line * nplanes;
    p = d + 128;
    for (y = 0; y < h; y++) {
        int x = 0;
        unsigned char row[2048];
        int rowlen = rowraw < (int)sizeof(row) ? rowraw : (int)sizeof(row);
        while (x < rowlen && (p - d) < len) {
            unsigned char b = *p++;
            if ((b & 0xC0) == 0xC0) {
                int count = b & 0x3F;
                unsigned char val = *p++;
                while (count-- > 0 && x < rowlen) row[x++] = val;
            } else {
                row[x++] = b;
            }
        }
        if (nplanes == 1) {
            memcpy(bp->line[y], row, w < bytes_per_line ? w : bytes_per_line);
        } else {
            int px;
            for (px = 0; px < w; px++) {
                int r = row[px];
                int g = row[bytes_per_line + px];
                int b2 = row[bytes_per_line * 2 + px];
                bp->line[y][px] = (unsigned char)makecol(r, g, b2);
            }
        }
    }

    if (pal) {
        if (len >= 769 && d[len - 769] == 0x0C) {
            const unsigned char *pp = d + len - 768;
            int i;
            for (i = 0; i < 256; i++) {
                pal[i].r = pp[i * 3 + 0];
                pal[i].g = pp[i * 3 + 1];
                pal[i].b = pp[i * 3 + 2];
            }
        } else {
            memset(pal, 0, sizeof(PALETTE));
        }
    }

    return bp;
}

BITMAP *load_pcx(const char *fn, PALETTE pal) {
    int len;
    unsigned char *buf = find_and_decompress(member_of(fn), &len);
    BITMAP *bp;
    if (!buf) return NULL;
    bp = decode_pcx(buf, len, pal);
    free(buf);
    return bp;
}

/* ----------------------------------------------------------------- WAV -- */

static unsigned rd32le(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}
static unsigned rd16le(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static SAMPLE *decode_wav(const unsigned char *d, int len) {
    long off = 12;
    int channels = 1, bits = 8, rate = 44100;
    const unsigned char *data_ptr = NULL;
    unsigned data_size = 0;
    SAMPLE *sp;

    if (len < 12 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return NULL;

    while (off + 8 <= len) {
        unsigned csize = rd32le(d + off + 4);
        if (memcmp(d + off, "fmt ", 4) == 0) {
            channels = rd16le(d + off + 8 + 2);
            rate = rd32le(d + off + 8 + 4);
            bits = rd16le(d + off + 8 + 14);
        } else if (memcmp(d + off, "data", 4) == 0) {
            data_ptr = d + off + 8;
            data_size = csize;
            break;
        }
        off += 8 + csize + (csize & 1);
    }
    if (!data_ptr) return NULL;

    sp = (SAMPLE *)malloc(sizeof(SAMPLE));
    sp->bits = bits;
    sp->stereo = (channels > 1) ? 1 : 0;
    sp->freq = rate;
    sp->len = (int)(data_size / ((bits / 8) * channels));
    sp->data = malloc(data_size);
    memcpy(sp->data, data_ptr, data_size);
    sp->mix_pcm = NULL;
    sp->mix_frames = 0;
    return sp;
}

SAMPLE *load_wav(const char *fn) {
    int len;
    unsigned char *buf = find_and_decompress(member_of(fn), &len);
    SAMPLE *sp;
    if (!buf) return NULL;
    sp = decode_wav(buf, len);
    free(buf);
    return sp;
}

void destroy_sample(SAMPLE *sp) {
    if (!sp) return;
    free(sp->data);
    free(sp->mix_pcm);
    free(sp);
}

/* ---------------------------------------------------------------- FONT -- */
/* Classic Allegro grid-font extraction (src/fontbmp.c, font_find_character /
 * import_bitmap_font_color): glyphs are separated by an L-shaped border of
 * mask color (255). We always extract "color" style (copy each cell into
 * its own small BITMAP) - draw_character_ex() already recolors any non-255
 * pixel to the caller's requested color, which gives the same mono-font
 * tint behavior the game relies on (it draws the same text twice, once in
 * black then once in white, for a drop-shadow effect). */

static int font_find_character(BITMAP *bmp, int *x, int *y, int *w, int *h) {
    while (getpixel(bmp, *x, *y) != 255 ||
           getpixel(bmp, *x + 1, *y) != 255 ||
           getpixel(bmp, *x, *y + 1) != 255 ||
           getpixel(bmp, *x + 1, *y + 1) == 255) {
        (*x)++;
        if (*x >= bmp->w) {
            *x = 0;
            (*y)++;
            if (*y >= bmp->h) { *w = 0; *h = 0; return 0; }
        }
    }
    *w = 0;
    while (getpixel(bmp, *x + *w + 1, *y) == 255 &&
           getpixel(bmp, *x + *w + 1, *y + 1) != 255 &&
           *x + *w + 1 <= bmp->w)
        (*w)++;
    *h = 0;
    while (getpixel(bmp, *x, *y + *h + 1) == 255 &&
           getpixel(bmp, *x + 1, *y + *h + 1) != 255 &&
           *y + *h + 1 <= bmp->h)
        (*h)++;
    return (*w > 0 && *h > 0);
}

static FONT *grab_font_from_bitmap(BITMAP *bmp) {
    FONT *f = (FONT *)malloc(sizeof(FONT));
    int x = 0, y = 0, w, h, i;
    memset(f, 0, sizeof(FONT));
    for (i = 0; i < 224; i++) {
        if (!font_find_character(bmp, &x, &y, &w, &h)) break;
        f->glyph[i] = create_bitmap(w, h);
        blit(bmp, f->glyph[i], x + 1, y + 1, 0, 0, w, h);
        x += w;
    }
    return f;
}

FONT *load_font(const char *fn, PALETTE pal, void *param) {
    BITMAP *bmp = load_pcx(fn, pal);
    FONT *f;
    (void)param;
    if (!bmp) return NULL;
    f = grab_font_from_bitmap(bmp);
    destroy_bitmap(bmp);
    return f;
}
