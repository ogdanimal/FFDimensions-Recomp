/* softface.h: a speaker's face with soft edges (owner 12-31: "make sure the art isn't getting cut off at the edge"). The pictures of an art pack are cut at
 * their edges, by their square; in the window of 0.9.3 (Small, inside) the frame hides that. A larger face, or one that leans out, fades there instead: over 6
 * of the art's 160 pixels, only where the art touches the edge, never at the bottom, where the window ends. And a gap in the art (under a chin, between
 * the hair and a shoulder) that the window's left border runs through, closed all round: the window's colour in all of it, no border.
 * On a copy of the picture (portraits.c keeps it as a texture of its own); the pack's files are never changed.
 * Plain C, header only, no state. Unit test: tools/ci/talkbox-test.c. */
#ifndef FFD_SOFTFACE_H
#define FFD_SOFTFACE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "talkbox.h"

enum { SOFT_ROWS = 136 };  /* the highest window is 130 */
typedef struct {  /* in the game's units, from the face's upper left corner */
    float size;              /* the face's side */
    float left_to;           /* its left edge is soft above this (0 = nowhere, size = all of it); the right and the upper edge always are */
    float win_x, win_y;      /* the window's upper left corner; win_x < 0: no gap to fill */
    float border;            /* the window's border */
    uint32_t fill[SOFT_ROWS];  /* the window's colour, a unit each from its top down (r << 24 | g << 16 | b << 8 | a) */
} soft_face_t;

/* what a face of the message window needs; 0 = nothing, the picture as it is (Small in the window: as in 0.9.3). The colours are the caller's to fill in */
static inline int talk_soft(soft_face_t *s, const talk_face_t *f, const talk_box_t *b, int bottom, float border) {
    memset(s, 0, sizeof *s);
    if (!f->size || (!f->outside && f->size <= 86)) return 0;
    s->size = (float)f->size;
    s->win_x = f->outside && bottom ? (float)(f->shift - f->x) : -1;
    s->win_y = (float)b->top - f->y;
    s->left_to = f->outside ? s->size : s->win_y > 0 ? s->win_y : 0;  /* in the window: beside its border the edge is hidden */
    s->border = border;
    return 1;
}

/* side: 0 left, 1 right, 2 top. art: the picture as it was; lines: how many of the edge's pixels, from the top */
static inline void soft_edge(uint8_t *px, const uint8_t *art, int f, int side, int lines) {
    int n = (f * 6 + 80) / 160, q = (f * 3 + 80) / 160, sum = 0;
    if (n < 3) n = 3;
    if (f < 2 * n || f < 2 * q + 1) return;
#define SOFT_AT(i, d) ((side == 2 ? (d) * f + (i) : (i) * f + (side ? f - 1 - (d) : (d))) * 4 + 3)
#define SOFT_CUT(i) ((i) < lines && (art[SOFT_AT(i, 0)] > 89 || art[SOFT_AT(i, 1)] > 89))  /* the art goes on over this edge */
#define SOFT_IN(i) ((i) < 0 ? 0 : (i) >= f ? f - 1 : (i))
    for (int i = -q; i <= q; i++) sum += SOFT_CUT(SOFT_IN(i));
    for (int i = 0; i < f; i++) {
        float t = 2 * (float)sum / (float)(2 * q + 1);  /* (so the fade itself begins and ends softly along the edge) */
        if (t > 1) t = 1;
        for (int d = 0; d < n && t > 0; d++) {
            const float u = ((float)d + .5f) / (float)n, k = 1 - t * (1 - u * u * (3 - 2 * u));
            uint8_t *const a = px + SOFT_AT(i, d);
            *a = (uint8_t)((float)*a * k + .5f);
        }
        sum += SOFT_CUT(SOFT_IN(i + q + 1)) - SOFT_CUT(SOFT_IN(i - q));
    }
#undef SOFT_IN
#undef SOFT_CUT
#undef SOFT_AT
}
/* v: 0 = free, 1 = reached already (the start), 2 = a wall; all free pixels joined to a start become 1 */
static inline void soft_flood(uint8_t *v, int f, int *todo) {
    int n = 0;
    for (int i = 0; i < f * f; i++) if (v[i] == 1) todo[n++] = i;
    while (n) {
        const int i = todo[--n], x = i % f, y = i / f, to[4] = {x ? i - 1 : -1, x < f - 1 ? i + 1 : -1, y ? i - f : -1, y < f - 1 ? i + f : -1};
        for (int k = 0; k < 4; k++) if (to[k] >= 0 && !v[to[k]]) { v[to[k]] = 1; todo[n++] = to[k]; }
    }
}
static inline int soft_gap(uint8_t *px, int f, const soft_face_t *s) {  /* returns the pixels filled */
    const float k = (float)f / s->size;
    const int x0 = (int)(s->win_x * k), y0 = (int)((s->win_y + s->border) * k + .5f);
    int x1 = (int)((s->win_x + s->border) * k) + 1, n = 0;
    if (s->win_x < 0 || x0 >= f) return 0;
    if (x1 > f) x1 = f;
    uint8_t *v = malloc((size_t)f * (size_t)f * 2), *const w = v ? v + (size_t)f * (size_t)f : NULL;
    int *todo = malloc((size_t)f * (size_t)f * sizeof *todo);
    if (v && todo) {
#define SOFT_EACH(y, x) for (int y = 0; y < f; y++) for (int x = 0; x < f; x++)
        SOFT_EACH(y, x) v[y * f + x] = px[(y * f + x) * 4 + 3] > 127 ? 2 : !x || !y || x == f - 1 || y == f - 1;
        soft_flood(v, f, todo);  /* 1 = open to the picture's edge, 0 = closed all round */
        SOFT_EACH(y, x) w[y * f + x] = v[y * f + x] || y < y0 ? 2 : x >= x0 && x < x1;
        soft_flood(w, f, todo);  /* 1 = the closed gaps the border runs through */
        SOFT_EACH(y, x) {
            const int i = y * f + x;
            if (x >= x1 || !(w[i] == 1 || (x && w[i - 1] == 1) || (x < f - 1 && w[i + 1] == 1) || (y && w[i - f] == 1) || (y < f - 1 && w[i + f] == 1))) continue;  /* (and under the art's soft rim) */
            int r = (int)(((float)y + .5f) / k - s->win_y);
            r = r < 0 ? 0 : r >= SOFT_ROWS ? SOFT_ROWS - 1 : r;
            const uint32_t c = s->fill[r];
            uint8_t *const p = px + i * 4;
            const float a = (float)p[3] / 255, b = x >= x0 ? 1 : (float)(c & 255) / 255, o = a + b * (1 - a);  /* over the border: solid, or it would shine through */
            for (int j = 0; j < 3; j++) p[j] = (uint8_t)(o > 0 ? ((float)p[j] * a + (float)(c >> (24 - 8 * j) & 255) * b * (1 - a)) / o + .5f : 0);
            p[3] = (uint8_t)(o * 255 + .5f);
            n++;
        }
#undef SOFT_EACH
    }
    free(v);
    free(todo);
    return n;
}
/* px: RGBA, f x f, changed in place */
static inline void soft_face(uint8_t *px, int f, const soft_face_t *s) {
    if (f < 16 || s->size <= 0) return;
    uint8_t *const art = malloc((size_t)f * (size_t)f * 4);
    if (!art) return;
    memcpy(art, px, (size_t)f * (size_t)f * 4);
    soft_gap(px, f, s);
    const int lines = s->left_to >= s->size ? f : (int)(s->left_to * (float)f / s->size + .5f);
    if (lines > 0) soft_edge(px, art, f, 0, lines);
    soft_edge(px, art, f, 1, f);
    soft_edge(px, art, f, 2, f);
    free(art);
}
#endif
