/* Test of which part of a map the map page shows (src/host/mapview.h) on made-up maps, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o mapview-test tools/win/mapview-test.c -lm && ./mapview-test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/host/mapview.h"

static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static uint32_t g_x = 7;
static int rnd(int n) { g_x ^= g_x << 13; g_x ^= g_x >> 17; g_x ^= g_x << 5; return (int)(g_x % (uint32_t)n); }
static uint16_t g_c0[128 * 128], g_c1[128 * 128];
static md_map g_m;
static void map(int w, int h, mv_box in) {  /* a field of tile 5 with rooms from in.x0, in.y0 to before in.x1, in.y1 */
    memset(&g_m, 0, sizeof g_m);
    g_m.w = w; g_m.h = h; g_m.nlayers = 2;
    g_m.layer[0].cell = g_c0; g_m.layer[1].cell = g_c1; g_m.layer[1].index = 2;
    for (int i = 0; i < w * h; i++) { const int x = i % w, y = i / w; g_c0[i] = x >= in.x0 && x < in.x1 && y >= in.y0 && y < in.y1 ? 9 : 5; g_c1[i] = 0; }
}
static int fit(const mv_box *v, int w, int h) { int a = w / (v->x1 - v->x0), b = h / (v->y1 - v->y0); a = a < b ? a : b; return a < 1 ? 1 : a > 48 ? 48 : a; }
/* the two promises for one direction, in dots */
static int even(int at, int all, int t, int win) {
    const int before = at < 0 ? -at : 0, after = at + win > all * t ? at + win - all * t : 0;
    return (!before && !after) || (abs(before - after) <= 1 && at <= 0 && at + win >= all * t);  /* no black at all, or the same on both sides and nothing cut off */
}
int main(void) {
    mv_box v;
    map(40, 30, (mv_box){12, 5, 20, 9});
    mv_used(&g_m, NULL, &v);
    check(v.x0 == 12 && v.y0 == 5 && v.x1 == 20 && v.y1 == 9, "the rooms in a field of one tile");
    g_c1[29 * 40 + 39] = 3;
    mv_used(&g_m, NULL, &v);
    check(v.x1 == 40 && v.y1 == 30, "something on an upper layer counts");
    g_c1[29 * 40 + 39] = 0;
    mv_used(&g_m, NULL, &v); mv_add(&v, 3, 28); mv_rim(&g_m, &v);
    check(v.x0 == 2 && v.y0 == 4 && v.x1 == 21 && v.y1 == 30, "a mark in the field, and one cell around");
    map(9, 9, (mv_box){0, 0, 0, 0}); mv_used(&g_m, NULL, &v); mv_rim(&g_m, &v);
    check(!v.x0 && !v.y0 && v.x1 == 9 && v.y1 == 9, "nothing but field: all of it");
    static const int win[][2] = {{830, 578}, {1244, 866}, {2490, 1734}, {822, 720}, {1240, 1130}, {415, 289}, {200, 700}};  /* 16:9 in three sizes, a taller page, small, narrow */
    int black = 0, shown = 0, reach = 0, dark = 0, n = 0;
    for (int i = 0; i < 40000; i++) {
        const int w = 3 + rnd(120), h = 3 + rnd(120), x = rnd(w), y = rnd(h), s = rnd(7), W = win[s][0], H = win[s][1];
        map(w, h, (mv_box){x, y, x + 1 + rnd(w - x), y + 1 + rnd(h - y)});
        mv_used(&g_m, NULL, &v); mv_rim(&g_m, &v);
        const int t = fit(&v, W, H), big = 16 << rnd(3);
        float cx = (float)rnd(w), cy = (float)rnd(h);
        n++;
        int ox = mv_at(&cx, v.x0, v.x1, w, 0, t, W), oy = mv_at(&cy, v.y0, v.y1, h, 0, t, H);  /* the whole view, the map's end can be seen */
        black += even(ox, w, t, W) && even(oy, h, t, H);
        shown += ((v.x1 - v.x0) * t > W || (ox <= v.x0 * t && ox + W >= v.x1 * t)) && ((v.y1 - v.y0) * t > H || (oy <= v.y0 * t && oy + H >= v.y1 * t));
        ox = mv_at(&cx, v.x0, v.x1, w, 1, t, W); oy = mv_at(&cy, v.y0, v.y1, h, 1, t, H);  /* in the dark: the rooms in the middle */
        dark += ((v.x1 - v.x0) * t > W || abs(2 * ox + W - (v.x0 + v.x1) * t) <= 1) && ((v.y1 - v.y0) * t > H || abs(2 * oy + H - (v.y0 + v.y1) * t) <= 1);
        int ok = 1;
        for (int k = 0; k < 9; k++) {  /* zoomed, pushed to every side: no strip, and each side of the rooms can be reached */
            cx = k % 3 == 0 ? -500 : k % 3 == 1 ? (float)w / 2 : 500; cy = k / 3 == 0 ? -500 : k / 3 == 1 ? (float)h / 2 : 500;
            ox = mv_at(&cx, v.x0, v.x1, w, 0, big, W); oy = mv_at(&cy, v.y0, v.y1, h, 0, big, H);
            ok &= even(ox, w, big, W) && even(oy, h, big, H);
            ok &= (k % 3 != 0 || ox <= v.x0 * big) && (k % 3 != 2 || ox + W >= v.x1 * big) && (k / 3 != 0 || oy <= v.y0 * big) && (k / 3 != 2 || oy + H >= v.y1 * big);
        }
        reach += ok;
    }
    check(black == n, "40,000 maps, the whole view: no black strip on one side, none at all while something is cut off");
    check(shown == n, "all rooms and marks are in it");
    check(dark == n, "in the dark the rooms are in the middle");
    check(reach == n, "zoomed in, at every edge: the same, and every side of the rooms can be seen");
    /* past the map's end */
    map(12, 10, (mv_box){4, 3, 8, 7});
    check(mv_carry(g_c0, 12, 10, -3, 5) == 5 && mv_carry(g_c0, 12, 10, 14, 5) == 5 && mv_carry(g_c0, 12, 10, 6, -1) == 5 && mv_carry(g_c0, 12, 10, 40, 40) == 5, "sea goes on past every side and corner");
    g_c0[5 * 12] = 77; g_c0[6 * 12 + 11] = 78;
    check(mv_carry(g_c0, 12, 10, -1, 5) == 5 && mv_carry(g_c0, 12, 10, 12, 6) == 5, "a cloud at the very edge is not carried on");
    for (int i = 0; i < 12 * 10; i++) g_c0[i] = (uint16_t)(20 + (i % 12 + i / 12) % 2);
    int ok = 1;
    for (int y = 0; y < 10; y++) for (int x = 1; x < 9; x++) ok &= mv_carry(g_c0, 12, 10, -x, y) == 20 + (x + y) % 2 && mv_carry(g_c0, 12, 10, 11 + x, y) == 20 + (11 + x + y) % 2;
    check(ok, "a chequered wood goes on in step");
    for (int i = 0; i < 12 * 10; i++) g_c0[i] = (uint16_t)(30 + i % 12 % 3);
    ok = 1;
    for (int x = 1; x < 9; x++) ok &= mv_carry(g_c0, 12, 10, -x, 4) == 30 + (300 - x) % 3 && mv_carry(g_c0, 12, 10, 11 + x, 4) == 30 + (11 + x) % 3;
    check(ok, "a horizon of three tiles in turn, too");
    for (int i = 0; i < 12 * 10; i++) g_c0[i] = (uint16_t)i;
    check(mv_carry(g_c0, 12, 10, -1, 4) == -1, "nothing at the edge goes on: said so");
    map(12, 10, (mv_box){4, 3, 8, 7}); g_c0[9 * 12 + 11] = 99;
    check(mv_odd(g_c0, 12, 10, 1, 1) && !mv_odd(g_c0, 12, 10, 0, 1) && !mv_odd(g_c0, 12, 10, 1, 0), "a tile put away in a corner is known");
    uint16_t one[1] = {3};
    check(mv_carry(one, 1, 1, 5, 5) == -1 && !mv_odd(one, 1, 1, 1, 1), "a map of one cell");
    int in = 1;
    for (int i = 0; i < 20000; i++) {  /* any map, any cell: only tiles of the map, nothing read past it (the address checker looks) */
        const int w = 1 + rnd(20), h = 1 + rnd(20), kinds = 1 + rnd(4);
        uint16_t *m = malloc((size_t)(w * h) * 2);
        for (int k = 0; k < w * h; k++) m[k] = (uint16_t)rnd(kinds);
        const int x = rnd(2) ? -1 - rnd(30) : w + rnd(30), y = rnd(60) - 20, v = mv_carry(m, w, h, x, y), u = mv_carry(m, w, h, rnd(w), rnd(2) ? -1 - rnd(30) : h + rnd(30));
        in &= v >= -1 && v < kinds && u >= -1 && u < kinds;
        mv_odd(m, w, h, rnd(2), rnd(2));
        free(m);
    }
    check(in, "20,000 maps: always a tile of the map or none");
    return g_bad != 0;
}
