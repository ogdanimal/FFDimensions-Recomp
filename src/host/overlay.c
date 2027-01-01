/* Host UI canvas, see overlay.h. */
#include "overlay.h"
#include "remap.h"  /* glyphs follow the button remap (owner 12-12) */

#include "../runtime/font.h"
#include "../runtime/runtime.h"

#include <stdlib.h>
#include <string.h>

int ov_utf8_len(unsigned char c) { return c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1; }

ov_clip_t ov_clip;
int ov_over;
static void over_px(uint8_t *d, unsigned r, unsigned g, unsigned b, float a) {  /* a colour over a see-through pixel, straight alpha */
    const float under = (float)d[3] / 255 * (1 - a), all = a + under;
    if (all <= 0) return;
    d[0] = (uint8_t)(((float)r * a + (float)d[0] * under) / all + .5f);
    d[1] = (uint8_t)(((float)g * a + (float)d[1] * under) / all + .5f);
    d[2] = (uint8_t)(((float)b * a + (float)d[2] * under) / all + .5f);
    d[3] = (uint8_t)(all * 255 + .5f);
}
static ov_notes *g_notes;  /* the page whose shapes are noted, not drawn (overlay.h) */
static int note(char what, const char *s, float z, int a, int b, int c, int d, uint32_t e, int x0, int y0, int x1, int y1) {  /* 1 = noted */
    if (!g_notes) return 0;
    if (x0 >= x1 || y0 >= y1) return 1;  /* (it draws nothing) */
    const struct { float z; int32_t i[4]; uint32_t e; } v = {z, {a, b, c, d}, e};
    const uint64_t h = dirty_mix(dirty_mix(DIRTY_H0, &what, 1), &v, sizeof v);
    if (what == 'b') dirty_begin(&g_notes->d, h); else dirty_add(&g_notes->d, s ? dirty_mix(h, s, strlen(s)) : h, x0, y0, x1, y1);
    return 1;
}
void ov_note(ov_notes *p) { ov_clip.on = 0; g_notes = p; }
int ov_noted(ov_notes *p, const ov_canvas *c) {
    g_notes = NULL;
    if (!c->px) dirty_reset(&p->d);
    const int n = dirty_end(&p->d, c->w, c->h, p->box);
    p->all = n == DIRTY_ALL;
    return p->all ? 1 : n;
}
void ov_pass(const ov_notes *p, int i) { ov_clip = p->all ? (ov_clip_t){0} : (ov_clip_t){2, p->box[i].x0, p->box[i].y0, p->box[i].x1, p->box[i].y1}; }
void ov_begin(ov_canvas *c, int w, int h, uint32_t bg) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (note('b', NULL, 0, w, h, font_gen, font_menu, bg, 0, 0, w, h)) return;
    if (ov_clip.on == 2) { ov_fill(c, 0, 0, w, h, bg); return; }  /* (the same size: dirty.h's page) */
    size_t need = (size_t)w * h * 4;
    if (need > c->cap) { c->px = realloc(c->px, need); c->cap = need; }
    c->w = w;
    c->h = h;
    if (!c->px) return;
    if (!bg) { memset(c->px, 0, need); return; }  /* Fable 12-20 (menu fps): a whole-window fill each frame, by rows */
    for (int i = 0; i < w; i++) memcpy(c->px + (size_t)i * 4, &bg, 4);
    for (int j = 1; j < h; j++) memcpy(c->px + (size_t)j * w * 4, c->px, (size_t)w * 4);
}

void ov_fill(ov_canvas *c, int x, int y, int w, int h, uint32_t rgba) {
    if (note('f', NULL, 0, x, y, w, h, rgba, x, y, x + w, y + h)) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w < c->w ? x + w : c->w, y1 = y + h < c->h ? y + h : c->h;
    if (ov_clip.on == 2) {
        if (x0 < ov_clip.x0) x0 = ov_clip.x0;
        if (y0 < ov_clip.y0) y0 = ov_clip.y0;
        if (x1 > ov_clip.x1) x1 = ov_clip.x1;
        if (y1 > ov_clip.y1) y1 = ov_clip.y1;
    }
    if (x0 >= x1 || y0 >= y1) return;
    uint8_t *const first = c->px + ((size_t)y0 * c->w + x0) * 4;
    for (int i = 0; i < x1 - x0; i++) memcpy(first + (size_t)i * 4, &rgba, 4);
    for (int j = y0 + 1; j < y1; j++) memcpy(c->px + ((size_t)j * c->w + x0) * 4, first, (size_t)(x1 - x0) * 4);
}

void ov_outline(ov_canvas *c, int x, int y, int w, int h, int t, uint32_t rgba) {
    ov_fill(c, x, y, w, t, rgba);
    ov_fill(c, x, y + h - t, w, t, rgba);
    ov_fill(c, x, y, t, h, rgba);
    ov_fill(c, x + w - t, y, t, h, rgba);
}

int ov_font_height(float size) { return font_height(size); }

/* A letter as the font draws it, kept: only the box in which there is ink (W 12-29: a step in the bestiary's list drew 400 letters anew at 4K, each through a field of
 * its whole height by its height). The menus use a few hundred; all are dropped at MOST bytes */
typedef struct { char s[5]; float size; int gen, adv, x, y, w, h; uint8_t *a; } letter_t;  /* a: how solid each dot is */
static const letter_t *letter(const char *s, int n, float size, int h) {
    enum { N = 2048, MOST = 12 << 20 };
    static letter_t t[N];
    static size_t used;
    static letter_t one;  /* one that is not kept */
    const int gen = font_gen * 2 + font_menu;  /* the font the text is drawn in */
    unsigned k = 2166136261u ^ (unsigned)(size * 16) ^ (unsigned)gen * 7919u;
    for (int i = 0; i < n; i++) k = (k ^ (unsigned char)s[i]) * 16777619u;
    letter_t *l = n < 5 ? &t[(k ^ k >> 15) % N] : &one;
    if (l != &one && l->size == size && l->gen == gen && !memcmp(l->s, s, (size_t)n) && !l->s[n] && l->s[0]) return l;
    int32_t *cell = malloc(sizeof(int32_t) * (size_t)(h * h + 2));
    if (!cell) return NULL;
    font_draw(s, n, size, 0, cell, h * h + 2);
    int x0 = h, y0 = h, x1 = 0, y1 = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < h; i++) if ((uint32_t)cell[2 + j * h + i] >> 24) { if (i < x0) x0 = i; if (i >= x1) x1 = i + 1; if (j < y0) y0 = j; if (j >= y1) y1 = j + 1; }
    if (x0 >= x1) x0 = y0 = x1 = y1 = 0;
    const size_t need = (size_t)(x1 - x0) * (size_t)(y1 - y0);
    if (used + need > MOST) { for (int i = 0; i < N; i++) free(t[i].a); memset(t, 0, sizeof t); used = 0; }
    if (l != &one && l->a) used -= (size_t)l->w * (size_t)l->h;
    free(l->a);
    *l = (letter_t){.size = size, .gen = gen, .adv = cell[0], .x = x0, .y = y0, .w = x1 - x0, .h = y1 - y0, .a = need ? malloc(need) : NULL};
    if (l != &one) { memcpy(l->s, s, (size_t)n); used += need; }
    if (need && !l->a) { if (l != &one) used -= need; *l = (letter_t){0}; free(cell); return NULL; }
    for (int j = 0; j < l->h; j++) for (int i = 0; i < l->w; i++) l->a[j * l->w + i] = (uint8_t)((uint32_t)cell[2 + (y0 + j) * h + x0 + i] >> 24);
    free(cell);
    return l;
}
/* a line of a letter: no branch, so the compiler does many dots at once. a = 0 leaves the dot, a = 255 gives the colour; (v + 1 + (v >> 8)) >> 8 is v / 255 for all v up to 255 * 255 */
static void ink(uint8_t *restrict d, const uint8_t *restrict q, int n, const uint8_t rgb[3]) {
    const uint16_t r = rgb[0], g = rgb[1], b = rgb[2];
#define MIX(c, o) ((uint8_t)((uint16_t)((uint16_t)((c) * a + (o) * e) + 1 + ((uint16_t)((c) * a + (o) * e) >> 8)) >> 8))
    for (int i = 0; i < n; i++) {
        const uint16_t a = q[i], e = (uint16_t)(255 - a);
        d[4 * i] = MIX(r, d[4 * i]);
        d[4 * i + 1] = MIX(g, d[4 * i + 1]);
        d[4 * i + 2] = MIX(b, d[4 * i + 2]);
        d[4 * i + 3] = d[4 * i + 3] > q[i] ? d[4 * i + 3] : q[i];
    }
#undef MIX
}
int ov_text(ov_canvas *c, int x, int y, float size, const char *s, uint32_t rgb) {
    uint8_t r = rgb & 0xff, g = (rgb >> 8) & 0xff, b = (rgb >> 16) & 0xff;
    const int rise = font_rise(size), h = font_height(size) + rise, x0 = x;
    y -= rise;
    if (g_notes) { const int w = ov_text_width(size, s); note('t', s, size, x, y, 0, 0, rgb, x, y, x + w + h, y + h); return w; }
    if (ov_clip.on && (y + h <= ov_clip.y0 || y >= ov_clip.y1)) return ov_text_width(size, s);  /* (rows outside the clip: nothing drawn) */
    const int cx0 = ov_clip.on && ov_clip.x0 > 0 ? ov_clip.x0 : 0, cx1 = ov_clip.on && ov_clip.x1 < c->w ? ov_clip.x1 : c->w, cy0 = ov_clip.on && ov_clip.y0 > 0 ? ov_clip.y0 : 0, cy1 = ov_clip.on && ov_clip.y1 < c->h ? ov_clip.y1 : c->h;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        const int n = ov_utf8_len(*p);
        const letter_t *l = letter((const char *)p, n, size, h);
        if (!l) break;
        const int lx = x + l->x, ly = y + l->y, i0 = cx0 > lx ? cx0 - lx : 0, i1 = cx1 - lx < l->w ? cx1 - lx : l->w;
        for (int j = cy0 > ly ? cy0 - ly : 0; j < l->h && ly + j < cy1; j++) {
            const uint8_t *q = l->a + j * l->w;
            uint8_t *d = c->px + ((size_t)(ly + j) * (size_t)c->w + (size_t)(lx + i0)) * 4;
            if (!ov_over) { if (i0 < i1) ink(d, q + i0, i1 - i0, (const uint8_t[3]){r, g, b}); continue; }
            for (int i = i0; i < i1; i++, d += 4) {
                const unsigned a = q[i];
                if (!a) continue;
                if (ov_over && d[3] < 255) { over_px(d, r, g, b, (float)a / 255.f); continue; }
                if (a == 255) { d[0] = r; d[1] = g; d[2] = b; d[3] = 255; continue; }
                d[0] = (uint8_t)((r * a + d[0] * (255 - a)) / 255);
                d[1] = (uint8_t)((g * a + d[1] * (255 - a)) / 255);
                d[2] = (uint8_t)((b * a + d[2] * (255 - a)) / 255);
                if (d[3] < a) d[3] = (uint8_t)a;
            }
        }
        x += l->adv;
        p += n;
    }
    return x - x0;
}

/* the ink of a text drawn at (0, 0) by ov_text: the box of its pixels with alpha >= 96 (x0..x1, y0..y1 inclusive); 0 = no ink. A small cache
 * (the settings menu measures the same words every frame) */
int ov_text_ink(float size, const char *s, int *x0, int *y0, int *x1, int *y1) {
    enum { N = 256 };
    static struct { char s[64]; float size; int b[4], ok, gen; } cache[N];
    unsigned hsh = 2166136261u;
    for (const char *p = s; *p; p++) hsh = (hsh ^ (unsigned char)*p) * 16777619u;
    int gen = font_gen * 2 + font_menu;  /* the font the text is drawn in */
    hsh = (hsh ^ (unsigned)(size * 16) ^ (unsigned)gen * 7919u) % N;
    if (strlen(s) < 64 && cache[hsh].size == size && cache[hsh].gen == gen && !strcmp(cache[hsh].s, s)) {
        *x0 = cache[hsh].b[0]; *y0 = cache[hsh].b[1]; *x1 = cache[hsh].b[2]; *y1 = cache[hsh].b[3];
        return cache[hsh].ok;
    }
    const int rise = font_rise(size), h = font_height(size) + rise;
    int x = 0, bx0 = 1 << 30, by0 = 1 << 30, bx1 = -1, by1 = -1;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        const int n = ov_utf8_len(*p);
        const letter_t *l = letter((const char *)p, n, size, h);
        if (!l) break;
        for (int j = 0; j < l->h; j++)
            for (int i = 0; i < l->w; i++)
                if (l->a[j * l->w + i] >= 96) {
                    if (x + l->x + i < bx0) bx0 = x + l->x + i;
                    if (x + l->x + i > bx1) bx1 = x + l->x + i;
                    if (l->y + j < by0) by0 = l->y + j;
                    if (l->y + j > by1) by1 = l->y + j;
                }
        x += l->adv;
        p += n;
    }
    int ok = bx1 >= 0;
    if (ok) { by0 -= rise; by1 -= rise; }
    *x0 = bx0; *y0 = by0; *x1 = bx1; *y1 = by1;
    if (strlen(s) < 64) { snprintf(cache[hsh].s, sizeof cache[hsh].s, "%s", s); cache[hsh].size = size; cache[hsh].b[0] = bx0; cache[hsh].b[1] = by0; cache[hsh].b[2] = bx1; cache[hsh].b[3] = by1; cache[hsh].ok = ok; cache[hsh].gen = gen; }
    return ok;
}

static int advance(const char *s, int n, float size) {  /* font_advance, kept: it looks the letter up in the font file each time */
    enum { N = 4096 };
    static struct { uint32_t c; float size; int gen, adv; } t[N];
    uint32_t c = 0;
    const int gen = font_gen * 2 + font_menu + 1;  /* (0: nothing kept there) */
    if (n > 4) return font_advance(s, n, size);
    memcpy(&c, s, (size_t)n);
    uint32_t k = (c ^ (uint32_t)(size * 16) << 8) * 2654435761u;
    k = (k ^ k >> 16) % N;
    if (t[k].c != c || t[k].size != size || t[k].gen != gen) { t[k].c = c; t[k].size = size; t[k].gen = gen; t[k].adv = font_advance(s, n, size); }
    return t[k].adv;
}
int ov_text_width(float size, const char *s) {  /* Fable 12-20 (menu fps): advances only, no rasterising */
    int w = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p += ov_utf8_len(*p)) w += advance((const char *)p, ov_utf8_len(*p), size);
    return w;
}

/* ---- controller button glyphs (see overlay.h) ----
 * Everything is a signed-distance shape with 1 px coverage anti-aliasing, blended over the canvas (alpha keeps the max). */
#include <math.h>

static void ov_blend(ov_canvas *c, int x, int y, uint32_t col, float cov) {
    if (!c || x < 0 || y < 0 || x >= c->w || y >= c->h || cov <= 0 || (ov_clip.on == 2 && ov_clipped(x, y))) return;
    if (cov > 1) cov = 1;
    float a = cov * (float)(col >> 24) / 255.f;
    uint8_t *d = c->px + ((size_t)y * c->w + x) * 4;
    if (ov_over && d[3] < 255) { over_px(d, col & 0xff, col >> 8 & 0xff, col >> 16 & 0xff, a); return; }
    d[0] = (uint8_t)(((col) & 0xff) * a + d[0] * (1 - a) + .5f);
    d[1] = (uint8_t)(((col >> 8) & 0xff) * a + d[1] * (1 - a) + .5f);
    d[2] = (uint8_t)(((col >> 16) & 0xff) * a + d[2] * (1 - a) + .5f);
    uint8_t na = (uint8_t)(a * 255 + .5f);
    if (d[3] < na) d[3] = na;
}

/* shape kinds for the generic filler: rounded rect (centre cx,cy, half sizes a,b, radius r), segment (a..b points, half thickness r) */
typedef struct { int seg; float cx, cy, a, b, r, ring; } shp;  /* ring > 0: only a band of that half thickness around the edge */
static float shp_dist(const shp *s, float px, float py) {
    float d;
    if (s->seg) {  /* a,b hold x1,y1 in cx,cy / a,b: segment from (cx,cy) to (a,b) */
        float vx = s->a - s->cx, vy = s->b - s->cy, wx = px - s->cx, wy = py - s->cy;
        float l2 = vx * vx + vy * vy, t = l2 > 0 ? (wx * vx + wy * vy) / l2 : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float dx = wx - t * vx, dy = wy - t * vy;
        return sqrtf(dx * dx + dy * dy) - s->r;
    }
    float qx = fabsf(px - s->cx) - (s->a - s->r), qy = fabsf(py - s->cy) - (s->b - s->r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    d = sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - s->r;
    if (s->ring > 0) d = fabsf(d + s->ring) - s->ring;  /* band inside the edge, thickness 2*ring */
    return d;
}
static void shp_fill(ov_canvas *c, shp s, uint32_t col) {
    if (!c) return;
    float ex = s.seg ? (fabsf(s.a - s.cx) + s.r) : s.a, ey = s.seg ? (fabsf(s.b - s.cy) + s.r) : s.b;
    float mx = s.seg ? (s.a + s.cx) / 2 : s.cx, my = s.seg ? (s.b + s.cy) / 2 : s.cy;
    if (s.seg) { ex = fabsf(s.a - s.cx) / 2 + s.r; ey = fabsf(s.b - s.cy) / 2 + s.r; }
    for (int y = (int)floorf(my - ey - 1); y <= (int)ceilf(my + ey + 1); y++)
        for (int x = (int)floorf(mx - ex - 1); x <= (int)ceilf(mx + ex + 1); x++)
            ov_blend(c, x, y, col, .5f - shp_dist(&s, x + .5f, y + .5f));
}
static void g_rrect(ov_canvas *c, float x, float y, float w, float h, float r, uint32_t col) {
    shp_fill(c, (shp){0, x + w / 2, y + h / 2, w / 2, h / 2, r, 0}, col);
}
static void g_rring(ov_canvas *c, float x, float y, float w, float h, float r, float t, uint32_t col) {
    shp_fill(c, (shp){0, x + w / 2, y + h / 2, w / 2, h / 2, r, t / 2}, col);
}
static void g_seg(ov_canvas *c, float x0, float y0, float x1, float y1, float t, uint32_t col) {
    shp_fill(c, (shp){1, x0, y0, x1, y1, t / 2, 0}, col);
}
static void g_tri(ov_canvas *c, float cx, float cy, float rad, float t, uint32_t col) {  /* outlined triangle, point up */
    float x0 = cx, y0 = cy - rad, x1 = cx + rad * .866f, y1 = cy + rad * .5f, x2 = cx - rad * .866f;
    g_seg(c, x0, y0, x1, y1, t, col);
    g_seg(c, x1, y1, x2, y1, t, col);
    g_seg(c, x2, y1, x0, y0, t, col);
}

/* colours, 0xAABBGGRR */
#define GC(r, g, b) (0xff000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
enum { COL_WHITE = 0xffffffffu };
static const uint32_t COL_DARK = GC(0x2b, 0x2d, 0x33), COL_DARKER = GC(0x1c, 0x1d, 0x21), COL_RIM = GC(0xe8, 0xe8, 0xee), COL_KEY = GC(0xee, 0xee, 0xf0),
                      COL_KEYTXT = GC(0x22, 0x22, 0x28), COL_KEYEDGE = GC(0x9a, 0x9c, 0xa6), COL_NEUTRAL = GC(0x3c, 0x3f, 0x47), COL_ACTIVE = GC(0xff, 0xff, 0xff),
                      COL_DIM = GC(0x80, 0x84, 0x90);

/* Nintendo letters sit at other positions than the Xbox ones: our PB_A (confirm) is the SOUTH face button on every pad, and
 * Nintendo labels the south button "B", east "A", west "Y", north "X". So PB_A -> "B", PB_B -> "A", PB_X -> "Y", PB_Y -> "X". */
static const char *const NINTENDO_LETTER[4] = {"B", "A", "Y", "X"};  /* indexed by OVG_A..OVG_Y */
static const char *const XBOX_LETTER[4] = {"A", "B", "X", "Y"};
/* Keyboard keys: the first key of the real mapping (main_sdl.c button_of_scancode): Enter, Esc, C, Q, E, arrows/WASD. Buttons
 * the game has no key for (Y, Start, Select, ZL, ZR) get placeholder keys for the prompt bar to confirm. */
#ifdef __APPLE__
#define FULL_KEY "Alt+Enter"  /* F11 is the Mac's own: Show Desktop */
#else
#define FULL_KEY "F11"
#endif
static const char *const KEY_NAME[OVG_COUNT] = {"Enter", "Esc", "C", "V", "Q", "E", "Shift", "Ctrl", "Bksp", "Space", "", "", "", "WASD", "IJKL", "", "", FULL_KEY, "I / K"};

typedef struct { int kind; const char *text; uint32_t fill, txt; int w; } gspec;  /* kind: 0 circle, 1 capsule/keycap, 2 other */
enum { G_CIRCLE, G_CAP, G_KEY, G_DPAD, G_STICK, G_START, G_SELECT, G_PLUS, G_MINUS, G_ARROWS };

static float cap_text_size(int h) { return h * 0.5f; }

/* the keyboard's directions (ORCH 12-29: it showed a pad's d-pad): two small arrow keys side by side, for all four ways the arrow keys' block; d = PB_UP ..
 * PB_RIGHT. A direction whose arrow key the player gave away has its key's name on it. */
static int arrow_dirs(int b, int d[4]) {
    switch (b) {
    case OVG_DPAD_UD: d[0] = PB_UP; d[1] = PB_DOWN; return 2;
    case OVG_DPAD_LR: d[0] = PB_LEFT; d[1] = PB_RIGHT; return 2;
    case OVG_DPAD_L: d[0] = PB_LEFT; return 1;
    case OVG_DPAD_R: d[0] = PB_RIGHT; return 1;
    case OVG_DPAD: d[0] = PB_UP; d[1] = PB_DOWN; d[2] = PB_LEFT; d[3] = PB_RIGHT; return 4;
    default: return 0;
    }
}
static int arrow_block(int b) {  /* all four ways and all of them arrows: the block; else side by side */
    for (int d = PB_UP; d <= PB_RIGHT; d++) if (remap_dir_key(d)) return 0;
    return b == OVG_DPAD;
}
static int arrow_gap(int h) { return h / 12 > 1 ? h / 12 : 1; }
static int arrow_w(int h, int b, int dir) {
    const char *t = remap_dir_key(dir);
    const int tw = t ? ov_text_width(cap_text_size(h), t) + h * 2 / 5 : 0, w = b == OVG_DPAD_L || b == OVG_DPAD_R ? h : (h * 5 + 3) / 6;
    return tw > w ? tw : w;
}
static int arrows_width(int h, int b) {
    int d[4], w = 0;
    const int n = arrow_dirs(b, d), g = arrow_gap(h);
    if (arrow_block(b)) return 3 * (h * 7 / 12) + 2;
    for (int i = 0; i < n; i++) w += arrow_w(h, b, d[i]) + (i ? g : 0);
    return w;
}

static gspec glyph_spec(int h, int style, int b) {
    if (b == OVG_FULL && style != CTRLUI_KEYBOARD) b = OVG_Y;
    gspec s = {G_CIRCLE, "", COL_DARK, COL_WHITE, h};
    if (b >= OVG_PAD0) {
        s.kind = G_CAP; s.text = remap_pad_short(b - OVG_PAD0);
        s.w = ov_text_width(cap_text_size(h), s.text) + h * 3 / 5;
        if (s.w < h * 3 / 2) s.w = h * 3 / 2;
        return s;
    }
    int face = b <= OVG_Y, trig = b >= OVG_L && b <= OVG_ZR;
    int dirs[4];
    if (style == CTRLUI_KEYBOARD && arrow_dirs(b, dirs)) { s.kind = G_ARROWS; s.w = arrows_width(h, b); return s; }
    if ((b >= OVG_DPAD && b <= OVG_DPAD_LR) || b == OVG_DPAD_L || b == OVG_DPAD_R) { s.kind = G_DPAD; return s; }
    if (style == CTRLUI_KEYBOARD) {
        s.kind = G_KEY;
        s.text = remap_glyph_key(b) ? remap_glyph_key(b) : b < OVG_COUNT ? KEY_NAME[b] : "-";  /* the bound key's name */
        s.fill = COL_KEY;
        s.txt = COL_KEYTXT;
        int tw = ov_text_width(cap_text_size(h), s.text) + h * 3 / 5;
        s.w = tw < h ? h : tw;
        return s;
    }
    if (b == OVG_STICK_L || b == OVG_STICK_R || b == OVG_STICK_R_UD) { s.kind = G_STICK; return s; }
    if (face) {
        if (style == CTRLUI_XBOX) {
            static const uint32_t col[4] = {GC(0x2f, 0xa8, 0x4f), GC(0xd8, 0x3c, 0x3c), GC(0x2f, 0x6f, 0xd8), GC(0xe8, 0xb4, 0x1c)};
            s.fill = col[b];
            s.text = XBOX_LETTER[b];
        } else if (style == CTRLUI_NINTENDO) {
            s.fill = COL_NEUTRAL;
            s.text = NINTENDO_LETTER[b];
        }
        return s;  /* PlayStation: the symbols are drawn in the draw step */
    }
    s.kind = G_CAP;
    s.fill = COL_DARK;
    if (trig) {
        static const char *const xb[4] = {"LB", "RB", "LT", "RT"}, *const ps[4] = {"L1", "R1", "L2", "R2"}, *const ns[4] = {"L", "R", "ZL", "ZR"};
        s.text = (style == CTRLUI_XBOX ? xb : style == CTRLUI_PLAYSTATION ? ps : ns)[b - OVG_L];
    } else if (style == CTRLUI_NINTENDO) {
        s.kind = b == OVG_START ? G_PLUS : G_MINUS;
        s.kind = s.kind;  /* round +/- buttons */
        return s;
    } else if (style == CTRLUI_PLAYSTATION) {
        s.text = b == OVG_START ? "OPTIONS" : "SHARE";
    } else {
        s.kind = b == OVG_START ? G_START : G_SELECT;
        s.w = h * 3 / 2;
        return s;
    }
    int tw = ov_text_width(cap_text_size(h) * (style == CTRLUI_PLAYSTATION && !trig ? .62f : 1), s.text) + h * 3 / 5;
    s.w = tw < h * 3 / 2 ? h * 3 / 2 : tw;
    return s;
}

static int glyph_width_raw(int h, int style, int button) {
    if (button < 0 || (button >= OVG_COUNT && button < OVG_PAD0 && style != CTRLUI_KEYBOARD)) return h;
    gspec s = glyph_spec(h, style, button);
    return s.kind == G_DPAD || s.kind == G_STICK || s.kind == G_PLUS || s.kind == G_MINUS ? h : s.w;
}

static void g_text_centered(ov_canvas *c, float cx, float cy, float size, const char *t, uint32_t col) {
    if (!c || !*t) return;
    int tw = ov_text_width(size, t), th = ov_font_height(size), x0, y0, x1, y1, cap0, cap1;
    /* the player's font in the settings menu: its letters fill another part of the line than Noto's (the pixel font's sat at the button's top edge, owner
     * 12-24): centred by a capital's height, so Q and j don't move a word, and by the word's own ink */
    if (font_menu_custom() && ov_text_ink(size, "H", &x0, &cap0, &x1, &cap1) && ov_text_ink(size, t, &x0, &y0, &x1, &y1)) {
        ov_text(c, (int)floorf(cx - (float)(x0 + x1 + 1) / 2.f + .5f), (int)floorf(cy - (float)(cap0 + cap1 + 1) / 2.f + .5f), size, t, col & 0xffffff);
        return;
    }
    ov_text(c, (int)(cx - tw / 2.f + .5f), (int)(cy - th / 2.f + .5f), size, t, col & 0xffffff);
}

/* a keycap with a darker lower edge; with `dir` >= 0 an arrow that way (a shaft and a head), else `t` */
static void draw_key(ov_canvas *c, float x, float y, float w, float h, int dir, const char *t, float ts) {
    const float cx = x + w / 2, cy = y + h / 2, z = w < h ? w : h, ay = cy - h * .03f;
    g_rrect(c, x, y, w, h, h * .22f, COL_KEYEDGE);
    g_rrect(c, x + 1, y + 1, w - 2, h - 2 - h * .06f, h * .2f, COL_KEY);
    if (dir < 0) { g_text_centered(c, cx, ay, ts, t, COL_KEYTXT); return; }
    const float l = z * .26f, hd = z * .16f, th = z * .09f, dx = dir == PB_LEFT ? -1.f : dir == PB_RIGHT ? 1.f : 0.f, dy = dir == PB_UP ? -1.f : dir == PB_DOWN ? 1.f : 0.f;
    const float tx = cx + dx * l, ty = ay + dy * l;
    g_seg(c, cx - dx * l, ay - dy * l, tx, ty, th, COL_KEYTXT);
    g_seg(c, tx, ty, tx - dx * hd - dy * hd, ty - dy * hd - dx * hd, th, COL_KEYTXT);
    g_seg(c, tx, ty, tx - dx * hd + dy * hd, ty - dy * hd + dx * hd, th, COL_KEYTXT);
}
static void draw_arrows(ov_canvas *c, int x, int y, int h, int b) {
    int d[4];
    const int n = arrow_dirs(b, d), g = arrow_gap(h);
    if (arrow_block(b)) {  /* left, down, right below, up above down */
        const int kw = h * 7 / 12, kh = (h - 1) / 2;
        for (int i = 0; i < 4; i++) draw_key(c, (float)(x + (d[i] == PB_LEFT ? 0 : d[i] == PB_RIGHT ? 2 : 1) * (kw + 1)), (float)(d[i] == PB_UP ? y : y + h - kh), (float)kw, (float)kh, d[i], NULL, 0);
        return;
    }
    for (int i = 0; i < n; i++) {
        const char *t = remap_dir_key(d[i]);
        const int w = arrow_w(h, b, d[i]);
        draw_key(c, (float)x, (float)y, (float)w, (float)h, t ? -1 : d[i], t, cap_text_size(h));
        x += w + g;
    }
}

static void draw_dpad(ov_canvas *c, float x, float y, float h, int b) {
    float arm = h * .34f, t = h, cx = x + h / 2, cy = y + h / 2;
    uint32_t body = COL_DARK, hi = COL_ACTIVE;
    uint32_t vcol = b == OVG_DPAD_LR ? body : hi, hcol = b == OVG_DPAD_UD ? body : hi;
    uint32_t edge = COL_RIM;
    if (b == OVG_DPAD) vcol = hcol = body;
    /* outline pass (slightly larger), body pass, then highlighted arms as small tips */
    for (int pass = 0; pass < 2; pass++) {
        float e = pass == 0 ? 1.f : 0.f;
        uint32_t col = pass == 0 ? edge : body;
        g_rrect(c, cx - arm / 2 - e, y - e, arm + 2 * e, t + 2 * e, h * .08f, col);
        g_rrect(c, x - e, cy - arm / 2 - e, t + 2 * e, arm + 2 * e, h * .08f, col);
    }
    if (b != OVG_DPAD) {  /* active axis: that arm pair is drawn light, with an outward chevron at each end (one arm: OVG_DPAD_L / _R) */
        int ud = b == OVG_DPAD_UD, only = b == OVG_DPAD_L ? -1 : b == OVG_DPAD_R ? 1 : 0;
        float l = h * .09f, tipd = h * .5f - h * .12f;
        float tip = h * .3f;  /* the two arm tips of the active axis are light, the centre stays dark */
        for (int sg = -1; sg <= 1; sg += 2) {
            if (only && sg != only) continue;
            float tlo = sg < 0 ? 1.5f : h - tip - 1.5f;
            g_rrect(c, ud ? cx - arm / 2 + 1.5f : x + tlo, ud ? y + tlo : cy - arm / 2 + 1.5f, ud ? arm - 3 : tip, ud ? tip : arm - 3, h * .06f, hi);
        }
        for (int sg = -1; sg <= 1; sg += 2) {
            if (only && sg != only) continue;
            float tx = cx + (ud ? 0 : sg * tipd), ty = cy + (ud ? sg * tipd : 0);
            float bx = tx - (ud ? 0 : sg * l), by = ty - (ud ? sg * l : 0);
            g_seg(c, tx, ty, bx + (ud ? -l : 0), by + (ud ? 0 : -l), h * .09f, body);
            g_seg(c, tx, ty, bx + (ud ? l : 0), by + (ud ? 0 : l), h * .09f, body);
        }
    } else {
        (void)vcol; (void)hcol;
        g_rrect(c, cx - arm * .22f, cy - arm * .22f, arm * .44f, arm * .44f, arm * .22f, COL_DIM);
    }
}

/* a game-button glyph (OVG_A ..) is drawn as the physical pad button bound to it (remap.c); the keyboard look names the bound key */
static int glyph_map(int style, int b) { return style == CTRLUI_KEYBOARD || b < 0 ? b : remap_glyph_pad(b); }
int ov_glyph_width(int h, int style, int button) { return glyph_width_raw(h, style, glyph_map(style, button)); }
int ov_glyph(ov_canvas *c, int xi, int yi, int hi, int style, int b) { return ov_glyph_raw(c, xi, yi, hi, style, glyph_map(style, b)); }

int ov_glyph_raw(ov_canvas *c, int xi, int yi, int hi, int style, int b) {
    if (b < 0 || (b >= OVG_COUNT && b < OVG_PAD0 && style != CTRLUI_KEYBOARD)) return hi;
    gspec s = glyph_spec(hi, style, b);
    const int wide = glyph_width_raw(hi, style, b), edge = hi / 4 + 2;
    if (note('g', s.text, 0, xi, yi, hi, style, (uint32_t)b, xi - edge, yi - edge, xi + wide + edge, yi + hi + edge)) return wide;  /* (s.text: the key's or the button's name) */
    float x = (float)xi, y = (float)yi, h = (float)hi, w = (float)wide;
    float cx = x + w / 2, cy = y + h / 2, ts = cap_text_size(hi);
    switch (s.kind) {
    case G_DPAD: draw_dpad(c, x, y, h, b); break;
    case G_ARROWS: draw_arrows(c, xi, yi, hi, b); break;
    case G_STICK: {
        uint32_t ring = style == CTRLUI_KEYBOARD ? COL_KEYEDGE : COL_RIM;
        g_rrect(c, x, y, h, h, h / 2, ring);
        g_rrect(c, x + 1.2f, y + 1.2f, h - 2.4f, h - 2.4f, h / 2 - 1.2f, COL_DARK);
        g_rrect(c, x + h * .2f, y + h * .2f, h * .6f, h * .6f, h * .3f, COL_DIM);
        g_text_centered(c, cx, cy, h * .42f, b == OVG_STICK_L ? "L" : "R", COL_WHITE);
        break;
    }
    case G_PLUS: case G_MINUS:
        g_rrect(c, x, y, h, h, h / 2, COL_RIM);
        g_rrect(c, x + 1.2f, y + 1.2f, h - 2.4f, h - 2.4f, h / 2 - 1.2f, COL_NEUTRAL);
        g_seg(c, cx - h * .22f, cy, cx + h * .22f, cy, h * .1f, COL_WHITE);
        if (s.kind == G_PLUS) g_seg(c, cx, cy - h * .22f, cx, cy + h * .22f, h * .1f, COL_WHITE);
        break;
    case G_KEY:
        draw_key(c, x, y, w, h, -1, s.text, ts);
        break;
    case G_START: case G_SELECT: case G_CAP: {
        uint32_t edge = style == CTRLUI_XBOX ? GC(0x9c, 0xa0, 0xaa) : COL_RIM;
        g_rrect(c, x, y, w, h, h / 2, edge);
        g_rrect(c, x + 1.2f, y + 1.2f, w - 2.4f, h - 2.4f, h / 2 - 1.2f, s.fill);
        if (s.kind == G_START)  /* menu: three bars */
            for (int i = -1; i <= 1; i++) g_seg(c, cx - h * .22f, cy + i * h * .17f, cx + h * .22f, cy + i * h * .17f, h * .09f, COL_WHITE);
        else if (s.kind == G_SELECT) {  /* view: two overlapping rectangles */
            g_rring(c, cx - h * .3f, cy - h * .2f, h * .36f, h * .3f, h * .04f, h * .08f, COL_WHITE);
            g_rring(c, cx - h * .06f, cy - h * .08f, h * .36f, h * .3f, h * .04f, h * .08f, COL_WHITE);
        } else
            g_text_centered(c, cx, cy, style == CTRLUI_PLAYSTATION && b >= OVG_START ? ts * .62f : ts, s.text, COL_WHITE);
        break;
    }
    default: {  /* circle face button */
        uint32_t rim = style == CTRLUI_XBOX ? GC(0xe8, 0xe8, 0xee) : COL_RIM;
        g_rrect(c, x, y, h, h, h / 2, style == CTRLUI_PLAYSTATION ? COL_RIM : rim);
        if (style == CTRLUI_XBOX) g_rrect(c, x + 1.2f, y + 1.2f, h - 2.4f, h - 2.4f, h / 2 - 1.2f, s.fill);
        else g_rrect(c, x + 1.2f, y + 1.2f, h - 2.4f, h - 2.4f, h / 2 - 1.2f, style == CTRLUI_PLAYSTATION ? COL_DARKER : s.fill);
        if (style == CTRLUI_PLAYSTATION) {
            float r = h * .24f, t = h * .09f;
            static const uint32_t col[4] = {GC(0x6e, 0xa8, 0xff), GC(0xff, 0x5a, 0x5a), GC(0xf2, 0x8c, 0xd0), GC(0x4c, 0xd8, 0x9c)};
            uint32_t k = col[b];
            if (b == OVG_A) { g_seg(c, cx - r, cy - r, cx + r, cy + r, t, k); g_seg(c, cx - r, cy + r, cx + r, cy - r, t, k); }
            else if (b == OVG_B) g_rring(c, cx - r, cy - r, 2 * r, 2 * r, r, t, k);
            else if (b == OVG_X) g_rring(c, cx - r, cy - r, 2 * r, 2 * r, r * .15f, t, k);
            else g_tri(c, cx, cy + r * .12f, r * 1.2f, t, k);
        } else
            g_text_centered(c, cx, cy, h * .55f, s.text, COL_WHITE);
        break;
    }
    }
    return (int)w;
}
