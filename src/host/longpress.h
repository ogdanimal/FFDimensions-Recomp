/* Touch way into the settings menu for both window hosts (1.2.0 main_sdl.c, 1.1.3 src/v113/main_win.c): hold two fingers on the screen
 * (0.7 s, neither moving more than 48 px; 12-10, the picture fills wide screens), or press and hold one finger on the black frame around
 * the picture where one is left (widescreen off, or a screen narrower than the picture), where the game has no touch targets. The menu opens under the
 * finger and the rest of that touch (move, release) is swallowed so it does not click the menu. On by default on Android; FFD_LONGPRESS=1
 * turns it on elsewhere (tests). Moved from main_sdl.c 12-10. */
#pragma once
#include <stdint.h>

int longpress_enabled(void);
/* Every pointer event (action 0 down, 1 move, 2 up; window pixels; modal = the menu or the name box is open). 1 = swallow the event. */
int longpress_event(int action, float x, float y, int win_w, int win_h, int modal, uint64_t now_ms);
/* Once per loop pass: 1 = open the menu now; *x, *y = where the finger is (the caller lifts its game touch there). */
/* Every finger event (SDL_EVENT_FINGER_*: action 0 down, 1 move, 2 up or cancelled; window pixels). The game's own touch stays the
 * mouse event SDL makes from the first finger; when the hold fires, the caller lifts it as for the frame hold. */
int longpress_finger(int action, uint64_t id, float x, float y, int modal, uint64_t now_ms);
int longpress_poll(uint64_t now_ms, int modal, float *x, float *y);
/* M's RP5 pass 12-20: when the hold fires (longpress_poll 1) the caller cancels the game's touch at once (moved far off the picture, then
 * released: a release where the finger was is a tap, which opened the inn bed); the menu opens 150 ms later, once the game has drawn frames
 * without its touch pad (else the pad stays in the paused picture and the Preview). 1 = open the menu now */
int longpress_open_due(uint64_t now_ms, int modal);
