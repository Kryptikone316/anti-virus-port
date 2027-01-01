/* Shim so animate.c/animate.h's unmodified `#include <allegro.h>` resolves
 * to our own mini_allegro.h instead of a real Allegro install - there is no
 * real Allegro anywhere in this build. */
#include "mini_allegro.h"
