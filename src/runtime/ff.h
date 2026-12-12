/* Fast-forward engine interface (src/runtime/ff.c is shared by the 1.2.0 and 1.1.3 engines; each engine implements these three).
 * The rt_ff_* API itself is declared in runtime.h (1.2.0) / src/v113/proto_game.h (1.1.3). */
#pragma once
#include <stdint.h>

int64_t ff_eng_ref_ns(void);              /* reference clock in ns: the fixed clock's frame time under a fixed clock, else CLOCK_MONOTONIC */
int ff_eng_playtime(int64_t *ms);         /* GameClass play time in ms (1.2.0 +0x1a130 int32, 1.1.3 +0x191b8 int64); 0 = no game yet */
void ff_eng_set_playtime(int64_t ms);
