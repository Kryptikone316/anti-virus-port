/* Host program for Anti-Virus on the Datafrog SF3500.
 *
 * The original release is a plugin for Todd Cope's "Game Factory" program, which is not available. This file does what that
 * program and antivirus.cpp did around the game: load the assets, offer the game's options, run it at 60 ticks a second, and
 * handle pause, game over and the high scores. The game logic itself (board.c, pill.c, game.c, animate.c, control.c) is built
 * unmodified from the original release; see fetch_source.sh. */
#include "includes.h"
#include "font5x7.h"
#include "mixer.h"
#include "notice.h"
#include "store.h"
#include "sf3500/hwdisp.h"
#include "sf3500/hwaudio.h"
#include "sf3500/joykey.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CANVAS_W 640
#define CANVAS_H 480
#define TICK_HZ  60

#define SAVE_PATH "save.txt"
#define DATA_DIR  "gamedata/"

#define BIT(k) (1u << (k))
#define OVER_INPUT_DELAY 45   /* ticks before the game over screen listens, so a press meant for the last pill is not a choice */
#define REPEAT_AFTER 24
#define REPEAT_EVERY 5

enum { SCREEN_TITLE, SCREEN_PLAY, SCREEN_PAUSE, SCREEN_OVER };
enum { ROW_START, ROW_LEVEL, ROW_DIFFICULTY, ROW_AID, ROW_VIRUS, ROW_MUSIC, ROW_QUIT, ROW_COUNT };

static const char *const difficulty_name[STORE_DIFFICULTIES] = { "EASY", "MEDIUM", "HARD" };

static THEME av_theme;
static GAME  av_game;
static FONT *av_font;
static ANIMATION *virus_character[3], *virus_plain[3];
static Store store;

static int screen = SCREEN_TITLE;
static int title_row = ROW_START;
static int pause_row = 0, over_row = 0;
static int over_ticks = 0, over_won = 0, over_new_best = 0;
static int have_music = 0;
static int quit = 0;
static unsigned long ticks = 0;
static unsigned blocked = 0;   /* buttons held since a screen change; ignored by the game until released */

static int color_back, color_edge, color_text, color_dim, color_mark, color_black;

/* ---- assets ---- */

static int init_assets(void) {
    static const char *const pill_order[5] = { "4", "0", "2", "1", "3" };
    static const char *const colour[3] = { "red", "yellow", "blue" };
    static const char *const sound[THEME_SOUND_TYPES] = { "move", "rotate", "land", "match", "kill", "levelup", "pause" };
    PALETTE pal;
    char name[64];
    int i, j;

    av_theme.block[0] = create_bitmap(8, 8);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 5; j++) {
            snprintf(name, sizeof(name), "antivirus.dat#pill_%s%s.pcx", colour[i], pill_order[j]);
            av_theme.block[1 + i * 5 + j] = load_pcx(name, NULL);
        }
    /* The plain set first: loading an animation also selects its palette, and the character set is the one the original used. */
    for (i = 0; i < 3; i++) {
        snprintf(name, sizeof(name), "antivirus.dat#virus_%s_os.ani", colour[i]);
        virus_plain[i] = load_ani(name, pal);
    }
    for (i = 0; i < 3; i++) {
        snprintf(name, sizeof(name), "antivirus.dat#virus_%s.ani", colour[i]);
        virus_character[i] = load_ani(name, pal);
    }
    av_theme.backdrop = load_pcx("antivirus.dat#backdrop.pcx", NULL);
    for (i = 0; i < THEME_SOUND_TYPES; i++) {
        snprintf(name, sizeof(name), "antivirus.dat#%s.wav", sound[i]);
        av_theme.sound[i] = load_wav(name);
    }
    av_font = load_font("antivirus.dat#font.pcx", NULL, NULL);

    for (i = 0; i < 16; i++) if (!av_theme.block[i]) return 0;
    for (i = 0; i < 3; i++) if (!virus_character[i] || !virus_plain[i]) return 0;
    if (!av_theme.backdrop || !av_font) return 0;

    av_game.preview = create_bitmap(32, 16);
    av_game.tp = &av_theme;

    color_back = makecol(16, 24, 56);
    color_edge = makecol(255, 255, 255);
    color_text = makecol(255, 255, 255);
    color_dim  = makecol(150, 160, 190);
    color_mark = makecol(255, 220, 60);
    color_black = makecol(0, 0, 0);
    return 1;
}

static void use_virus_set(void) {
    int i;
    for (i = 0; i < 3; i++) av_theme.virus[i] = store.plain_virus ? virus_plain[i] : virus_character[i];
}

/* The path of a soundtrack file in gamedata/, under its name in the download or the shorter one, or NULL. */
static const char *music_file(char *path, size_t size, const char *original, const char *other) {
    snprintf(path, size, DATA_DIR "%s", original);
    if (access(path, R_OK) == 0) return path;
    snprintf(path, size, DATA_DIR "%s", other);
    if (access(path, R_OK) == 0) return path;
    fprintf(stderr, "main: no %s%s (or %s)\n", DATA_DIR, original, other);
    return NULL;
}

/* ---- presentation ---- */

static unsigned short g_pal_lut[256];
static unsigned short g_present_buf[CANVAS_W * CANVAS_H];

static void build_palette_lut(void) {
    int i, r, g, b;
    for (i = 0; i < 256; i++) {
        mini_allegro_get_palette_rgb(i, &r, &g, &b);
        g_pal_lut[i] = (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

static void present(BITMAP *canvas) {
    int i;
    for (i = 0; i < CANVAS_W * CANVAS_H; i++) g_present_buf[i] = g_pal_lut[canvas->pixels[i]];
    hwdisp_present(g_present_buf, CANVAS_W, CANVAS_H, CANVAS_W * 2);
}

static void draw_panel(BITMAP *canvas, int x1, int y1, int x2, int y2) {
    rectfill(canvas, x1, y1, x2, y2, color_edge);
    rectfill(canvas, x1 + 3, y1 + 3, x2 - 3, y2 - 3, color_back);
}

/* Text in the port's own font, centred on cx, each font pixel a scale x scale block. */
static void label(BITMAP *canvas, int cx, int y, int scale, int color, const char *text) {
    int x = cx - ((int)strlen(text) * 6 - 1) * scale / 2, r, c;
    for (; *text; text++, x += 6 * scale) {
        const unsigned char *row = font5x7_glyph(*text);
        if (!row) continue;
        for (r = 0; r < 7; r++)
            for (c = 0; c < 5; c++)
                if (row[r] & (16 >> c))
                    rectfill(canvas, x + c * scale, y + r * scale, x + (c + 1) * scale - 1, y + (r + 1) * scale - 1, color);
    }
}

static void menu_line(BITMAP *canvas, int cx, int y, int selected, const char *text) {
    char buf[64];
    if (selected) snprintf(buf, sizeof(buf), "> %s <", text);
    else snprintf(buf, sizeof(buf), "%s", text);
    label(canvas, cx, y, 2, selected ? color_mark : color_text, buf);
}

/* As antivirus.cpp drew it: the whole backdrop when something changed, otherwise only the bottle and the next pill. */
static void draw_play(BITMAP *canvas) {
    if (av_game.refresh || screen != SCREEN_PLAY) {
        blit(av_theme.backdrop, canvas, 0, 0, 0, 0, canvas->w, canvas->h);
        av_game.refresh = 0;
    } else {
        blit(av_theme.backdrop, canvas, av_game.x, av_game.y - 16, av_game.x, av_game.y - 16, BOARD_RX * 16, (BOARD_RY + 1) * 16 + 1);
        blit(av_theme.backdrop, canvas, 408, 168 - 16, 408, 168 - 16, 64, 64);
    }
    if (screen != SCREEN_PAUSE && (av_game.state != GAME_STATE_LEVEL || screen == SCREEN_OVER)) draw_game(canvas, &av_game, &av_theme);

    textprintf_ex(canvas, av_font, 400, 320, makecol(0, 0, 0), -1, "SCORE");
    textprintf_centre_ex(canvas, av_font, 400 + 40, 336, makecol(0, 0, 0), makecol(255, 255, 255), "%d", av_game.score);
    textprintf_ex(canvas, av_font, 400, 376, makecol(0, 0, 0), -1, "LEVEL");
    textprintf_centre_ex(canvas, av_font, 400 + 40, 392, makecol(0, 0, 0), makecol(255, 255, 255), "%d", av_game.level);

    if (screen == SCREEN_PLAY && av_game.state == GAME_STATE_LEVEL) {
        if ((av_game.timer / 15) % 2 == 0) {
            textprintf_centre_ex(canvas, av_font, 320 + 2, 232 + 2, makecol(0, 0, 0), -1, "LEVEL COMPLETE");
            textprintf_centre_ex(canvas, av_font, 320, 232, makecol(255, 255, 255), -1, "LEVEL COMPLETE");
        }
        label(canvas, 320 + 2, 256 + 2, 2, color_black, "PRESS A");
        label(canvas, 320, 256, 2, color_text, "PRESS A");
    }
}

/* The menu sits on the left; the backdrop's own logo, next pill box and clipboard stay in view on the right, and show the
 * virus style and the best score. */
static void draw_title(BITMAP *canvas) {
    char line[64];
    int i, y = 88;

    blit(av_theme.backdrop, canvas, 0, 0, 0, 0, canvas->w, canvas->h);
    draw_panel(canvas, 40, 48, 327, 431);

    for (i = 0; i < ROW_COUNT; i++, y += 40) {
        switch (i) {
        case ROW_START:      snprintf(line, sizeof(line), "START GAME"); break;
        case ROW_LEVEL:      snprintf(line, sizeof(line), "LEVEL: %d", store.level); break;
        case ROW_DIFFICULTY: snprintf(line, sizeof(line), "SPEED: %s", difficulty_name[store.difficulty]); break;
        case ROW_AID:        snprintf(line, sizeof(line), "AID: %s", store.aid ? "ON" : "OFF"); break;
        case ROW_VIRUS:      snprintf(line, sizeof(line), "VIRUS: %s", store.plain_virus ? "PLAIN" : "CHARACTER"); break;
        case ROW_MUSIC:      snprintf(line, sizeof(line), "MUSIC: %s", !have_music ? "NO FILES" : store.music ? "ON" : "OFF"); break;
        default:             snprintf(line, sizeof(line), "QUIT"); break;
        }
        menu_line(canvas, 184, y, i == title_row, line);
    }
    label(canvas, 184, 384, 1, color_dim, "UP/DOWN PICK - LEFT/RIGHT CHANGE");
    label(canvas, 184, 400, 1, color_dim, "START PLAY - SELECT+START EXIT");

    use_virus_set();
    for (i = 0; i < 3; i++) draw_ani(canvas, av_theme.virus[i], 404 + i * 28, 176, ticks);

    label(canvas, 440, 320, 2, color_black, "BEST");
    label(canvas, 440, 346, 2, color_black, difficulty_name[store.difficulty]);
    snprintf(line, sizeof(line), "%d", store.best[store.difficulty]);
    label(canvas, 440, 380, 2, color_black, line);

    draw_panel(canvas, 340, 444, 539, 467);
    label(canvas, 440, 452, 1, color_text, "GAME BY TODD COPE, 2006");
}

static void draw_pause(BITMAP *canvas) {
    draw_play(canvas);
    draw_panel(canvas, 196, 176, 443, 303);
    label(canvas, 320, 192, 3, color_mark, "PAUSED");
    menu_line(canvas, 320, 240, pause_row == 0, "RESUME");
    menu_line(canvas, 320, 270, pause_row == 1, "TITLE SCREEN");
}

static void draw_over(BITMAP *canvas) {
    char line[64];
    draw_play(canvas);
    /* Let the final board be seen for a moment before the panel covers part of it. */
    if (over_ticks < OVER_INPUT_DELAY) return;
    draw_panel(canvas, 320, 128, 599, 351);
    label(canvas, 460, 148, 3, color_mark, over_won ? "ALL CLEAR!" : "GAME OVER");
    snprintf(line, sizeof(line), "SCORE: %d", av_game.score);
    label(canvas, 460, 196, 2, color_text, line);
    if (over_new_best) label(canvas, 460, 226, 2, color_mark, "NEW HIGH SCORE!");
    else {
        snprintf(line, sizeof(line), "BEST: %d", store.best[store.difficulty]);
        label(canvas, 460, 226, 2, color_dim, line);
    }
    menu_line(canvas, 460, 280, over_row == 0, over_won ? "PLAY AGAIN" : "RETRY");
    menu_line(canvas, 460, 312, over_row == 1, "TITLE SCREEN");
}

/* ---- screen changes ---- */

static void start_game(unsigned held) {
    BITMAP *preview = av_game.preview, *layout = av_game.board.layout;
    struct timespec now;

    memset(&av_game, 0, sizeof(av_game));
    av_game.preview = preview;
    av_game.board.layout = layout;
    av_game.tp = &av_theme;
    use_virus_set();
    initialize_game(&av_game);
    /* initialize_game seeds from the calendar clock, which this device does not keep: seed from how long it has been on. */
    clock_gettime(CLOCK_MONOTONIC, &now);
    srand((unsigned)now.tv_nsec ^ (unsigned)now.tv_sec * 1000003u ^ (unsigned)ticks);

    av_game.x = BOTTLE_X_1P;
    av_game.y = BOTTLE_Y_1P;
    av_game.level = store.level;
    av_game.difficulty = store.difficulty;
    av_game.aid = store.aid;
    av_game.refresh = 1;

    mixer_restart_bgm();
    blocked = held;
    screen = SCREEN_PLAY;
    store_save(&store, SAVE_PATH);
}

/* Keeps the score of a game that is ending for any reason, including being left from the pause menu or with SELECT+START. */
static int finish_game(void) {
    int best = store_record(&store, av_game.score);
    store_save(&store, SAVE_PATH);
    return best;
}

static void go_title(void) {
    screen = SCREEN_TITLE;
    title_row = ROW_START;
    mixer_restart_bgm();
}

/* ---- per tick ---- */

static void change_option(int row, int dir) {
    switch (row) {
    case ROW_LEVEL:      store.level = (store.level - 1 + dir + STORE_LEVELS) % STORE_LEVELS + 1; break;
    case ROW_DIFFICULTY: store.difficulty = (store.difficulty + dir + STORE_DIFFICULTIES) % STORE_DIFFICULTIES; break;
    case ROW_AID:        store.aid = !store.aid; break;
    case ROW_VIRUS:      store.plain_virus = !store.plain_virus; break;
    case ROW_MUSIC:
        if (!have_music) break;
        store.music = !store.music;
        mixer_set_music_enabled(store.music);
        break;
    default: break;
    }
}

static void tick_title(unsigned pressed, unsigned held) {
    if (pressed & BIT(JK_UP))    title_row = (title_row + ROW_COUNT - 1) % ROW_COUNT;
    if (pressed & BIT(JK_DOWN))  title_row = (title_row + 1) % ROW_COUNT;
    if (pressed & BIT(JK_LEFT))  change_option(title_row, -1);
    if (pressed & BIT(JK_RIGHT)) change_option(title_row, 1);
    if (pressed & BIT(JK_START)) { start_game(held); return; }
    if (pressed & BIT(JK_A)) {
        if (title_row == ROW_START) start_game(held);
        else if (title_row == ROW_QUIT) { store_save(&store, SAVE_PATH); quit = 1; }
        else change_option(title_row, 1);
    }
}

static void pause_game(void) {
    play_sample(av_theme.sound[THEME_SOUND_PAUSE], 255, 127, 1000, 0);
    mixer_set_music_paused(1);
    pause_row = 0;
    screen = SCREEN_PAUSE;
}

static void resume_game(unsigned held) {
    mixer_set_music_paused(0);
    av_game.refresh = 1;
    blocked = held;
    screen = SCREEN_PLAY;
}

static void tick_play(unsigned pressed, unsigned held) {
    unsigned jk = held & ~blocked;
    int keys[8];

    if (pressed & BIT(JK_START)) { pause_game(); return; }

    memset(keys, 0, sizeof(keys));
    keys[0] = (jk & BIT(JK_LEFT)) != 0;
    keys[1] = (jk & BIT(JK_RIGHT)) != 0;
    keys[3] = (jk & (BIT(JK_DOWN) | BIT(JK_Y))) != 0;   /* drop */
    keys[4] = (jk & (BIT(JK_L1) | BIT(JK_B))) != 0;     /* rotate left */
    keys[5] = (jk & (BIT(JK_R1) | BIT(JK_A))) != 0;     /* rotate right */

    read_controller(&av_game.controller, keys);
    if (do_game(&av_game)) return;

    /* do_game returns 0 when the bottle has filled up, or when level 20 has been cleared (it then sets over). */
    over_won = av_game.over;
    over_new_best = finish_game();
    mixer_stop_music();
    over_ticks = 0;
    over_row = 0;
    screen = SCREEN_OVER;
}

static void tick_pause(unsigned pressed, unsigned held) {
    if (pressed & (BIT(JK_UP) | BIT(JK_DOWN))) pause_row = !pause_row;
    if ((pressed & BIT(JK_START)) || ((pressed & BIT(JK_A)) && pause_row == 0)) resume_game(held);
    else if (pressed & BIT(JK_A)) { finish_game(); go_title(); }
}

static void tick_over(unsigned pressed, unsigned held) {
    if (over_ticks < OVER_INPUT_DELAY) { over_ticks++; return; }
    if (pressed & (BIT(JK_UP) | BIT(JK_DOWN))) over_row = !over_row;
    if (pressed & (BIT(JK_A) | BIT(JK_START))) {
        if (over_row == 0) start_game(held);
        else go_title();
    }
}

/* ---- diagnostics and timing ---- */

static void crash_handler(int sig) {
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "CRASH: signal %d at tick %lu\n", sig, ticks);
    if (write(2, buf, n) < 0) { }
    _exit(128 + sig);
}

static void sleep_to_next_tick(struct timespec *next) {
    struct timespec now;
    long long late;

    next->tv_nsec += 1000000000L / TICK_HZ;
    if (next->tv_nsec >= 1000000000L) { next->tv_nsec -= 1000000000L; next->tv_sec++; }
    clock_gettime(CLOCK_MONOTONIC, &now);
    late = (long long)(now.tv_sec - next->tv_sec) * 1000000000LL + (now.tv_nsec - next->tv_nsec);
    /* After a stall (loading, saving) carry on from now instead of running fast to catch up. */
    if (late > 100000000LL) *next = now;
    else clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, next, NULL);
}

static void show_missing_files(void) {
    static const char *const text[] = {
        "ANTI-VIRUS NEEDS THE ORIGINAL GAME'S FILES",
        "",
        "COPY INTO ROMS/PORTS/ANTIVIRUS/GAMEDATA:",
        "",
        "ANTIVIRUS.DAT",
        "(FROM ANTI-VIRUS-1.0-LINUX.ZIP)",
        "",
        "FOR MUSIC, ALSO THE TWO .OGG FILES",
        "FROM THE OGG SOUNDTRACK",
        "",
        "DOWNLOADS: T3-I.COM, ANTI-VIRUS PAGE",
        "",
        "PRESS A BUTTON TO EXIT",
        NULL
    };
    unsigned prev = joykey_read();
    int i;

    notice_draw(g_present_buf, CANVAS_W, CANVAS_H, text);
    for (i = 0; i < 60 * TICK_HZ; i++) {
        unsigned jk = joykey_read();
        hwdisp_present(g_present_buf, CANVAS_W, CANVAS_H, CANVAS_W * 2);
        if (jk & ~prev) break;
        prev = jk;
        usleep(1000000 / TICK_HZ);
    }
}

static void show_loading(void) {
    static const char *const text[] = { "LOADING", NULL };
    int i;
    notice_draw(g_present_buf, CANVAS_W, CANVAS_H, text);
    /* The driver shows a frame one behind what it is given, so hand it over more than once. */
    for (i = 0; i < 3; i++) {
        hwdisp_present(g_present_buf, CANVAS_W, CANVAS_H, CANVAS_W * 2);
        usleep(1000000 / TICK_HZ);
    }
}

int main(void) {
    static char bgm_path[128], jingle_path[128];
    const char *bgm, *jingle;
    BITMAP *canvas;
    struct timespec next_tick;
    unsigned prev;
    int repeat = 0, assets;

    /* stderr goes to log.txt; unbuffered, so that the last lines survive a crash. */
    setvbuf(stderr, NULL, _IONBF, 0);
    signal(SIGSEGV, crash_handler);
    signal(SIGBUS, crash_handler);
    signal(SIGFPE, crash_handler);
    signal(SIGILL, crash_handler);
    signal(SIGABRT, crash_handler);

    if (hwdisp_init() != 0) fprintf(stderr, "main: hwdisp_init failed, continuing headless\n");
    joykey_init();

    assets = access(DATA_DIR "antivirus.dat", R_OK) == 0;
    if (assets) {
        show_loading();
        assets = init_assets();
    }
    if (!assets) {
        fprintf(stderr, "main: %santivirus.dat is missing or not usable\n", DATA_DIR);
        show_missing_files();
        hwdisp_deinit();
        return 1;
    }
    build_palette_lut();

    if (hwaudio_init() != 0) fprintf(stderr, "main: hwaudio_init failed, continuing silent\n");
    mixer_init();
    bgm = music_file(bgm_path, sizeof(bgm_path), "01 - Chill Remix.ogg", "bgm.ogg");
    jingle = music_file(jingle_path, sizeof(jingle_path), "02 - Level Complete.ogg", "level_complete.ogg");
    have_music = bgm != NULL;
    mixer_load_music(bgm, jingle);

    store_load(&store, SAVE_PATH);
    mixer_set_music_enabled(store.music);
    canvas = create_bitmap(CANVAS_W, CANVAS_H);
    go_title();

    prev = joykey_read();   /* the button that launched the port is not a menu press */
    clock_gettime(CLOCK_MONOTONIC, &next_tick);

    while (!quit) {
        unsigned held = joykey_read();
        unsigned pressed = held & ~prev;
        const unsigned arrows = BIT(JK_UP) | BIT(JK_DOWN) | BIT(JK_LEFT) | BIT(JK_RIGHT);

        /* Held directions repeat in the title menu. */
        if ((held & arrows) && held == prev) {
            if (++repeat >= REPEAT_AFTER && (repeat - REPEAT_AFTER) % REPEAT_EVERY == 0 && screen == SCREEN_TITLE)
                pressed |= held & arrows;
        } else {
            repeat = 0;
        }
        prev = held;
        blocked &= held;

        if ((held & BIT(JK_SELECT)) && (held & BIT(JK_START))) {   /* exit to the Ports tab */
            if (screen == SCREEN_PLAY || screen == SCREEN_PAUSE) finish_game();
            else store_save(&store, SAVE_PATH);
            break;
        }

        switch (screen) {
        case SCREEN_TITLE: tick_title(pressed, held); break;
        case SCREEN_PLAY:  tick_play(pressed, held); break;
        case SCREEN_PAUSE: tick_pause(pressed, held); break;
        case SCREEN_OVER:  tick_over(pressed, held); break;
        }

        switch (screen) {
        case SCREEN_TITLE: draw_title(canvas); break;
        case SCREEN_PLAY:  draw_play(canvas); break;
        case SCREEN_PAUSE: draw_pause(canvas); break;
        case SCREEN_OVER:  draw_over(canvas); break;
        }
        present(canvas);
        mixer_service();

        ticks++;
        sleep_to_next_tick(&next_tick);
    }
    fprintf(stderr, "main: exited cleanly at tick %lu\n", ticks);

    hwaudio_deinit();
    hwdisp_deinit();
    return 0;
}
