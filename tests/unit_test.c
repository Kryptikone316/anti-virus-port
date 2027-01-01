/* Host tests of the mixer and the save file: tests/run_unit_tests.sh <gamedata folder> */
#include "../src/mixer.c"
#include "../src/store.h"

#include <assert.h>

/* A stand-in audio ring: counts what it is given and lets the test play some of it. */
static unsigned ring_fill;
static long written, refused;
static short last_write[HWAUDIO_RING_SOFT_CAP * 2];
static int last_count;
int hwaudio_active(void) { return 1; }
void hwaudio_get_stats(unsigned *u, unsigned *d, unsigned *fill) { (void)u; (void)d; *fill = ring_fill; }
int hwaudio_write(const short *buf, int n) {
    int room = (int)HWAUDIO_RING_SOFT_CAP - (int)ring_fill, take = n < room ? n : room;
    memcpy(last_write, buf, (size_t)take * 4);
    last_count = take; ring_fill += take; written += take; refused += n - take;
    return take;
}
static void play(unsigned n) { ring_fill -= n < ring_fill ? n : ring_fill; }

/* The same conversion done in one go, to check the chunked one against. */
static short *reference(const char *path, int *frames) {
    FILE *f = fopen(path, "rb"); long len; unsigned char *buf; short *raw, *out; int ch, rate, n, i;
    assert(f); fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc(len); assert(fread(buf, 1, len, f) == (size_t)len); fclose(f);
    n = stb_vorbis_decode_memory(buf, (int)len, &ch, &rate, &raw); assert(n > 0);
    *frames = (int)((long long)n * HWAUDIO_RATE / rate); out = malloc(*frames * 2);
    for (i = 0; i < *frames; i++) {
        long long at = (long long)i * rate; int src = (int)(at / HWAUDIO_RATE), frac = (int)(at % HWAUDIO_RATE);
        int next = src + 1 < n ? src + 1 : src, a = raw[src * ch], b = raw[next * ch];
        if (ch >= 2) { a = (a + raw[src * ch + 1]) / 2; b = (b + raw[next * ch + 1]) / 2; }
        out[i] = (short)(a + (int)((long long)(b - a) * frac / HWAUDIO_RATE));
    }
    free(buf); free(raw); return out;
}

static void check_decode(const char *path, Track *t) {
    int frames, i, bad = 0, worst = 0;
    short *ref = reference(path, &frames);
    load_track(t, path);
    printf("%s: %d frames, reference %d\n", path, t->frames, frames);
    assert(t->frames == frames && t->ready == frames);
    for (i = 0; i < frames; i++) {
        int d = abs(t->pcm[i] - ref[i]);
        if (d) bad++;
        if (d > worst) worst = d;
    }
    printf("  %d samples differ, largest difference %d\n", bad, worst);
    assert(bad == 0);
    free(ref);
}

static void run_ticks(int n) { int i; for (i = 0; i < n; i++) { play(800); mixer_service(); } }

static void test_mixer(const char *dir) {
    char bgm[512], jingle[512];
    int at, i;
    long before;
    snprintf(bgm, sizeof(bgm), "%s/01 - Chill Remix.ogg", dir);
    snprintf(jingle, sizeof(jingle), "%s/02 - Level Complete.ogg", dir);
    check_decode(jingle, &g_jingle);
    check_decode(bgm, &g_bgm);

    mixer_restart_bgm();
    mixer_service();
    run_ticks(600);
    /* Nothing refused, and the music has moved on by exactly what the ring took. */
    assert(refused == 0 && g_music_pos == written && ring_fill == FILL_TARGET);

    /* A stall: the ring runs dry, and the next tick tops it up without skipping. */
    play(ring_fill);
    mixer_service();
    assert(refused == 0 && g_music_pos == written && ring_fill == FILL_TARGET);

    /* Pause holds the place; effects still sound. */
    mixer_set_music_paused(1);
    at = g_music_pos;
    run_ticks(100);
    assert(g_music_pos == at);
    for (i = 0; i < last_count * 2; i++) assert(last_write[i] == 0);
    {
        static short d[100]; SAMPLE s; memset(&s, 0, sizeof(s));
        for (i = 0; i < 100; i++) d[i] = 10000;
        s.bits = 16; s.freq = 48000; s.len = 100; s.data = d;
        play_sample(&s, 255, 127, 1000, 0);
        play(800); mixer_service();
        assert(last_write[0] == 7500);
        run_ticks(2);
        free(s.mix_pcm);
    }
    mixer_set_music_paused(0);
    run_ticks(1);
    assert(g_music_pos > at);

    /* Level complete tune, then the theme again from the start. */
    ncds_set_position(32);
    assert(g_music_cur == &g_jingle && g_music_pos == 0);
    run_ticks(400);
    assert(g_music_cur == NULL);                       /* played once; the theme does not come back by itself */
    ncds_set_position(0);
    assert(g_music_cur == &g_bgm && g_music_pos == 0);

    /* Music off and on; game over silences it even while it is switched on. */
    mixer_set_music_enabled(0);
    assert(g_music_cur == NULL);
    ncds_set_position(32);
    assert(g_music_cur == NULL);
    mixer_set_music_enabled(1);
    mixer_restart_bgm();
    assert(g_music_cur == &g_bgm);
    mixer_stop_music();
    before = written;
    run_ticks(10);
    assert(g_music_cur == NULL && written > before);
    puts("mixer: ok");
}

static void test_store(void) {
    const char *path = "store_test.txt";
    Store a, b;
    FILE *f;
    store_load(&a, "no-such-file");
    assert(a.level == 1 && a.difficulty == 1 && a.aid == 1 && a.plain_virus == 0 && a.music == 1 && a.best[1] == 0);
    a.level = 20; a.difficulty = 2; a.aid = 0; a.plain_virus = 1; a.music = 0;
    assert(store_record(&a, 500) == 1 && store_record(&a, 500) == 0 && store_record(&a, 400) == 0 && a.best[2] == 500);
    assert(store_save(&a, path));
    store_load(&b, path);
    assert(!memcmp(&a, &b, sizeof(a)));
    f = fopen(path, "w"); fputs("level=99\ndifficulty=-1\nbest_easy=7\njunk\naid=\n", f); fclose(f);
    store_load(&b, path);
    assert(b.level == 1 && b.difficulty == 1 && b.best[0] == 7 && b.aid == 0);
    remove(path);
    puts("store: ok");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    test_mixer(argv[1]);
    test_store();
    return 0;
}
