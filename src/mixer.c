/* Software mixer: one looping/one-shot music stream and a small effect voice pool.
 *
 * Paced by how full the audio ring is: every tick it tops the ring up to FILL_TARGET frames, far below the ring's own limit, so
 * hwaudio_write() always takes everything that was mixed. The music and effect positions therefore only ever move past audio
 * that will be played. (Pacing by wall clock instead let a stall leave a long queue behind, and a refused write skipped part of
 * the music.) */
#include "mini_allegro.h"
#include "mixer.h"
#include "sf3500/hwaudio.h"
#include "stb_vorbis.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILL_TARGET (HWAUDIO_CHUNK * 6)   /* 60 ms */

typedef struct {
    short *pcm;             /* 48kHz mono */
    int frames;             /* length of the whole track */
    volatile int ready;     /* frames decoded so far */
} Track;

static Track g_bgm, g_jingle;
static const Track *g_music_cur = NULL;
static int g_music_pos = 0;
static int g_music_loop = 0;
static int g_music_enabled = 1;
static int g_music_paused = 0;
static int g_wants_bgm = 0;               /* the theme should be playing, whether or not any of it is decoded yet */
static const char *g_bgm_path, *g_jingle_path;

#define MAX_VOICES 8
typedef struct {
    const short *pcm;
    int frames;
    int pos;
    int active;
    int vol; /* 0-255 */
} Voice;
static Voice g_voices[MAX_VOICES];

#define CHUNK_FRAMES 4096

/* Decodes a file to 48kHz mono (the device's speaker is mono), interpolating linearly: the original soundtrack is 44.1kHz
 * stereo. The theme takes several seconds, so t->ready moves forward as it goes and the mixer plays what is there. */
static void load_track(Track *t, const char *path) {
    static short chunk[CHUNK_FRAMES * 2];
    static short mono[CHUNK_FRAMES + 1];
    stb_vorbis *v = NULL;
    stb_vorbis_info info;
    unsigned char *file = NULL;
    long long base = 0;      /* position in the source of mono[0] */
    int have = 0, out = 0, err = 0, total;
    long len;
    FILE *f = fopen(path, "rb");

    if (f) {
        fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
        file = len > 0 ? (unsigned char *)malloc(len) : NULL;
        if (file && fread(file, 1, len, f) == (size_t)len) v = stb_vorbis_open_memory(file, (int)len, &err, NULL);
        fclose(f);
    }
    if (!v) { fprintf(stderr, "mixer: cannot read %s\n", path); free(file); return; }

    info = stb_vorbis_get_info(v);
    total = (int)((long long)stb_vorbis_stream_length_in_samples(v) * HWAUDIO_RATE / info.sample_rate);
    t->pcm = total > 0 ? (short *)malloc((size_t)total * sizeof(short)) : NULL;
    if (t->pcm) {
        t->frames = total;
        while (out < total) {
            int n = stb_vorbis_get_samples_short_interleaved(v, 2, chunk, (CHUNK_FRAMES - have) * 2), i;
            for (i = 0; i < n; i++) mono[have + i] = (short)((chunk[i * 2] + chunk[i * 2 + 1]) / 2);
            have += n;
            if (!have) break;
            while (out < total) {
                long long at = (long long)out * info.sample_rate;
                long long src = at / HWAUDIO_RATE - base;
                int frac = (int)(at % HWAUDIO_RATE), a, b;
                if (src + 1 >= have && n > 0) break;             /* the next source sample is in the next chunk */
                if (src >= have) src = have - 1;
                a = mono[src];
                b = src + 1 < have ? mono[src + 1] : a;
                t->pcm[out++] = (short)(a + (int)((long long)(b - a) * frac / HWAUDIO_RATE));
            }
            __sync_synchronize();
            t->ready = out;
            if (n <= 0) break;
            mono[0] = mono[have - 1];
            base += have - 1;
            have = 1;
        }
        if (out < total) t->frames = out;   /* the file ended early */
    }
    stb_vorbis_close(v);
    free(file);
}

static void *loader(void *unused) {
    (void)unused;
    if (nice(10) == -1) { }   /* Linux: this thread only */
    if (g_jingle_path) load_track(&g_jingle, g_jingle_path);   /* the short one first */
    if (g_bgm_path) load_track(&g_bgm, g_bgm_path);
    fprintf(stderr, "mixer: music decoded\n");
    return NULL;
}

void mixer_init(void) {
    memset(g_voices, 0, sizeof(g_voices));
}

void mixer_load_music(const char *bgm_path, const char *jingle_path) {
    pthread_t thread;
    g_bgm_path = bgm_path;
    g_jingle_path = jingle_path;
    if (pthread_create(&thread, NULL, loader, NULL) == 0) pthread_detach(thread);
    else loader(NULL);
}

static void play_track(const Track *t, int loop) {
    g_music_cur = t;
    g_music_pos = 0;
    g_music_loop = loop;
}

void mixer_restart_bgm(void) {
    g_music_paused = 0;
    g_wants_bgm = 1;
    if (g_music_enabled && g_bgm.ready) play_track(&g_bgm, 1);
    else g_music_cur = NULL;
}

void mixer_stop_music(void) { g_wants_bgm = 0; g_music_cur = NULL; }

void mixer_set_music_enabled(int on) {
    if (on == g_music_enabled) return;
    g_music_enabled = on;
    if (!on) g_music_cur = NULL;
    else if (g_wants_bgm) mixer_restart_bgm();
}

void mixer_set_music_paused(int paused) { g_music_paused = paused; }

static void ensure_voice_mix(SAMPLE *sp) {
    int out_frames, i;
    short *out;
    if (sp->mix_pcm) return;
    out_frames = (int)((long long)sp->len * HWAUDIO_RATE / sp->freq) + 1;
    out = (short *)malloc((size_t)out_frames * 2 * sizeof(short));
    for (i = 0; i < out_frames; i++) {
        long src = (long)((long long)i * sp->freq / HWAUDIO_RATE);
        short v;
        if (src >= sp->len) src = sp->len - 1;
        if (sp->bits == 8) {
            const unsigned char *d8 = (const unsigned char *)sp->data;
            v = (short)(((int)d8[src * (sp->stereo ? 2 : 1)] - 128) << 8);
        } else {
            const short *d16 = (const short *)sp->data;
            v = d16[src * (sp->stereo ? 2 : 1)];
        }
        out[i * 2] = v;
        out[i * 2 + 1] = v;
    }
    sp->mix_pcm = out;
    sp->mix_frames = out_frames;
}

void play_sample(SAMPLE *sp, int vol, int pan, int freq_pct, int loop) {
    int i, slot = -1;
    (void)pan;    /* stereo panning not implemented - cosmetic, every call in
                   * this game uses the same center pan anyway */
    (void)freq_pct; /* always 1000 (native pitch) in this game - see file comment */
    if (!sp) return;
    ensure_voice_mix(sp);
    for (i = 0; i < MAX_VOICES; i++) if (!g_voices[i].active) { slot = i; break; }
    if (slot < 0) slot = 0; /* steal the oldest/first voice rather than drop the new one */
    g_voices[slot].pcm = sp->mix_pcm;
    g_voices[slot].frames = sp->mix_frames;
    g_voices[slot].pos = 0;
    g_voices[slot].vol = vol;
    g_voices[slot].active = 1;
    (void)loop; /* no SFX in this game loops */
}

static short g_mix_buf[FILL_TARGET * 2];

void mixer_service(void) {
    unsigned fill = 0;
    int need, i, v;

    if (!hwaudio_active()) return;
    hwaudio_get_stats(NULL, NULL, &fill);
    need = FILL_TARGET - (int)fill;
    if (need <= 0) return;

    if (!g_music_cur && g_wants_bgm && g_music_enabled && g_bgm.ready) play_track(&g_bgm, 1);

    for (i = 0; i < need; i++) {
        int l = 0, r = 0;

        if (g_music_cur && !g_music_paused && g_music_pos < g_music_cur->ready) {
            l = r = g_music_cur->pcm[g_music_pos];
            if (++g_music_pos >= g_music_cur->frames) {
                if (g_music_loop) g_music_pos = 0;
                else g_music_cur = NULL;
            }
        }

        for (v = 0; v < MAX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            l += (g_voices[v].pcm[g_voices[v].pos * 2] * g_voices[v].vol) / 255;
            r += (g_voices[v].pcm[g_voices[v].pos * 2 + 1] * g_voices[v].vol) / 255;
            if (++g_voices[v].pos >= g_voices[v].frames) g_voices[v].active = 0;
        }

        /* Leave headroom before clamping: music plus several effects at full scale would otherwise clip often. */
        l = l * 3 / 4;
        r = r * 3 / 4;
        if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
        if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
        g_mix_buf[i * 2] = (short)l;
        g_mix_buf[i * 2 + 1] = (short)r;
    }

    hwaudio_write(g_mix_buf, need);
}

/* game.c calls these where the original tracker music changed: position 32 is the level complete part of the tune, position 0
 * the main theme, and stop means the last level has been beaten. */
void ncds_set_position(unsigned long pos) {
    if (pos != 32) mixer_restart_bgm();
    else if (g_music_enabled && g_jingle.ready && g_jingle.ready == g_jingle.frames) {
        g_wants_bgm = 0;
        play_track(&g_jingle, 0);
    }
}

void ncds_stop_music(void) { mixer_stop_music(); }
