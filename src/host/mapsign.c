/* See mapsign.h. */
#include "mapsign.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"

enum { KEPT = 96, FIELD = 50 };  /* pictures kept at once (a page has up to 6 signs and 24 numbers, in two sizes); a figure's field in its sheet */
static struct {
    int picture, colour;
    struct { uint8_t *px; int w, h, read, fine; } art[MS_KINDS];  /* what is cut out of the game's sheet, 2 x 2 dots for one of the pixel art's; fine: smaller ones than that in it */
    struct { int kind, dot; ov_canvas c; } kept[KEPT];
    int n;
} S;
static const char *const k_stairs[] = {"www......", "www......", "ccc......", "wwwwww...", "wwwwww...", "cccccc...", "wwwwwwwww", "wwwwwwwww", "ccccccccc"};
static const char *const k_arrow[] = {"yyyyy", ".yyy.", "..y.."};
static const char *const k_digit[10][8] = {
    {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}, {"..#..", ".##..", "#.#..", "..#..", "..#..", "..#..", "..#..", "#####"},
    {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#....", "#####"}, {".###.", "#...#", "....#", "..##.", "....#", "....#", "#...#", ".###."},
    {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#.", "...#."}, {"#####", "#....", "####.", "....#", "....#", "....#", "#...#", ".###."},
    {".###.", "#....", "#....", "####.", "#...#", "#...#", "#...#", ".###."}, {"#####", "....#", "....#", "...#.", "..#..", "..#..", ".#...", ".#..."},
    {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", "#...#", ".###."}, {".###.", "#...#", "#...#", "#...#", ".####", "....#", "....#", ".###."}};

static void drop(void) { for (int i = 0; i < S.n; i++) free(S.kept[i].c.px); S.n = 0; }
void mapsign_free(void) {
    drop();
    for (int i = 0; i < MS_KINDS; i++) free(S.art[i].px);
    memset(&S, 0, sizeof S);
    S.picture = -1;
}
void mapsign_begin(int picture, int colour) { mapsign_free(); S.picture = picture; S.colour = colour; }

/* the part x, y, w, h of a sheet, without the empty rim around it */
static void cut(int kind, const uint8_t *px, int sw, int sh, int x, int y, int w, int h) {
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    if (x + w > sw || y + h > sh) return;
#define AT(a, b) (px + ((size_t)(y + (b)) * (size_t)sw + (size_t)(x + (a))) * 4)
    for (int b = 0; b < h; b++) for (int a = 0; a < w; a++) if (AT(a, b)[3] > 127) { x0 = a < x0 ? a : x0; y0 = b < y0 ? b : y0; x1 = a + 1 > x1 ? a + 1 : x1; y1 = b + 1 > y1 ? b + 1 : y1; }
    if (x0 >= x1) return;
    x0 &= ~1; y0 &= ~1; x1 = (x1 + 1) & ~1; y1 = (y1 + 1) & ~1;
    x1 = x1 > w ? w : x1; y1 = y1 > h ? h : y1;
    uint8_t *o = malloc((size_t)(x1 - x0) * (size_t)(y1 - y0) * 4);
    if (!o) return;
    S.art[kind].w = x1 - x0; S.art[kind].h = y1 - y0; S.art[kind].px = o;
    for (int b = y0; b < y1; b++) memcpy(o + (size_t)(b - y0) * (size_t)(x1 - x0) * 4, AT(x0, b), (size_t)(x1 - x0) * 4);
#undef AT
    for (int b = 0; b + 1 < y1 - y0; b += 2) for (int a = 0; a + 1 < x1 - x0; a += 2) {
        const uint8_t *p = o + ((size_t)b * (size_t)(x1 - x0) + (size_t)a) * 4, *q = p + (size_t)(x1 - x0) * 4;
        if (memcmp(p, p + 4, 4) || memcmp(p, q, 4) || memcmp(p, q + 4, 4)) S.art[kind].fine = 1;
    }
}
static void read_art(int kind) {
    static const struct { int sheet, x, y, w, h; } k[MS_KINDS] = {[MS_DOOR] = {8, 0, 0, 32, 64}, [MS_CLOSED] = {7, 0, 0, 32, 32}, [MS_OPEN] = {7, 32, 0, 32, 32}, [MS_HERO] = {-1, 0, 0, FIELD, FIELD}};
    S.art[kind].read = 1;
    const int sheet = kind == MS_HERO ? S.picture : k[kind].sheet, col = kind == MS_HERO ? S.colour : 0;
    char name[40];
    int w = 0, h = 0;
    if (!k[kind].w || sheet < 0 || col < 0) return;
    snprintf(name, sizeof name, "fldchr%d_%d.dat", sheet, col);
    uint8_t *hd = jobart_game_sheet(name, &w, &h), *px = hd ? pixpack_sheet(sheet, col, w, h) : NULL;
    if (hd) cut(kind, px ? px : hd, w, h, k[kind].x, k[kind].y, k[kind].w, k[kind].h);
    free(px); free(hd);
    if (kind == MS_OPEN && S.art[kind].px) for (int i = 0; i < S.art[kind].w * S.art[kind].h; i++) for (int c = 0; c < 3; c++) S.art[kind].px[i * 4 + c] /= 2;  /* (owner 12-28) */
}
int mapsign_there(int kind) {
    if (kind == MS_STAIRS || kind == MS_ARROW) return 1;
    if (!S.art[kind].read) read_art(kind);
    return S.art[kind].px != NULL;
}

static ov_canvas *keep(int kind, int dot, int w, int h) {
    if (S.n == KEPT) drop();
    ov_canvas c = {calloc((size_t)w * (size_t)h, 4), w, h, (size_t)w * (size_t)h * 4};
    if (!c.px) return NULL;
    S.kept[S.n].kind = kind; S.kept[S.n].dot = dot; S.kept[S.n].c = c;
    return &S.kept[S.n++].c;
}
static const ov_canvas *kept(int kind, int dot) { for (int i = 0; i < S.n; i++) if (S.kept[i].kind == kind && S.kept[i].dot == dot) return &S.kept[i].c; return NULL; }
static void fill(ov_canvas *c, int x, int y, int w, int h, uint32_t v) {
    for (int b = y < 0 ? 0 : y; b < y + h && b < c->h; b++) for (int a = x < 0 ? 0 : x; a < x + w && a < c->w; a++) memcpy(c->px + ((size_t)b * (size_t)c->w + (size_t)a) * 4, &v, 4);
}
/* a dark edge of one dot around everything that is solid */
static void edge(ov_canvas *c, int dot, uint32_t dark) {
    const size_t n = (size_t)c->w * (size_t)c->h;
    uint8_t *on = malloc(n);
    if (!on) return;
    for (size_t i = 0; i < n; i++) on[i] = c->px[i * 4 + 3] > 127;
    for (int y = 0; y < c->h; y++) for (int x = 0; x < c->w; x++) {
        const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
        if (on[i]) { c->px[i * 4 + 3] = 255; continue; }
        int near = 0;
        for (int b = -dot; b <= dot && !near; b++) for (int a = -dot; a <= dot && !near; a++) near = x + a >= 0 && y + b >= 0 && x + a < c->w && y + b < c->h && on[(size_t)(y + b) * (size_t)c->w + (size_t)(x + a)];
        if (near) memcpy(c->px + i * 4, &dark, 4); else c->px[i * 4 + 3] = 0;
    }
    free(on);
}
static const ov_canvas *drawn(int kind, int dot, const char *const *row, int w, int h, uint32_t light, uint32_t shade, uint32_t dark, int solid) {  /* solid: a dark plate, else only an edge */
    ov_canvas *c = keep(kind, dot, (w + 2) * dot, (h + 2) * dot);
    if (!c) return NULL;
    if (solid) fill(c, 0, 0, c->w, c->h, dark);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (row[y][x] != '.') fill(c, (x + 1) * dot, (y + 1) * dot, dot, dot, row[y][x] == 'c' ? shade : light);
    if (!solid) edge(c, dot, dark);
    return c;
}
const ov_canvas *mapsign_pic(int kind, int dot) {
    dot = dot < 1 ? 1 : dot;
    const ov_canvas *is = kept(kind, dot);
    if (is) return is;
    if (kind == MS_STAIRS) return drawn(kind, dot, k_stairs, 9, 9, 0xffa0f060u, 0xff68a828u, 0xff283808u, 1);
    if (kind == MS_ARROW) return drawn(kind, dot, k_arrow, 5, 3, 0xff38e8ffu, 0xff38e8ffu, 0xff003040u, 0);
    if (!mapsign_there(kind)) return NULL;
    const uint8_t *px = S.art[kind].px;
    const int sw = S.art[kind].w, sh = S.art[kind].h, w = (sw + 1) / 2 * dot, h = (sh + 1) / 2 * dot;
    ov_canvas *c = keep(kind, dot, w + 2 * dot, h + 2 * dot);
    if (!c) return NULL;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint8_t *o = c->px + ((size_t)(y + dot) * (size_t)c->w + (size_t)(x + dot)) * 4;
        if (!S.art[kind].fine) { memcpy(o, px + ((size_t)(y / dot * 2) * (size_t)sw + (size_t)(x / dot * 2)) * 4, 4); continue; }
        /* 1.2.0's own art: the mean of what lies below the dot (by its alpha), at least one of its dots wide */
        const float s = 2.f / (float)dot, r = (s > 1 ? s : 1) / 2, mx = ((float)x + .5f) * s, my = ((float)y + .5f) * s;
        float sum[4] = {0}, all = 0;
        for (int v = (int)floorf(my - r); (float)v < my + r; v++) for (int u = (int)floorf(mx - r); (float)u < mx + r; u++) {
            const float g = (fminf(mx + r, (float)u + 1) - fmaxf(mx - r, (float)u)) * (fminf(my + r, (float)v + 1) - fmaxf(my - r, (float)v));
            all += g;
            if (u < 0 || v < 0 || u >= sw || v >= sh || g <= 0) continue;
            const uint8_t *q = px + ((size_t)v * (size_t)sw + (size_t)u) * 4;
            for (int k = 0; k < 3; k++) sum[k] += g * (float)q[k] * (float)q[3] / 255;
            sum[3] += g * (float)q[3] / 255;
        }
        if (sum[3] > 0) { for (int k = 0; k < 3; k++) o[k] = (uint8_t)(fminf(sum[k] / sum[3], 255) + .5f); o[3] = (uint8_t)(sum[3] / all * 255 + .5f); }
    }
    edge(c, dot, 0xff140e10u);
    return c;
}
const ov_canvas *mapsign_number(int n, int dot) {
    dot = dot < 1 ? 1 : dot; n = n < 0 ? 0 : n > 999 ? 999 : n;
    const ov_canvas *is = kept(MS_KINDS + n, dot);
    if (is) return is;
    char s[8];
    const int l = snprintf(s, sizeof s, "%d", n), w = 6 * l - 1 + 6, h = 14;
    ov_canvas *c = keep(MS_KINDS + n, dot, w * dot, h * dot);
    if (!c) return NULL;
    fill(c, 0, 0, c->w, c->h, 0xffffffffu); fill(c, dot, dot, c->w - 2 * dot, c->h - 2 * dot, 0xff1c1010u);
    for (int i = 0; i < l; i++) for (int y = 0; y < 8; y++) for (int x = 0; x < 5; x++) if (k_digit[s[i] - '0'][y][x] == '#') fill(c, (3 + 6 * i + x) * dot, (3 + y) * dot, dot, dot, 0xffffffffu);
    return c;
}
void mapsign_put(ov_canvas *c, const ov_canvas *p, int x, int y) { mapsign_put_up(c, p, x, y, 0); }
void mapsign_put_up(ov_canvas *c, const ov_canvas *p, int x, int y, int up) {
    if (!p) return;
    for (int b = y < 0 ? -y : 0; b < p->h && y + b < c->h; b++) for (int a = x < 0 ? -x : 0; a < p->w && x + a < c->w; a++) {
        const uint8_t *q = p->px + ((size_t)(up ? p->h - 1 - b : b) * (size_t)p->w + (size_t)a) * 4;
        if (q[3]) memcpy(c->px + ((size_t)(y + b) * (size_t)c->w + (size_t)(x + a)) * 4, q, 4);
    }
}
