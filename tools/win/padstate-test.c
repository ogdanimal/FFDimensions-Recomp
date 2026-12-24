/* padstate-test.c (W 12-13): unit test of src/host/padstate.h, the per-pad stick / trigger state (Fable N17 / N18).
 *   cc -O1 -Wall -Werror -o /tmp/padstate-test tools/win/padstate-test.c && /tmp/padstate-test   (tools/win/wincheck.sh unit runs it) */
#include "../../src/host/padstate.h"
#include <stdio.h>

static int fails;
static void check(const char *name, int got, int want) {
    printf("%s %s: %d (want %d)\n", got == want ? "PASS" : "FAIL", name, got, want);
    fails += got != want;
}

int main(void) {
    /* N18: pad 7 holds the right trigger; pad 9's trigger at rest must not release it */
    check("pad7-rt-down", padstate_trigger(7, 1, 30000), 1);
    check("pad9-rt-rest", padstate_trigger(9, 1, 0), -1);
    check("pad7-rt-half (hysteresis: still held)", padstate_trigger(7, 1, 15000), -1);
    check("pad9-rt-down (already held: no change)", padstate_trigger(9, 1, 30000), -1);
    check("pad7-rt-up (pad 9 still holds it)", padstate_trigger(7, 1, 0), -1);
    check("pad9-rt-up", padstate_trigger(9, 1, 0), 0);
    check("left trigger independent", padstate_trigger(9, 0, 25000), 1);
    /* N18 + N17: a pad removed while holding a trigger lets it go (mask 1 = left) */
    check("remove pad9 releases the left trigger", padstate_release(9), 1);
    check("remove pad7: nothing held", padstate_release(7), 0);
    /* N17: reconnects with new ids reuse the freed slots: 6 pads one after another, each removed, then two live pads keep their own sticks */
    for (unsigned id = 20; id < 26; id++) { float x = 0, y = 0; padstate_stick(id, 0, 0.5f, &x, &y); padstate_release(id); }
    float x = 0, y = 0;
    padstate_stick(30, 0, 0.9f, &x, &y);
    padstate_stick(31, 0, 0.0f, &x, &y);  /* a resting second pad */
    check("two live pads after 6 reconnects: the pushed stick counts", (int)(x * 100 + 0.5f), 90);
    padstate_stick(32, 1, 0.0f, &x, &y);
    padstate_stick(33, 1, 0.0f, &x, &y);
    padstate_stick(31, 0, 0.0f, &x, &y);
    check("4 pads, pad 30's stick still its own", (int)(x * 100 + 0.5f), 90);
    {   /* the stick in the menus: one direction, with some hold (v: up, down, left, right) */
#define STICK(x, y, cur) padstate_dpad((const float[4]){-(y), (y), -(x), (x)}, cur, .6f, .35f)
        check("stick at rest", STICK(0.f, 0.f, -1), -1);
        check("stick down", STICK(0.f, .9f, -1), 1);
        check("down and a little right: down", STICK(.65f, .8f, -1), 1);
        check("right and a little down: right", STICK(.8f, .65f, -1), 3);
        check("held down, turning to the diagonal: still down", STICK(.75f, .7f, 1), 1);
        check("held down, clearly right now: right", STICK(.9f, .5f, 1), 3);
        check("held down, back to half: still down", STICK(0.f, .4f, 1), 1);
        check("held down, let go", STICK(.1f, .2f, 1), -1);
        check("a weak diagonal: nothing", STICK(.5f, .5f, -1), -1);
    }
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
