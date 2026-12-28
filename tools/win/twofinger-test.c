/* Test of the two fingers on the map page (src/host/twofinger.h), no SDL. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o twofinger-test tools/win/twofinger-test.c -lm && ./twofinger-test */
#include <stdio.h>
#include "../../src/host/twofinger.h"

static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static tf_t T;
static float G, X, Y;
static int ev(int action, int id, float x, float y, int known) { G = X = Y = -1; return tf_event(&T, action, (uint64_t)id, x, y, known, 1, &G, &X, &Y); }
static int near(float a, float b) { return fabsf(a - b) < .01f; }

int main(void) {
    check(!ev(0, 1, 100, 100, 1), "one finger is no pinch");
    check(!ev(1, 1, 120, 100, 1), "nor when it moves");
    check(ev(0, 2, 220, 100, 2) && near(G, 1) && near(X, 170) && near(Y, 100), "a second one: as far apart as at first, and the middle");
    check(ev(1, 2, 320, 100, 2) && near(G, 2), "twice as far");
    check(ev(1, 1, 270, 100, 2) && near(G, .5f), "half as far");
    check(!ev(2, 1, 270, 100, 1), "one is let go: over");
    check(!ev(1, 2, 400, 100, 1), "the other one alone is no pinch");
    check(ev(0, 3, 300, 100, 2) && near(G, 1), "a new second one starts anew");
    check(!ev(0, 4, 0, 0, 3) && !ev(1, 4, 50, 50, 3), "a third one does nothing");
    ev(2, 4, 0, 0, 2); ev(2, 3, 0, 0, 1); ev(2, 2, 0, 0, 1);

    /* ups that never came */
    ev(0, 10, 100, 100, 1);
    check(!ev(0, 11, 300, 300, 1), "one up lost: the next finger is alone, no pinch (its tap counts)");
    check(!ev(1, 11, 310, 300, 1) && !ev(2, 11, 310, 300, 1), "nor on its way");
    ev(0, 12, 100, 100, 1); ev(0, 13, 200, 100, 2);
    check(!ev(0, 14, 300, 300, 1), "two ups lost: the next finger is alone");
    check(ev(0, 15, 400, 300, 2) && near(G, 1) && near(X, 350), "and with one more it is a pinch again");
    tf_clear(&T);
    check(!ev(1, 14, 310, 300, 2) && !ev(2, 14, 310, 300, 1), "the page opens: a finger from before does nothing");
    check(!ev(0, 16, 1, 1, 1), "and the first new one is alone");
    ev(0, 17, 1, 1, 2);
    check(near(G, 1), "two on one point: no division by nothing");
    tf_clear(&T);
    ev(0, 1, 0, 0, 1);
    check(!tf_event(&T, 0, 2, 100, 0, 2, 0, &G, &X, &Y) && ev(1, 2, 200, 0, 2) && near(G, 1), "a page that is not open hears nothing, and starts from how they are when it is");
    return g_bad != 0;
}
