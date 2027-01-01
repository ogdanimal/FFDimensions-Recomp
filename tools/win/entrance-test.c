/* Test of the scenes' walk-in rule (src/runtime/entrance.h): who is hidden outside the original view, and until when. No game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o entrance-test tools/win/entrance-test.c -lm && ./entrance-test */
#include <stdio.h>
#include <stdlib.h>
#define FFD_TESTHOOKS_H  /* (its switch is a file of the build) */
#define test_getenv(n) getenv(n)
static void rt_log(const char *f, ...) { (void)f; }
#include "../../src/runtime/entrance.h"
#include "../../src/runtime/mapedge.h"

static int64_t g_ns;
int64_t ff_eng_ref_ns(void) { return g_ns; }

static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static int g_cx, g_cy, g_map = 1;                      /* the view's middle, in cells */
static void frames(int n) { while (n--) { g_ns += 16666667; ent_new_frame(g_map, g_cx * 32, g_cy * 32, 0); } }
enum { PERSON = 1, PROPELLER = 19, FLAME = 14 };
static int draw(int idx, int kind, int cx, int cy, int event, int nowhere, int walk) {  /* one frame; 1 = it is drawn. walk: a walk command to the right runs */
    ent_in a = {.idx = idx, .x = cx * 32 + 16 + (walk ? 4 : 0), .y = cy * 32 + 16, .state = walk ? 4 : 2, .action = walk ? 2 : 0, .cmd = walk ? 3 : -1, .n1 = walk ? 6 : -1, .halfw = 576, .halfh = 324,
                .mapw = 64 * 32, .maph = 64 * 32, .event = event, .kind = kind, .nowhere = nowhere};
    a.relx = a.x - g_cx * 32 - 16; a.rely = a.y - g_cy * 32 - 16; a.drawx = a.x; a.drawy = a.y;
    frames(1);
    return !ent_actor(&a).skip;
}
static int steady(int n, int idx, int kind, int cx, int cy, int event, int nowhere) { int d = 0; while (n--) d = draw(idx, kind, cx, cy, event, nowhere, 0); return d; }
static void new_map(void) { g_map++; g_cx = g_cy = 20; frames(1); }

int main(void) {
    new_map(); steady(12, 1, PERSON, 20, 21, 1, 0); frames(24);
    check(!steady(3, 2, PERSON, 34, 20, 1, 0), "a scene puts a person outside the original view: not drawn until it walks");
    check(steady(3, 3, PROPELLER, 34, 20, 1, 0) && steady(3, 4, FLAME, 34, 20, 1, 0), "a propeller, a fire: drawn at once");
    check(steady(3, 5, PERSON, 27, 20, 1, 0), "inside it: drawn");
    new_map();
    check(!steady(60, 6, PERSON, 32, 20, 0, 1), "a person on no ground, no scene runs: not drawn");
    check(steady(60, 7, PERSON, 32, 20, 0, 0), "the same on a floor: drawn");
    check(steady(60, 8, PROPELLER, 32, 20, 0, 1), "a thing in the sky: drawn");
    int hid = 1;
    for (int i = 0; i < 10; i++) { g_cx = 20 + (i & 1); hid &= !draw(6, PERSON, 32, 20, 1, 1, 0); }
    check(hid, "nor while the camera moves");
    g_cx = 26; steady(30, 9, PERSON, 33, 20, 0, 1);
    check(steady(20, 9, PERSON, 33, 20, 0, 1), "the original view has reached it: drawn");
    g_cx = 18;
    check(steady(20, 9, PERSON, 33, 20, 0, 1), "and it stays, wherever the camera goes");
    check(!steady(20, 9, PERSON, 33, 34, 0, 1), "a script puts it away again: not drawn");
    new_map(); steady(40, 10, PERSON, 32, 20, 1, 1);
    int seen = 0;
    for (int i = 0; i < 20; i++) seen = draw(10, PERSON, 32, 20, 1, 1, 1);
    check(seen, "it sets out from there: drawn");
    /* things on a layer that goes round: a map of 29 rows, the view 648 dots high; the wheel at row 9, the hero at row 28, then at row 13 */
    check(mapedge_wrap_copy(9 * 32 - (28 * 32 - 324), 324, 29 * 32, 208), "the ship's wheel a second time below the ship: not drawn");
    check(!mapedge_wrap_copy(9 * 32 - (13 * 32 - 324), 324, 29 * 32, 208) && !mapedge_wrap_copy(21 * 32 - (13 * 32 - 324), 324, 29 * 32, 208), "the wheel, the propellers themselves: drawn");
    check(!mapedge_wrap_copy(9 * 32 - (28 * 32 - 192), 192, 24 * 32, 208), "a copy inside the original view: as the game");
    check(!mapedge_wrap_copy(23 * 32 - (12 * 32 - 576), 576, 25 * 32, 336) && !mapedge_wrap_copy(1 * 32 - (12 * 32 - 576), 576, 25 * 32, 336), "both propellers of a narrow ship, a view wider than the map: drawn");
    check(mapedge_wrap_copy(23 * 32 - (2 * 32 - 576), 576, 36 * 32, 336), "one far to the right, its copy at the left rim: not drawn");
    return g_bad != 0;
}
