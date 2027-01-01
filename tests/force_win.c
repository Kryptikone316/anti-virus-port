/* Test only (linked with -Wl,--wrap=do_game): on game tick $AV_TEST_WIN_AT, jump to the moment level 20 has been cleared, to
 * reach the win screen without playing twenty levels. */
#include "includes.h"

int __real_do_game(GAME *gp);
int __wrap_do_game(GAME *gp) {
    static long calls;
    const char *at = getenv("AV_TEST_WIN_AT");
    if (at && ++calls == atol(at)) {
        clear_board(gp);
        gp->pill.active = 0;
        gp->level = 20;
        gp->score = 12345;
        gp->state = GAME_STATE_LEVEL;
        gp->timer = 0;
    }
    return __real_do_game(gp);
}
