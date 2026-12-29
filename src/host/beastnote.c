/* See beastnote.h. In units of the pages, 1080 to the window's height; a small window has it larger, so that it can be read. */
#include "beastnote.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL_timer.h>
#include "bluepage.h"
#include "mapbtn.h"
#include "settings.h"
#include "settings_ui.h"
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/bestiary.h"
#include "../runtime/font.h"
#include "../runtime/minimap.h"
#include "../runtime/runtime.h"
#include "../runtime/wsaxis.h"

enum { KEEP_SLOT = 12, MOST = 8, HIGH = 66, EDGE = 27, IN = 27, GAP = 42, TEXT = 34, SHOW_MS = 5000 };  /* KEEP_SLOT: gl1_overlay_rgba_keep's */
#define LIGHT 0xffffc882u  /* the light blue of the game's small words, ABGR */
#define SOFT 0xffe8c8beu
static int g_e[MOST], g_n, g_all;  /* the monsters it is about; how many there were in all */
static int g_placed;               /* it has its place, and keeps it while it is shown */
static uint64_t g_ms, g_last;      /* how long it was seen, the last frame's time */

static void ask(void) {  /* a second battle before the first line was seen: one line for both */
    int e[MOST];
    const int n = bst_news(e, MOST);
    if (n <= 0 || !g_settings.bestiary_notice) return;
    if (g_ms) { g_n = g_all = 0; g_ms = 0; }
    for (int i = 0; i < n && i < MOST && g_n < MOST; i++) g_e[g_n++] = e[i];
    g_all += n;
}
/* as many names as there is room for, then "and 2 more" */
static void names(char *o, size_t size, float room) {
    for (int k = g_n; k >= 1; k--) {
        size_t at = 0;
        o[0] = 0;
        for (int i = 0; i < k && at < size; i++) { const char *s = bst_name(g_e[i]); at += (size_t)snprintf(o + at, size - at, "%s%s", i ? ", " : "", s ? s : "???"); }
        if (k < g_all && at < size) snprintf(o + at, size - at, " and %d more", g_all - k);
        if (bp_text_width(o, TEXT) <= room) return;
    }
}
/* does the line at y (window pixels) stand on a button? The on-screen gamepad's, the game's own and our Map button, each where it is now (the player can move
 * them); besides, the touch look keeps the game's place at the top's two ends free: its buttons come back a moment after a battle */
static int covered(float x, float y, float w, float h, int win_w, int win_h) {
    const float at[4] = {x / (float)win_w, y / (float)win_h, (x + w) / (float)win_w, (y + h) / (float)win_h};
    for (int i = 0; i < g_mm_ncover && i < MM_COVERS; i++) {
        const float *b = g_mm_cover[i];
        if (at[0] < b[2] && at[2] > b[0] && at[1] < b[3] && at[3] > b[1]) return 1;
    }
    if (ctrlui_active()) return 0;
    if (padui_game_button_over(at) || mapbtn_over(at)) return 1;
    float ox, oy;
    const float s = ws_box(win_w, win_h, &ox, &oy);
    return y < oy + (float)(50 - rt_ws_dy()) * s && (x < ox + 104 * s || x + w > ox + 536 * s);
}
/* at the top; else at the bottom; else as high as there is room for it */
static float place(float x, float w, float h, float edge, int win_w, int win_h) {
    if (!covered(x, edge, w, h, win_w, win_h)) return edge;
    const float low = (float)win_h - h - edge - (ctrlui_active() ? (float)ws_hint_need(win_h) : 0);
    if (!covered(x, low, w, h, win_w, win_h)) return low;
    for (float y = edge; y < low; y += h / 4) if (!covered(x, y, w, h, win_w, win_h)) return y;
    return low;
}
void beastnote_draw(int win_w, int win_h) {
    static ov_canvas cv;
    static char was[640];
    ask();
    const uint64_t now = SDL_GetTicks(), step = now - g_last;
    g_last = now;
    if (!g_ms) g_placed = 0;
    if (!g_all || win_w < 1 || win_h < 1) return;
    if (!g_settings.bestiary_notice) { g_n = g_all = 0; g_ms = 0; return; }
    if (!ctrlui_field_menu() || !rt_field_shown() || padui_modal || settings_ui_active() || textbox_active() || rt_msg_shown()) return;  /* it waits, its time too */
    g_ms += step > 100 ? 100 : step + !step;
    if (g_ms > SHOW_MS) { g_n = g_all = 0; g_ms = 0; return; }
    const float k = fmaxf(fminf((float)win_h / 1080, (float)win_w / 1440), 14.f / TEXT);
    char t[400], num[32], key[sizeof was];
    font_menu = font_custom_on;  /* the player's own font, as the game's windows have it */
    bp_view(&cv, k, 0, 0);
    static const char head[] = "New in the bestiary: ";
    snprintf(num, sizeof num, "%d / %d", bst_met(), bst_count());
    const float hw = bp_text_width(head, TEXT), nw = bp_text_width(num, TEXT);
    names(t, sizeof t, (float)win_w / k - 2 * EDGE - 2 * IN - hw - GAP - nw);
    const float w = 2 * IN + hw + bp_text_width(t, TEXT) + GAP + nw;
    snprintf(key, sizeof key, "%.4f %d %d %d %s %s", (double)k, font_custom_on, font_gen, settings_ui_window_key(), num, t);
    const int anew = strcmp(key, was) != 0;
    if (anew) {
        memcpy(was, key, sizeof was);
        rt_log("bestiary: notice: %s%s  %s\n", head, t, num);
        ov_begin(&cv, (int)ceilf(w * k), (int)ceilf(HIGH * k), 0);
        ov_over = 1;
        bp_view(&cv, k, 0, 0);
        bp_window(0, 0, w, HIGH);
        bp_text_line(IN, 0, HIGH, head, TEXT, LIGHT);
        bp_text_line(IN + hw, 0, HIGH, t, TEXT, 0xffffffffu);
        bp_text_line(w - IN - nw, 0, HIGH, num, TEXT, SOFT);
        ov_over = 0;
    }
    font_menu = 0;
    const float x = ((float)win_w - (float)cv.w) / 2;
    static float y;
    if (anew || !g_placed) { y = place(x, (float)cv.w, (float)cv.h, EDGE * k, win_w, win_h); g_placed = 1; }
    else if (covered(x, y, (float)cv.w, (float)cv.h, win_w, win_h)) y = place(x, (float)cv.w, (float)cv.h, EDGE * k, win_w, win_h);  /* (a button came: it goes away, and does not come back) */
    gl1_overlay_rgba_keep(cv.px, cv.w, cv.h, (int)lroundf(x), (int)lroundf(y), KEEP_SLOT, anew);
}
