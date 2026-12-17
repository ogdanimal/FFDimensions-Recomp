/* Audio output from the OpenSL ES shims (imports_sl.c).
 * The game feeds 16-bit PCM into buffer queues from its logic tick; nothing runs on another thread
 * (docs/decomp/AUDIO.md). A host pulls mixed audio with audio_mix() on the game thread, between
 * render() calls: each pull consumes queued PCM, so the queues' GetState count goes down. */
#pragma once
#include <stdint.h>

#define AUDIO_RATE 48000 /* output: 48 kHz, stereo, signed 16-bit interleaved */

/* Mix `frames` stereo frames of every playing player into out[2 * frames]. */
void audio_mix(int16_t *out, int frames);
/* Players alive and buffers queued over all players (for logs). */
void audio_stats(int *players, int *buffers);
/* The title theme that already plays under the first-run screens (host/titlemusic.c). watch: the track's first second (copied; NULL = stop).
 * When the game starts that track, its player is mixed silently and state is 1 with the player's volume; 0 = not started, 2 = the game stopped it,
 * 3 = the game streams other music. Without a watch the mixer is unchanged. */
void audio_title_watch(const int16_t *pcm, int frames, int ch, int rate);
int audio_title_state(float *gain);
