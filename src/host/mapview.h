/* Which part of a map the map page's picture shows (mappage.c). No engine: tools/win/mapview-test.c runs the same code on made-up maps.
 * Cells are the map's tiles; a view is w x h dots at t dots a tile. */
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include "../runtime/mapdata.h"

typedef struct { int x0, y0, x1, y1; } mv_box;
/* rooms lie in a field of one and the same empty tile (the corner's): what is inside of it. live as in mappic_draw */
static inline void mv_used(const md_map *m, const uint16_t *const *live, mv_box *o) {
    const uint16_t none = m->nlayers ? (live && live[0] ? live[0] : m->layer[0].cell)[0] : 0;
    *o = (mv_box){m->w, m->h, 0, 0};
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            int is = 0;
            for (int l = 0; l < m->nlayers && !is; l++) {
                const uint16_t v = (live && live[l] ? live[l] : m->layer[l].cell)[(size_t)y * (size_t)m->w + (size_t)x];
                is = m->layer[l].index ? (v & 255) != 0 : v != none;
            }
            if (!is) continue;
            if (x < o->x0) o->x0 = x;
            if (y < o->y0) o->y0 = y;
            if (x >= o->x1) o->x1 = x + 1;
            if (y >= o->y1) o->y1 = y + 1;
        }
}
static inline void mv_add(mv_box *o, int x, int y) {  /* a mark may lie in the empty field */
    if (x < o->x0) o->x0 = x;
    if (y < o->y0) o->y0 = y;
    if (x >= o->x1) o->x1 = x + 1;
    if (y >= o->y1) o->y1 = y + 1;
}
static inline void mv_rim(const md_map *m, mv_box *o) {  /* one cell of the field around it; nothing found = the whole map */
    if (o->x1 <= o->x0 || o->y1 <= o->y0) { *o = (mv_box){0, 0, m->w, m->h}; return; }
    o->x0 -= o->x0 > 0; o->y0 -= o->y0 > 0; o->x1 += o->x1 < m->w; o->y1 += o->y1 < m->h;
}
/* one direction: the map's dot at the picture's left (upper) edge. a..b = the rooms, all = the map's cells, *c = the middle, in cells, as the player has moved it.
 * dark: the empty field looks like what lies past the map, so nobody sees where the map ends and the rooms are in the middle. Else (sea, grass, trees) one sees it: the
 * whole map lies in the middle, or, where it is larger than the picture, the picture never shows what is past it. Never a strip on one side and a cut on the other */
static inline int mv_at(float *c, int a, int b, int all, int dark, int t, int win) {
    const float half = (float)win / 2 / (float)t;
    if ((b - a) * t <= win) *c = (float)(a + b) / 2;
    if (!dark) { a = 0; b = all; }
    if ((b - a) * t <= win) *c = (float)(a + b) / 2;
    else *c = *c < (float)a + half ? (float)a + half : *c > (float)b - half ? (float)b - half : *c;
    return (int)floorf(*c * (float)t - (float)win / 2 + .5f);
}
/* What lies past the map where one can see its end, for a picture that is larger than the map: ground only, taken from the map's own edge.
 * cell = the ground layer's tiles. The tile at the edge if the map goes on like that inside, too (one tile, or up to four in turn); else (a cloud, a tree, a rail at the very
 * edge) that of the nearest place along the edge that does. -1 = nothing at this edge goes on */
static inline int mv_carry(const uint16_t *cell, int W, int H, int cx, int cy) {
    const int side = cx < 0 || cx >= W;  /* past the left or right end: look along y; else along x */
    const int x = cx < 0 ? 0 : cx >= W ? W - 1 : cx, y = cy < 0 ? 0 : cy >= H ? H - 1 : cy;
    const int len = side ? H : W, deep = side ? W : H, at = side ? y : x, low = side ? cx < 0 : cy < 0;
    const int far = side ? (low ? -cx : cx - W + 1) : (low ? -cy : cy - H + 1);  /* 1 = next to the map */
    for (int d = 0; d < 2 * len; d++) {
        const int p = at + (d & 1 ? -(d + 1) / 2 : d / 2);
        if (p < 0 || p >= len) continue;
        const uint16_t *e = cell + (side ? (size_t)p * (size_t)W + (size_t)(low ? 0 : W - 1) : (size_t)(low ? 0 : H - 1) * (size_t)W + (size_t)p);
        const ptrdiff_t in = (side ? 1 : W) * (low ? 1 : -1);  /* from the edge inwards */
        for (int n = 1; n <= 4; n++) {
            const int look = n == 1 ? 5 : 3 * n;
            if (look > deep) break;
            int same = 1;
            for (int k = 0; k < look - n && same; k++) same = e[k * in] == e[(k + n) * in];
            if (same) return e[(n - far % n) % n * in];
        }
    }
    return -1;
}
/* a corner's tile that is nowhere near it a second time was put away there and is no ground (0:800: a fence in the wood) */
static inline int mv_odd(const uint16_t *cell, int W, int H, int right, int low) {
    if (W < 4 || H < 4) return 0;
    const int x = right ? W - 1 : 0, y = low ? H - 1 : 0;
    const uint16_t v = cell[(size_t)y * (size_t)W + (size_t)x];
    int n = 0;
    for (int b = 0; b < 4; b++)
        for (int a = 0; a < 4; a++) n += cell[(size_t)(low ? y - b : b) * (size_t)W + (size_t)(right ? x - a : a)] == v;
    return n == 1;
}
