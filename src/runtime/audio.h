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
