/* See longpress.h. */
#include "longpress.h"
#include "settings.h"
#include "../runtime/wsaxis.h"
#include <stdlib.h>

static int g_active, g_swallow, g_swallow_up, g_pending, g_on = -1;
static int g_nfingers;  /* fingers down now (any number) */
static uint64_t g_open_at;
static float g_x, g_y;
static uint64_t g_t0;

int longpress_enabled(void) {
    if (g_on < 0) {
#ifdef __ANDROID__
        g_on = 1;
#else
        g_on = getenv("FFD_LONGPRESS") != NULL;
#endif
    }
    return g_on;
}

/* the picture: 384 high, as wide as the widescreen setting makes it (enhance.c ws_width: off = the 640 box, fit = the window), so with
 * fit on a 5:3-or-wider screen there is no frame left beside it (12-10 owner: no border art, the two-finger hold is the way in) */
static int outside_game(float x, float y, int pw, int ph) {
    if (ws_pixel_k(pw, ph)) return 0;  /* scaling=pixel: the canvas fills the window (no frame to hold; the two-finger hold remains) */
    static const float k_aspect[WS_COUNT] = {640.0f / 384, 16.0f / 9, 21.0f / 9, 0};
    float win = (float)pw / ph, a = k_aspect[g_settings.widescreen];
    if (a == 0 || a > win) a = win;
    if (a < 640.0f / 384) a = 640.0f / 384;
    float lw = 384 * a, sc = (float)pw / lw < (float)ph / 384 ? (float)pw / lw : (float)ph / 384;
    float gw = lw * sc, gh = 384 * sc, gx = (pw - gw) / 2, gy = (ph - gh) / 2;
    return x < gx - 1 || x >= gx + gw + 1 || y < gy - 1 || y >= gy + gh + 1;
}

int longpress_event(int action, float x, float y, int pw, int ph, int modal, uint64_t now) {
    if (!longpress_enabled()) return 0;
    if (g_swallow) {  /* the touch that opened the menu: ignore until it is released and every finger is up (M's RP5 pass 12-20) */
        if (action == 0 && g_swallow_up) g_swallow = 0;  /* a new press after the release (a finger count that missed an up never locks it) */
        else {
            if (action == 2) g_swallow_up = 1;
            if (g_swallow_up && g_nfingers == 0) g_swallow = 0;
            return 1;
        }
    }
    if (action == 0 && !modal && outside_game(x, y, pw, ph)) { g_active = 1; g_x = x; g_y = y; g_t0 = now; }
    else if (action == 2) g_active = 0;
    else if (action == 1 && g_active == 1 && (x - g_x) * (x - g_x) + (y - g_y) * (y - g_y) > 48 * 48) g_active = 0;
    return 0;
}

/* two-finger hold: exactly two fingers down, neither moves more than 48 px, for 0.7 s */
static struct { uint64_t id; float x, y; int down; } g_f[2];

int longpress_finger(int action, uint64_t id, float x, float y, int modal, uint64_t now) {
    if (!longpress_enabled()) return 0;
    int slot = -1;
    for (int i = 0; i < 2; i++)
        if (g_f[i].down && g_f[i].id == id) slot = i;
    if (action == 0) {
        g_nfingers++;
        if (slot < 0 && g_nfingers <= 2)
            for (int i = 0; i < 2; i++)
                if (!g_f[i].down) { g_f[i].id = id; g_f[i].x = x; g_f[i].y = y; g_f[i].down = 1; break; }
        if (g_nfingers == 2 && !modal && !g_swallow) { g_active = 2; g_t0 = now; g_x = x; g_y = y; }
        else if (g_active == 2) g_active = 0;  /* a third finger */
    } else if (action == 2) {
        if (g_nfingers > 0) g_nfingers--;
        if (slot >= 0) g_f[slot].down = 0;
        if (g_active == 2) g_active = 0;
        if (g_swallow && g_swallow_up && g_nfingers == 0) g_swallow = 0;  /* the last finger of the gesture that opened the menu */
    } else if (slot >= 0 && g_active == 2) {
        float dx = x - g_f[slot].x, dy = y - g_f[slot].y;
        if (dx * dx + dy * dy > 48 * 48) g_active = 0;
    }
    return 0;
}

int longpress_poll(uint64_t now, int modal, float *x, float *y) {
    if (!g_active) return 0;
    if (now - g_t0 < 700) return 0;
    g_active = 0;
    if (modal) return 0;
    g_swallow = 1; g_swallow_up = 0;
    g_pending = 1; g_open_at = now + 150;
    *x = g_x; *y = g_y;
    return 1;
}

int longpress_open_due(uint64_t now, int modal) {
    if (!g_pending || now < g_open_at) return 0;
    g_pending = 0;
    return !modal;
}
