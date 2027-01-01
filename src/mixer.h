/* Software mixer: one music stream (the looping theme or the one-shot level complete tune) plus eight effect voices, fed to
 * hwaudio. */
#ifndef AV_MIXER_H
#define AV_MIXER_H

void mixer_init(void);
/* Start decoding the theme and the level complete tune (Ogg Vorbis; either may be NULL) on a background thread: the theme
 * takes several seconds, and plays as soon as its start is ready. The strings must stay valid. */
void mixer_load_music(const char *bgm_path, const char *jingle_path);

void mixer_restart_bgm(void);              /* theme from the beginning */
void mixer_stop_music(void);
void mixer_set_music_enabled(int on);      /* the Music option; effects are not affected */
void mixer_set_music_paused(int paused);   /* freezes the music where it is; effects still play */

void mixer_service(void);                  /* call once per tick */

#endif
