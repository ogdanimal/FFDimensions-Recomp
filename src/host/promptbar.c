/* Controller UI prompt bar (docs/CONTROLLER-UI.md step 1c, NOTES "Controller UI step 1c"): a slim strip along the bottom edge of the
 * window with "glyph + label" entries, right-aligned. The entries come from padui_prompts() (what the pad really does on the screen
 * up now); the labels are the game's own strings (padui_sysmsg), so they follow the game's language. Drawn in window pixels, full
 * width (none on the title: its own line reads PRESS (A) TO START, ctrlui_hooks.c title_prompt; in battle no bar, only an Auto / Escape badge at the top right), after the game frame. Hidden unless ctrlui_active(), and while a host box (settings menu, name-entry keyboard) is up. */
#include <stdio.h>
#include <string.h>
#include "../runtime/portraits.h"
#include "../runtime/anyjob.h"
#include "../runtime/jobwork.h"
#include "touchq.h"
#include "overlay.h"
#include "promptbar.h"
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/font.h"
#include "../runtime/wsaxis.h"
#include "../runtime/minimap.h"
#include "../runtime/placebtn.h"
#include "../runtime/cmdlay.h"

static ov_canvas g_cv;
static const char *const k_pbname[PB_ALL + 1] = {"up", "down", "left", "right", "A", "B", "X", "L", "R", "Start", "Y", "stick2", "Auto", "Next", "All"};

static int ovg_of_pb(int b) {
    switch (b) {
    case PB_A: return OVG_A;
    case PB_B: return OVG_B;
    case PB_X: return OVG_X;
    case PB_L: return OVG_L;
    case PB_R: return OVG_R;
    case PB_Y: return OVG_Y;
    case PB_AUTO: return OVG_P_AUTO;
    case PB_NEXT: return OVG_P_NEXT;
    case PB_ALL: return OVG_P_ALL;
    case PB_UP: return OVG_DPAD_UD;  /* a game help page: scroll */
    case PB_STICK2: return OVG_STICK_R;
    case PB_LEFT: return OVG_DPAD_LR;  /* "left / right" */
    default: return OVG_START;
    }
}

/* owner 12-11 (16:9 cap): wider than 16:9 the game UI sits in a centred 16:9 box (rt_ws_capped / rt_ws_dx, enhance.c ws_ui_dx); the
 * host overlays anchor to that box too. Left / right edge in window pixels, mapped as padui's to_surface (fit or pixel box);
 * otherwise the window edges (byte-identical at 16:9 and narrower). */
static void ui_box(int win_w, int win_h, int *l, int *r) {
    *l = 0; *r = win_w;
    if (!rt_ws_capped()) return;
    float s = ws_box(win_w, win_h, NULL, NULL), half = s * (320.0f + (float)rt_ws_dx());
    int bl = (int)((float)win_w * 0.5f - half), br = (int)((float)win_w * 0.5f + half);
    if (bl > 0 && br < win_w) { *l = bl; *r = br; }
}

/* step 4b: Item page mode tag at the top right of the page: "LB Use  RB Discard", the current mode on a plate (Organize: none).
 * Position follows the item window's right edge (0.967 of the window width in 4:3 and 16:9) and the header row. */
static ov_canvas g_tag;
static void item_tag_draw(int win_w, int win_h) {
    int mode = padui_item_mode();
    if (mode < 0) return;
    const char *lab[2] = {padui_sysmsg(121), padui_sysmsg(123)};
    if (!lab[0] || !lab[1]) return;
    int tall = win_w * 3 <= win_h * 4;  /* 4:3 page is 480 high, 16:9 360 */
    int th = (int)(win_h * (tall ? 0.044f : 0.056f));
    if (th < 20) th = 20;
    int gh = th * 3 / 4, style = ctrlui_glyph_style(), gap = th / 4, pad = th / 2, between = th * 3 / 4;
    float ts = th * 0.56f;
    int gw[2] = {ov_glyph_width(gh, style, OVG_L), ov_glyph_width(gh, style, OVG_R)};
    int lw[2] = {ov_text_width(ts, lab[0]), ov_text_width(ts, lab[1])};
    int w0 = gw[0] + gap + lw[0], w1 = gw[1] + gap + lw[1];
    int tw = pad + w0 + between + w1 + pad;
    ov_begin(&g_tag, tw, th, 0xd0100c08u);
    ov_outline(&g_tag, 0, 0, tw, th, 1, 0xff504838u);
    int x = pad, on[2] = {mode == 0, mode == 2};
    for (int i = 0; i < 2; i++) {
        int w = i ? w1 : w0;
        if (on[i]) ov_fill(&g_tag, x - pad / 2, 2, w + pad, th - 4, 0xc0d87040u);  /* current mode: a lit plate */
        x += ov_glyph(&g_tag, x, (th - gh) / 2, gh, style, i ? OVG_R : OVG_L) + gap;
        x += ov_text(&g_tag, x, (th - ov_font_height(ts)) / 2, ts, lab[i], on[i] ? 0xffffff : 0xb0b0b0) + between;
    }
    int bl, br;
    ui_box(win_w, win_h, &bl, &br);
    /* #9 (owner 12-13): on the header row of the (moved) box: 3.84 units below its top = the old 1 % of the window height at 16:9 and wider,
     * where the box top is the window top; at 4:3 / 16:10 it sat at the window top, above the page */
    float oy, s = ws_box(win_w, win_h, NULL, &oy);
    int right = bl + (int)((br - bl) * 0.967f), top = (int)(oy + 3.84f * s) + padui_menu_off_px(win_w, win_h);
    gl1_overlay_rgba(g_tag.px, g_tag.w, g_tag.h, right - tw, top);
}

/* text with a dark outline (8 neighbours), legible over any picture without a box */
static int text_outlined(ov_canvas *c, int x, int y, float ts, const char *t, uint32_t rgb) {
    int o = (int)(ts / 14.0f) + 1;
    for (int dy = -o; dy <= o; dy += o) for (int dx = -o; dx <= o; dx += o) if (dx || dy) ov_text(c, x + dx, y + dy, ts, t, 0x000000);
    return ov_text(c, x, y, ts, t, rgb);
}

/* the Job page's two lists (any job for either side, runtime/anyjob.h): both names on the page's header row, beside its title (the touch look has the members on the right), the shown one lit; a tap on them shows
 * the other list. Both looks. */
static int g_side_r[4], g_side_on;  /* window pixels, as the taps */
/* the main menu's own row "Bestiary": a click on it is ours, the game has no cell there */
static int own_row_at(float x, float y) {
    int w, h;
    gl1_window_size(&w, &h);
    float ox, oy;
    const float s = ws_box(w, h, &ox, &oy);
    return s > 0 && cmdlay_own_at((x - ox) / s, (y - oy - (float)padui_menu_off_px(w, h)) / s);
}
static int g_jobs_r[4], g_jobs_on;  /* the touch look's button "Job points" on that page */
static int in_box(const int r[4], float x, float y) { return x >= (float)r[0] && x < (float)r[2] && y >= (float)r[1] && y < (float)r[3]; }
static int side_tap(int action, float x, float y) {
    static int held, row, jobs;
    if (action == 0) jobs = g_jobs_on && in_box(g_jobs_r, x, y);
    if (jobs) {
        if (action == 2) { jobs = 0; if (g_jobs_on && in_box(g_jobs_r, x, y)) jobwork_ask(); }
        return 1;
    }
    if (action == 0 && (row = own_row_at(x, y))) { cmdlay_own_take(); return 1; }
    if (row) {
        if (action == 2) { row = 0; if (own_row_at(x, y)) padui_ask_beasts(); }
        return 1;
    }
    if (action == 0) {
        held = g_side_on && x >= g_side_r[0] && x < g_side_r[2] && y >= g_side_r[1] && y < g_side_r[3];
        if (held) anyjob_ask();
        return held;
    }
    int h = held;
    if (action == 2) held = 0;
    return h;
}
/* the touch look: the size of the names on that row. The first hero at the right begins 420 units after the left edge (4:3; 442 in 16:9): long words (Spanish) are written smaller, all alike */
static float head_size(float s) {
    float ts = 13 * s;
    if (ctrlui_active()) return ts;
    const int pad = (int)(9 * s), two = anyjob_page() > 0, own = jobwork_page() >= 0;
    for (; ts > 7 * s; ts -= .25f * s) {
        int w = two ? ov_text_width(ts, anyjob_word(1)) + ov_text_width(ts, anyjob_word(2)) + 4 * pad : 0;
        if (own) w += ov_text_width(ts, anyjob_points_word()) + 2 * pad + (two ? (int)(10 * s) : 0);
        if ((float)w <= (414 - 96) * s) break;
    }
    return ts;
}
static void side_draw(int win_w, int win_h) {
    static ov_canvas cv;
    int now = anyjob_page();
    touchq_filter = side_tap;
    g_side_on = 0;
    if (now < 0) return;
    float oy, s = ws_box(win_w, win_h, NULL, &oy);  /* game units: the page starts at 24 */
    int th = (int)(22 * s), pad = (int)(9 * s), x = 0, bl, br;
    float ts = head_size(s);
    int w[2] = {ov_text_width(ts, anyjob_word(1)) + 2 * pad, ov_text_width(ts, anyjob_word(2)) + 2 * pad};
    const float room = 230 * s;  /* the page around the portraits: from the AP numbers to the page's name; longer words (Spanish) are written smaller */
    if (portraits_rows_on() && (float)(w[0] + w[1]) > room) {
        ts *= (room - 4 * (float)pad) / ((float)(w[0] + w[1]) - 4 * (float)pad);
        for (int i = 0; i < 2; i++) w[i] = ov_text_width(ts, anyjob_word(i + 1)) + 2 * pad;
    }
    ov_begin(&cv, w[0] + w[1], th, 0xd0100c08u);
    for (int i = 0; i < 2; i++) {
        int on = now == i + 1;
        if (on) ov_fill(&cv, x + 2, 2, w[i] - 4, th - 4, 0xc0d87040u);
        ov_text(&cv, x + pad, (th - ov_font_height(ts)) / 2, ts, anyjob_word(i + 1), on ? 0xffffff : 0xb0b0b0);
        x += w[i];
    }
    ov_outline(&cv, 0, 0, x, th, 1, 0xff504838u);
    ui_box(win_w, win_h, &bl, &br);
    int left = bl + (int)(96 * s), top = (int)(oy + (ctrlui_active() ? 4 : 1) * s), tb[4];
    if (portraits_rows_on() && padui_title_box(tb)) { left = tb[2] - x - (int)(9 * s); top = (int)(oy + 87 * s) - th - (int)(5 * s); }  /* the page around the portraits: in the top window's lower right corner, on the third line (the job's icons are on the second) */
    gl1_overlay_rgba(cv.px, cv.w, cv.h, left, top);
    int more = (int)(6 * s);  /* a little more room for a finger */
    g_side_r[0] = left - more; g_side_r[1] = top - more; g_side_r[2] = left + x + more; g_side_r[3] = top + th + more;
    g_side_on = 1;
}
/* the touch look: "Job points" on the Job page's header row, right of its title or of those two names (the controller look has it in the key line) */
static void jobs_draw(int win_w, int win_h) {
    static ov_canvas cv;
    g_jobs_on = 0;
    if (ctrlui_active() || jobwork_page() < 0) return;
    float oy, s = ws_box(win_w, win_h, NULL, &oy);
    const char *t = anyjob_points_word();
    const float ts = head_size(s);
    const int th = (int)(22 * s), pad = (int)(9 * s), w = ov_text_width(ts, t) + 2 * pad, more = (int)(6 * s);
    int bl, br;
    ui_box(win_w, win_h, &bl, &br);
    const int left = g_side_on ? g_side_r[2] + (int)(4 * s) : bl + (int)(96 * s), top = (int)(oy + s);
    ov_begin(&cv, w, th, 0xffd87040u);
    ov_text(&cv, pad, (th - ov_font_height(ts)) / 2, ts, t, 0xffffff);
    ov_outline(&cv, 0, 0, w, th, 1, 0xffe8e8e8u);
    gl1_overlay_rgba(cv.px, cv.w, cv.h, left, top);
    g_jobs_r[0] = left - (g_side_on ? 0 : more); g_jobs_r[1] = top - more; g_jobs_r[2] = left + w + more; g_jobs_r[3] = top + th + more;
    g_jobs_on = 1;
}
/* one line at the top for eight seconds: what anyjob.c has to say (a hero became Jobless, a party rule). It waits while a menu, a scene or a battle is up */
static void anyjob_note_draw(int win_w, int win_h) {
    static int left, menu;
    static ov_canvas cv;
    static char now[sizeof anyjob_note];
    if (anyjob_note[0]) { snprintf(now, sizeof now, "%s", anyjob_note); anyjob_note[0] = 0; menu = anyjob_note_menu; anyjob_note_menu = 0; left = strcmp(now, "-") ? 480 : 0; if (left) rt_log("anyjob: told the player: %s\n", now); }
    if (menu && rt_field_idle()) left = 0;  /* (that page is gone) */
    if (left <= 0 || (!menu && !rt_field_idle())) return;
    left--;
    float ts = (float)win_h * 0.03f;
    if (ts < 13) ts = 13;
    char l[sizeof now];
    const char *line[4];
    int n = 0, wide = 0;
    snprintf(l, sizeof l, "%s", now);
    for (char *p = l; *p && n < 4;) {  /* broken at the spaces, 80 % of the window wide at most */
        char *cut = NULL;
        for (char *q = p;; q++) {
            if (*q && *q != ' ') continue;
            const char was = *q;
            *q = 0;
            const int fits = ov_text_width(ts, p) <= win_w * 8 / 10;
            *q = was;
            if (fits || !cut) cut = q;
            if (!fits || !was) break;
        }
        char *next = *cut ? cut + 1 : cut;
        *cut = 0;
        line[n++] = p;
        if (ov_text_width(ts, p) > wide) wide = ov_text_width(ts, p);
        p = next;
    }
    int fh = ov_font_height(ts), pad = (int)(ts * 0.6f), w = wide + 2 * pad, h = n * fh + pad;
    ov_begin(&cv, w, h, 0xe0100c08u);
    ov_outline(&cv, 0, 0, w, h, 1, 0xff806050u);
    for (int i = 0; i < n; i++) ov_text(&cv, (w - ov_text_width(ts, line[i])) / 2, pad / 2 + i * fh, ts, line[i], 0xffffff);
    gl1_overlay_rgba(cv.px, w, h, (win_w - w) / 2, menu ? 0 : win_h / 20);
}

/* one line at the top for two seconds: what a button changed (placebtn.c) */
static void button_note_draw(int win_w, int win_h) {
    static int left;
    static ov_canvas cv;
    static char now[sizeof placebtn_note];
    if (placebtn_note[0]) { snprintf(now, sizeof now, "%s", placebtn_note); placebtn_note[0] = 0; left = 120; }
    if (left <= 0) return;
    if (padui_scene() != 3 || !rt_field_shown()) { left = 0; return; }
    left--;
    float ts = (float)win_h * 0.034f;
    if (ts < 13) ts = 13;
    const int pad = (int)(ts * 0.7f), w = ov_text_width(ts, now) + 2 * pad, h = ov_font_height(ts) + pad;
    ov_begin(&cv, w, h, 0xe0100c08u);
    ov_outline(&cv, 0, 0, w, h, 1, 0xff806050u);
    ov_text(&cv, pad, pad / 2, ts, now, 0xffffff);
    gl1_overlay_rgba(cv.px, w, h, (win_w - w) / 2, win_h / 20);
}

/* one line at the top for ten seconds: the player's font was switched off at this start (font.c, the start guard) */
static void font_note_draw(int win_w, int win_h) {
    static int left;
    static ov_canvas cv;
    if (!font_guard_note) return;
    if (!left) { left = 600; rt_log("[font] told the player: Font is set to Game (%d)\n", font_guard_note); }
    if (!--left) { font_guard_note = 0; return; }
    const char *t = font_guard_note == 1 ? "The game closed while it tried your font. Font is set to Game again (Settings, Game, Font)."
                                         : "Your font file cannot be read. Font is set to Game again (Settings, Game, Font).";
    float ts = (float)win_h * 0.028f;
    if (ts < 13) ts = 13;
    while (ts > 9 && ov_text_width(ts, t) > win_w * 9 / 10) ts -= 0.5f;
    int pad = (int)(ts * 0.6f), w = ov_text_width(ts, t) + 2 * pad, h = ov_font_height(ts) + pad;
    ov_begin(&cv, w, h, 0xe0100c08u);
    ov_outline(&cv, 0, 0, w, h, 1, 0xff806050u);
    ov_text(&cv, pad, pad / 2, ts, t, 0xffffff);
    gl1_overlay_rgba(cv.px, w, h, (win_w - w) / 2, win_h / 20);
}

/* What is on in a battle (Auto; Escape while its buttons are held), at the top right where the game's own AUTO stands in the touch look: a small window as the settings
 * menu's, so it follows Menu colour, the menu style and the menu's font, as the battle windows beside it do. It is there only while one of them is on */
int (*promptbar_window)(ov_canvas *, float, int, int, int, int);
static void badge_draw(const padui_prompt_t *p, int n, const char *const *lab, int win_h, int right, int style) {
    static ov_canvas cv, back;  /* back: the empty window, kept: it is most of the work */
    static int had[4];
    const float k = (float)win_h / 1080.0f < 0.45f ? 0.45f : (float)win_h / 1080.0f;
    const int look = promptbar_window ? promptbar_window(NULL, k, 0, 0, 0, 0) : 0, thick = (look >> 16 & 15) == 2;  /* the i-mode thick frame: more room in it */
    const int h = (int)((thick ? 82 : 62) * k), edge = (int)(8 * k) + 1, gh = (int)(34 * k), gap = (int)(12 * k), pad = (int)((thick ? 36 : 24) * k);
    font_menu = font_custom_on;  /* the player's own font, as in the settings and the battle windows; the signs keep ours */
    const float ts = (font_menu_custom() ? 36 : 30) * k;
    int w = 2 * pad, tw[8] = {0}, x0, x1, y0 = 0, y1 = 0;
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) if (lab[i]) tw[i] = ov_text_width(ts, lab[i]);
    if (n > 0 && lab[0]) ov_text_ink(ts, lab[0], &x0, &y0, &x1, &y1);
    font_menu = 0;
    for (int i = 0; i < n; i++) w += (i ? 2 * pad : 0) + ov_glyph_width(gh, style, ovg_of_pb(p[i].button)) + ((p[i].flags & PP_PLUS_R) ? gap / 2 + ov_glyph_width(gh, style, OVG_R) : 0) + (lab[i] ? gap + tw[i] : 0);
    const int now[4] = {w, h, win_h, look};
    ov_over = 1;
    if (memcmp(had, now, sizeof had)) {
        memcpy(had, now, sizeof had);
        ov_begin(&back, w + 2 * edge, h + 2 * edge, 0);
        if (promptbar_window) promptbar_window(&back, k, edge, edge, w, h);
        else ov_fill(&back, edge, edge, w, h, 0xff802818u);  /* (ffd-headless has no settings menu) */
    }
    ov_begin(&cv, back.w, back.h, 0);
    if (cv.px && back.px) memcpy(cv.px, back.px, (size_t)cv.w * (size_t)cv.h * 4);
    int x = edge + pad;
    const int gy = edge + (h - gh) / 2, ty = edge + (h - y0 - y1) / 2, sh = (int)(2 * k + .5f);
    for (int i = 0; i < n; i++) {
        x += ov_glyph(&cv, x, gy, gh, style, ovg_of_pb(p[i].button));
        if (p[i].flags & PP_PLUS_R) { x += gap / 2; x += ov_glyph(&cv, x, gy, gh, style, OVG_R); }
        if (lab[i]) {
            x += gap;
            font_menu = font_custom_on;
            ov_text(&cv, x + sh, ty + sh, ts, lab[i], 0x000000); ov_text(&cv, x, ty, ts, lab[i], 0xffffff);
            font_menu = 0;
            x += tw[i];
        }
        x += 2 * pad;
    }
    ov_over = 0;
    gl1_overlay_rgba(cv.px, cv.w, cv.h, right - cv.w - (int)(6 * k), (int)(6 * k));
}

static int g_hint_x = 1 << 20, g_hint_y;
int promptbar_corner(int *top) { *top = g_hint_y; return g_hint_x; }
void promptbar_draw(int win_w, int win_h) {
    g_hint_x = 1 << 20;
    font_note_draw(win_w, win_h);
    anyjob_note_draw(win_w, win_h);
    button_note_draw(win_w, win_h);
    side_draw(win_w, win_h);
    jobs_draw(win_w, win_h);
    padui_glyph_width = ov_glyph_width;  /* the title prompt's layout (ctrlui_hooks.c title_prompt) measures the glyph with it */
    g_mm_prompt = 0;
    if (!ctrlui_active() || padui_modal || textbox_active()) { int r[4]; padui_title_glyph(win_w, win_h, r); return; }  /* (a stale slot never shows later) */
    (void)item_tag_draw;  /* owner 12-14: LB Use / RB Discard are in the hint line now (below) */
    {  /* the title's PRESS (A) TO START: the confirm glyph in the gap the game's text leaves (ctrlui_hooks.c title_prompt) */
        int r[4];
        if (padui_title_glyph(win_w, win_h, r) && r[3] > 4) {
            int st = ctrlui_glyph_style(), gw = ov_glyph_width(r[3], st, OVG_A);
            ov_begin(&g_cv, gw, r[3], 0);
            ov_glyph(&g_cv, 0, 0, r[3], st, OVG_A);
            gl1_overlay_rgba(g_cv.px, g_cv.w, g_cv.h, r[0] + (r[2] - gw) / 2, r[1]);
        }
    }
    {  /* issue #24: the item marked in the battle's equipment change */
        float u[4];
        const int msg = padui_equip_use(u);
        const char *word = msg > 0 ? padui_sysmsg(msg) : "";  /* the game's words "Use", "Equip" */
        if (msg && word) {
            static ov_canvas cv;
            const int st = ctrlui_glyph_style(), hh = (int)u[2], b = ovg_of_pb(PB_A), gw = ov_glyph_width(hh, st, b), gap = *word ? hh / 3 : 0;
            const float ts = (float)hh * .8f;
            ov_begin(&cv, gw + gap + ov_text_width(ts, word) + 2, hh, 0);
            ov_glyph(&cv, 0, 0, hh, st, b);
            if (*word) ov_text(&cv, gw + gap, (hh - ov_font_height(ts)) / 2, ts, word, 0xffffff);
            if (u[0] + (float)cv.w > u[3]) { ov_begin(&cv, gw, hh, 0); ov_glyph(&cv, 0, 0, hh, st, b); }  /* a long name: no room for the word */
            gl1_overlay_rgba(cv.px, cv.w, cv.h, (int)u[0], (int)u[1] - hh / 2);
        }
    }
    {  /* LB / RB at the ends of the world-map viewer's tab window, dim for the current side */
        float g[2][3]; int cur;
        if (padui_equip_glyphs(g, &cur) && g[0][2] > 4) {
            int st = ctrlui_glyph_style(), h = (int)g[0][2];
            for (int k = 0; k < 2; k++) {
                static ov_canvas cv[2];
                int b = k ? OVG_R : OVG_L, gw = ov_glyph_width(h, st, b);
                ov_begin(&cv[k], gw, h, 0);
                ov_glyph(&cv[k], 0, 0, h, st, b);
                if (k == cur) for (int i = 0; i < cv[k].w * cv[k].h; i++) cv[k].px[4 * i + 3] = (uint8_t)(cv[k].px[4 * i + 3] * 2 / 5);  /* RGBA bytes */
                gl1_overlay_rgba(cv[k].px, cv[k].w, cv[k].h, (int)g[k][0] - (k ? 0 : gw), (int)g[k][1] - h / 2);
            }
        }
    }
    padui_prompt_t p[16];
    int n = padui_prompts(p, 16);
    static char last[192];
    char now[192] = "";  /* log line whenever the entries change (tests read it) */
    for (int i = 0; i < n && i < 16; i++)
        snprintf(now + strlen(now), sizeof now - strlen(now), " %s%s=%s%s", k_pbname[p[i].button], (p[i].flags & PP_PLUS_R) ? "+R" : "",
                 p[i].text ? p[i].text : p[i].sysmsg && padui_sysmsg(p[i].sysmsg) ? padui_sysmsg(p[i].sysmsg) : "-", (p[i].flags & PP_ON) ? "*" : "");
    if (strcmp(now, last)) {
        rt_log("promptbar:%s (frame %d)\n", n ? now : " none", g_hook_frame);
        snprintf(last, sizeof last, "%s", now);
    }
    /* battle (owner 12-08): no bar, the band keeps the original layout; only the entries that are on (Auto, the Escape hold) show, as a badge at
     * the top right where the game's own AUTO pill was */
    int battle = padui_scene() == 4, dim[16] = {0};
    if (!battle) n = padui_prompt_item_rule(p, n, 16);  /* owner 12-14 (classic item page): "A Use  X Discard  B Back  = Organize" */
    if (battle) {
        int k = 0;
        for (int i = 0; i < n; i++) if (p[i].flags & PP_ON) p[k++] = p[i];
        n = k;
    }
    float tr[4];
    float hx, hy;
    int xl, sl;
    if (battle && padui_target_hint(&hx, &hy, &xl, &sl)) {  /* FF6PR layout (owner 12-13 night): one hint line above the target window */
        int bh0 = win_h * 4 / 100 < 22 ? 22 : win_h * 4 / 100, gh0 = bh0 * 3 / 4, st = ctrlui_glyph_style(), gp = bh0 / 4;
        float ts0 = bh0 * 0.55f;
        const char *xt = padui_target_word(xl == 1 ? 0 : 1), *stx = padui_target_word(sl == 1 ? 2 : 3);
        int sg = padui_target_side_dir() < 0 ? OVG_DPAD_L : OVG_DPAD_R;  /* owner 12-14: the arm to press now lit (the other side's direction) */
        int wx = xl ? ov_glyph_width(gh0, st, ovg_of_pb(PB_ALL)) + gp + ov_text_width(ts0, xt) : 0;
        int ws = sl ? ov_glyph_width(gh0, st, sg) + gp + ov_text_width(ts0, stx) : 0;
        int cw0 = bh0 / 2 + wx + (xl && sl ? bh0 : 0) + ws + bh0 / 2, x0 = bh0 / 2;
        ov_begin(&g_cv, cw0, bh0, 0xb8100c08u);
        ov_outline(&g_cv, 0, 0, cw0, bh0, 1, 0xff504838u);
        if (xl) { x0 += ov_glyph(&g_cv, x0, (bh0 - gh0) / 2, gh0, st, ovg_of_pb(PB_ALL)) + gp; x0 += ov_text(&g_cv, x0, (bh0 - ov_font_height(ts0)) / 2, ts0, xt, 0xffffff); if (sl) x0 += bh0; }
        if (sl) { x0 += ov_glyph(&g_cv, x0, (bh0 - gh0) / 2, gh0, st, sg) + gp; ov_text(&g_cv, x0, (bh0 - ov_font_height(ts0)) / 2, ts0, stx, 0xffffff); }
        gl1_overlay_rgba(g_cv.px, g_cv.w, g_cv.h, (int)hx, (int)hy - bh0 - bh0 / 6);
    }
    if (0 && battle && padui_target_badge(tr)) {  /* replaced by the hint line (FF6PR layout) */  /* owner 12-08 night: an X glyph plate just right of the game's "all" pill (X = single <-> all) */
        int bh0 = win_h * 5 / 100 < 24 ? 24 : win_h * 5 / 100, gh0 = bh0 * 3 / 4, st = ctrlui_glyph_style(), gw = ov_glyph_width(gh0, st, ovg_of_pb(PB_ALL));
        int cw0 = gw + bh0 / 2;
        ov_begin(&g_cv, cw0, bh0, 0xb8100c08u);
        ov_outline(&g_cv, 0, 0, cw0, bh0, 1, 0xff504838u);
        ov_glyph(&g_cv, (cw0 - gw) / 2, (bh0 - gh0) / 2, gh0, st, ovg_of_pb(PB_ALL));
        gl1_overlay_rgba(g_cv.px, g_cv.w, g_cv.h, (int)(tr[0] + tr[2]) + bh0 / 6, (int)(tr[1] + (tr[3] - bh0) * 0.5f));
    }
    if (0 && battle && padui_side_badge(tr)) {  /* owner 12-09: Left / Right = the side switch (enemies <-> allies); the plate sits left of the all pill, on the side pill's spot */
        int bh0 = win_h * 5 / 100 < 24 ? 24 : win_h * 5 / 100, gh0 = bh0 * 3 / 4, st = ctrlui_glyph_style(), gw = ov_glyph_width(gh0, st, OVG_DPAD_LR);
        int cw0 = gw + bh0 / 2;
        ov_begin(&g_cv, cw0, bh0, 0xb8100c08u);
        ov_outline(&g_cv, 0, 0, cw0, bh0, 1, 0xff504838u);
        ov_glyph(&g_cv, (cw0 - gw) / 2, (bh0 - gh0) / 2, gh0, st, OVG_DPAD_LR);
        gl1_overlay_rgba(g_cv.px, g_cv.w, g_cv.h, (int)(tr[0] + tr[2]) - cw0 - bh0 / 6, (int)(tr[1] + (tr[3] - bh0) * 0.5f));
    }
    if (n <= 0) return;
    g_mm_prompt = !battle;  /* (the mini map in a lower corner stands above the line: its next picture) */
    const int bh0 = battle ? (win_h * 5 / 100 < 24 ? 24 : win_h * 5 / 100) : ws_hint_h(win_h), style = ctrlui_glyph_style();
    int bl, br;
    ui_box(win_w, win_h, &bl, &br);
    /* 0.9.2 "Buttons in menus" (owner 12-25): on a menu page Android's on-screen A / B / X / Y stand as a row at the right of this strip
     * (padui_menu_row); the line ends left of the row. A line too long for the room there is drawn smaller, down to 70 % */
    const float rowl = battle ? 0.0f : ctrlui_host_row_left();
    const int row_lim = rowl > 0.0f && (padui_menu_row() & 0x7fff) ? (int)(rowl * (float)win_w) - bh0 / 2 : 0;
    int bh = bh0, gh, gap, pad, between;
    float ts;
    /* widths first (right-aligned) */
    int w[16], total;
    const char *lab[16];
    for (int pass = 0;; pass++) {
        gh = bh * 3 / 4; ts = bh * 0.52f; gap = bh / 3; pad = bh / 2; between = bh; total = 0;
        for (int i = 0; i < n; i++) {
            lab[i] = p[i].text ? p[i].text : p[i].sysmsg ? padui_sysmsg(p[i].sysmsg) : NULL;
            w[i] = ov_glyph_width(gh, style, ovg_of_pb(p[i].button)) + ((p[i].flags & PP_PLUS_R) ? gap + ov_glyph_width(gh, style, OVG_R) : 0) + ((p[i].flags & PP_PLUS_X) ? gap + ov_glyph_width(gh, style, OVG_X) : 0) + (lab[i] ? gap + ov_text_width(ts, lab[i]) : 0);
            total += w[i] + (i ? between : 0);
        }
        const int room = row_lim - bl - win_w / 100;
        if (pass || row_lim <= 0 || total + 2 * pad <= room || room <= 0) break;
        bh = bh * room / (total + 2 * pad);
        if (bh < bh0 * 7 / 10) bh = bh0 * 7 / 10;
    }
    /* the title itself (scene 1, its lone unlabelled A: press start / the title menu; not its help screens): no bar and no A plate (owner 12-10:
     * the game's own line reads PRESS (A) TO START instead) */
    if (padui_scene() == 1 && n == 1 && p[0].button == PB_A && !p[0].sysmsg && !p[0].text) return;
    if (battle) { badge_draw(p, n, lab, win_h, br, style); return; }  /* Auto, Escape: a small window at the top right */
    /* battle: the Auto / Escape badge on a plate (top right); elsewhere (owner 12-14) no band: the hints on a clear canvas, outlined text */
    int plate = battle, cw = total + 2 * pad;
    if (cw > win_w) cw = win_w;
    ov_begin(&g_cv, cw, bh, plate ? 0xb8100c08u : 0);
    if (plate) ov_outline(&g_cv, 0, 0, cw, bh, 1, 0xff504838u);
    int x = pad;
    for (int i = 0; i < n; i++) {
        if (p[i].flags & PP_ON) ov_fill(&g_cv, x - gap / 2, 3, w[i] + gap, bh - 6, 0xc018a0e0u);  /* on (Auto): a gold plate behind the entry */
        x += ov_glyph(&g_cv, x, (bh - gh) / 2, gh, style, ovg_of_pb(p[i].button));
        if (p[i].flags & PP_PLUS_R) { x += gap; x += ov_glyph(&g_cv, x, (bh - gh) / 2, gh, style, OVG_R); }
        if (p[i].flags & PP_PLUS_X) { x += gap; x += ov_glyph(&g_cv, x, (bh - gh) / 2, gh, style, OVG_X); }
        if (lab[i]) x += gap + (plate ? ov_text : text_outlined)(&g_cv, x + gap, (bh - ov_font_height(ts)) / 2, ts, lab[i], (p[i].flags & PP_ON) ? 0x70e8ff : dim[i] ? 0x909090 : 0xffffff);
        x += between;
    }
    int right = br - (plate ? 0 : win_w / 100), top = battle ? bh / 3 : win_h - ws_hint_need(win_h) + (win_h / 100 + 2) / 2 + (bh0 - bh) / 2;
    if (row_lim > 0 && right > row_lim) right = row_lim;
    float mr, mb, mu = battle ? 0.0f : rt_msg_edges(win_w, win_h, &mr, &mb);
    if (mu > 0.0f && (float)(top + bh * 7 / 8) > mb - 2.0f * mu && (float)(top + bh / 8) < mb) {  /* a question (owner 12-23, Lower): the line would cross the
                                                                                                * message window's frame, so it goes inside its corner */
        if (rt_msg_tight()) return;  /* (the Low window of Settings > Talks: its last line stands there) */
        top = (int)(mb - 4.0f * mu) - bh * 7 / 8;
        if ((float)right > mr - 4.0f * mu) right = (int)(mr - 4.0f * mu);
    }
    if (!battle) { g_hint_x = right - cw; g_hint_y = top; }
    gl1_overlay_rgba(g_cv.px, g_cv.w, g_cv.h, right - cw, top);
}
