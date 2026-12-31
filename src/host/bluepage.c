/* The blue game window's pages, see bluepage.h. Positions are those of the approved mockups, a 1920x1080 page scaled to the view. */
#include "bluepage.h"
#include "par.h"
#include "custom_assets.h"
#include "remap.h"
#include "settings.h"
#include "settings_ui.h"
#include "styleart.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"

#include <math.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGBC(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
static const uint32_t C_WHITE = RGBC(255, 255, 255), C_SOFT = RGBC(190, 200, 232), C_GOOD = RGBC(150, 232, 170), C_BAD = RGBC(255, 190, 120), C_TIP = RGBC(255, 224, 130), C_SHADOW = RGBC(4, 6, 30), C_DIM = RGBC(160, 172, 216);

static ov_canvas *V;        /* the view being drawn */
static float K = 1, OX, OY; /* page -> canvas pixels */
static struct { float x0, y0, x1, y1; } g_hit[sizeof((bp_page_t *)0)->btn / sizeof(char *)];  /* a button each */
static int g_nhit;
/* the view they were drawn in: a page that is kept as a picture (the update's) is still asked after another one has set its own view ("What's new") */
static float HK = 1, HX, HY;
static struct { float x0, y0, x1, y1; } g_more;  /* the BP_MORE line; x1 0 = none */
int bp_more_style;

void bp_view(ov_canvas *c, float k, float ox, float oy) { V = c; K = k; OX = ox; OY = oy; }
static void hits(int n) { g_nhit = n; HK = K; HX = OX; HY = OY; }
void bp_view_keep(int back) {
    static ov_canvas *v;
    static float k = 1, x, y;
    if (back) bp_view(v, k, x, y); else { v = V; k = K; x = OX; y = OY; }
}

uint64_t *bp_sig;
dirty_t *bp_dirty;
static int t_width(const char *s, float z);
/* the pixels a shape may touch, generously; 0 = not known (dirty.h: then the whole page is drawn when it is another one). f: as in its SIG */
static int shape_box(char what, const float *f, const char *s, uint32_t a, dirty_box_t *o) {
    float x = f[0], y = f[1], w = 0, h = 0, g = 2;  /* g: pixels around it */
    switch (what) {
    case 'r': w = f[2]; h = f[3]; g += f[5] * K; break;
    case 'w': case 'W': w = f[2]; h = f[3]; g += 44 * K; break;  /* (its shadow; the thick frames) */
    case 'm': case 'o': case 's': w = f[2]; h = f[3]; break;
    case 'e': w = f[2] / K; h = f[3] / K; x -= w / 2; y -= h / 2; break;
    case 'a': w = h = f[2] * 3; x -= w / 2; y -= h / 2; break;
    case 'h': case 'd': x -= 125 * f[2]; y -= 45 * f[2]; w = 150 * f[2]; h = 150 * f[2]; break;
    case 't': case 'v': case 'b': {  /* a text: its line first, then its width (that costs more) */
        const float z = what == 't' ? f[2] : what == 'v' ? f[3] : f[4], mid = what == 't' ? y - .35f * z : y + (what == 'v' ? f[2] : f[3]) / 2;
        y = mid - z; h = 2 * z; g = z * K * .3f + 3;
        if (ov_clip.on && !bp_dirty && ((int)floorf(OY + y * K - g) >= ov_clip.y1 || (int)ceilf(OY + (y + h) * K + g) <= ov_clip.y0)) { *o = (dirty_box_t){0, 0, 0, 0}; return 1; }
        w = (float)t_width(s, z) / K;
        if (what == 'b') x += (f[2] - w) / 2; else x -= a == 1 ? w / 2 : a == 2 ? w : 0;
        break;
    }
    default: return 0;
    }
    *o = (dirty_box_t){(int)floorf(OX + x * K - g), (int)floorf(OY + y * K - g), (int)ceilf(OX + (x + w) * K + g), (int)ceilf(OY + (y + h) * K + g)};
    return 1;
}
static int sig(char what, const float *f, int n, const char *s, uint32_t a, uint32_t b) {  /* 1 = noted, do not draw (also: it lies outside the part that is drawn now) */
    dirty_box_t o = {0, 0, 0, 0};
    if (!bp_sig) return ov_clip.on && shape_box(what, f, s, b, &o) && ov_clip_misses(o.x0, o.y0, o.x1, o.y1);
    uint64_t h = dirty_mix(DIRTY_H0, &what, 1);
    h = dirty_mix(h, f, sizeof *f * (size_t)n); h = dirty_mix(h, &a, sizeof a); h = dirty_mix(h, &b, sizeof b);
    if (s) h = dirty_mix(h, s, strlen(s) + 1);
    *bp_sig = dirty_mix(*bp_sig, &h, sizeof h);
    if (bp_dirty && !(s && !*s && strchr("tvb", what))) { shape_box(what, f, s, b, &o); dirty_add(bp_dirty, h, o.x0, o.y0, o.x1, o.y1); }  /* (an empty text draws nothing) */
    return 1;
}
static struct { dirty_box_t b[24]; int n; } g_solid;
void bp_solid(dirty_box_t b) { if (bp_dirty && g_solid.n < 24) g_solid.b[g_solid.n++] = b; }
int bp_shape(char what, uint32_t a, uint32_t b, float x, float y, float w, float h) { const float f[4] = {x, y, w, h}; return sig(what, f, 4, NULL, a, b); }
#define SIG(what, s, a, b, ...) sig(what, (const float[]){__VA_ARGS__}, (int)(sizeof((const float[]){__VA_ARGS__}) / sizeof(float)), s, a, b)

static void blend(int x, int y, uint32_t col, float a) {
    if (x < 0 || y < 0 || x >= V->w || y >= V->h || a <= 0 || ov_clipped(x, y)) return;
    if (a > 1) a = 1;
    uint8_t *d = V->px + ((size_t)y * V->w + x) * 4;
    float under = (float)d[3] / 255 * (1 - a), all = a + under;  /* straight alpha: over the game the view starts out clear */
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)(((float)(col >> (8 * i) & 0xff) * a + (float)d[i] * under) / all + .5f);
    d[3] = (uint8_t)(all * 255 + .5f);
}
static float rr_dist(float px, float py, float x, float y, float w, float h, float r) {  /* signed distance to a rounded rectangle */
    float qx = fabsf(px - x - w / 2) - w / 2 + r, qy = fabsf(py - y - h / 2) - h / 2 + r, ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - r;
}
static uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t o = 0xff000000u;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    for (int i = 0; i < 3; i++) { float u = (float)(a >> (8 * i) & 0xff), v = (float)(b >> (8 * i) & 0xff); o |= (uint32_t)(u + (v - u) * t + .5f) << (8 * i); }
    return o;
}
/* W 12-21: pixels a later opaque fill replaces (its straight-copied inside, rr_fast_box): skipped by the layers under it (window_fill) */
static struct { int on, x0, y0, x1, y1; } g_occ;
static float *g_colav;     /* rrect's shadow: a column's coverage x alpha (g_colok[x] == g_colgen: worked out for this shape) */
static unsigned *g_colok, g_colgen;
static int g_colcap;
static void rr_fast_box(float x, float y, float w, float h, float r, int box[4]) {  /* rrect's opaque fast path's pixels, the same arithmetic */
    x = OX + x * K; y = OY + y * K; w *= K; h *= K; r *= K;
    const float cx = x + w / 2, cy = y + h / 2;
    box[0] = 1; box[2] = 0; box[1] = 1; box[3] = 0;
    for (int py = (int)floorf(y - 1); py <= (int)ceilf(y + h + 1); py++) {
        if (py < 0 || py >= V->h) continue;
        float dy = fabsf(py + .5f - cy);
        if (!(dy <= h / 2 - r && dy <= h / 2 - .5f)) continue;
        if (box[1] > box[3]) box[1] = py;
        box[3] = py;
    }
    box[0] = (int)ceilf(cx - (w / 2 - .5f) - .5f); box[2] = (int)floorf(cx + (w / 2 - .5f) - .5f);
    if (box[0] < 0) box[0] = 0;
    if (box[2] > V->w - 1) box[2] = V->w - 1;
}
/* a rounded rectangle in page units, colour a at its top to b at its bottom; soft > 0: a shadow that fades over that distance */
typedef struct { float x, y, w, h, r, soft, alpha, cx, cy; uint32_t a, b; int colcache, cx0, cx1, ylo; } rrect_t;
static void rrect_rows(void *user, int from, int to) {  /* the rows ylo + from .. ylo + to - 1: each depends on nothing but itself (and, in a shadow, on the column cache) */
    const rrect_t *const q = user;
    const float x = q->x, y = q->y, w = q->w, h = q->h, r = q->r, soft = q->soft, alpha = q->alpha, cx = q->cx, cy = q->cy;
    const uint32_t a = q->a, b = q->b;
    const int colcache = q->colcache, cx0 = q->cx0, cx1 = q->cx1;
    for (int py = q->ylo + from; py < q->ylo + to; py++) {
        if (py < 0 || py >= V->h) continue;
        uint32_t c = a == b ? a : mix(a, b, (py + .5f - y) / h);
        const int orow = g_occ.on && py >= g_occ.y0 && py <= g_occ.y1, ox0 = orow ? g_occ.x0 : 1, ox1 = orow ? g_occ.x1 : 0;  /* (this row's skipped pixels) */
        if (orow && cx0 >= ox0 && cx1 <= ox1) continue;
        /* W 12-20 (M's RP5 pass: the touch menu took ~195 ms a frame in rrect / blend): an opaque fill's pixels well inside the shape are
         * written straight (blend at a = 1 gives exactly the colour); the edge pixels keep the distance and blend below. Inside: the row is
         * not in a corner band (|dy| <= h/2 - r) and |dx| <= w/2 - 0.5, |dy| <= h/2 - 0.5 (then the distance is <= -0.5: coverage 1) */
        int fx0 = 1, fx1 = 0;
        if (soft <= 0 && alpha >= 1) {
            float dy = fabsf(py + .5f - cy);
            const int flat = dy <= h / 2 - r;  /* else a row of the corners: solid between them (W 12-29; it was the most of a window's time) */
            if (flat ? dy <= h / 2 - .5f : dy <= h / 2 - .75f) {
                const float half = flat ? w / 2 - .5f : w / 2 - (r > .5f ? r : .5f) - .25f;
                fx0 = (int)ceilf(cx - half - .5f); fx1 = (int)floorf(cx + half - .5f);
                if (fx0 < 0) fx0 = 0;
                if (fx1 > V->w - 1) fx1 = V->w - 1;
                const int f0 = fx0 < cx0 ? cx0 : fx0, f1 = fx1 > cx1 ? cx1 : fx1;  /* (written: inside the clip; skipped below: all of fx0..fx1) */
                if (f0 <= f1) {
                    uint8_t *row = V->px + (size_t)py * V->w * 4, cb[4] = {(uint8_t)(c & 0xff), (uint8_t)(c >> 8 & 0xff), (uint8_t)(c >> 16 & 0xff), 255};
                    uint32_t cv;
                    memcpy(&cv, cb, 4);
                    /* (two plain runs around the pixels a later fill writes, g_occ) */
                    int a1 = f1, b0 = f1 + 1;  /* f0..a1 and b0..f1 */
                    if (ox0 <= ox1) { a1 = ox0 - 1 < f1 ? ox0 - 1 : f1; b0 = ox1 + 1 > f0 ? ox1 + 1 : f0; }
                    if (f0 <= a1) SDL_memset4(row + (size_t)f0 * 4, cv, (size_t)(a1 - f0 + 1));
                    if (b0 <= f1) SDL_memset4(row + (size_t)b0 * 4, cv, (size_t)(f1 - b0 + 1));
                }
            }
        }
        /* W 12-21 (M's RP5 pass: a touch tap on a category ~190 ms, the windows' soft shadows): a shadow's pixels well inside it are past its
         * fade (the distance <= -soft - 1 there: coverage exactly 1), so they blend at `alpha` without the distance; the result reused while
         * the pixel under it repeats (the same inputs give the same output) */
        int sx0 = 1, sx1 = 0;
        if (soft > 0 || alpha < 1) {  /* (a see-through fill: inside, coverage 1 as the opaque fill's above) */
            const float m = soft > 0 ? (r > soft ? r : soft) + 1 : (r > .5f ? r : .5f) + 1, dy = fabsf(py + .5f - cy);
            if (dy <= h / 2 - m) {
                sx0 = (int)ceilf(cx - (w / 2 - m) - .5f); sx1 = (int)floorf(cx + (w / 2 - m) - .5f);
                if (sx0 < 0) sx0 = 0;
                if (sx1 > V->w - 1) sx1 = V->w - 1;
                if (alpha > 0 && sx0 <= sx1) {
                    uint8_t in[4] = {0, 0, 0, 0}, out[4] = {0, 0, 0, 0};
                    int have = 0, from = sx0 < cx0 ? cx0 : sx0;
                    const int past = (sx1 < cx1 ? sx1 : cx1) + 1;
                    if (ox0 > ox1 && from < past) {  /* one colour below all of it, as in a window's row: one colour above it */
                        const uint32_t *const below = (const uint32_t *)(const void *)(V->px + ((size_t)py * (size_t)V->w + (size_t)from) * 4), first = *below;
                        uint32_t other = 0;
                        for (int i = 0; i < past - from; i++) other |= below[i] ^ first;
                        if (!other) {
                            blend(from, py, c, alpha > 1 ? 1 : alpha);
                            SDL_memset4(V->px + ((size_t)py * (size_t)V->w + (size_t)from) * 4, *below, (size_t)(past - from));
                            from = past;
                        }
                    }
                    for (int px = from; px < past; px++) {
                        if (px >= ox0 && px <= ox1) { px = ox1; continue; }
                        uint8_t *d = V->px + ((size_t)py * V->w + px) * 4;
                        if (have && !memcmp(d, in, 4)) { memcpy(d, out, 4); continue; }
                        memcpy(in, d, 4);
                        blend(px, py, c, alpha > 1 ? 1 : alpha);
                        memcpy(out, d, 4);
                        have = 1;
                    }
                }
            }
        }
        int xlo = (int)floorf(x - soft - 1), xhi = (int)ceilf(x + w + soft + 1);
        if (xlo < cx0) xlo = cx0;
        if (xhi > cx1) xhi = cx1;
        if (colcache) {
            /* W 12-21 (the shadow band: a square root a pixel): rr_dist's value depends on the column alone where the row is in the straight part
             * (qy <= 0) and qx > qy, on the row alone where qy <= 0 and qx <= qy, or qy > 0 and qx <= 0 (the same arithmetic, the same float);
             * those are worked out once (the first such pixel, by rr_dist itself) and reused; the corners per pixel. Equal inputs to blend
             * give equal outputs: the last result reused */
            const float qy = fabsf(py + .5f - y - h / 2) - h / 2 + r;
            float rowav = 0;
            int rowok = 0;
            uint8_t in[4] = {0, 0, 0, 0}, out[4] = {0, 0, 0, 0};
            float lastav = -1;
            for (int px = xlo; px <= xhi; px++) {
                if (px >= sx0 && px <= sx1) { px = sx1; continue; }
                if (px >= ox0 && px <= ox1) { px = ox1; continue; }
                const float qx = fabsf(px + .5f - x - w / 2) - w / 2 + r;
                float av;
                int kind = qy <= 0 ? (qx > qy ? 1 : 2) : (qx <= 0 ? 2 : 0);  /* 1 the column's, 2 the row's, 0 this pixel's */
                if (kind == 1 && g_colok[px] == g_colgen) av = g_colav[px];
                else if (kind == 2 && rowok) av = rowav;
                else {
                    float d = rr_dist(px + .5f, py + .5f, x, y, w, h, r), t = (soft - d) / (2 * soft);
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    float cov = t * t * (3 - 2 * t);
                    av = (cov > 1 ? 1 : cov) * alpha;
                    if (kind == 1) { g_colav[px] = av; g_colok[px] = g_colgen; }
                    else if (kind == 2) { rowav = av; rowok = 1; }
                }
                if (av <= 0) continue;  /* (blend draws nothing) */
                uint8_t *dp = V->px + ((size_t)py * V->w + px) * 4;
                if (av == lastav && !memcmp(dp, in, 4)) { memcpy(dp, out, 4); continue; }
                memcpy(in, dp, 4);
                blend(px, py, c, av);
                memcpy(out, dp, 4);
                lastav = av;
            }
            continue;
        }
        for (int px = xlo; px <= xhi; px++) {
            if (px >= fx0 && px <= fx1) { px = fx1; continue; }
            if (px >= sx0 && px <= sx1) { px = sx1; continue; }
            if (px >= ox0 && px <= ox1) { px = ox1; continue; }
            float d = rr_dist(px + .5f, py + .5f, x, y, w, h, r), cov = .5f - d;
            if (soft > 0) { float t = (soft - d) / (2 * soft); t = t < 0 ? 0 : t > 1 ? 1 : t; cov = t * t * (3 - 2 * t); }
            blend(px, py, c, (cov > 1 ? 1 : cov) * alpha);
        }
    }
}
static void rrect(float x, float y, float w, float h, float r, uint32_t a, uint32_t b, float soft, float alpha) {
    if (SIG('r', NULL, a, b, x, y, w, h, r, soft, alpha)) return;
    x = OX + x * K; y = OY + y * K; w *= K; h *= K; r *= K; soft *= K;
    const float cx = x + w / 2, cy = y + h / 2;
    int colcache = 0;
    if (soft > 0) {  /* the column cache (below): sized to the canvas, a new generation for this shape (none: the per-pixel loop) */
        if (g_colcap < V->w) {
            float *a2 = realloc(g_colav, sizeof(float) * (size_t)V->w);
            if (a2) g_colav = a2;
            unsigned *o2 = a2 ? realloc(g_colok, sizeof(unsigned) * (size_t)V->w) : NULL;
            if (o2) { g_colok = o2; memset(g_colok, 0, sizeof(unsigned) * (size_t)V->w); g_colcap = V->w; }
        }
        if (g_colcap >= V->w) {
            colcache = 1;
            if (++g_colgen == 0) { memset(g_colok, 0, sizeof(unsigned) * (size_t)g_colcap); g_colgen = 1; }
        }
    }
    int ylo = (int)floorf(y - soft - 1), yhi = (int)ceilf(y + h + soft + 1);
    if (ov_clip.on) { if (ylo < ov_clip.y0) ylo = ov_clip.y0; if (yhi > ov_clip.y1 - 1) yhi = ov_clip.y1 - 1; }  /* (only the clip's rows) */
    const int cx0 = ov_clip.on ? ov_clip.x0 : 0, cx1 = ov_clip.on ? ov_clip.x1 - 1 : V->w - 1;  /* the columns written */
    if (ylo < 0) ylo = 0;
    if (yhi > V->h - 1) yhi = V->h - 1;
    if (ylo > yhi) return;
    if (g_occ.on && cx0 >= g_occ.x0 && cx1 <= g_occ.x1 && ylo >= g_occ.y0 && yhi <= g_occ.y1) return;  /* (all of it lies below a later fill) */
    rrect_t q = {x, y, w, h, r, soft, alpha, cx, cy, a, b, colcache, cx0, cx1, ylo};
    const float wide = fminf(w, (float)(cx1 - cx0 + 1));
    const float area = wide * (float)(yhi - ylo + 1);
    if (area < (colcache ? 50000 : 200000)) { rrect_rows(&q, 0, yhi - ylo + 1); return; }
    if (colcache) {  /* the whole column cache now, so that the threads only read it: in the middle row every column has the kind it has anywhere (qy is lowest there) */
        const float qy = -h / 2 + r;
        int xlo = (int)floorf(x - soft - 1), xhi = (int)ceilf(x + w + soft + 1);
        for (int px = xlo < cx0 ? cx0 : xlo; px <= xhi && px <= cx1; px++) {
            const float qx = fabsf(px + .5f - x - w / 2) - w / 2 + r;
            if (!(qx > qy)) continue;
            const float d = rr_dist(px + .5f, cy, x, y, w, h, r);
            float t = (soft - d) / (2 * soft);
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float cov = t * t * (3 - 2 * t);
            g_colav[px] = (cov > 1 ? 1 : cov) * alpha; g_colok[px] = g_colgen;
        }
        if (qy > 0) { rrect_rows(&q, 0, yhi - ylo + 1); return; }  /* (no straight part) */
    }
    par_rows(yhi - ylo + 1, 32, rrect_rows, &q);  /* (a large one: below that the threads' waking up costs more than it saves) */
}
/* text with its baseline at y (page units); ax 0 = left, 1 = centre, 2 = right edge at x */
static int t_width(const char *s, float z) { return ov_text_width(z * K, s); }
static void text(float x, float y, const char *s, float z, uint32_t c, int ax) {
    if (SIG('t', s, c, (uint32_t)ax, x, y, z)) return;
    int w = ax ? t_width(s, z) : 0, px = (int)(OX + x * K + .5f) - (ax == 1 ? w / 2 : ax == 2 ? w : 0), py = (int)(OY + y * K - .927734f * z * K + .5f), o = (int)(2 * K + .5f);
    ov_text(V, px + (o ? o : 1), py + (o ? o : 1), z * K, s, C_SHADOW);
    ov_text(V, px, py, z * K, s, c);
}
/* the pointing hand, our own drawing: rounded shapes in a 110 x 80 box, the finger tip at (105, 22) */
static float hand_dist(float x, float y) {
    static const float S[][5] = {{30, 14, 72, 16, 8}, {24, 12, 42, 50, 15}, {40, 28, 34, 14, 7}, {38, 39, 32, 13, 6.5f}, {34, 49, 30, 12, 6}, {6, 18, 24, 40, 6}};
    float d = 1e9f;
    for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) d = fminf(d, rr_dist(x, y, S[i][0], S[i][1], S[i][2], S[i][3], S[i][4]));
    float vx = 14, vy = -12, wx = x - 43, wy = y - 17, t = (wx * vx + wy * vy) / (vx * vx + vy * vy);  /* the thumb */
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return fminf(d, sqrtf((wx - t * vx) * (wx - t * vx) + (wy - t * vy) * (wy - t * vy)) - 5.5f);
}
/* a picture of the art, a x a whole pixels for each of its own */
static void art(const style_pic_t *p, int x0, int y0, int a, int flip, uint32_t c) {
    for (int y = 0; y < p->h * a; y++)
        for (int x = 0; x < p->w * a; x++) {
            const uint8_t *s = p->px + ((flip ? p->h - 1 - y / a : y / a) * p->w + x / a) * 4;
            uint32_t v = 0xff000000u;
            for (int i = 0; i < 3; i++) v |= (uint32_t)(s[i] * (c >> (8 * i) & 255) / 255) << (8 * i);
            blend(x0 + x, y0 + y, v, s[3] / 255.f);
        }
}
int bp_arrow_art(float cx, float cy, float h, int dir, uint32_t c) {
    const style_pic_t *p = style_art(dir == 'l' ? SA_LEFT : dir == 'r' ? SA_RIGHT : SA_DOWN);
    if (!p) return 0;
    if (SIG('a', NULL, c, style_art_key(), cx, cy, h, (float)dir)) return 1;
    const int n = (int)(h * K / (float)p->h + .5f), a = n < 1 ? 1 : n;
    art(p, (int)floorf(OX + cx * K - (float)(p->w * a) / 2 + .5f), (int)floorf(OY + cy * K - (float)(p->h * a) / 2 + .5f), a, dir == 'u', c);
    return 1;
}
static void hand(float tx, float ty, float k) {
    if (SIG('h', NULL, style_art_key(), 0, tx, ty, k)) return;
    float s = k * K;
    const style_pic_t *p = style_art(SA_HAND);
    if (p) {  /* as large as fits between the settings menu's categories and the thick frame, there it is as large as the game's; the finger is the fifth row */
        int a = (int)(91 * s / (float)p->w);
        if (a < 2) a = 115 * s >= (float)(2 * p->w) ? 2 : 1;
        art(p, (int)floorf(OX + tx * K + 6 * s + .5f) - p->w * a, (int)floorf(OY + ty * K - 4.5f * (float)a + .5f), a, 0, C_WHITE);
        return;
    }
    float x0 = OX + tx * K - 105 * s, y0 = OY + ty * K - 22 * s;
    /* how far each pixel is from the hand, and from its shadow: kept, for a hand that goes down a list moves by whole pixels (it was a quarter of the step's time) */
    static struct { float s, k, x0, fy, *d; int w, h; size_t cap; } g;
    const int hx0 = (int)(x0 - 8 * s), hx1 = (int)(x0 + 118 * s), hy0 = (int)(y0 - 8 * s), hy1 = (int)(y0 + 84 * s), gw = hx1 - hx0, gh = hy1 - hy0;
    const float fy = y0 - (float)hy0;
    if (gw < 1 || gh < 1) return;
    if (!g.d || g.s != s || g.k != k || g.x0 != x0 || g.fy != fy || g.w != gw || g.h != gh) {
        const size_t need = (size_t)gw * (size_t)gh * 2;
        g.w = 0;
        if (need > g.cap) { float *const m = realloc(g.d, need * sizeof *m); if (!m) return; g.d = m; g.cap = need; }
        for (int j = 0; j < gh; j++) for (int i = 0; i < gw; i++) {
            const float hx = (float)((float)(hx0 + i) + .5f - x0) / s, hy = (float)((float)(hy0 + j) + .5f - y0) / s;
            float *const o = g.d + ((size_t)j * (size_t)gw + (size_t)i) * 2;
            o[0] = hand_dist(hx - 4 / k, hy - 5 / k); o[1] = hand_dist(hx, hy);
        }
        g.s = s; g.k = k; g.x0 = x0; g.fy = fy; g.w = gw; g.h = gh;
    }
    const int cx0 = ov_clip.on && ov_clip.x0 > hx0 ? ov_clip.x0 : hx0, cx1 = ov_clip.on && ov_clip.x1 < hx1 ? ov_clip.x1 : hx1;
    const int cy0 = ov_clip.on && ov_clip.y0 > hy0 ? ov_clip.y0 : hy0, cy1 = ov_clip.on && ov_clip.y1 < hy1 ? ov_clip.y1 : hy1;
    for (int pass = 0; pass < 2; pass++)
        for (int py = cy0; py < cy1; py++)
            for (int px = cx0; px < cx1; px++) {
                const float *const at = g.d + ((size_t)(py - hy0) * (size_t)gw + (size_t)(px - hx0)) * 2;
                if (!pass) { blend(px, py, 0xff000000u, .43f * fminf(1, .5f - (at[0] - 3) * s)); continue; }
                const float d = at[1], hx = (px + .5f - x0) / s, hy = (py + .5f - y0) / s;
                if (.5f - (d - 3) * s <= 0) continue;  /* (outside the rim: none of these draws there) */
                blend(px, py, RGBC(22, 24, 52), .5f - (d - 3) * s);
                if (d * s > .5f) continue;
                blend(px, py, RGBC(246, 247, 252), .5f - d * s);
                float cuff = rr_dist(hx, hy, 9, 50, 51, 9, 4) * s;
                if (hx < 60) blend(px, py, RGBC(206, 211, 232), fminf(.5f - cuff, .5f - d * s));
                static const float L[][4] = {{46, 28.5f, 27, 0}, {44, 40.5f, 27, 0}, {42, 51, 24, 0}, {30, 20, 0, 37}};  /* the lines between the fingers */
                for (int i = 0; i < 4; i++) blend(px, py, i < 3 ? RGBC(120, 128, 168) : RGBC(150, 158, 196), .5f - rr_dist(hx, hy, L[i][0] - 1, L[i][1] - 1, L[i][2] + 2, L[i][3] + 2, 1) * s);
            }
}
void bp_covered(int x0, int y0, int x1, int y1) { g_occ.on = x0 < x1 && y0 < y1; g_occ.x0 = x0; g_occ.y0 = y0; g_occ.x1 = x1 - 1; g_occ.y1 = y1 - 1; }
/* the next window's fill leaves this part out: a solid picture will lie there, drawn right after it (bp_image, the same numbers); a width of 0: no longer */
static struct { int on; float x, y, w, h; } g_under;
void bp_window_under(float x, float y, float w, float h) { g_under.on = w > 0; g_under.x = x; g_under.y = y; g_under.w = w; g_under.h = h; }
static void window_fill(float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
    const int under = g_under.on;
    g_under.on = 0;
    dirty_box_t covered;
    if (bp_dirty && bp_window_solid(x, y, w, h, &covered)) bp_solid(covered);
    if (SIG('w', NULL, top, bottom, x, y, w, h)) return;
    int box[4];
    rr_fast_box(x, y, w, h, 20, box);  /* the shadow: not where the frame will be solid */
    bp_covered(box[0], box[1], box[2] + 1, box[3] + 1);
    rrect(x, y + 10, w, h, 20, 0xff000000u, 0xff000000u, 30, .59f);
    rr_fast_box(x + 9, y + 9, w - 18, h - 18, 11, box);  /* the last fill's straight-copied pixels: the layers under it skip them */
    bp_covered(box[0], box[1], box[2] + 1, box[3] + 1);
    rrect(x, y, w, h, 20, RGBC(96, 104, 140), RGBC(96, 104, 140), 0, 1);
    rrect(x + 2, y + 2, w - 4, h - 4, 18, C_WHITE, C_WHITE, 0, 1);
    rrect(x + 7, y + 7, w - 14, h - 14, 13, RGBC(150, 158, 190), RGBC(150, 158, 190), 0, 1);
    g_occ.on = 0;
    if (under) { const int px = (int)(OX + g_under.x * K + .5f), py = (int)(OY + g_under.y * K + .5f); bp_covered(px, py, px + (int)(g_under.w * K + .5f), py + (int)(g_under.h * K + .5f)); }
    rrect(x + 9, y + 9, w - 18, h - 18, 11, top, bottom, 0, 1);
    g_occ.on = 0;
}
static void window_555(float x, float y, float w, float h, int rgb555, float most);
#define MOST_LIGHT .15f  /* of 1: white text on it has 5 : 1, the green and the orange words more than 3 : 1 */
/* the window of our own pages. In i-mode thin and thick it is the style's, as the settings menu's and the game's; else in the player's menu
 * colour (ORCH 12-24), a very bright one darker, so that its words can be read */
static void blue_window(float x, float y, float w, float h) {
    const int key = settings_ui_window_key();
    if (!(key >> 16)) { window_555(x, y, w, h, key, MOST_LIGHT); return; }
    dirty_box_t covered;
    if (bp_dirty && settings_ui_window_solid(K, OX, OY, x, y, w, h, &covered)) bp_solid(covered);
    if (SIG('W', NULL, (uint32_t)key, (uint32_t)custom_art_gen(), x, y, w, h)) return;
    settings_ui_window(V, K, OX, OY, x, y, w, h);
}
/* the pieces for the settings menu (settings_ui.c, docs/SETTINGS-BUILD.md step 2), in page units of the current view */
void bp_window(float x, float y, float w, float h) { blue_window(x, y, w, h); }
/* owner 12-19: the settings windows follow Menu colour (window_color, 5 bits each): the first-start gradient scaled per channel from the
 * classic blue (7, 10, 25), so that colour gives exactly the blue above */
static float light(const int c[3]) { return .2126f * powf((float)c[0] / 255, 2.2f) + .7152f * powf((float)c[1] / 255, 2.2f) + .0722f * powf((float)c[2] / 255, 2.2f); }
static void colours_555(int rgb555, float most, uint32_t *upper, uint32_t *lower) {  /* most: how light its top may be */
    static const int def[3] = {7, 10, 25}, top[3] = {44, 62, 176}, bot[3] = {8, 12, 62};
    int c[3] = {rgb555 >> 10 & 31, rgb555 >> 5 & 31, rgb555 & 31}, t[3], b[3];
    for (int i = 0; i < 3; i++) { t[i] = top[i] * c[i] / def[i]; b[i] = bot[i] * c[i] / def[i]; if (t[i] > 255) t[i] = 255; if (b[i] > 255) b[i] = 255; }
    const float l = light(t);
    if (l > most) { const float k = powf(most / l, 1 / 2.2f); for (int i = 0; i < 3; i++) { t[i] = (int)((float)t[i] * k); b[i] = (int)((float)b[i] * k); } }
    *upper = RGBC(t[0], t[1], t[2]); *lower = RGBC(b[0], b[1], b[2]);
}
static void window_555(float x, float y, float w, float h, int rgb555, float most) {
    uint32_t t, b;
    colours_555(rgb555, most, &t, &b);
    window_fill(x, y, w, h, t, b);
}
void bp_window_colours(uint32_t *top, uint32_t *bottom) { colours_555(settings_ui_window_key() & 0xffff, 2, top, bottom); }  /* as the settings menu's windows, never darkened (owner 12-28) */
int bp_window_solid(float x, float y, float w, float h, dirty_box_t *o) {
    int box[4];
    rr_fast_box(x, y, w, h, 20, box);
    *o = (dirty_box_t){box[0], box[1], box[2] + 1, box[3] + 1};
    return o->x0 < o->x1 && o->y0 < o->y1;
}
void bp_window_rgb555(float x, float y, float w, float h, int rgb555) { window_555(x, y, w, h, rgb555, 2); }
/* the blue pieces on those pages: with a menu colour of the player's own they have none, only lighter or darker than the window */
static int own_colour(void) { const int key = settings_ui_window_key(); return !(key >> 16) && key != WINDOW_COLOR_DEFAULT; }
void bp_rule(float x, float y, float w) { const int o = own_colour(); const uint32_t c = o ? C_WHITE : RGBC(120, 134, 206); rrect(x, y, w, 2, 0, c, c, 0, o ? .4f : 1); }
void bp_dark_box(float x, float y, float w, float h, float r) { const int o = own_colour(); const uint32_t c = o ? 0xff000000u : RGBC(8, 12, 52); rrect(x, y, w, h, r, c, c, 0, o ? .5f : 1); }
void bp_row_mark(float x, float y, float w, float h, float r) { const int o = own_colour(); const uint32_t c = o ? C_WHITE : RGBC(74, 88, 176); rrect(x, y, w, h, r, c, c, 0, o ? .2f : .55f); }
void bp_dot(float x, float y, float d) { const int o = own_colour(); const uint32_t c = o ? C_WHITE : RGBC(96, 110, 190); rrect(x, y, d, d, d / 2, c, c, 0, o ? .3f : 1); }
void bp_rect(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom, float alpha) { rrect(x, y, w, h, r, top, bottom, 0, alpha); }
void bp_text(float x, float y, const char *s, float z, uint32_t c, int ax) { text(x, y, s, z, c, ax); }
typedef struct { const ov_canvas *im; int x, y, u, v, n; } copy_t;
static void copy_rows(void *user, int from, int to) {
    const copy_t *const q = user;
    for (int j = from; j < to; j++) {
        uint8_t *const o = V->px + ((size_t)(q->y + j) * (size_t)V->w + (size_t)q->x) * 4;
        const uint8_t *const p = q->im->px + ((size_t)(q->v + j) * (size_t)q->im->w + (size_t)q->u) * 4;
        for (int i = 0; i < q->n; i++) { uint32_t c; memcpy(&c, p + (size_t)i * 4, 4); c |= 0xff000000u; memcpy(o + (size_t)i * 4, &c, 4); }  /* (solid) */
    }
}
void bp_image(float x, float y, float w, float h, const ov_canvas *im, uint32_t gen) {
    if (SIG('m', NULL, gen, 0, x, y, w, h)) return;
    const int x0 = (int)(OX + x * K + .5f), y0 = (int)(OY + y * K + .5f), dw = (int)(w * K + .5f), dh = (int)(h * K + .5f);
    if (!im->px || dw < 1 || dh < 1) return;
    const float sx = (float)im->w / (float)dw, sy = (float)im->h / (float)dh;
    if (im->w == dw && im->h == dh) {  /* its own size: a copy */
        int i0 = x0 < 0 ? -x0 : 0, i1 = V->w - x0 < dw ? V->w - x0 : dw, j0 = y0 < 0 ? -y0 : 0, j1 = V->h - y0 < dh ? V->h - y0 : dh;
        if (ov_clip.on) { i0 = ov_clip.x0 - x0 > i0 ? ov_clip.x0 - x0 : i0; i1 = ov_clip.x1 - x0 < i1 ? ov_clip.x1 - x0 : i1; j0 = ov_clip.y0 - y0 > j0 ? ov_clip.y0 - y0 : j0; j1 = ov_clip.y1 - y0 < j1 ? ov_clip.y1 - y0 : j1; }
        if (i0 >= i1 || j0 >= j1) return;
        copy_t q = {im, x0 + i0, y0 + j0, i0, j0, i1 - i0};
        if ((int64_t)(i1 - i0) * (j1 - j0) < 200000) copy_rows(&q, 0, j1 - j0); else par_rows(j1 - j0, 64, copy_rows, &q);
        return;
    }
    for (int j = 0; j < dh; j++) for (int i = 0; i < dw; i++) {  /* each pixel: the part of the picture below it, averaged */
        if (x0 + i < 0 || y0 + j < 0 || x0 + i >= V->w || y0 + j >= V->h || ov_clipped(x0 + i, y0 + j)) continue;
        const float a = (float)i * sx, b = a + sx, c = (float)j * sy, d = c + sy;
        float sum[3] = {0}, all = 0;
        for (int v = (int)c; v < im->h && (float)v < d; v++) for (int u = (int)a; u < im->w && (float)u < b; u++) {
            const float g = (fminf(b, (float)u + 1) - fmaxf(a, (float)u)) * (fminf(d, (float)v + 1) - fmaxf(c, (float)v));
            const uint8_t *q = im->px + ((size_t)v * (size_t)im->w + (size_t)u) * 4;
            for (int k = 0; k < 3; k++) sum[k] += g * (float)q[k];
            all += g;
        }
        uint8_t *o = V->px + ((size_t)(y0 + j) * (size_t)V->w + (size_t)(x0 + i)) * 4;
        if (all > 0) { for (int k = 0; k < 3; k++) o[k] = (uint8_t)(sum[k] / all + .5f); o[3] = 255; }
    }
}
void bp_hole(float x, float y, float w, float h) {
    if (SIG('o', NULL, 0, 0, x, y, w, h)) return;
    const int x0 = (int)(OX + x * K + .5f), y0 = (int)(OY + y * K + .5f), dw = (int)(w * K + .5f), dh = (int)(h * K + .5f);
    for (int j = 0; j < dh; j++) for (int i = 0; i < dw; i++) if (x0 + i >= 0 && y0 + j >= 0 && x0 + i < V->w && y0 + j < V->h && !ov_clipped(x0 + i, y0 + j)) memset(V->px + ((size_t)(y0 + j) * (size_t)V->w + (size_t)(x0 + i)) * 4, 0, 4);
}
/* the same with a window's round corners, inside its rim: the rim's own dots fade into what lies below */
void bp_hole_window(float x, float y, float w, float h) {
    if (SIG('O', NULL, 0, 0, x, y, w, h)) return;
    const float X = OX + (x + 9) * K, Y = OY + (y + 9) * K, W = (w - 18) * K, H = (h - 18) * K, R = 11 * K;
    int x0 = (int)floorf(X), y0 = (int)floorf(Y), x1 = (int)ceilf(X + W), y1 = (int)ceilf(Y + H);
    if (ov_clip.on) { x0 = x0 > ov_clip.x0 ? x0 : ov_clip.x0; y0 = y0 > ov_clip.y0 ? y0 : ov_clip.y0; x1 = x1 < ov_clip.x1 ? x1 : ov_clip.x1; y1 = y1 < ov_clip.y1 ? y1 : ov_clip.y1; }
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > V->w ? V->w : x1; y1 = y1 > V->h ? V->h : y1;
    for (int py = y0; py < y1; py++) {
        const int band = (float)py >= Y + R + 1 && (float)py < Y + H - R - 2;  /* (no corner in this row: only its two ends are worked out) */
        uint8_t *const o = V->px + (size_t)py * (size_t)V->w * 4;
        for (int px = x0; px < x1; px++) {
            const int to = band ? (int)(X + W) - 2 : (int)(X + W - R) - 2;
            if ((band || ((float)py >= Y + 1 && (float)py < Y + H - 2)) && (float)px >= X + (band ? 1 : R + 1) && px < to) {
                const int past = to < x1 ? to : x1;
                memset(o + (size_t)px * 4, 0, (size_t)(past - px) * 4);
                px = past - 1;
                continue;
            }
            const float a = .5f - rr_dist((float)px + .5f, (float)py + .5f, X, Y, W, H, R);
            if (a >= 1) memset(o + (size_t)px * 4, 0, 4);
            else if (a > 0) o[(size_t)px * 4 + 3] = (uint8_t)((float)o[(size_t)px * 4 + 3] * (1 - a) + .5f);
        }
    }
}
void bp_sprite_exact(float cx, float cy, const ov_canvas *im, uint32_t gen) {
    if (SIG('e', NULL, gen, 0, cx, cy, (float)im->w, (float)im->h)) return;
    const int x0 = (int)floorf(OX + cx * K + .5f) - im->w / 2, y0 = (int)floorf(OY + cy * K + .5f) - im->h / 2;
    for (int j = 0; j < im->h; j++) for (int i = 0; i < im->w; i++) {
        const uint8_t *q = im->px + ((size_t)j * (size_t)im->w + (size_t)i) * 4;
        if (q[3]) blend(x0 + i, y0 + j, RGBC(q[0], q[1], q[2]), (float)q[3] / 255);
    }
}
typedef struct { const ov_canvas *im; int dots, x0, y0, i0, j0, cols, rows, most; float sx, sy, rx, ry; } sprite_t;
static void sprite_rows(void *user, int first, int past) {
    const sprite_t *const p = user;
    const ov_canvas *const im = p->im;
    const int dots = p->dots, x0 = p->x0, y0 = p->y0, i0 = p->i0, j0 = p->j0 + first, j1 = p->j0 + past, cols = p->cols, rows = p->rows, most = p->most;
    const float sx = p->sx, sy = p->sy, rx = p->rx, ry = p->ry;
    int *const from = malloc(sizeof *from * 2 * (size_t)cols);
    /* for each column: how much of each dot, and all of it; then, for `rows` rows of the picture, its row already mixed across (r, g, b by alpha, alpha) */
    float *const mem = malloc(sizeof *mem * (size_t)cols * ((size_t)most + 1 + 4 * (size_t)rows + 4));
    int *const have = malloc(sizeof *have * (size_t)rows);
    if (!from || !mem || !have) { free(from); free(mem); free(have); return; }
    float *const part = mem, *const wide = part + (size_t)most * (size_t)cols, *const line = wide + cols, *const sum = line + 4 * (size_t)rows * (size_t)cols;
    for (int r = 0; r < rows; r++) have[r] = -1;
    for (int i = 0; i < cols; i++) {
        const float mx = ((float)(i0 + i) + .5f) * sx;
        const int u0 = (int)floorf(mx - rx), u1 = (int)floorf(mx + rx), n = u1 - u0 + 1 > most ? most : u1 - u0 + 1;
        from[i * 2] = u0; from[i * 2 + 1] = n; wide[i] = 0;
        for (int q = 0; q < n; q++) wide[i] += part[i * most + q] = dots ? 1 : fmaxf(0, fminf(mx + rx, (float)(u0 + q) + 1) - fmaxf(mx - rx, (float)(u0 + q)));
    }
    for (int j = j0; j < j1; j++) {
        const float my = ((float)j + .5f) * sy;
        const int v0 = (int)floorf(my - ry), end = (int)floorf(my + ry), v1 = end - v0 + 1 > rows ? v0 + rows - 1 : end;
        uint8_t *o = V->px + ((size_t)(y0 + j) * (size_t)V->w + (size_t)(x0 + i0)) * 4;
        if (dots) {  /* one dot of the picture: a solid one is copied, an empty one draws nothing */
            const uint8_t *const row = v0 < 0 || v0 >= im->h ? NULL : im->px + (size_t)v0 * (size_t)im->w * 4;
            for (int i = 0; row && i < cols; i++, o += 4) {
                const int u = from[i * 2];
                const uint8_t *const q = row + (size_t)(u < 0 ? 0 : u) * 4;
                if (u < 0 || u >= im->w || !q[3]) continue;
                if (q[3] == 255) { memcpy(o, q, 4); continue; }
                const float a = (float)q[3] / 255, b = (float)o[3] / 255 * (1 - a), t = a + b;
                for (int k = 0; k < 3; k++) o[k] = (uint8_t)(((float)q[k] * a + (float)o[k] * b) / t + .5f);
                o[3] = (uint8_t)(t * 255 + .5f);
            }
            continue;
        }
        float tall = 0;
        memset(sum, 0, sizeof *sum * 4 * (size_t)cols);
        for (int v = v0; v <= v1; v++) {
            const float g = fmaxf(0, fminf(my + ry, (float)v + 1) - fmaxf(my - ry, (float)v));
            tall += g;
            if (g <= 0 || v < 0 || v >= im->h) continue;
            float *const l = line + 4 * (size_t)(v % rows) * (size_t)cols;
            if (have[v % rows] != v) {
                have[v % rows] = v;
                const uint8_t *const row = im->px + (size_t)v * (size_t)im->w * 4;
                for (int i = 0; i < cols; i++) {
                    float m[4] = {0};
                    for (int e = 0; e < from[i * 2 + 1]; e++) {
                        const int u = from[i * 2] + e;
                        if (u < 0 || u >= im->w) continue;
                        const uint8_t *const q = row + (size_t)u * 4;
                        const float f = part[i * most + e] * (float)q[3];
                        m[0] += f * (float)q[0]; m[1] += f * (float)q[1]; m[2] += f * (float)q[2]; m[3] += f;
                    }
                    memcpy(l + i * 4, m, sizeof m);
                }
            }
            for (int i = 0; i < 4 * cols; i++) sum[i] += g * l[i];
        }
        for (int i = 0; i < cols; i++, o += 4) {
            const float *const m = sum + i * 4;
            if (m[3] <= 0) continue;
            const float a = m[3] / (tall * wide[i]) / 255, b = (float)o[3] / 255 * (1 - a), t = a + b, f = a / m[3];
            for (int k = 0; k < 3; k++) o[k] = (uint8_t)((m[k] * f + (float)o[k] * b) / t + .5f);
            o[3] = (uint8_t)(t * 255 + .5f);
        }
    }
    free(from); free(mem); free(have);
}
void bp_sprite(float x, float y, float w, float h, const ov_canvas *im, int dots, uint32_t gen) {
    if (SIG('s', NULL, gen, (uint32_t)dots, x, y, w, h)) return;
    const int x0 = (int)(OX + x * K + .5f), y0 = (int)(OY + y * K + .5f), dw = (int)(w * K + .5f), dh = (int)(h * K + .5f);
    if (!im->px || dw < 1 || dh < 1) return;
    const float sx = (float)im->w / (float)dw, sy = (float)im->h / (float)dh;
    /* smooth: the part of the picture below the pixel, at least as wide as one of its dots, so a larger one is a mix of two. How much of each dot: worked out once for
     * a column and once for a row (it was most of the bestiary's time) */
    int i0 = -x0, i1 = V->w - x0, j0 = -y0, j1 = V->h - y0;
    if (ov_clip.on) { i0 = ov_clip.x0 - x0 > i0 ? ov_clip.x0 - x0 : i0; i1 = ov_clip.x1 - x0 < i1 ? ov_clip.x1 - x0 : i1; j0 = ov_clip.y0 - y0 > j0 ? ov_clip.y0 - y0 : j0; j1 = ov_clip.y1 - y0 < j1 ? ov_clip.y1 - y0 : j1; }
    i0 = i0 < 0 ? 0 : i0; j0 = j0 < 0 ? 0 : j0; i1 = i1 > dw ? dw : i1; j1 = j1 > dh ? dh : j1;
    if (i0 >= i1 || j0 >= j1) return;
    const float rx = dots ? 0 : fmaxf(sx, 1) / 2, ry = dots ? 0 : fmaxf(sy, 1) / 2;
    const int most = (int)(2 * rx) + 3;  /* dots of the picture a pixel can lie on, in one direction */
    const int cols = i1 - i0, rows = (int)(2 * ry) + 3;  /* rows: as many of the picture's a row of pixels can lie on */
    sprite_t q = {im, dots, x0, y0, i0, j0, cols, rows, most, sx, sy, rx, ry};
    if ((int64_t)cols * (j1 - j0) < 40000) sprite_rows(&q, 0, j1 - j0); else par_rows(j1 - j0, 48, sprite_rows, &q);  /* (each run mixes its first rows of the picture anew) */
}
/* owner 12-20: a text centred in a box by its ink (the glyph pixels, not the advance width): horizontally on the ink, vertically on the
 * ink from its top to the baseline (descenders hang below, so the words of one row keep one baseline). FFD_CENTRE_LOG: each placement, its
 * offset from the box centre in pixels and whether it overflows the box */
/* the same vertically, but placed by its pen position horizontally as bp_text (ax 0 left, 1 centre, 2 right): list labels keep their column */
static void text_vc(float x, float by, float bh, const char *s, const char *ref, float z, uint32_t c, int ax) {
    if (SIG('v', s, c, (uint32_t)ax, x, by, bh, z)) return;
    int x0, y0, x1, y1;
    float size = z * K, base = .927734f * z * K;
    if (!s[0] || !ov_text_ink(size, ref, &x0, &y0, &x1, &y1)) return;
    int bot = y1 < (int)base ? y1 : (int)base;
    if (bot < y0) bot = y1;
    int w = ax ? t_width(s, z) : 0, px = (int)(OX + x * K + .5f) - (ax == 1 ? w / 2 : ax == 2 ? w : 0), o = (int)(2 * K + .5f);
    int py = (int)floorf(OY + (by + bh / 2) * K - (y0 + bot + 1) / 2.f + .5f);
    ov_text(V, px + (o ? o : 1), py + (o ? o : 1), size, s, C_SHADOW);
    ov_text(V, px, py, size, s, c);
    static int lg = -1;
    if (lg < 0) { const char *e = getenv("FFD_CENTRE_LOG"); lg = e && *e && *e != '0'; }
    if (lg) fprintf(stderr, "centre: \"%s\" row %.0f %.0f off v %.2f px\n", s, by, bh, py + (y0 + bot + 1) / 2.f - (OY + (by + bh / 2) * K));
}
void bp_text_vc(float x, float by, float bh, const char *s, float z, uint32_t c, int ax) { text_vc(x, by, bh, s, s, z, c, ax); }
void bp_text_line(float x, float by, float bh, const char *s, float z, uint32_t c) { text_vc(x, by, bh, s, "H", z, c, 0); }
void bp_text_box(float bx, float by, float bw, float bh, const char *s, float z, uint32_t c) {
    if (SIG('b', s, c, 0, bx, by, bw, bh, z)) return;
    int x0, y0, x1, y1;
    float size = z * K, base = .927734f * z * K;
    if (!s[0] || !ov_text_ink(size, s, &x0, &y0, &x1, &y1)) return;
    int bot = y1 < (int)base ? y1 : (int)base;
    if (bot < y0) bot = y1;
    float cx = OX + (bx + bw / 2) * K, cy = OY + (by + bh / 2) * K;
    int px = (int)floorf(cx - (x0 + x1 + 1) / 2.f + .5f), py = (int)floorf(cy - (y0 + bot + 1) / 2.f + .5f), o = (int)(2 * K + .5f);
    ov_text(V, px + (o ? o : 1), py + (o ? o : 1), size, s, C_SHADOW);
    ov_text(V, px, py, size, s, c);
    static int lg = -1;
    if (lg < 0) { const char *e = getenv("FFD_CENTRE_LOG"); lg = e && *e && *e != '0'; }
    if (lg) {
        float dx = px + (x0 + x1 + 1) / 2.f - cx, dy = py + (y0 + bot + 1) / 2.f - cy;
        int over = px + x0 < OX + bx * K - .5f || px + x1 + 1 > OX + (bx + bw) * K + .5f || py + y0 < OY + by * K - .5f || py + bot + 1 > OY + (by + bh) * K + .5f;
        fprintf(stderr, "centre: \"%s\" box %.0f,%.0f %.0fx%.0f off %.2f,%.2f px%s\n", s, bx, by, bw, bh, dx, dy, over ? " OVERFLOW" : "");
    }
}
float bp_text_width(const char *s, float z) { return (float)t_width(s, z) / K; }
void bp_hand(float tx, float ty, float k) { hand(tx, ty, k); }
/* the hand of the part that does not have the focus: the whole hand at BP_HAND_DIM over what is there */
void bp_hand_dim(float tx, float ty, float k) {
    if (SIG('d', NULL, style_art_key(), 0, tx, ty, k)) return;
    const float s = k * K;
    int x0 = (int)(OX + tx * K - 114 * s) - 2, y0 = (int)(OY + ty * K - 31 * s) - 2, x1 = (int)(OX + tx * K + 14 * s) + 3, y1 = (int)(OY + ty * K + 63 * s) + 3;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > V->w ? V->w : x1; y1 = y1 > V->h ? V->h : y1;
    const size_t row = x1 > x0 ? (size_t)(x1 - x0) * 4 : 0;
    uint8_t *under = row && y1 > y0 ? malloc(row * (size_t)(y1 - y0)) : NULL;
    if (!under) return;
    for (int y = y0; y < y1; y++) memcpy(under + (size_t)(y - y0) * row, V->px + ((size_t)y * V->w + x0) * 4, row);
    hand(tx, ty, k);
    for (int y = y0; y < y1; y++) {
        uint8_t *d = V->px + ((size_t)y * V->w + x0) * 4;
        const uint8_t *u = under + (size_t)(y - y0) * row;
        for (size_t i = 0; i < row; i++) d[i] = (uint8_t)((float)u[i] + ((float)d[i] - (float)u[i]) * BP_HAND_DIM + .5f);
    }
    free(under);
}
/* the key line, h pixels high at the canvas's bottom edge: what the player used last, keys or their pad's buttons */
void bp_keys(ov_canvas *c, float k, int style, const int *btn, const char *const *label, int n) { bp_keys_z(c, k, style, btn, label, n, 24); }
/* the same with text `tz` page units high (the settings menu's key bar: the mockup's 50-unit bar, 30-unit words); an empty label puts the
 * next button right after this one (LB RB Category) */
int bp_keys_mapped;  /* 1: the buttons as the player bound them (the settings menu and its pages); the first-start pages take the pad's own buttons */
int g_bp_keys_lift, g_bp_keys_right;  /* W 12-20: the key line above a bottom safe-area inset, its words left of one on the right (pixels) */
void bp_keys_z(ov_canvas *c, float k, int style, const int *btn, const char *const *label, int n, float tz) {
    if (bp_sig) {  /* (a button as it is drawn: the pad button or key bound to it now) */
        SIG('k', NULL, (uint32_t)style, (uint32_t)n, k, tz, (float)g_bp_keys_lift, (float)g_bp_keys_right);
        for (int i = 0; i < n; i++) {
            SIG('g', label[i], (uint32_t)(bp_keys_mapped && style != CTRLUI_KEYBOARD ? remap_glyph_pad(btn[i]) : btn[i]), 0, 0);
            if (style == CTRLUI_KEYBOARD) SIG('n', remap_glyph_key(btn[i]), 0, 0, 0);
            if (style == CTRLUI_KEYBOARD && btn[i] >= OVG_DPAD && btn[i] <= OVG_DPAD_LR) for (int d = 0; d < 4; d++) SIG('d', remap_dir_key(d), 0, 0, 0);
        }
        return;
    }
    float z = tz * k, gh = (tz + 10) * k, barh = (tz <= 24 ? 54 : 50) * k;
    int y0 = c->h - g_bp_keys_lift - (int)(barh + .5f), x = c->w - g_bp_keys_right - (int)(36 * k);
    ov_fill(c, 0, y0, c->w, c->h - y0, RGBC(10, 14, 24));
    for (int i = n - 1; i >= 0; i--) {
        if (label[i][0]) {
            x -= ov_text_width(z, label[i]);
            ov_text(c, x, y0 + (int)((barh - 1.17f * z) / 2), z, label[i], RGBC(225, 230, 245));
            x -= (int)(14 * k);
        }
        x -= ov_glyph_width((int)gh, style, btn[i]);
        (bp_keys_mapped ? ov_glyph : ov_glyph_raw)(c, x, y0 + (int)((barh - gh) / 2), (int)gh, style, btn[i]);
        x -= (int)((i > 0 && !label[i - 1][0] ? 8 : 34) * k);
    }
}
float bp_keys_width(float k, int style, const int *btn, const char *const *label, int n, float tz) {
    float x = 36 * k;
    for (int i = 0; i < n; i++) {
        if (label[i][0]) x += ov_text_width(tz * k, label[i]) + 14 * k;
        x += ov_glyph_width((int)((tz + 10) * k), style, btn[i]) + (i > 0 && !label[i - 1][0] ? 8 : 34) * k;
    }
    return x;
}
static const bp_page_t *fitted(const bp_page_t *p);
void bp_page_keys(ov_canvas *c, float k, int style, const bp_page_t *p) {
    int b[3] = {OVG_A}, n = 1;
    const char *l[3] = {"Select"};
    const float was = K;
    K = k; p = fitted(p); K = was;  /* (as the page itself is drawn) */
    for (int i = 0; i < p->n; i++) if (p->line[i].kind == BP_MORE) { b[n] = OVG_X; l[n++] = p->line[i].left; }
    if (p->esc) { b[n] = OVG_B; l[n++] = p->esc; }
    bp_keys(c, k, style, b, l, n);
}

static void ellipsis(char *out, size_t n, const char *s, float z, float maxw) {  /* "D:\Games\...\files": cut out of the middle until it fits */
    snprintf(out, n, "%s", s);
    size_t len = strlen(s), cut = 0;
    while (t_width(out, z) > maxw * K && cut + 8 < len) {
        cut += 2;
        size_t a = (len - cut) / 2, b = a + cut;
        while (a > 0 && ((unsigned char)s[a] & 0xC0) == 0x80) a--;  /* whole UTF-8 characters only */
        while (b < len && ((unsigned char)s[b] & 0xC0) == 0x80) b++;
        snprintf(out, n, "%.*s...%s", (int)a, s, s + b);
    }
}
int bp_way_style = CTRLUI_KEYBOARD;
const char *bp_words(const char *s) {
    static char out[700];
    char key[60];
    const char *at = strchr(s, 1), *pad = bp_way_style == CTRLUI_KEYBOARD || bp_way_style == BP_WAY_TOUCH ? "" : remap_menu_pad(bp_way_style);
    if (!at) return s;
    if (*pad) snprintf(key, sizeof key, "%s button", pad);
#ifdef __ANDROID__
    else snprintf(key, sizeof key, "Back button");  /* Android's own: it opens the settings whatever else is set */
#else
    else snprintf(key, sizeof key, "%s", remap_menu_key());
#endif
    if (key[0]) snprintf(out, sizeof out, "%.*s%s%s", (int)(at - s), s, key, at + 1);
    else {  /* nothing opens them: without the brackets */
        const int cut = at > s + 1 && at[-1] == '(' && at[-2] == ' ' && at[1] == ')';
        snprintf(out, sizeof out, "%.*s%s", (int)(at - s) - 2 * cut, s, at + 1 + cut);
    }
    return out;
}
static const struct { float size, gap, first; } k_kind[] = {{36, 58, 80}, {26, 68, 80}, {32, 54, 70}, {26, 86, 70}, {32, 54, 70}, {32, 54, 70}, {36, 58, 80}, {32, 54, 80}, {26, 40, 80}, {32, 48, 80}, {30, 66, 80}, {32, 48, 80}, {34, 66, 80}};  /* baseline distances */

static int lines_at(const char *s, float z, float mw) {  /* how many lines s takes, cut at spaces */
    char t[640];
    int n = 0;
    for (; *s; n++) {
        size_t take = 0, len = strlen(s);
        for (size_t i = 1; i <= len && i < sizeof t; i++) {
            if (s[i] && s[i] != ' ') continue;
            snprintf(t, sizeof t, "%.*s", (int)i, s);
            if (take && t_width(t, z) > mw * K) break;
            take = i;
        }
        for (s += take ? take : len; *s == ' '; s++) {}
    }
    return n;
}
/* a column's buttons: one size for all, each on one line of at most `max`; first smaller, then the short words, then smaller still */
#define SOFT .7f
static const char *btn_word(const bp_page_t *p, int i, int brief) { return brief && p->brief[i] ? p->brief[i] : p->btn[i]; }
static float btn_width(const bp_page_t *p, int i, float z, int brief) {
    float w = (float)t_width(btn_word(p, i, brief), z) / K;
    return p->soft[i] ? w + .3f * z + (float)t_width(p->soft[i], z * SOFT) / K : w;
}
static float btn_size(const bp_page_t *p, float max, int *brief) {
    float z = 40;
    for (*brief = 0; *brief < 2; ++*brief)
        for (z = 40; z >= (*brief ? 22 : 34); z--) {
            int ok = 1;
            for (int i = 0; i < p->nbtn; i++) ok &= btn_width(p, i, z, *brief) <= max;
            if (ok) return z;
        }
    *brief = 1;
    return z;
}

static float tip_size(const bp_page_t *p, const char *s, float max) {  /* BP_TIP: one size for all it may say, each on one line */
    float z = k_kind[BP_TIP].size, w;
    for (;; z--) {
        w = (float)t_width(s, z);
        for (int i = 0; i < p->nbtn; i++) if (p->tip[i]) w = fmaxf(w, (float)t_width(p->tip[i], z));
        if (z <= 16 || w <= max * K) return z;
    }
}
typedef struct { int kind; char t[640]; const char *right, *after; int glyph; float y, z; } row_t;
static float clear_of(float above, float z) {  /* how far below a line of size `above` one of size z must stand to stay clear of it: by the letters as this font has them */
    int x0, y0, x1, y1, top, w;
    if (!ov_text_ink(above * K, "Hgj", &x0, &y0, &x1, &y1) || !ov_text_ink(z * K, "Hd", &x0, &top, &w, &w)) return 0;
    return ((float)(y1 - top) + 1 + fmaxf(1, K * 2)) / K - .927734f * (above - z);
}
/* wraps the page's lines for a window `w` wide; returns its height, *by = the buttons' baseline (both from the window's top) */
static float layout(const bp_page_t *p, float w, row_t *r, int *nr, int max, float *by, float tight) {  /* tight: the lines' distances times this */
    float y = 134, inner = w - 200;
    *nr = 0;
    for (int i = 0; i < p->n; i++) {
        int k = p->line[i].kind, again = 0;
        float z = k_kind[k].size, mw = k == BP_BODY || k == BP_NOTE || k == BP_NEAR || k == BP_PAIR || k == BP_TIP ? w - 80 : k == BP_MID ? w - 140 : inner;
        const char *s = bp_words(p->line[i].left);
        if (p->note_size && (k == BP_NOTE || k == BP_NEAR)) z = (float)p->note_size;
        if (k == BP_TIP) z = tip_size(p, s, mw);
        if (k == BP_MID || (k == BP_BODY && strchr(s, ' '))) {  /* the narrowest width with as many lines: no single word on the last one */
            const int n = lines_at(s, z, mw);
            for (float lo = 300; n > 1 && mw - lo > 10; ) { float m = (lo + mw) / 2; if (lines_at(s, z, m) == n) mw = m; else lo = m; }
        }
        do {
            row_t *q = &r[*nr];
            if (*nr >= max) break;
            q->z = z; q->kind = k; q->right = again ? NULL : p->line[i].right; q->after = p->line[i].after; q->glyph = p->line[i].glyph;
            if (k == BP_PATH) { ellipsis(q->t, sizeof q->t, s, z, mw); s = ""; }
            else if (k == BP_FOUND || k == BP_BAD) {  /* a long file name is drawn smaller first: it is what the player looks for */
                while (q->z > 24 && t_width(s, q->z) > (mw - 220) * K) q->z--;
                ellipsis(q->t, sizeof q->t, s, q->z, mw - 220);
                s = "";
            }
            else {
                size_t take = strlen(s), n;
                if (take >= sizeof q->t) take = sizeof q->t - 1;
                for (;;) {  /* the longest start of s that fits, cut at a space */
                    snprintf(q->t, sizeof q->t, "%.*s", (int)take, s);
                    if (t_width(q->t, z) <= mw * K) break;
                    for (n = take; n > 0 && s[n - 1] != ' '; n--) {}
                    while (n > 0 && s[n - 1] == ' ') n--;
                    if (!n && k == BP_BODY) {  /* a web address: whole, over two lines, the second a little smaller when it needs that */
                        if (again && t_width(s, z - 2) <= mw * K) { q->z = z - 2; snprintf(q->t, sizeof q->t, "%s", s); take = strlen(s); break; }
                        for (n = take - 1; n > 0 && s[n - 1] != '/'; n--) {}
                    }
                    if (!n) { ellipsis(q->t, sizeof q->t, s, z, mw); take = strlen(s); break; }
                    take = n;
                }
                s += take;
                while (*s == ' ') s++;
            }
            int row = k == BP_FOUND || k == BP_BAD, prow = *nr && (r[*nr - 1].kind == BP_FOUND || r[*nr - 1].kind == BP_BAD);
            const int after = *nr ? (int)r[*nr - 1].kind : -1;
            y += !*nr ? k_kind[k].first : tight * (again ? z * 1.45f : k == BP_MID && r[*nr - 1].kind != BP_MID ? 78 : row && !prow ? 66 : k == BP_NOTE && after == BP_MORE ? 84 : k == BP_NOTE && after != BP_NOTE ? 64 : (k == BP_FACT || k == BP_KEY) && after != k ? 70 :
                 (after == BP_FACT || after == BP_KEY) && k != after ? k == BP_NEAR ? 52 : 76 : k_kind[k].gap);
            if (p->spare && *nr) y = fmaxf(y, r[*nr - 1].y + clear_of(r[*nr - 1].z, z));
            q->y = y;
            again = 1;
            (*nr)++;
        } while (*s);
    }
    *by = y + (p->n && p->line[p->n - 1].kind == BP_TIP ? 76 : p->column ? 100 : p->n > 2 ? 108 : 118);
    return p->nbtn ? *by + (p->column ? 66 * (float)(p->nbtn - 1) : 0) + 72 + (p->column && p->foot ? 54 : 0) : y + 78;
}
#define FACT_GAP 72
/* BP_FACT: the widest left and right part, at the largest size at which every row is on one line; returns that size */
static float facts(const row_t *r, int nr, float max, float *a, float *b) {
    for (float z = k_kind[BP_FACT].size;; z--) {
        *a = *b = 0;
        for (int i = 0; i < nr; i++) if (r[i].kind == BP_FACT) { *a = fmaxf(*a, (float)t_width(r[i].t, z) / K); *b = fmaxf(*b, (float)t_width(bp_words(r[i].right), z) / K); }
        if (z <= 20 || *a + FACT_GAP + *b <= max) return z;
    }
}
/* BP_KEY: a page has a handful of short rows, so one size; the three columns as wide as their widest */
#define KEY_Z 32
#define KEY_H 42
static float key_wide(const row_t *q, int style) { return (float)ov_glyph_width((int)(KEY_H * K + .5f), style, q->glyph) / K + (q->after ? 10 + (float)t_width(q->after, KEY_Z) / K : 0); }
static void keys_draw(const row_t *r, int nr, int style, float y) {
    float a = 0, b = 0, c = 0;
    for (int i = 0; i < nr; i++) if (r[i].kind == BP_KEY) { a = fmaxf(a, (float)t_width(r[i].t, KEY_Z) / K); b = fmaxf(b, key_wide(&r[i], style)); c = fmaxf(c, (float)t_width(r[i].right, KEY_Z) / K); }
    const float x = 960 - (a + b + c + 2 * 60) / 2;
    for (int i = 0; i < nr; i++) {
        if (r[i].kind != BP_KEY) continue;
        const float at = y + r[i].y, gx = x + a + 60;
        text(x, at, r[i].t, KEY_Z, C_SOFT, 0);
        const char *const key = style == CTRLUI_KEYBOARD ? remap_glyph_key(r[i].glyph) : NULL;
        if (!SIG('g', key, (uint32_t)style, (uint32_t)(key ? 0 : remap_glyph_pad(r[i].glyph)), gx, at, KEY_H))
            ov_glyph(V, (int)(OX + gx * K + .5f), (int)(OY + (at - 11 - KEY_H / 2.f) * K + .5f), (int)(KEY_H * K + .5f), style, r[i].glyph);  /* (11: half a capital's height) */
        if (r[i].after) text(gx + key_wide(&r[i], style) - (float)t_width(r[i].after, KEY_Z) / K, at, r[i].after, KEY_Z, C_TIP, 0);
        text(gx + b + 60, at, r[i].right, KEY_Z, C_WHITE, 0);
    }
}
/* BP_MORE: X's sign, the words, a softer word: together in the middle, as the lines below it (owner 12-30) */
static void more_draw(const row_t *q, float at) {
    const float H = 44, sign = (float)ov_glyph_width((int)(H * K + .5f), bp_more_style, OVG_X) / K + 14, w = (float)t_width(q->t, q->z) / K, soft = q->right ? 14 + (float)t_width(q->right, q->z * SOFT) / K : 0;
    const float x = 960 - (sign + w + soft) / 2, t = x + sign;
    const char *const key = bp_more_style == CTRLUI_KEYBOARD ? remap_glyph_key(OVG_X) : NULL;
    if (!SIG('g', key, (uint32_t)bp_more_style, (uint32_t)(key ? 0 : remap_glyph_pad(OVG_X)), x, at, H))
        ov_glyph(V, (int)(OX + x * K + .5f), (int)(OY + (at - 12 - H / 2.f) * K + .5f), (int)(H * K + .5f), bp_more_style, OVG_X);
    text(t, at, q->t, q->z, C_WHITE, 0);
    if (q->right) text(t + w + 14, at, q->right, q->z * SOFT, C_DIM, 0);
    g_more.x0 = x - 20; g_more.x1 = t + w + soft + 20; g_more.y0 = at - 46; g_more.y1 = at + 20;
}
/* a page with `spare`: as many of its BP_TEXT lines as have room (bluepage.h). Any other page: itself */
#define PAGE_H 980  /* higher: it would touch the key line */
static const bp_page_t *fitted(const bp_page_t *p) {
    static bp_page_t q;
    static row_t r[24];
    int nr;
    float by;
    if (!p->spare) return p;
    q = *p;
    while (layout(&q, 1140, r, &nr, 24, &by, .8f) > PAGE_H) {
        int texts = 0, last = 0, more = 0;
        for (int i = 0; i < q.n; i++) { if (q.line[i].kind == BP_TEXT) { texts++; last = i; } more |= q.line[i].kind == BP_MORE; }
        if (texts <= 2) { static int said; if (!said++) rt_log("FAULT: page \"%s\" is too high for this window\n", p->title); break; }
        if (more) { memmove(&q.line[last], &q.line[last + 1], (size_t)(q.n - last - 1) * sizeof *q.line); q.n--; }
        else { q.line[last].kind = BP_MORE; snprintf(q.line[last].left, sizeof q.line[last].left, "%s", p->spare); q.line[last].right = p->spare_soft; }
    }
    return &q;
}
int bp_more_there(void) { return g_more.x1 > 0; }
float bp_draw(const bp_page_t *p, float minh, int focus) {  /* the window with title and text; returns its top, g_hit = the buttons */
    row_t r[24];
    int nr;
    p = fitted(p);
    float w = p->title_size ? 1240 : 1140, by, h = layout(p, w, r, &nr, 24, &by, 1), y, x = 960 - w / 2;
    for (float t = .98f; h > PAGE_H && t > .79f; t -= .02f) h = layout(p, w, r, &nr, 24, &by, t);  /* a full page: its lines closer, so that it stays clear of the key line */
    if (h < minh) h = minh;
    y = 532 - h / 2;
    g_more.x1 = 0;
    blue_window(x, y, w, h);
    float tz = p->title_size ? (float)p->title_size : 50;
    while (tz > 30 && t_width(p->title, tz) > (w - 140) * K) tz--;  /* a long title */
    text(960, y + 97, p->title, tz, C_WHITE, 1);
    bp_rule(x + 80, y + 133, w - 160);
    int mid = 0;
    float fa, fb;
    const float fz = facts(r, nr, w - 160, &fa, &fb), fx = 960 - (fa + FACT_GAP + fb) / 2;
    for (int i = 0; i < nr; i++) mid |= r[i].kind == BP_MID;
    keys_draw(r, nr, p->style, y);
    for (int i = 0; i < nr; i++) {
        int k = r[i].kind;
        if (k == BP_KEY) continue;
        if (k == BP_MORE) { more_draw(&r[i], y + r[i].y); continue; }
        if (k == BP_TIP) text(960, y + r[i].y, focus >= 0 && focus < p->nbtn && p->tip[focus] ? p->tip[focus] : r[i].t, r[i].z, C_TIP, 1);
        else if (k == BP_PAIR) {  /* "Pixel mode: On" */
            float a = (float)t_width(r[i].t, 36) / K, b = (float)t_width(r[i].right, 36) / K;
            text(960 - (a + b) / 2, y + r[i].y, r[i].t, 36, C_WHITE, 0);
            text(960 - (a + b) / 2 + a, y + r[i].y, r[i].right, 36, C_GOOD, 0);
        } else if (k == BP_FACT) {
            text(fx, y + r[i].y, r[i].t, fz, C_SOFT, 0);
            text(fx + fa + FACT_GAP, y + r[i].y, bp_words(r[i].right), fz, C_WHITE, 0);
        } else if (k == BP_BODY || k == BP_NOTE || k == BP_NEAR || k == BP_MID || (mid && k == BP_PATH)) text(960, y + r[i].y, r[i].t, r[i].z, k == BP_BODY || k == BP_MID ? C_WHITE : C_SOFT, 1);
        else {
            int row = k == BP_FOUND || k == BP_BAD;
            text(x + (row ? 140 : 100), y + r[i].y, r[i].t, r[i].z, k == BP_BAD ? C_BAD : k == BP_PATH ? C_SOFT : C_WHITE, 0);
            if (r[i].right) text(x + w - 100, y + r[i].y, r[i].right, k_kind[k].size, k == BP_FOUND ? C_GOOD : C_BAD, 2);
        }
    }
    const float gap = p->nbtn > 2 ? 130 : 150;  /* three buttons: room for the hand */
    float tw = p->column ? 0 : gap * (float)(p->nbtn - 1), bx;
    int brief = 0;
    const float bz = p->column ? btn_size(p, w - 210, &brief) : 40;  /* (the hand on the left, a margin on the right) */
    for (int i = 0; i < p->nbtn; i++) { float q = btn_width(p, i, bz, brief); tw = p->column ? fmaxf(tw, q) : tw + q; }
    bx = 960 + (p->column ? 50 : p->nbtn > 1 ? 30 : 45) - tw / 2;
    hits(p->nbtn);
    for (int i = 0; i < p->nbtn; i++) {
        float bw = btn_width(p, i, bz, brief), b = y + by + (p->column ? 66 * (float)i : 0);
        text(bx, b, btn_word(p, i, brief), bz, i == focus ? C_WHITE : C_SOFT, 0);
        if (p->soft[i]) text(bx + bw, b, p->soft[i], bz * SOFT, C_DIM, 2);
        if (i == focus) hand(bx - 14, b - 14, .92f);
        g_hit[i].x0 = bx - (p->column ? 120 : 60); g_hit[i].x1 = bx + (p->column ? tw : bw) + 40; g_hit[i].y0 = b - (p->column ? 46 : 56); g_hit[i].y1 = b + (p->column ? 20 : 30);
        if (!p->column) bx += bw + gap;
    }
    if (p->column && p->foot) {
        float z = 26;
        while (z > 16 && t_width(p->foot, z) > (w - 80) * K) z--;
        text(960, y + by + 66 * (float)(p->nbtn - 1) + 68, p->foot, z, C_SOFT, 1);
    }
    return y;
}
void bp_bar(float y, int pct) {  /* the progress page's moving part; y = its window's top */
    char t[16];
    snprintf(t, sizeof t, "%d%%", pct);
    text(1430, y + 210, t, 32, C_WHITE, 2);
    rrect(490, y + 238, 940, 34, 17, C_WHITE, C_WHITE, 0, 1);
    rrect(493, y + 241, 934, 28, 14, RGBC(10, 14, 58), RGBC(10, 14, 58), 0, 1);
    if (pct > 0) rrect(493, y + 241, fmaxf(28, 9.34f * (float)pct), 28, 14, RGBC(170, 220, 255), RGBC(70, 130, 240), 0, 1);
}
static float progress(const char *title, const char *phase, const char *note, int tell, float h) {
    bp_page_t p = {.title = title};
    float y = bp_draw(&p, h, 0);
    text(490, y + 210, phase, 32, C_WHITE, 0);
    float z = tell ? k_kind[BP_BODY].size : 28;
    while (tell && z > 26 && t_width(note, z) > 960 * K) z--;  /* (the pixel font on a small screen) */
    text(960, y + (tell ? 340 : 352), note, z, tell ? C_WHITE : C_SOFT, 1);
    return y;
}
static float progress_button(const char *title, const char *phase, const char *note, int tell, const char *btn) {
    float y = progress(title, phase, note, tell, 520), w = (float)t_width(btn, 40) / K, bx = 960 + 45 - w / 2, b = y + 450;
    text(bx, b, btn, 40, C_WHITE, 0);
    hand(bx - 14, b - 14, .92f);
    hits(1);
    g_hit[0].x0 = bx - 120; g_hit[0].x1 = bx + w + 40; g_hit[0].y0 = b - 56; g_hit[0].y1 = b + 30;
    return y;
}
float bp_progress(const char *title, const char *phase, const char *note) { return progress(title, phase, note, 0, 430); }
float bp_progress_cancel(const char *title, const char *phase, const char *note, const char *btn) { return progress_button(title, phase, note, 0, btn); }
float bp_progress_tell(const char *title, const char *phase, const char *note, const char *btn) { return btn ? progress_button(title, phase, note, 1, btn) : progress(title, phase, note, 1, 430); }
int bp_at(float x, float y) {  /* canvas pixels -> the button there, -1 = none */
    x = (x - HX) / HK; y = (y - HY) / HK;
    for (int i = 0; i < g_nhit; i++) if (x >= g_hit[i].x0 && x < g_hit[i].x1 && y >= g_hit[i].y0 && y < g_hit[i].y1) return i;
    if (g_more.x1 > 0 && x >= g_more.x0 && x < g_more.x1 && y >= g_more.y0 && y < g_more.y1) return BP_AT_MORE;
    return -1;
}
void bp_line(bp_page_t *p, int kind, const char *left, const char *right) {
    if (p->n >= BP_LINES) return;
    p->line[p->n].kind = kind;
    snprintf(p->line[p->n].left, sizeof p->line[p->n].left, "%s", left);
    p->line[p->n++].right = right;
}
void bp_key(bp_page_t *p, const char *left, int glyph, const char *after, const char *right) {
    const int i = p->n;
    bp_line(p, BP_KEY, left, right);
    if (p->n > i) { p->line[i].glyph = glyph; p->line[i].after = after; }
}
float bp_para(float x, float y, float w, const char *s, float z, float step, uint32_t c, int draw) {
    char l[600];
    snprintf(l, sizeof l, "%s", s);
    for (char *p = l; *p; y += step) {
        char *cut = NULL;
        for (char *q = p;; q++) {
            if (*q && *q != ' ') continue;
            const char was = *q;
            *q = 0;
            const int fits = bp_text_width(p, z) <= w;
            *q = was;
            if (fits || !cut) cut = q;
            if (!fits || !was) break;
        }
        char *next = *cut ? cut + 1 : cut;
        *cut = 0;
        if (draw) bp_text(x, y, p, z, c, 0);
        p = next;
    }
    return y;
}
static float info_text(float y, const char *why, const char *t, float z, float step, int draw) {
    const uint32_t bad = 0xff000000u | 120u << 16 | 190u << 8 | 255u, good = 0xff000000u | 170u << 16 | 232u << 8 | 150u;
    int was = 0;  /* the line before: 1 text, 2 a bullet */
    if (why) { y = bp_para(480, y, 960, why, z, step, bad, draw); was = 1; }
    while (*t) {
        char part[600];
        const size_t n = strcspn(t, "\n");
        snprintf(part, sizeof part, "%.*s", (int)(n < sizeof part ? n : sizeof part - 1), t);
        const int ex = !strncmp(part, "Example", 7), dot = !strncmp(part, "\xe2\x80\xa2 ", 4);
        if (was && (ex || was != 1 + dot || (why && was == 1))) y += step * .3f;
        if (dot) {  /* our own dot (not every font has one); its lines under each other; the value's name, up to the colon, brighter */
            char *w = part + 4, *c = strstr(w, ": ");  /* ("16:9" is no name) */
            if (draw) bp_rect(488, y - z * .34f - 5, 10, 10, 5, C_WHITE, C_WHITE, 1);
            const float first = y;
            y = bp_para(516, y, 924, w, z, step, c ? C_SOFT : C_WHITE, draw);
            if (draw && c) { *c = 0; if (bp_text_width(w, z) <= 924) bp_text(516, first, w, z, C_WHITE, 0); }
        } else y = bp_para(480, y, 960, part, z, step, ex ? good : C_WHITE, draw);
        was = 1 + dot;
        t += n + (t[n] == '\n');
    }
    return y;
}
bp_info_t bp_info_fit(const char *why, const char *text) {
    bp_info_t b = {0, 0, 32, 44};
    for (;; b.z -= 2, b.step -= 3) {  /* (a long text in a wide font: smaller, where the font can) */
        b.h = 180 + info_text(0, why, text, b.z, b.step, 0) + 100;
        if (b.h <= 940 || b.z <= 26) break;
    }
    b.y = 532 - b.h / 2;
    return b;
}
void bp_info(const char *title, const char *why, const char *text) {
    const bp_info_t b = bp_info_fit(why, text);
    bp_rect(330, 20, 1260, 1000, 0, 0xff000000u, 0xff000000u, .5f);
    bp_window(420, b.y, 1080, b.h);
    bp_info_text(&b, title, why, text);
}
void bp_info_text(const bp_info_t *b, const char *title, const char *why, const char *text) {
    const float y = b->y, h = b->h, z = b->z, step = b->step;
    bp_text(960, y + 84, title, 46, C_WHITE, 1);
    bp_rule(480, y + 112, 960);
    info_text(y + 174, why, text, z, step, 1);
    const float w = bp_text_width("Close", 38);
    bp_text(960 - w / 2 + 25, y + h - 46, "Close", 38, C_WHITE, 0);
    bp_hand(960 - w / 2 + 11, y + h - 59, .88f);
}

static void clear(const ov_canvas *c, int x0, int y0, int x1, int y1) { if (x0 < x1) for (int y = y0; y < y1; y++) memset(c->px + ((size_t)y * (size_t)c->w + (size_t)x0) * 4, 0, (size_t)(x1 - x0) * 4); }
static void clear_box(const ov_canvas *c, dirty_box_t b, int i) {  /* but not where a window will lie: at 4K that is a millisecond */
    for (; i < g_solid.n; i++) {
        const dirty_box_t s = g_solid.b[i], o = {s.x0 > b.x0 ? s.x0 : b.x0, s.y0 > b.y0 ? s.y0 : b.y0, s.x1 < b.x1 ? s.x1 : b.x1, s.y1 < b.y1 ? s.y1 : b.y1};
        if (o.x0 >= o.x1 || o.y0 >= o.y1) continue;
        i++;  /* what is left around it, without the windows after it */
        if (b.y0 < o.y0) clear_box(c, (dirty_box_t){b.x0, b.y0, b.x1, o.y0}, i);
        if (o.y1 < b.y1) clear_box(c, (dirty_box_t){b.x0, o.y1, b.x1, b.y1}, i);
        if (b.x0 < o.x0) clear_box(c, (dirty_box_t){b.x0, o.y0, o.x0, o.y1}, i);
        if (o.x1 < b.x1) clear_box(c, (dirty_box_t){o.x1, o.y0, b.x1, o.y1}, i);
        return;
    }
    clear(c, b.x0, b.y0, b.x1, b.y1);
}
int bp_parts(dirty_t *list, ov_canvas *c, int w, int h, int slot, uint64_t page, void (*draw)(void *user, ov_canvas *c), void *user) {
    static int test = -1, slow = 0;
    dirty_box_t part[DIRTY_MAX];
    uint64_t took[DIRTY_MAX];
    if (test < 0) { gl1_rows(par_rows); test = test_getenv("FFD_TEST_PARTS") != NULL; const char *e = getenv("FFD_PARTS_SLOW"); slow = e ? atoi(e) : 0; }
    ov_clip.on = 0;
    const uint64_t t_note = SDL_GetTicksNS();
    uint64_t sig = DIRTY_H0, sent = 0;
    dirty_begin(list, dirty_mix(page, &(int[2]){w, h}, sizeof(int[2])));
    g_solid.n = 0;
    bp_sig = &sig; bp_dirty = list;
    draw(user, c);
    bp_dirty = NULL; bp_sig = NULL;
    if (!c->px) dirty_reset(list);
    const int n = dirty_end(list, w, h, part);
    int send = n == DIRTY_ALL;
    const uint64_t t0 = SDL_GetTicksNS();
    if (n == DIRTY_ALL) { ov_begin(c, w, h, 0); draw(user, c); }
    for (int i = 0; i < n; i++) {
        const dirty_box_t b = part[i];
        took[i] = SDL_GetTicksNS();
        clear_box(c, b, 0);
        ov_clip = (ov_clip_t){2, b.x0, b.y0, b.x1, b.y1};
        draw(user, c);
        ov_clip.on = 0;
        const uint64_t t1 = SDL_GetTicksNS();
        if (!send && !gl1_overlay_rgba_part(c->px, w, h, slot, b.x0, b.y0, b.x1, b.y1)) send = 1;
        sent += SDL_GetTicksNS() - t1;
        took[i] = t1 - took[i];  /* (the drawing alone) */
    }
    if (slow > 0 && SDL_GetTicksNS() - t0 >= (uint64_t)slow * 1000000) {
        char t[DIRTY_MAX * 40] = "";
        for (int i = 0; i < n; i++) snprintf(t + strlen(t), sizeof t - strlen(t), " %d,%d %dx%d (%.1f)", part[i].x0, part[i].y0, part[i].x1 - part[i].x0, part[i].y1 - part[i].y0, (double)took[i] / 1e6);
        rt_log("parts: slot %d noted in %.1f ms, %d boxes in %.1f ms (%.1f to send them)%s\n", slot, (double)(t0 - t_note) / 1e6, n, (double)(SDL_GetTicksNS() - t0) / 1e6, (double)sent / 1e6, t);
    }
    if (test && n > 0) {
        static ov_canvas whole;
        int other = 0;
        size_t area = 0;
        ov_begin(&whole, w, h, 0);
        draw(user, &whole);
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) other += memcmp(c->px + i * 4, whole.px + i * 4, 4) != 0;
        for (int i = 0; i < n; i++) area += (size_t)dirty_area(part[i]);
        rt_log("%sparts: slot %d %d boxes, %d%% of the page, %d dots are not as in a whole page\n", other ? "FAULT: " : "", slot, n, (int)(area * 100 / ((size_t)w * (size_t)h)), other);
        if (other && getenv("FFD_PARTS_DUMP")) {  /* TEST: both pictures (BMP) there */
            char f[600];
            for (int i = 0; i < 2; i++) {
                snprintf(f, sizeof f, "%s/parts-%d-%s.bmp", getenv("FFD_PARTS_DUMP"), slot, i ? "whole" : "parts");
                SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, i ? whole.px : c->px, w * 4);
                if (s) { SDL_SaveBMP(s, f); SDL_DestroySurface(s); }
            }
        }
        bp_sig = &sig; draw(user, c); bp_sig = NULL;  /* (the view: the page's own canvas again) */
    }
    return send;
}
