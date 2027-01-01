/* "Show (hold: all)" on the map page and in the bestiary: the press shows one, a button or finger that stays down shows all */
#pragma once
#include <SDL3/SDL_timer.h>
#include <stdint.h>

#define HOLD_WORDS "Show (hold: all)"
enum { HOLD_MS = 600 };
typedef struct { int on; uint64_t ms; } hold_t;
static inline void hold_start(hold_t *h) { h->on = 1; h->ms = SDL_GetTicks(); }
static inline int hold_due(hold_t *h) { if (!h->on || SDL_GetTicks() - h->ms < HOLD_MS) return 0; h->on = 0; return 1; }  /* once */
