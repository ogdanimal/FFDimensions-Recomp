/* See beastpage.h. Positions in page units, 1920 x 1080 (menukit.h); the edges are those of the map page. */
#include "beastpage.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>
#include "holdbtn.h"
#include "menukit.h"
#include "par.h"
#include "settings.h"
#include "winopts.h"
#include "../gfx/gl1.h"
#include "../runtime/bestiary.h"
#include "../runtime/cmdlay.h"
#include "../runtime/runtime.h"

enum { X0 = 66, X1 = 1860, HEAD = 80, GAP = 9, IN = 8, PAD = 33,
       LIST_W = 669,                                                   /* the compact view's list; its details begin at the page's top */
       BIG_W = 900,                                                    /* the big view's picture */
       FOOT_W = 292, VIEW_W = 400, FOOT_GAP = 27, BAR_W = 14, FAST = 60,                            /* the touch look: a button at the foot, the list's bar, how fast a list may run on (rows a second) */
       SIDE = 104, T_ROW = 38, T_VAL = 38, LINE = 62, CLOSE = 53 };   /* CLOSE: seven lines where six were */
/* the heights. The touch look has fewer and higher rows, for a finger, and its buttons at the foot; where the screen is taller than 16:9 it uses all of it. The same
 * parts in the same order everywhere (as the map page) */
static int g_touch;
static struct { int top, y0, y1, rows, foot_y, foot_h, up; float row_y, row_h; } g_l = {21, 114, 996, 14, 0, 0, 0, 135, 60};  /* up: what the compact view's picture has more */
static float g_k = 1;
static void layout(int touch, int h) {
    g_touch = touch;
    const float more = touch ? fminf(((float)h / g_k - 1080) / 2, 240) : 0;  /* free above and below the 1080 */
    const int e = more > 0 ? (int)more : 0, big = e < 180 ? e : 180;
    g_l.top = 21 - e; g_l.y0 = 114 - e;
    g_l.foot_h = 98 + big / 9;  /* nearly the height of the game's own Change and Back, for a thumb */ g_l.foot_y = 1077 + e - g_l.foot_h;
    g_l.y1 = touch ? g_l.foot_y - 12 : 996;
    const float room = (float)(g_l.y1 - g_l.y0 - 42), high = 76 + (float)big / 10;
    g_l.rows = touch ? (int)(room / high) : 14;
    g_l.row_h = touch ? room / (float)g_l.rows : 60;
    g_l.row_y = (float)g_l.y0 + 21;
    g_l.up = (g_l.y1 - g_l.y0 - 882) * 45 / 100;
}
#define ROWS g_l.rows
#define ROW_H g_l.row_h
#define ROW_Y g_l.row_y
#define Y0 g_l.y0
#define Y1 g_l.y1
#define TOP g_l.top
#define YELLOW 0xff40d8ffu  /* ABGR, as the game's own yellow words */
typedef struct { uint8_t *px; int w, h; } art_t;
/* the pictures of one entry in one art. Made in steps, so that those of the neighbours can be made ahead, a little in each frame where nothing moves (ahead()) */
enum { S_NONE, S_MON, S_BOTH, S_GROUND, S_MADE, S_PIC };   /* the last step done; S_BOTH: all the compact view needs, S_PIC: the big view, too */
typedef struct {
    int e, art, step, row, both, tex; unsigned used;  /* row: so many rows of the big picture are made, or sent; both: bst_both; tex: its place on the graphics card */
    uint32_t gen;                                  /* the pictures' name for the page: never the same twice */
    art_t mon, ground;
} set_t;
static struct {
    int open, n, *show, nshow, only, at;     /* show: the entries of the list, only: those that were met; at: the hand, a place in it */
    int in, top, lines, all;                 /* the hand is in the window of the places; the first one it shows; how many fit; how many there are */
    float py;                                /* the top edge of that window */
    int first;                               /* the touch look: the first row the list shows; a finger moves it, the chosen monster stays */
    int big, from_list, swap;                /* the view; the big view was reached from the list; the other art than the settings', for this monster */
    unsigned change;
    int last;                                /* the last move, in rows of the list: the next one is probably the same */
    set_t s, near[5];                        /* the pictures of the monster shown; those kept or made ahead */
    ov_canvas pic; uint32_t pic_of;          /* here a big picture is put together, for the set of that name; then it goes to the graphics card */
    uint8_t *stay;                           /* an entry each: its mark was taken back here. It keeps its row, although only known ones are shown, until X or the end */
    hold_t hold;                             /* Y on a "???" */
    int stick; uint64_t stick_ms;            /* the right stick: the way it is held, and when the places move on */
} B;
static uint32_t g_gen;
enum { NEAR = sizeof B.near / sizeof *B.near };
static struct { int on, what, moved, at; float x0, y0, y, speed, rest; uint64_t ms; } T;  /* a press: where it began, the first row or place then; speed: rows a second, also after it */

static int entry(void) { return B.nshow ? B.show[B.at] : -1; }
static int art_now(void) { return bst_art() ^ B.swap; }
static int both_now(void) { return B.s.e == entry() && B.s.step >= S_BOTH ? B.s.both : bst_both(entry()); }
_Static_assert(GL1_LAYER_BEASTS + 1 + NEAR <= GL1_LAYERS, "gl1.h: more layers");
static void set_clear(set_t *s) {
    const int tex = s->tex;
    free(s->mon.px); free(s->ground.px);
    *s = (set_t){.e = -1, .tex = tex};
}
static void art_free(void) { set_clear(&B.s); for (int i = 0; i < NEAR; i++) set_clear(&B.near[i]); }
static int top_row(void) {  /* the page of the list turns as a whole: LB / RB and the hand's way over its end show the same pages */
    return g_touch ? B.first : B.at / ROWS * ROWS;
}
static void first_to(int r) { const int last = B.nshow - ROWS; r = r > last ? last : r; B.first = r < 0 ? 0 : r; }
static void first_seen(void) { if (B.at < B.first) first_to(B.at); else if (B.at >= B.first + ROWS) first_to(B.at - ROWS + 1); }  /* the chosen one is among them */
/* the list anew; the hand stays on its monster, or goes to the next one that is shown */
static void list_make(void) {
    const int was = entry();
    B.n = bst_count();
    free(B.show);
    B.show = malloc(sizeof *B.show * (size_t)(B.n > 0 ? B.n : 1));
    B.nshow = 0;
    if (!B.show) return;
    const int all = bst_show() == BST_SHOW_ALL;  /* (nothing to hide there; the player's own choice of X comes back with another one) */
    if (!bst_owned()) B.only = 0;
    int at = -1;
    for (int e = 0; e < B.n; e++) {
        if (B.only && !all && !bst_own(e) && !(B.stay && B.stay[e])) continue;
        if (at < 0 && e >= was) at = B.nshow;
        B.show[B.nshow++] = e;
    }
    B.at = at >= 0 ? at : B.nshow ? B.nshow - 1 : 0;
    B.change = bst_change();
    first_to(B.first);
}
static void looked(void) {  /* no longer new, when the hand leaves it: the mark stays while the player reads */
    if (B.nshow) { bst_looked(entry()); B.change = bst_change(); }
}
static void go(int at) {
    if (!B.nshow) return;
    at = at < 0 ? 0 : at >= B.nshow ? B.nshow - 1 : at;
    if (at == B.at) return;
    B.hold.on = 0;
    looked();
    B.last = at - B.at;
    B.at = at;
    B.in = B.top = 0;
    first_seen();
    B.swap = 0;  /* (owner 12-28: "temporarily while on that enemy") */
}
static void round_go(int d) { if (B.nshow) { go((B.at + d + B.nshow) % B.nshow); B.last = d; } }
int beastpage_open(void) {
    if (!bst_open() || bst_count() <= 0) return 0;
    B.open = 1; B.swap = B.in = B.top = B.stick = B.hold.on = 0; B.big = g_settings.bestiary_view; B.from_list = 0;
    list_make();  /* (the hand is where it was the last time) */
    first_seen();
    B.last = 1;
    art_free();
    B.s.tex = GL1_LAYER_BEASTS;
    for (int i = 0; i < NEAR; i++) B.near[i].tex = GL1_LAYER_BEASTS + 1 + i;
    memset(&T, 0, sizeof T);
    return B.nshow > 0;
}
/* the game's own battle ground is read beside the page, by a thread of its own: 7 to 10 ms on a Mac */
static struct { SDL_Thread *t; SDL_AtomicInt done; uint32_t gen; char name[40]; art_t a; } J;  /* gen: the set it is for */
static int SDLCALL job_run(void *u) { (void)u; J.a.px = bst_ground_read(J.name, BST_HD, &J.a.w, &J.a.h); SDL_SetAtomicInt(&J.done, 1); return 0; }
static art_t job_end(void) {  /* waits for it */
    if (J.t) SDL_WaitThread(J.t, NULL);
    const art_t a = J.a;
    J.t = NULL; J.gen = 0; J.a = (art_t){0};
    return a;
}
void beastpage_close(void) {
    if (!B.open) return;
    looked();
    B.open = 0;
    art_free();
    free(job_end().px);
    free(B.pic.px); memset(&B.pic, 0, sizeof B.pic); B.pic_of = 0;
    free(B.stay); B.stay = NULL;
    for (int i = 0; i <= NEAR; i++) gl1_overlay_layer_put(GL1_LAYER_BEASTS + i, (const uint8_t[4]){0}, 1, 1);  /* (the memory on the graphics card, too) */
    bst_close();
}
/* Left / Right, and a button of the touch look: marks any monster by hand as defeated, or takes that back (owner 12-30). One that was really beaten stays so */
static const char *mark_word(void) {
    bst_entry m;
    if (!B.nshow) return NULL;
    bst_get(entry(), &m);
    return m.beaten ? NULL : m.marked ? "Not defeated" : "Defeated";
}
static void redo(int e) {  /* it is shown now, or no longer: its pictures anew; e < 0: all. The list keeps its rows */
    if (e < 0) art_free();
    else {
        if (B.s.e == e) set_clear(&B.s);
        for (int i = 0; i < NEAR; i++) if (B.near[i].e == e) set_clear(&B.near[i]);
    }
    B.top = B.in = 0;
    B.change = bst_change();
}
static void mark_do(void) {
    const int e = entry();
    bst_entry was, m;
    if (!mark_word()) return;
    bst_get(e, &was);
    if (!bst_mark(e, !was.marked)) return;
    if (!B.stay) B.stay = calloc((size_t)(B.n > 0 ? B.n : 1), 1);
    if (B.stay) B.stay[e] = 1;
    bst_get(e, &m);
    if (m.met != was.met) redo(e); else B.change = bst_change();  /* (words change, neither the list nor a picture) */
}
/* Y on a "???": shows this one; held down, all of them (owner 12-30). Until the page closes */
static int unknown(void) { bst_entry m; if (!B.nshow) return 0; bst_get(entry(), &m); return !m.met; }
static void peek(int e) { if (bst_peek(e)) redo(e); }
/* X: hides or shows what isn't known; where everything is shown there is nothing to hide, and X marks, too. The same button for the touch look */
static const char *x_word(void) {
    if (bst_show() != BST_SHOW_ALL) return bst_owned() || B.only ? B.only ? "Show ???" : "Hide ???" : NULL;
    return mark_word();
}
static void x_do(void) {
    if (!x_word()) return;
    if (bst_show() == BST_SHOW_ALL) { mark_do(); return; }
    free(B.stay); B.stay = NULL;
    looked(); B.only ^= 1; B.swap = B.top = 0; T.speed = 0; list_make(); first_seen();
}
static int more(void) { return B.all > B.lines; }  /* places that do not fit */
static void places_go(int d) { const int last = more() ? B.all - B.lines : 0; B.top = B.top + d < 0 ? 0 : B.top + d > last ? last : B.top + d; }
static int by_start(void) { return more() && !winopts_pad_stick2(); }  /* a pad without a right stick: Start opens the window of the places (ORCH 12-30) */
static void view(int big) { T.speed = 0; B.hold.on = 0; if (!big) first_seen(); B.in = B.top = 0; B.from_list = big; B.big = g_settings.bestiary_view = big; }
int beastpage_press(int pb) {
    if (B.in) switch (pb) {  /* in the window of the places: Up / Down move them, Left, A or B leaves it */
    case PB_UP: places_go(-1); return 0;
    case PB_DOWN: places_go(1); return 0;
    case PB_LEFT: case PB_A: case PB_B: case PB_START: B.in = B.top = 0; return 0;
    case PB_RIGHT: case PB_X: return 0;
    }
    switch (pb) {
    case PB_UP: round_go(-1); break;
    case PB_DOWN: round_go(1); break;
    case PB_LEFT: case PB_RIGHT: mark_do(); break;
    case PB_L: if (B.big) round_go(-1); else go(B.at - ROWS); break;
    case PB_R: if (B.big) round_go(1); else go(B.at + ROWS); break;
    case PB_A: view(!B.big); break;
    case PB_X: x_do(); break;
    case PB_Y: if (unknown()) { peek(entry()); hold_start(&B.hold); } else if (both_now()) B.swap ^= 1; break;
    case PB_B: case PB_START:
        if (pb == PB_START && by_start()) { B.in = 1; break; }
        if (B.big && B.from_list) { view(0); break; }
        return 1;
    }
    return 0;
}
void beastpage_release(int pb) { if (pb == PB_Y) B.hold.on = 0; }
void beastpage_stick2(int d) {
    if (d == B.stick) return;
    B.stick = d; B.stick_ms = SDL_GetTicks() + 400;
    if (B.open && d && more()) places_go(d);
}
static void stick_on(void) {  /* it is held: on and on */
    const uint64_t now = SDL_GetTicks();
    if (!B.stick || now < B.stick_ms) return;
    B.stick_ms = now + 90;
    if (more()) places_go(B.stick);
}

/* ---- drawing ---- */
static void words(float x, float y, float h, const char *s, float z, uint32_t c, int right) { bp_text_line(right ? x - bp_text_width(s, z) : x, y, h, s, z, c); }
static uint32_t dim(void) { return 0xffb09a90u; }  /* what is not known */
/* output pixels a dot of the sheet: pixel art has dots of 2 x 2, each a whole number of pixels; no larger than `most` page units a dot of the sheet, but a tiny one may
 * grow until its longer side has `least` units */
static float scale_of(const art_t *a, float w, float h, int pixel, float most, float least) {
    most = fmaxf(most, least / (float)(a->w > a->h ? a->w : a->h));
    float s = fminf(fminf(w * g_k / (float)a->w, h * g_k / (float)a->h), most * g_k);
    if (pixel && s * 2 >= 1) s = floorf(s * 2) / 2;
    return s;
}
static int slow_log(void) { static int slow = -1; if (slow < 0) slow = getenv("FFD_PARTS_SLOW") != NULL; return slow; }
/* a picture `s` times as large on the canvas, its top left at x0, y0. Smooth: each pixel a mix of the four dots around its middle, by their alpha. Which dots and how much
 * of each: worked out once for a column and once for a row; several rows at once (par.h): at 4K the big view's picture took 35 ms, each step from monster to monster */
typedef float f4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
typedef uint8_t b4 __attribute__((vector_size(4)));
typedef struct { const ov_canvas *c; const art_t *a; float s; int x0, y0, from, to, top, pixel, solid; const int *u; const float *f; } blit_t;
static inline void lay(uint8_t *q, const uint8_t p[4]) {
    if (p[3] == 255) { memcpy(q, p, 4); return; }
    for (int k = 0; k < 3; k++) q[k] = (uint8_t)((p[k] * p[3] + q[k] * (255 - p[3]) + 127) / 255);
    q[3] = 255;
}
static void blit_rows(void *user, int first, int past) {
    const blit_t *const t = user;
    const art_t *const a = t->a;
    static const uint8_t none[8];
    for (int y = t->top + first; y < t->top + past; y++) {
        uint8_t *q = t->c->px + ((size_t)(t->y0 + y) * (size_t)t->c->w + (size_t)(t->x0 + t->from)) * 4;
        float at = ((float)y + .5f) / t->s;
        if (!t->pixel) at -= .5f;
        const int v = (int)floorf(at);
        const float fy = at - (float)v;
        const uint8_t *const r0 = v >= 0 && v < a->h ? a->px + (size_t)v * (size_t)a->w * 4 : NULL, *const r1 = v + 1 >= 0 && v + 1 < a->h ? a->px + (size_t)(v + 1) * (size_t)a->w * 4 : NULL;
        for (int x = t->from; x < t->to; x++, q += 4) {
            const int u = t->u[x - t->from];
            uint8_t p[4];
            if (t->pixel) {
                if (!r0 || u < 0 || u >= a->w) { if (!t->solid) continue; memset(p, 0, 4); } else memcpy(p, r0 + (size_t)u * 4, 4);
            } else {
                const float fx = t->f[x - t->from];
                uint8_t d[16];  /* the four dots; one outside the picture is clear */
                const int in = u >= 0 && u + 1 < a->w;
                if (in) { memcpy(d, r0 ? r0 + (size_t)u * 4 : none, 8); memcpy(d + 8, r1 ? r1 + (size_t)u * 4 : none, 8); }
                else for (int i = 0; i < 4; i++) { const uint8_t *const r = i < 2 ? r0 : r1; const int c = u + (i & 1); memcpy(d + i * 4, r && c >= 0 && c < a->w ? r + (size_t)c * 4 : none, 4); }
                if (!(d[3] | d[7] | d[11] | d[15])) { if (!t->solid) continue; memset(p, 0, 4); }
                else {
                    f4 sum = {0};
                    for (int i = 0; i < 4; i++) {
                        const float g = (i & 1 ? fx : 1 - fx) * (i & 2 ? fy : 1 - fy) * (float)d[i * 4 + 3];
                        b4 dot;
                        memcpy(&dot, d + i * 4, 4);
                        dot[3] = 1;
                        sum += (f4){g, g, g, g} * __builtin_convertvector(dot, f4);
                    }
                    const float all = sum[3];
                    if (all > 0) { const f4 m = sum / (f4){all, all, all, all} + (f4){.5f, .5f, .5f, .5f}; const b4 o = __builtin_convertvector(__builtin_convertvector(m, i4), b4); memcpy(p, &o, 4); } else memset(p, 0, 4);
                    p[3] = (uint8_t)(all + .5f);
                }
            }
            if (t->solid) p[3] = 255;  /* (the ground: at its rim, too, nothing lies below it but memory nobody has written) */
            lay(q, p);
        }
    }
}
static void blit(const ov_canvas *c, const art_t *a, float s, int x0, int y0, int pixel, int solid, int row, int past) {  /* only what falls on the canvas's rows row .. past - 1 */
    const int w = (int)lroundf((float)a->w * s), h = (int)lroundf((float)a->h * s);
    const int i0 = x0 < 0 ? -x0 : 0, i1 = c->w - x0 < w ? c->w - x0 : w, j0 = y0 < row ? row - y0 : 0, j1 = past - y0 < h ? past - y0 : h;
    if (i0 >= i1 || j0 >= j1) return;
    int *const u = malloc((sizeof *u + sizeof(float)) * (size_t)(i1 - i0));
    if (!u) return;
    float *const f = (float *)(u + (i1 - i0));
    for (int x = i0; x < i1; x++) { float at = ((float)x + .5f) / s; if (!pixel) at -= .5f; u[x - i0] = (int)floorf(at); f[x - i0] = at - floorf(at); }
    blit_t t = {c, a, s, x0, y0, i0, i1, j0, pixel, solid, u, f};
    par_rows(j1 - j0, 32, blit_rows, &t);
    free(u);
}
/* the big view's picture: the ground of the first place where the party has been, the monster on it; without a ground the window's own colours */
static void pic_size(int *w, int *h) { *w = (int)lroundf((BIG_W - 2 * IN) * g_k); *h = (int)lroundf((Y1 - Y0 - 2 * IN) * g_k); }
static void pic_rows(set_t *s, int past) {  /* its rows s->row .. past - 1 */
    const int w = B.pic.w, h = B.pic.h, pixel = s->art == BST_PIXEL, row = s->row;
    if (s->ground.px) {
        float k = fmaxf((float)w / (float)s->ground.w, (float)h / (float)s->ground.h);
        if (pixel) k = ceilf(k * 2) / 2;
        blit(&B.pic, &s->ground, k, (w - (int)((float)s->ground.w * k)) / 2, 0, pixel, 1, row, past);
    } else {
        uint32_t c[2];
        bp_window_colours(&c[0], &c[1]);
        for (int y = row; y < past; y++) {
            uint8_t o[4] = {0, 0, 0, 255};
            uint32_t v;
            for (int i = 0; i < 3; i++) { const int a = c[0] >> (8 * i) & 255, b = c[1] >> (8 * i) & 255; o[i] = (uint8_t)(a + (b - a) * y / h); }
            memcpy(&v, o, 4);
            SDL_memset4(B.pic.px + (size_t)y * (size_t)w * 4, v, (size_t)w);
        }
    }
    const float k = scale_of(&s->mon, 800, 660, pixel, 4.5f, 260);
    const int mw = (int)((float)s->mon.w * k), mh = (int)((float)s->mon.h * k), foot = (int)((float)h * .86f), mid = (int)((float)h * .6f) + mh / 2;  /* a small one stands about the middle, a tall one on the same ground */
    blit(&B.pic, &s->mon, k, (w - mw) / 2, (mid < foot ? mid : foot) - mh, pixel, 0, row, past);
    s->row = past;
}
static int ground_make(set_t *s, int wait) {  /* 0 = it is still being read */
    if (s->art == BST_HD) {
        if (J.t && J.gen != s->gen && SDL_GetAtomicInt(&J.done)) free(job_end().px);  /* (for one that is no longer near) */
        if (!wait && J.t && (J.gen != s->gen || !SDL_GetAtomicInt(&J.done))) return 0;
        if (!wait && !J.t && bst_ground_name(s->e, J.name)) {
            SDL_SetAtomicInt(&J.done, 0);
            J.gen = s->gen;
            if ((J.t = SDL_CreateThread(job_run, "ffd-ground", NULL))) return 0;
        }
        if (J.t && J.gen == s->gen) s->ground = job_end();
    }
    if (!s->ground.px) s->ground.px = bst_ground(s->e, s->art, &s->ground.w, &s->ground.h);
    if (!s->ground.px) s->ground.px = bst_ground(s->e, !s->art, &s->ground.w, &s->ground.h);
    return 1;
}
/* the next steps for these pictures, up to `goal`, until the clock says `until` (0 = all of them now). 1 = nothing is left to do */
static int set_make(set_t *s, int goal, uint64_t until) {
    enum { RUN = 192 };
    int w, h;
    pic_size(&w, &h);
    if (s->step == S_PIC && !gl1_overlay_layer_has(s->tex, w, h)) s->step = S_GROUND;  /* the window has another size now, or the graphics card is another one */
    if (s->step == S_MADE && (B.pic_of != s->gen || B.pic.w != w || B.pic.h != h)) s->step = S_GROUND;  /* another one was put together there meanwhile */
    while (s->step < goal && !(s->step >= S_BOTH && !s->mon.px)) {
        const uint64_t t0 = SDL_GetTicksNS();
        const int step = s->step;
        if (until && t0 >= until) return 0;
        switch (step) {
        case S_NONE:
            s->gen = ++g_gen;
            s->mon.px = bst_picture(s->e, s->art, &s->mon.w, &s->mon.h);
            if (!s->mon.px) s->mon.px = bst_picture(s->e, !s->art, &s->mon.w, &s->mon.h);
            s->step = S_MON;
            break;
        case S_MON: s->both = bst_both_with(s->e, s->art, s->mon.px, s->mon.w, s->mon.h); s->step = S_BOTH; break;
        case S_BOTH:
            if (!ground_make(s, !until)) return 0;
            s->step = S_GROUND;
            break;
        case S_GROUND:
            if (!B.pic.px || B.pic.w != w || B.pic.h != h) {
                free(B.pic.px);
                B.pic = (ov_canvas){malloc((size_t)w * (size_t)h * 4), w, h, (size_t)w * (size_t)h * 4};
                B.pic_of = 0;
                if (!B.pic.px) { B.pic.w = 0; return 1; }
            }
            if (B.pic_of != s->gen) { B.pic_of = s->gen; s->row = 0; }
            pic_rows(s, until && h - s->row > RUN ? s->row + RUN : h);
            if (s->row == h) { s->step = S_MADE; s->row = 0; }
            break;
        case S_MADE: {
            const int to = until && h - s->row > RUN ? s->row + RUN : h;
            if (gl1_overlay_layer_part(s->tex, B.pic.px, w, h, 0, s->row, w, to)) s->row = to;
            else { gl1_overlay_layer_put(s->tex, B.pic.px, w, h); s->row = h; }
            if (s->row == h) { s->step = S_PIC; s->row = 0; }
            break;
        }
        }
        if (slow_log()) rt_log("bestiary: %s, picture %d of %d: %.1f ms\n", until ? "ahead" : "now", step + 1, s->e + 1, (double)(SDL_GetTicksNS() - t0) / 1e6);
    }
    return 1;
}
static set_t *set_find(int e, int art) { for (int i = 0; i < NEAR; i++) if (B.near[i].e == e && B.near[i].art == art) return &B.near[i]; return NULL; }
static set_t *set_oldest(void) { set_t *o = B.near; for (int i = 1; i < NEAR; i++) if (B.near[i].used < o->used) o = &B.near[i]; return o; }
static void set_start(set_t *s, int e, int art) { set_clear(s); s->e = e; s->art = art; }
static void set_now(int e, int art) {  /* the pictures the page shows: those made ahead, or made now. The ones before stay near */
    static unsigned clock;
    if (B.s.e != e || B.s.art != art) {
        set_t *n = set_find(e, art), was = B.s;
        if (!n) set_start(n = set_oldest(), e, art);
        B.s = *n; *n = was;
        n->used = was.e < 0 ? 0 : ++clock;
    }
    set_make(&B.s, B.big ? S_PIC : S_BOTH, 0);
}
/* a frame in which nothing moves: the pictures the next press may ask for, one after the other, the likeliest first */
static void ahead(int calm) {
    const uint64_t until = SDL_GetTicksNS() + 3000000;
    const int goal = B.big ? S_PIC : S_BOTH, d = B.last < 0 ? -1 : 1, page = B.last > 1 || B.last < -1 ? ROWS * d : 0;
    const int step[NEAR] = {page ? page : d, page ? d : -d, page ? -d : ROWS * d, page ? -page : -ROWS * d};
    set_t *want[NEAR] = {0};
    int e[NEAR], n = 0;
    for (int i = 0; i < (B.big ? 2 : 4); i++) {
        int at = B.big ? B.at + (i ? -d : d) : B.at + step[i];
        if (B.big || step[i] == 1 || step[i] == -1) at = (at + B.nshow) % B.nshow; else at = at < 0 ? 0 : at >= B.nshow ? B.nshow - 1 : at;
        int twice = at == B.at;  /* (a short list) */
        for (int k = 0; k < n; k++) twice |= e[k] == B.show[at];
        if (!twice) e[n++] = B.show[at];
    }
    static unsigned turn;
    turn++;
    const int art = bst_art();
    for (int i = 0; i < n; i++) if ((want[i] = set_find(e[i], art))) want[i]->used = 0x80000000u | turn;  /* (these are not thrown away for one another) */
    for (int i = 0; i < n; i++) {
        if (!want[i]) { set_t *o = set_oldest(); set_start(o, e[i], art); o->used = 0x80000000u | turn; want[i] = o; }
        if (!set_make(want[i], goal, until)) return;
    }
    if (!set_make(&B.s, S_PIC, until) || !B.s.both || calm < 20) return;  /* the other view; the other art only when nobody holds a button: the game's own reader for it takes up to 11 ms at once */
    set_t *o = set_find(B.s.e, !B.s.art);
    if (!o) set_start(o = set_oldest(), B.s.e, !B.s.art);
    o->used = 0x80000000u | turn;
    set_make(o, goal, until);
}
static void value(float x, float right, float y, float h, const char *name, const char *v, int known) {
    words(x, y, h, name, T_VAL, mk_soft(), 0);
    words(right, y, h, known ? v : "???", T_VAL, known ? MK_WHITE : dim(), 1);
}
static void elements(char *o, size_t n, int bits) {
    size_t at = 0;
    if (bits == 255) { snprintf(o, n, "All"); return; }
    int k = 0;
    for (int b = 0; b < 8; b++) k += bits >> b & 1;
    if (k > 5) { at = (size_t)snprintf(o, n, "All but "); bits ^= 255; }  /* "All but Dark": the long list does not fit */
    else o[0] = 0;
    const size_t start = at;
    for (int b = 0; b < 8; b++) if (bits >> b & 1 && at < n) at += (size_t)snprintf(o + at, n - at, "%s%s", at > start ? ", " : "", bst_element(b));
    if (!o[0]) snprintf(o, n, "-");
}
static void fact(float x, float col, float right, float y, float h, const char *name, const char *v, int known) {
    words(x, y, h, name, mk_fit(name, T_VAL, 20, col - x - 15), mk_soft(), 0);
    const char *s = known ? v : "???";
    words(col, y, h, s, mk_fit(s, T_VAL, 18, right - col), known ? MK_WHITE : dim(), 0);
}
/* the two windows under the numbers: what it is weak to and so on, as many lines as it has something to say; the places get the rest */
static void drops_text(const bst_entry *m, char *o, size_t n) {
    if (m->ndrop > 1) snprintf(o, n, "%s, %s", m->drop[0].item, m->drop[1].item);
    else snprintf(o, n, "%s", m->ndrop ? m->drop[0].item : "-");
}
static void small_arrow(float cx, float y, int up) { for (int i = 0; i < 8; i++) { const float w = 3.f * (float)(up ? i + 1 : 8 - i); bp_rect(cx - w / 2, y + 2 * (float)i, w, 2, 0, MK_WHITE, MK_WHITE, 1); } }
static void facts(const bst_entry *m, float X, float W, float y0, float y1, float col) {
    char t[200];
    const float x = X + PAD, r = X1 - PAD, H = 57;
    const int bits[4] = {m->weak, m->half, m->none, m->absorb};
    static const char *const word[4] = {"Weak to", "Resists", "Immune to", "Absorbs"};
    int n = 3;
    for (int i = 1; i < 4; i++) n += bits[i] != 0;
    const float in = 22, h = fmaxf(52, (y1 - GAP - y0 - 2 * in) / (float)n), end = y0 + 2 * in + h * (float)n;
    float y = y0 + in;
    mk_window(X, y0, W, end - y0);
    for (int i = 0; i < 4; i++) if (!i || bits[i]) { elements(t, sizeof t, bits[i]); fact(x, col, r, y, h, word[i], t, m->met); y += h; }
    drops_text(m, t, sizeof t); fact(x, col, r, y, h, "Drops", t, m->met);
    fact(x, col, r, y + h, h, "Steal", m->steal ? m->steal : "-", m->met);
    const float p0 = B.py = end + GAP;
    mk_window(X, p0, W, Y1 - p0);
    B.lines = (int)((Y1 - p0 - 30) / H);
    B.all = m->met ? m->nknown + (m->nhidden > 0) : 0;
    y = p0 + 15 + (Y1 - p0 - 30 - H * (float)B.lines) / 2;
    words(x, y, H, "Found in", mk_fit("Found in", T_VAL, 20, col - x - 15), mk_soft(), 0);
    if (!B.all) { words(col, y, H, m->met ? "-" : "???", T_VAL, m->met ? MK_WHITE : dim(), 0); return; }
    if (B.top > B.all - B.lines) places_go(0);
    const int cut = more() && !B.in && !B.top && !g_touch, show = cut ? B.lines - 1 : B.lines;
    for (int i = B.top; i < B.all && i < B.top + show; i++, y += H) {
        const char *s = i < m->nknown ? bst_place(B.s.e, i) : NULL;
        if (!s) { if (m->nhidden > 1) snprintf(t, sizeof t, "??? x %d", m->nhidden); else snprintf(t, sizeof t, "???"); s = t; }
        words(col, y, H, s, mk_fit(s, T_VAL, 18, r - col), i < m->nknown ? MK_WHITE : dim(), 0);
    }
    if (cut) { snprintf(t, sizeof t, "and %d more", m->nknown + m->nhidden - show); words(col, y, H, t, T_VAL, mk_soft(), 0); }
    if (B.in || B.top || g_touch) {
        const float ax = g_touch ? X1 - 36 : X + W / 2;  /* (the touch look shows a full window of them: beside the names) */
        if (B.top > 0) small_arrow(ax, p0 + (g_touch ? 24 : 9), 1);
        if (B.top + B.lines < B.all) small_arrow(ax, (float)Y1 - (g_touch ? 40 : 24), 0);
        if (B.in) mk_hand(x + 6, p0 + ((float)Y1 - p0) / 2, 0);
    }
}
static void head(void) {
    char t[40];
    mk_window(X0, TOP, 342, HEAD);
    bp_text_box(X0, TOP, 342, HEAD, cmdlay_own_word(), mk_fit(cmdlay_own_word(), 44, 24, 342 - 40), MK_WHITE);
    mk_window(X0 + 342 + GAP, TOP, LIST_W - 342 - GAP, HEAD);
    snprintf(t, sizeof t, "%d / %d", bst_owned(), B.n);
    bp_text_box(X0 + 342 + GAP, TOP, LIST_W - 342 - GAP, HEAD, t, 40, MK_WHITE);
}
static void numbers_text(const bst_entry *m, char v[6][16]) {
    const int n[6] = {m->level, m->hp, m->exp, m->gil, m->ap, m->count};
    for (int i = 0; i < 6; i++) snprintf(v[i], 16, "%d", n[i]);
}
/* the sixth line. A number only where one was counted; a check mark: beaten before the list counted, marked by hand, or proven by the story; "-": not met at all */
static void defeated(float x, float right, float y, float h, const bst_entry *m, const char *count) {
    const int tick = m->met && !m->count && (m->beaten || m->marked || m->proven);
    value(x, right, y, h, "Defeated", tick ? "" : m->seen || m->count ? count : "-", m->met);
    if (tick) for (int i = 0; i < 28; i++) bp_rect(right - 28 + (float)i, y + h / 2 - 2 + (float)(i < 9 ? i : 18 - i), 1.5f, 6, 0, MK_WHITE, MK_WHITE, 1);
}
/* the numbers' names as the game writes them in its language ("Niv. " has a space at its end) */
static const char *value_name(int i) {
    static const int id[5] = {80, 83, 86, 116, 103};
    static const char *const en[5] = {"LV", "HP", "EXP", "Gil", "AP"};
    static char t[5][24];
    const char *s = padui_sysmsg(id[i]);
    snprintf(t[i], sizeof t[i], "%s", s && strlen(s) < sizeof t[i] ? s : en[i]);
    for (size_t n = strlen(t[i]); n && t[i][n - 1] == ' ';) t[i][--n] = 0;
    return t[i];
}
static void compact(const bst_entry *m) {
    char v[6][16], t[200];
    const float X = X0 + LIST_W + GAP, W = X1 - X, y2 = (float)(TOP + 444 + g_l.up), y3 = y2 + 267;
    mk_window(X0, Y0, LIST_W, Y1 - Y0);
    const int top = top_row();
    for (int i = top; i < B.nshow && i < top + ROWS; i++) {
        bst_entry r;
        bst_get(B.show[i], &r);
        const float y = ROW_Y + ROW_H * (float)(i - top);
        if (i == B.at) mk_bar(X0 + 12, y + 3, LIST_W - 24 - (g_touch && B.nshow > ROWS ? BAR_W + 6 : 0), ROW_H - 6);
        snprintf(t, sizeof t, "%d", r.number);
        words(X0 + 186, y, ROW_H, t, T_ROW, r.own ? mk_soft() : dim(), 1);
        const float room = LIST_W - 27 - 210 - (g_touch ? 12 : 0) - (r.fresh ? 75 : 0);
        const char *s = r.met ? r.name : "???";
        words(X0 + 210, y, ROW_H, s, mk_fit(s, T_ROW, 20, room), r.own ? MK_WHITE : dim(), 0);
        if (r.fresh) words(X0 + LIST_W - (g_touch ? 39 : 27), y, ROW_H, "New", 28, YELLOW, 1);
        if (i == B.at && !B.in && !g_touch) mk_hand(X0 + 100, y + ROW_H / 2, 0);
    }
    if (g_touch && B.nshow > ROWS) {  /* where in the list this is */
        const float x = X0 + LIST_W - 9 - BAR_W, y = (float)Y0 + 16, h = (float)(Y1 - Y0) - 32, part = fmaxf(h * (float)ROWS / (float)B.nshow, 48);
        bp_rect(x, y, BAR_W, h, BAR_W / 2.f, 0x60201008u, 0x60201008u, 1);
        bp_rect(x, y + (h - part) * (float)top / (float)(B.nshow - ROWS), BAR_W, part, BAR_W / 2.f, 0xffe0d0c8u, 0xffe0d0c8u, 1);
    }
    if (!g_touch && top > 0) small_arrow(X0 + LIST_W / 2.f, Y0 + 9, 1);
    if (!g_touch && top + ROWS < B.nshow) small_arrow(X0 + LIST_W / 2.f, Y1 - 24, 0);
    mk_window(X, TOP, W, y2 - GAP - TOP);
    const float px = X + 27, pw = 510, ph = 390 + (float)g_l.up, tx = X + 570, tr = X + 945, y = (float)TOP + 36 + (float)g_l.up / 2;
    if (m->met && B.s.mon.px) {
        const float s = scale_of(&B.s.mon, pw, ph, B.s.art == BST_PIXEL, 3, 170), w = (float)B.s.mon.w * s / g_k, h = (float)B.s.mon.h * s / g_k;
        const ov_canvas im = {B.s.mon.px, B.s.mon.w, B.s.mon.h, 0};
        bp_sprite(px + (pw - w) / 2, TOP + (y2 - GAP - TOP - h) / 2, w, h, &im, B.s.art == BST_PIXEL, B.s.gen);
    } else if (!m->met) bp_text_box(px, TOP, pw, y2 - GAP - TOP, "?", 240, dim());
    const char *s = m->met ? m->name : "???";
    words(tx, y, CLOSE, s, mk_fit(s, 42, 24, W - 570 - PAD), m->own ? MK_WHITE : dim(), 0);
    if (m->boss) words(X1 - PAD, y + CLOSE, CLOSE, "Boss", T_VAL, YELLOW, 1);
    numbers_text(m, v);
    for (int i = 0; i < 5; i++) value(tx, tr, y + CLOSE * (float)(i + 1), CLOSE, value_name(i), v[i], m->met);
    defeated(tx, tr, y + CLOSE * 6, CLOSE, m, v[5]);
    facts(m, X, W, y2, y3, X + 300);
}
static void big(const bst_entry *m) {
    char v[6][16], t[200];
    const float X = X0 + BIG_W + GAP, W = X1 - X, y2 = (float)Y0 + 240, y3 = y2 + 264, r = X1 - PAD;
    const int pic = m->met && B.s.step == S_PIC;
    if (pic) bp_window_under(X0 + IN, Y0 + IN, BIG_W - 2 * IN, Y1 - Y0 - 2 * IN);
    mk_window(X0, Y0, BIG_W, Y1 - Y0);
    bp_window_under(0, 0, 0, 0);
    if (pic) bp_hole_window(X0, Y0, BIG_W, Y1 - Y0);  /* (beastpage_draw has put it below) */
    else if (!m->met) bp_text_box(X0, Y0, BIG_W, Y1 - Y0, "?", 380, dim());
    if (g_touch && B.nshow > 1) for (int i = 0; i < 2; i++) {  /* to the next one */
        const float x = i ? X0 + BIG_W - IN - 12 - SIDE : X0 + IN + 12, y = (float)(Y0 + Y1) / 2 - SIDE / 2.f;
        bp_rect(x, y, SIDE, SIDE, SIDE / 2.f, 0x90401c10u, 0x90401c10u, 1);
        mk_arrow(x + SIDE / 2.f, y + SIDE / 2.f, 52, i ? 1 : -1, MK_WHITE);
    }
    mk_window(X, TOP, W, HEAD);
    snprintf(t, sizeof t, "%d", m->number);
    words(X + 105, TOP, HEAD, t, T_VAL, m->own ? mk_soft() : dim(), 1);
    const char *s = m->met ? m->name : "???";
    const float room = W - 129 - PAD - (m->boss || m->fresh ? 130 : 0);
    words(X + 129, TOP, HEAD, s, mk_fit(s, 42, 24, room), m->own ? MK_WHITE : dim(), 0);
    if (m->boss || m->fresh) words(r, TOP, HEAD, m->boss ? "Boss" : "New", T_VAL, YELLOW, 1);
    mk_window(X, Y0, W, y2 - GAP - Y0);
    numbers_text(m, v);
    for (int i = 0; i < 5; i++) { const float x = X + PAD + (i > 2 ? 435.f : 0); value(x, x + 375, Y0 + 22 + LINE * (float)(i % 3), LINE, value_name(i), v[i], m->met); }
    defeated(X + PAD + 435, X + PAD + 435 + 375, Y0 + 22 + LINE * 2, LINE, m, v[5]);  /* (beside EXP) */
    facts(m, X, W, y2, y3, X + 294);
}
/* the touch look's buttons: what the controller look has as keys, always at the same places */
enum { F_ONLY, F_MARK, F_VIEW, F_ART, F_BACK, F_N };
static const char *foot_word(int i) {
    switch (i) {
    case F_ONLY: return x_word();
    case F_VIEW: return B.big ? "Compact view" : "Big view";
    case F_MARK: return bst_show() != BST_SHOW_ALL ? mark_word() : NULL;  /* (there F_ONLY is it) */
    case F_ART: return unknown() ? HOLD_WORDS : both_now() ? B.s.art == BST_PIXEL ? "HD art" : "Pixel art" : NULL;
    default: return "Back";
    }
}
static float foot_w(int i) { return i == F_VIEW || i == F_MARK || (i == F_ONLY && bst_show() == BST_SHOW_ALL) ? VIEW_W : FOOT_W; }  /* (there X says "Not defeated": the same letters as beside it; one width for both its words) */
static float foot_x(int i) { return i == F_ONLY ? X0 : i == F_MARK ? X0 + FOOT_W + 32 : i == F_VIEW ? X1 - 2 * (FOOT_W + FOOT_GAP) - VIEW_W : (float)(X1 - FOOT_W - (F_BACK - i) * (FOOT_W + FOOT_GAP)); }
static void inside(void *user) {
    const bst_entry *m = user;
    head();
    if (B.big) big(m); else compact(m);
    if (g_touch) for (int i = 0; i < F_N; i++) if (foot_word(i)) {
        mk_window(foot_x(i), g_l.foot_y, foot_w(i), g_l.foot_h);
        bp_text_box(foot_x(i), g_l.foot_y, foot_w(i), g_l.foot_h, foot_word(i), mk_fit(foot_word(i), 42, 24, foot_w(i) - 36), MK_WHITE);
    }
}
/* the list runs on after the finger, slower and slower */
static void run_on(void) {
    const uint64_t now = SDL_GetTicks();
    float dt = (float)(now - T.ms) / 1000;
    if (T.on || T.speed == 0) return;
    T.ms = now;
    dt = fminf(dt, .1f);
    T.rest += T.speed * dt;
    const int n = (int)T.rest, was = B.first;
    T.rest -= (float)n;
    if (n) { first_to(B.first + n); if (B.first != was + n) T.speed = 0; }
    T.speed *= expf(-2.2f * dt);
    if (fabsf(T.speed) < 1.5f) T.speed = T.rest = 0;
}
void beastpage_draw(int w, int h, int touch, int style) {
    if (!B.open || !B.nshow) return;
    if (B.change != bst_change()) { art_free(); list_make(); }
    g_k = fminf((float)w / 1920, (float)h / 1080);
    const int was_touch = g_touch, was_rows = ROWS;
    layout(touch, h);
    if (touch != was_touch || ROWS != was_rows) { B.in = 0; first_to(touch && !was_touch ? B.at / 14 * 14 : B.first); first_seen(); }
    if (touch) run_on();
    stick_on();
    if (hold_due(&B.hold)) { peek(-1); T.moved |= T.on; }  /* (the finger that did it is no tap any more) */
    const int e = entry();
    bst_entry m;
    bst_get(e, &m);
    set_now(e, art_now());
    const int both = B.s.both;
    int btn[10], n = 0;
    const char *label[10];
    if (B.in) { btn[n] = OVG_DPAD_UD; label[n++] = "Places"; btn[n] = OVG_B; label[n++] = "Back"; }
    else {
    btn[n] = OVG_A; label[n++] = B.big ? "Compact view" : "Big view";
    btn[n] = OVG_B; label[n++] = "Back";
    if (!m.met) { btn[n] = OVG_Y; label[n++] = HOLD_WORDS; }
    else if (both) { btn[n] = OVG_Y; label[n++] = B.s.art == BST_PIXEL ? "HD art" : "Pixel art"; }
    if (x_word() && bst_show() != BST_SHOW_ALL) { btn[n] = OVG_X; label[n++] = x_word(); }
    btn[n] = OVG_L; label[n++] = "";
    btn[n] = OVG_R; label[n++] = B.big ? "Monster" : "Page";
    if (mark_word()) {
        if (bst_show() == BST_SHOW_ALL) { btn[n] = OVG_X; label[n++] = ""; }
        btn[n] = OVG_DPAD_LR; label[n++] = mark_word();
    }
    if (more() && m.met) { btn[n] = style != CTRLUI_KEYBOARD && by_start() ? OVG_START : OVG_STICK_R_UD; label[n++] = "Places"; }
    }
    gl1_overlay_fill(0, 0, w, h, .03f, .05f, .16f, 1);
    if (B.big && m.met && B.s.step == S_PIC) {
        int pw, ph;
        pic_size(&pw, &ph);
        const float ox = ((float)w - 1920 * g_k) / 2, oy = ((float)h - 1080 * g_k) / 2;
        gl1_overlay_layer_draw(B.s.tex, (float)(int)(ox + (X0 + IN) * g_k + .5f), (float)(int)(oy + (float)(Y0 + IN) * g_k + .5f), (float)pw, (float)ph, 0, 0, 1, 1, 1);
    }
    const mk_page_t p = {.x = X0, .y = TOP, .w = X1 - X0, .h = (touch ? g_l.foot_y + g_l.foot_h : Y1) - TOP, .bare = 1, .draw = inside, .user = &m, .nkey = touch ? 0 : n, .btn = btn, .label = label, .style = style};
    mk_page(&p, w, h);
    static int was[8], calm;
    const int is[8] = {B.at, B.first, B.top, B.in, B.big, B.swap, w, h};
    if (memcmp(was, is, sizeof is)) { memcpy(was, is, sizeof is); calm = 0; } else if (!T.on && T.speed == 0) ahead(++calm);
}

/* ---- a finger, or the mouse: a row chooses it, the chosen one or the picture swaps the view, the space outside leaves ---- */
enum { W_NONE, W_OUT, W_PIC, W_PLACES, W_PREV, W_NEXT, W_BAR, W_FOOT, W_ROW = W_FOOT + F_N };
static int at(float wx, float wy, float *x, float *y) {
    *x = *y = 0;
    const int in = mk_point(wx, wy, x, y);
    if (g_touch && *y >= g_l.foot_y - 6) {  /* the buttons at the foot, down to the screen's edge */
        for (int i = 0; i < F_N; i++) if (foot_word(i) && *x >= foot_x(i) - 12 && *x < foot_x(i) + foot_w(i) + 12) return W_FOOT + i;
        return in ? W_NONE : W_OUT;
    }
    if (!in) return W_OUT;
    if (*y >= B.py && *x >= X0 + GAP + (B.big ? BIG_W : LIST_W) && (B.in || more())) return W_PLACES;
    if (B.big) {
        if (*x >= X0 + BIG_W || *y < Y0) return W_NONE;
        if (g_touch && B.nshow > 1 && fabsf(*y - (float)(Y0 + Y1) / 2) < SIDE * 1.2f) { if (*x < X0 + IN + 48 + SIDE) return W_PREV; if (*x > X0 + BIG_W - IN - 48 - SIDE) return W_NEXT; }  /* larger than what is drawn */
        return W_PIC;
    }
    if (*x >= X0 + LIST_W + GAP) return *y < TOP + 435 + g_l.up ? W_PIC : W_NONE;
    if (g_touch && B.nshow > ROWS && *x >= X0 + LIST_W - 45 && *x < X0 + LIST_W + GAP && *y >= Y0) return W_BAR;
    const int k = (int)floorf((*y - ROW_Y) / ROW_H);
    return *y >= ROW_Y && k < ROWS && top_row() + k < B.nshow && *x < X0 + LIST_W ? W_ROW + k : W_NONE;
}
static void bar_to(float y) { first_to((int)lroundf((y - (float)Y0 - 60) / ((float)(Y1 - Y0) - 120) * (float)(B.nshow - ROWS))); }
int beastpage_touch(int action, float wx, float wy) {
    float x, y;
    if (!B.open) return 0;
    const int what = at(wx, wy, &x, &y);
    const uint64_t now = SDL_GetTicks();
    if (action == 0) {
        const int ran = what >= W_ROW && fabsf(T.speed) > 4;  /* a finger on a list that runs stops it, no more */
        T.on = 1; T.what = what; T.moved = ran; T.at = what == W_PLACES ? B.top : g_touch ? B.first : B.at; T.x0 = x; T.y0 = T.y = y; T.speed = T.rest = 0; T.ms = now;
        if (what == W_FOOT + F_ART && unknown()) hold_start(&B.hold);
        return 0;
    }
    if (!T.on) return 0;
    if (fabsf(x - T.x0) > 18 || fabsf(y - T.y0) > 18) T.moved = 1;
    if (T.moved || action != 1) B.hold.on = 0;
    if (action == 1) {
        if (T.what == W_BAR) { bar_to(y); return 0; }
        if (!T.moved) return 0;
        if (T.what == W_PLACES) { B.top = T.at; places_go(-(int)lroundf((y - T.y0) / 57)); }
        else if (T.what >= W_ROW && !g_touch) go(T.at - (int)lroundf((y - T.y0) / ROW_H));  /* the list goes with the finger */
        else if (T.what >= W_ROW) {
            first_to(T.at - (int)lroundf((y - T.y0) / ROW_H));
            if (now > T.ms) {
                const float v = -(y - T.y) / ROW_H * 1000 / (float)(now - T.ms), part = fminf((float)(now - T.ms) / 60, 1);
                T.speed += (v - T.speed) * part;
                T.speed = fmaxf(-FAST, fminf(T.speed, FAST));
                T.ms = now; T.y = y;
            }
        }
        return 0;
    }
    T.on = 0;
    if (now - T.ms > 90 || T.what < W_ROW || !g_touch || action != 2) T.speed = 0;  /* it stood still before it was lifted */
    T.ms = now;
    if (action != 2) return 0;
    if (T.moved && g_touch && B.big && (T.what == W_PIC || T.what == W_PREV || T.what == W_NEXT) && fabsf(x - T.x0) > 90 && fabsf(x - T.x0) > fabsf(y - T.y0)) { round_go(x < T.x0 ? 1 : -1); return 0; }
    if (T.moved || what != T.what) return 0;
    T.speed = 0;
    if (what == W_OUT) return beastpage_press(PB_B);
    if (what >= W_FOOT && what < W_ROW) {
        static const int key[F_N] = {PB_X, PB_LEFT, PB_A, PB_Y, PB_B};
        const int out = beastpage_press(key[what - W_FOOT]);
        B.hold.on = 0;  /* (this press is over already) */
        return out;
    }
    if (what == W_PREV || what == W_NEXT) round_go(what == W_NEXT ? 1 : -1);
    else if (what == W_BAR) bar_to(y);
    else if (what == W_PIC) view(!B.big);
    else if (what >= W_ROW) { const int i = top_row() + what - W_ROW; if (i == B.at) view(1); else go(i); }
    return 0;
}
void beastpage_wheel(int d, float wx, float wy) {
    float x, y;
    if (B.in || at(wx, wy, &x, &y) == W_PLACES) places_go(d); else go(B.at + d);
}
void beastpage_log(char *o, int n) {
    int k = snprintf(o, (size_t)n, "bestiary %s %d of %d%s%s", B.big ? "big" : "compact", entry() + 1, B.nshow, B.only && bst_show() != BST_SHOW_ALL ? " only met" : "", B.nshow ? art_now() == BST_PIXEL ? " pixel" : " hd" : "");
    bst_entry m = {0};
    if (B.nshow) bst_get(entry(), &m);
    if (k > 0 && k < n) k += snprintf(o + k, (size_t)(n - k), "%s%s, %d count", !B.nshow || m.met ? "" : " ???", m.marked ? " marked" : m.beaten ? " beaten" : "", bst_owned());
    if (B.top && !B.in && k > 0 && k < n) k += snprintf(o + k, (size_t)(n - k), " places from %d of %d", B.top + 1, B.all);
    if (B.in && k > 0 && k < n) snprintf(o + k, (size_t)(n - k), " places from %d of %d", B.top + 1, B.all);
}
