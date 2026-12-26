/* Unit test of src/host/ratelist.h (the Frame rate row's choices): cc -O1 -Wall -Werror -o build/ut/ratelist tools/win/ratelist-test.c && build/ut/ratelist */
#include "../../src/host/ratelist.h"
#include <stdio.h>
#include <string.h>
static int bad;
static void want(int top, int saved, const char *w) {
    int l[RATE_LIST_MAX], n = rate_list(l, top, saved), k = 0;
    char g[128] = "";
    for (int i = 0; i < n; i++) k += snprintf(g + k, sizeof g - (size_t)k, "%s%d", i ? " " : "", l[i]);
    const int ok = !strcmp(g, w);
    printf("%s a %d Hz display, %d saved: %s%s%s\n", ok ? "PASS" : "FAIL", top, saved, g, ok ? "" : ", wanted ", ok ? "" : w);
    bad |= !ok;
}
int main(void) {
    want(60, 60, "0 30 60");
    want(120, 60, "0 60 40 30 120 90");
    want(144, 60, "0 72 48 36 144 120 90 60 30");
    want(165, 0, "0 83 55 41 165 144 120 90 60 30");
    want(240, 60, "0 120 80 60 240 165 144 90 30");
    want(75, 60, "0 38 60 30");
    want(90, 60, "0 45 30 90 60");
    want(100, 60, "0 50 33 90 60 30");
    want(59, 60, "0 30 60");        /* 59.94 read as 59: 60 stays offered */
    want(360, 0, "0 180 120 90 240 165 144 60 30");
    want(30, 60, "0 30 60");        /* a saved rate this display can't run: still there */
    want(60, 144, "0 30 60 144");
    want(60, 72, "0 30 60 72");
    want(120, 72, "0 60 40 30 120 90 72");
    want(0, 60, "0 60 30");         /* unknown */
    want(0, 120, "0 60 30 120");
    const int v[][2] = {{0, 1}, {30, 1}, {72, 1}, {500, 1}, {29, 0}, {501, 0}, {-1, 0}, {100000, 0}};
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        const int ok = rate_valid(v[i][0]) == v[i][1];
        printf("%s frame_rate=%d %s\n", ok ? "PASS" : "FAIL", v[i][0], v[i][1] ? "is kept" : "is not taken");
        bad |= !ok;
    }
    return bad;
}
