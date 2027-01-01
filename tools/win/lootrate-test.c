/* Unit test of src/runtime/lootrate.h (Drop rate, Steal rate): cc -O1 -Wall -Werror -o build/ut/lootrate tools/win/lootrate-test.c && build/ut/lootrate */
#include "../../src/runtime/lootrate.h"
static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static int wins(int t) { int n = 0; for (int r = 0; r <= LOOT_ROLL_MAX; r++) n += r <= t; return n; }  /* of all 65280 rolls */
int main(void) {
    int a = 1, b = 1, c = 1, d = 1;
    for (int t = -5; t < 70000; t++) a &= loot_threshold(t, 100) == t;
    OK(a, "1x leaves every chance as it is");
    for (int i = 1; i < LOOT_STEPS; i++) for (int t = 1; t < 70000; t++) {
        const int v = loot_threshold(t, loot_pct((unsigned)i)), w = loot_threshold(t, loot_pct((unsigned)i - 1));
        b &= v >= w && v >= t; c &= v <= LOOT_ROLL_MAX || v == t;
    }
    OK(b, "more is never less"); OK(c, "never above the highest roll");
    OK(loot_threshold(0, 400) == 0 && loot_threshold(-7, 400) == -7, "no chance stays no chance");
    OK(loot_threshold(4 << 8, 200) == 8 << 8 && loot_threshold(4 << 8, 350) == 14 << 8 && loot_threshold(65000, 400) == LOOT_ROLL_MAX && loot_threshold(1, 150) == 1, "the numbers");
    OK(wins(loot_threshold(13 << 8, 400)) == 13 * 4 * 256 + 1 && wins(loot_threshold(200 << 8, 400)) == 65280, "counted over every roll");
    for (int f = -3; f < 300; f++) d &= loot_steal(f, 100) == f;
    OK(d, "steal: 1x leaves every byte as it is");
    OK(loot_steal(10, 125) == 13 && loot_steal(25, 125) == 31 && loot_steal(25, 150) == 38 && loot_steal(100, 400) == 400 && loot_steal(200, 200) == 400 && loot_steal(0, 200) == 0 && loot_steal(1, 150) == 2, "steal: the numbers");
    OK(loot_parse("1x") == 100 && loot_parse("1.5") == 150 && loot_parse("2X") == 200 && loot_parse("1.25x") == 125 && loot_parse("2.75x") == 275 && loot_parse("3.5x") == 350 && loot_parse("4x") == 400, "the settings file's values");
    OK(loot_parse("1.3x") == 100 && loot_parse("4.25x") == 100 && loot_parse("0.5x") == 100 && loot_parse("4.5x") == 100 && loot_parse("Off") == 100 && loot_parse("") == 100 && loot_parse("2xx") == 100 && loot_parse("nan") == 100 && loot_parse("-2x") == 100 && loot_parse("1e9") == 100, "anything else is 1x");
    for (int i = 0; i < LOOT_STEPS; i++) a &= loot_index(loot_pct((unsigned)i)) == i && loot_pct((unsigned)i) == 100 + 25 * i;
    OK(a && loot_pct(13) == 100 && loot_index(130) == 0 && loot_index(425) == 0 && loot_index(0) == 0, "the run code's places");
    return g_fail;
}
