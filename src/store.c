#include "store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void store_defaults(Store *s) {
    memset(s, 0, sizeof(*s));
    s->level = 1;
    s->difficulty = 1;
    s->aid = 1;
    s->music = 1;
}

static int in_range(long v, long lo, long hi, int fallback) {
    return v >= lo && v <= hi ? (int)v : fallback;
}

void store_load(Store *s, const char *path) {
    char line[64];
    FILE *f;

    store_defaults(s);
    f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        long v;
        if (!eq) continue;
        *eq = '\0';
        v = strtol(eq + 1, NULL, 10);
        if (!strcmp(line, "level")) s->level = in_range(v, 1, STORE_LEVELS, s->level);
        else if (!strcmp(line, "difficulty")) s->difficulty = in_range(v, 0, STORE_DIFFICULTIES - 1, s->difficulty);
        else if (!strcmp(line, "aid")) s->aid = in_range(v, 0, 1, s->aid);
        else if (!strcmp(line, "plain_virus")) s->plain_virus = in_range(v, 0, 1, s->plain_virus);
        else if (!strcmp(line, "music")) s->music = in_range(v, 0, 1, s->music);
        else if (!strcmp(line, "best_easy")) s->best[0] = in_range(v, 0, 999999999, 0);
        else if (!strcmp(line, "best_medium")) s->best[1] = in_range(v, 0, 999999999, 0);
        else if (!strcmp(line, "best_hard")) s->best[2] = in_range(v, 0, 999999999, 0);
    }
    fclose(f);
}

/* Written beside the old file and renamed over it, so that switching the device off part way keeps one good copy. */
int store_save(const Store *s, const char *path) {
    char tmp[512];
    FILE *f;
    int ok;

    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "w");
    if (!f) return 0;
    ok = fprintf(f, "level=%d\ndifficulty=%d\naid=%d\nplain_virus=%d\nmusic=%d\nbest_easy=%d\nbest_medium=%d\nbest_hard=%d\n",
                 s->level, s->difficulty, s->aid, s->plain_virus, s->music, s->best[0], s->best[1], s->best[2]) > 0;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) { fprintf(stderr, "store: could not save %s\n", path); remove(tmp); }
    return ok;
}

int store_record(Store *s, int score) {
    if (score <= s->best[s->difficulty]) return 0;
    s->best[s->difficulty] = score;
    return 1;
}
