/* Test stand-in for src/sf3500/joykey.c: plays the pad script in $PAD_SCRIPT. Each line is "<read number> [BUTTON ...]" and
 * gives the buttons held from that call of joykey_read() on; the main loop reads once a tick. */
#include "sf3500/joykey.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const names[JK_COUNT] = { "LEFT", "RIGHT", "UP", "DOWN", "A", "B", "L1", "R1", "X", "Y", "START", "SELECT" };
static FILE *script;
static long reads, next_at = -1;
static unsigned held, next_held;

static void read_line(void) {
    char line[128], *tok;
    next_at = -1;
    while (script && fgets(line, sizeof(line), script)) {
        int i;
        tok = strtok(line, " \r\n");
        if (!tok || tok[0] == '#') continue;
        next_at = atol(tok);
        next_held = 0;
        while ((tok = strtok(NULL, " \r\n")) != NULL)
            for (i = 0; i < JK_COUNT; i++) if (!strcmp(tok, names[i])) next_held |= 1u << i;
        return;
    }
}

void joykey_init(void) {
    const char *p = getenv("PAD_SCRIPT");
    if (p) script = fopen(p, "r");
    read_line();
}

unsigned int joykey_read(void) {
    reads++;
    while (next_at >= 0 && reads >= next_at) { held = next_held; read_line(); }
    return held;
}
