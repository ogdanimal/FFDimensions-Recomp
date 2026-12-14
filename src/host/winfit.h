/* Windowed size / position fit (W 12-13, owner report on v0.1.0): a window whose client size plus its borders is larger than the
 * display's usable area (the desktop minus the taskbar / dock / menu bar) must not be placed with its title bar above the screen.
 * Seen on a 4K desktop at 150 %: window_width / window_height 3840x2160 (kept from Exclusive) gave a client at exactly 0,0..3840x2160 with
 * the title bar and borders off-screen (SDL centres the CLIENT on the display when the window is larger than the usable area), so the
 * window could not be moved, the taskbar side of the picture was cut and Windows treated it as a fullscreen app.
 * Pure geometry, no SDL: tools/win/winfit-test.c checks it. All values in the window system's coordinates (SDL window coordinates). */
#ifndef FFD_WINFIT_H
#define FFD_WINFIT_H

typedef struct { int x, y, w, h; } winfit_rect;

#define WINFIT_MIN 160  /* never shrink a client below this (a tiny usable area: keep a usable window, let the system place it) */

/* 1 = the title bar of client rect c (borders l t r) can be grabbed on one of the n usable areas us: at least half its height and 32
 * px of its width (or all of a narrower one) on one display. Fable N6: with displays stacked, a title bar above the window's own display
 * may be on the display above it. */
static inline int winfit_title_reachable(const winfit_rect *us, int n, int l, int t, int r, winfit_rect c) {
    int x0 = c.x - l, x1 = c.x + c.w + r, y0 = c.y - t, y1 = c.y, need_w = x1 - x0 < 32 ? x1 - x0 : 32, need_h = (t + 1) / 2;
    if (t <= 0) return 0;  /* no title bar known (Wayland / no window manager): the v0.1.2 rule */
    for (int i = 0; i < n; i++) {
        int ix0 = x0 > us[i].x ? x0 : us[i].x, ix1 = x1 < us[i].x + us[i].w ? x1 : us[i].x + us[i].w;
        int iy0 = y0 > us[i].y ? y0 : us[i].y, iy1 = y1 < us[i].y + us[i].h ? y1 : us[i].y + us[i].h;
        if (ix1 - ix0 >= need_w && iy1 - iy0 >= need_h) return 1;
    }
    return 0;
}

/* u = the display's usable area, l t r b = the window's border sizes (title bar in t), *c = the client rect (in: current, out: fitted),
 * title_ok = winfit_title_reachable over the OTHER displays (one display alone: 0, the rule as in v0.1.2). Rules: each axis shrinks to the usable area minus the borders; a window that
 * shrank is centred in the usable area with its borders counted (SDL's own centring counts the client only); a window that fits but has
 * its title bar above the usable top is moved down to it unless title_ok (nothing else is moved: a window the user dragged partly off a
 * side stays). Returns 1 when *c changed. */
static inline int winfit(winfit_rect u, int l, int t, int r, int b, int title_ok, winfit_rect *c) {
    int mw = u.w - l - r, mh = u.h - t - b;
    if (mw < WINFIT_MIN) mw = WINFIT_MIN;
    if (mh < WINFIT_MIN) mh = WINFIT_MIN;
    winfit_rect n = *c;
    if (n.w > mw) n.w = mw;
    if (n.h > mh) n.h = mh;
    if (n.w != c->w || n.h != c->h) {
        n.x = u.x + l + (mw - n.w) / 2;
        n.y = u.y + t + (mh - n.h) / 2;
    } else if (n.y - t < u.y && !title_ok) {
        n.y = u.y + t;
    }
    int changed = n.x != c->x || n.y != c->y || n.w != c->w || n.h != c->h;
    *c = n;
    return changed;
}

#endif
