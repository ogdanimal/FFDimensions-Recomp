/* Unit test of src/runtime/rewardrate.h (EXP, Gil and AP rates): cc -O1 -Wall -Werror -o build/ut/rewardrate tools/win/rewardrate-test.c && build/ut/rewardrate */
#include "../../src/runtime/rewardrate.h"
#include <stdio.h>
static int bad;
#define OK(c, what) do { const int ok_ = (c); bad += !ok_; printf("%s %s\n", ok_ ? "PASS" : "FAIL", what); } while (0)
static int old_parse(const char *v) {  /* settings.c until 0.9.7.6 */
    char *end;
    const double x = strtod(v, &end);
    int pct = (int)(x * 100.0 + 0.5);
    if (!strcmp(v, "off") || (end != v && x == 0.0 && (!*end || !strcmp(end, "x")))) return 0;
    if (x <= 0.0) return 100;
    pct = (pct + 25) / 50 * 50;
    return pct < 50 ? 50 : pct > 400 ? 400 : pct;
}
int main(void) {
    static const int want[REWARD_STEPS] = {0, 50, 100, 150, 200, 250, 300, 350, 400, 500, 600, 800, 1000, 1200, 1600};
    int a = 1, b = 1, c = 1, d = 1, e = 1;
    char t[16];
    for (unsigned i = 0; i < REWARD_STEPS; i++) {
        const int p = reward_pct(i);
        a = a && p == want[i] && reward_step(p) == (int)i;
        snprintf(t, sizeof t, p % 100 ? "%d.5x" : "%dx", p / 100);
        b = b && reward_parse(t) == p;
    }
    OK(a, "the steps and their places");
    OK(b, "each step comes back from settings.ini");
    OK(reward_pct(15) == 100 && reward_pct(99) == 100, "a step that isn't there is 1x");
    for (int i = -50; i <= 400; i++) { snprintf(t, sizeof t, "%d.%02dx", i / 100, abs(i) % 100); c = c && reward_parse(t) == old_parse(t); }
    OK(c, "up to 4x a file is read as before");
    OK(reward_parse("off") == 0 && reward_parse("OFF") == 0 && reward_parse("0") == 0 && reward_parse("0x") == 0, "off");
    OK(reward_parse("") == 100 && reward_parse("abc") == 100 && reward_parse("-3x") == 100 && reward_parse("nan") == 100, "no number: 1x");
    OK(reward_parse("4.49x") == 400 && reward_parse("4.5") == 500 && reward_parse("4.9x") == 500 && reward_parse("6.9x") == 600 && reward_parse("7x") == 800 && reward_parse("13.9x") == 1200 && reward_parse("14x") == 1600,
       "between the steps: the nearer one, from the middle up");
    OK(reward_parse("99x") == 1600 && reward_parse("99999999999999999999999") == 1600, "at most 16x");
    OK(reward_parse("0.01x") == 50 && reward_parse("0.0x") == 0 && reward_parse("0X") == 0 && reward_parse("2X") == 200, "a little is never Off");
    OK(reward_parse("0.001x") == 50 && reward_parse("0.004x") == 50 && reward_parse("0.0000001") == 50 && reward_parse("0.000x") == 0, "above 0 never Off, however little");
    for (unsigned i = 8; i + 1 < REWARD_STEPS; i++) {  /* around every middle above 4x */
        const int lo = reward_pct(i), hi = reward_pct(i + 1), mid = lo + hi;  /* in 200ths */
        snprintf(t, sizeof t, "%.4fx", mid / 200.0 - 0.0001); d = d && reward_parse(t) == lo;
        snprintf(t, sizeof t, "%.4fx", mid / 200.0); d = d && reward_parse(t) == hi;
        snprintf(t, sizeof t, "%.4fx", mid / 200.0 + 0.0001); d = d && reward_parse(t) == hi;
    }
    OK(d, "just below a middle down, on it and above it up");
    for (int i = 1, last = 0; i <= 17000; i++) {  /* every thousandth: never Off, never down again, always the nearest above 4x */
        snprintf(t, sizeof t, "%d.%03dx", i / 1000, i % 1000);
        const int p = reward_parse(t);
        e = e && p >= 50 && p >= last; last = p;
        for (unsigned s = 8; i > 4000 && s < REWARD_STEPS; s++) e = e && abs(p * 10 - i) <= abs(reward_pct(s) * 10 - i);
    }
    OK(e, "every thousandth up to 17x");
    OK(reward_parse("16oops") == 100 && reward_parse("2xx") == 100 && reward_parse("2 x") == 100 && reward_parse("inf") == 100 && reward_parse("infinity") == 100 && reward_parse("0x10") == 100 &&
       reward_parse("1e300") == 100 && reward_parse("1.2.3") == 100 && reward_parse(".") == 100 && reward_parse("x") == 100 && reward_parse("0oops") == 100, "not a plain number: 1x");
    printf(bad ? "%d FAILED\n" : "all good\n", bad);
    return bad != 0;
}
