/* A small font of the port's own. The game's font only has full size letters for the words it printed (SCORE, LEVEL
 * COMPLETE and the digits), so the menus cannot use it. */
#ifndef AV_FONT5X7_H
#define AV_FONT5X7_H

/* Seven rows of five pixels, bit 4 the leftmost, or NULL for a character there is no glyph for (drawn as a space). Upper
 * case only: lower case gives the upper case glyph. */
const unsigned char *font5x7_glyph(char c);

#endif
