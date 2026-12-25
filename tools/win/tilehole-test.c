/* Unit test of src/runtime/tilehole.h (tools/ci/host-checks.sh runs it): only the two empty cave tiles, only where they are the lowest thing in a cell.
 *   cc -O1 -Wall -Werror -o tilehole-test tools/win/tilehole-test.c && ./tilehole-test */
#include "../../src/runtime/tilehole.h"
#include <stdio.h>
#include <string.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
enum { W = 4, H = 2, N = W * H };
static void put(uint8_t *l, int i, int slot, int tile) { l[2 * i] = (uint8_t)tile; l[2 * i + 1] = (uint8_t)slot; }
static int at(const uint8_t *l, int i) { return l[2 * i + 1] << 8 | l[2 * i]; }
int main(void) {
    uint8_t a[2 * N], b[2 * N], a0[2 * N], b0[2 * N];
    uint8_t *two[2] = {a, b}, *gap[3] = {NULL, a, b};
    const int cave[2] = {7, 51}, other[2] = {5, 9}, second[2] = {9, 32};
    OK(tilehole_fill(7, 46) == 34 && tilehole_fill(32, 46) == 34 && tilehole_fill(7, 111) == 1 && tilehole_fill(32, 111) == 1, "46 gets 34, 111 gets 1, in both cave sets");
    OK(!tilehole_fill(5, 44) && !tilehole_fill(5, 46) && !tilehole_fill(7, 44) && !tilehole_fill(7, 34) && !tilehole_fill(32, 1) && !tilehole_fill(7, 0), "no other tile, no other set (5:44 is the canal's opening)");

    memset(a, 0, sizeof a); memset(b, 0, sizeof b);
    put(a, 0, 0, 46);                      /* the hole: lowest, nothing above */
    put(a, 1, 0, 46); put(b, 1, 0, 46);    /* as 0:3001 (5,32): the same tile above it too */
    put(a, 2, 0, 34); put(b, 2, 0, 46);    /* as the game means it: over the rock */
    put(a, 3, 0, 18); put(b, 3, 0, 111);
    put(b, 4, 0, 111);                     /* nothing below it on the lower layer: it is the lowest */
    put(a, 5, 1, 46);                      /* slot 1 is another sheet */
    put(a, 6, 0, 111);
    memcpy(a0, a, sizeof a); memcpy(b0, b, sizeof b);
    OK(tilehole_map(W, H, 2, two, cave) == 4, "four cells filled");
    OK(at(a, 0) == 34 && at(a, 1) == 34 && at(b, 4) == 1 && at(a, 6) == 1, "each gets its ground, in the layer it lies in");
    OK(at(b, 1) == 46 && at(a, 2) == 34 && at(b, 2) == 46 && at(a, 3) == 18 && at(b, 3) == 111 && at(a, 5) == (1 << 8 | 46) && at(a, 7) == 0 && at(b, 0) == 0, "everything else is as it was");
    OK(tilehole_map(W, H, 2, two, cave) == 0, "a second time changes nothing");

    memcpy(a, a0, sizeof a); memcpy(b, b0, sizeof b);
    OK(tilehole_map(W, H, 2, two, other) == 0 && !memcmp(a, a0, sizeof a) && !memcmp(b, b0, sizeof b), "a map with other sheets is not touched");
    OK(tilehole_map(W, H, 2, two, second) == 1 && at(a, 5) == (1 << 8 | 34) && at(a, 0) == 46, "the cave set in slot 1: its cells only, the slot stays");
    memcpy(a, a0, sizeof a); memcpy(b, b0, sizeof b);
    OK(tilehole_map(W, H, 3, gap, cave) == 4 && at(a, 0) == 34, "a layer that is not there is passed over");
    OK(tilehole_map(0, H, 2, two, cave) == 0 && tilehole_map(W, H, 0, two, cave) == 0, "no size, no layers: nothing");
    return g_fail;
}
