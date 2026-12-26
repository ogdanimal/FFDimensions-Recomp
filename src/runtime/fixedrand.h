/* Test-only fixed RNG for engine comparisons (FFD_RAND_FIXED=1 in 1.2.0, FFD113_RAND_FIXED=1 in 1.1.3): GameClass::Rand(n) returns
 * the same simple sequence in both engines, so a 1.1.3 vs 1.2.0 run differs only where the game code differs, not where 1.1.3's lrand48
 * and 1.2.0's BSD rand() differ. Off by default (route hashes unchanged). Shared by both engines (no copies). */
#ifndef FFD_FIXEDRAND_H
#define FFD_FIXEDRAND_H
#include <stdint.h>
#include <stdlib.h>
#include "testhooks.h"

/* test builds only (ORCH 12-25: until v0.9.1 a release package took the variable too): a player's dice are never the fixed ones */
static inline int rt_rand_fixed_on(const char *env) {
    const char *v = test_getenv(env);
    return v && v[0] == '1';
}

/* next value of Rand(n): a 31-bit LCG (state starts at 1), result in 0..n-1. n <= 1 gives 0 WITHOUT advancing: 1.2.0 calls Rand(1)
 * twice as often as 1.1.3 (pairs two frames apart on the field), and its result is 0 anyway. */
static inline uint32_t rt_rand_fixed_next(uint32_t *state, int32_t n) {
    if (n <= 1) return 0;
    *state = *state * 1103515245u + 12345u;
    return ((*state >> 16) & 0x7fff) % (uint32_t)n;
}
#endif
