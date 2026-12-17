/* The title theme under the first-run screens (owner 12-16, v0.6.0): read from the main.obb the import has just unpacked from the player's own
 * files (snd0_1.dat), never shipped. It plays on into the game: when the game starts the same track, the mixer (runtime/imports_sl.c
 * audio_title_*) plays the game's player silently and this stream follows its volume until the game stops it, so there is no restart. */
#pragma once
#ifndef __ANDROID__
void titlemusic_allow(int mute, float volume);    /* main: before the import; volume < 0 = settings.ini's */
void titlemusic_start(const char *obb);           /* fades in; does nothing when muted, already playing or without the track */
void titlemusic_volume(float v);                  /* the master volume changed (0..1) */
void titlemusic_pause(int on);                    /* with the game's own sound */
void titlemusic_poll(void);                       /* every frame: frees the stream once it has ended */
void titlemusic_stop(int fade_ms);                /* waits for the fade */
#else
#define titlemusic_allow(m, v) ((void)0)
#define titlemusic_volume(v) ((void)0)
#define titlemusic_pause(on) ((void)0)
#define titlemusic_poll() ((void)0)
#define titlemusic_stop(ms) ((void)0)
#endif
