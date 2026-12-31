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
/* from where to where mv_at can go in that direction */
static inline void mv_range(int a, int b, int all, int dark, int t, int win, int *lo, int *hi) {
    float c = -1e6f, d = 1e6f;
    *lo = mv_at(&c, a, b, all, dark, t, win); *hi = mv_at(&d, a, b, all, dark, t, win);
}
/* A map that can be moved, in square pieces of `side` dots, counted from the map's corner (so there are some before 0, too): each is drawn once, when the view comes
 * near it, and shown from then on; where there is no room for a new one the one that was not seen for the longest time goes. So the size of the map does not matter */
enum { MV_PIECES = 256 };
typedef struct { int x, y; unsigned seen; } mv_piece;             /* seen: the frame it was last in the view or was made; 0 = an empty place */
typedef struct { mv_piece p[MV_PIECES]; int n; unsigned now; } mv_set;  /* n: how many it may keep; now: the frame, from 1 */
static inline int mv_down(int a, int side) { return a >= 0 ? a / side : -((-a + side - 1) / side); }
static inline mv_box mv_pieces(int x0, int y0, int x1, int y1, int side) { return (mv_box){mv_down(x0, side), mv_down(y0, side), mv_down(x1 - 1, side) + 1, mv_down(y1 - 1, side) + 1}; }
static inline int mv_find(const mv_set *s, int x, int y) { for (int i = 0; i < s->n; i++) if (s->p[i].seen && s->p[i].x == x && s->p[i].y == y) return i; return -1; }
/* the next piece to be drawn: in the view 2, near it 1 (in `all`, the nearest to its middle first), none is missing 0 */
static inline int mv_want(const mv_set *s, mv_box view, mv_box all, int *x, int *y) {
    int near = 2;
    while (near > 0 && (view.x1 - view.x0 + 2 * near) * (view.y1 - view.y0 + 2 * near) > s->n) near--;
    int best = 0, far = 0;
    for (int b = view.y0 - near; b < view.y1 + near; b++) for (int a = view.x0 - near; a < view.x1 + near; a++) {
        const int in = a >= view.x0 && a < view.x1 && b >= view.y0 && b < view.y1;
        if ((!in && (best == 2 || a < all.x0 || a >= all.x1 || b < all.y0 || b >= all.y1)) || mv_find(s, a, b) >= 0) continue;
        const int dx = 2 * a + 1 - view.x0 - view.x1, dy = 2 * b + 1 - view.y0 - view.y1, d = dx * dx + dy * dy;
        if (in > best - 1 || d < far) { best = in + 1; far = d; *x = a; *y = b; }
    }
    return best;
}
/* its place: an empty one, else the longest unseen one that is not in the view; -1 = none (more in the view than it may keep) */
static inline int mv_place(mv_set *s, mv_box view, int x, int y) {
    int at = -1;
    for (int i = 0; i < s->n; i++) {
        const mv_piece *p = &s->p[i];
        if (p->seen && p->x >= view.x0 && p->x < view.x1 && p->y >= view.y0 && p->y < view.y1) continue;
        if (at < 0 || p->seen < s->p[at].seen) at = i;
    }
    if (at >= 0) s->p[at] = (mv_piece){x, y, s->now};
    return at;
}
/* a move from a to b, ms after it began: evenly, in MV_MOVE ms. A held button begins the next one before the end of the last, so the map goes on at one speed */
enum { MV_MOVE = 150 };
static inline int mv_glide(int a, int b, float ms) { return ms >= MV_MOVE ? b : ms <= 0 ? a : (int)floorf((float)a + (float)(b - a) * ms / MV_MOVE + .5f); }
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
/* Maps the game begins again past their end (m->layer[].round): may the picture do that, too? Bits as there. The lowest layer always may
 * if the next one goes on otherwise: the sky behind a ship. The whole map: not where a door, an exit or a chest would be seen a second time, the player would look for it. Asked for the widest and the highest picture a page
 * has, so every screen gives the same answer; MV_NEAR = a house around its door */
enum { MV_NEAR = 5 };
static inline int mv_again(const md_map *m, int l) {
    const int own = m->layer[l].round;
    if (!own || (!l && m->nlayers > 1 && m->layer[1].round != own)) return own;
    const int kx = (m->h * 9 / 5 - m->w + 1) / 2 + MV_NEAR, ky = (m->w * 5 / 6 - m->h + 1) / 2 + MV_NEAR;  /* cells of the next copy that are seen, and a house */
    int twice = 0;
    for (int i = 0; i < m->nexit + m->nchest; i++) {
        const int e = i < m->nexit, c = i - m->nexit;
        if (e && !m->exit[i].plain) continue;
        const int x0 = e ? m->exit[i].x : m->chest[c].x, y0 = e ? m->exit[i].y : m->chest[c].y, x1 = x0 + (e ? m->exit[i].w : 1), y1 = y0 + (e ? m->exit[i].h : 1);
        twice |= (x0 < kx || x1 > m->w - kx) | (y0 < ky || y1 > m->h - ky) << 1;
    }
    return own & ~twice;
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
