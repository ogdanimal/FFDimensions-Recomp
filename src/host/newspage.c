/* See newspage.h. The window and what stands still: menukit.h, drawn in parts. The text: each row (newstext.h) is drawn once, sent to the graphics card (gl1.h, layers)
 * and only placed anew when the text moves, so a step costs one new row and it glides at any size of the screen. */
#include "newspage.h"
#include "newstext.h"
#include "menukit.h"
#include "ffd_news.h"  /* FFD_NEWS: made by tools/pack/news.cmake */
#include "../gfx/gl1.h"
#include "../runtime/font.h"
#include "../runtime/runtime.h"  /* PB_* */
#include <SDL3/SDL_timer.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { X = 180, W = 1560, TOP = 58, TITLE_Y = 66, RULE_Y = 120, TEXT_Y = 138, PAD = 74, INDENT = 40, ROW = 53, FOOT = 26, BACK_ROOM = 96, BAR_W = 12, TEXT_Z = 36, HEAD_Z = 31, FAST = 60, KEPT = 20 };
_Static_assert(GL1_LAYER_NEWS + KEPT < GL1_LAYERS, "gl1.h: more layers");
#define HEAD_C 0xffffc882u  /* the settings' group names (settings_menu.inc V2_GROUP) */
static struct {
    char title[80], text[NT_BYTES + 1];
    nt_row_t row[NT_ROWS];
    int n, shown;             /* rows; how many have room at once */
    float pos, want;          /* the row at the top, in rows; where it glides to */
    int has[KEPT];            /* the row each layer holds, -1 = none */
    int handle;               /* the layer after them holds the bar's handle, so high; 0 = none */
    int made, w, h, gen, menu; /* what the rows were made for */
    uint64_t ms;
} N;
static struct { int on, moved, back, bar; float at, x0, y0, y, speed; uint64_t ms; } T;  /* a press; speed: rows a second, also after it */

const char *news_own(void) { return FFD_NEWS; }
static int last(void) { return N.n > N.shown ? N.n - N.shown : 0; }
static float within(float r) { return r < 0 ? 0 : r > (float)last() ? (float)last() : r; }
static void go(float r) { N.want = within(r); }                    /* glides there */
static void to(float r) { N.pos = N.want = within(r); }            /* is there: a finger holds it */
static void forget(void) { N.handle = 0; for (int i = 0; i < KEPT; i++) N.has[i] = -1; }
void news_open(const char *version, const char *text) {
    memset(&T, 0, sizeof T);
    snprintf(N.title, sizeof N.title, "What's new in version %s", version);
    snprintf(N.text, sizeof N.text, "%s", text);
    N.pos = N.want = 0; N.n = N.made = 0; N.shown = 1; N.ms = SDL_GetTicks();
    forget();
}
void news_close(void) {
    memset(&T, 0, sizeof T);
    for (int i = 0; i < KEPT; i++) if (N.has[i] >= 0) gl1_overlay_layer_put(GL1_LAYER_NEWS + i, (const uint8_t[4]){0}, 1, 1);  /* (the memory on the graphics card) */
    if (N.handle) gl1_overlay_layer_put(GL1_LAYER_NEWS + KEPT, (const uint8_t[4]){0}, 1, 1);
    N.n = N.made = 0;
    forget();
}
void news_wheel(int d) { T.speed = 0; go(roundf(N.want) + (float)d); }
int news_press(int pb) {
    const float at = roundf(N.want), page = (float)(N.shown > 2 ? N.shown - 1 : 1);  /* (a page: the last row stays as the first) */
    T.speed = 0;
    switch (pb) {
    case PB_UP: go(at - 1); return 0;
    case PB_DOWN: go(at + 1); return 0;
    case PB_L: case PB_LEFT: go(at - page); return 0;
    case PB_R: case PB_RIGHT: go(at + page); return 0;
    case PB_A: case PB_B: case PB_X: case PB_START: return 1;
    }
    return 0;
}
static float width(void *user, const char *s, int len, int kind) {
    static char t[NT_BYTES + 1];
    (void)user;
    snprintf(t, sizeof t, "%.*s", len, s);
    return bp_text_width(t, kind == NT_HEAD ? HEAD_Z : TEXT_Z);
}
static float bar_h(void) { return (float)(N.shown * ROW) - 16; }
static float bar_part(void) { return fmaxf(bar_h() * (float)N.shown / (float)(N.n > 0 ? N.n : 1), 60); }
static void inside(void *user) {  /* all but the text and the bar's handle: what stands still */
    (void)user;
    bp_text(X + W / 2.f, TOP + TITLE_Y + 14, N.title, mk_fit(N.title, MK_TITLE, 28, W - 160), MK_WHITE, 1);
    bp_rule(X + 80, TOP + RULE_Y, W - 160);
    if (last()) {
        const float x = X + W - 40 - BAR_W, y = TOP + TEXT_Y + 8;
        bp_rect(x, y, BAR_W, bar_h(), BAR_W / 2.f, 0x60201008u, 0x60201008u, 1);
    }
}
static void row_make(int i, float k, int w, int h) {  /* row i on its layer */
    static ov_canvas c;
    static char t[NT_BYTES + 1];
    const nt_row_t *r = &N.row[i];
    ov_begin(&c, w, h, 0);
    bp_view(&c, k, 0, 0);
    snprintf(t, sizeof t, "%.*s", r->len, N.text + r->at);
    if (r->kind == NT_POINT && r->first) bp_dot(PAD + 10, ROW / 2.f - 5, 10);
    if (r->kind == NT_SUB && r->first) bp_dot(PAD + INDENT + 11, ROW / 2.f - 4, 7);
    bp_text_line((float)(PAD + (r->kind == NT_SUB ? 2 * INDENT : r->kind == NT_POINT ? INDENT : 0)), 0, ROW, t, r->kind == NT_HEAD ? HEAD_Z : TEXT_Z, r->kind == NT_HEAD && mk_soft() != MK_WHITE ? HEAD_C : MK_WHITE);
    gl1_overlay_layer_put(GL1_LAYER_NEWS + i % KEPT, c.px, w, h);
    N.has[i % KEPT] = i;
}
static void text_draw(float k, float ox, float oy) {
    const int w = (int)((W - 60 - BAR_W) * k), h = (int)(ROW * k + 1), x = (int)(ox + X * k + .5f);
    const float top = oy + (TOP + TEXT_Y) * k, bottom = top + (float)(N.shown * ROW) * k;
    const uint64_t until = SDL_GetTicksNS() + 3000000;  /* the first picture of a page takes its rows over some frames, a step has one new row */
    for (int i = (int)N.pos, made = 0; i < N.n && (float)i < N.pos + (float)N.shown; i++) {
        if (N.row[i].kind == NT_GAP) continue;
        if (N.has[i % KEPT] != i) { if (made && SDL_GetTicksNS() > until) continue; row_make(i, k, w, h); made = 1; }
        float y = roundf(top + ((float)i - N.pos) * ROW * k), v0 = 0, v1 = 1, e = y + (float)h;
        if (y < top) { v0 = (top - y) / (float)h; y = top; }
        if (e > bottom) { v1 = 1 - (e - bottom) / (float)h; e = bottom; }
        if (v1 > v0 && e > y) gl1_overlay_layer_draw(GL1_LAYER_NEWS + i % KEPT, (float)x, y, (float)w, e - y, 0, v0, 1, v1, 1);
    }
}
static void handle_draw(float k, float ox, float oy) {
    if (!last()) return;
    const float part = bar_part();
    const int w = (int)ceilf(BAR_W * k), h = (int)(part * k + .5f);
    if (N.handle != h) {
        static ov_canvas c;
        ov_begin(&c, w, h, 0);
        bp_view(&c, k, 0, 0);
        bp_rect(0, 0, BAR_W, part, BAR_W / 2.f, 0xffe0d0c8u, 0xffe0d0c8u, 1);
        gl1_overlay_layer_put(GL1_LAYER_NEWS + KEPT, c.px, w, h);
        N.handle = h;
    }
    gl1_overlay_layer_draw(GL1_LAYER_NEWS + KEPT, roundf(ox + (X + W - 40 - BAR_W) * k), roundf(oy + (TOP + TEXT_Y + 8 + (bar_h() - part) * N.pos / (float)last()) * k), (float)w, (float)h, 0, 0, 1, 1, 1);
}
static void move(void) {  /* it glides to where a press sent it, and runs on after a finger, slower and slower (as the bestiary's list) */
    const uint64_t now = SDL_GetTicks();
    const float dt = fminf((float)(now - N.ms) / 1000, .1f);
    N.ms = now;
    if (T.on) return;
    if (T.speed != 0) {
        const float r = N.pos + T.speed * dt;
        to(r);
        T.speed *= expf(-2.2f * dt);
        if (N.pos != r || fabsf(T.speed) < 1.5f) { T.speed = 0; go(roundf(N.pos)); }
    } else if (N.pos != N.want) {
        N.pos += (N.want - N.pos) * (1 - expf(-20 * dt));
        if (fabsf(N.want - N.pos) < .02f) N.pos = N.want;
    }
}
void news_draw(int w, int h, int touch, int style) {
    const float k = fminf((float)w / 1920, (float)h / 1080), high = touch ? 948 : 900;  /* (the touch look has no key line, but "Back" in the window) */
    static ov_canvas none;  /* (measuring needs a view, not a picture) */
    N.shown = (int)((high - TEXT_Y - (touch ? BACK_ROOM : FOOT)) / ROW);
    if (!N.made || N.w != w || N.h != h || N.gen != font_gen || N.menu != font_menu) {
        const int at = (int)N.want < N.n ? N.row[(int)N.want].at : 0;
        int i = 0;
        bp_view(&none, k, 0, 0);
        N.n = nt_rows(N.text, W - 2 * PAD - 30, INDENT, width, NULL, N.row, NT_ROWS);
        while (i + 1 < N.n && N.row[i + 1].at <= at) i++;  /* the same words stay at the top */
        to((float)i);
        forget();
        N.made = 1; N.w = w; N.h = h; N.gen = font_gen; N.menu = font_menu;
    }
    N.want = within(N.want); N.pos = within(N.pos);
    move();
    int btn[2], n = 0;
    const char *label[2];
    if (last()) { btn[n] = OVG_DPAD_UD; label[n++] = "Scroll"; }
    btn[n] = OVG_B; label[n++] = "Back";
    const mk_page_t p = {.x = X, .y = TOP, .w = W, .h = high, .back = touch, .draw = inside, .nkey = touch ? 0 : n, .btn = btn, .label = label, .style = style};
    mk_page(&p, w, h);
    text_draw(k, ((float)w - 1920 * k) / 2, ((float)h - 1080 * k) / 2);
    handle_draw(k, ((float)w - 1920 * k) / 2, ((float)h - 1080 * k) / 2);
}
int news_touch(int action, float wx, float wy) {
    float x, y;
    const int in = mk_point(wx, wy, &x, &y), back = mk_back_at(wx, wy);
    const uint64_t now = SDL_GetTicks();
    if (action == 0) {
        const int ran = fabsf(T.speed) > 4;  /* a finger on a text that runs stops it, no more */
        T.on = 1; T.moved = ran; T.back = back || !in; T.at = N.pos; T.x0 = x; T.y0 = T.y = y; T.speed = 0; T.ms = now; to(N.pos);
        T.bar = last() && x > X + W - 90 && x < X + W && y >= TOP + TEXT_Y && y < TOP + TEXT_Y + bar_h();
        return 0;
    }
    if (!T.on) return 0;
    if (fabsf(x - T.x0) > 18 || fabsf(y - T.y0) > 18) T.moved = 1;
    if (action == 1) {
        if (T.bar) to((y - (float)(TOP + TEXT_Y + 8) - bar_part() / 2) / fmaxf(bar_h() - bar_part(), 1) * (float)last());
        else if (T.moved && !T.back) {
            to(T.at - (y - T.y0) / ROW);
            if (now > T.ms) {
                const float v = -(y - T.y) / ROW * 1000 / (float)(now - T.ms), part = fminf((float)(now - T.ms) / 60, 1);
                T.speed = fmaxf(-FAST, fminf(T.speed + (v - T.speed) * part, FAST));
                T.ms = now; T.y = y;
            }
        }
        return 0;
    }
    T.on = 0;
    if (now - T.ms > 90 || T.bar || T.back || action != 2) T.speed = 0;  /* it stood still before it was lifted */
    T.ms = now;
    if (T.speed == 0) go(roundf(N.pos));  /* (whole rows at rest) */
    return action == 2 && !T.moved && T.back && (back || !in);  /* "Back", or the space outside the window */
}
void news_log(char *o, int n) { snprintf(o, (size_t)n, "what's new: row %d of %d, %d shown", (int)N.want + 1, N.n, N.shown); }
