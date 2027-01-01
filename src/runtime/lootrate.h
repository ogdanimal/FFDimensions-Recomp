/* Drop rate and Steal rate (the owner's wish for 0.9.8): how often a beaten enemy drops an item, and how often Steal and Mug get one. Shared by both engines,
 * the settings and the run code; no engine in here. Test: tools/win/lootrate-test.c.
 * Drops: BattleClass::AddEnemyDropData (1.2.0 0x39c4f8, 1.1.3 0x92524) makes one roll of 0 .. 0xfeff for each enemy and wins when the roll is not above
 * (the enemy's byte * 256) plus the party's bonus. That number is scaled, right before the two are compared (0x39c6bc w23, 0x925ec r4): still one roll and
 * one item, the choice between its two items and the rare bonus are untouched, and an enemy without drops never gets there.
 * Stealing: the scripts of Steal (bsc.dat 1:830) and Mug (1:831) alone ask BattleClass::BSC_GetParamValue (0x3ab5e8, 0x9d084) for 111, the enemy's steal byte:
 * chance in % = (50 + the thief's level - the enemy's) * byte / 100. The answer is scaled. Pickpocket (Gil) has a formula of its own and stays. */
#pragma once
#include <stdio.h>
#include <stdlib.h>

enum { LOOT_STEPS = 13 };  /* 1x .. 4x by 0.25x (the owner, 01-01); the run code holds the step: 0 = 1x */
enum { LOOT_ROLL_MAX = 0xfeff, LOOT_ASK_STEAL = 111 };

static inline int loot_pct(unsigned i) { return i < LOOT_STEPS ? 100 + (int)i * 25 : 100; }
static inline int loot_index(int pct) { return pct >= 100 && pct <= 400 && pct % 25 == 0 ? (pct - 100) / 25 : 0; }
/* a line of settings.ini: "1.25x" or "1.25"; anything that is not one of the steps = 1x */
static inline int loot_parse(const char *v) {
    char *end;
    const double x = strtod(v, &end) * 100;
    if (end == v || (*end && !((*end == 'x' || *end == 'X') && !end[1]))) return 100;
    for (unsigned i = 0; i < LOOT_STEPS; i++) if (x > loot_pct(i) - 0.001 && x < loot_pct(i) + 0.001) return loot_pct(i);
    return 100;
}
static inline int loot_threshold(int t, int pct) {  /* (at 1x, and where the roll is always won: as it is) */
    if (pct <= 100 || t <= 0 || t >= LOOT_ROLL_MAX) return t;
    const long long v = (long long)t * pct / 100;
    return v > LOOT_ROLL_MAX ? LOOT_ROLL_MAX : (int)v;
}
static inline int loot_steal(int factor, int pct) {  /* to the nearest whole number; above 255 is fine, the scripts count in 32 bits */
    return pct <= 100 || factor <= 0 ? factor : (int)(((long long)factor * pct + 50) / 100);
}
