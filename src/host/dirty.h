/* What moved on a page: every frame the page notes each shape it would draw, in its drawing order, with the box it draws in. Compared with the last frame's
 * notes that gives the boxes in which the picture is another one, and only they are drawn again (each a pass of the whole page with a clip on that box).
 * The page itself does not say what moves. No drawing here: overlay.c and bluepage.c use it; test: tools/win/dirty-test.c.
 *     dirty_begin(&d, page); dirty_add(&d, note, x0, y0, x1, y1) ..; n = dirty_end(&d, w, h, box);
 * page: a number of what everything depends on (sizes, canvases, font): another one = all of it. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum { DIRTY_MAX = 8, DIRTY_ALL = -1 };
#define DIRTY_H0 14695981039346656037ull
typedef struct { int x0, y0, x1, y1; } dirty_box_t;             /* x0 <= x < x1, y0 <= y < y1 */
typedef struct { uint64_t note; dirty_box_t b; } dirty_shape_t;
typedef struct { dirty_shape_t *now, *last; int n, nlast, cap; uint64_t page, last_page; int lost; } dirty_t;  /* all 0 = nothing drawn yet */

static inline uint64_t dirty_mix(uint64_t h, const void *p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull; return h; }
static inline void dirty_begin(dirty_t *d, uint64_t page) { d->n = 0; d->lost = 0; d->page = page; }
static inline void dirty_reset(dirty_t *d) { d->nlast = 0; d->last_page = 0; }  /* the canvas was used for something else: all of it next time */
/* a box without an inside = not known: all of it is drawn again when this shape is another one (a shape that draws nothing is not to be added) */
static inline void dirty_add(dirty_t *d, uint64_t note, int x0, int y0, int x1, int y1) {
    if (d->n == d->cap) {
        const int cap = d->cap ? d->cap * 2 : 256;
        dirty_shape_t *const l = realloc(d->last, sizeof *l * (size_t)cap), *const m = l ? realloc(d->now, sizeof *m * (size_t)cap) : NULL;
        if (l) d->last = l;
        if (!m) { d->lost = 1; return; }
        d->now = m; d->cap = cap;
    }
    d->now[d->n++] = (dirty_shape_t){note, {x0, y0, x1, y1}};
}
static inline int dirty_same(const dirty_shape_t *a, const dirty_shape_t *b) { return a->note == b->note && a->b.x0 == b->b.x0 && a->b.y0 == b->b.y0 && a->b.x1 == b->b.x1 && a->b.y1 == b->b.y1; }
static inline dirty_box_t dirty_union(dirty_box_t a, dirty_box_t b) { return (dirty_box_t){a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1}; }
static inline int64_t dirty_area(dirty_box_t b) { return (int64_t)(b.x1 - b.x0) * (b.y1 - b.y0); }
/* one more box. Two become one where that is no more to draw than both apart (and what one more pass of the page costs: PASS), and the two that fit best when there are too
 * many. That two of them touch is no reason: windows touch through their shadows, and one row of a list and the window beside it would be the whole page */
static inline int dirty_put(dirty_box_t *o, int n, dirty_box_t b, int w, int h) {
    const int64_t pass = (int64_t)w * h / 256;
    b = (dirty_box_t){b.x0 < 0 ? 0 : b.x0, b.y0 < 0 ? 0 : b.y0, b.x1 > w ? w : b.x1, b.y1 > h ? h : b.y1};
    if (b.x0 >= b.x1 || b.y0 >= b.y1) return n;  /* (outside the canvas) */
    for (;;) {
        int best = -1;
        int64_t least = INT64_MAX;
        for (int i = 0; i < n; i++) { const int64_t more = dirty_area(dirty_union(b, o[i])) - dirty_area(b) - dirty_area(o[i]); if (more < least) { least = more; best = i; } }
        if (n < DIRTY_MAX && (best < 0 || least > pass)) { o[n] = b; return n + 1; }
        b = dirty_union(b, o[best]); o[best] = o[--n];
    }
}
/* boxes that lie over each other would draw that place twice: where the one goes right across the other, the other ends there. A corner on a corner stays (it is only drawn twice) */
static inline int dirty_trim(dirty_box_t *o, int n) {
    for (int i = 0; i < n; i++) for (int k = 0; k < n; k++) {
        const dirty_box_t a = o[k];
        dirty_box_t *const b = &o[i];
        if (i == k || a.x0 >= b->x1 || b->x0 >= a.x1 || a.y0 >= b->y1 || b->y0 >= a.y1) continue;
        const int tall = a.y0 <= b->y0 && a.y1 >= b->y1, wide = a.x0 <= b->x0 && a.x1 >= b->x1;
        if (tall && wide) { *b = o[--n]; i = -1; break; }
        if (tall && a.x0 <= b->x0) b->x0 = a.x1; else if (tall && a.x1 >= b->x1) b->x1 = a.x0;
        else if (wide && a.y0 <= b->y0) b->y0 = a.y1; else if (wide && a.y1 >= b->y1) b->y1 = a.y0;
    }
    return n;
}
/* the boxes to draw again (they may touch, and lie over each other at a corner), 0 = the picture is the same, DIRTY_ALL = all of it. The notes are the last frame's from now on.
 * Unchanged are only shapes that are in both lists in the same order: so at a place outside the boxes the same shapes lie over each other as before */
static inline int dirty_end(dirty_t *d, int w, int h, dirty_box_t out[DIRTY_MAX]) {
    enum { REACH = 256 };  /* how far a shape is looked for when others came or went */
    int n = d->lost || !d->nlast || d->page != d->last_page ? DIRTY_ALL : 0, i = 0, j = 0;
    while (n != DIRTY_ALL && (i < d->n || j < d->nlast)) {
        if (i < d->n && j < d->nlast && dirty_same(&d->now[i], &d->last[j])) { i++; j++; continue; }
        int di = d->n - i, dj = d->nlast - j;  /* so many of each are not in the other list; the nearest pair that is the same again (none: the rest) */
        for (int off = 1, hit = 0; off <= REACH && !hit; off++)
            for (int a = 0; a <= off; a++) if (i + a < d->n && j + off - a < d->nlast && dirty_same(&d->now[i + a], &d->last[j + off - a])) { di = a; dj = off - a; hit = 1; break; }
        for (int k = 0; k < di + dj && n != DIRTY_ALL; k++) {
            const dirty_box_t b = k < di ? d->now[i + k].b : d->last[j + k - di].b;
            n = b.x0 >= b.x1 || b.y0 >= b.y1 ? DIRTY_ALL : dirty_put(out, n, b, w, h);
        }
        i += di; j += dj;
    }
    if (n > 0) n = dirty_trim(out, n);
    dirty_shape_t *const t = d->last;
    d->last = d->now; d->now = t;
    d->nlast = d->lost ? 0 : d->n; d->last_page = d->page;
    return n;
}
