/* A plain text screen with its own small font, for when the game's files (and so its font) are not there. Draws straight into
 * an RGB565 buffer. */
#ifndef AV_NOTICE_H
#define AV_NOTICE_H

/* lines is NULL terminated; upper case, digits and - . , : ' / ( ) only (lower case is shown as upper case). */
void notice_draw(unsigned short *fb, int w, int h, const char *const *lines);

#endif
