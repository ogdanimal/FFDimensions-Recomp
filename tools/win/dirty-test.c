/* Unit test of src/host/dirty.h (tools/ci/host-checks.sh runs it): the boxes of what moved, and 60000 random pages drawn box by box against whole ones.
 *   cc -O1 -Wall -Werror -o dirty-test tools/win/dirty-test.c && ./dirty-test */
#include "../../src/host/dirty.h"
#include <stdio.h>
#include <string.h>
static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
enum { W = 96, H = 64, MOST = 140 };
typedef struct { int n; dirty_shape_t s[MOST]; } page_t;
static uint32_t g_seed = 1;
static int rnd(int n) { g_seed = g_seed * 1664525u + 1013904223u; return (int)((g_seed >> 8) % (uint32_t)n); }
static dirty_shape_t shape(void) {
    const int x = rnd(W + 20) - 10, y = rnd(H + 20) - 10;
    return (dirty_shape_t){(uint64_t)rnd(9) + 1, {x, y, x + 1 + rnd(30), y + 1 + rnd(16)}};
}
static void draw(uint32_t *px, const page_t *p, const dirty_box_t *clip) {  /* what is under a shape shows in its colour: the order counts */
    const dirty_box_t c = clip ? *clip : (dirty_box_t){0, 0, W, H};
    for (int y = c.y0; y < c.y1; y++) for (int x = c.x0; x < c.x1; x++) px[y * W + x] = 0;
    for (int i = 0; i < p->n; i++) {
        const dirty_box_t b = p->s[i].b;
        for (int y = b.y0 > c.y0 ? b.y0 : c.y0; y < b.y1 && y < c.y1; y++) for (int x = b.x0 > c.x0 ? b.x0 : c.x0; x < b.x1 && x < c.x1; x++) px[y * W + x] = px[y * W + x] * 31 + (uint32_t)p->s[i].note;
    }
}
static int step(dirty_t *d, const page_t *p, uint64_t page, dirty_box_t *box) {
    dirty_begin(d, page);
    for (int i = 0; i < p->n; i++) dirty_add(d, p->s[i].note, p->s[i].b.x0, p->s[i].b.y0, p->s[i].b.x1, p->s[i].b.y1);
    return dirty_end(d, W, H, box);
}
static int is(dirty_box_t b, int x0, int y0, int x1, int y1) { return b.x0 == x0 && b.y0 == y0 && b.x1 == x1 && b.y1 == y1; }

int main(void) {
    dirty_t d = {0};
    dirty_box_t b[DIRTY_MAX];
    page_t p = {4, {{1, {0, 0, W, H}}, {2, {4, 4, 20, 12}}, {3, {60, 40, 80, 50}}, {4, {10, 30, 14, 34}}}}, q = p;
    OK(step(&d, &p, 7, b) == DIRTY_ALL, "the first time: all");
    OK(step(&d, &p, 7, b) == 0, "the same again: nothing");
    q.s[1].b = (dirty_box_t){4, 20, 20, 28};
    OK(step(&d, &q, 7, b) == 2 && ((is(b[0], 4, 4, 20, 12) && is(b[1], 4, 20, 20, 28)) || (is(b[1], 4, 4, 20, 12) && is(b[0], 4, 20, 20, 28))), "a shape moved: its old and its new place, two boxes");
    q.s[1].b = (dirty_box_t){4, 25, 20, 33};
    OK(step(&d, &q, 7, b) == 1 && is(b[0], 4, 20, 20, 33), "places that overlap: one box");
    q.s[2].note = 9;
    OK(step(&d, &q, 7, b) == 1 && is(b[0], 60, 40, 80, 50), "another colour at the same place: its box");
    q.s[1].b = (dirty_box_t){4, 25, 90, 60}; step(&d, &q, 7, b);
    page_t r = q; r.s[1] = q.s[2]; r.s[2] = q.s[1];
    OK(step(&d, &r, 7, b) == 1 && b[0].x0 <= 60 && b[0].y0 <= 40 && b[0].x1 >= 80 && b[0].y1 >= 50, "the same shapes in another order: drawn again where they overlap");
    page_t s = r; memmove(&s.s[1], &r.s[1], 3 * sizeof s.s[0]); memmove(&s.s[2], &r.s[1], 3 * sizeof s.s[0]); s.s[1] = (dirty_shape_t){5, {1, 1, 3, 3}}; s.n = 5;
    OK(step(&d, &s, 7, b) == 1 && is(b[0], 1, 1, 3, 3), "a new shape in the middle: only its box");
    OK(step(&d, &r, 7, b) == 1 && is(b[0], 1, 1, 3, 3), "it is gone: only its box");
    OK(step(&d, &r, 8, b) == DIRTY_ALL && step(&d, &r, 8, b) == 0, "another page number: all, once");
    r.s[3].b = (dirty_box_t){10, 30, 10, 34};
    OK(step(&d, &r, 8, b) == DIRTY_ALL, "a shape whose box is not known: all");
    OK(step(&d, &r, 8, b) == 0, "it stays as it is: nothing");
    r.s[3].note++;
    OK(step(&d, &r, 8, b) == DIRTY_ALL, "it is another one: all");
    r.s[3] = (dirty_shape_t){4, {W + 3, 0, W + 9, 9}}; step(&d, &r, 8, b); r.s[3].note++;
    OK(step(&d, &r, 8, b) == 0, "outside the canvas: nothing");
    dirty_reset(&d);
    OK(step(&d, &r, 8, b) == DIRTY_ALL, "after a reset: all");
    page_t m = {40, {{0}}};
    for (int i = 0; i < 40; i++) m.s[i] = (dirty_shape_t){1, {i % 8 * 12, i / 8 * 12, i % 8 * 12 + 4, i / 8 * 12 + 4}};
    step(&d, &m, 9, b);
    for (int i = 0; i < 40; i++) m.s[i].note = 2;
    const int many = step(&d, &m, 9, b);
    int in = 1;
    for (int i = 0; i < 40; i++) { int ok = 0; for (int k = 0; k < many; k++) ok |= b[k].x0 <= m.s[i].b.x0 && b[k].y0 <= m.s[i].b.y0 && b[k].x1 >= m.s[i].b.x1 && b[k].y1 >= m.s[i].b.y1; in &= ok; }
    OK(many > 0 && many <= DIRTY_MAX && in, "forty places: at most eight boxes, every place in one");

    /* the bestiary at 4K: a row of the list, and beside it two windows that got another height, a name, a picture. The windows' shadows reach the row's and the
     * picture's boxes; that is no reason to draw all of it as one */
    {
        const int w = 3764, h = 2080;
        dirty_box_t o[DIRTY_MAX], one = {w, h, 0, 0};
        static const dirty_box_t in[] = {{62, 256, 1404, 438}, {62, 438, 1404, 620}, {1637, 133, 2379, 821}, {2555, 63, 2887, 289}, {3222, 198, 3360, 774}, {1384, 807, 3764, 1500}, {1384, 1350, 3764, 2080}};
        int n = 0, all = 1;
        int64_t sum = 0;
        for (int i = 0; i < 7; i++) { n = dirty_put(o, n, in[i], w, h); one = dirty_union(one, in[i]); }
        n = dirty_trim(o, n);
        for (int i = 0; i < n; i++) sum += dirty_area(o[i]);
        for (int i = 0; i < 7; i++) for (int y = in[i].y0; y < in[i].y1; y += 3) for (int x = in[i].x0; x < in[i].x1; x += 3) { int ok = 0; for (int k = 0; k < n; k++) ok |= x >= o[k].x0 && x < o[k].x1 && y >= o[k].y0 && y < o[k].y1; all &= ok; }
        printf("  windows with shadows: %d boxes, %d%% of the page, as one %d%%\n", n, (int)(sum * 100 / ((int64_t)w * h)), (int)(dirty_area(one) * 100 / ((int64_t)w * h)));
        OK(all && sum * 100 < (int64_t)w * h * 60 && dirty_area(one) * 100 > (int64_t)w * h * 85, "windows that touch through their shadows: apart, and nothing left out");
    }

    /* random pages: some shapes changed, moved, new, gone or in another order; drawn box by box = drawn whole */
    static uint32_t kept[W * H], whole[W * H];
    long bad = 0, twice = 0, drawn = 0, worse = 0, none = 0, part = 0, all = 0;
    for (int run = 0; run < 600; run++) {
        page_t a = {20 + rnd(100), {{0}}};
        for (int i = 0; i < a.n; i++) a.s[i] = shape();
        dirty_reset(&d);
        for (int f = 0; f < 100; f++) {
            const int n = step(&d, &a, 3, b);
            if (n == DIRTY_ALL) { draw(kept, &a, NULL); all++; }
            for (int i = 0; i < n; i++) draw(kept, &a, &b[i]);
            none += n == 0; part += n > 0;
static uint8_t seen[W * H];
            memset(seen, 0, sizeof seen);
            dirty_box_t one = {W, H, 0, 0};
            long sum = 0;
            for (int i = 0; i < n; i++) { one = dirty_union(one, b[i]); sum += (long)dirty_area(b[i]); for (int y = b[i].y0; y < b[i].y1; y++) for (int x = b[i].x0; x < b[i].x1; x++) twice += seen[y * W + x]++ > 0; }
            drawn += sum; worse += n > 1 && sum > dirty_area(one);
            draw(whole, &a, NULL);
            bad += memcmp(kept, whole, sizeof kept) != 0;
            for (int c = rnd(5); c > 0; c--) {
                const int i = rnd(a.n), k = rnd(a.n);
                const dirty_shape_t t = a.s[i];
                switch (rnd(5)) {
                case 0: a.s[i].note = (uint64_t)rnd(9) + 1; break;
                case 1: a.s[i] = shape(); break;
                case 2: a.s[i] = a.s[k]; a.s[k] = t; break;
                case 3: if (a.n > 5) { memmove(&a.s[i], &a.s[i + 1], sizeof t * (size_t)(a.n - i - 1)); a.n--; } break;
                default: if (a.n < MOST) { memmove(&a.s[i + 1], &a.s[i], sizeof t * (size_t)(a.n - i)); a.s[i] = shape(); a.n++; } break;
                }
            }
        }
    }
    printf("  %ld frames: %ld whole, %ld in boxes, %ld the same\n", all + part + none, all, part, none);
    OK(!bad && part > 30000, "60000 random pages: box by box = drawn whole");
    printf("  %.1f%% of what is drawn is drawn twice; %ld times more than one box around all of it\n", 100. * (double)twice / (double)drawn, worse);
    OK(twice * 10 < drawn && worse * 100 < part, "hardly anything is drawn twice");
    return g_fail;
}
