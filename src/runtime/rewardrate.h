/* The steps of the EXP, Gil and AP rates (the owner, 01-01: up to 16x). Shared by the settings, the run code and both engines; no engine in here.
 * Test: tools/win/rewardrate-test.c. Step 0 = Off, 1 .. 8 = 0.5x .. 4x in halves (as since 0.1.5; a run's code holds the step, so these never move), then 5x, 6x, 8x,
 * 10x, 12x and 16x. Step 15 is free. The encounter rate has its own (rewards.h), up to 4x.
 * Decompiled code: BattleClass::AddEnemyDropData (1.2.0 0x39c4f8, 1.1.3 0x92524) adds monster's number * percentage / 100 in 32 bits, stops a battle's EXP and Gil at
 * 9,999,999 and its AP at 999. */
#pragma once
#include <stdlib.h>
#include <string.h>

enum { REWARD_STEPS = 15, REWARD_TOP = 1600, REWARD_AP_MOST = 999 };

static inline int reward_pct(unsigned step) {
    static const short high[REWARD_STEPS - 9] = {500, 600, 800, 1000, 1200, 1600};
    return step < 9 ? (int)step * 50 : step < REWARD_STEPS ? high[step - 9] : 100;
}
static inline int reward_step(int pct) {  /* the nearest step, in the middle of two the higher one; above 0 never Off (the menu's own numbers) */
    int s = 1;
    if (pct <= 0) return 0;
    while (s + 1 < REWARD_STEPS && reward_pct((unsigned)s) + reward_pct((unsigned)s + 1) <= 2 * pct) s++;
    return s;
}
/* a line of settings.ini: "off", "0", "2x", "1.5"; a number between two steps goes to the nearer one (as before up to 4x), a higher one than 16 to 16x. Anything else ("2 times", "inf") = 1x */
static inline int reward_parse(const char *v) {
    if ((v[0] | 32) == 'o' && (v[1] | 32) == 'f' && (v[2] | 32) == 'f' && !v[3]) return 0;
    const size_t n = strspn(v, "0123456789.");  /* only a plain number: strtod alone would read "inf" and "0x10" too */
    if (!strpbrk(v, "0123456789") || (v[n] && ((v[n] | 32) != 'x' || v[n + 1]))) return 100;
    char *end;
    const double x = strtod(v, &end);
    if (end != v + n && !(n == 1 && v[0] == '0')) return 100;  /* "1.2.3" */
    if (x >= REWARD_TOP / 100) return REWARD_TOP;
    if (x <= 0.0) return 0;
    if (x <= 4.0) {  /* as since 0.1.5, in halves; never Off */
        const int pct = ((int)(x * 100.0 + 0.5) + 25) / 50 * 50;
        return pct < 50 ? 50 : pct;
    }
    unsigned s = 8;  /* 4x; the number as it was typed against each middle, nothing rounded before */
    while (s + 1 < REWARD_STEPS && reward_pct(s) + reward_pct(s + 1) <= x * 200.0) s++;
    return reward_pct(s);
}
