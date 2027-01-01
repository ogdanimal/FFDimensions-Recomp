/* See runmark.h. Owner 12-23: a small watermark, so a picture or a stream tells which run it is. Only during a run of Dimensional Rifts, on the field and
 * the world map: a menu page, a shop or the save screen covers it, and in battle the windows have that corner. One line, half see-through. Its picture is
 * made once and kept on the graphics card. */
#include <stdio.h>
#include <string.h>
#include "runmark.h"
#include "overlay.h"
#include "datadir.h"
#include "promptbar.h"
#include "settings.h"
#include "settings_ui.h"
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/font.h"
#include "../runtime/wsaxis.h"

#define KEEP_SLOT 3  /* gl1_overlay_rgba_keep: 1 and 2 are the settings menu's */

static ov_canvas g_cv;
static int g_sent;  /* the picture is on the graphics card */
static void make(const char *code, int win_h) {
    static char was[FJ_CODE_SIZE + 48];  /* the code and three numbers */
    char key[sizeof was];
    snprintf(key, sizeof key, "%s %d %d %d", code, win_h, font_custom_on, font_gen);
    if (g_cv.px && !strcmp(key, was)) return;
    g_sent = 0;
    snprintf(was, sizeof was, "%s", key);
    float ts = (float)win_h * .022f;
    if (ts < 10) ts = 10;
    const int o = (int)(ts / 14) + 1;
    font_menu = font_custom_on;  /* the player's own font, as on the title (rifts_title.c) */
    const int top = o + font_rise(ts);  /* a pixel font's letters are taller than their line at some sizes: their tops were cut off */
    ov_begin(&g_cv, ov_text_width(ts, code) + 2 * o, ov_font_height(ts) + top + o, 0);
    ov_over = 1;
    for (int dy = -o; dy <= o; dy += o) for (int dx = -o; dx <= o; dx += o) if (dx || dy) ov_text(&g_cv, o + dx, top + dy, ts, code, 0x000000);
    ov_text(&g_cv, o, top, ts, code, 0xffffff);
    ov_over = 0;
    font_menu = 0;
    for (int i = 0; i < g_cv.w * g_cv.h; i++) g_cv.px[4 * i + 3] = (uint8_t)(g_cv.px[4 * i + 3] * 11 / 20);
}
void runmark_draw(int win_w, int win_h) {
    const datadir_run_t *r = g_settings.run_code ? datadir_run_info() : NULL;
    const int field = r ? rt_field_shown() : 0;
    if (!field || settings_ui_active() || textbox_active() || padui_modal) return;
    make(r->code, win_h);
    const int m = win_h / 54, x = m > g_ws_side_inset ? m : g_ws_side_inset;
    int y = win_h - g_ws_hint_inset - m / 2 - g_cv.h, hint_y;
    const int hint_x = promptbar_corner(&hint_y);
    if (x + g_cv.w + m > hint_x && y + g_cv.h > hint_y) y = hint_y - g_cv.h;  /* a narrow window: above the hint line */
    float right, bottom;
    if (field == 2 && !rt_msg_shown()) return;  /* (no widescreen: where the message stands is not known) */
    /* a message at the bottom: only below its window or left of it (the window stands in the middle) */
    if (rt_msg_edges(win_w, win_h, &right, &bottom) > 0 && (float)y < bottom && (float)(x + g_cv.w) > (float)win_w - right) return;
    gl1_overlay_rgba_keep(g_cv.px, g_cv.w, g_cv.h, x, y, KEEP_SLOT, !g_sent);
    g_sent = 1;
}
