/* bgmresume.h: issue #15, the area's song goes on after a battle instead of starting over (bgmresume.c). Engine-neutral: the 1.2.0 hooks
 * (oggahead.c) and the 1.1.3 hooks (v113/bgm113.c) feed it. */
#pragma once
#include <stdint.h>
void bgmres_enable(int on);  /* the setting (F1 > Sound); off = the game's own behaviour */
typedef struct {
    int battle;            /* the battle scene is up */
    int pending, cat, id;  /* SoundCtrlClass::Update will call Play on channel 0 in this tick, with this category and id */
    int cur;               /* the BGM id playing (0 = none) */
    int32_t queued;        /* channel 0's source position: frames handed to the mixer so far (wraps at the loop) */
    int32_t loop_start, total;  /* of the song's buffer, in frames */
    int backlog;           /* frames of it the mixer has not played yet (-1 = no player) */
} bgmres_tick_t;
void bgmres_tick(const bgmres_tick_t *t);  /* once per logic tick, before SoundCtrlClass::Update */
/* at the first Read of a song that channel 0 just started (source position 0): the frame to go on from, or -1 = from the top */
int32_t bgmres_take(int32_t total);
/* mixer (imports_sl.c / shims_sl.c; handle = the source's player object): frames still queued in the player's own rate, -1 = no such player;
 * fade a player in over 0.4 s */
int audio_player_backlog(uint64_t handle);
void audio_player_fade_in(uint64_t handle);
