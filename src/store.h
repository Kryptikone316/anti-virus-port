/* The options on the title screen and the best score for each difficulty, kept in save.txt in the port folder. */
#ifndef AV_STORE_H
#define AV_STORE_H

#define STORE_LEVELS       20
#define STORE_DIFFICULTIES 3   /* easy, medium, hard */

typedef struct {
    int level;        /* starting level, 1..STORE_LEVELS */
    int difficulty;   /* 0..2 */
    int aid;          /* 1 = show where the pill will land */
    int plain_virus;  /* 1 = the plain virus graphics */
    int music;        /* 1 = music on */
    int best[STORE_DIFFICULTIES];
} Store;

void store_defaults(Store *s);                    /* the original game's default options, no scores */
void store_load(Store *s, const char *path);      /* defaults for anything missing or out of range */
int  store_save(const Store *s, const char *path);
int  store_record(Store *s, int score);           /* 1 if score is a new best for the current difficulty */

#endif
