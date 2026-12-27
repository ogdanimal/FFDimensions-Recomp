/* Fast-forward engine interface (src/runtime/ff.c is shared by the 1.2.0 and 1.1.3 engines; each engine implements these three).
 * The rt_ff_* API itself is declared in runtime.h (1.2.0) / src/v113/proto_game.h (1.1.3). */
#pragma once
#include <stdint.h>

int64_t ff_eng_ref_ns(void);              /* reference clock in ns: the fixed clock's frame time under a fixed clock, else CLOCK_MONOTONIC */
int ff_eng_playtime(int64_t *ms);         /* GameClass play time in ms (1.2.0 +0x1a130 int32, 1.1.3 +0x191b8 int64); 0 = no game yet */
void ff_eng_set_playtime(int64_t ms);
int64_t ff_eng_game_clock_ns(void);       /* the clock the game's step gate reads, unquantised: CLOCK_REALTIME + the fast-forward offset */

/* v0.5.0 even pacing (B98 design A, ff.c): the game's CLOCK_REALTIME in 33.333 ms cells, so its step gate admits exactly one logic step
 * per cell at any display rate; real clock only (the engines skip it under the fixed test clock) */
int64_t rt_clock_quantise(int64_t ns);    /* applied by the engines' clock_gettime (id 0) after the fast-forward offset */
int rt_clock_active(void);                /* the quantiser is in use (a real-clock read happened, FFD_CLOCK_QUANT_OFF not set) */
int64_t rt_clock_cell_start_ref_ns(void); /* the current cell's start in ff_eng_ref_ns terms */
int64_t rt_clock_interval_ns(void);       /* one cell in ff_eng_ref_ns terms (33.333 ms / the fast-forward rate) */
void rt_clock_note_step(void);            /* a logic step ran (interp_core_step) */
int rt_clock_steps_total(void);           /* TEST stats: logic steps so far */
int rt_clock_steps_owed(void);            /* cells begun since the last step's cell (0 = none due), capped at 8 */
/* TEST FFD_TEST_FIXED_HZ (ff.c): the fixed test clock at another render rate */
int rt_test_fixed_hz(void);
uint64_t rt_test_fixed_ref_ns(uint64_t frame);   /* the reference clock (the blend) */
uint64_t rt_test_fixed_game_ns(uint64_t frame);  /* the clock the game reads */
