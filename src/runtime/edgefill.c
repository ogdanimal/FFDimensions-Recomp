/* edgefill (B82): C port of tools/datafiles/edgefill.py. Step numbers are those of docs/decomp/B80-EDGE-FILL.md section 3.
 * Every "most common" is the highest count, and among equal counts the value first seen in scan order (the counters keep their
 * entries in the order they were first counted). Scan order: scenarios, maps in mpkh order, layers, rows, cells, L R T B. */
#include "edgefill.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../third_party/stb/stb_image.h"  /* the implementation is jni.c's (the test program provides its own) */

#define DIRN 4
static const int k_dx[DIRN] = {-1, 1, 0, 0}, k_dy[DIRN] = {0, 0, -1, 1};
static const int k_opp[DIRN] = {EF_R, EF_L, EF_B, EF_T};
static const char k_side[DIRN + 1] = "LRTB";

/* ---- hash map: 64-bit key -> int, insert or find ---- */
typedef struct { uint64_t *key; int *val; uint32_t cap, n; } hmap;

static uint64_t mix(uint64_t x) {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull; x ^= x >> 27; x *= 0x94d049bb133111ebull; return x ^ (x >> 31);
}
/* keys are stored + 1 so that 0 means a free slot */
static int hm_get(const hmap *m, uint64_t key) {
    if (!m->cap) return -1;
    for (uint32_t i = (uint32_t)mix(key) & (m->cap - 1);; i = (i + 1) & (m->cap - 1)) {
        if (!m->key[i]) return -1;
        if (m->key[i] == key + 1) return m->val[i];
    }
}
static int hm_put(hmap *m, uint64_t key, int val) {  /* the key must be absent; 0 = no memory */
    if ((m->n + 1) * 2 > m->cap) {
        uint32_t cap = m->cap ? m->cap * 2 : 1024;
        uint64_t *k = calloc(cap, sizeof *k);
        int *v = malloc(cap * sizeof *v);
        if (!k || !v) { free(k); free(v); return 0; }
        for (uint32_t i = 0; i < m->cap; i++) {
            if (!m->key[i]) continue;
            uint32_t j = (uint32_t)mix(m->key[i] - 1) & (cap - 1);
            while (k[j]) j = (j + 1) & (cap - 1);
            k[j] = m->key[i]; v[j] = m->val[i];
        }
        free(m->key); free(m->val);
        m->key = k; m->val = v; m->cap = cap;
    }
    uint32_t i = (uint32_t)mix(key) & (m->cap - 1);
    while (m->key[i]) i = (i + 1) & (m->cap - 1);
    m->key[i] = key + 1; m->val[i] = val; m->n++;
    return 1;
}
static void hm_free(hmap *m) { free(m->key); free(m->val); memset(m, 0, sizeof *m); }

/* ---- counters: key -> values with counts, in first-seen order ---- */
typedef struct { uint16_t v; uint32_t c; } entry;
typedef struct { entry *e; int n, cap, last; uint32_t total; } counter;
typedef struct { hmap ix; counter *c; int n, cap; } counters;

static int cnt_add(counters *s, uint64_t key, uint16_t v) {
    int i = hm_get(&s->ix, key);
    if (i < 0) {
        if (s->n == s->cap) {
            int cap = s->cap ? s->cap * 2 : 1024;
            counter *c = realloc(s->c, (size_t)cap * sizeof *c);
            if (!c) return 0;
            s->c = c; s->cap = cap;
        }
        i = s->n++;
        memset(&s->c[i], 0, sizeof s->c[i]);
        if (!hm_put(&s->ix, key, i)) return 0;
    }
    counter *c = &s->c[i];
    c->total++;
    if (c->last < c->n && c->e[c->last].v == v) { c->e[c->last].c++; return 1; }
    for (int k = 0; k < c->n; k++)
        if (c->e[k].v == v) { c->e[k].c++; c->last = k; return 1; }
    if (c->n == c->cap) {
        int cap = c->cap ? c->cap * 2 : 4;
        entry *e = realloc(c->e, (size_t)cap * sizeof *e);
        if (!e) return 0;
        c->e = e; c->cap = cap;
    }
    c->e[c->n].v = v; c->e[c->n].c = 1; c->last = c->n++;
    return 1;
}
static const counter *cnt_get(const counters *s, uint64_t key) {
    int i = hm_get(&s->ix, key);
    return i < 0 ? NULL : &s->c[i];
}
static const entry *cnt_top(const counter *c, int skip_empty) {  /* most common entry, first seen among equals */
    const entry *best = NULL;
    for (int k = 0; c && k < c->n; k++)
        if (!(skip_empty && c->e[k].v == EF_EMPTY) && (!best || c->e[k].c > best->c)) best = &c->e[k];
    return best;
}
static void cnt_free(counters *s) {
    for (int i = 0; i < s->n; i++) free(s->c[i].e);
    free(s->c); hm_free(&s->ix); memset(s, 0, sizeof *s);
}

/* ---- the data ---- */
typedef struct { uint8_t index, rec[7]; uint16_t *cell, *key; } layer;
typedef struct {
    int sc, id, w, h, far, view3d, nlayers;
    uint16_t outside;
    uint8_t kept;  /* sides left as the game draws them (k_fallback) */
    uint8_t recipe;
    uint8_t sky;   /* a moving sky is drawn behind the whole view, wherever the map draws nothing */
    int8_t set[2];
    uint8_t pal[2];
    layer *layers;
} map_t;

/* per tile of a sheet: what steps 5 and 7 need of its art */
typedef struct { uint16_t opaque, border[DIRN], dark; uint32_t red, blue, o_r, o_g, o_b; uint8_t ok; } art;

typedef struct { uint16_t s0; uint8_t outdoor, side, layer, cls, how, action, nchain; int sc, id, x, y, run; uint16_t tile, chain[4]; uint8_t loop; double share; int zero_share; } objrow;
typedef struct { uint8_t set, side, layer, how, strong, p, bw, bh, n; int sc, id, line, maps; uint16_t edge, fill[8]; } fillrow;
typedef struct { uint8_t set, w, h; int maps; uint16_t cell[16]; } block_t;

enum { CLS_OBJECT, CLS_WALL, CLS_PAIR, CLS_BASE };
enum { HOW_CONTEXT, HOW_TILE, HOW_NONE, HOW_REPEATS, HOW_PAIR, HOW_BASE };
enum { FILL_EMPTY, FILL_OWN, FILL_BLOCK, FILL_CONTEXT, FILL_EDGE, FILL_GAME, FILL_NONE, FILL_BUILT, FILL_CLIFF, FILL_RECIPE, FILL_END, FILL_SHORE, FILL_FOREST,
       FILL_DOWN, FILL_SIDE, FILL_BAND, FILL_GROUND };

/* ---- a great ship on two maps, each cut off straight through its deck (owner, 12-28): its missing rows are parts of the same ship elsewhere. A rectangle past the
 * edge (map, layer, columns, rows) shows a rectangle of a map of that chapter (from, layer, column, row, width, height), side by side as often as it fits; a later
 * line goes over an earlier one. Only what is drawn: where one can walk, the events and the camera stay. The sky below is not touched ---- */
typedef struct { uint16_t map; int8_t layer, x0, x1, y0, y1; uint16_t from; int8_t fl, fx, fy, fw, fh, sc; } copy_t;  /* sc: the chapter, mostly 0 */
enum { FAR = 24 };  /* rows past the edge: more than any view shows */
static const copy_t k_copy[] = {
    /* the bow's upper end, from the same ship on the ground: six rows, then its cannon and its deck go on */
    {2601, 1, 10, 24, -6, -1, 2600, 0, 4, 0, 15, 6}, {2601, 1, 9, 9, -6, -1, 2600, 1, 3, 0, 1, 6}, {2601, 1, 25, 25, -6, -1, 2600, 1, 19, 0, 1, 6},
    {2601, 2, 10, 24, -6, -1, 2600, 1, 4, 0, 15, 6},
    {2601, 1, 10, 24, -FAR, -7, 2600, 0, 4, 0, 15, 1}, {2601, 1, 9, 9, -FAR, -7, 2600, 1, 3, 0, 1, 1}, {2601, 1, 25, 25, -FAR, -7, 2600, 1, 19, 0, 1, 1},
    {2601, 2, 17, 17, -7, -7, 2603, 1, 8, 25, 1, 1}, {2601, 2, 17, 17, -8, -8, 2603, 2, 8, 24, 1, 1},
    /* the stern's lower end: a row of deck, then as the same map ends its two upper bays: railing, windows, deck */
    {2603, 1, 4, 28, 29, 29, 2603, 1, 4, 27, 25, 1}, {2603, 1, 6, 14, 29, 29, 2603, 1, 9, 16, 1, 1}, {2603, 1, 18, 26, 29, 29, 2603, 1, 9, 16, 1, 1}, {2603, 1, 16, 16, 29, 29, 2603, 1, 6, 28, 1, 1},
    {2603, 1, 4, 6, 30, 33, 2603, 1, 6, 17, 3, 4}, {2603, 1, 7, 13, 30, 33, 2603, 1, 9, 17, 1, 4}, {2603, 1, 14, 15, 30, 33, 2603, 1, 12, 17, 2, 4},
    {2603, 1, 16, 16, 30, 31, 2603, 1, 16, 16, 1, 1}, {2603, 1, 16, 16, 32, 33, 2603, 1, 16, 21, 1, 1},
    {2603, 1, 17, 18, 30, 33, 2603, 1, 19, 17, 2, 4}, {2603, 1, 19, 25, 30, 33, 2603, 1, 22, 17, 1, 4}, {2603, 1, 26, 28, 30, 33, 2603, 1, 24, 17, 3, 4},
    {2603, 1, 5, 27, 34, 28 + FAR, 2603, 1, 16, 21, 1, 1}, {2603, 1, 6, 26, 36, 36, 2603, 1, 8, 22, 1, 1},
    {2603, 1, 4, 4, 34, 28 + FAR, 2600, 1, 3, 7, 1, 2}, {2603, 1, 28, 28, 34, 28 + FAR, 2600, 1, 19, 7, 1, 2},
    /* an underground lake cut off at the left edge (owner's sheet 12-29): rock, water and the shore below go on; what is black stays black */
    {520, 0, -FAR, -1, 2, 19, 520, 0, 0, 2, 4, 18, 4}, {520, 0, -FAR, -1, 20, 20, 520, 0, 0, 19, 1, 1, 4},
    {520, 2, -FAR, -1, 19, 19, 520, 2, 0, 18, 1, 1, 4}, {520, 2, -FAR, -1, 20, 20, 520, 2, 1, 19, 2, 1, 4},  /* one row below the shore's last step */
    /* the land behind the tower moves at half speed and ends at the left: black there in a 32:9 window (M, 12-29). The mountains repeat every three tiles, forest and meadow go
     * on as they end; a tree, a river or a forest's corner at the edge becomes meadow */
#define LAND(map, hills, rows) {map, 0, -FAR, -1, 0, hills, map, 0, 0, 0, 3, hills + 1}, {map, 0, -FAR, -1, hills + 1, rows - 1, map, 0, 0, hills + 1, 1, rows - 1 - hills}
#define MEADOW(map, y0, y1, green) {map, 0, -FAR, -1, y0, y1, map, 0, 0, green, 1, 1}
    LAND(1803, 5, 66), MEADOW(1803, 15, 18, 9), MEADOW(1803, 24, 25, 9), MEADOW(1803, 58, 59, 9),
    LAND(1853, 5, 66), MEADOW(1853, 15, 18, 9), MEADOW(1853, 24, 25, 9), MEADOW(1853, 58, 59, 9),
    LAND(2405, 6, 32), MEADOW(2405, 23, 24, 10), MEADOW(2405, 26, 29, 10), LAND(2455, 6, 32), MEADOW(2455, 23, 24, 10), MEADOW(2455, 26, 29, 10),
#undef LAND
#undef MEADOW
    /* the clearing in the wood of 0:100: the same clearing goes on downward on 2900 (its row 4 is our row 21). Trees that are one row further on 2900 end as their neighbours, and
     * so does the bush */
    {100, 0, 0, 26, 21, 42, 2900, 0, 0, 4, 27, 22}, {100, 1, 0, 26, 21, 42, 2900, 1, 0, 4, 27, 22},
    {100, 0, 2, 5, 21, 24, 2900, 0, 0, 4, 2, 4}, {100, 0, 12, 14, 21, 22, 2900, 0, 12, 5, 3, 2}, {100, 0, 15, 15, 21, 21, 2900, 0, 12, 6, 1, 1},
    {100, 0, -FAR, -1, 21, 42, 2900, 0, 0, 4, 2, 22}, {100, 1, -FAR, -1, 21, 42, 2900, 1, 0, 4, 2, 22}, {100, 0, 27, 26 + FAR, 21, 42, 2900, 0, 25, 4, 2, 22},
    /* Harmonia in a scene: the town as one walks through it (1700) has four rows more above and fifteen below */
#define TOWN(l) {1710, l, 0, 53, -4, -1, 1700, l, 0, 0, 54, 4}, {1710, l, 0, 53, 21, 35, 1700, l, 0, 25, 54, 15}
    TOWN(0), TOWN(1), TOWN(2),
#undef TOWN
    /* pillars of rock over a moving sky, climbed by a ladder from one map to the next, cut off at the lower and the upper edge: they go straight on, their rock repeats every two rows */
    {2301, 1, 0, 26, 39, 38 + FAR, 2301, 1, 0, 37, 27, 2, 12}, {2300, 1, 0, 26, -FAR, -1, 2300, 1, 0, 0, 27, 2, 12},
    /* the graves in the wood of 5:10: the bush ends as the one further up, the wood's two edges go straight on as they are further up */
    {10, 0, 5, 10, 21, 20 + FAR, 10, 0, 7, 5, 1, 1, 5}, {10, 0, 7, 7, 21, 21, 10, 0, 5, 15, 1, 1, 5}, {10, 0, 8, 9, 21, 21, 10, 0, 7, 16, 1, 1, 5}, {10, 0, 10, 10, 21, 21, 10, 0, 8, 16, 1, 1, 5},
    {10, 0, 4, 4, 21, 20 + FAR, 10, 0, 4, 11, 1, 2, 5}, {10, 1, 4, 4, 21, 20 + FAR, 10, 1, 4, 11, 1, 2, 5},
    {10, 0, 11, 12, 21, 20 + FAR, 10, 0, 12, 12, 2, 2, 5}, {10, 1, 11, 12, 21, 20 + FAR, 10, 1, 12, 12, 2, 2, 5},
};
static const struct { uint8_t sc; uint16_t id; uint8_t w, h; } k_copied[] = {{0, 2601, 36, 31}, {0, 2603, 33, 29}, {4, 520, 36, 25}, {0, 1803, 49, 66}, {0, 1853, 49, 66}, {0, 2405, 53, 32}, {0, 2455, 53, 32},
    {0, 100, 27, 21}, {0, 1710, 54, 21}, {5, 10, 28, 21}, {12, 2301, 27, 39}, {12, 2300, 27, 45}};  /* the maps it is for, as they are expected */
static int copy_map(int sc, int id) {
    for (size_t i = 0; i < sizeof k_copied / sizeof *k_copied; i++) if (k_copied[i].sc == sc && k_copied[i].id == id) return (int)i;
    return -1;
}
enum { COPIES = sizeof k_copy / sizeof *k_copy };

struct ef_tables {
    objrow *obj; int nobj, capobj;
    fillrow *fill; int nfill, capfill;
    block_t *block; int nblock, capblock;
    ef_chain *chain;                 /* the complete rows, for the lookups */
    ef_fill *line;                   /* parallel to fill */
    hmap obj_ix, fill_ix, back_ix;
    ef_fill *close;                  /* built tile + side -> the tiles that finish it (corners) */
    int nclose, capclose;
    hmap close_ix, ground_ix;        /* map -> the ground beside its buildings */
    hmap recipe_ix;
    hmap kept_ix;                    /* map -> the sides left as the game draws them */
    hmap open_ix;                    /* maps with a moving sky: edge cells without any tile (obj_key, layer 0); past them the sky goes on */
    hmap sky_ix;                     /* map -> its rows of sky above the background layer (sky_above), SKY_UP rows of w keys at sky + the value */
    uint16_t *sky; int nsky, capsky;
    uint16_t *copied[COPIES];        /* k_copy's tiles, fw x fh; NULL = that map is not as expected */
    hmap partial_ix, stack_ix;       /* built tiles with see-through parts; map -> its ground layer << 8 | next scrolling layer */
};

typedef struct {
    const ef_files *fs;
    const ef_config *cfg;
    map_t *maps; int nmaps, capmaps;
    art **sheet; int nsheet, capsheet;
    hmap sheet_ix, home_ix;          /* (set, palette) -> sheet; (set, index) -> palette of the first map using the tile */
    counters nb, nb2, ctx;
    hmap done;                       /* edge cells that have an object row */
    uint8_t face[65536 / 8];         /* B85: tiles that are cliff faces */
    ef_tables *t;
    hmap green_ix;       /* tile -> it is grass or forest (green_ground) */
    int failed;
} build;

#define GROW(arr, n, cap) \
    ((n) < (cap) || grow((void **)&(arr), &(cap), sizeof *(arr)))
static int grow(void **arr, int *cap, size_t size) {
    int c = *cap ? *cap * 2 : 64;
    void *p = realloc(*arr, (size_t)c * size);
    if (!p) return 0;
    *arr = p; *cap = c;
    return 1;
}

/* ---- B84: built things (houses, roofs, doors, garden beds, fences) must not grow into the margin. Which tiles those are was judged
 * by eye on the sheets; rectangles {first row, last row, first column, last column}, per sheet layout ---- */
/* group: a structure is finished with tiles of its own group (0 buildings, then beds, fences, shadows) */
typedef struct { uint8_t r0, r1, c0, c1, group; } rect;
#define SHADOW {0, 0, 2, 3, 3}  /* paving with a building's shadow on it */
static const rect k_town[] = {{0, 2, 7, 10, 0}, {8, 10, 0, 11, 0}, {11, 13, 0, 5, 0}, {5, 7, 0, 4, 1}, {7, 7, 13, 15, 1}, {11, 15, 11, 15, 2}, SHADOW};
static const rect k_snow_town[] = {{0, 2, 7, 10, 0}, {8, 11, 0, 7, 0}, {12, 13, 0, 5, 0}, {8, 10, 9, 12, 0}, {4, 5, 10, 15, 1},
                                   {11, 15, 11, 15, 2}, SHADOW};
static const rect k_village[] = {{5, 11, 0, 6, 0}, {6, 11, 7, 10, 0}, {6, 8, 11, 15, 0}, {11, 15, 7, 11, 0}, {10, 12, 11, 12, 1},
                                 {13, 15, 12, 13, 1}, {4, 5, 14, 15, 1}};
static const rect k_log[] = {{6, 11, 0, 5, 0}, {8, 11, 6, 7, 0}, {7, 9, 8, 11, 0}, {10, 12, 11, 12, 1}, {13, 15, 12, 13, 1}, {4, 5, 14, 15, 1}};
static const rect k_thatch[] = {{6, 10, 0, 4, 0}, {7, 11, 5, 7, 0}, {7, 10, 8, 9, 0}, {6, 9, 10, 12, 0}, {9, 12, 14, 15, 0},
                                {11, 11, 0, 2, 1}, {10, 12, 11, 12, 2}, {13, 15, 12, 13, 2}, {4, 5, 14, 15, 2}};
#define SHEET(set, a) {set, (int)(sizeof(a) / sizeof(a)[0]), a}
static const struct { int set, n; const rect *r; } k_built[] = {
    SHEET(2, k_town), SHEET(67, k_town), SHEET(51, k_snow_town), SHEET(13, k_village), SHEET(15, k_village), SHEET(28, k_village),
    SHEET(70, k_village), SHEET(24, k_log), SHEET(58, k_log), SHEET(74, k_log), SHEET(75, k_log), SHEET(26, k_thatch)};

static int built(uint16_t key) {  /* 0, or 1 + the tile's group */
    if (key == EF_EMPTY) return 0;
    int set = key >> 8, index = key & 255, row = index >> 4, col = key & 15;
    /* inside a marked rectangle but ordinary ground: the bed's middle and the grass beside it */
    if ((set == 2 || set == 67) && (index == 0x53 || index == 0x54 || index == 0x61 || index == 0x63 || index == 0x64)) return 0;
    /* B90b (0-2200): set 13's thicket (a 5 x 3 block of ferns, sheet rows 3-5, columns 0-4) has its bottom corner pieces inside the
     * village's building rectangle; they are ground (as built they made the thicket's middle the map's "paving") */
    if ((set == 13 || set == 15 || set == 28 || set == 70) && (index == 0x50 || index == 0x51 || index == 0x53 || index == 0x54)) return 0;  /* B92: sister sheets */
    for (size_t i = 0; i < sizeof k_built / sizeof k_built[0]; i++) {
        if (k_built[i].set != set) continue;
        for (int j = 0; j < k_built[i].n; j++) {
            const rect *r = &k_built[i].r[j];
            if (row >= r->r0 && row <= r->r1 && col >= r->c0 && col <= r->c1) return 1 + r->group;
        }
    }
    return 0;
}

/* ---- sheets (steps 5 and 7): decode once, keep only the per-tile facts ---- */
static uint32_t le16(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8); }
#define ICP_MAX_SIDE 4096  /* = ffdimg.ICP_MAX_SIDE */

/* ffdimg.load: INP / PNG = the pixels; ICP = a palette and indices packed in the pixels of a PNG */
static uint8_t *decode_sheet(const uint8_t *d, size_t len, int *width, size_t *bytes) {
    int w, h, n;
    if (len > 4 && !memcmp(d, "INP", 3)) { d += 4; len -= 4; }
    else if (len > 12 && !memcmp(d, "ICP", 3)) {
        int tw = (int)le16(d + 8), th = (int)le16(d + 10);
        uint8_t *px = stbi_load_from_memory(d + 12, (int)(len - 12), &w, &h, &n, 4);
        /* a damaged header must not ask for gigabytes: the shipped ICPs are at most 1024 x 1024 (map sheets 512 x 512) */
        if (!px || tw <= 0 || th <= 0 || tw > ICP_MAX_SIDE || th > ICP_MAX_SIDE) { if (px) stbi_image_free(px); return NULL; }
        size_t pn = (size_t)w * h * 3, total = (size_t)tw * th;
        uint8_t *pay = malloc(pn ? pn : 1), *out = malloc(total * 4);
        if (pay && out) {
            for (size_t i = 0; i < (size_t)w * h; i++) { pay[i * 3] = px[i * 4 + 2]; pay[i * 3 + 1] = px[i * 4 + 1]; pay[i * 3 + 2] = px[i * 4]; }
            for (size_t i = 0; i < total; i++) {
                size_t v = 1028 + i < pn ? pay[1028 + i] : 0, at = 4 + v * 4;
                for (int k = 0; k < 4; k++) out[i * 4 + k] = at + k < pn ? pay[at + k] : 0;
            }
        }
        free(pay); stbi_image_free(px);
        if (!pay) { free(out); return NULL; }
        *width = tw; *bytes = total * 4;
        return out;
    }
    uint8_t *px = stbi_load_from_memory(d, (int)len, &w, &h, &n, 4);
    if (!px) return NULL;
    uint8_t *out = malloc((size_t)w * h * 4);
    if (out) memcpy(out, px, (size_t)w * h * 4);
    stbi_image_free(px);
    *width = w; *bytes = (size_t)w * h * 4;
    return out;
}

static const art *sheet_art(build *b, int set, int pal) {  /* 256 entries, or NULL if the sheet is absent */
    uint64_t k = (uint64_t)(set & 255) << 8 | (uint64_t)pal;
    int i = hm_get(&b->sheet_ix, k);
    if (i >= 0) return b->sheet[i];
    char name[32];
    snprintf(name, sizeof name, "mc%d_%d.dat", set & 255, pal);
    size_t len = 0, bytes = 0;
    uint8_t *file = b->fs->read(b->fs->u, name, &len), *px = NULL;
    int width = 0;
    if (file) px = decode_sheet(file, len, &width, &bytes);
    free(file);
    art *a = NULL;
    if (px) {
        a = calloc(256, sizeof *a);
        for (int t = 0; a && t < 256; t++) {
            size_t sx = (size_t)(t & 15) * 32, sy = (size_t)(t >> 4) * 32;
            if (((sy + 31) * width + sx + 32) * 4 > bytes) continue;
            a[t].ok = 1;
            for (int y = 0; y < 32; y++) {
                const uint8_t *row = px + ((sy + y) * width + sx) * 4;
                for (int x = 0; x < 32; x++) {
                    int on = row[x * 4 + 3] > 127;
                    a[t].opaque += (uint16_t)on;
                    a[t].red += row[x * 4]; a[t].blue += row[x * 4 + 2];
                    if (on) {
                        a[t].o_r += row[x * 4]; a[t].o_g += row[x * 4 + 1]; a[t].o_b += row[x * 4 + 2];
                        a[t].dark += (uint16_t)((row[x * 4] * 3 + row[x * 4 + 1] * 6 + row[x * 4 + 2]) / 10 < 90);
                    }
                    if (x == 0) a[t].border[EF_L] += (uint16_t)on;
                    if (x == 31) a[t].border[EF_R] += (uint16_t)on;
                    if (y == 0) a[t].border[EF_T] += (uint16_t)on;
                    if (y == 31) a[t].border[EF_B] += (uint16_t)on;
                }
            }
        }
        free(px);
    }
    if (!GROW(b->sheet, b->nsheet, b->capsheet) || !hm_put(&b->sheet_ix, k, b->nsheet)) { free(a); b->failed = 1; return NULL; }
    b->sheet[b->nsheet++] = a;
    return a;
}

static uint16_t key_of(const map_t *m, uint16_t c) {  /* step 2 */
    if (!c || (c >> 8) > 1) return EF_EMPTY;
    int s = m->set[c >> 8];
    return s < 0 ? EF_EMPTY : (uint16_t)((s & 255) << 8 | (c & 255));
}

static const art *tile_art(build *b, const map_t *m, uint16_t key) {  /* step 5: the map's own palette of that set, else the first seen */
    static const art none;
    int set = key >> 8, pal = -1;
    for (int i = 0; i < 2 && pal < 0; i++)
        if (m->set[i] >= 0 && (m->set[i] & 255) == set) pal = m->pal[i];
    if (pal < 0) pal = hm_get(&b->home_ix, key);
    const art *a = pal < 0 ? NULL : sheet_art(b, set, pal);
    return a && a[key & 255].ok ? &a[key & 255] : &none;
}

/* ---- B85: cliff faces (their art: mostly dark, not green) are closed at the left / right edges, then ground follows ---- */
static int is_face(const build *b, uint16_t k) { return k != EF_EMPTY && (b->face[k >> 3] >> (k & 7) & 1); }
static void find_faces(build *b) {
    static const int k_sets[] = {5, 9, 40};
    for (int s = 0; s < 3; s++)
        for (int index = 0; index < 256; index++) {
            uint16_t k = (uint16_t)(k_sets[s] << 8 | index);
            int pal = hm_get(&b->home_ix, k);
            const art *a = pal < 0 ? NULL : sheet_art(b, k_sets[s], pal);
            if (!a || !a[index].ok) continue;
            const art *t = &a[index];
            /* teal in the brown-rock sets is a mountain range (14-500's band, owner 12-14), not a face; set 40's crystal is teal */
            if (t->opaque > 512 && t->dark * 100 > t->opaque * 45 && !(t->o_g > t->o_r && t->o_g > t->o_b) &&
                !(k_sets[s] != 40 && t->o_b > t->o_r && t->o_g > t->o_r)) b->face[k >> 3] |= (uint8_t)(1 << (k & 7));
        }
}

/* maps (and sides) the rules do not get right: they keep the game's own outside, our choice (owner 12-14). A map with the same
 * ground layer and sheets in another scenario is treated the same. Bits: 1 << side */
static const struct { int sc, id, sides; } k_fallback[] = {
    {7, 301, 15}, {7, 381, 15}, {15, 400, 1 << EF_T},
    /* castles whose walls the fill took apart (owner 12-27, 0-600: a block of roof in the ground beside the canal's gate): 0-600 has plain ground there; its top stays
     * filled (the lake goes on). 9-720 / 726 / 729: single strips of wall in the sky and in their other copies 9-770 / 776 / 779 and 11-2630. 6-1601: the same in the dark */
    {0, 600, 1 << EF_L | 1 << EF_R}, {9, 720, 1 << EF_T | 1 << EF_B}, {9, 726, 1 << EF_T | 1 << EF_B}, {9, 729, 1 << EF_T | 1 << EF_B}, {9, 770, 15}, {9, 776, 15}, {9, 779, 15}, {11, 2630, 15}, {6, 1601, 15}, {6, 1611, 15},
    /* the game's own outside is right there (owner's sheet 12-29): */
    {11, 510, 15}, {11, 501, 15}, {12, 1801, 15}, {14, 100, 15},          /* ship cabins: their wall was stacked up over the room; black */
    {7, 300, 1 << EF_B}, {7, 380, 1 << EF_B},                             /* a snow garden: tufts and a strip of grass below it */
    {6, 2010, 1 << EF_R},                                                 /* a desert cliff that ends inside the map: only its outline ran on */
    {0, 2300, 1 << EF_T},                                                 /* a town: a basin's wall stacked up, paths beyond their finished ends */
};

/* B88 G2: tiles that end a vertical structure at the bottom edge (tree trunks, cliff-face bottoms, the cliffs' shadow strips): one cap
 * each, then the map's ground; never repeated outward. G3: water -> the shore tile above it. Keys are set << 8 | index. */
static const struct { uint16_t tile, cap; int sc, id; } k_end_b[] = {  /* sc -1 = every map; the cliff ones only on 14-500 (W 12-14) */
    {0x0dfe, 0, -1, 0}, {0x0dff, 0, -1, 0}, {0x09de, 0, -1, 0} /* the shadow beside a standing stone */, {0x09bb, 0, 14, 500}, {0x09bc, 0, 14, 500}, {0x09bd, 0, 14, 500},
    {0x0924, 0x0914, 14, 500}, {0x0926, 0x0916, 14, 500}, {0x0928, 0x0938, 14, 500}};
/* B89 (0-500, owner 12-15: whole trees or grass at the bottom edge, never a crown cut straight, never a square block). The trees of
 * these sets are one picture, two cells wide and four rows tall: crown top, crown middle, crown bottom, trunk. Every forest tile is a
 * stack of parts of that picture (pixel for pixel: 9e = ee under df under ce), so the edge row can be read as trees. */
/* the same picture at the same indices (the stacks hold in each); tree_ends closes forests at the bottom edge on set 13 only */
static int tree_set(int set) { return set == 13 || set == 15 || set == 24 || set == 28 || set == 58 || set == 70 || set == 74 || set == 75; }
static int bottom_set(int set) { return set == 13; }
/* tile index -> its parts as row of the tree (0..3) << 1 | half (0 left, 1 right); 0xff = no more */
static const struct { uint8_t index, part[3]; } k_tree_parts[] = {
    {0xce, {0, 0xff, 0xff}}, {0xcf, {1, 0xff, 0xff}}, {0xde, {2, 0xff, 0xff}}, {0xdf, {3, 0xff, 0xff}}, {0xee, {4, 0xff, 0xff}},
    {0xef, {5, 0xff, 0xff}}, {0xfe, {6, 0xff, 0xff}}, {0xff, {7, 0xff, 0xff}}, {0xa8, {0, 3, 0xff}},       {0xa9, {1, 2, 0xff}},
    {0x9c, {0, 4, 0xff}},       {0x9f, {1, 5, 0xff}},       {0x9e, {0, 3, 4}},          {0x9d, {1, 2, 5}},          {0xae, {2, 5, 0xff}},
    {0xad, {3, 4, 0xff}},       {0xbe, {4, 7, 0xff}},       {0xbd, {5, 6, 0xff}}};
static const uint8_t *tree_parts(uint16_t k) {  /* the parts of a tree tile of these sets, else NULL */
    if (k == EF_EMPTY || !tree_set(k >> 8)) return NULL;
    for (size_t i = 0; i < sizeof k_tree_parts / sizeof k_tree_parts[0]; i++)
        if (k_tree_parts[i].index == (k & 255)) return k_tree_parts[i].part;
    return NULL;
}
/* the ground tile and the overlay tile (next layer up) that draw exactly the parts in a cell, 0 = none; index = one bit per part,
 * 1 << (row * 2 + half). Found by comparing the stacked parts with every pair of tiles; the checker's own combinations are the game's
 * tiles for them (9e, a8, 9c, ae, be ...). Below the bottom edge only rows 1-3 occur (no tree starts there). */
static const uint8_t k_tree_ground[256] = {
    0x00, 0x00, 0x00, 0x9e, 0x00, 0xae, 0x00, 0x9d, 0x00, 0x00, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0x00, 0x00, 0xbe, 0x9d, 0x00, 0xae, 0x9d, 0x9d, 0xad, 0x9e, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0x00, 0xbd, 0x00, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0x00, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbd, 0xbe, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xad, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xfe, 0xfe, 0xfe, 0x9e, 0xfe, 0xae, 0xfe, 0x9d, 0xfe, 0xfe, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xfe, 0xfe, 0xbe, 0x9d, 0xfe, 0xae, 0x9d, 0x9d, 0xad, 0x9e, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbd, 0xbd, 0xbd, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xbd, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbd, 0xbe, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xad, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xff, 0xff, 0xff, 0x9e, 0xff, 0xae, 0xff, 0x9d, 0xff, 0xff, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbe, 0xbe, 0x9d, 0xbe, 0xae, 0x9d, 0x9d, 0xad, 0x9e, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xff, 0xbd, 0xff, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xff, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbd, 0xbe, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xad, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xff, 0xff, 0xff, 0x9e, 0xff, 0xae, 0xff, 0x9d, 0xfe, 0xfe, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbe, 0xbe, 0x9d, 0xbe, 0xae, 0x9d, 0x9d, 0xad, 0x9e, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbd, 0xbd, 0xbd, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xbd, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e,
    0xbe, 0xbd, 0xbe, 0x9e, 0xae, 0xae, 0x9d, 0x9d, 0xad, 0xbd, 0xad, 0x9e, 0xae, 0xae, 0xad, 0x9e};
static const uint8_t k_tree_over[256] = {
    0x00, 0xce, 0xcf, 0xcf, 0xde, 0xce, 0xa9, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xee, 0x9c, 0xcf, 0x9c, 0xde, 0xce, 0xcf, 0xce, 0x00, 0x00, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0x00, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0xce, 0xcf, 0xcf, 0xde, 0xce, 0xa9, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xee, 0x9c, 0xcf, 0x9c, 0xde, 0xce, 0xcf, 0xce, 0x00, 0x00, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0xce, 0xcf, 0x9f, 0x00, 0xce, 0x00, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0x00, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0xce, 0xcf, 0xcf, 0xde, 0xce, 0xa9, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0xce, 0xcf, 0x9c, 0xde, 0xce, 0xcf, 0xce, 0x00, 0x00, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0x00, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0xce, 0xcf, 0xcf, 0xde, 0xce, 0xa9, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0x00, 0x9c, 0xcf, 0x9c, 0xde, 0xce, 0xcf, 0xce, 0x00, 0x00, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0xcf, 0x9f, 0x00, 0xce, 0x00, 0xce, 0xdf, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf,
    0xef, 0xce, 0x9f, 0x9f, 0x00, 0xce, 0x00, 0xce, 0x00, 0xa8, 0xcf, 0xcf, 0xdf, 0xa8, 0xcf, 0xcf};
/* B90: the lake sheet (set 14, indices under 0x80) */
static int lake_tile(uint16_t k) { return k != EF_EMPTY && (k >> 8) == 14 && (k & 255) < 0x80; }
static int lake_open(uint16_t k) {  /* its all-water tiles */
    int i = k & 255;
    return lake_tile(k) && (i == 0x20 || i == 0x26 || i == 0x30 || i == 0x4c || i == 0x79);
}
int ef_tree_or_water(uint16_t key) { return tree_parts(key) != NULL || lake_tile(key); }
/* ground tiles of a forest: the line closes at the bottom edge (tree_ends says how) */
static int forest_ground(uint16_t k) {
    int i = k & 255;
    return k != EF_EMPTY && bottom_set(k >> 8) && (i == 0x9d || i == 0x9e || i == 0xad || i == 0xae || i == 0xbd || i == 0xbe);
}
static int tree_top(uint16_t k) { return k != EF_EMPTY && (k >> 8) == 13 && (k >> 4 & 15) >= 9 && (k >> 4 & 15) <= 14 && (k & 15) >= 12; }
static const struct { uint16_t water, shore; } k_shore[] = {{0x1b4c, 0x1b03}};
/* B90b: set 13's thicket: its pieces that close it toward side d (corner, edge, corner) */
static int thicket_end(uint16_t k, int d) {
    static const uint8_t end[DIRN][3] = {{0x30, 0x40, 0x50}, {0x34, 0x44, 0x54}, {0x30, 0x32, 0x34}, {0x50, 0x42, 0x54}};
    int i = k & 255;
    int s = k >> 8;  /* B92: village sets 13, 15, 28, 70 carry the same thicket */
    return k != EF_EMPTY && (s == 13 || s == 15 || s == 28 || s == 70) && (i == end[d][0] || i == end[d][1] || i == end[d][2]);
}
static int end_b(const map_t *m, uint16_t tile, uint16_t *cap) {  /* 1 if tile ends a structure at the bottom; *cap = its cap or 0 */
    for (size_t i = 0; i < sizeof k_end_b / sizeof k_end_b[0]; i++)
        if (k_end_b[i].tile == tile && (k_end_b[i].sc < 0 || (k_end_b[i].sc == m->sc && k_end_b[i].id == m->id))) { *cap = k_end_b[i].cap; return 1; }
    return 0;
}
static uint16_t shore_of(uint16_t water) {
    for (size_t i = 0; i < sizeof k_shore / sizeof k_shore[0]; i++)
        if (k_shore[i].water == water) return k_shore[i].shore;
    return 0;
}
static int same_look(const map_t *a, const map_t *b) {
    if (a->w != b->w || a->h != b->h || memcmp(a->set, b->set, sizeof a->set) || memcmp(a->pal, b->pal, sizeof a->pal)) return 0;
    if (!a->nlayers || !b->nlayers) return a->nlayers == b->nlayers;
    return !memcmp(a->layers[0].cell, b->layers[0].cell, (size_t)a->w * a->h * 2);
}
static void find_recipe(build *b) {
    for (int i = 0; i < b->nmaps; i++)
        if (b->maps[i].sc == 6 && b->maps[i].id == 1200)
            for (int j = 0; j < b->nmaps; j++)
                if (same_look(&b->maps[i], &b->maps[j])) b->maps[j].recipe = 1;
}
static void find_kept(build *b) {
    for (size_t f = 0; f < sizeof k_fallback / sizeof k_fallback[0]; f++)
        for (int i = 0; i < b->nmaps; i++) {
            if (b->maps[i].sc != k_fallback[f].sc || b->maps[i].id != k_fallback[f].id) continue;
            for (int j = 0; j < b->nmaps; j++)
                if (same_look(&b->maps[i], &b->maps[j])) b->maps[j].kept = (uint8_t)k_fallback[f].sides;
        }
}

/* B85, the owner's recipe for the snow castle (6-1200 and the same map in other scenarios): what an edge line carries outward */
/* returns the tile; *second (if not 0) alternates with it, as lamp and plain wall tiles do */
static uint16_t recipe(int d, int ground, uint16_t e, uint16_t inward, uint16_t g0, uint16_t *second) {  /* g0: the ground layer's edge cell */
    enum { S51 = 51 << 8, FLOOR = S51 | 0x01, WATER = 50 << 8 | 0xc6 };
    *second = 0;
    if (ground) {
        if (d == EF_R) return WATER;                                                       /* only more water */
        if (e == EF_EMPTY) return FLOOR;                                                   /* a hole at the edge */
        if (d == EF_T && (e == (S51 | 0x70) || e == (S51 | 0x71) || e == (S51 | 0x72))) return FLOOR; /* pots on the floor */
        if (d == EF_L) {  /* the left edge cuts wall faces: end pieces go on with the face's middle, posts beside a face likewise */
            if (e == (S51 | 0xb5)) { *second = S51 | 0xb4; return S51 | 0xb1; }
            if (e == (S51 | 0xdd)) return S51 | 0x91;                                    /* a post at the roof's edge: more roof */
            if (e == (S51 | 0xef) || e == (S51 | 0xff)) return S51 | 0x91;               /* roof under the middle rail (layer 1) */
            if (e == (S51 | 0xc2)) return S51 | 0xc1;
            if (e == (S51 | 0xd2)) return S51 | 0xd1;
        }
        return e;                                                                          /* roof, wall, floor, stairs */
    }
    if (d == EF_L) {                                                                       /* rails: their middle piece */
        if (e == (S51 | 0xee)) return S51 | 0xee;                                         /* a left end cap stays the end */
        if (e == (S51 | 0xfe)) return S51 | 0xfe;
        if (g0 == (S51 | 0xef)) return S51 | 0xee;                                        /* the middle rail (a ground tile) carries on */
        if (g0 == (S51 | 0xff)) return S51 | 0xfe;
        return EF_EMPTY;
    }
    return d == EF_T && e == (S51 | 0xdf) ? e : EF_EMPTY;
}

/* ---- step 1: the maps ---- */
typedef struct { const uint8_t *p, *end; int bad; } reader;
static uint32_t rd_be(reader *r, int n) {
    uint32_t v = 0;
    if (r->end - r->p < n) { r->bad = 1; r->p = r->end; return 0; }
    for (int i = 0; i < n; i++) v = v << 8 | *r->p++;
    return v;
}
static void rd_skip(reader *r, size_t n) {
    if ((size_t)(r->end - r->p) < n) { r->bad = 1; r->p = r->end; }
    else r->p += n;
}

static int parse_map(const uint8_t *blob, size_t size, map_t *m) {
    reader r = {blob, blob + size, 0};
    uint32_t info = rd_be(&r, 4);
    if (r.bad || info > size - 4) return 0;
    r.end = blob + 4 + info;
    rd_skip(&r, 4);
    m->w = (int16_t)rd_be(&r, 2); m->h = (int16_t)rd_be(&r, 2);
    m->outside = (uint16_t)rd_be(&r, 2);
    rd_skip(&r, 4 + 7);
    int n = (int)rd_be(&r, 1);
    uint8_t rec[255][7];
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 7; k++) rec[i][k] = (uint8_t)rd_be(&r, 1);
    if (r.bad || m->w < 0 || m->h < 0) return 0;
    size_t cells = (size_t)m->w * m->h;
    m->layers = calloc(n ? (size_t)n : 1, sizeof *m->layers);
    if (!m->layers) return 0;
    for (int i = 0; i < n; i++) {
        if (!rec[i][0]) continue;
        if ((size_t)(r.end - r.p) < 2 * cells) return 0;
        layer *l = &m->layers[m->nlayers++];
        l->index = (uint8_t)i;
        memcpy(l->rec, rec[i], 7);
        l->cell = malloc(cells * 2 + 1); l->key = malloc(cells * 2 + 1);
        if (!l->cell || !l->key) return 0;
        for (size_t c = 0; c < cells; c++) l->cell[c] = (uint16_t)le16(r.p + 2 * c);
        r.p += 2 * cells;
        if (rec[i][2]) rd_skip(&r, cells);
        if (rec[i][1]) rd_skip(&r, cells);
    }
    rd_skip(&r, 6);
    for (int i = 0; i < 2; i++) { m->set[i] = (int8_t)rd_be(&r, 1); m->pal[i] = (uint8_t)rd_be(&r, 1); }
    m->far = (int)rd_be(&r, 1);
    rd_skip(&r, 2); m->sky = rd_be(&r, 1) != 0; rd_skip(&r, 7);
    rd_skip(&r, 1); m->view3d = (int)rd_be(&r, 1); rd_skip(&r, 1);
    size_t enc = rd_be(&r, 1);
    rd_skip(&r, 7 * enc);
    if (r.bad || r.p != r.end) return 0;
    for (int i = 0; i < m->nlayers; i++)
        for (size_t c = 0; c < cells; c++) m->layers[i].key[c] = key_of(m, m->layers[i].cell[c]);
    return 1;
}

static void free_map(map_t *m) {
    for (int i = 0; m->layers && i < m->nlayers; i++) { free(m->layers[i].cell); free(m->layers[i].key); }
    free(m->layers);
}

static uint8_t *read_file(build *b, const char *name, size_t *len) { *len = 0; return b->fs->read(b->fs->u, name, len); }

/* the maps of one scenario, in the header file's order; only those of step 1 are kept */
static int load_scenario(build *b, int sc) {
    char name[32];
    size_t hlen, p = 8;
    snprintf(name, sizeof name, "mpkh%d.dat", sc);
    uint8_t *h = read_file(b, name, &hlen);
    if (!h) return 1;
    int ok = hlen >= 8;
    int count_size = ok ? h[4] : 0, id_size = ok ? h[5] : 0, len_size = ok ? h[6] : 0, groups = ok ? h[7] : 0;
    for (int g = 0; ok && g < groups; g++) {
        reader r = {h + (p < hlen ? p : hlen), h + hlen, 0};
        uint32_t n = rd_be(&r, count_size);
        size_t flen = 0, o = 0;
        snprintf(name, sizeof name, "mpk%d_%d.dat", sc, g);
        uint8_t *f = read_file(b, name, &flen);
        for (uint32_t i = 0; ok && i < n; i++) {
            int id = (int)rd_be(&r, id_size);
            size_t size = rd_be(&r, len_size);
            if (r.bad || !f || o > flen || size > flen - o) { ok = 0; break; }
            map_t m;
            memset(&m, 0, sizeof m);
            if (!parse_map(f + o, size, &m)) { free_map(&m); ok = 0; break; }
            o += size;
            m.sc = sc; m.id = id;
            if (m.w < 8 || m.h < 8 || m.view3d == 1) { free_map(&m); continue; }
            if (!GROW(b->maps, b->nmaps, b->capmaps)) { free_map(&m); ok = 0; break; }
            b->maps[b->nmaps++] = m;
        }
        p = (size_t)(r.p - h);
        free(f);
    }
    free(h);
    return ok;
}

/* the commonest ground tile is grass or forest: a wrapping layer of it is no sky */
static int green_ground(build *b, const map_t *m) {
    counters c = {0};
    for (size_t i = 0; m->nlayers && i < (size_t)m->w * m->h; i++)
        if (m->layers[0].key[i] != EF_EMPTY) cnt_add(&c, 0, m->layers[0].key[i]);
    const entry *e = cnt_top(cnt_get(&c, 0), 0);
    uint16_t k = e ? e->v : EF_EMPTY;
    cnt_free(&c);
    if (k == EF_EMPTY) return 0;
    if (hm_get(&b->green_ix, k) >= 0) return hm_get(&b->green_ix, k);
    /* in the colours of any map with this tileset: the other world has the same maps in purple or brown (0:1851 = 0:1801), and its land is land, too */
    int green = 0;
    uint32_t seen = 0;
    for (int mi = 0; !green && mi < b->nmaps; mi++)
        for (int i = 0; !green && i < 2; i++) {
            const map_t *o = &b->maps[mi];
            if (o->set[i] < 0 || (o->set[i] & 255) != k >> 8 || o->pal[i] > 31 || seen >> o->pal[i] & 1) continue;
            seen |= 1u << o->pal[i];
            const art *a = sheet_art(b, k >> 8, o->pal[i]);
            if (!a || !a[k & 255].ok) continue;
            const art *t = &a[k & 255];
            green = t->opaque && t->o_g > t->o_r && (uint64_t)t->o_g * 100 > (uint64_t)t->o_b * 115 && t->o_g >= 40u * t->opaque;
        }
    if (!hm_put(&b->green_ix, k, green)) b->failed = 1;
    return green;
}

static int backdrop(build *b, const map_t *m) {  /* step 7 */
    size_t cells = (size_t)m->w * m->h;
    int land = 0;
    if (m->nlayers) {
        const uint8_t *g = m->layers[0].rec;
        for (int i = 1; i < m->nlayers; i++) {
            const layer *l = &m->layers[i];
            size_t c = 0;
            while (c < cells && !l->cell[c]) c++;
            if (c < cells && ((g[5] && !l->rec[5]) || (g[6] && !l->rec[6]))) {
                if (!green_ground(b, m)) return 1;
                land = 1;
            }
        }
    }
    if (m->far) return 1;
    if (land) return 0;  /* (rock is bluish in the snow's colours: 3:703) */
    uint16_t c = m->outside;
    if (!c || (c >> 8) > 1 || m->set[c >> 8] < 0) return 0;
    const art *a = sheet_art(b, m->set[c >> 8], m->pal[c >> 8]);
    if (!a || !a[c & 255].ok || a[c & 255].opaque < 1024 * 0.97) return 0;
    double red = a[c & 255].red / 1024.0, blue = a[c & 255].blue / 1024.0;
    return blue >= 150 && blue - red >= 60;
}

/* ---- steps 3, 4, 6, 8 - 14 ---- */
static uint64_t nb_key(uint16_t tile, int d) { return (uint64_t)tile << 2 | (uint64_t)d; }
static uint64_t nb2_key(uint16_t inner, uint16_t tile, int d) { return (uint64_t)inner << 18 | (uint64_t)tile << 2 | (uint64_t)d; }

static int count_neighbours(build *b) {
    for (int mi = 0; mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        for (int li = 0; li < m->nlayers; li++) {
            const layer *l = &m->layers[li];
            for (int y = 0; y < m->h; y++)
                for (int x = 0; x < m->w; x++) {
                    size_t at = (size_t)y * m->w + x;
                    uint16_t k = l->key[at];
                    if (k == EF_EMPTY) continue;
                    if (hm_get(&b->home_ix, k) < 0 && !hm_put(&b->home_ix, k, m->pal[l->cell[at] >> 8])) return 0;
                    for (int d = 0; d < DIRN; d++) {
                        int X = x + k_dx[d], Y = y + k_dy[d], P = x - k_dx[d], Q = y - k_dy[d];
                        if (X < 0 || X >= m->w || Y < 0 || Y >= m->h) continue;
                        uint16_t n = l->key[(size_t)Y * m->w + X];
                        if (!cnt_add(&b->nb, nb_key(k, d), n)) return 0;
                        if (P >= 0 && P < m->w && Q >= 0 && Q < m->h && !cnt_add(&b->nb2, nb2_key(l->key[(size_t)Q * m->w + P], k, d), n)) return 0;
                    }
                }
        }
    }
    return 1;
}

typedef struct { int ok; uint16_t n; double share; } ctx_r;
static ctx_r ctx(const build *b, uint16_t inner, uint16_t tile, int d) {
    ctx_r r = {0, EF_EMPTY, 0};
    const counter *c = cnt_get(&b->nb2, nb2_key(inner, tile, d));
    if (!c || c->total < 2) return r;
    const entry *e = cnt_top(c, 0);
    r.ok = 1; r.n = e->v; r.share = (double)e->c / c->total;
    return r;
}
typedef struct { uint16_t n; double share, p; uint32_t total; } top_r;
static top_r top(const build *b, uint16_t tile, int d) {  /* most common non-empty neighbour, its share, share non-empty, samples */
    top_r r = {EF_EMPTY, 0, 0, 0};
    const counter *c = cnt_get(&b->nb, nb_key(tile, d));
    if (!c || !c->total) return r;
    const entry *e = cnt_top(c, 1);
    uint32_t empty = 0;
    for (int k = 0; k < c->n; k++)
        if (c->e[k].v == EF_EMPTY) empty = c->e[k].c;
    r.total = c->total;
    r.p = 1 - (double)empty / c->total;
    if (e) { r.n = e->v; r.share = (double)e->c / c->total; }
    return r;
}

static int is_outdoor(const ef_config *cfg, int set) {
    for (int i = 0; i < cfg->n_outdoor; i++)
        if (cfg->outdoor_sets[i] == set) return 1;
    return 0;
}

static uint64_t map_key(int sc, int id) { return (uint64_t)sc << 32 | (uint32_t)id; }
static uint64_t obj_key(int sc, int id, int layer, int side, int pos) {
    return (uint64_t)(sc & 63) << 58 | (uint64_t)(id & 0xffffff) << 34 | (uint64_t)(layer & 255) << 26 | (uint64_t)(side & 3) << 24 | (uint64_t)(pos & 0xffffff);
}

static int edge_objects(build *b, const map_t *m) {
    ef_tables *t = b->t;
    int W = m->w, H = m->h, s0 = m->set[0] & 255, outdoor = is_outdoor(b->cfg, s0);
    for (int li = 0; li < m->nlayers; li++) {
        const layer *l = &m->layers[li];
        for (int d = 0; d < DIRN; d++) {
            int dx = k_dx[d], dy = k_dy[d];
            if ((dx && l->rec[5]) || (dy && l->rec[6])) continue;  /* step 8 */
            if (m->kept >> d & 1) continue;
            int n_cells = dx ? H : W;
            for (int idx = 0; idx < n_cells; idx++) {
                int x = dx ? (d == EF_L ? 0 : W - 1) : idx, y = dx ? idx : (d == EF_T ? 0 : H - 1);
                size_t at = (size_t)y * W + x, stride = dx ? (size_t)W : 1, first = at - (size_t)idx * stride;
                uint16_t c = l->cell[at], k = l->key[at];
                if (k == EF_EMPTY || built(k) || (dx && is_face(b, k))) continue;
                const art *a = tile_art(b, m, k);
                if (!a->opaque) continue;
                int run = 1;  /* step 9 */
                for (int j = idx - 1; j >= 0 && l->cell[first + (size_t)j * stride] == c; j--) run++;
                for (int j = idx + 1; j < n_cells && l->cell[first + (size_t)j * stride] == c; j++) run++;
                objrow r;
                memset(&r, 0, sizeof r);
                if (a->opaque < 1024 * 0.97) {  /* step 10: an object on a transparent background */
                    if (a->border[d] < 4) continue;
                    int X = x - dx, Y = y - dy;
                    uint16_t inner = X >= 0 && X < W && Y >= 0 && Y < H ? l->key[(size_t)Y * W + X] : EF_EMPTY;
                    top_r tp = top(b, k, d);
                    ctx_r g = ctx(b, inner, k, d);
                    uint16_t n = tp.n;
                    double share = tp.share;
                    r.how = g.ok ? HOW_CONTEXT : HOW_TILE;
                    if (g.ok) { n = g.n; share = g.share; }
                    else if (tp.total && tp.p < 0.5) continue;
                    if (!tp.total) { r.how = HOW_NONE; r.nchain = 0; }
                    else if (n == EF_EMPTY) continue;
                    else {
                        uint16_t prev = k;
                        r.chain[0] = n; r.nchain = 1;
                        while (r.nchain < 4) {
                            uint16_t last = r.chain[r.nchain - 1], n2;
                            if (tile_art(b, m, last)->border[d] < 4) break;
                            ctx_r g2 = ctx(b, prev, last, d);
                            int seen = 0;
                            if (g2.ok) n2 = g2.n;
                            else {
                                top_r t2 = top(b, last, d);
                                n2 = t2.n;
                                for (int q = 0; q < r.nchain; q++) seen |= r.chain[q] == n2;
                                if (!(t2.p >= 0.5 && n2 != last && !seen)) n2 = EF_EMPTY;
                            }
                            if (n2 == EF_EMPTY) break;
                            seen = -1;
                            for (int q = r.nchain - 1; q >= 0; q--)
                                if (r.chain[q] == n2) seen = q;
                            if (seen >= 0 || n2 == k) { r.how = HOW_REPEATS; r.loop = (uint8_t)(seen >= 0 ? r.nchain - seen : r.nchain + 1); break; }
                            prev = last;
                            r.chain[r.nchain++] = n2;
                        }
                    }
                    r.cls = (a->opaque >= 1024 * 0.9 || run >= 3) ? CLS_WALL : CLS_OBJECT;
                    r.share = share;
                    r.zero_share = !r.nchain;
                } else {  /* step 11: a full tile, only a strict two-way pair */
                    top_r tp = top(b, k, d);
                    if (tp.n == EF_EMPTY || tp.n == k || tp.share < 0.9 || tp.total < 4) continue;
                    top_r back = top(b, tp.n, k_opp[d]);
                    if (back.n != k || back.share < 0.9 || top(b, k, k_opp[d]).n == tp.n) continue;
                    r.chain[0] = tp.n; r.nchain = 1; r.cls = CLS_PAIR; r.how = HOW_PAIR; r.share = tp.share;
                }
                for (int q = 0; q < r.nchain; q++)
                    if (built(r.chain[q]) || (dx && is_face(b, r.chain[q]))) {  /* an object never grows into a building */
                        if (!q) { r.nchain = 0; r.how = 255; }
                        else { r.nchain = (uint8_t)q; r.how = HOW_CONTEXT; r.loop = 0; }
                        for (int z = q; z < 4; z++) r.chain[z] = 0;
                        break;
                    }
                if (r.how == 255) continue;
                r.s0 = (uint16_t)s0; r.outdoor = (uint8_t)outdoor; r.side = (uint8_t)d; r.layer = l->index; r.run = run;
                r.sc = m->sc; r.id = m->id; r.x = x; r.y = y; r.tile = k;
                r.action = outdoor || r.cls == CLS_OBJECT;  /* step 14 */
                if (!hm_put(&b->done, obj_key(m->sc, m->id, l->index, d, idx), t->nobj)) return 0;
                if (!GROW(t->obj, t->nobj, t->capobj)) return 0;
                t->obj[t->nobj++] = r;
            }
        }
    }
    return 1;
}

/* ---- B83: the two follow-on passes over the object rows ---- */
static const int k_step[DIRN] = {-1, 1, -16, 16};  /* one cell outward = one tile that way on the sheet (a picture drawn in one piece) */
static uint16_t next_tile(uint16_t tile, int step) { return (uint16_t)((tile & 0xff00) | ((tile + step) & 255)); }
static int row_pos(const objrow *r) { return r->side <= EF_R ? r->y : r->x; }

static void two_wide(build *b) {  /* a two-cell-wide object (girder + ladder): the wall half follows its completed object half */
    ef_tables *t = b->t;
    uint8_t *half = calloc((size_t)t->nobj + 1, 1);
    if (!half) { b->failed = 1; return; }
    for (int i = 0; i < t->nobj; i++) {
        const objrow *r = &t->obj[i];
        int step = r->side >= EF_T ? 1 : 16;
        for (int o = -1; !r->action && !half[i] && o <= 1; o += 2) {
            if (row_pos(r) + o < 0) continue;
            int j = hm_get(&b->done, obj_key(r->sc, r->id, r->layer, r->side, row_pos(r) + o));
            const objrow *q = j < 0 ? NULL : &t->obj[j];
            half[i] = q && q->cls == CLS_OBJECT && q->action && q->nchain && q->tile == next_tile(r->tile, o * step);
        }
    }
    for (int i = 0; i < t->nobj; i++)
        if (half[i]) t->obj[i].action = 1;
    free(half);
}

static int bases(build *b) {  /* step 11b: a base (trunk, shadow) baked into a tile, beside a completed object */
    ef_tables *t = b->t;
    hmap objects = {0};
    int ok = 1;
    for (int i = 0; ok && i < t->nobj; i++) {
        const objrow *r = &t->obj[i];
        uint64_t k = obj_key(r->sc, r->id, 0, r->side, row_pos(r));
        if (r->cls == CLS_OBJECT && r->action && r->nchain && r->chain[0] == next_tile(r->tile, k_step[r->side]) && hm_get(&objects, k) < 0)
            ok = hm_put(&objects, k, 1);
    }
    for (int mi = 0; ok && mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        int W = m->w, H = m->h, s0 = m->set[0] & 255;
        if (m->recipe) continue;
        for (int li = 0; ok && li < m->nlayers; li++) {
            const layer *l = &m->layers[li];
            for (int d = 0; ok && d < DIRN; d++) {
                if ((k_dx[d] && l->rec[5]) || (k_dy[d] && l->rec[6]) || (m->kept >> d & 1)) continue;
                for (int idx = 0; ok && idx < (k_dx[d] ? H : W); idx++) {
                    int x = k_dx[d] ? (d == EF_L ? 0 : W - 1) : idx, y = k_dx[d] ? idx : (d == EF_T ? 0 : H - 1);
                    uint16_t k = l->key[(size_t)y * W + x];
                    if (k == EF_EMPTY || built(k) || (k_dx[d] && is_face(b, k)) || hm_get(&b->done, obj_key(m->sc, m->id, l->index, d, idx)) >= 0) continue;
                    if (!(idx > 0 && hm_get(&objects, obj_key(m->sc, m->id, 0, d, idx - 1)) >= 0) &&
                        hm_get(&objects, obj_key(m->sc, m->id, 0, d, idx + 1)) < 0) continue;
                    if (!tile_art(b, m, k)->opaque) continue;
                    top_r tp = top(b, k, d);
                    if (tp.n == EF_EMPTY || built(tp.n) || (k_dx[d] && is_face(b, tp.n)) || tp.p < 0.5 || tp.n != next_tile(k, k_step[d])) continue;
                    objrow r;
                    memset(&r, 0, sizeof r);
                    r.s0 = (uint16_t)s0; r.outdoor = (uint8_t)is_outdoor(b->cfg, s0); r.side = (uint8_t)d; r.layer = l->index; r.run = 1;
                    r.sc = m->sc; r.id = m->id; r.x = x; r.y = y; r.tile = k;
                    r.chain[0] = tp.n; r.nchain = 1; r.cls = CLS_BASE; r.how = HOW_BASE; r.share = tp.share; r.action = 1;
                    if (!GROW(t->obj, t->nobj, t->capobj)) ok = 0;
                    else t->obj[t->nobj++] = r;
                }
            }
        }
    }
    hm_free(&objects);
    return ok;
}

/* ---- seamless fill: steps 15 - 17 ---- */
static int scrolls(const layer *l) { return l->rec[3] == 16 && l->rec[4] == 16; }
static void key_name(uint16_t k, char out[8]) {
    if (k == EF_EMPTY) strcpy(out, "0");
    else snprintf(out, 8, "%d:%02x", k >> 8, k & 255);
}
static int name_cmp(uint16_t a, uint16_t b) {  /* the block rotation minimum compares names, not numbers */
    char x[8], y[8];
    if (a == b) return 0;
    key_name(a, x); key_name(b, y);
    return strcmp(x, y);
}

static const uint8_t k_bsize[7][2] = {{1, 1}, {2, 1}, {1, 2}, {2, 2}, {4, 2}, {2, 4}, {4, 4}};

static int layer_blocks(build *b, const map_t *m, const uint16_t *g, int set, hmap *seen) {  /* step 15, one layer */
    ef_tables *t = b->t;
    int W = m->w, H = m->h;
    for (int s = 0; s < 7; s++) {
        int bw = k_bsize[s][0], bh = k_bsize[s][1];
        for (int y = 0; y + 3 * bh <= H; y++)
            for (int x = 0; x + 3 * bw <= W; x++) {
                const uint16_t *o = g + (size_t)y * W + x;
                int same = 1, any = 0;
                for (int j = 0; same && j < 3 * bh; j++)
                    for (int i = 0; i < 3 * bw; i++)
                        if (o[(size_t)j * W + i] != o[(size_t)(j % bh) * W + i % bw]) { same = 0; break; }
                if (!same) continue;
                for (int j = 0; j < bh; j++)
                    for (int i = 0; i < bw; i++) any |= o[(size_t)j * W + i] != EF_EMPTY;
                if (!any) continue;
                if (bw > 1) {  /* a doubled narrower block */
                    int dbl = 1;
                    for (int j = 0; j < bh; j++)
                        for (int i = 0; i < bw / 2; i++) dbl &= o[(size_t)j * W + i] == o[(size_t)j * W + i + bw / 2];
                    if (dbl) continue;
                }
                if (bh > 1) {
                    int dbl = 1;
                    for (int j = 0; j < bh / 2; j++)
                        for (int i = 0; i < bw; i++) dbl &= o[(size_t)j * W + i] == o[(size_t)(j + bh / 2) * W + i];
                    if (dbl) continue;
                }
                uint16_t best[16], cur[16];
                for (int dj = 0; dj < bh; dj++)
                    for (int di = 0; di < bw; di++) {
                        for (int j = 0; j < bh; j++)
                            for (int i = 0; i < bw; i++) cur[j * bw + i] = o[(size_t)((j + dj) % bh) * W + (i + di) % bw];
                        int c = 0;
                        for (int q = 0; (dj || di) && !c && q < bw * bh; q++) c = name_cmp(cur[q], best[q]);
                        if ((!dj && !di) || c < 0) memcpy(best, cur, sizeof best);
                    }
                /* the block's number within its set (counted once per map) */
                int found = -1;
                for (int q = 0; q < t->nblock; q++)
                    if (t->block[q].set == set && t->block[q].w == bw && t->block[q].h == bh && !memcmp(t->block[q].cell, best, (size_t)(bw * bh) * 2)) { found = q; break; }
                if (found < 0) {
                    if (!GROW(t->block, t->nblock, t->capblock)) return 0;
                    found = t->nblock++;
                    block_t *nb = &t->block[found];
                    memset(nb, 0, sizeof *nb);
                    nb->set = (uint8_t)set; nb->w = (uint8_t)bw; nb->h = (uint8_t)bh;
                    memcpy(nb->cell, best, (size_t)(bw * bh) * 2);
                }
                if (hm_get(seen, (uint64_t)found) < 0) {
                    if (!hm_put(seen, (uint64_t)found, 1)) return 0;
                    t->block[found].maps++;
                }
            }
    }
    return 1;
}

static uint64_t fill_key(int set, int d, uint16_t a, uint16_t c) { return (uint64_t)set << 34 | (uint64_t)d << 32 | (uint64_t)a << 16 | c; }

/* the blocks in the order Counter.most_common gives: per set in config order, by maps, first counted first */
static int sort_blocks(build *b) {
    ef_tables *t = b->t;
    block_t *out = malloc((size_t)(t->nblock ? t->nblock : 1) * sizeof *out);
    int n = 0;
    if (!out) return 0;
    for (int s = 0; s < 256; s++) {
        int start = n;
        for (int i = 0; i < t->nblock; i++) {
            if (t->block[i].set != s) continue;
            int at = n++;
            while (at > start && out[at - 1].maps < t->block[i].maps) { out[at] = out[at - 1]; at--; }
            out[at] = t->block[i];
        }
    }
    free(t->block);
    t->block = out; t->nblock = n; t->capblock = n;
    return 1;
}

static int period(const uint16_t *seq, int len) {  /* step 17b */
    for (int p = 1; p <= 8; p++) {
        int n = 3 * p > 6 ? 3 * p : 6, i = 0;
        if (len < n) continue;
        while (i < n - p && seq[i] == seq[i + p]) i++;
        if (i == n - p) return p;
    }
    return 0;
}

/* the structure ends at tile k going d: at least half its neighbours that way are not built */
static int closing(const build *b, uint16_t k, int d) {
    const counter *c = cnt_get(&b->nb, nb_key(k, d));
    if (!c || !c->total) return 0;
    uint32_t open = 0;
    for (int i = 0; i < c->n; i++)
        if (!built(c->e[i].v)) open += c->e[i].c;
    return 2 * open >= c->total;
}
/* the entries of a counter, most common first, first seen among equals; returns how many */
static int by_count(const counter *c, const entry **out, int max) {
    int n = 0;
    for (int i = 0; c && i < c->n && n < max; i++) {
        int at = n++;
        while (at > 0 && out[at - 1]->c < c->e[i].c) { out[at] = out[at - 1]; at--; }
        out[at] = &c->e[i];
    }
    return n;
}
/* houses that are one picture on the sheet: continue them by walking the sheet. Returns the count, or -1 (the counts decide) */
static int template_of(uint16_t k, int d, uint16_t out[8]) {
    static const rect k_vpic[] = {{7, 10, 0, 4, 0}, {12, 15, 7, 11, 0}}, k_lpic[] = {{7, 11, 0, 4, 0}}, k_tpic[] = {{7, 10, 0, 4, 0}};
    int set = k >> 8, row = (k & 255) >> 4, col = k & 15, dx = k_dx[d], dy = k_dy[d], n = 0;
    if ((set == 2 || set == 67) && ((row >= 8 && row <= 12 && col < 3) || (row >= 11 && row <= 12 && col < 6))) {
        /* the town house: a 3x3 roof (rows 8-10), then two wall rows; wall columns 3-5 are the same three with windows */
        int role = col % 3, base = col - col % 3;
        if (dx) {
            int end = base + (dx > 0 ? 2 : 0);
            if (end != col) out[n++] = (uint16_t)(set << 8 | (row * 16 + end));
            return n;
        }
        while (row + dy >= 8 && row + dy <= 12) {
            row += dy;
            col = row <= 10 ? role : col >= 3 ? col : role;
            out[n++] = (uint16_t)(set << 8 | (row * 16 + col));
        }
        return n;
    }
    const rect *p = NULL;
    int np = 0;
    if (set == 13 || set == 15 || set == 28 || set == 70) { p = k_vpic; np = 2; }
    else if (set == 24 || set == 58 || set == 74 || set == 75) { p = k_lpic; np = 1; }
    else if (set == 26) { p = k_tpic; np = 1; }
    for (int i = 0; i < np; i++) {
        if (row < p[i].r0 || row > p[i].r1 || col < p[i].c0 || col > p[i].c1) continue;
        while (row + dy >= p[i].r0 && row + dy <= p[i].r1 && col + dx >= p[i].c0 && col + dx <= p[i].c1) {
            row += dy; col += dx;
            out[n++] = (uint16_t)(set << 8 | (row * 16 + col));
        }
        return n;
    }
    return -1;
}

/* the built tiles (0..5) that finish the structure cut at k: follow its own group outward to a tile that closes */
static int closure(const build *b, uint16_t k, int d, uint16_t out[8]) {
    const entry *s[512];
    int len = template_of(k, d, out);
    if (len >= 0) return len;
    len = 0;
    uint16_t cur = k;
    while (!closing(b, cur, d)) {
        int n = by_count(cnt_get(&b->nb, nb_key(cur, d)), s, 512), first = -1, pick = -1;
        for (int i = 0; pick < 0 && i < n; i++) {
            uint16_t v = s[i]->v;
            int seen = v == k;
            for (int q = 0; q < len; q++) seen |= out[q] == v;
            if (seen || (v >> 8) != (k >> 8) || built(v) != built(k)) continue;
            if (first < 0) first = i;
            if (closing(b, v, d)) pick = i;
        }
        if (pick < 0) pick = first;
        if (pick < 0 || len == 5) return 0;
        out[len++] = cur = s[pick]->v;
    }
    return len;
}
static int face_closing(const build *b, uint16_t k, int d) {
    const counter *c = cnt_get(&b->nb, nb_key(k, d));
    if (!c || !c->total) return 0;
    uint32_t open = 0;
    for (int i = 0; i < c->n; i++)
        if (c->e[i].v != EF_EMPTY && !is_face(b, c->e[i].v)) open += c->e[i].c;  /* P1: empty does not close */
    return 2 * open >= c->total;
}
/* B96 (owner, 0-200): a tile with fewer than ONE_OFF neighbour samples below it in all the maps is a one-off piece (a ladder, a stair:
 * 9:20, the ladder, has 56; cliff faces have hundreds to thousands); the cliff closure leaves it out of the fill (the face continues) */
#define ONE_OFF 100
static int one_off(const build *b, uint16_t k) {
    const counter *c = cnt_get(&b->nb, nb_key(k, EF_B));
    return !c || c->total < ONE_OFF;
}
static int face_closure(const build *b, uint16_t k, int d, uint16_t out[8]) {  /* the cliff tiles (0..5) that end the face cut at k */
    const entry *s[512];
    uint16_t seen[8];
    int len = 0, ns = 0;
    uint16_t cur = k;
    while (!face_closing(b, cur, d)) {  /* B96: the walk goes as the maps go; a one-off piece on it is left out of the fill */
        int n = by_count(cnt_get(&b->nb, nb_key(cur, d)), s, 512), first = -1, pick = -1;
        for (int i = 0; pick < 0 && i < n; i++) {
            uint16_t v = s[i]->v;
            int was = v == k;
            for (int q = 0; q < ns; q++) was |= seen[q] == v;
            if (was || !is_face(b, v) || (v >> 8) != (k >> 8)) continue;
            if (first < 0) first = i;
            if (face_closing(b, v, d)) pick = i;
        }
        if (pick < 0) pick = first;
        if (pick < 0 || ns == 5) return 0;
        seen[ns++] = cur = s[pick]->v;
        if (!one_off(b, cur)) out[len++] = cur;
    }
    int n = by_count(cnt_get(&b->nb, nb_key(cur, d)), s, 512);  /* P1: what stands beside the face's end (its shadow strip) */
    for (int i = 0; i < n; i++)
        if (s[i]->v != EF_EMPTY && !is_face(b, s[i]->v)) {
            if (!built(s[i]->v) && !one_off(b, s[i]->v)) out[len++] = s[i]->v;
            break;
        }
    return len;
}
/* A cliff cut by the left or right edge goes straight on (owner's sheet 12-29; before, a corner piece closed it: torn teeth, and its rim line ran on alone).
 * SEAMLESS: a tile the maps often put beside itself. The edge tile repeats if it is one; else what the maps put beside it does (of the common ones the one that fits
 * below the line above). Returns the tile, EF_EMPTY = the cliff ends here by itself (the maps have nothing beside this tile) */
static uint32_t nb_count(const build *b, uint16_t k, int d, uint16_t v) {
    const counter *c = cnt_get(&b->nb, nb_key(k, d));
    for (int i = 0; c && i < c->n; i++) if (c->e[i].v == v) return c->e[i].c;
    return 0;
}
static int seamless(const build *b, uint16_t k) {
    const counter *c = cnt_get(&b->nb, nb_key(k, EF_R));
    const uint32_t n = nb_count(b, k, EF_R, k);
    return c && n >= 20 && n * 20 >= c->total;
}
static uint16_t cliff_on(const build *b, uint16_t k, int d, uint16_t above) {
    if (seamless(b, k)) return k;
    for (int way = 0; way < 2; way++) {  /* outward; a last piece with only a shadow beside it: its inner neighbour */
        const entry *s[512];
        const counter *c = cnt_get(&b->nb, nb_key(k, way ? k_opp[d] : d));
        const int n = by_count(c, s, 512);
        uint16_t best = EF_EMPTY;
        uint32_t most = 0, fit = 0;
        if (!way && n && s[0]->v == EF_EMPTY && 2 * s[0]->c >= c->total) return EF_EMPTY;
        for (int i = 0; i < n; i++) {
            const uint16_t v = s[i]->v;
            if (!is_face(b, v) || v >> 8 != k >> 8 || !seamless(b, v)) continue;
            if (!most) most = s[i]->c;
            if (4 * s[i]->c < most) break;
            const uint32_t f = above == EF_EMPTY ? 0 : nb_count(b, above, EF_B, v);
            if (best == EF_EMPTY || f > fit) { best = v; fit = f; }
        }
        if (best != EF_EMPTY) return best;
    }
    return k;
}
/* A rock map with a moving background has its ground on an upper layer: a line cut at a stone, a crack or a rim got no fill, a strip of sky between strips of rock
 * (owner's sheet 12-29). It goes on with what the maps mostly put there: the tile itself, the pair it alternates with (rock faces), another tile that goes on by itself.
 * Returns how many tiles, the last ground_period of them repeat; 0 = the ground ends here (the rims of a plateau), or nothing fits */
static uint32_t nb_share(const build *b, uint16_t k, int d, uint16_t v) {  /* percent */
    const counter *c = cnt_get(&b->nb, nb_key(k, d));
    const uint32_t n = nb_count(b, k, d, v);
    return c && n >= 20 ? 100 * n / c->total : 0;
}
static int ground_period(int n) { return n > 1 ? 2 : 1; }
static int ground_on(const build *b, uint16_t k, uint16_t inner, int d, uint16_t out[3]) {
    const entry *s[512];
    if (nb_share(b, k, d, k) >= 40) { out[0] = k; return 1; }
    if (inner != EF_EMPTY && !k_dx[d] && nb_share(b, k, d, inner) >= 15 && nb_share(b, inner, d, k) >= 15) { out[0] = inner; out[1] = k; return 2; }
    const int n = by_count(cnt_get(&b->nb, nb_key(k, d)), s, 512);
    for (int i = 0; i < n; i++) {
        const uint16_t v = s[i]->v;
        if (v == EF_EMPTY || v >> 8 != k >> 8 || built(v) || (k_dx[d] && is_face(b, v)) || nb_share(b, k, d, v) < (k_dx[d] ? 40u : 15u)) continue;
        if (nb_share(b, v, d, v) >= 40) { out[0] = v; return 1; }
        if (k_dx[d]) continue;
        const entry *z[512];
        const int m = by_count(cnt_get(&b->nb, nb_key(v, d)), z, 512);
        for (int q = 0; q < m; q++) {
            const uint16_t w = z[q]->v;
            if (w == EF_EMPTY || w == v || built(w) || nb_share(b, v, d, w) < 15 || nb_share(b, w, d, v) < 15) continue;
            if (w == k) { out[0] = v; out[1] = k; return 2; }
            out[0] = v; out[1] = w; out[2] = v;
            return 3;
        }
    }
    return 0;
}
static int air_ground(const map_t *m, int li) {  /* this layer is the ground of a map with a moving background */
    const int set = m->set[0] & 255;
    if (!li || !scrolls(&m->layers[li]) || (set != 9 && set != 40 && set != 46)) return 0;
    for (int i = 0; i < li; i++) if (scrolls(&m->layers[i])) return 0;
    return 1;
}
/* the ground around the map's buildings: the most common non-built ground-layer tile beside a built cell */
static uint16_t paving(const build *b, const map_t *m) {
    counters c = {0};
    uint16_t best = EF_EMPTY;
    for (int y = 0; m->nlayers && y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            uint16_t g = m->layers[0].key[(size_t)y * m->w + x];
            if (g == EF_EMPTY || built(g) || is_face(b, g)) continue;
            int near = 0;
            for (int d = 0; !near && d < DIRN; d++) {
                int X = x + k_dx[d], Y = y + k_dy[d];
                if (X < 0 || X >= m->w || Y < 0 || Y >= m->h) continue;
                for (int li = 0; !near && li < m->nlayers; li++) {
                    uint16_t v = m->layers[li].key[(size_t)Y * m->w + X];
                    near = built(v) || is_face(b, v);
                }
            }
            if (near) cnt_add(&c, 0, g);
        }
    const entry *e = cnt_top(cnt_get(&c, 0), 0);
    if (e) best = e->v;
    cnt_free(&c);
    return best;
}

/* the middle line of a three-cell garden bed (its flanking lines are the bed's two rims) gets the bed's side tile; 0 = no */
static uint16_t bed_side(const map_t *m, const layer *l, int d, int line) {
    static const uint8_t side_tile[DIRN] = {0x60, 0x62, 0x51, 0x71};
    int across = d <= EF_R, W = m->w, H = m->h;
    if (line <= 0 || line >= (across ? H : W) - 1) return 0;
    int x = across ? (d == EF_L ? 0 : W - 1) : line, y = across ? line : (d == EF_T ? 0 : H - 1);
    size_t step = across ? (size_t)W : 1, at = (size_t)y * W + x;
    uint16_t a = l->key[at - step], c = l->key[at + step];
    int set = a >> 8, ai = a & 255, ci = c & 255;
    if (a == EF_EMPTY || c == EF_EMPTY || (c >> 8) != set || (set != 2 && set != 67)) return 0;
    if (ai >> 4 < 5 || ai >> 4 > 7 || ci >> 4 < 5 || ci >> 4 > 7 || (ai & 15) > 2 || (ci & 15) > 2) return 0;
    if (across ? (ai >> 4 != 5 || ci >> 4 != 7) : ((ai & 15) != 0 || (ci & 15) != 2)) return 0;
    return (uint16_t)(set << 8 | side_tile[d]);
}

/* the map's commonest ground-layer tile that is neither built nor a cliff face (first seen wins a tie), or EF_EMPTY */
static uint16_t common_ground(const build *b, const map_t *m) {
    if (!m->nlayers) return EF_EMPTY;
    size_t n = (size_t)m->w * m->h;
    uint32_t *cnt = calloc(65536, sizeof *cnt);
    if (!cnt) return EF_EMPTY;
    uint16_t best = EF_EMPTY;
    uint32_t top = 0;
    for (size_t i = 0; i < n; i++) {
        uint16_t k = m->layers[0].key[i];
        if (k != EF_EMPTY && !built(k) && !is_face(b, k)) cnt[k]++;
    }
    for (size_t i = 0; i < n; i++) {  /* first seen among the highest */
        uint16_t k = m->layers[0].key[i];
        if (k != EF_EMPTY && !built(k) && !is_face(b, k) && cnt[k] > top) { top = cnt[k]; best = k; }
    }
    free(cnt);
    return best;
}

static int same_fill(const fillrow *a, const fillrow *c) { return a->n == c->n && !memcmp(a->fill, c->fill, a->n * sizeof a->fill[0]); }

/* B88 G1 and G3 over the rows of one layer of one map (side, then line order) */
static int all_of(const fillrow *r, uint16_t k) {  /* the line's fill is k only */
    if (!r->n) return 0;
    for (int i = 0; i < r->n; i++)
        if (r->fill[i] != k) return 0;
    return 1;
}
/* B88 G6 (owner, 14-500): forest tile -> its bottom-edge tile */
static uint16_t forest_side(uint16_t k) { return k == 0x09e9 ? 0x0905 : 0; }
/* its outline against the sand on the left side: the cell next to the map, the corner under it, the bottom edge (owner: squiggly lines) */
static int forest_outline(uint16_t k, int d, uint16_t *side, uint16_t *corner, uint16_t *bottom) {
    if (k != 0x09e9 || d != EF_L) return 0;
    *side = 0x0924; *corner = 0x0905; *bottom = 0x0905;  /* 14-500's own: 9:24 right of its forest, the ledge line 9:05 under it */
    return 1;
}
/* the step where the filled forest's bottom edge drops to the side outline (owner 12-15: no square inside corner, no stray chip): the
 * game's own maps round that corner on the forest cell, with the sand's corner piece one layer up (14-500: 9:0d over 9:e9 at each of
 * its own steps, 9:05 to its right and 9:24 under it). So the first cell stays forest and the upper layer carries the piece. */
static uint16_t forest_corner(uint16_t k, int d) { return k == 0x09e9 && d == EF_L ? 0x090d : 0; }
static void finish_runs(ef_tables *t, const map_t *m, int li, int from, int to, uint16_t ground) {
    for (int d = 0; d < DIRN; d++) {
        int js[512], nj = 0;
        for (int i = from; i < to && nj < 512; i++)
            if (t->fill[i].side == d) js[nj++] = i;
        /* G1: an edge-cell line inside a run of equal edge tiles takes the run's commonest context fill (seen at least twice) */
        for (int a = 0, z; a < nj; a = z + 1) {
            z = a;
            while (z + 1 < nj && t->fill[js[z + 1]].edge == t->fill[js[a]].edge && t->fill[js[z + 1]].line == t->fill[js[z]].line + 1) z++;
            if (t->fill[js[a]].edge == EF_EMPTY) continue;
            int best = -1, bestn = 0;
            for (int q = a; q <= z; q++) {
                const fillrow *r = &t->fill[js[q]];
                if (r->how != FILL_CONTEXT) continue;
                int c = 0, seen = 0;
                for (int u = a; u <= z; u++) {
                    const fillrow *o = &t->fill[js[u]];
                    if (o->how == FILL_CONTEXT && same_fill(o, r)) { c++; if (u < q) seen = 1; }
                }
                if (!seen && c > bestn) { bestn = c; best = js[q]; }
            }
            if (best < 0 || bestn < 2) continue;
            for (int q = a; q <= z; q++) {
                fillrow *r = &t->fill[js[q]];
                if (r->how != FILL_EDGE) continue;
                r->how = FILL_CONTEXT; r->strong = t->fill[best].strong; r->n = t->fill[best].n;
                memcpy(r->fill, t->fill[best].fill, sizeof r->fill);
            }
        }
        /* G3: a left / right game-outside ground line over a line whose fill ends in water gets the shore above each water cell */
        if (li || d > EF_R) continue;
        uint16_t out = key_of(m, m->outside);
        for (int q = 0; q + 1 < nj; q++) {
            fillrow *u = &t->fill[js[q]];
            const fillrow *v = &t->fill[js[q + 1]];
            uint16_t w = v->n ? v->fill[v->n - 1] : EF_EMPTY, sh = shore_of(w);
            if (u->how != FILL_GAME || v->line != u->line + 1 || !sh || w == EF_EMPTY) continue;
            u->how = FILL_SHORE; u->strong = 1; u->n = v->n;
            memset(u->fill, 0, sizeof u->fill);
            for (int k = 0; k < v->n; k++) u->fill[k] = v->fill[k] == w ? sh : out;
        }
        /* G6: a forest runs on down over its edge line and plain ground to the next edge line (within 8 lines) */
        for (int q = 0; q + 1 < nj; q++) {
            const fillrow *r = &t->fill[js[q]];
            if (r->how == FILL_DOWN || !r->n || !forest_side(r->fill[0]) || !all_of(r, r->fill[0])) continue;
            uint16_t F = r->fill[0], T = forest_side(F);
            if (!all_of(&t->fill[js[q + 1]], T) || t->fill[js[q + 1]].line != r->line + 1) continue;
            int e = q + 2;
            while (e < nj && e - q - 1 < 8 && t->fill[js[e]].line == t->fill[js[e - 1]].line + 1 && all_of(&t->fill[js[e]], ground)) e++;
            if (e < nj && t->fill[js[e]].line == t->fill[js[e - 1]].line + 1 && all_of(&t->fill[js[e]], T)) {
                uint16_t side = 0, corner = 0, bottom = 0;
                int ol = forest_outline(F, d, &side, &corner, &bottom);
                for (int u = q + 1; u < e; u++) {
                    fillrow *o = &t->fill[js[u]];
                    o->how = FILL_DOWN; o->strong = 1;
                    memset(o->fill, 0, sizeof o->fill);
                    o->n = 0;
                    /* the step stays forest and the last line starts with plain ground: forest_steps rounds both corners */
                    if (ol && forest_corner(F, d)) { if (u != q + 1) o->fill[o->n++] = u == e - 1 ? ground : side; }
                    else if (ol) o->fill[o->n++] = side;
                    o->fill[o->n++] = F;
                }
                if (ol) {
                    fillrow *o = &t->fill[js[e]];
                    o->how = FILL_DOWN; o->strong = 1; o->n = 2;
                    memset(o->fill, 0, sizeof o->fill);
                    o->fill[0] = corner; o->fill[1] = bottom;
                }
            }
        }
    }
}

/* G6's corners, over the rows of one map: the upper layer's line gets the corner piece over the forest cell (the first cell of the
 * step line, the second of the last line); with no free line there, the straight outline */
static void forest_steps(ef_tables *t, const map_t *m, int from, int to) {
    for (int j = from; j < to; j++) {
        fillrow *r = &t->fill[j];
        if (!m->nlayers || r->layer != m->layers[0].index || r->how != FILL_DOWN || r->n < 1 || r->n > 2) continue;
        uint16_t F = r->fill[r->n - 1], piece = forest_corner(F, r->side), side = 0, corner = 0, bottom = 0;
        if (!piece || !forest_outline(F, r->side, &side, &corner, &bottom) || r->fill[0] == side) continue;
        fillrow *up = NULL;
        for (int li = 1; !up && li < m->nlayers; li++)
            for (int i = from; i < to; i++)
                if (t->fill[i].layer == m->layers[li].index && t->fill[i].side == r->side && t->fill[i].line == r->line) { up = &t->fill[i]; break; }
        if (up && (up->how == FILL_EMPTY || up->how == FILL_NONE)) {
            up->how = FILL_DOWN; up->strong = 1; up->n = 0;
            memset(up->fill, 0, sizeof up->fill);
            if (r->n > 1) up->fill[up->n++] = EF_EMPTY;
            up->fill[up->n++] = piece; up->fill[up->n++] = EF_EMPTY;
        } else {
            r->fill[0] = side; r->fill[1] = F; r->n = 2;
        }
    }
}

static int fill_period(const fillrow *r, int n) {  /* past its n cells a line repeats its last `period` */
    return r->how == FILL_BUILT || r->how == FILL_CLIFF || r->how == FILL_RECIPE || r->how == FILL_END || r->how == FILL_SHORE || r->how == FILL_FOREST ||
           r->how == FILL_DOWN || r->how == FILL_BAND ? 1
           : r->how == FILL_GROUND ? ground_period(n) : (r->how == FILL_CONTEXT || r->how == FILL_SIDE) && r->n > 2 ? 2 : n;
}
/* the cell k >= 1 steps out on a fill row, as the lookups read it (a line left to the game: its outside chip / nothing) */
static uint16_t line_cell(const map_t *m, const fillrow *r, int k) {
    if (r->how == FILL_EMPTY || r->how == FILL_NONE || r->how == FILL_GAME) return r->layer == m->layers[0].index ? key_of(m, m->outside) : EF_EMPTY;
    int n = r->n, per = fill_period(r, n);
    if (n < 1) return EF_EMPTY;
    return k <= n ? r->fill[k - 1] : r->fill[n - per + (k - n - 1) % per];
}

/* the cell k >= 1 steps out as ef_cell gives it: o = the line's edge object or NULL */
static uint16_t side_cell(const map_t *m, const fillrow *r, const objrow *o, int k) {
    if (o && o->nchain && (!r->strong || o->cls == CLS_BASE || o->cls == CLS_PAIR)) {
        if (k <= o->nchain) return o->chain[k - 1];
        if (o->how == HOW_REPEATS && o->loop) {
            int at = o->nchain + 1 - o->loop + (k - o->nchain - 1) % o->loop;
            return at ? o->chain[at - 1] : o->tile;
        }
    }
    return line_cell(m, r, k);
}

/* B90, over the rows of one map: a lake that leaves the map on the left / right runs on as a plain band, as 3-800's river does on its
 * own edge rows: plain water in its water lines, the straight top bank in the line above them, the straight bottom bank in the line
 * below, the map's ground in what is left of its bank lines (a guess strings one-off bank pieces together). 0 = no memory */
static int lake_sides(ef_tables *t, const map_t *m, int from, int to, uint16_t ground) {
    int W = m->w, H = m->h;
    if (m->recipe || m->nlayers < 1 || H < 1) return 1;
    int *at = malloc((size_t)H * sizeof *at);
    if (!at) return 0;
    for (int d = EF_L; d <= EF_R; d++) {
        int have = 0;
        for (int y = 0; y < H; y++) at[y] = -1;
        for (int i = from; i < to; i++) {
            const fillrow *r = &t->fill[i];
            if (r->side == d && r->layer == m->layers[0].index && r->line >= 0 && r->line < H && at[r->line] < 0) { at[r->line] = i; have++; }
        }
        if (have != H) continue;
#define EDGE(y) m->layers[0].key[(size_t)(y) * W + (d == EF_L ? 0 : W - 1)]
        for (int y = 0, z; y < H; y = z + 1) {
            z = y;
            if (!lake_tile(EDGE(y))) continue;
            while (z + 1 < H && lake_tile(EDGE(z + 1))) z++;
            int first = -1, last = -1;
            for (int q = y; q <= z; q++)
                if (lake_open(EDGE(q))) { if (first < 0) first = q; last = q; }
            if (first < 0) continue;
            for (int q = y; q <= z; q++) {
                uint16_t want;
                if (lake_open(EDGE(q))) want = 0x0e4c;
                else if (first < q && q < last) continue;
                else want = q == first - 1 ? 0x0e03 : q == last + 1 ? 0x0e13 : ground;
                fillrow *r = &t->fill[at[q]];
                int same = 1;
                for (int k = 1; k <= 8; k++) same &= line_cell(m, r, k) == want;
                if (same) continue;
                r->how = FILL_SHORE; r->strong = 1; r->n = 1;
                memset(r->fill, 0, sizeof r->fill);
                r->fill[0] = want;
            }
        }
#undef EDGE
    }
    free(at);
    return 1;
}

/* B90, over the rows of one map: the left / right fills read as trees. A row of trees that the fill runs on (a pair of forest tiles
 * repeating) and every tree standing half in the edge column are whole trees: all four rows, both halves. Each cell gets the ground
 * tile and the overlay tile that draw exactly the parts in it; a tree tile of the old fill that belongs to no whole tree goes (ground /
 * nothing). A forest tile repeated alone becomes the checker it stands for. 0 = no memory */
typedef struct {
    const ef_tables *t; const map_t *m;
    const int *at, *objat, *lay;  /* [(layer * 2 + side) * H + line] -> fill row, complete object row; the layers that have rows */
    int d, nlay;
} side_ctx;
static uint8_t tree_pair(int i) {  /* the other half's forest ground tile, 0 = none */
    switch (i) {
    case 0x9d: return 0x9e; case 0x9e: return 0x9d; case 0xad: return 0xae; case 0xae: return 0xad;
    case 0xbd: return 0xbe; case 0xbe: return 0xbd; case 0xff: return 0xfe; case 0xfe: return 0xff;
    default: return 0;
    }
}
static uint16_t side_old(const side_ctx *c, int n, int y, int k) {
    size_t i = (size_t)(c->lay[n] * 2 + c->d) * c->m->h + y;
    const objrow *o = c->objat[i] >= 0 ? &c->t->obj[c->objat[i]] : NULL;
    if (o && tree_parts(o->tile)) o = NULL;
    return side_cell(c->m, &c->t->fill[c->at[i]], o, k);
}
/* side_old, with a forest ground tile that repeats alone turned into its checker (the map's own phase at the edge) */
static uint16_t side_norm(const side_ctx *c, int n, int y, int k) {
    uint16_t v = side_old(c, n, y, k);
    if (n) return v;
    uint16_t far = side_old(c, n, y, 7);
    if (far != side_old(c, n, y, 8) || !tree_parts(far) || !tree_pair(far & 255) || !tree_parts(v)) return v;
    int i = far & 255;
    if ((v & 255) != i && (v & 255) != tree_pair(i)) return v;
    uint16_t e = c->m->layers[0].key[(size_t)y * c->m->w + (c->d == EF_L ? 0 : c->m->w - 1)];
    int base = e != EF_EMPTY && (e >> 8) == (far >> 8) && ((e & 255) == i || (e & 255) == tree_pair(i)) ? (e & 255) : tree_pair(i);
    return (uint16_t)((far & 0xff00) | (k % 2 == 0 ? base : tree_pair(base)));
}
static int tree_sides(ef_tables *t, const map_t *m, int from, int to, uint16_t ground) {
    int W = m->w, H = m->h, nl = m->nlayers;
    if (m->recipe || nl < 1 || W < 1 || H < 1) return 1;
    size_t cells = (size_t)nl * 2 * H;
    int *at = malloc((cells * 2 + (size_t)nl) * sizeof *at);
    uint8_t *fam = malloc((size_t)(H + 3) * 3);  /* [left column & 1][top row + 3]: a row of trees that runs on; then: trees half in the edge column */
    if (!at || !fam) { free(at); free(fam); return 0; }
    int *objat = at + cells, *lay = objat + cells;
    uint8_t *half_in = fam + (size_t)(H + 3) * 2;
    for (size_t i = 0; i < cells * 2; i++) at[i] = -1;
    for (int i = from; i < to; i++) {
        const fillrow *r = &t->fill[i];
        if (r->side > EF_R || r->line < 0 || r->line >= H) continue;
        for (int li = 0; li < nl; li++)
            if (m->layers[li].index == r->layer) { at[(size_t)(li * 2 + r->side) * H + r->line] = i; break; }
    }
    for (int i = 0; i < t->nobj; i++) {
        const objrow *r = &t->obj[i];
        if (r->sc != m->sc || r->id != m->id || !r->action || r->side > EF_R || r->y < 0 || r->y >= H) continue;
        for (int li = 0; li < nl; li++)
            if (m->layers[li].index == r->layer) {
                int *o = &objat[(size_t)(li * 2 + r->side) * H + r->y];
                if (*o < 0) *o = i;
                break;
            }
    }
    for (int d = EF_L; d <= EF_R; d++) {
        int nlay = 0, tset = 0;
        for (int li = 0; li < nl; li++)
            if (at[(size_t)(li * 2 + d) * H] >= 0) lay[nlay++] = li;
        if (!nlay || lay[0] != 0) continue;
        side_ctx c = {t, m, at, objat, lay, d, nlay};
        uint16_t out = m->outside ? key_of(m, m->outside) : EF_EMPTY;  /* what replaces a tree tile that goes: the game's outside */
        if (out == EF_EMPTY) out = ground;
        int edge = d == EF_L ? 0 : W - 1;
        memset(fam, 0, (size_t)(H + 3) * 3);
        for (int n = 0; n < nlay; n++)
            for (int y = 0; y < H; y++) {
                uint16_t e = m->layers[lay[n]].key[(size_t)y * W + edge];
                const uint8_t *parts = tree_parts(e);
                for (int q = 0; parts && q < 3 && parts[q] != 0xff; q++)
                    if ((parts[q] & 1) == (d == EF_L)) {
                        half_in[y - (parts[q] >> 1) + 3] = 1;
                        if (!tset) tset = e >> 8;
                    }
                /* a guess that wanders into forest tiles from another kind of cell is no forest */
                int real = t->fill[at[(size_t)(lay[n] * 2 + d) * H + y]].strong || tree_parts(e) != NULL;
                for (int k = 7; real && k <= 8; k++) {
                    uint16_t v = side_norm(&c, n, y, k);
                    parts = tree_parts(v);
                    for (int q = 0; parts && q < 3 && parts[q] != 0xff; q++) {
                        if ((parts[q] >> 1) >= 3) continue;
                        int xl = (d == EF_L ? -k : W - 1 + k) - (parts[q] & 1);
                        fam[(size_t)(((xl % 2) + 2) % 2) * (H + 3) + y - (parts[q] >> 1) + 3] = 1;
                        if (!tset) tset = v >> 8;
                    }
                }
            }
        for (int y = 0; y < H; y++) {
            uint8_t b[16];
            for (int k = 1; k <= 16; k++) {
                int x = d == EF_L ? -k : W - 1 + k;
                b[k - 1] = 0;
                for (int half = 0; half < 2; half++) {
                    int xl = x - half;
                    for (int part = 0; part < 4; part++) {
                        int top = y - part + 3;
                        if (xl == (d == EF_L ? -1 : W - 1) ? half_in[top] : fam[(size_t)(((xl % 2) + 2) % 2) * (H + 3) + top])
                            b[k - 1] |= (uint8_t)(1 << (part * 2 + half));
                    }
                }
            }
            for (int n = 0; n < nlay; n++) {
                uint16_t was[16], now[16];
                int same = 1, pairs = 1;
                for (int k = 1; k <= 16; k++) {
                    uint16_t v = side_norm(&c, n, y, k);
                    uint8_t tile = n == 0 ? k_tree_ground[b[k - 1]] : n == 1 ? k_tree_over[b[k - 1]] : 0;
                    if (tile && !(n && v != EF_EMPTY && !tree_parts(v))) v = (uint16_t)(tset << 8 | tile);  /* an upper cell of another thing stays */
                    else if (tree_parts(v)) v = n ? EF_EMPTY : out;
                    now[k - 1] = v;
                    was[k - 1] = side_old(&c, n, y, k);
                    same &= now[k - 1] == was[k - 1];
                }
                for (int k = 8; k < 16; k++) pairs &= now[k] == now[k - 2];
                if (same || !pairs) continue;  /* as it was; or no pair that repeats (not seen): the line stays */
                int cnt = 8;
                while (cnt > 2 && now[cnt - 1] == now[cnt - 3]) cnt--;
                if (cnt == 2 && now[0] == now[1]) cnt = 1;
                fillrow *r = &t->fill[at[(size_t)(lay[n] * 2 + d) * H + y]];
                r->how = FILL_SIDE; r->strong = 1; r->n = (uint8_t)cnt;
                memset(r->fill, 0, sizeof r->fill);
                memcpy(r->fill, now, (size_t)cnt * sizeof now[0]);
            }
        }
        /* the bottom corner: a tree half in the edge column whose trunk row lies below the map gets its other half there too, as lines
         * H .. H + 2 of this side (one cell each); only where the corner is plain ground (edge column a line of finished trees, the
         * side's last line no repeat), so nothing else draws trees there */
        const fillrow *bottom = NULL, *last = &t->fill[at[(size_t)(0 * 2 + d) * H + H - 1]];
        for (int i = from; i < to && !bottom; i++)
            if (t->fill[i].side == EF_B && t->fill[i].layer == m->layers[0].index && t->fill[i].line == edge) bottom = &t->fill[i];
        int lp = last->how == FILL_EMPTY || last->how == FILL_NONE || last->how == FILL_GAME ? 1 : fill_period(last, last->n);
        if (!bottom || bottom->how != FILL_FOREST || lp != 1) continue;
        fillrow first = t->fill[from];
        for (int y = H; y < H + 3; y++) {
            int bb = 0;
            for (int part = 0; part < 4; part++)
                if (y - part + 3 < H + 3 && half_in[y - part + 3]) bb |= 1 << (part * 2 + (d == EF_R));
            for (int n = 0; n < nlay && n < 2; n++) {
                uint8_t tile = (n ? k_tree_over : k_tree_ground)[bb];
                if (!tile) continue;
                if (!GROW(t->fill, t->nfill, t->capfill)) { free(at); free(fam); return 0; }
                fillrow *r = &t->fill[t->nfill++];
                memset(r, 0, sizeof *r);
                r->set = first.set; r->side = (uint8_t)d; r->layer = m->layers[lay[n]].index; r->sc = m->sc; r->id = m->id; r->line = y;
                r->edge = EF_EMPTY; r->how = FILL_SIDE; r->strong = 1; r->n = 1; r->fill[0] = (uint16_t)(tset << 8 | tile);
            }
        }
    }
    free(at); free(fam);
    return 1;
}

/* B92: a thicket (the ferns of village sets 13, 15, 28, 70) cut by the left / right edge runs on no more. Its lines on that side (a run of lines whose edge
 * tile or fill holds thicket pieces) all close on one column K = the farthest column where one of them already closes (else the
 * first): every line still repeating thicket, or closing nearer, keeps its own cells up to K - 1 (a nearer closure repeats the cell
 * before its closing piece) and takes the piece that closes the thicket toward that side at K (top line: the top corner, bottom
 * line: the bottom corner, between: the side edge), then the grass it is drawn on. A thicket that also reaches the top or bottom
 * edge is left as it is (its corner runs on) */
static int thicket_piece(uint16_t k) {
    static const uint8_t p[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x40, 0x41, 0x42, 0x44, 0x50, 0x51, 0x53, 0x54};
    int s = k >> 8;
    if (k == EF_EMPTY || !(s == 13 || s == 15 || s == 28 || s == 70)) return 0;
    for (size_t i = 0; i < sizeof p; i++)
        if ((k & 255) == p[i]) return 1;
    return 0;
}
static int thicket_line(const fillrow *r) {
    if (thicket_piece(r->edge)) return 1;
    for (int i = 0; i < r->n; i++)
        if (thicket_piece(r->fill[i])) return 1;
    return 0;
}
static void thicket_close(ef_tables *t, const map_t *m, int li, int from, int to) {
    static const uint8_t end[2][3] = {{0x30, 0x40, 0x50}, {0x34, 0x44, 0x54}};
    if (from == to || m->layers[li].index != m->layers[0].index) return;
    for (int i = from; i < to; i++) {  /* on any side, a fill reaching a piece that closes the thicket toward it ends there, in grass */
        fillrow *r = &t->fill[i];
        int k = 0;
        while (k < r->n && !thicket_end(r->fill[k], r->side)) k++;
        if (k == r->n) continue;
        uint16_t grass = (uint16_t)((r->fill[k] & 0xff00) | 0x24);
        int more = 0;
        for (int q = k + 1; q < r->n; q++) more |= r->fill[q] != grass;
        if (!more) continue;
        r->how = FILL_BAND; r->strong = 1;
        for (int q = k + 1; q < 8; q++) r->fill[q] = 0;
        r->fill[k + 1] = grass; r->n = (uint8_t)(k + 2);
    }
    for (int d = EF_L; d <= EF_R; d++) {
        int js[512], nj = 0, kc[512];
        for (int i = from; i < to && nj < 512; i++)
            if (t->fill[i].side == d && t->fill[i].line < m->h) js[nj++] = i;
        for (int a = 0, z; a < nj; a = z + 1) {
            z = a;
            if (!thicket_line(&t->fill[js[a]])) continue;
            while (z + 1 < nj && thicket_line(&t->fill[js[z + 1]]) && t->fill[js[z + 1]].line == t->fill[js[z]].line + 1) z++;
            if (t->fill[js[a]].line == 0 || t->fill[js[z]].line == m->h - 1) continue;
            int K = 0;
            for (int u = a; u <= z; u++) {
                const fillrow *r = &t->fill[js[u]];
                kc[u] = 0;
                for (int k = 0; k < r->n && !kc[u]; k++)
                    if (thicket_end(r->fill[k], d)) kc[u] = k + 1;
                if (kc[u] > K) K = kc[u];
            }
            if (!K) K = 1;
            if (K > 7) K = 7;
            for (int u = a; u <= z; u++) {
                fillrow *r = &t->fill[js[u]];
                if (!((!kc[u] && thicket_piece(line_cell(m, r, 9))) || (kc[u] && kc[u] < K))) continue;
                int n = kc[u] ? kc[u] - 1 : K - 1;
                uint16_t cells[8];
                for (int k = 1; k <= n; k++) cells[k - 1] = line_cell(m, r, k);
                uint16_t last = n ? cells[n - 1] : r->edge;
                for (int k = n; k < K - 1; k++) cells[k] = last;
                uint16_t ts = thicket_piece(r->edge) ? r->edge : 0;  /* the thicket's own sheet: its first piece on the line */
                for (int k = 0; !ts && k < r->n; k++)
                    if (thicket_piece(r->fill[k])) ts = r->fill[k];
                cells[K - 1] = (uint16_t)((ts & 0xff00) | end[d][u == a ? 0 : u == z ? 2 : 1]);
                cells[K] = (uint16_t)((ts & 0xff00) | 0x24);
                r->how = FILL_BAND; r->strong = 1;
                memset(r->fill, 0, sizeof r->fill);
                memcpy(r->fill, cells, (size_t)(K + 1) * sizeof cells[0]);
                r->n = (uint8_t)(K + 1);
            }
        }
    }
}

/* P3 (owner option b, non-tree bands): on the left / right of the ground layer, a run of 1-3 lines that repeats something else than
 * the map's ground (a ledge line, a fence, a stray strip), between two other lines, ends at the edge: plain ground from the first cell
 * out. Only where the game does the same: every edge tile has the ground beside it on that side in >= 15 % of its pairs, and each of
 * the next lines' cells (8 out) has the ground under / over it in >= 2 % of its pairs. Trees / the lake: tree_sides, lake_sides */
static int pair_share(const build *b, uint16_t a, int d, uint16_t v) {  /* permille of a's neighbours on side d that are v */
    const counter *c = cnt_get(&b->nb, nb_key(a, d));
    if (!c || !c->total) return 0;
    for (int i = 0; i < c->n; i++)
        if (c->e[i].v == v) return (int)(1000ull * c->e[i].c / c->total);
    return 0;
}
static int band_cand(const fillrow *r, uint16_t g) {
    if (!(r->how == FILL_OWN || r->how == FILL_BLOCK || r->how == FILL_CONTEXT || r->how == FILL_EDGE) || all_of(r, g)) return 0;
    for (int i = 0; i < r->n; i++)
        if (r->fill[i] == EF_EMPTY) return 0;
    return 1;
}
static void band_cuts(const build *b, const map_t *m, int li, int from, int to, uint16_t g) {
    if (g == EF_EMPTY || from == to || m->layers[li].index != m->layers[0].index) return;
    ef_tables *t = b->t;
    for (int d = EF_L; d <= EF_R; d++) {
        int js[512], nj = 0;
        for (int i = from; i < to && nj < 512; i++)
            if (t->fill[i].side == d) js[nj++] = i;
        for (int a = 0, z; a < nj; a = z + 1) {
            z = a;
            if (!band_cand(&t->fill[js[a]], g)) continue;
            while (z + 1 < nj && band_cand(&t->fill[js[z + 1]], g) && t->fill[js[z + 1]].line == t->fill[js[z]].line + 1) z++;
            int ok = z - a < 3 && a > 0 && z + 1 < nj && t->fill[js[a - 1]].line == t->fill[js[a]].line - 1 &&
                     t->fill[js[z + 1]].line == t->fill[js[z]].line + 1;
            for (int u = a; ok && u <= z; u++) {
                const fillrow *r = &t->fill[js[u]];  /* trees and the lake are tree_sides' / lake_sides' (any layer's edge cell too) */
                if (r->line >= m->h || ef_tree_or_water(r->edge)) { ok = 0; break; }
                for (int i = 0; i < r->n; i++)
                    if (ef_tree_or_water(r->fill[i])) ok = 0;
                for (int l2 = 0; l2 < m->nlayers; l2++)
                    if (ef_tree_or_water(m->layers[l2].key[(size_t)r->line * m->w + (d == EF_L ? 0 : m->w - 1)])) ok = 0;
            }
            for (int u = a; ok && u <= z; u++) {
                uint16_t e = t->fill[js[u]].edge;
                ok = e != EF_EMPTY && (e == g || pair_share(b, e, d, g) >= 150);
            }
            for (int k = 1; ok && k <= 8; k++) {
                uint16_t up = line_cell(m, &t->fill[js[a - 1]], k), down = line_cell(m, &t->fill[js[z + 1]], k);
                ok = (up == EF_EMPTY || up == g || pair_share(b, up, EF_B, g) >= 20) && (down == EF_EMPTY || down == g || pair_share(b, g, EF_B, down) >= 20);
            }
            for (int u = a; ok && u <= z; u++) {
                fillrow *r = &t->fill[js[u]];
                /* a ledge / contour line (only the edge tile, which the game sets beside itself on this side in >= 15 %) runs on */
                if (all_of(r, r->edge) && pair_share(b, r->edge, d, r->edge) >= 150) continue;
                r->how = FILL_BAND; r->strong = 1;
                memset(r->fill, 0, sizeof r->fill);
                r->fill[0] = g; r->n = 1;
            }
        }
    }
}

/* B89, over the rows of one map: every tree the bottom edge cuts is finished, both halves, on its own rows; no tree is started. Each
 * cell below the edge gets the ground tile and the overlay tile that draw exactly the tree parts in it; around them the line's own
 * fill stays, except its tree tiles (a guess that would start a tree): there the map's ground. 0 = no memory */
static uint16_t own_cell(const map_t *m, const fillrow *r, int k, uint16_t ground) {
    uint16_t v = line_cell(m, r, k);
    return tree_parts(v) ? ground : v;
}
static int tree_ends(ef_tables *t, const map_t *m, int from, int to, uint16_t ground) {
    int W = m->w, H = m->h, nl = m->nlayers, nlay = 0, found = 0;
    if (m->recipe || nl < 1 || W < 1) return 1;
    int *at = malloc((size_t)nl * W * sizeof *at + (size_t)nl * sizeof *at);  /* [layer][column] -> its bottom row; then the layers that have rows */
    uint8_t *trees = calloc((size_t)(W + 1) * 3 + (size_t)W * 6, 1);  /* [left column + 1][rows above the edge row] = tile set; bits; sets */
    if (!at || !trees) { free(at); free(trees); return 0; }
    int *lay = at + (size_t)nl * W;
    uint8_t *bits = trees + (size_t)(W + 1) * 3, *sets = bits + (size_t)W * 3;
    for (size_t i = 0; i < (size_t)nl * W; i++) at[i] = -1;
    for (int i = from; i < to; i++) {
        const fillrow *r = &t->fill[i];
        if (r->side != EF_B || r->line < 0 || r->line >= W) continue;
        for (int li = 0; li < nl; li++)
            if (m->layers[li].index == r->layer) { at[(size_t)li * W + r->line] = i; break; }
    }
    for (int li = 0; li < nl; li++)
        if (at[(size_t)li * W] >= 0) lay[nlay++] = li;
    if (!nlay || lay[0] != 0) { free(at); free(trees); return 1; }
    for (int n = 0; n < nlay; n++)  /* the trees cut (first seen: layer, column, part order) */
        for (int x = 0; x < W; x++) {
            uint16_t k = m->layers[lay[n]].key[(size_t)(H - 1) * W + x];
            const uint8_t *parts = k != EF_EMPTY && bottom_set(k >> 8) ? tree_parts(k) : NULL;
            for (int q = 0; parts && q < 3 && parts[q] != 0xff; q++) {
                int above = parts[q] >> 1, half = parts[q] & 1;
                uint8_t *tr = &trees[(size_t)(x - half + 1) * 3 + above];
                if (above < 3 && !*tr) { *tr = (uint8_t)(k >> 8); found = 1; }
            }
        }
    if (!found) { free(at); free(trees); return 1; }
    for (int xl = -1; xl < W; xl++)
        for (int above = 0; above < 3; above++) {
            uint8_t s = trees[(size_t)(xl + 1) * 3 + above];
            if (!s) continue;
            for (int depth = 0; depth < 3 - above; depth++)  /* the tree's rows above + 1 .. 3 */
                for (int half = 0; half < 2; half++) {
                    int x = xl + half;
                    if (x < 0 || x >= W) continue;
                    bits[(size_t)x * 3 + depth] |= (uint8_t)(1 << ((above + depth) * 2 + half));
                    if (!sets[(size_t)x * 3 + depth]) sets[(size_t)x * 3 + depth] = s;
                }
        }
    for (int x = 0; x < W; x++)
        for (int n = 0; n < nlay; n++) {
            int j = at[(size_t)lay[n] * W + x];
            if (j < 0) continue;
            fillrow *r = &t->fill[j];
            uint8_t tiles[3];
            int any = 0;
            for (int depth = 0; depth < 3; depth++) {
                tiles[depth] = n > 1 ? 0 : (n ? k_tree_over : k_tree_ground)[bits[(size_t)x * 3 + depth] << 2];
                any |= tiles[depth];
            }
            uint16_t ek = m->layers[lay[n]].key[(size_t)(H - 1) * W + x];
            int mine = ek != EF_EMPTY && bottom_set(ek >> 8) && tree_parts(ek) != NULL;
            if (n && !mine && r->how != FILL_EMPTY && r->how != FILL_NONE) continue;  /* another thing's own line (a roof, a repeat): it stays */
            if (!any && !(n && mine)) continue;  /* ground with no trunk or crown tile to place: the line stays as it is */
            uint16_t fill[4];
            for (int depth = 0; depth < 3; depth++)
                fill[depth] = tiles[depth] ? (uint16_t)(sets[(size_t)x * 3 + depth] << 8 | tiles[depth]) : n ? EF_EMPTY : own_cell(m, r, depth + 1, ground);
            fill[3] = n ? EF_EMPTY : own_cell(m, r, 4, ground);
            int c = 4;
            while (c > 1 && fill[c - 1] == fill[c - 2]) c--;
            r->how = FILL_FOREST; r->strong = 1; r->n = (uint8_t)c;
            memset(r->fill, 0, sizeof r->fill);
            memcpy(r->fill, fill, (size_t)c * sizeof fill[0]);
        }
    free(at); free(trees);
    return 1;
}

/* ... and a gap of one or two lines between filled ones takes the ground of the line beside it */
static void close_gaps(const build *b, const map_t *m, int li, int from, int to) {
    ef_tables *t = b->t;
    if (!air_ground(m, li)) return;
#define FILLED(i) ((i) >= from && (i) < to && t->fill[i].side == side && t->fill[i].n && t->fill[i].fill[0] != EF_EMPTY)
#define GROUND(i) (t->fill[i].n == 1 && !is_face(b, t->fill[i].fill[0]))
    for (int i = from; i < to; i++) {
        const int side = t->fill[i].side;
        int n = 0;
        while (n < 3 && i + n < to && t->fill[i + n].side == side && t->fill[i + n].how == FILL_NONE) n++;
        if (n && n < 3 && FILLED(i - 1) && FILLED(i + n) && (GROUND(i - 1) || GROUND(i + n)))
            for (int k = 0; k < n; k++) { fillrow *r = &t->fill[i + k]; r->how = FILL_GROUND; r->strong = 1; r->n = 1; r->fill[0] = t->fill[GROUND(i - 1) ? i - 1 : i + n].fill[0]; }
        if (n) i += n - 1;
    }
#undef FILLED
#undef GROUND
}

static int edge_lines(build *b, const map_t *m, int li, int set, uint16_t ground, uint16_t mground, uint16_t *seq) {  /* step 17, one layer */
    ef_tables *t = b->t;
    const layer *ly = &m->layers[li];
    const uint16_t *g = ly->key;
    int W = m->w, H = m->h;
    for (int d = 0; d < DIRN; d++) {
        if ((k_dx[d] && ly->rec[5]) || (k_dy[d] && ly->rec[6])) continue;  /* the game itself draws past a wrapping edge */
        if (m->kept >> d & 1) continue;
        int n_lines = k_dx[d] ? H : W, len = k_dx[d] ? W : H;
        uint16_t cliff = EF_EMPTY;  /* cliff_on's tile of the line above */
        int ends = 0;               /* the cliff of the lines above ends by itself: so do its other lines */
        for (int line = 0; line < n_lines; line++) {
            const uint16_t above = cliff;
            const int ended = ends;
            cliff = EF_EMPTY; ends = 0;
            for (int i = 0; i < len; i++) {
                int x = d == EF_L ? i : d == EF_R ? W - 1 - i : line, y = d == EF_T ? i : d == EF_B ? H - 1 - i : line;
                seq[i] = g[(size_t)y * W + x];
            }
            int ex = d == EF_L ? 0 : d == EF_R ? W - 1 : line, ey = d == EF_T ? 0 : d == EF_B ? H - 1 : line;
            fillrow r;
            memset(&r, 0, sizeof r);
            r.set = (uint8_t)set; r.side = (uint8_t)d; r.layer = ly->index; r.sc = m->sc; r.id = m->id; r.line = line; r.edge = seq[0];
            int p = period(seq, len);
            uint16_t after = li ? EF_EMPTY : ground;  /* what follows a structure */
            if (m->recipe) { r.how = FILL_RECIPE; r.n = 1; r.strong = 1; r.fill[0] = recipe(d, !li, seq[0], seq[1], m->layers[0].key[(size_t)ey * W + ex], &r.fill[1]); if (r.fill[1]) r.n = 2; }
            else if (seq[0] == EF_EMPTY) { r.how = FILL_EMPTY; r.n = 1; r.fill[0] = EF_EMPTY; }
            else if (bed_side(m, ly, d, line) && seq[0] != bed_side(m, ly, d, line)) {
                r.how = FILL_BUILT; r.strong = 1; r.n = 2; r.fill[0] = bed_side(m, ly, d, line); r.fill[1] = after;
            }
            else if (built(seq[0])) {
                r.how = FILL_BUILT; r.strong = 1;
                r.n = (uint8_t)closure(b, seq[0], d, r.fill);
                for (int z = r.n; z < 8; z++) r.fill[z] = 0;  /* a given-up search leaves its tries behind */
                r.fill[r.n++] = after;
            }
            else if (k_dx[d] && is_face(b, seq[0]) && !(!li && ly->cell[(size_t)ey * W + ex] == m->outside)) {  /* P2: the game's own outside runs on */
                r.how = FILL_CLIFF; r.strong = 1;
                if (seq[0] >> 8 != 40 && (m->sc != 9 || m->id != 720)) {  /* closed as before: the blue rock, which that way runs on already; a castle in the air */
                    cliff = ended ? EF_EMPTY : cliff_on(b, seq[0], d, above);
                    ends = cliff == EF_EMPTY;
                    for (int q = t->nfill, up = line; ends && !ended && q-- > 0 && t->fill[q].how == FILL_CLIFF && t->fill[q].line == --up;) t->fill[q].fill[0] = after;  /* its lines above */
                    r.n = 1; r.fill[0] = cliff == EF_EMPTY ? after : cliff;
                    if (!GROW(t->fill, t->nfill, t->capfill)) return 0;
                    t->fill[t->nfill++] = r;
                    continue;
                }
                r.n = (uint8_t)face_closure(b, seq[0], d, r.fill);
                for (int z = r.n; z < 8; z++) r.fill[z] = 0;
                uint16_t ok_ = !li && m->outside ? key_of(m, m->outside) : EF_EMPTY;  /* the map's outside is itself a face: close into it */
                r.fill[r.n++] = ok_ != EF_EMPTY && is_face(b, ok_) ? ok_ : after;
            }
            else if (!li && d == EF_B && forest_ground(seq[0])) {  /* a forest at the bottom edge closes: tree_ends finishes its trees */
                r.how = FILL_FOREST; r.strong = 1; r.n = 1; r.fill[0] = mground;
            }
            else if (!li && thicket_end(seq[0], d)) {  /* B90b: past a closing piece of the thicket comes the grass it is drawn on */
                r.how = FILL_END; r.strong = 1; r.n = 1; r.fill[0] = (uint16_t)((seq[0] & 0xff00) | 0x24);
            }
            else if (!li && d == EF_B && end_b(m, seq[0], &r.fill[0])) {
                r.how = FILL_END; r.strong = 1; r.n = r.fill[0] ? 1 : 0;
                r.fill[r.n++] = mground;
            }
            else if (!li && ly->cell[(size_t)ey * W + ex] == m->outside) { r.how = FILL_GAME; r.n = 1; r.fill[0] = EF_EMPTY; }
            else if (p) {
                r.how = FILL_OWN; r.p = (uint8_t)p; r.n = (uint8_t)p; r.strong = 1;
                for (int k = 1; k <= p; k++) r.fill[k - 1] = seq[(p - k % p) % p];
            } else {
                int found = 0;
                for (int q = 0; !found && q < t->nblock; q++) {  /* step 17c */
                    const block_t *bl = &t->block[q];
                    if (bl->set != set || bl->maps < 2) continue;
                    int rows = d <= EF_R, nl = rows ? bl->h : bl->w, n = rows ? bl->w : bl->h;
                    int in = (d == EF_L || d == EF_T) ? 1 : -1;
                    for (int lj = 0; !found && lj < nl; lj++)
                        for (int c = 0; c < n; c++) {
#define BL(j) bl->cell[rows ? lj * bl->w + (j) : (j) * bl->w + lj]
                            if (BL(c) != seq[0] || BL(((c + in) % n + n) % n) != seq[1]) continue;
                            for (int j = 1; j <= n; j++) r.fill[j - 1] = BL(((c - in * j) % n + n) % n);
#undef BL
                            r.how = FILL_BLOCK; r.n = (uint8_t)n; r.bw = bl->w; r.bh = bl->h; r.maps = bl->maps; r.strong = 1;
                            found = 1;
                            break;
                        }
                }
                if (!found && li) { r.how = FILL_NONE; r.n = 1; r.fill[0] = EF_EMPTY; const int on = air_ground(m, li) ? ground_on(b, seq[0], len > 1 ? seq[1] : EF_EMPTY, d, r.fill) : 0; if (on) { r.how = FILL_GROUND; r.strong = 1; r.n = (uint8_t)on; } }  /* upper layers only continue a real repeat */
                else if (!found) {  /* step 17d */
                    uint16_t a = seq[1], c0 = seq[0];
                    while (r.n < 8) {
                        const counter *c = cnt_get(&b->ctx, fill_key(set, d, a, c0));
                        if (!c) break;
                        const entry *best = NULL;  /* only tiles of this map's own sheets (maps of a set differ in their second sheet) */
                        for (int k = 0; k < c->n; k++) {
                            uint16_t v = c->e[k].v;
                            int own = v == EF_EMPTY || (m->set[0] >= 0 && (v >> 8) == (m->set[0] & 255)) || (m->set[1] >= 0 && (v >> 8) == (m->set[1] & 255));
                            if (own && (!best || c->e[k].c > best->c)) best = &c->e[k];
                        }
                        if (!best) break;
                        uint16_t n = best->v;
                        r.fill[r.n++] = n;
                        a = c0; c0 = n;
                        if (r.n >= 6) {
                            uint16_t rev[8];
                            for (int i = 0; i < r.n; i++) rev[i] = r.fill[r.n - 1 - i];
                            if (period(rev, r.n)) break;
                        }
                    }
                    r.how = r.n ? FILL_CONTEXT : FILL_EDGE;
                    int same = 1;  /* a context fill that only repeats the edge cell is a seamless row (the shore): keep it */
                    for (int q = 0; q < r.n; q++) same &= r.fill[q] == seq[0];
                    if (r.how == FILL_CONTEXT && d == EF_R && m->sc == 8 && m->id == 1611 && !same) {  /* its guessed lines: the old two-cell repeat */
                        memset(r.fill, 0, sizeof r.fill);
                        r.fill[0] = seq[1]; r.fill[1] = seq[0]; r.n = 2;
                    }
                    if (!r.n) { r.n = 1; r.fill[0] = seq[0]; }
                }
            }
            uint16_t own_out = !li && m->outside ? key_of(m, m->outside) : EF_EMPTY;  /* the map's own outside is never cut */
            for (int q = 0; r.how != FILL_BUILT && r.how != FILL_CLIFF && r.how != FILL_RECIPE && q < r.n; q++)
                if (built(r.fill[q]) || (k_dx[d] && is_face(b, r.fill[q]) && r.fill[q] != own_out)) {  /* no line may grow a structure (or, sideways, a cliff) */
                    r.how = built(r.fill[q]) ? FILL_BUILT : FILL_CLIFF; r.strong = 1; r.n = (uint8_t)(q + 1);
                    r.fill[q] = own_out != EF_EMPTY && is_face(b, own_out) ? own_out : after;  /* close into the map's own outside face */
                    for (int z = q + 1; z < 8; z++) r.fill[z] = 0;
                    if (k_dx[d] && q == 1 && r.fill[0] >> 8 == 9 && r.fill[0] != after && r.fill[1] == after) {  /* rock: a shadow the maps hardly ever have beside bare ground: what casts it was the cliff cut just now */
                        const counter *c = cnt_get(&b->nb, nb_key(r.fill[0], d));
                        if (c && 20 * nb_count(b, r.fill[0], d, after) < c->total) { r.fill[0] = after; r.fill[1] = 0; r.n = 1; }
                    }
                }
            if (!GROW(t->fill, t->nfill, t->capfill)) return 0;
            t->fill[t->nfill++] = r;
        }
    }
    return 1;
}

static int keep_closures(build *b) {
    ef_tables *t = b->t;
    for (int mi = 0; mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        uint64_t mk = map_key(m->sc, m->id);
        int up = -1;
        for (int li = 1; up < 0 && li < m->nlayers; li++)
            if (scrolls(&m->layers[li])) up = m->layers[li].index;
        if (up >= 0 && hm_get(&t->stack_ix, mk) < 0 && !hm_put(&t->stack_ix, mk, m->layers[0].index << 8 | up)) return 0;
    }
    for (int set = 0; set < 256; set++)
        for (int index = 0; index < 256; index++) {
            uint16_t k = (uint16_t)(set << 8 | index);
            if (!built(k)) continue;
            int pal = hm_get(&b->home_ix, k);
            const art *a = pal < 0 ? NULL : sheet_art(b, set, pal);
            if (a && a[index].ok && a[index].opaque < 1024 && !hm_put(&t->partial_ix, k, 1)) return 0;
            for (int d = 0; d < DIRN; d++) {
                if (!cnt_get(&b->nb, nb_key(k, d))) continue;
                if (!GROW(t->close, t->nclose, t->capclose) || !hm_put(&t->close_ix, nb_key(k, d), t->nclose)) return 0;
                ef_fill *c = &t->close[t->nclose++];
                memset(c, 0, sizeof *c);
                c->n = (uint8_t)closure(b, k, d, c->key);
                for (int z = c->n; z < 8; z++) c->key[z] = 0;
            }
        }
    return 1;
}

/* town roofs: an L-shaped roof shows a junction tile (rows 8-10, columns 6-7) at the top edge; the roof columns beside it are
 * finished to the junction column's height (their own middle tile repeated below the top). rows[from..to) = one layer's lines */
static void join_roofs(ef_tables *t, int from, int to) {
    for (int i = from; i < to; i++) {
        const fillrow *r = &t->fill[i];
        int row = (r->edge & 255) >> 4, col = r->edge & 15;
        if (r->side != EF_T || r->how != FILL_BUILT || (r->set != 2 && r->set != 67) || row < 8 || row > 10 || col < 6 || col > 7) continue;
        int height = r->n, line = r->line;
        for (int step = -1; step <= 1; step += 2)
            for (int j = line + step, at = i + step; at >= from && at < to; j += step, at += step) {
                fillrow *q = &t->fill[at];
                int qr = (q->edge & 255) >> 4, qc = q->edge & 15;
                if (q->side != EF_T || q->line != j || q->how != FILL_BUILT || qr < 8 || qr > 10 || qc >= 3 || q->n < 2 || q->n >= height || q->n >= 8) break;
                int add = (height > 8 ? 8 : height) - q->n;
                uint16_t top = q->fill[q->n - 2], after = q->fill[q->n - 1];
                for (int z = 0; z < add; z++) q->fill[q->n - 2 + z] = (uint16_t)((q->edge & 0xff00) | (0x90 + qc));
                q->n = (uint8_t)(q->n + add);
                q->fill[q->n - 2] = top; q->fill[q->n - 1] = after;
            }
    }
}

/* a picture house cut at the top with its door column standing on plain ground: that line takes the house's middle column */
static void join_doors(ef_tables *t, int from, int to) {
    for (int i = from; i < to; i++) {
        fillrow *r = &t->fill[i];
        if (r->side != EF_T || r->how == FILL_BUILT || i - 1 < from || i + 1 >= to) continue;
        const fillrow *a = &t->fill[i - 1], *c = &t->fill[i + 1];
        if (a->side != EF_T || c->side != EF_T || a->line != r->line - 1 || c->line != r->line + 1 || a->how != FILL_BUILT ||
            c->how != FILL_BUILT || (a->edge >> 4) != (c->edge >> 4))  /* same set, same sheet row */
            continue;
        int set = a->edge >> 8, row = (a->edge & 255) >> 4, r0, r1, c0, c1;
        if (set == 13 || set == 15 || set == 28 || set == 70) { r0 = 7; r1 = 10; c0 = 0; c1 = 4; }
        else if (set == 24 || set == 58 || set == 74 || set == 75) { r0 = 7; r1 = 11; c0 = 0; c1 = 4; }
        else if (set == 26) { r0 = 7; r1 = 10; c0 = 0; c1 = 4; }
        else continue;
        if (row < r0 || row > r1 || (a->edge & 15) < c0 || (a->edge & 15) > c1 || (c->edge & 15) < c0 || (c->edge & 15) > c1) continue;
        uint16_t after = a->fill[a->n - 1], fill[8] = {0};
        int n = template_of((uint16_t)(set << 8 | (row * 16 + c0 + 2)), EF_T, fill);
        if (n < 0) continue;
        fill[n++] = after;
        r->how = FILL_BUILT; r->n = (uint8_t)n; r->strong = 1;
        memcpy(r->fill, fill, sizeof r->fill);
    }
}

static int seamless_fill(build *b, const uint8_t *skip) {
    int longest = 0;
    for (int mi = 0; mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        if (m->w > longest) longest = m->w;
        if (m->h > longest) longest = m->h;
    }
    uint16_t *seq = malloc((size_t)longest * sizeof *seq + 1);
    int ok = seq != NULL;
    for (int mi = 0; ok && mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        int set = m->set[0] & 255;
        hmap seen = {0};
        for (int li = 0; ok && li < m->nlayers; li++)
            if (scrolls(&m->layers[li])) ok = layer_blocks(b, m, m->layers[li].key, set, &seen);
        hm_free(&seen);
        if (!m->nlayers) continue;
        const uint16_t *g = m->layers[0].key;
        for (int y = 0; ok && y < m->h; y++)
            for (int x = 0; ok && x < m->w; x++)
                for (int d = 0; d < DIRN; d++) {
                    int X = x - 2 * k_dx[d], Y = y - 2 * k_dy[d];
                    if (X < 0 || X >= m->w || Y < 0 || Y >= m->h) continue;
                    uint16_t a = g[(size_t)Y * m->w + X], c = g[(size_t)(y - k_dy[d]) * m->w + (x - k_dx[d])];
                    ok = cnt_add(&b->ctx, fill_key(set, d, a, c), g[(size_t)y * m->w + x]);
                }
    }
    ok = ok && sort_blocks(b);
    for (int mi = 0; ok && mi < b->nmaps; mi++) {
        const map_t *m = &b->maps[mi];
        int set = m->set[0] & 255;
        if (skip[mi] || !is_outdoor(b->cfg, set)) continue;
        uint16_t ground = paving(b, m), mground = common_ground(b, m);
        if (ok && hm_get(&b->t->ground_ix, map_key(m->sc, m->id)) < 0) ok = hm_put(&b->t->ground_ix, map_key(m->sc, m->id), ground);
        int map_from = b->t->nfill;
        for (int li = 0; ok && li < m->nlayers; li++)
            if (scrolls(&m->layers[li])) {
                int from = b->t->nfill;
                ok = edge_lines(b, m, li, set, ground, mground, seq);
                if (ok) close_gaps(b, m, li, from, b->t->nfill);
                if (ok) finish_runs(b->t, m, li, from, b->t->nfill, mground);
                if (ok) thicket_close(b->t, m, li, from, b->t->nfill);
                if (ok) band_cuts(b, m, li, from, b->t->nfill, mground);
                join_doors(b->t, from, b->t->nfill);
                join_roofs(b->t, from, b->t->nfill);
            }
        if (ok) forest_steps(b->t, m, map_from, b->t->nfill);
        ok = ok && lake_sides(b->t, m, map_from, b->t->nfill, mground) && tree_ends(b->t, m, map_from, b->t->nfill, mground);
        ok = ok && tree_sides(b->t, m, map_from, b->t->nfill, mground);
    }
    free(seq);
    return ok;
}

/* ---- the lookups ---- */
static int index_tables(ef_tables *t) {
    t->chain = calloc((size_t)(t->nobj ? t->nobj : 1), sizeof *t->chain);
    t->line = calloc((size_t)(t->nfill ? t->nfill : 1), sizeof *t->line);
    if (!t->chain || !t->line) return 0;
    for (int i = 0; i < t->nobj; i++) {
        const objrow *r = &t->obj[i];
        ef_chain *c = &t->chain[i];
        c->n = r->nchain;
        c->flags = (uint8_t)((r->how == HOW_REPEATS ? EF_REPEATS : 0) | (r->nchain ? 0 : EF_MIRROR) |
                             (r->cls == CLS_BASE || r->cls == CLS_PAIR ? EF_BASE : 0));
        c->period = r->loop;
        memcpy(c->key, r->chain, sizeof c->key);
        uint64_t k = obj_key(r->sc, r->id, r->layer, r->side, r->side <= EF_R ? r->y : r->x);
        if (r->action && hm_get(&t->obj_ix, k) < 0 && !hm_put(&t->obj_ix, k, i)) return 0;
    }
    for (int i = 0; i < t->nfill; i++) {
        const fillrow *r = &t->fill[i];
        ef_fill *f = &t->line[i];
        f->n = r->how == FILL_EMPTY || r->how == FILL_GAME || r->how == FILL_NONE ? 0 : r->n;
        f->period = (uint8_t)fill_period(r, f->n);
        f->caps = r->how == FILL_END && r->n ? (uint8_t)(r->n - 1) : 0;
        f->trees = r->how == FILL_FOREST;
        f->side = r->how == FILL_SIDE;
        memcpy(f->key, r->fill, sizeof f->key);
        uint64_t k = obj_key(r->sc, r->id, r->layer, r->side, r->line);
        if (hm_get(&t->fill_ix, k) < 0 && !hm_put(&t->fill_ix, k, i)) return 0;
    }
    return 1;
}

/* The game draws its outside chip (gray, grass) past such an edge, over the sky it has drawn there itself. OPEN: fewer empty cells than this are holes, no open edge */
enum { OPEN = 10 };
static int open_cell(const map_t *m, int x, int y) { for (int l = 0; l < m->nlayers; l++) if (m->layers[l].key[(size_t)y * (size_t)m->w + (size_t)x] != EF_EMPTY && m->layers[l].cell[(size_t)y * (size_t)m->w + (size_t)x] & 255) return 0; return 1; }
static int open_edges(build *b) {
    for (int i = 0; i < b->nmaps; i++) {
        const map_t *m = &b->maps[i];
        if (!m->sky || m->view3d || m->w < 1 || m->h < 1) continue;
        for (int pass = 0, n = 0; pass < 2; pass++)
            for (int s = EF_L; s <= EF_B; s++)
                for (int p = 0; p < (s <= EF_R ? m->h : m->w) && (!pass || n >= OPEN); p++) {
                    const uint64_t k = obj_key(m->sc, m->id, 0, s, p);
                    if (!open_cell(m, s == EF_L ? 0 : s == EF_R ? m->w - 1 : p, s == EF_T ? 0 : s == EF_B ? m->h - 1 : p)) continue;
                    n += !pass;
                    if (pass && hm_get(&b->t->open_ix, k) < 0 && !hm_put(&b->t->open_ix, k, 1)) return 0;
                }
    }
    return 1;
}
/* The background (sky, hills) scrolls at half speed; where a map can be climbed to its top, a view taller than the original's looks over the background's own top: black
 * (owner's sheet 12-29). There each column goes on upwards with what the maps mostly put above its tile, up to the sky that stays above itself */
enum { SKY_UP = 8 };
static int sky_above(build *b) {
    ef_tables *t = b->t;
    for (int i = 0; i < b->nmaps; i++) {
        const map_t *m = &b->maps[i];
        if (m->view3d || m->nlayers < 2 || m->w < 1 || m->h < 1 || m->layers[0].index || scrolls(&m->layers[0]) || m->layers[0].rec[6] || !scrolls(&m->layers[1])) continue;
        const uint64_t mk = map_key(m->sc, m->id);
        if (hm_get(&t->sky_ix, mk) >= 0) continue;
        if (!hm_put(&t->sky_ix, mk, t->nsky)) return 0;
        for (int up = 0; up < SKY_UP; up++)
            for (int x = 0; x < m->w; x++) {
                const uint16_t k = up ? t->sky[t->nsky - m->w] : m->layers[0].key[x];
                const entry *e = k == EF_EMPTY ? NULL : cnt_top(cnt_get(&b->nb, nb_key(k, EF_T)), 1);
                if (!GROW(t->sky, t->nsky, t->capsky)) return 0;
                t->sky[t->nsky++] = e && e->v >> 8 == k >> 8 ? e->v : k;
            }
    }
    return 1;
}
static const layer *copy_layer(const build *b, int sc, int id, int index, const map_t **m) {
    for (int i = 0; i < b->nmaps; i++) {
        if (b->maps[i].sc != sc || b->maps[i].id != id) continue;
        *m = &b->maps[i];
        for (int l = 0; l < b->maps[i].nlayers; l++) if (b->maps[i].layers[l].index == index) return &b->maps[i].layers[l];
    }
    return NULL;
}
static int copies(build *b) {
    for (int i = 0; i < COPIES; i++) {
        const copy_t *c = &k_copy[i];
        const map_t *m = NULL, *to = NULL;
        const layer *l = copy_layer(b, c->sc, c->from, c->fl, &m);
        const int at = copy_map(c->sc, c->map);
        if (!l || !l->key || c->fx + c->fw > m->w || c->fy + c->fh > m->h || at < 0 || !copy_layer(b, c->sc, c->map, c->layer, &to) || to->w != k_copied[at].w || to->h != k_copied[at].h) continue;
        uint16_t *k = b->t->copied[i] = malloc((size_t)c->fw * (size_t)c->fh * sizeof *k);
        if (!k) return 0;
        for (int y = 0; y < c->fh; y++) for (int x = 0; x < c->fw; x++) k[y * c->fw + x] = l->key[(size_t)(c->fy + y) * (size_t)m->w + (size_t)(c->fx + x)];
    }
    return 1;
}
static int copied(const ef_tables *t, int scen, int map, int layer, int col, int row, uint16_t *key) {
    if (copy_map(scen, map) < 0) return 0;
    for (int i = COPIES; i--;) {
        const copy_t *c = &k_copy[i];
        if (c->sc != scen || c->map != map || c->layer != layer || !t->copied[i] || col < c->x0 || col > c->x1 || row < c->y0 || row > c->y1) continue;
        *key = t->copied[i][(row - c->y0) % c->fh * c->fw + (col - c->x0) % c->fw];
        return 1;
    }
    return 0;
}

ef_tables *ef_build(const ef_files *fs, const ef_config *cfg) {
    build b;
    memset(&b, 0, sizeof b);
    b.fs = fs; b.cfg = cfg;
    b.t = calloc(1, sizeof *b.t);
    int ok = b.t != NULL;
    for (int sc = 0; ok && sc < 16; sc++)
        if (sc != 13) ok = load_scenario(&b, sc);
    ok = ok && b.nmaps > 0 && count_neighbours(&b);
    if (ok) {
        find_faces(&b);
        find_kept(&b);
        find_recipe(&b);
        for (int mi = 0; ok && mi < b.nmaps; mi++) {
            uint64_t k = map_key(b.maps[mi].sc, b.maps[mi].id);
            if (b.maps[mi].recipe && hm_get(&b.t->recipe_ix, k) < 0) ok = hm_put(&b.t->recipe_ix, k, 1);
            if (ok && b.maps[mi].kept && hm_get(&b.t->kept_ix, k) < 0) ok = hm_put(&b.t->kept_ix, k, b.maps[mi].kept);
        }
    }
    uint8_t *skip = ok ? calloc((size_t)b.nmaps, 1) : NULL;
    ok = ok && skip;
    for (int mi = 0; ok && cfg->sky_rule && mi < b.nmaps; mi++)
        if (backdrop(&b, &b.maps[mi])) {
            skip[mi] = 1;
            uint64_t k = map_key(b.maps[mi].sc, b.maps[mi].id);
            if (hm_get(&b.t->back_ix, k) < 0) ok = hm_put(&b.t->back_ix, k, 1);
        }
    for (int mi = 0; ok && mi < b.nmaps; mi++)
        if (!b.maps[mi].recipe) ok = edge_objects(&b, &b.maps[mi]);
    if (ok) two_wide(&b);
    ok = ok && bases(&b);
    if (ok) {  /* B88: a set-13 tree piece on an upper layer is not completed downward at the bottom edge (loose trees stop there) */
        int n = 0;
        for (int i = 0; i < b.t->nobj; i++) {
            const objrow *r = &b.t->obj[i];
            int ground = -1;
            for (int mi = 0; mi < b.nmaps; mi++)
                if (b.maps[mi].sc == r->sc && b.maps[mi].id == r->id && b.maps[mi].nlayers) { ground = b.maps[mi].layers[0].index; break; }
            if (r->side == EF_B && r->layer != ground && tree_top(r->tile)) continue;
            b.t->obj[n++] = *r;
        }
        b.t->nobj = n;
    }
    if (ok) {  /* the passes above read every map's rows; only now drop the backdrop maps' own */
        int n = 0;
        for (int i = 0; i < b.t->nobj; i++)
            if (!cfg->sky_rule || hm_get(&b.t->back_ix, map_key(b.t->obj[i].sc, b.t->obj[i].id)) < 0) b.t->obj[n++] = b.t->obj[i];
        b.t->nobj = n;
    }
    ok = ok && keep_closures(&b) && seamless_fill(&b, skip) && !b.failed;
    if (ok) {  /* B90: a tree tile at the left / right edge of a line tree_sides fills is not an object any more */
        hmap lines = {0};
        for (int i = 0; ok && i < b.t->nfill; i++) {
            const fillrow *r = &b.t->fill[i];
            uint64_t k = obj_key(r->sc, r->id, r->layer, r->side, r->line);
            if (r->side <= EF_R && hm_get(&lines, k) < 0) ok = hm_put(&lines, k, i);
        }
        int n = 0;
        for (int i = 0; ok && i < b.t->nobj; i++) {
            const objrow *r = &b.t->obj[i];
            if (r->side <= EF_R && tree_parts(r->tile) && hm_get(&lines, obj_key(r->sc, r->id, r->layer, r->side, r->y)) >= 0) continue;
            b.t->obj[n++] = *r;
        }
        if (ok) b.t->nobj = n;
        hm_free(&lines);
    }
    ok = ok && index_tables(b.t) && copies(&b) && open_edges(&b) && sky_above(&b);

    free(skip);
    for (int i = 0; i < b.nmaps; i++) free_map(&b.maps[i]);
    for (int i = 0; i < b.nsheet; i++) free(b.sheet[i]);
    free(b.maps); free(b.sheet);
    hm_free(&b.sheet_ix); hm_free(&b.home_ix); hm_free(&b.done); hm_free(&b.green_ix);
    cnt_free(&b.nb); cnt_free(&b.nb2); cnt_free(&b.ctx);
    if (!ok) { ef_free(b.t); return NULL; }
    return b.t;
}

void ef_free(ef_tables *t) {
    if (!t) return;
    free(t->obj); free(t->fill); free(t->block); free(t->chain); free(t->line);
    free(t->close);
    for (int i = 0; i < COPIES; i++) free(t->copied[i]);
    hm_free(&t->obj_ix); hm_free(&t->fill_ix); hm_free(&t->back_ix); hm_free(&t->close_ix); hm_free(&t->ground_ix); hm_free(&t->partial_ix); hm_free(&t->stack_ix); hm_free(&t->recipe_ix); hm_free(&t->kept_ix); hm_free(&t->open_ix); hm_free(&t->sky_ix); free(t->sky);
    free(t);
}

const ef_chain *ef_object(const ef_tables *t, int scen, int map, int layer, int side, int pos) {
    if (!t || pos < 0) return NULL;
    int i = hm_get(&t->obj_ix, obj_key(scen, map, layer, side, pos));
    return i < 0 ? NULL : &t->chain[i];
}
const ef_fill *ef_line(const ef_tables *t, int scen, int map, int layer, int side, int line) {
    if (!t || line < 0) return NULL;
    int i = hm_get(&t->fill_ix, obj_key(scen, map, layer, side, line));
    return i < 0 ? NULL : &t->line[i];
}
uint16_t ef_cell(const ef_tables *t, int scen, int map, int layer, int side, int line, int k) {
    const ef_chain *c = ef_object(t, scen, map, layer, side, line);
    const ef_fill *f = ef_line(t, scen, map, layer, side, line);
    if (k < 1) return EF_GAME;
    int i = f ? hm_get(&t->fill_ix, obj_key(scen, map, layer, side, line)) : -1;
    int strong = i >= 0 && t->fill[i].strong;  /* the line repeats by itself: that beats a guessed object */
    if (c && c->n && (!strong || (c->flags & EF_BASE))) {
        if (k <= c->n) return c->key[k - 1];
        if (c->flags & EF_REPEATS) {  /* [edge tile, key...], the last `period` of them again and again */
            int at = c->n + 1 - c->period + (k - c->n - 1) % c->period;
            if (at) return c->key[at - 1];
            const objrow *r = &t->obj[hm_get(&t->obj_ix, obj_key(scen, map, layer, side, line))];
            return r->tile;
        }
    }
    if (!f || !f->n) return EF_GAME;
    if (k <= f->n) return f->key[k - 1];
    return f->key[f->n - f->period + (k - f->n - 1) % f->period];
}
int ef_kept(const ef_tables *t, int scen, int map) { const int i = hm_get(&t->kept_ix, map_key(scen, map)); return i < 0 ? 0 : i; }
int ef_backdrop(const ef_tables *t, int scen, int map) { return t && hm_get(&t->back_ix, map_key(scen, map)) >= 0; }

/* a corner runs the side's edge line on; B90: not a line of whole trees (its crowns would stack): the game's outside there */
static uint16_t side_run(const ef_tables *t, int scen, int map, int layer, int sx, int yc, int kx, int corner) {
    const ef_fill *f = corner ? ef_line(t, scen, map, layer, sx, yc) : NULL;
    return f && f->side ? EF_GAME : ef_cell(t, scen, map, layer, sx, yc, kx);
}
static uint16_t outside_of(const ef_tables *t, int scen, int map, int layer, int w, int h, int col, int row) {
    int outx = col < 0 || col >= w, outy = row < 0 || row >= h;
    if (!t || w <= 0 || h <= 0 || (!outx && !outy)) return EF_GAME;
    int xc = col < 0 ? 0 : col >= w ? w - 1 : col, yc = row < 0 ? 0 : row >= h ? h - 1 : row;
    int kx = col < 0 ? -col : col - w + 1, ky = row < 0 ? -row : row - h + 1, sx = col < 0 ? EF_L : EF_R, sy = row < 0 ? EF_T : EF_B;
    uint16_t v = outy ? ef_cell(t, scen, map, layer, sy, xc, ky) : EF_GAME;
    if (outx && row >= h && kx == 1) {  /* B90: the other half of a tree that stands half in the edge column, below the map */
        const ef_fill *half = ef_line(t, scen, map, layer, sx, row);
        if (half && half->n && half->key[0] != EF_EMPTY) return half->key[0];
    }
    if (outx && v == EF_GAME) return side_run(t, scen, map, layer, sx, yc, kx, outy);
    if (outx && row >= h && layer && v != EF_EMPTY) {  /* rock that ends beside the map ends below it, too: no block of it in the corner (8:708, 8:718) */
        const ef_fill *side = ef_line(t, scen, map, layer, sx, yc);
        if (side && side->n == 1 && side->key[0] == EF_EMPTY) return EF_EMPTY;
    }
    if (outx && hm_get(&t->recipe_ix, map_key(scen, map)) >= 0) return v;
    if (outx && (v == EF_EMPTY || !built(v))) {
        /* a corner: copying the edge column into every column past it stripes a checkered fill, so follow the side's repeat */
        const ef_fill *f = ef_line(t, scen, map, layer, sx, yc);
        int p = f && f->n && f->period && f->period <= w ? f->period : 1;
        int x = col < 0 ? ((col % p) + p) % p : w - p + (col - w) % p;
        if (p > 1) {  /* P2: the p columns end in different tiles (not a checker in phase): repeating them would stripe; run the row on */
            const ef_fill *a = ef_line(t, scen, map, layer, sy, col < 0 ? 0 : w - p);
            for (int j = 1; a && j < p; j++) {
                const ef_fill *e2 = ef_line(t, scen, map, layer, sy, (col < 0 ? 0 : w - p) + j);
                int same = e2 && e2->n == a->n;
                if (same && a->trees && e2->trees) continue;  /* B89: the halves of a row of finished trees are in phase: the row of trees runs on */
                for (int q = 0; same && q < a->n; q++) {
                    int hit = 0;
                    for (int u = 0; u < e2->n; u++) hit |= e2->key[u] == a->key[q];
                    same = hit;
                }
                if (!same) {
                    uint16_t s2 = side_run(t, scen, map, layer, sx, yc, kx, 1);
                    if (s2 != EF_GAME) return s2;
                    break;
                }
            }
        }
        v = ef_cell(t, scen, map, layer, sy, x, ky);
        const ef_fill *e = ef_line(t, scen, map, layer, sy, x);
        if (e && e->caps && ky <= e->caps) v = e->key[e->n - 1];  /* B88: a structure's cap stays under it; the corner gets the ground */
        if (e && e->trees && e->n && p == 1) v = e->key[e->n - 1];  /* B89: one column of finished trees is not smeared sideways either */
        if (f && p == 1 && tree_parts(v)) v = EF_GAME;  /* B90: nor any other single column's tree tile (a tree finished above the top edge) */
        return v == EF_GAME ? side_run(t, scen, map, layer, sx, yc, kx, 1) : v;
    }
    if (outx && v != EF_EMPTY && built(v)) {  /* a corner beside a building: finish that row of it, then ground */
        int i = hm_get(&t->close_ix, nb_key(v, sx));
        if (i >= 0 && kx <= t->close[i].n) return t->close[i].key[kx - 1];
        int g = hm_get(&t->ground_ix, map_key(scen, map));
        return layer == 0 && g >= 0 ? (uint16_t)g : EF_EMPTY;
    }
    return v;
}

/* a roof corner on the ground layer is partly see-through and would show black: the ground goes under it, the tile one layer up */
uint16_t ef_outside(const ef_tables *t, int scen, int map, int layer, int w, int h, int col, int row) {
    uint16_t c;
    if (t && !layer && t->open_ix.n) {
        const int outx = col < 0 || col >= w, side = outx ? col < 0 ? EF_L : EF_R : row < 0 ? EF_T : EF_B, pos = outx ? row < 0 ? 0 : row >= h ? h - 1 : row : col;
        if ((outx || row < 0 || row >= h) && hm_get(&t->open_ix, obj_key(scen, map, 0, side, pos)) >= 0) return EF_EMPTY;
    }
    if (t && !layer && row < 0) {
        const int at = hm_get(&t->sky_ix, map_key(scen, map));
        if (at >= 0) return t->sky[at + ((row < -SKY_UP ? SKY_UP : -row) - 1) * w + ((col % w) + w) % w];
    }
    if (t && (row < 0 || row >= h || col < 0 || col >= w) && copied(t, scen, map, layer, col, row, &c)) return c;
    uint16_t v = outside_of(t, scen, map, layer, w, h, col, row);
    int st = t && hm_get(&t->recipe_ix, map_key(scen, map)) < 0 ? hm_get(&t->stack_ix, map_key(scen, map)) : -1;
    if (st < 0 || (layer != st >> 8 && layer != (st & 255))) return v;
    uint16_t low = layer == st >> 8 ? v : outside_of(t, scen, map, st >> 8, w, h, col, row);
    int g = hm_get(&t->ground_ix, map_key(scen, map));
    if (low == EF_EMPTY || low == EF_GAME || hm_get(&t->partial_ix, low) < 0 || g < 0 || g == EF_EMPTY) return v;
    uint16_t up = layer == st >> 8 ? outside_of(t, scen, map, st & 255, w, h, col, row) : v;
    if (up != EF_EMPTY && up != EF_GAME) return v;  /* the upper layer has its own tile there */
    return layer == st >> 8 ? (uint16_t)g : low;
}

/* ---- TEST: the python tool's files ---- */
static void put_keys(FILE *f, const uint16_t *k, int n, const char *sep) {
    for (int i = 0; i < n; i++) {
        char s[8];
        key_name(k[i], s);
        fprintf(f, "%s%s", i ? sep : "", s);
    }
}
static void put_share(FILE *f, double v) {  /* Python's str(round(v, 2)) */
    char s[32];
    snprintf(s, sizeof s, "%.2f", v);
    size_t n = strlen(s);
    if (s[n - 1] == '0') s[n - 1] = 0;
    fputs(s, f);
}
static FILE *out_file(const char *dir, const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return fopen(path, "wb");
}

int ef_dump_tsv(const ef_tables *t, const char *dir) {
    static const char *const cls[] = {"object", "wall/structure", "opaque pair", "base"},
                      *const how[] = {"context", "tile", "none", "repeats", "pair", "base"};
    FILE *f = out_file(dir, "B80-edge-objects.tsv");
    if (!f) return 1;
    fputs("tileset\tplace\tscenario\tmap\tedge\tx\ty\tlayer\ttile\tcomplete_with\tclass\tshare\trun\tfrom\taction\n", f);
    for (int i = 0; i < t->nobj; i++) {
        const objrow *r = &t->obj[i];
        fprintf(f, "%d\t%s\t%d\t%d\t%c\t%d\t%d\t%d\t", r->s0, r->outdoor ? "outdoor" : "indoor", r->sc, r->id, k_side[r->side], r->x, r->y, r->layer);
        put_keys(f, &r->tile, 1, "");
        fputc('\t', f);
        if (r->nchain) put_keys(f, r->chain, r->nchain, " ");
        else fputs("mirror", f);
        fprintf(f, "\t%s\t", cls[r->cls]);
        if (r->zero_share) fputc('0', f);
        else put_share(f, r->share);
        fprintf(f, "\t%d\t%s", r->run, how[r->how]);
        if (r->how == HOW_REPEATS) fprintf(f, "/%d", r->loop);
        fprintf(f, "\t%s\n", r->action ? "complete" : "leave (wall/void)");
    }
    int bad = fclose(f) != 0;
    if (!(f = out_file(dir, "B80-cliff-blocks.tsv"))) return 1;
    fputs("tileset\tw\th\tmaps\trows (cells , separated; rows | separated)\n", f);
    for (int i = 0; i < t->nblock; i++) {
        const block_t *b = &t->block[i];
        fprintf(f, "%d\t%d\t%d\t%d\t", b->set, b->w, b->h, b->maps);
        for (int j = 0; j < b->h; j++) {
            if (j) fputc('|', f);
            put_keys(f, b->cell + j * b->w, b->w, ",");
        }
        fputc('\n', f);
    }
    bad |= fclose(f) != 0;
    if (!(f = out_file(dir, "B80-cliff-fill.tsv"))) return 1;
    fputs("tileset\tscenario\tmap\tside\tline\tedge tile\tmethod\tfill (outward from the edge; repeat the last period)\tlayer\n", f);
    for (int i = 0; i < t->nfill; i++) {
        const fillrow *r = &t->fill[i];
        fprintf(f, "%d\t%d\t%d\t%c\t%d\t", r->set, r->sc, r->id, k_side[r->side], r->line);
        put_keys(f, &r->edge, 1, "");
        fputc('\t', f);
        switch (r->how) {
        case FILL_EMPTY: fputs("empty", f); break;
        case FILL_OWN: fprintf(f, "own period %d", r->p); break;
        case FILL_BLOCK: fprintf(f, "block %dx%d (%d maps)", r->bw, r->bh, r->maps); break;
        case FILL_CONTEXT: fputs("context", f); break;
        case FILL_GAME: fputs("game outside", f); break;
        case FILL_NONE: fputs("none", f); break;
        case FILL_BUILT: fputs("built", f); break;
        case FILL_CLIFF: fputs("cliff", f); break;
        case FILL_RECIPE: fputs("recipe", f); break;
        case FILL_END: fputs("end", f); break;
        case FILL_SHORE: fputs("shore", f); break;
        case FILL_FOREST: fputs("forest end", f); break;
        case FILL_SIDE: fputs("forest side", f); break;
        case FILL_DOWN: fputs("forest down", f); break;
        case FILL_BAND: fputs("band end", f); break;
        case FILL_GROUND: fputs("ground on", f); break;
        default: fputs("edge cell", f); break;
        }
        fputc('\t', f);
        put_keys(f, r->fill, r->n, " ");
        fprintf(f, "\t%d\n", r->layer);
    }
    return bad | (fclose(f) != 0);
}
