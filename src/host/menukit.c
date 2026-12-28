/* See menukit.h. */
#include "menukit.h"
#include <math.h>
#include <string.h>
#include "custom_assets.h"
#include "lookpic.h"
#include "settings_ui.h"
#include "../gfx/gl1.h"
#include "../runtime/font.h"

enum { SLOT_BOX = 9, SLOT_KEYS = 10, SHADOW = 44 };  /* gl1_overlay_rgba_keep's; how far a window's shadow goes */
static struct { ov_canvas *c; float k, ox, oy; } V;  /* the view of the page that is drawn now */
static struct { float k, ox, oy, x, y, w, h; int back; } L;    /* the page drawn last, on the screen */
static void mix(uint64_t *h, const void *p, size_t n) { for (size_t i = 0; i < n; i++) *h = (*h ^ ((const uint8_t *)p)[i]) * 1099511628211ull; }
static void view(ov_canvas *c, float k, float ox, float oy) { V.c = c; V.k = k; V.ox = ox; V.oy = oy; bp_view(c, k, ox, oy); }

static int g_waits;
int mk_waits(void) { return g_waits; }
void mk_window(float x, float y, float w, float h) {
    if (bp_sig) { const float f[4] = {x, y, w, h}; const int key = settings_ui_window_key(), gen = custom_art_gen(); mix(bp_sig, f, sizeof f); mix(bp_sig, &key, sizeof key); mix(bp_sig, &gen, sizeof gen); return; }
    settings_ui_window(V.c, V.k, V.ox, V.oy, x, y, w, h);
}
uint32_t mk_soft(void) {
    const int key = settings_ui_window_key(), c = key & 0x7fff;
    return !(key >> 16) && (c >> 10) * 3 + (c >> 5 & 31) * 6 + (c & 31) > 160 ? MK_WHITE : 0xfff2d9d0u;  /* (of 310; the classic blue: 106) */
}
void mk_bar(float x, float y, float w, float h) { bp_rect(x, y, w, h, 8, MK_WHITE, MK_WHITE, .2f); }
void mk_hand(float text_x, float mid_y, int dim) { (dim ? bp_hand_dim : bp_hand)(text_x - 12, mid_y, .8f); }
void mk_arrow(float x, float mid_y, float h, int d, uint32_t c) {
    if (bp_arrow_art(x, mid_y, h, d < 0 ? 'l' : 'r', c)) return;
    if (bp_sig) { const float f[4] = {x, mid_y, h, (float)d}; mix(bp_sig, f, sizeof f); mix(bp_sig, &c, sizeof c); return; }
    const int n = (int)(h * V.k);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / (float)n, w = (t < .5f ? t : 1 - t) * h;
        bp_rect(d < 0 ? x + h / 4 - w : x - h / 4, mid_y - h / 2 + (float)i / V.k, w, 1 / V.k, 0, c, c, 1);
    }
}
float mk_fit(const char *s, float z, float least, float room) { while (z > least && bp_text_width(s, z) > room) z -= 1; return z; }
int mk_picture(float x, float y, float w, float h, int kind, int src, const char *id) {
    static const uint32_t EDGE = 0xfffff2eeu, WAIT = 0xff602016u;
    const lookpic_t p = lookpic_get(kind, src, id, (int)lroundf(w * V.k), (int)lroundf(h * V.k));
    bp_rect(x - 3, y - 3, w + 6, h + 6, 2, EDGE, EDGE, 1);
    g_waits += p.wait != 0;  /* (also while the one before it is still shown) */
    if (!p.px) { bp_rect(x, y, w, h, 0, WAIT, WAIT, 1); return p.wait ? 1 : 2; }
    const ov_canvas im = {(uint8_t *)(uintptr_t)p.px, p.w, p.h, 0};
    bp_image(x, y, w, h, &im, p.gen);
    return 0;
}
int mk_point(float wx, float wy, float *x, float *y) {
    if (L.k <= 0) return 0;
    *x = (wx - L.ox) / L.k; *y = (wy - L.oy) / L.k;
    return *x >= L.x && *y >= L.y && *x < L.x + L.w && *y < L.y + L.h;
}
enum { BACK_W = 170, BACK_H = 54, BACK_X = 42, BACK_Y = 30 };  /* its size; how far from the window's right and lower side */
int mk_back_at(float wx, float wy) {
    float x, y;
    return mk_point(wx, wy, &x, &y) && L.back && x >= L.x + L.w - BACK_X - BACK_W && x < L.x + L.w - BACK_X && y >= L.y + L.h - BACK_Y - BACK_H && y < L.y + L.h - BACK_Y;
}
static void back_draw(void) {
    const float x = L.x + L.w - BACK_X - BACK_W, y = L.y + L.h - BACK_Y - BACK_H;
    mk_bar(x, y, BACK_W, BACK_H);
    bp_text_box(x, y, BACK_W, BACK_H, "Back", MK_BUTTON, MK_WHITE);
}
static void inside(const mk_page_t *p) {
    p->draw(p->user);
    if (p->back) back_draw();
}
void mk_canvas_back(void) { L.back = 1; back_draw(); }
void mk_canvas(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h) {
    L.k = k; L.ox = ox; L.oy = oy; L.x = x; L.y = y; L.w = w; L.h = h; L.back = 0;
    g_waits = 0;
    view(c, k, ox, oy);
    mk_window(x, y, w, h);
}
void mk_page(const mk_page_t *p, int win_w, int win_h) {
    static ov_canvas box, keys, back;  /* back: the empty window, kept: it is most of the work */
    static uint64_t shown, shown_back;
    const float k = fminf((float)win_w / 1920, (float)win_h / 1080), ox = ((float)win_w - 1920 * k) / 2, oy = ((float)win_h - 1080 * k) / 2;
    const float x = p->w > 0 ? p->x : MK_WIN_X, y = p->w > 0 ? p->y : MK_WIN_Y, w = p->w > 0 ? p->w : MK_WIN_W, h = p->w > 0 ? p->h : MK_WIN_H;
    /* the part of the screen that is drawn: whole pixels */
    int x0 = (int)floorf(ox + (x - SHADOW) * k), y0 = (int)floorf(oy + (y - SHADOW) * k), x1 = (int)ceilf(ox + (x + w + SHADOW) * k), y1 = (int)ceilf(oy + (y + h + SHADOW) * k);
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > win_w ? win_w : x1; y1 = y1 > win_h ? win_h : y1;
    if (x1 <= x0 || y1 <= y0) return;
    const float vx = ox - (float)x0, vy = oy - (float)y0;
    const int in[] = {win_w, win_h, x0, y0, x1, y1, font_gen, font_menu};
    uint64_t sig = 14695981039346656037ull, sb;
    L.k = k; L.ox = ox; L.oy = oy; L.x = x; L.y = y; L.w = w; L.h = h; L.back = p->back;
    mix(&sig, in, sizeof in);
    bp_sig = &sig;
    view(&box, k, vx, vy);
    if (!p->bare) mk_window(x, y, w, h);
    sb = sig;
    inside(p);
    bp_keys(&keys, k, p->style, p->btn, p->label, p->nkey);
    bp_sig = NULL;
    const int anew = sig != shown || !box.px || !keys.px;
    if (anew) {
        const int bw = x1 - x0, bh = y1 - y0;
        if (sb != shown_back || !back.px) {
            ov_begin(&back, bw, bh, 0);
            view(&back, k, vx, vy);
            if (!p->bare) mk_window(x, y, w, h);
            shown_back = sb;
        }
        ov_begin(&box, bw, bh, 0);
        memcpy(box.px, back.px, (size_t)bw * (size_t)bh * 4);
        view(&box, k, vx, vy);
        inside(p);
        ov_begin(&keys, win_w, (int)(54 * k + .5f), 0);
        bp_keys(&keys, k, p->style, p->btn, p->label, p->nkey);
        shown = sig;
    }
    gl1_overlay_rgba_keep(keys.px, keys.w, keys.h, 0, win_h - keys.h, SLOT_KEYS, anew);
    gl1_overlay_rgba_keep(box.px, box.w, box.h, x0, y0, SLOT_BOX, anew);
    lookpic_step();
}
