/* See mappic.h. */
#include "mappic.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mapview.h"
#include "par.h"
#include "../runtime/edgefill.h"
#include "../runtime/edgeload.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"
#include "../runtime/tilefill.h"

enum { SHEET = 512, CELL = 32, ACROSS = SHEET / CELL, DIM = 210 };  /* DIM of 256: the map a little darker than the marks on it */
static struct {
    const md_map *m;
    int src, state, next;            /* next: the sheet to be read; state as mappic_step */
    char id[PXSET_ID];
    unsigned key;
    struct { char name[24]; uint8_t *px; int pixel; } sheet[2];
    int dark; uint8_t past[3];       /* ends_dark, once a map */
    int again[8];                    /* mv_again, by layer */
    int t;                           /* the size of the tiles below */
    uint8_t *tile[2][256];           /* t x t, colours times their alpha */
} P;

static void tiles_free(void) { for (int s = 0; s < 2; s++) for (int i = 0; i < 256; i++) { free(P.tile[s][i]); P.tile[s][i] = NULL; } P.t = 0; }
void mappic_free(void) {
    tiles_free();
    for (int i = 0; i < 2; i++) free(P.sheet[i].px);
    memset(&P, 0, sizeof P);
}

void mappic_begin(const md_map *m, int src, const char *id) {
    const unsigned key = pixpack_example_key();
    if (src == PXS_ORIG || !id) id = "";
    if (P.m == m && P.src == src && P.key == key && !strcmp(P.id, id)) return;
    mappic_free();
    P.m = m; P.src = src; P.key = key;
    snprintf(P.id, sizeof P.id, "%s", id);
}

static int ends_dark(uint8_t c[3]);
int mappic_step(void) {
    if (P.state || !P.m) return P.m ? P.state : 2;
    while (P.next < 2 && P.m->set[P.next] < 0) P.next++;
    if (P.next < 2) {
        const int i = P.next++;
        int w = SHEET, h = SHEET;
        snprintf(P.sheet[i].name, sizeof P.sheet[i].name, "mc%d_%d", P.m->set[i], P.m->pal[i]);
        if (P.src != PXS_ORIG) P.sheet[i].px = pixpack_example(P.sheet[i].name, P.src, P.id, w, h, P.m->scen, P.m->id, P.m->set, P.m->pal);
        P.sheet[i].pixel = P.sheet[i].px != NULL;
        if (!P.sheet[i].px) {
            char file[32];
            snprintf(file, sizeof file, "%s.dat", P.sheet[i].name);
            P.sheet[i].px = jobart_game_sheet(file, &w, &h);
            if (P.sheet[i].px && (w != SHEET || h != SHEET)) { free(P.sheet[i].px); P.sheet[i].px = NULL; }
            if (P.sheet[i].px) tilefill_sheet(P.sheet[i].name, P.sheet[i].px, w, h, 4, NULL);
        }
        return 0;
    }
    P.dark = ends_dark(P.past);
    for (int l = 0; l < P.m->nlayers; l++) P.again[l] = mv_again(P.m, l);
    return P.state = P.sheet[0].px || P.sheet[1].px ? 1 : 2;
}

int mappic_fit(int cw, int ch, int w, int h) {
    if (cw <= 0 || ch <= 0) return 1;
    int t = w / cw < h / ch ? w / cw : h / ch;
    if (t >= 16 && t % 16 <= t / 12 && (P.sheet[0].pixel || P.sheet[1].pixel)) t -= t % 16;
    return t < 1 ? 1 : t > 96 ? 96 : t;
}

/* one tile in t x t dots: pixel art in whole steps dot by dot, all else as the mean of what a dot covers. Only its own 32 x 32: the neighbour on the sheet never shines in */
static const uint8_t *tile(int s, int i, int t) {
    if (P.tile[s][i]) return P.tile[s][i];
    uint8_t *o = malloc((size_t)t * (size_t)t * 4);
    if (!o) return NULL;
    const uint8_t *px = P.sheet[s].px + ((size_t)(i >> 4) * CELL * SHEET + (size_t)(i & 15) * CELL) * 4;
    const int whole = t == CELL || (P.sheet[s].pixel && t % 16 == 0);
    const float step = (float)CELL / (float)t;
    for (int y = 0; y < t; y++)
        for (int x = 0; x < t; x++) {
            uint8_t *q = o + ((size_t)y * (size_t)t + (size_t)x) * 4;
            if (whole) {
                const uint8_t *p = px + ((size_t)((2 * y + 1) * CELL / (2 * t)) * SHEET + (size_t)((2 * x + 1) * CELL / (2 * t))) * 4;
                for (int k = 0; k < 3; k++) q[k] = (uint8_t)((p[k] * p[3] + 127) / 255);
                q[3] = p[3];
                continue;
            }
            const float half = step > 1 ? step / 2 : .5f, cx = ((float)x + .5f) * step, cy = ((float)y + .5f) * step;
            const float x0 = fmaxf(cx - half, 0), x1 = fminf(cx + half, CELL), y0 = fmaxf(cy - half, 0), y1 = fminf(cy + half, CELL);
            float sum[4] = {0}, all = 0;
            for (int b = (int)y0; b < CELL && (float)b < y1; b++)
                for (int a = (int)x0; a < CELL && (float)a < x1; a++) {
                    const float g = (fminf(x1, (float)a + 1) - fmaxf(x0, (float)a)) * (fminf(y1, (float)b + 1) - fmaxf(y0, (float)b));
                    const uint8_t *p = px + ((size_t)b * SHEET + (size_t)a) * 4;
                    for (int k = 0; k < 3; k++) sum[k] += g * p[k] * p[3] / 255;
                    sum[3] += g * p[3];
                    all += g;
                }
            for (int k = 0; k < 4; k++) q[k] = (uint8_t)(sum[k] / all + .5f);
        }
    return P.tile[s][i] = o;
}

/* is a tile dark and even as it is drawn (the pixel art's empty tile is see-through, so black)? No tile: too. c = its colour, black if not */
static int dark(unsigned v, uint8_t c[3]) {
    memset(c, 0, 3);
    if (v >> 8 > 1 || !P.sheet[v >> 8].px) return 1;
    const uint8_t *px = P.sheet[v >> 8].px + ((size_t)(v >> 4 & 15) * CELL * SHEET + (size_t)(v & 15) * CELL) * 4;
    uint8_t first[3] = {0};
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < CELL; x++) {
            const uint8_t *p = px + ((size_t)y * SHEET + (size_t)x) * 4;
            uint8_t d[3];
            for (int k = 0; k < 3; k++) d[k] = (uint8_t)((p[k] * p[3] + 127) / 255);
            if (!x && !y) memcpy(first, d, 3);
            if (memcmp(d, first, 3) || d[0] > 48 || d[1] > 48 || d[2] > 48) return 0;
        }
    memcpy(c, first, 3);
    return 1;
}
/* how much of a tile is black as it is drawn, 0..CELL * CELL */
static int blacks(unsigned v) {
    if (v >> 8 > 1 || !P.sheet[v >> 8].px) return CELL * CELL;
    const uint8_t *px = P.sheet[v >> 8].px + ((size_t)(v >> 4 & 15) * CELL * SHEET + (size_t)(v & 15) * CELL) * 4;
    int n = 0;
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < CELL; x++) {
            const uint8_t *p = px + ((size_t)y * SHEET + (size_t)x) * 4;
            n += p[0] * p[3] <= 34 * 255 && p[1] * p[3] <= 34 * 255 && p[2] * p[3] <= 34 * 255;
        }
    return n;
}
/* does the map end in the dark, as caves and houses do? Then nobody sees where it ends, and past it all is of one colour (c). It does if its empty ground, the corner's
 * tile, is dark; or, where a house's wall stands in the corner, if the game draws a dark tile past it and a fifth of the map's outermost cells is black
 * (1.2.0, both looks: houses 23 % and more, all else 13 % and less). The game's tile 0 says nothing: mountains and woods have it, too */
static int ends_dark(uint8_t c[3]) {
    const md_map *m = P.m;
    if (!m->nlayers || m->layer[0].index) return dark(0xffff, c);
    const uint16_t *g = m->layer[0].cell;
    if (dark(g[0], c)) return 1;
    if (!m->outside || !dark(m->outside, c)) return 0;
    long n = 0, all = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x += y && y < m->h - 1 && m->w > 1 ? m->w - 1 : 1) { n += blacks(g[(size_t)y * (size_t)m->w + (size_t)x]); all += CELL * CELL; }
    if (5 * n >= all) return 1;
    memset(c, 0, 3);
    return 0;
}
int mappic_dark(void) { return P.state != 1 || P.dark; }
/* sea, grass, trees: the ground goes on past the map to the picture's edge. As the wide view has it (edgeload.h), else as it is at the edge, else
 * the tile the game itself draws there (often one that has nothing to do with the map: rock around an island), if it is one that can be seen (not lost) */
static unsigned past(int l, const uint16_t *cell, int cx, int cy, int lost) {
    const md_map *m = P.m;
    if (P.again[l] & 1) cx = (cx % m->w + m->w) % m->w;  /* the game begins the map again there, and it fits together */
    if (P.again[l] & 2) cy = (cy % m->h + m->h) % m->h;
    if (cx >= 0 && cy >= 0 && cx < m->w && cy < m->h) return cell[(size_t)cy * (size_t)m->w + (size_t)cx];
    const int upper = m->layer[l].index > 0, right = cx >= m->w, low = cy >= m->h, side = right || cx < 0, ends = low || cy < 0;
    uint32_t v = 0;
    int go = 0;  /* 1 = a corner's tile that is no ground: not carried on */
    if (!upper && ((side && (cy <= 0 || cy >= m->h - 1)) || (ends && (cx <= 0 || cx >= m->w - 1))) && mv_odd(cell, m->w, m->h, cx >= m->w - 1, cy >= m->h - 1)) go = 1;
    if (!go && edge_cell(m->scen, m->id, m->layer[l].index, m->w, m->h, cx, cy, m->set[0], m->set[1], &v) == 1) return v;
    if (upper) return 0;
    if (!go && edge_kept(m->scen, m->id, ends ? low ? EF_B : EF_T : right ? EF_R : EF_L)) return m->outside;
    go = mv_carry(cell, m->w, m->h, cx, cy);
    if (go >= 0) return (unsigned)go;
    return lost ? cell[(size_t)(cy < 0 ? 0 : low ? m->h - 1 : cy) * (size_t)m->w + (size_t)(cx < 0 ? 0 : right ? m->w - 1 : cx)] : m->outside;
}

typedef struct { uint8_t *out; int w, h, t, ox, oy, cx0, cy0, nx, ny; uint16_t *cell; } draw_t;  /* cell: the tiles of the picture, nx x ny a layer; NO_TILE = nothing there */
enum { NO_TILE = 0xffff };
static void draw_rows(void *user, int from, int to) {  /* rows from .. to - 1 of the picture (par_rows): only reads the cells and the tiles, all made before */
    const draw_t *const dr = user;
    const md_map *m = P.m;
    uint8_t *const out = dr->out;
    const int w = dr->w, t = dr->t, ox = dr->ox, oy = dr->oy;
    const uint8_t *c = P.past;
    for (int i = from * w; i < to * w; i++) { memcpy(out + (size_t)i * 4, c, 3); out[(size_t)i * 4 + 3] = 255; }
    if (!dr->cell) return;
    for (int y = -oy > from ? -oy : from; y < to && y < m->h * t - oy; y++)  /* behind see-through ground: black */
        for (int x = ox < 0 ? -ox : 0; x < w && x < m->w * t - ox; x++) memset(out + ((size_t)y * (size_t)w + (size_t)x) * 4, 0, 3);
    const uint16_t *v = dr->cell;
    for (int l = 0; l < m->nlayers; l++)
        for (int j = 0; j < dr->ny; j++) {
            const int y = (dr->cy0 + j) * t - oy, y0 = y < from ? from - y : 0, y1 = y + t > to ? to - y : t;
            if (y0 >= y1) { v += dr->nx; continue; }
            for (int i = 0; i < dr->nx; i++, v++) {
                const uint8_t *q = *v == NO_TILE ? NULL : P.tile[*v >> 8][*v & 255];
                if (!q) continue;
                const int x = (dr->cx0 + i) * t - ox, x0 = x < 0 ? -x : 0, x1 = x + t > w ? w - x : t;
                for (int b = y0; b < y1; b++) {
                    uint8_t *d = out + ((size_t)(y + b) * (size_t)w + (size_t)(x + x0)) * 4;
                    const uint8_t *p = q + ((size_t)b * (size_t)t + (size_t)x0) * 4;
                    for (int a = x0; a < x1; a++, d += 4, p += 4) {
                        if (p[3] == 255) { memcpy(d, p, 3); continue; }
                        if (p[3]) for (int k = 0; k < 3; k++) { const int u = p[k] + (d[k] * (255 - p[3]) + 127) / 255; d[k] = (uint8_t)(u > 255 ? 255 : u); }
                    }
                }
            }
        }
    for (int i = from * w; i < to * w; i++) for (int k = 0; k < 3; k++) out[(size_t)i * 4 + (size_t)k] = (uint8_t)(out[(size_t)i * 4 + (size_t)k] * DIM >> 8);
}
typedef struct { int t, n; uint16_t v[512]; } todo_t;
static void make_tiles(void *user, int from, int to) { const todo_t *const d = user; for (int i = from; i < to; i++) tile(d->v[i] >> 8, d->v[i] & 255, d->t); }
static int cells(int first, int o, int t, int most, int size, int end) {  /* how many from `first` on lie in the picture */
    int n = 0;
    while ((first + n < most || !end) && (first + n) * t - o < size) n++;
    return n;
}
void mappic_draw(uint8_t *out, int w, int h, int t, int ox, int oy, const uint16_t *const *live) {
    const md_map *m = P.m;
    const int end = mappic_dark();
    draw_t d = {.out = out, .w = w, .h = h, .t = t, .ox = ox, .oy = oy};
    if (P.state == 1 && t >= 1) {
        static todo_t todo;
        uint8_t want[2][256] = {{0}}, none[3];
        const int lost = dark(m->outside, none);
        if (P.t != t) { tiles_free(); P.t = t; }
        d.cx0 = end ? ox > 0 ? ox / t : 0 : (int)floorf((float)ox / (float)t); d.cy0 = end ? oy > 0 ? oy / t : 0 : (int)floorf((float)oy / (float)t);
        d.nx = cells(d.cx0, ox, t, m->w, w, end); d.ny = cells(d.cy0, oy, t, m->h, h, end);
        uint16_t *to = d.cell = malloc(((size_t)d.nx * (size_t)d.ny * (size_t)m->nlayers + 1) * sizeof *d.cell);
        todo.t = t; todo.n = 0;
        for (int l = 0; to && l < m->nlayers; l++) {
            const uint16_t *cell = live && live[l] ? live[l] : m->layer[l].cell;
            for (int cy = d.cy0; cy < d.cy0 + d.ny; cy++)
                for (int cx = d.cx0; cx < d.cx0 + d.nx; cx++) {
                    const int in = cx >= 0 && cy >= 0 && cx < m->w && cy < m->h;
                    const unsigned v = in ? cell[(size_t)cy * (size_t)m->w + (size_t)cx] : past(l, cell, cx, cy, lost), s = v >> 8;
                    const int no = s > 1 || !P.sheet[s].px || (m->layer[l].index && !(v & 255));
                    *to++ = no ? NO_TILE : (uint16_t)v;
                    if (no || P.tile[s][v & 255] || want[s][v & 255]) continue;
                    want[s][v & 255] = 1;
                    todo.v[todo.n++] = (uint16_t)v;
                }
        }
        par_rows(todo.n, 4, make_tiles, &todo);
    }
    par_rows(h, 32, draw_rows, &d);
    free(d.cell);
}
