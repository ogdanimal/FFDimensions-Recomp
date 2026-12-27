/* Shared widescreen axes (both engines: enhance.c and v113/enhance113.c), docs/ORDER-B-PLAN.md.
 *
 * The game draws a 640x384 box. A window wider than 5:3 gets a logical width W = 384 x aspect (x axis, order A); a window
 * narrower than 5:3 (4:3, 3:2, 16:10) gets a logical height H = 640 / aspect (y axis, order B). Virtual 0..640 x 0..384 stays
 * where it is; the margins are dx = ceil((W - 640) / 2) each side, dy = ceil((H - 384) / 2) top and bottom. A window is either
 * wider or narrower than 5:3, so at most one of dx, dy is non-zero. Widescreen off, or exactly 5:3: both 0 (today's path). */
#ifndef FFD_WSAXIS_H
#define FFD_WSAXIS_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WS_MAX 1536   /* 4:1 */
#define WS_MAX_H 768  /* 5:6 (a portrait window gets letterbox bars beyond it) */

typedef struct {
    int w;     /* logical width when wider than 5:3 (even, rounded up: the field view width), else 0 */
    float fx;  /* exact 384 x aspect, clamped at WS_MAX, when wider; else 0 */
    float fy;  /* exact 640 / aspect, clamped at WS_MAX_H, when narrower; else 0 */
} ws_axes_t;

/* the even integer at or above f (f within 0.01 of an even integer counts as that one) */
static inline int ws_even_up(float f) { return ((int)ceilf(f - 0.01f) + 1) & ~1; }

/* pixel-perfect scaling (docs/PIXEL-PERFECT-PLAN.md): scaling=pixel (g_ws_pixel_on, gl1_set_pixel) = whole scale k = floor(min(W / 640, H / 384)),
 * the canvas is window / k in BOTH axes (dx and dy at once); 0 = off, also below k = 2 (owner 12-11: fit there). gl1 sizes the box 640k x 384k.
 * Test-only override: FFD_CANVAS=pixel or pixel@N (from frame N: the test tools' title / Resume taps stay in the fit layout). */
#ifdef __cplusplus
extern "C" int g_hook_frame, g_ws_pixel_on, g_ws_hint_inset, g_ws_side_inset;
#else
extern int g_hook_frame, g_ws_pixel_on, g_ws_hint_inset, g_ws_side_inset;
#endif
/* the whole scale with pixel scaling on (on = the Picture size setting; the settings Preview passes the chosen value) */
static inline int ws_pixel_k_for(int on, int dw, int dh) {
    if (!on || dw <= 0 || dh <= 0) return 0;
    int k = dw / 640 < dh / 384 ? dw / 640 : dh / 384;
    return k >= 2 ? k : 0;
}
static inline int ws_pixel_k(int dw, int dh) {
    static int env = -1, from;
    if (env < 0) { const char *e = getenv("FFD_CANVAS"); env = e && !strncmp(e, "pixel", 5); from = env && e[5] == '@' ? atoi(e + 6) : 0; }
    return ws_pixel_k_for(g_ws_pixel_on || (env && g_hook_frame >= from), dw, dh);
}

/* the picture box in window pixels: the whole-scale box with pixel scaling, else the game's fit box (min(W / 640, H / 384), centred).
 * Every host-side window <-> game mapping uses this (touch, padui, prompt bar, two-finger hold) */
static inline float ws_box(int dw, int dh, float *ox, float *oy) {
    int k = ws_pixel_k(dw, dh);
    float s = k ? (float)k : fminf((float)dw / 640.0f, (float)dh / 384.0f);
    if (ox) *ox = ((float)dw - 640.0f * s) * 0.5f;
    if (oy) *oy = ((float)dh - 384.0f * s) * 0.5f;
    return s;
}

/* owner 12-14 ("drop" the prompt bar's black band): the controller look's hints are one small line at the bottom right, straight over the
 * picture (host/promptbar.c). ws_hint_h = its height, g_ws_hint_inset = the window's bottom inset it stays above (the host sets it: the safe
 * area; v0.1.5: no Android minimum, BACKLOG #13), ws_hint_need = inset + line + margin from the window bottom. */
static inline int ws_hint_h(int dh) {
    int h = dh * 4 / 100;
    return h < 22 ? 22 : h;
}
static inline int ws_hint_need(int dh) {
    int inset = g_ws_hint_inset;  /* (each engine library has its own copy; both hosts set theirs) */
    return inset + ws_hint_h(dh) + dh / 100 + 2;
}
/* the room a menu page keeps free at the window bottom: none when the hint line fits in the page's own empty 48 units (centred: 24 below),
 * else what makes the space below the page = ws_hint_need */
/* BACKLOG #9 (owner 12-13): in the controller look a menu page (menu, shop, config, save / load, ...) draws in virtual y 0..336 of the
 * 640x384 box (336..384 is the touch look's button row, empty there) while the prompt bar covers the window bottom. The box moves down by
 * (48 s - bar) / 2 window pixels so the 336 rows sit centred between the window top and the bar, on every shape (padui_menu_page; gl1
 * moves the box and the game's scissors, touchq moves touches back, the FillRect edge rule covers the strip above). Never above the window. */
static inline int ws_menu_off_px(int dw, int dh) {
    if (dw <= 0 || dh <= 0) return 0;
    float oy, s = ws_box(dw, dh, NULL, &oy);
    float need = (float)ws_hint_need(dh);
    /* owner 12-14 (#16, "evened out"): the page centred between the window top and the hint text (4.5 units into its room), equal
     * gaps above and below it (16:9: 17 / 17 units; 3818 pixel: 28 / 28). Was (48 s - B) / 2 (B = the hint line's extra room): 25 above, 10 to the hint at 16:9 */
    int off = (int)lroundf(((float)dh - (need - 4.5f * s) - 336.0f * s) * 0.5f - oy);
    if (off < -(int)oy) off = -(int)oy;
    return off;
}

/* a window point in the pixel box -> the same game point in the game's own fit box (the game maps touches through its fit box, so the
 * hosts hand it this; all in-game hit tests then follow the dx / dy anchors as in fit). No change without pixel scaling. */
static inline void ws_touch_to_fit(int dw, int dh, float *x, float *y) {
    int k = ws_pixel_k(dw, dh);
    if (!k) return;
    float fs = fminf((float)dw / 640.0f, (float)dh / 384.0f), fox = ((float)dw - 640.0f * fs) * 0.5f, foy = ((float)dh - 384.0f * fs) * 0.5f;
    float pox = ((float)dw - 640.0f * k) * 0.5f, poy = ((float)dh - 384.0f * k) * 0.5f;
    *x = fox + (*x - pox) * fs / (float)k;
    *y = foy + (*y - poy) * fs / (float)k;
}

/* aspect setting: 0 off, -1 the window's shape, else width / height (a window narrower than the setting uses its own shape) */
static inline ws_axes_t ws_axes_k(float aspect, int dw, int dh, int pk) {  /* pk = ws_pixel_k (the Preview: ws_pixel_k_for) */
    ws_axes_t r = {0, 0, 0};
    if (pk) {  /* pixel scaling: both axes, whatever the widescreen setting */
        float cw = (float)dw / pk, ch = (float)dh / pk;
        if (cw > 640.5f) { r.w = ws_even_up(cw); r.fx = cw; }
        if (ch > 384.5f) r.fy = ch;
        return r;
    }
    if (aspect == 0 || dw <= 0 || dh <= 0) return r;
    float win = (float)dw / dh, a = aspect < 0 ? win : (aspect < win ? aspect : win);
    int w = (int)(384.0f * a + 0.01f) & ~1;
    if (w > 640) {
        w = ws_even_up(384.0f * a);  /* the field view must cover the window: up, not down (682.67 -> 684, 12-11 W) */
        r.w = w > WS_MAX ? WS_MAX : w;
        r.fx = 384.0f * a;
        if (r.fx > WS_MAX) r.fx = WS_MAX;
        return r;
    }
    if (w < 640) {  /* the even-rounded width says narrower than 5:3 (exactly 5:3 = 640: neither axis) */
        r.fy = 640.0f / win;
        if (r.fy > WS_MAX_H) r.fy = WS_MAX_H;
        if (r.fy <= 384.0f) r.fy = 0;
    }
    return r;
}
static inline ws_axes_t ws_axes(float aspect, int dw, int dh) { return ws_axes_k(aspect, dw, dh, ws_pixel_k(dw, dh)); }

/* the field view height for fy (even, as the width, rounded UP so the wide pass covers the window: 426.67 -> 428; rounded down it
 * was 2.25 px short at 1440x960 and left the bottom row black, 12-11 W): 0 when not taller than 384 */
static inline int ws_view_h(float fy) { return fy > 384.0f ? ws_even_up(fy) : 0; }

static inline int ws_margin(float f, float base) { return f > base ? (int)ceilf((f - base) * 0.5f) : 0; }
/* F1 Large's box (owner 12-18, "add a margin"): the game's fit box scaled by f <= 1 about the window centre, so the battle UI (640 + 2 dxu by
 * 384 + 2 dyu units) keeps m units free on every side; ws_large_to_fit takes a window point on that box back to the fit box the game maps */
static inline float ws_large_f(int dw, int dh, int dxu, int dyu, int m) {
    if (dw <= 0 || dh <= 0) return 1.0f;
    float fs = fminf((float)dw / 640.0f, (float)dh / 384.0f), s = fminf((float)dw / (640.0f + 2.0f * (dxu + m)), (float)dh / (384.0f + 2.0f * (dyu + m)));
    return s < fs ? s / fs : 1.0f;
}
static inline void ws_large_to_fit(int dw, int dh, float f, float *x, float *y) {
    if (f <= 0.0f || f == 1.0f) return;
    *x = (float)dw * 0.5f + (*x - (float)dw * 0.5f) / f;
    *y = (float)dh * 0.5f + (*y - (float)dh * 0.5f) / f;
}
/* Fit's order-B margin above / below the 384 box at this window shape (ws_axes without pixel scaling): F1 "Battle window size: Large" lays
 * the battle UI out as Fit does (owner 12-18) */
static inline int ws_fit_dy(int dw, int dh) {
    if (dw <= 0 || dh <= 0) return 0;
    float win = (float)dw / dh;
    if (((int)(384.0f * win + 0.01f) & ~1) >= 640) return 0;
    float fy = 640.0f / win;
    return ws_margin(fy > WS_MAX_H ? WS_MAX_H : fy, 384.0f);
}
/* the UI margin (anchored windows, panes, buttons) each side of the 640 box: the one Fit has at this window shape, i.e. the canvas aspect
 * at a height of 384, at most 16:9 (owner 12-11). Owner 12-18: Pixel-perfect's larger canvas (fx x fy, both above 640 x 384) keeps Fit's
 * layout, centred, instead of spreading the battle windows over the whole width. dx = the canvas margin (never more than it). */
extern int g_dlg_full, g_dlg_lower, g_dlg_large;  /* host settings.c: F1 Dialog windows Full / Lower / Large (owner 12-18) */
extern int g_bui_full, g_bui_lower, g_bui_large;  /* host settings.c: F1 Battle windows Full / position Lower / size Large (owner 12-18) */
/* the UI margin of v0.6.1 (owner 12-11): a centred 16:9 box of the canvas height (fy, 384 + 2 dy) */
static inline int ws_ui_margin_canvas(int dx, float fy) {
    int m = ws_margin((fy > 0.0f ? fy : 384.0f) * 16.0f / 9.0f, 640.0f);
    return dx < m ? dx : m;
}
static inline int ws_ui_margin(int dx, float fx, float fy) {
    if (dx <= 0 || fy <= 0.0f) return 0;
    float a = fx / fy, cap = 16.0f / 9.0f;
    int m = ws_margin(384.0f * (a < cap ? a : cap), 640.0f);
    return dx < m ? dx : m;
}

/* W 12-20 (B FULLWIDTH-FIT-B.md): the battle / message windows' margin each side of the 640 box. Full = the whole canvas margin dxc, at
 * any Picture size (up to 16:9 the same as Compact: Fit already reaches the edges there), less the side safe-area inset (a notch, inset_u
 * units) but never under Compact; Compact, or Large in use (with pixel scaling), = the 16:9 margin of Fit's layout (ws_ui_margin) */
static inline int ws_win_dx(int full, int large_px, int dxc, float fx, float fy, int inset_u) {
    int c = ws_ui_margin(dxc, fx, fy), f = dxc - inset_u;
    return !full || large_px || f < c ? c : f;
}
static inline int ws_side_inset_u(int dw, int dh, int pk) {  /* g_ws_side_inset in units of the box scale */
    float s = pk > 0 ? (float)pk : fminf((float)dw / 640.0f, (float)dh / 384.0f);
    return s > 0.0f && g_ws_side_inset > 0 ? (int)ceilf((float)g_ws_side_inset / s) : 0;
}
/* W 12-20 (B WINPREVIEW-B.md): the F1 battle / dialog window geometry as pure functions of the window size and the settings. The hooks
 * (enhance.c, enhance113.c, ctrlui_hooks.c) and the settings Preview (host settings_menu.inc) all use these: no second copy.
 * Large is in use only where its box is larger than the whole scale k (f = ws_large_f's factor) */
static inline int ws_large_beats(int dw, int dh, int k, float f) {
    return k > 0 && fminf((float)dw / 640.0f, (float)dh / 384.0f) * f > (float)k + 0.01f;
}
/* Large in use: set, with pixel scaling, and its box (Fit's layout, the Compact margin, m units free) larger than the whole scale. Computed
 * from the Compact margin, so the margin functions can ask it without asking themselves */
static inline int ws_large_in_use(int large, int dw, int dh, int pk, int dxc, float fx, float fy, int m) {
    return large && ws_large_beats(dw, dh, pk, ws_large_f(dw, dh, ws_ui_margin(dxc, fx, fy), ws_fit_dy(dw, dh), m));
}
/* Lower: the message window's shift down (game units) so its bottom (bottom, units) sits 6 units above the screen's bottom edge; lf = the
 * Large factor in use (0 = not Large). Never up (owner 12-23, "raises it": it was up to 45 px higher at 1280x720): 0 where the standard
 * window is that low already. The controller look's hint line is not counted (it was, M 12-18): a plain message has none, only a question
 * (Yes / No), and there the line is drawn at the right end over the window, as with Standard at Fit */
static inline int ws_fm_lower_by(int dw, int dh, int k, float lf, int bottom) {
    if (dw <= 0 || dh <= 0) return 0;
    float fs = fminf((float)dw / 640.0f, (float)dh / 384.0f), sc = k > 0 ? (float)k : fs;
    if (lf > 0.0f) sc = fs * lf;
    float top = (float)dh * 0.5f - 192.0f * sc, target = (float)dh - 6.0f * sc;
    int by = (int)floorf((target - top) / sc - (float)bottom);
    return by > 0 ? by : 0;
}
/* the message window's right and bottom edge in window pixels (dx its margin beside the 640 box, bottom in units with Lower), and one unit:
 * the hint line of a question goes inside its corner where it would cross the frame (host/promptbar.c) */
static inline float ws_fm_edges(int dw, int dh, int k, float lf, int dx, int bottom, float *right, float *low) {
    float fs = fminf((float)dw / 640.0f, (float)dh / 384.0f), sc = lf > 0.0f ? fs * lf : k > 0 ? (float)k : fs;
    *right = (float)dw * 0.5f + (320.0f + (float)dx) * sc;
    *low = (float)dh * 0.5f + ((float)bottom - 192.0f) * sc;
    return sc;
}
/* the controller look's battle band (owner 12-13 night, FF6 Pixel Remaster layout): [command][enemy][party] across the canvas less
 * WS_BAND_IN each side (owner 12-23 "fix the window spacing": it was 624 + 2 dx from -dx + 4, so 4 units free on the left, 12 on the right),
 * the command slot WS_BAND_CMD_W at the band's left, the party window 396 .. 440, the enemy window the rest */
enum { WS_BAND_CMD_W = 124, WS_BAND_ENEMY_W = 140, WS_BAND_IN = 4 };
static inline int ws_band_w(int dx) { return 640 + 2 * dx - 2 * WS_BAND_IN; }
static inline void ws_band_rects(int dx, int *el, int *ew, int *pl, int *pw) {
    int avail = ws_band_w(dx);
    *el = -dx + WS_BAND_IN + WS_BAND_CMD_W + 4;
    *pw = avail - WS_BAND_CMD_W - 4 - WS_BAND_ENEMY_W - 4;
    if (*pw < 396) *pw = 396;  /* 4:3: the columns need ~340 + gaps; the enemy window gets ~96 there */
    if (*pw > 440) *pw = 440;
    *ew = avail - WS_BAND_CMD_W - 4 - *pw - 4;
    *pl = *el + *ew + 4;
}

/* The FillRect edge rule on both axes. A rect touching an edge of the box (x <= 0, x + w >= 640, y <= 0, y + h >= 384) reaches the
 * margin beyond it. A 4-colour fill keeps its own rect and gets the cells of a 3x3 grid around it instead of a stretched gradient:
 * a side cell repeats the edge colours of the rect (a corner cell = the corner colour). col = TL, TR, BL, BR. The cells come out in
 * row order (top row, the rect's row, bottom row), left to right: with dy = 0 that is the order-A left strip then right strip.
 * Returns the number of cells written to out (at most 8). */
typedef struct { int x, y, w, h; uint32_t c[4]; } ws_cell_t;

static inline int ws_touch_l(int x) { return x <= 0; }
static inline int ws_touch_r(int x, int w) { return x + w >= 640; }
static inline int ws_touch_t(int y) { return y <= 0; }
static inline int ws_touch_b(int y, int h) { return y + h >= 384; }

/* does the rule touch this rect at all */
static inline int ws_fill_hit(int x, int y, int w, int h, int dx, int dy) {
    return (dx && (ws_touch_l(x) || ws_touch_r(x, w))) || (dy && (ws_touch_t(y) || ws_touch_b(y, h)));
}

/* plain fill: the rect grown in place */
static inline void ws_fill_grow(int *x, int *y, int *w, int *h, int dx, int dy) {
    int x0 = *x, y0 = *y, w0 = *w, h0 = *h;
    if (dx) {
        if (ws_touch_l(x0)) { *x = x0 - dx; *w += dx; }
        if (ws_touch_r(x0, w0)) *w += dx;
    }
    if (dy) {
        if (ws_touch_t(y0)) { *y = y0 - dy; *h += dy; }
        if (ws_touch_b(y0, h0)) *h += dy;
    }
}

static inline int ws_fill_cells(int x, int y, int w, int h, int dx, int dy, const uint32_t col[4], ws_cell_t out[8]) {
    int has_x[3] = {dx && ws_touch_l(x), 1, dx && ws_touch_r(x, w)};
    int has_y[3] = {dy && ws_touch_t(y), 1, dy && ws_touch_b(y, h)};
    int cx[3] = {x - dx, x, x + w}, cw[3] = {dx, w, dx};
    int cy[3] = {y - dy, y, y + h}, ch[3] = {dy, h, dy};
    /* which corner of the rect each cell's left / right / top / bottom edge takes its colour from (0 = L / T, 1 = R / B) */
    static const int lo[3] = {0, 0, 1}, hi[3] = {0, 1, 1};
    int n = 0;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            if ((i == 1 && j == 1) || !has_x[i] || !has_y[j]) continue;
            ws_cell_t *e = &out[n++];
            e->x = cx[i]; e->y = cy[j]; e->w = cw[i]; e->h = ch[j];
            e->c[0] = col[lo[j] * 2 + lo[i]];  /* TL */
            e->c[1] = col[lo[j] * 2 + hi[i]];  /* TR */
            e->c[2] = col[hi[j] * 2 + lo[i]];  /* BL */
            e->c[3] = col[hi[j] * 2 + hi[i]];  /* BR */
        }
    return n;
}

/* Battle background in the top / bottom margins (order B). Owner decision 12-11: zoom is the default; FFD_BTLBG_Y=off|mirror|bottom are
 * test switches:
 * off = margins stay as the game leaves them; mirror = a copy mirrored top-bottom above and below; zoom = the picture scaled about its
 * centre until it covers the margins (the sides are cropped); bottom = the mirrored copy below only, the top margin a gradient from the
 * picture's top-row mean colour (at the picture's edge) to 3/4 of it (at the screen top). Left / right copies (order A, dx) unchanged. */
enum { WS_BTLBG_OFF, WS_BTLBG_MIRROR, WS_BTLBG_ZOOM, WS_BTLBG_BOTTOM };
/* Pixel mode phase 2: the battle background pack picture (host pixbg, engine pixel_btlbg). 1x art, 1024 x 512: column c = i-mode column
 * c - PIXBG_CX; rows below PIXBG_MAIN: row r = i-mode row r - PIXBG_CY (the top row repeated above the picture, plain floor below i-mode row
 * PIXBG_SPLIT); the last PIXBG_STRIP rows = i-mode rows PIXBG_SPLIT .. 183 (the bottom edge). Screen (640 x 384 units) = 2 x i-mode + (12, -72). */
enum { PIXBG_W = 1024, PIXBG_H = 512, PIXBG_CX = 256, PIXBG_CY = 128, PIXBG_SPLIT = 144, PIXBG_STRIP = 40, PIXBG_MAIN = 440 };
static inline float pixbg_col(float x) { return (x - 12.0f) * 0.5f + PIXBG_CX; }
static inline float pixbg_row(float y) { return (y + 72.0f) * 0.5f + PIXBG_CY; }
/* 0.9.3: two further layouts of a Pixel-mode battle background (pixpack.c tells which, pixpack_bg_layout).
 * PIXBG_WHOLE: a painted picture in the same 1024 x 512 place (a set whose Set.txt says backgrounds=whole): no floor strip. The rows below the
 *   picture go on in the texture's main part (its maker mirrors the picture there), so the canvas is one piece of the texture whatever its
 *   height; on a taller canvas the piece starts at the picture's top edge. Rows 472.. hold a strip all the same: versions before 0.9.3 draw it, so with them such a picture is right at 16:9 and 16:10.
 * PIXBG_OWN: a picture of its own size at the texture's top left, one texel a unit: the player's own background in the shape of the game's
 *   (650 x 398, or half of it written at 2x). Before 0.9.3 it went through the i-mode layout: twice too big, a black band at the bottom.
 *   Drawn where the game draws its own picture, on even units (the figures' grid), with mirrored copies around it. */
enum { PIXBG_IMODE = 0, PIXBG_WHOLE = 1, PIXBG_OWN = 2 };
/* the bottom edge's top on screen: at or below bot - 2 x STRIP (its last rows may fall off the canvas), on a 16-row cell of the plain
 * floor (no cut tile at the joint) */
static inline float pixbg_strip_y(float bot) {
    float y0 = 2.0f * PIXBG_SPLIT - 72.0f, y = bot - 2.0f * PIXBG_STRIP;
    return y <= y0 ? y0 : y0 + 32.0f * (float)(int)((y - y0 + 31.0f) / 32.0f);
}
/* the quads of the Pixel-mode battle background: {x, y, w, h, u, v, uw, vh} in units and texels, for the game's DrawImage(Ex); sc = the intro
 * zoom about the screen centre, (shx, shy) = the shake. Returns the count (2 or 3). Both engines (enhance.c pixel_btlbg, enhance113.c hk_btlbg) */
static inline int pixbg_quads(float sc, float shx, float shy, int dx, int dy, float f[3][8]) {
    float top = (float)-dy, bot = 384.0f + (float)dy, left = (float)-dx, right = 640.0f + (float)dx, yb = pixbg_strip_y(bot);
    float q[3][4] = {  /* screen y0, y1, texture row at y0, rows per unit (0 = one row stretched) */
        {top, yb, pixbg_row(top), 0.5f},
        {yb, yb + 2.0f * PIXBG_STRIP, (float)(PIXBG_H - PIXBG_STRIP), 0.5f},
        {yb + 2.0f * PIXBG_STRIP, bot, (float)PIXBG_H - 0.75f, 0.0f},
    };
    int n = 0;
    for (int i = 0; i < 3; i++) {
        float y0 = q[i][0], y1 = q[i][1] < bot ? q[i][1] : bot;
        if (y1 <= y0) continue;
        float *o = f[n++];
        o[0] = 320.0f + (left - 320.0f) * sc + shx; o[1] = 192.0f + (y0 - 192.0f) * sc + shy;
        o[2] = (right - left) * sc; o[3] = (y1 - y0) * sc;
        o[4] = pixbg_col(left); o[5] = q[i][2]; o[6] = (right - left) * 0.5f; o[7] = q[i][3] > 0 ? (y1 - y0) * q[i][3] : 0.5f;
    }
    return n;
}
static inline int ws_btlbg_mode(void) {
    static int m = -1;
    if (m < 0) {
        const char *e = getenv("FFD_BTLBG_Y");
        m = !e ? WS_BTLBG_ZOOM : !strcmp(e, "off") ? WS_BTLBG_OFF : !strcmp(e, "mirror") ? WS_BTLBG_MIRROR : !strcmp(e, "zoom") ? WS_BTLBG_ZOOM : !strcmp(e, "bottom") ? WS_BTLBG_BOTTOM : WS_BTLBG_ZOOM;
    }
    return m;
}
typedef struct { float x, y, w, h; int flag, orig; } ws_quad_t;  /* flag: DrawImageEx 1 = mirrored left-right, 2 = top-bottom; orig = the game's own quad */
static inline int pixbg_quads_whole(float sc, float shx, float shy, int dx, int dy, float f[3][8]) {
    const float top = (float)-dy, bot = 384.0f + (float)dy, left = (float)-dx, right = 640.0f + (float)dx;
    /* a canvas taller than the game's (owner 12-25): the picture's top edge (y -8) sits at the canvas top and the extra height shows more floor
     * below, where the battle windows are; staying in place would put the picture's mirror image above it (upside-down mountains). As far as the
     * main part has rows for it: dy up to 88 */
    const int room = 2 * (PIXBG_MAIN - PIXBG_CY) - 72 - (384 + dy), want = dy - 8;
    const float up = (float)(want < 0 ? 0 : want < room ? want : room > 0 ? room : 0);
    const float end = 2.0f * (PIXBG_MAIN - PIXBG_CY) - 72.0f - up;  /* the main part's last row on screen: below it that row goes on */
    float q[2][4] = {{top, bot < end ? bot : end, pixbg_row(top + up), 0.5f}, {end, bot, (float)PIXBG_MAIN - 0.75f, 0.0f}};
    int n = 0;
    for (int i = 0; i < 2; i++) {
        float y0 = q[i][0], y1 = q[i][1];
        if (y1 <= y0) continue;
        float *o = f[n++];
        o[0] = 320.0f + (left - 320.0f) * sc + shx; o[1] = 192.0f + (y0 - 192.0f) * sc + shy;
        o[2] = (right - left) * sc; o[3] = (y1 - y0) * sc;
        o[4] = pixbg_col(left); o[5] = q[i][2]; o[6] = (right - left) * 0.5f; o[7] = q[i][3] > 0 ? (y1 - y0) * q[i][3] : 0.5f;
    }
    return n;
}
/* PIXBG_OWN: up to nine quads {x, y, w, h, u, v, uw, vh} and their DrawImageEx flags (1 = mirrored left-right, 2 = top-bottom) */
static inline int pixbg_quads_own(int iw, int ih, float sc, float shx, float shy, int dx, int dy, float f[9][8], int flag[9]) {
    int x0 = (640 - iw) / 2, y0 = (384 - ih) / 2, n = 0;
    if (x0 & 1) x0--;
    if (y0 & 1) y0--;
    if (-dy < y0) y0 = -dy - (dy & 1);  /* a taller canvas: the picture from the canvas top, as PIXBG_WHOLE */
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            const float qx = (float)(x0 + i * iw), qy = (float)(y0 + j * ih);
            if (qx + (float)iw <= (float)-dx || qx >= 640.0f + (float)dx || qy + (float)ih <= (float)-dy || qy >= 384.0f + (float)dy) continue;
            float *o = f[n];
            o[0] = 320.0f + (qx - 320.0f) * sc + shx; o[1] = 192.0f + (qy - 192.0f) * sc + shy; o[2] = (float)iw * sc; o[3] = (float)ih * sc;
            o[4] = 0; o[5] = 0; o[6] = (float)iw; o[7] = (float)ih;
            flag[n++] = (i ? 1 : 0) | (j ? 2 : 0);
        }
    return n;
}
/* The quads for a picture drawn at (x0, y0, W, H), in draw order; *gh > 0 = the bottom mode's gradient band (0, -dy .. -dy + *gh). */
static inline int ws_btlbg_quads(float x0, float y0, float W, float H, int dx, int dy, ws_quad_t q[3], float *gh) {
    int n = 0, mode = dy ? ws_btlbg_mode() : WS_BTLBG_OFF;
    *gh = 0;
    if (dx && dy && mode == WS_BTLBG_ZOOM) {  /* pixel scaling (both axes): zoomed to cover the height, mirrored copies beside it */
        float cx = x0 + W * 0.5f, cy = y0 + H * 0.5f, half = fmaxf(cy + dy, 384.0f + dy - cy), s = fmaxf(1.0f, 2.0f * half / H);
        float zw = W * s, zh = H * s, zx = cx - zw * 0.5f, zy = cy - zh * 0.5f;
        for (int side = -1; side <= 1; side++) q[n++] = (ws_quad_t){zx + side * zw, zy, zw, zh, side ? 1 : 0, !side};
        return n;
    }
    if (dx) {
        for (int side = -1; side <= 1; side++) q[n++] = (ws_quad_t){x0 + side * W, y0, W, H, side ? 1 : 0, !side};
        return n;
    }
    if (mode == WS_BTLBG_ZOOM) {
        float cx = x0 + W * 0.5f, cy = y0 + H * 0.5f, half = fmaxf(cy + dy, 384.0f + dy - cy), s = fmaxf(1.0f, 2.0f * half / H);
        q[n++] = (ws_quad_t){cx - W * s * 0.5f, cy - H * s * 0.5f, W * s, H * s, 0, 1};
        return n;
    }
    q[n++] = (ws_quad_t){x0, y0, W, H, 0, 1};
    if (mode == WS_BTLBG_MIRROR) q[n++] = (ws_quad_t){x0, y0 - H, W, H, 2, 0};
    if (mode == WS_BTLBG_MIRROR || mode == WS_BTLBG_BOTTOM) q[n++] = (ws_quad_t){x0, y0 + H, W, H, 2, 0};
    if (mode == WS_BTLBG_BOTTOM && y0 > -dy) *gh = y0 + dy;
    return n;
}
static inline uint32_t ws_dim(uint32_t rgba, int num, int den) {  /* 0xRRGGBBAA, rgb x num / den */
    uint32_t r = (rgba >> 24) * num / den, g = (rgba >> 16 & 0xff) * num / den, b = (rgba >> 8 & 0xff) * num / den;
    return r << 24 | g << 16 | b << 8 | (rgba & 0xff);
}

/* FieldClass::DrawFar (1.2.0 0x3c97dc, 1.1.3 0xb1660; ORCH 12-11): the far background (the airship's sky, other maps' panoramas, or the
 * plain FillRect without one) is drawn 640 x 384 game units from the view's top-left corner (-W/2, -H/2) in the field's centred ortho, so
 * a view wider (or taller) than that left the rest black. The body is drawn again as a grid of copies that fills W x H, mirrored on every
 * other column / row (as the battle background: the art continues at each seam). Copy i (0 = the game's own draw, skipped) gets
 * Translate(tx, ty) then Scale(sx, sy): x' = tx + sx * x. Returns the number of grid cells (1 = nothing to add: 5:3 untouched). */
static inline int ws_far_cells(float W, float H) {
    int cols = W > 640.5f ? (int)ceilf(W / 640.0f) : 1, rows = H > 384.5f ? (int)ceilf(H / 384.0f) : 1;
    return cols * rows;
}
static inline void ws_far_copy(float W, float H, int i, float *tx, float *ty, float *sx, float *sy) {
    int cols = W > 640.5f ? (int)ceilf(W / 640.0f) : 1, k = i % cols, j = i / cols;
    float a = -W * 0.5f, b = -H * 0.5f;
    *sx = (k & 1) ? -1.0f : 1.0f; *tx = (k & 1) ? 2.0f * a + 640.0f * (float)(k + 1) : 640.0f * (float)k;  /* odd: mirrored about its left edge */
    *sy = (j & 1) ? -1.0f : 1.0f; *ty = (j & 1) ? 2.0f * b + 384.0f * (float)(j + 1) : 384.0f * (float)j;
}

/* ORCH 12-13 (W: the card table, s7 map 350, showed a strip of its mirrored copy on the right only): the columns are centred on the view
 * instead of starting at its left edge. V = the view width in the body's units (W, or W / zoom scale under field zoom); the body (640 wide,
 * drawn by the game from x = -W/2) goes to the middle, mirrored copies on both sides (odd columns mirrored: the art continues at each seam).
 * Rows stay as ws_far_copy (from the top: the sky meets the 3D ground as before). Cell i: x' = tx + sx * x, y' = ty + sy * y; identity =
 * the game's own draw. */
static inline int ws_far_cols(float V) { return V > 640.5f ? 2 * (int)ceilf((V * 0.5f - 320.0f) / 640.0f) + 1 : 1; }
static inline int ws_far_rows(float H) { return H > 384.5f ? (int)ceilf(H / 384.0f) : 1; }
static inline void ws_far_cell(float V, float W, float H, int i, float *tx, float *ty, float *sx, float *sy) {
    int cols = ws_far_cols(V), k = i % cols - cols / 2, j = i / cols;
    float left = -W * 0.5f, b = -H * 0.5f;
    if (cols == 1) { *tx = 0; *sx = 1.0f; }
    else if (k & 1) { *sx = -1.0f; *tx = 2.0f * left + V * 0.5f + 320.0f + 640.0f * (float)k; }
    else { *sx = 1.0f; *tx = V * 0.5f - 320.0f + 640.0f * (float)k; }
    *sy = (j & 1) ? -1.0f : 1.0f; *ty = (j & 1) ? 2.0f * b + 384.0f * (float)(j + 1) : 384.0f * (float)j;
}

/* field zoom-out: the zoomed view size, z x v rounded up to an even number of units (as the canvas widths: an odd width puts the map grid
 * half a unit off, which showed as seams between tile rows at 1.25: 684 x 1.25 = 855) */
static inline float ws_zoom_view(int v, float z) { int n = (int)ceilf((float)v * z - 0.001f); return (float)(n + (n & 1)); }

/* field zoom-out (docs/FIELD-ZOOM.md): the tile batch capacity for a view of vw x vh units. One MtxPrimitive holds a (layer, sheet)'s tiles,
 * worst case every visible tile, 6 vertices each, over (vw / 32 + 3) x (vh / 32 + 3) tiles (docs/decomp/GFX-B43.md, NOTES "Tile batches");
 * never below base (the widescreen cap), rounded up to 256 vertices */
static inline int ws_field_prim_cap(float vw, float vh, int base) {
    int need = 6 * ((int)ceilf(vw / 32.0f) + 3) * ((int)ceilf(vh / 32.0f) + 3);
    need = (need + 255) & ~255;
    return need > base ? need : base;
}

/* the turn marker above the head: its x from the sprite's centre, before the battlefield translate's part (+15 at the scale 0.75, enhance.c TM_UP).
 * It stands 2 units in front of the centre; a back attack turns the party round (the call's flip), so in front is the other side then */
static inline float ws_tm_dx(int flip) { return flip ? -13.0f : -17.0f; }
/* the touch look's party rows (DrawPlayerParamWindow x 170 w 466, in target select x 2 w 634: to 636), with wide battle windows (Full) up to the
 * closed side tab at 586 + dx; the window reaches further than the game's rows there, which left a gap before the tab */
static inline int ws_party_row_w(int x, int w, int dx) { return 586 + dx > x + w ? 586 + dx - x : w; }
/* does an effect tint the whole screen? parts: its n part records (0x10 bytes, hidden u16 +0, type u16 +2: 5 = a rect); state: their state as
 * MtxEfcData::Draw reads it (0xb4 bytes each: active +0, filled +4, w and h f32 +8 / +0xc, scale x f32 +0x60). The same layout in both
 * versions. 0 no, 1 yes, 2 yes with a picture as big as the screen over it: the water of 6:53, 512 wide at 1.5 and more (6:40 has small ones) */
static inline int ws_efc_tints(const uint8_t *parts, const uint8_t *state, int n) {
    int rect = 0, big = 0, small = 0;
    for (int i = 0; i < n; i++, parts += 0x10, state += 0xb4) {
        uint16_t t[2]; int32_t on[2]; float z[2];
        memcpy(t, parts, sizeof t); memcpy(on, state, sizeof on); memcpy(z, state + 8, sizeof z);
        if (!t[0] && t[1] == 5 && on[0] == 1 && on[1] && z[0] >= 640.0f && z[1] >= 384.0f) rect = 1;
        if (!t[0] && t[1] == 3) { memcpy(z, state + 0x60, sizeof z); if (z[0] >= 1.5f) big = 1; else small = 1; }
    }
    return rect ? 1 + (big && !small) : 0;
}
/* that picture ends at 768 units: how much bigger it has to be for a view w units wide (1 up to 16:9) */
static inline float ws_efc_cover(float w) { return w > 766.0f ? w / 766.0f : 1.0f; }

#endif
