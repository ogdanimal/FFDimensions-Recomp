/* menukit.c: a window over a page (mk_page_t.over). The screen is put together as the graphics card does it (8 bits a colour) and held against the old way, where the page's own
 * draw darkened its picture: no dot more than 1 of 255 away, but for a few see-through ones by 2 (up to one in 1000): both ways round there,
 * and against the exact mixture the old one was 1.5 away at most, this one 1.2. Also: the page is not sent again when the window opens, no old picture shows after quick opening and closing or another window size.
 * cc -Ibuild/deps/sdl-src/include -Ibuild/gen -Isrc/runtime -o t tools/win/pageover-test.c src/host/menukit.c src/host/dirty.c -lm && ./t */
#include <stdlib.h>
#define FFD_TESTHOOKS_H  /* (the build's ffd_testhooks.h is not here) */
static const char *test_getenv(const char *n) { (void)n; return NULL; }
#include "../../src/host/bluepage.c"
#include "../../src/host/menukit.h"
#include "../../src/host/lookpic.h"

ov_clip_t ov_clip;
int font_gen, font_menu;
Uint64 SDL_GetTicksNS(void) { return 0; }
void *SDL_memset4(void *d, Uint32 v, size_t n) { for (Uint32 *q = d; n--;) *q++ = v; return d; }
const char *remap_dir_key(int d) { (void)d; return NULL; }
SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, SDL_PixelFormat f, void *px, int pitch) { (void)w; (void)h; (void)f; (void)px; (void)pitch; return NULL; }
void SDL_DestroySurface(SDL_Surface *f) { (void)f; }
bool SDL_SaveBMP(SDL_Surface *f, const char *n) { (void)f; (void)n; return false; }
void par_rows(int n, int run, void (*fn)(void *user, int from, int to), void *user) { (void)run; fn(user, 0, n); }
void gl1_rows(void (*par)(int n, int run, void (*fn)(void *user, int from, int to), void *user)) { (void)par; }
int ov_text_width(float z, const char *s) { return (int)(z * (float)strlen(s) / 2); }
int ov_text(ov_canvas *c, int x, int y, float z, const char *s, uint32_t col) { (void)c; (void)x; (void)y; (void)col; return ov_text_width(z, s); }
int ov_text_ink(float z, const char *s, int *x0, int *y0, int *x1, int *y1) { *x0 = *y0 = 0; *x1 = ov_text_width(z, s); *y1 = (int)z; return 1; }
void ov_fill(ov_canvas *c, int x, int y, int w, int h, uint32_t col) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)col; }
int ov_glyph(ov_canvas *c, int x, int y, int h, int s, int b) { (void)c; (void)x; (void)y; (void)s; (void)b; return h; }
int ov_glyph_raw(ov_canvas *c, int x, int y, int h, int s, int b) { return ov_glyph(c, x, y, h, s, b); }
int ov_glyph_width(int h, int s, int b) { (void)s; (void)b; return h; }
int custom_art_gen(void) { return 0; }
int remap_glyph_pad(int b) { return b; }
const char *remap_glyph_key(int b) { (void)b; return "C"; }
const char *remap_menu_key(void) { return "F1"; }
const char *remap_menu_pad(int s) { (void)s; return "View"; }
int settings_ui_window_key(void) { return 0; }
int settings_ui_window_solid(float k, float ox, float oy, float x, float y, float w, float h, dirty_box_t *o) { (void)k; (void)ox; (void)oy; (void)x; (void)y; (void)w; (void)h; (void)o; return 0; }
void settings_ui_touch(ov_canvas *c, float k, float ox, float oy, int part, float x, float y, float w, float h, int state) { (void)c; (void)k; (void)ox; (void)oy; (void)part; (void)x; (void)y; (void)w; (void)h; (void)state; }
const style_pic_t *style_art(int what) { (void)what; return NULL; }
unsigned style_art_key(void) { return 0; }
void rt_log(const char *f, ...) { (void)f; }
lookpic_t lookpic_get(int kind, int src, const char *id, int w, int h) { (void)kind; (void)src; (void)id; (void)w; (void)h; return (lookpic_t){0}; }
int lookpic_step(void) { return 0; }
void ov_begin(ov_canvas *c, int w, int h, uint32_t bg) {
    const size_t n = (size_t)w * (size_t)h * 4;
    if (n > c->cap) { c->px = realloc(c->px, n); c->cap = n; }
    c->w = w; c->h = h;
    for (size_t i = 0; i < n; i += 4) memcpy(c->px + i, &bg, 4);
}
/* a window as the menu's: a soft shadow, see-through blue, a frame */
void settings_ui_window(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h) {
    (void)c; (void)k; (void)ox; (void)oy;
    rrect(x + 4, y + 8, w, h, 14, 0xff000000u, 0xff000000u, 16, .6f);
    rrect(x, y, w, h, 14, 0xffffffffu, 0xffffffffu, 0, 1);
    rrect(x + 5, y + 5, w - 10, h - 10, 10, 0xff9c3a26u, 0xff401006u, 0, .86f);
}

/* the graphics card */
static struct { uint8_t *px; int w, h; } T[32];
static uint8_t *scr;
static int sw, sh, sent[32];
static void put(int x, int y, const uint8_t *s) {
    uint8_t *d = scr + ((size_t)y * (size_t)sw + (size_t)x) * 4;
    const float a = (float)s[3] / 255;
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)((float)s[i] * a + (float)d[i] * (1 - a) + .5f);
}
void gl1_overlay_rgba_keep(const uint8_t *b, int w, int h, int x, int y, int slot, int upload) {
    if (T[slot].w != w || T[slot].h != h) upload = 1;
    if (upload) { T[slot].px = realloc(T[slot].px, (size_t)w * (size_t)h * 4); memcpy(T[slot].px, b, (size_t)w * (size_t)h * 4); T[slot].w = w; T[slot].h = h; sent[slot] += w * h; }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (x + i >= 0 && y + j >= 0 && x + i < sw && y + j < sh) put(x + i, y + j, T[slot].px + ((size_t)j * (size_t)w + (size_t)i) * 4);
}
int gl1_overlay_rgba_part(const uint8_t *b, int w, int h, int slot, int x0, int y0, int x1, int y1) {
    if (T[slot].w != w || T[slot].h != h) return 0;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > w ? w : x1; y1 = y1 > h ? h : y1;
    for (int j = y0; j < y1; j++) memcpy(T[slot].px + ((size_t)j * (size_t)w + (size_t)x0) * 4, b + ((size_t)j * (size_t)w + (size_t)x0) * 4, (size_t)(x1 - x0) * 4);
    if (x1 > x0 && y1 > y0) sent[slot] += (x1 - x0) * (y1 - y0);
    return 1;
}
void gl1_overlay_fill(int x, int y, int w, int h, float r, float g, float b, float a) {
    const float c[3] = {r * 255, g * 255, b * 255};
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) { uint8_t *d = scr + ((size_t)j * (size_t)sw + (size_t)i) * 4; for (int q = 0; q < 3; q++) d[q] = (uint8_t)(c[q] * a + (float)d[q] * (1 - a) + .5f); }
}

static int bad;
static void ok(int c, const char *what, const char *when, int n) { printf("%s %s%s (%d)\n", c ? "PASS" : "FAIL", what, when, n); bad |= !c; }
static int win, old_way, full;  /* win: 0 none, 1, 2 = two windows of other sizes, 3 = as large as 1 with other things in it */
static const float W[4][4] = {{0}, {420, 262.5f, 1080, 540}, {330, 120, 1260, 901}, {420, 262.5f, 1080, 540}};
static void over(void *u) {
    (void)u;
    mk_window(W[win][0], W[win][1], W[win][2], W[win][3]);
    bp_rect(500, W[win][1] + (win == 3 ? 300 : 90), 700, 60, 9, 0xffe0c040u, 0xff20c0f0u, .7f);
}
static void over_at(void *u, float at[4]) { (void)u; memcpy(at, W[win], sizeof W[win]); }
static void page(void *u) {
    (void)u;
    if (full) bp_rect(0, 0, 1920, 1080, 0, 0xff502010u, 0xff301008u, 1);
    mk_window(100, 90, 1100, 700); mk_window(1230, 90, 590, 700);
    for (int i = 0; i < 9; i++) bp_rect(160, 150 + 66.6f * (float)i, 900, 40, 5, 0xffffffffu, 0xff80a0ffu, .2f + .08f * (float)i);
    bp_rect(130, 160, 40, 40, 4, 0xffffffffu, 0xffffffffu, win ? .5f : 1);  /* the hand */
    if (win && old_way) { bp_rect(-4000, -4000, 10000, 10000, 0, 0xff000000u, 0xff000000u, .5f); over(u); }
}
static void frame(int w, int h, int which, int old) {
    static const int btn[1] = {0};
    static const char *const label[1] = {"Back"};
    sw = w; sh = h; win = which; old_way = old;
    scr = realloc(scr, (size_t)w * (size_t)h * 4);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { uint8_t *d = scr + ((size_t)j * (size_t)w + (size_t)i) * 4; d[0] = (uint8_t)(i * 7 + j); d[1] = (uint8_t)(j * 5); d[2] = (uint8_t)(i ^ j); d[3] = 255; }
    mk_page_t p = {.x = 100, .y = 90, .w = 1720, .h = 700, .bare = 1, .full = full, .draw = page, .btn = btn, .label = label};
    if (which && !old) { p.over.draw = over; p.over.at = over_at; }
    if (which && old) {  /* its picture reached every edge and the key line */
        const float k = fminf((float)w / 1920, (float)h / 1080), oy = ((float)h - 1080 * k) / 2;
        p.x = -4000; p.w = 10000; p.y = -4000; p.h = 4000 + ((float)(h - (int)(54 * k + .5f)) - .5f - oy) / k - 44;
    }
    memset(sent, 0, sizeof sent);
    mk_page(&p, w, h);
}
static uint8_t *copy(void) { uint8_t *c = malloc((size_t)sw * (size_t)sh * 4); memcpy(c, scr, (size_t)sw * (size_t)sh * 4); return c; }
static int apart(const uint8_t *a) {  /* the most a dot is away; 2 counts as 1 while fewer than one dot in 700 is */
    int m = 0, two = 0;
    for (size_t i = 0; i < (size_t)sw * (size_t)sh; i++) {
        int d = 0;
        for (size_t q = i * 4; q < i * 4 + 3; q++) if (abs(a[q] - scr[q]) > d) d = abs(a[q] - scr[q]);
        two += d == 2; if (d > m) m = d;
    }
    return m == 2 && two < sw * sh / 700 ? 1 : m;
}

int main(void) {
    static const struct { int w, h; } S[] = {{1280, 720}, {1280, 960}, {1366, 768}, {640, 360}, {1920, 1080}};
    enum { N = sizeof S / sizeof *S };
    static uint8_t *want[2][N][4];
    char at[80];
    for (full = 0; full < 2; full++) for (int i = 0; i < N; i++) for (int k = 0; k < 4; k++) { frame(S[i].w, S[i].h, k, 1); want[full][i][k] = copy(); }
    for (full = 0; full < 2; full++) for (int i = 0; i < N; i++) {
        snprintf(at, sizeof at, ", %d x %d%s", S[i].w, S[i].h, full ? ", all of the screen" : "");
        frame(S[i].w, S[i].h, 0, 0);
        ok(apart(want[full][i][0]) == 0, "the page alone is as before", at, apart(want[full][i][0]));
        for (int k = 1; k < 4; k++) {
            frame(S[i].w, S[i].h, k, 0);
            char t[100];
            snprintf(t, sizeof t, ", window %d%s", k, at);
            ok(apart(want[full][i][k]) <= 1, "as the old way, but for the rounding", t, apart(want[full][i][k]));
            ok(sent[9] < S[i].w * S[i].h / 100, "the page below is not sent again", t, sent[9]);
            frame(S[i].w, S[i].h, k, 0);
            ok(sent[9] + sent[17] == 0, "nothing is sent while it only stands there", t, sent[9] + sent[17]);
        }
        static const int quick[] = {0, 1, 0, 3, 0, 1, 3, 0, 2, 1, 0, 0, 2, 3, 2, 0};
        int most = 0;
        for (unsigned q = 0; q < sizeof quick / sizeof *quick; q++) { frame(S[i].w, S[i].h, quick[q], 0); const int d = apart(want[full][i][quick[q]]); if (d > most) most = d; }
        ok(most <= 1, "opened and closed quickly: every frame shows what is there now", at, most);
    }
    for (full = 0; full < 2; full++) for (int k = 1; k < 4; k++) {
        int most = 0;
        for (int r = 0; r < 2; r++) for (int i = 0; i < N; i++) { frame(S[i].w, S[i].h, k, 0); const int d = apart(want[full][i][k]); if (d > most) most = d; }
        ok(most <= 1, "the size changes while a window is open", full ? ", all of the screen" : "", most);
    }
    return bad;
}
