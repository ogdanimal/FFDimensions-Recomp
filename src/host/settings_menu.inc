/* The new settings menu (owner 12-19, docs/SETTINGS-BUILD.md step 2), included at the end of settings_ui.c: it draws and steers the same
 * rows (row_visible / row_label / row_value / row_help / change) in three windows of the first-start look: the categories on the right
 * (owner 12-22: as the main menu's commands), the chosen category's groups on the left, one help window below, the key line at the bottom. The default since 12-20 (owner);
 * FFD_SETTINGS_V2=0 brings back the old tabbed menu in test builds only (v2_on). Page units: a 1920 x 1080 page scaled to the window (bp_view), as the first start. */

#define V2_NG 4
#define V2_NR 12
typedef struct { const char *name; int rows[V2_NR]; } v2_group_t;  /* name NULL = unused, "" = no heading; rows end with -1 */
typedef struct { const char *name, *help; v2_group_t g[V2_NG]; } v2_cat_t;
/* B ANDROID-SETTINGS (W 12-20): on Android the group holds only Frame rate and Low latency (the window rows are desktop-only) */
#ifdef __ANDROID__
#define V2_SCREEN_GROUP "Screen"
#define V2_DISPLAY_HELP "The screen and the picture."
#else
#define V2_SCREEN_GROUP "Window"
#define V2_DISPLAY_HELP "The window and the picture."
#endif
static const v2_cat_t k_cats[] = {  /* SETTINGS-REDESIGN-DRAFT.md: 9 categories, every existing row (R_CUSTIMP is gone: one import) */
    {"Game", "The game version and the language.", {{"", {R_VER, R_LANG, -1}}}},
    {"Saves & Data", "Save backups, importing and exporting saves, the game files and the data folder.",
     {{"Saves", {R_RESTORE, R_SAVEIMP, R_SAVEEXP, -1}}, {"Game files", {R_IMPORT, R_REMOVE, -1}}, {"Data", {R_DATADIR, R_SHORTCUT, R_LOGDIR, -1}}}},
    {"Display", V2_DISPLAY_HELP, {{V2_SCREEN_GROUP, {R_MODE, R_SIZE, R_FPS, R_VSYNC, R_LOWLAT, -1}}, {"Picture", {R_WS, R_SCALING, R_FZOOM, -1}}}},
    {"Graphics", "Filters, supersampling, the art upscaler and motion smoothing.", {{"", {R_FILTER, R_SS, R_POST, R_UPSCALE, R_MOTION, -1}}}},
    {"Pixel Mode", "The pixel art, the menu style and the font.",
     {{"Pixel art", {R_PIXEL, R_PXPRESET, R_PIXIMP, R_CUSTRM, R_KEEPRM, -1}},
      {"Art source", {R_PXSRC0, R_PXSRC0 + 1, R_PXSRC0 + 2, R_PXSRC0 + 3, R_PXSRC0 + 4, R_PXSRC0 + 5, R_PXSRC0 + 6, R_PXSRC0 + 7, R_PXSRC0 + 8, R_PXSRC0 + 9, -1}},
      {"Rules", {R_PXMISSING, R_PXGRID, R_PXZOOM, R_PXCOLOURS, R_PXVARIANTS, -1}},
      {"Look", {R_MSTYLE, R_FONT, -1}}}},
    {"Interface", "The controller look, the menu colour and the battle and dialog windows.",
     {{"Look", {R_CUI, R_GLYPH, R_WINPOP, -1}}, {"Battle windows", {R_BWIDTH, R_BPOS, R_BSIZE, -1}}, {"Dialog windows", {R_DWIDTH, R_DPOS, R_DSIZE, -1}}}},
    {"Gameplay", "Challenge, battle rewards and help.",
     {{"Challenge", {R_DIFF, R_LVCAP, R_ENC, R_BSPEED, R_TURNMARK, R_RUN, -1}}, {"Rewards", {R_EXP, R_GIL, R_JP, -1}}, {"Help", {R_INVINCIBLE, R_CHEATS, -1}}}},
    {"Controls", "Buttons and keys, fast-forward and the touch controls.",
     {{"Buttons", {R_REMAP, R_DEADZONE, -1}}, {"Fast-forward", {R_FF, R_FFMODE, -1}}, {"Touch", {R_TOUCH, R_TSIZE, R_TMOVE, -1}}}},
    {"Sound", "Volume and music.", {{"", {R_VOLUME, R_MUSRES, R_PAUSE, -1}}}},
};
#define NCATS (int)(sizeof k_cats / sizeof k_cats[0])
#define V2_PIXEL_CAT 4
static int g_v2_cat, g_v2_col, g_v2_left;  /* the category shown; focus 0 = the category window, 1 = the rows; g_v2_left = the category window's cursor: a category, NCATS Back, NCATS + 1 Quit */
static int g_v2_cat_rect[NCATS][4];
/* step 3 (draft "Menu colour: one row, opens the sliders + Reset in a pop-up"; "Cheats in a pop-up, so they can't be pressed by accident"):
 * a centred window over the menu with its own rows; B closes it, back on the row that opened it */
static const struct { const char *title; int rows[6]; } k_pops[] = {{NULL, {-1}}, {"Menu colour", {R_WINR, R_WING, R_WINB, R_WINRESET, -1}},
                                                                     {"Cheats", {R_REFILL, R_ADDGIL, -1}}};
static int g_v2_pop, g_v2_pop_from;
static float g_v2_pop_box[4];  /* page units: x, y, w, h */
/* owner 12-20: the four press-twice rows ask in a Yes / No window instead (No preselected; B or a tap outside = No); Yes gives the row its
 * two presses, so each row keeps its own code and its result label */
static int g_v2_cf, g_v2_cf_yes;  /* the row asking (0 none), the hand on Yes */
static int g_v2_cf_rect[2][4];
static int v2_confirm_row(int r) { return r == R_REMOVE || r == R_RESTORE || r == R_CUSTRM || r == R_KEEPRM || r == R_QUIT; }
static float g_v2_k, g_v2_ox, g_v2_oy;
static float g_v2_art_m = 1;  /* the window art's scale (1 = the menu's own; the window rows' drawn Preview draws it smaller) */

/* the windows, page units: the owner-approved mockups (scratch-orch/settings-mock: preview-compact / display / interface, 1920 x 1080):
 * a title window and the category window on the right (owner 12-22, before: on the left), the category's rows on the left, below them a Preview window (help left, the real
 * picture right) for rows with a preview, else a help window; a dark key bar along the bottom */
enum { TX = 1402, TY = 72, TW = 428, TH = 98, LX = 1402, LY = 202, LW = 428, LH = 740, RX = 92, RY = 72, RW = 1268, RH_P = 486, RH_H = 773,
       PX = 92, PY = 592, PW = 1268, PH = 403, HX = 92, HY = 877, HW = 1268, HH = 118, BOXX = 810, BOXY = 627, BOXW = 515, BOXH = 291 };
int padui_scene(void);
static int v2_has_preview(int r);
static int g_v2_big;  /* X held: the preview large, over the menu */
static int g_v2_bigpress;  /* the button / finger went down on the preview: its release only ends the hold */
static void v2_big(int down) { g_v2_big = down; }
static const char *v2_pv_note(void);  /* settings_winprev.inc: the line under the Preview's help */
static int v2_winprev_draw(ov_canvas *c, float bx, float by, float bw, float bh);
static int v2_winprev_has(int r);  /* a saved picture of the game's windows for the chosen values on this screen */
static void v2_window_note(int r, char *note, size_t n);
static void v2t_press(float x, float y, int down);
static void v2t_pointer(float x, float y, int click);
static int v2t_on(void);
/* M's RP5 recheck 2 (12-20): the touch layout keeps its category tiles' hit rects with its base picture (v2t_draw), and the desktop layout
 * writes the same g_v2_cat_rect every frame, so after a pad press the touch tiles kept the desktop's rects until a tap changed the category.
 * Set when the desktop layout draws: the touch layout drops its kept pictures, and a tap before its first new frame only switches */
static int g_v2t_stale;
static void v2_pointer_press(float x, float y, int down) {
    if (v2t_on()) { v2t_press(x, y, down); return; }
    float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k;
    if (down && g_v2_col == 1 && !g_v2_pop && !g_v2_cf && v2_has_preview(g_sel) && px >= BOXX && px < BOXX + BOXW && py >= BOXY && py < BOXY + BOXH) g_v2_big = g_v2_bigpress = 1;
    else if (!down && g_v2_bigpress) g_v2_big = 0;
}
int rt_msg_shown(void);
static int v2_battle_row(int r);
/* owner 12-21 (v0.7.5): a Preview only with a real picture: the game behind the menu in a field or a battle (never the title or a loading
 * screen), or a saved picture (the battle art rows: the last battle; the window rows: settings_winprev.inc). Else no Preview window, and a
 * note line says how to get one (v2_window_note) */
static int v2_live_scene(void) { int s = padui_scene(); return s == 3 || s == 4; }
static int v2_saved_battle(void) {
    static int have = -1, age;  /* the file looked at again at most every 60 calls */
    if (have < 0 || age++ >= 60) { char p[1300]; SDL_PathInfo pi; age = 0; have = savedpics_path("battle", p, sizeof p) && SDL_GetPathInfo(p, &pi); }
    return have;
}
static int v2_preview_row(int r);
static int v2_has_preview(int r) {
    if (!v2_preview_row(r)) return 0;
    if (r == R_BWIDTH || r == R_BPOS || r == R_BSIZE || r == R_DWIDTH || r == R_DPOS || r == R_DSIZE) return 1;  /* (their own condition, below) */
    if (v2_battle_row(r)) return padui_scene() == 4 || savedpics_replay_possible() || v2_saved_battle();
    return v2_live_scene();
}
static int v2_preview_row(int r) {  /* the rows that can show a picture */
    return r == R_WS || r == R_SCALING || r == R_FZOOM || r == R_PIXEL || r == R_FONT || r == R_MSTYLE || r == R_PXPRESET || (r >= R_PXSRC0 && r <= R_PXVARIANTS && r != R_PXGRID && r != R_PXVARIANTS) ||
           ((r == R_BWIDTH || r == R_BPOS || r == R_BSIZE) && (padui_scene() == 4 || v2_winprev_has(r))) ||
           ((r == R_DWIDTH || r == R_DPOS || r == R_DSIZE) && (rt_msg_shown() || v2_winprev_has(r)));  /* live, else the saved pictures (settings_winprev.inc) */
}
#define V2C(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
static const uint32_t V2_WHITE = V2C(255, 255, 255), V2_SOFT = V2C(190, 200, 232), V2_GROUP = V2C(130, 200, 255), V2_DIM = V2C(150, 158, 196),
                      V2_ARMED = V2C(255, 208, 96), V2_NOTE = V2C(255, 208, 96), V2_LINE = V2C(120, 134, 206);

/* step 4 (owner 12-19: "the settings menu follows the Menu style setting"): with i-mode thin / thick selected (and Pixel mode on, art
 * imported) the windows are the style's own: its frame cell from the player's style sheet (custom/styles/<thin|thick>/sysimg0_0.png:
 * thin the 16 x 16 cell at (0, 80), thick the 32 x 32 tile at (224, 224), as pixpack.c) drawn nearest, and its eight bands as the fill,
 * both in the menu colour (scaled per channel from the classic 7, 10, 25). The SELECTED style shows here at once (the game's own menus
 * change from the next start). Original: the first-start look. No game art in the code: the pixels are the player's files. */
#include "../third_party/stb/stb_image.h"
static struct { int st, ok, cs; uint8_t cell[32 * 32 * 4]; uint8_t bands[8][3]; } g_v2s = {-1, 0, 0, {0}, {{0}}};
static int v2_style_now(void) {
    int st = g_settings.menu_style;
    return st >= 1 && st <= 2 && g_settings.pixel_mode && datadir_root()[0] && fs_custom_ready() ? st : 0;
}
static int v2_style_load(int st) {
    if (g_v2s.st == st) return g_v2s.ok;
    g_v2s.st = st; g_v2s.ok = 0;
    char p[1300];
    snprintf(p, sizeof p, "%s/styles/%s/sysimg0_0.png", custom_dir(), st == 1 ? "thin" : "thick");
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = len > 0 && len < (32 << 20) ? malloc((size_t)len) : NULL;
    size_t got = d ? fread(d, 1, (size_t)len, f) : 0;
    fclose(f);
    int w = 0, h = 0, n;
    uint8_t *px = d && got == (size_t)len ? stbi_load_from_memory(d, (int)len, &w, &h, &n, 4) : NULL;
    free(d);
    int cx = st == 1 ? 0 : 224, cy = st == 1 ? 80 : 224, cs = st == 1 ? 16 : 32;
    if (!px || w < cx + cs || h < cy + cs) { stbi_image_free(px); rt_log("settings: menu style %d: %s unusable\n", st, p); return 0; }
    for (int y = 0; y < cs; y++) memcpy(g_v2s.cell + (size_t)y * cs * 4, px + ((size_t)(cy + y) * w + cx) * 4, (size_t)cs * 4);
    stbi_image_free(px);
    g_v2s.cs = cs;
    static const uint8_t k[8][3] = {{56,56,160},{50,50,149},{44,44,139},{38,38,129},{33,33,118},{27,27,108},{21,21,98},{16,16,88}};  /* pixpack.c's */
    memcpy(g_v2s.bands, k, sizeof k);
    snprintf(p, sizeof p, "%s/styles/%s/Bands.csv", custom_dir(), st == 1 ? "thin" : "thick");
    if ((f = fopen(p, "rb"))) {
        char line[128];
        int b, r, g, bl;
        while (fgets(line, sizeof line, f))
            if ((sscanf(line, "\"%d\",\"%d\",\"%d\",\"%d\"", &b, &r, &g, &bl) == 4 || sscanf(line, "%d,%d,%d,%d", &b, &r, &g, &bl) == 4) && b >= 0 && b < 8) {
                g_v2s.bands[b][0] = (uint8_t)r; g_v2s.bands[b][1] = (uint8_t)g; g_v2s.bands[b][2] = (uint8_t)bl;
            }
        fclose(f);
    }
    g_v2s.ok = 1;
    return 1;
}
static void v2_px(ov_canvas *c, int x, int y, const uint8_t *s) {  /* one source pixel over the canvas (straight alpha) */
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || !s[3] || ov_clipped(x, y)) return;
    uint8_t *d = c->px + ((size_t)y * c->w + x) * 4;
    float a = s[3] / 255.f, under = d[3] / 255.f * (1 - a), all = a + under;
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)((s[i] * a + d[i] * under) / all + .5f);
    d[3] = (uint8_t)(all * 255 + .5f);
}
static int v2_scale(int v, int i) { static const int def[3] = {7, 10, 25}; int c = (g_settings.window_color >> (10 - 5 * i)) & 31, o = v * c / def[i]; return o > 255 ? 255 : o; }
/* a window of the selected style; page units */
static void v2_window(ov_canvas *c, float x, float y, float w, float h) {
    int st = v2_style_now();
    if (!st || !v2_style_load(st)) { bp_window_rgb555(x, y, w, h, g_settings.window_color); return; }
    float k = g_v2_k;
    int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), X1 = (int)(g_v2_ox + (x + w) * k + .5f), Y1 = (int)(g_v2_oy + (y + h) * k + .5f);
    int a = (int)(3 * k * g_v2_art_m + .5f), cs = g_v2s.cs, pc = cs / 2;
    if (ov_clip_misses(X0 - (int)(10 * k), Y0 - (int)(10 * k), X1 + (int)(10 * k) + 2, Y1 + (int)(16 * k) + 2)) return;  /* (its shadow included) */  /* screen pixels per art pixel (the game shows i-mode art at ~3x at 1080p) */
    if (a < 1) a = 1;
    bp_rect(x + 6, y + 12, w, h, 4, 0xff000000u, 0xff000000u, .45f);  /* a plain shadow */
    int in = a * ((cs == 16 ? 3 : 6) - 1);  /* the fill starts under the frame's inner pixels, so the cell's clear outer corner stays clear */
    for (int b = 0; b < 8; b++) {  /* the eight bands, top first */
        int y0 = Y0 + (Y1 - Y0) * b / 8, y1 = Y0 + (Y1 - Y0) * (b + 1) / 8;
        uint8_t col[4] = {g_v2s.bands[b][0], g_v2s.bands[b][1], g_v2s.bands[b][2], 255};  /* the style's own bands, as the game draws them (owner 12-20 (a): no menu colour tint) */
        for (int yy = y0 < Y0 + in ? Y0 + in : y0; yy < y1 && yy < Y1 - in; yy++) for (int xx = X0 + in; xx < X1 - in; xx++) v2_px(c, xx, yy, col);
    }
    /* the frame: the cell's four corners, its edges by repeating the corner pieces' inner row / column */
    int W = X1 - X0, H = Y1 - Y0, pw = pc * a;
    for (int yy = 0; yy < H; yy++) {
        int sy = yy < pw ? yy / a : yy >= H - pw ? pc + (yy - (H - pw)) / a : -1;
        for (int xx = 0; xx < W; xx++) {
            int sx = xx < pw ? xx / a : xx >= W - pw ? pc + (xx - (W - pw)) / a : -1;
            if (sx < 0 && sy < 0) continue;  /* the inside */
            if (sx < 0) sx = pc - 1;         /* top / bottom edge: the corners' inner column */
            if (sy < 0) sy = pc - 1;         /* left / right edge: their inner row */
            v2_px(c, X0 + xx, Y0 + yy, g_v2s.cell + ((size_t)sy * cs + sx) * 4);
        }
    }
}

static void v2_capture(void);
static int g_v2_redraw_key[15];  /* (tentative; set below) */
static int v2_pxkey(void) { uint32_t k = src_hash(); return (int)((k * 64 + (uint32_t)(g_settings.pix_missing * 8 + g_settings.pix_smooth * 4 + g_settings.pix_zoom * 2 + g_settings.pix_novariants)) * 2 + (uint32_t)g_settings.pix_c120); }  /* the art sources, one number */
static int g_v2_peek;
static void v2_peek(int down) { g_v2_peek = down; }
int settings_ui_peek(void) { return g_open && v2_on() && g_v2_peek && !g_rm; }
static int v2_on(void) {  /* owner 12-20: the new menu is the default; FFD_SETTINGS_V2=0 = the old one, a test-only switch (test_getenv: not in release builds) */
    static int on = -1;
    if (on < 0) { const char *e = test_getenv("FFD_SETTINGS_V2"); on = !(e && *e == '0'); }
    return on;
}
int settings_ui_new_menu(void) { return v2_on(); }  /* savedpics.c: the saved pictures serve the new menu's Preview only */
static int v2_rows(int c, int *out) {  /* the category's visible rows in order */
    int n = 0;
    for (int g = 0; g < V2_NG && k_cats[c].g[g].name; g++)
        for (int i = 0; i < V2_NR && k_cats[c].g[g].rows[i] >= 0; i++) if (row_visible(k_cats[c].g[g].rows[i])) out[n++] = k_cats[c].g[g].rows[i];
    return n;
}
static int v2_cat_shown(int c) { int l[V2_NG * V2_NR]; return v2_rows(c, l) > 0; }  /* a category without a visible row is not listed */
static void v2_disarm(void) { g_quit_armed = g_remove_armed = g_bk_armed = g_help_armed[0] = g_help_armed[1] = 0; }
/* M's recheck 3 (12-20): each category opens on the row (so the touch page) it was left on, for the session */
static int g_v2_lastrow[NCATS] = {[0 ... NCATS - 1] = -1};
static int v2_in_cat(int c, int r) { int l[V2_NG * V2_NR], n = v2_rows(c, l); for (int i = 0; i < n; i++) if (l[i] == r) return 1; return 0; }
static void v2_note_row(void) { if (g_v2_cat >= 0 && g_v2_cat < NCATS && v2_in_cat(g_v2_cat, g_sel)) g_v2_lastrow[g_v2_cat] = g_sel; }
static void v2_set_cat(int c) {
    int l[V2_NG * V2_NR];
    v2_note_row();
    g_v2_cat = c;
    int n = v2_rows(c, l), r = g_v2_lastrow[c];
    if (n) select_row(r >= 0 && v2_in_cat(c, r) ? r : l[0]);  /* (a row hidden since: the first) */
}
static void v2_left_step(int d) {
    for (int k = 0; k < NCATS + 2; k++) {
        g_v2_left = (g_v2_left + d + NCATS + 2) % (NCATS + 2);
        if (g_v2_left >= NCATS || v2_cat_shown(g_v2_left)) break;
    }
    if (g_v2_left < NCATS) v2_set_cat(g_v2_left);
    else select_row(g_v2_left == NCATS ? R_BACK : R_QUIT);
}
static void v2_cat_step(int d) {
    for (int k = 0; k < NCATS; k++) {
        g_v2_cat = (g_v2_cat + d + NCATS) % NCATS;
        if (v2_cat_shown(g_v2_cat)) break;
    }
    g_v2_left = g_v2_cat;
    v2_set_cat(g_v2_cat);
}
static void v2_row_step(int d) {
    int l[V2_NG * V2_NR], n = v2_rows(g_v2_cat, l), i = 0;
    if (!n) return;
    while (i < n && l[i] != g_sel) i++;
    select_row(i < n ? l[(i + d + n) % n] : l[0]);
}
static void v2t_reset(void);  /* settings_touch.inc */
static void v2_open(void) {
    if (g_v2_cat < 0 || g_v2_cat >= NCATS || !v2_cat_shown(g_v2_cat)) { g_v2_cat = 0; while (g_v2_cat < NCATS - 1 && !v2_cat_shown(g_v2_cat)) g_v2_cat++; }
    g_v2_col = 0;
    g_v2_pop = g_v2_cf = g_v2_peek = 0;
    v2t_reset();
    v2_capture();  /* the frame the menu opens over, for the picture previews */
    memcpy(g_v2_redraw_key, (int[15]){g_settings.widescreen, g_settings.scaling, g_settings.field_zoom, g_settings.battle_full, g_settings.battle_lower,
                                      g_settings.battle_large, g_settings.dialog_full, g_settings.dialog_lower, g_settings.dialog_large, g_settings.pixel_mode,
                                      g_settings.custom_assets, g_settings.font_custom, g_settings.menu_style, settings_language(), v2_pxkey()}, sizeof g_v2_redraw_key);
    g_v2_left = g_v2_cat;
    v2_set_cat(g_v2_cat);
    if (test_getenv("FFD_TEST_F1_PIXIMP")) { g_v2_cat = g_v2_left = 4; g_v2_col = 1; select_row(R_PIXIMP); }  /* TEST: on the pixel assets import row */
    { const char *e = test_getenv("FFD_TEST_SETTINGS_CAT");  /* TEST: open on this category (0-8), focus on its rows */
      if (e && *e && atoi(e) >= 0 && atoi(e) < NCATS && v2_cat_shown(atoi(e))) { g_v2_left = atoi(e); v2_set_cat(g_v2_left); g_v2_col = 1; } }
}
static void v2_pop_open(int p) { v2_disarm(); g_v2_pop = p; g_v2_pop_from = g_sel; select_row(k_pops[p].rows[0]); }
static void v2_pop_close(void) { v2_disarm(); g_v2_pop = 0; select_row(g_v2_pop_from); }
static void v2_cf_open(int r) { v2_disarm(); g_cu_rm_armed = g_keep_armed = 0; select_row(r); g_v2_cf = r; g_v2_cf_yes = 0; }
static void v2_cf_answer(int yes) {
    int r = g_v2_cf;
    g_v2_cf = 0;
    if (!yes) return;
    select_row(r);
    for (int i = 0; i < 2; i++) { if (r == R_RESTORE) bk_activate(); else if (r == R_CUSTRM) rm_activate(); else if (r == R_KEEPRM) keep_activate(); else change(1); }  /* the row's own two presses */
}
static void v2_activate(void) {  /* A on a row: as the old menu */
    if (row_off(g_sel)) return;  /* greyed (row_off) */
    if (v2_confirm_row(g_sel)) v2_cf_open(g_sel);
    else if (g_sel == R_WINPOP) v2_pop_open(1);
    else if (g_sel == R_CHEATS) v2_pop_open(2);
    else if (g_sel == R_DATADIR) dd_activate();
    else if (g_sel == R_RESTORE) bk_activate();
    else if (g_sel == R_REMAP) rm_open();
    else change(1);
}
static void v2_press(int pb) {
    /* the direction from the categories to the rows, as the player sees it: left here, right in the touch layout (its categories stay on the left) */
    const int to_rows = v2t_on() ? PB_RIGHT : PB_LEFT;
    if (g_v2_cf) {
        switch (pb) {
        case PB_UP: case PB_DOWN: case PB_LEFT: case PB_RIGHT: g_v2_cf_yes = !g_v2_cf_yes; break;
        case PB_A: v2_cf_answer(g_v2_cf_yes); break;
        case PB_B: case PB_START: v2_cf_answer(0); break;
        default: break;
        }
        return;
    }
    if (g_v2_pop) {
        const int *pr = k_pops[g_v2_pop].rows;
        int n = 0, i = 0;
        while (pr[n] >= 0) n++;
        while (i < n && pr[i] != g_sel) i++;
        switch (pb) {
        case PB_UP: case PB_DOWN: select_row(pr[i < n ? (i + (pb == PB_UP ? -1 : 1) + n) % n : 0]); break;
        case PB_LEFT: case PB_RIGHT: if (value_row(g_sel)) change(pb == PB_LEFT ? -1 : 1); break;
        case PB_A: change(1); break;
        case PB_B: v2_pop_close(); break;
        case PB_START: v2_pop_close(); settings_ui_close(); break;
        default: break;
        }
        return;
    }
    if (g_v2_col == 0) {
        if (pb == to_rows && g_v2_left < NCATS) { g_v2_col = 1; v2_set_cat(g_v2_left); return; }
        switch (pb) {
        case PB_UP: v2_left_step(-1); break;
        case PB_DOWN: v2_left_step(1); break;
        case PB_A:
            if (g_v2_left < NCATS) { g_v2_col = 1; v2_set_cat(g_v2_left); }
            else if (g_v2_left == NCATS) change(1);  /* Back closes, Quit asks */
            else v2_cf_open(R_QUIT);
            break;
        case PB_L: case PB_R: v2_cat_step(pb == PB_L ? -1 : 1); break;
        case PB_B: case PB_START: settings_ui_close(); break;
        default: break;
        }
        return;
    }
    switch (pb) {
    case PB_UP: v2_row_step(-1); break;
    case PB_DOWN: v2_row_step(1); break;
    case PB_LEFT: case PB_RIGHT:
        if (value_row(g_sel)) change(pb == PB_LEFT ? -1 : 1);
        else if (pb != to_rows) { v2_disarm(); g_v2_col = 0; }  /* an action row: back to the categories */
        break;
    case PB_A: v2_activate(); break;
    case PB_L: case PB_R: v2_cat_step(pb == PB_L ? -1 : 1); break;
    case PB_B: v2_disarm(); g_v2_col = 0; g_v2_left = g_v2_cat; break;
    case PB_START: settings_ui_close(); break;
    default: break;
    }
}
static void v2_pointer(float x, float y, int click) {
    if (g_v2_bigpress) { if (click) g_v2_bigpress = 0; return; }  /* the hold on the preview: nothing under it acts */
    if (g_v2_cf) {
        for (int k = 0; k < 2; k++) if (inside(g_v2_cf_rect[k], x, y)) { g_v2_cf_yes = k; if (click) v2_cf_answer(k); return; }
        float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k, *b = g_v2_pop_box;
        if (click && (px < b[0] || px > b[0] + b[2] || py < b[1] || py > b[1] + b[3])) v2_cf_answer(0);
        return;
    }
    if (g_v2_pop) {  /* only the pop-up's rows; a tap outside it closes it */
        for (const int *pr = k_pops[g_v2_pop].rows; *pr >= 0; pr++) {
            int r = *pr;
            if (!inside(g_row_rect[r], x, y)) continue;
            select_row(r);
            if (!click) return;
            if (value_row(r) && inside(g_left_rect[r], x, y)) change(-1);
            else if (!value_row(r) || x >= g_left_rect[r][0]) change(1);
            return;
        }
        float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k, *b = g_v2_pop_box;
        if (click && (px < b[0] || px > b[0] + b[2] || py < b[1] || py > b[1] + b[3])) v2_pop_close();
        return;
    }
    if (v2t_on()) { v2t_pointer(x, y, click); return; }  /* step 9: the touch layout */
    for (int c = 0; c < NCATS; c++) {
        if (!inside(g_v2_cat_rect[c], x, y)) continue;
        if (g_v2_left != c || g_v2_col != 0) { v2_disarm(); g_v2_left = c; v2_set_cat(c); }
        g_v2_col = click ? 1 : 0;  /* hover points at it; a tap opens it */
        return;
    }
    for (int k = 0; k < 2; k++) {
        int r = k ? R_QUIT : R_BACK;
        if (!inside(g_row_rect[r], x, y)) continue;
        g_v2_col = 0; g_v2_left = NCATS + k; select_row(r);
        if (click) { if (r == R_QUIT) v2_cf_open(r); else change(1); }
        return;
    }
    for (int r = 0; r < R_COUNT; r++) {
        if (r == R_BACK || r == R_QUIT || !row_visible(r) || !inside(g_row_rect[r], x, y)) continue;
        g_v2_col = 1;
        select_row(r);
        if (!click) return;
        if (r == R_DATADIR && !(value_row(r) && (inside(g_left_rect[r], x, y) || inside(g_right_rect[r], x, y)))) { dd_activate(); return; }
        if (r == R_RESTORE && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y)) { v2_cf_open(r); return; }
        if (r == R_REMOVE || r == R_KEEPRM || (r == R_CUSTRM && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y))) { v2_cf_open(r); return; }
        if (r == R_REMAP) { rm_open(); return; }
        if (r == R_WINPOP || r == R_CHEATS) { v2_pop_open(r == R_WINPOP ? 1 : 2); return; }
        if (value_row(r) && inside(g_left_rect[r], x, y)) change(-1);
        else if (!value_row(r) || x >= g_left_rect[r][0]) change(1);
        return;
    }
    /* a tap outside the three windows closes the menu, as outside the old panel */
    float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k;
    if (click && (px < RX || px > LX + LW || py < TY || py > HY + HH)) settings_ui_close();
}

/* short labels inside groups (draft: "Width" under "Battle windows"); a row in a state of its own (armed, moving) keeps its full label */
static const char *v2_label(int r) {
    switch (r) {
    case R_MODE: return "Window mode";  /* the mockup's labels (display.png) */
    case R_SIZE: return g_settings.window_mode == WM_EXCLUSIVE ? "Resolution" : g_settings.window_mode == WM_BORDERLESS ? "Screen size" : "Window size";
    case R_SCALING: return "Picture size";
    case R_BWIDTH: case R_DWIDTH: return "Width";
    case R_BPOS: case R_DPOS: return "Position";
    case R_BSIZE: case R_DSIZE: return "Size";
    case R_WINR: return "Red";
    case R_WING: return "Green";
    case R_WINB: return "Blue";
    case R_WINRESET: return "Reset";
    case R_FF: return "Speed";
    case R_FFMODE: return "Mode";
    case R_TOUCH: return "Touch controls";
    case R_TSIZE: return "Size";
    case R_TMOVE: return "Movement";
    case R_EXP: return "EXP";
    case R_GIL: return "Gil";
    case R_JP: return "AP";
    case R_RESTORE: return !g_bk_staged && !g_bk_armed ? "Restore a backup" : row_label(r);
    default: return row_label(r);
    }
}

/* the help text in at most `max` lines `maxw` wide (more would not fit: "..." at the last one's end); returns the lines */
static int v2_wrap_n_raw(const char *s, float z, float maxw, char out[][640], int max, int *cut);
/* Fable 12-20 (menu fps): the wrap of a text was measured every frame (each line's prefixes, for each size tried): the results are kept,
 * by the text, size, width, line count, the view's scale (12-22, M: a pixel font's width jumps with it; lines from another window size ran
 * past the edge) and font (font_gen, font_menu) */
static int v2_wrap_n(const char *s, float z, float maxw, char out[][640], int max, int *cut) {
    enum { WC_N = 64, WC_L = 6 };
    static struct { uint64_t key; int n, cut, used; char out[WC_L][640]; } wc[WC_N];
    static int next;
    if (max > WC_L) return v2_wrap_n_raw(s, z, maxw, out, max, cut);
    uint64_t k = 1469598103934665603ull;
#define WC_MIX(v) do { k = (k ^ (uint64_t)(v)) * 1099511628211ull; } while (0)
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) WC_MIX(*p);
    WC_MIX(0xff); WC_MIX((int)(z * 64)); WC_MIX((int)(maxw * 64)); WC_MIX(max); WC_MIX((int)(g_v2_k * 4096)); WC_MIX(font_gen); WC_MIX(font_menu);
#undef WC_MIX
    for (int i = 0; i < WC_N; i++)
        if (wc[i].used && wc[i].key == k) { for (int j = 0; j < wc[i].n; j++) memcpy(out[j], wc[i].out[j], 640); *cut = wc[i].cut; return wc[i].n; }
    int n = v2_wrap_n_raw(s, z, maxw, out, max, cut);
    int i = next; next = (next + 1) % WC_N;
    wc[i].used = 1; wc[i].key = k; wc[i].n = n; wc[i].cut = *cut;
    for (int j = 0; j < n; j++) memcpy(wc[i].out[j], out[j], 640);
    return n;
}
static int v2_wrap_n_raw(const char *s, float z, float maxw, char out[][640], int max, int *cut) {
    int n = 0;
    *cut = 0;
    while (*s && n < max) {
        size_t len = strlen(s), take = len;
        char buf[640];
        snprintf(buf, sizeof buf, "%s", s);
        if (bp_text_width(buf, z) > maxw) {
            take = 0;
            for (size_t k = 1; k <= len && k < sizeof buf; k++) {
                memcpy(buf, s, k); buf[k] = 0;
                if (bp_text_width(buf, z) > maxw) break;
                if (k == len || s[k] == ' ') take = k;
            }
            if (!take) { take = 1; while (take < len && ((unsigned char)s[take] & 0xC0) == 0x80) take++; }
        }
        snprintf(out[n], 640, "%.*s", (int)take, s);
        s += take;
        while (*s == ' ') s++;
        n++;
    }
    if (*s && n) {
        *cut = 1;
        char *o = out[n - 1];
        size_t L = strlen(o);
        while (L > 0 && bp_text_width(o, z) + bp_text_width("...", z) > maxw) { L--; while (L > 0 && ((unsigned char)o[L] & 0xC0) == 0x80) L--; o[L] = 0; }
        snprintf(o + L, 640 - L, "...");
    }
    return n;
}
/* owner 12-20: help is never cut and never runs into the note. Fit `s` in `maxl` lines of width maxw: the largest size from z0 down to 24
 * that fits whole; *z = that size, returns the lines (0 = it does not fit even at 24, the caller grows its window) */
static int v2_help_fit(const char *s, float z0, float zmin, float maxw, int maxl, char out[][640], float *z) {
    for (float zz = z0; zz >= zmin; zz -= 1) {
        int cut, n = v2_wrap_n(s, zz, maxw, out, maxl, &cut);
        if (!cut) { *z = zz; return n; }
    }
    return 0;
}
/* the scroll marks under / over the rows: a small triangle pointing down (d > 0) or up, centred at x */
static void v2_arrow_ud(float x, float y, int d) {
    const float w = 30, h = 16;
    for (int i = 0; i < (int)(h * g_v2_k); i++) {
        float t = (float)i / (h * g_v2_k), ww = (d > 0 ? 1 - t : t) * w;
        bp_rect(x - ww / 2, y + (float)i / g_v2_k, ww, 1 / g_v2_k, 0, V2_WHITE, V2_WHITE, 1);
    }
}

/* a small solid triangle (the value arrows), page units, pointing left (d < 0) or right */
static void v2_arrow(float x, float y, float h, int d, uint32_t c) {
    for (int i = 0; i < (int)(h * g_v2_k); i++) {
        float t = (float)i / (h * g_v2_k), w = (t < .5f ? t : 1 - t) * h;
        bp_rect(d < 0 ? x + h / 2 - w : x, y + (float)i / g_v2_k, w, 1 / g_v2_k, 0, c, c, 1);
    }
}

static void v2_swatch(float x, float y, float w, float h) {  /* the menu colour as the controller look fills its windows (100 % to 30 %) */
    int c = g_settings.window_color, r5 = c >> 10 & 31, g5 = c >> 5 & 31, b5 = c & 31;
    uint32_t top = V2C(r5 * 255 / 31, g5 * 255 / 31, b5 * 255 / 31), bot = V2C(r5 * 255 * 3 / 310, g5 * 255 * 3 / 310, b5 * 255 * 3 / 310);
    bp_rect(x - 3, y - 3, w + 6, h + 6, 8, V2_WHITE, V2_WHITE, 1);
    bp_rect(x, y, w, h, 6, top, bot, 1);
}
/* a value between a row's arrows, made to fit `room` (page units). The Data folder ("Shared (Android/data)  (A: move here)" never fits,
 * M's RP5 pass 12-20) and Restore a backup (date and time without the play time) try shorter wordings at a readable size first; then the smallest size; then cut with an ellipsis. Returns the size */
static float v2_value_fit(int r, char *v, size_t n, float z, float zmin, float room) {
    char cand[3][160];
    int nc = 0;
    snprintf(cand[nc++], sizeof cand[0], "%s", v);
    if (r == R_DATADIR && g_dd_sel >= 0 && g_dd_sel < g_dd_n && g_dd_labels[g_dd_sel]) {
        const int here = !strcmp(g_dd_paths[g_dd_sel], datadir_root());
        const char *lab = g_dd_labels[g_dd_sel], *par = strstr(lab, " (");  /* "Shared (Android/data)": then "Shared" */
        snprintf(cand[nc++], sizeof cand[0], "%s \xc2\xb7 %s", lab, here ? "in use" : "move here");
        snprintf(cand[nc++], sizeof cand[0], "%.*s \xc2\xb7 %s", par ? (int)(par - lab) : (int)strlen(lab), lab, here ? "in use" : "move here");
    }
    if (r == R_RESTORE && g_bk_n > 0 && g_bk_sel >= 0 && g_bk_sel < g_bk_n)  /* M 12-20: the date and the time, the play time dropped (not cut mid-word) */
        snprintf(cand[nc++], sizeof cand[0], "%s", g_bk[g_bk_sel].when);
    size_t vl = strlen(v);
    if (vl > 5 && !SDL_strcasecmp(v + vl - 5, " pack")) snprintf(cand[nc++], sizeof cand[0], "%.*s", (int)(vl - 5), v);  /* an art set's name (Set.txt) */
    if (font_menu)  /* a pixel font has whole sizes only, the next one is a third smaller: every wording at the full size first (M 12-22, RP5) */
        for (int c = 0; c < nc; c++) if (bp_text_width(cand[c], z) <= room) { snprintf(v, n, "%s", cand[c]); return z; }
    const float zread = z - (z - zmin) / 2;  /* a readable size: the shorter wording before a smaller one */
    for (int pass = 0; pass < 2; pass++)
        for (int c = 0; c < nc; c++) {
            float zz = z;
            while (zz > (pass ? zmin : zread) && bp_text_width(cand[c], zz) > room) zz -= 1;
            if (bp_text_width(cand[c], zz) <= room) { snprintf(v, n, "%s", cand[c]); return zz; }
        }
    snprintf(v, n, "%s", cand[nc - 1]);
    z = zmin;
    size_t len = strlen(v);
    while (len > 1) {  /* cut at a character start (UTF-8), then add the ellipsis */
        do len--; while (len > 0 && ((unsigned char)v[len] & 0xc0) == 0x80);
        while (len > 0 && v[len - 1] == ' ') len--;
        char t[160];
        snprintf(t, sizeof t, "%.*s\xe2\x80\xa6", (int)len, v);
        if (bp_text_width(t, z) <= room) { snprintf(v, n, "%s", t); return z; }
    }
    return z;
}
static void v2_row_at(int r, float x0, float w0, float y, float rh, int hand) {  /* one row in a window x0..x0 + w0, its top at y (mockup sizes) */
    int sel = r == g_sel;
    float tx = x0 + 118;
    int armed = (r == R_QUIT && g_quit_armed) || (r == R_REMOVE && g_remove_armed) || (r == R_RESTORE && g_bk_armed) || (r == R_REFILL && g_help_armed[0]) ||
                (r == R_ADDGIL && g_help_armed[1]);
    if (hand) bp_rect(x0 + 38, y + 4, w0 - 78, rh - 8, 8, V2C(255, 255, 255), V2C(255, 255, 255), .16f);  /* the selected row's bar */
    float lz = 34, lroom = (value_row(r) ? x0 + w0 - 460 - 24 : x0 + w0 - 40) - tx;  /* the label stays left of the values (a wider font) */
    while (lz > 22 && bp_text_width(v2_label(r), lz) > lroom) lz -= 1;
    if (test_getenv("FFD_CENTRE_LOG") && bp_text_width(v2_label(r), lz) > lroom) fprintf(stderr, "centre: \"%s\" row label OVERFLOW\n", v2_label(r));
    bp_text_vc(tx, y, rh, v2_label(r), lz, armed ? V2_ARMED : row_off(r) ? V2_DIM : V2_WHITE, 0);  /* owner 12-20: centred in the row by the ink */
    if (hand) bp_hand(tx - 10, y + rh / 2, .8f);
    int *rr = g_row_rect[r];
    rr[0] = (int)(g_v2_ox + (x0 + 30) * g_v2_k); rr[1] = (int)(g_v2_oy + y * g_v2_k); rr[2] = (int)((w0 - 60) * g_v2_k); rr[3] = (int)(rh * g_v2_k);
    memset(g_left_rect[r], 0, sizeof g_left_rect[r]);
    memset(g_right_rect[r], 0, sizeof g_right_rect[r]);
    const float vx0 = x0 + w0 - 460, vx1 = x0 + w0 - 146, ah = 24;
    if (r == R_WINPOP) v2_swatch((vx0 + vx1) / 2 - 70, y + 10, 140, rh - 20);
    if (!value_row(r)) return;
    char v[96];
    row_value(r, v, sizeof v);
    int fixed = row_off(r) != NULL;  /* greyed (row_off): dim, the arrows too */
    uint32_t ac = fixed ? V2C(90, 96, 130) : sel ? V2_WHITE : V2_DIM;
    v2_arrow(vx0, y + (rh - ah) / 2, ah, -1, ac);
    v2_arrow(vx1 - ah / 2, y + (rh - ah) / 2, ah, 1, ac);
    if (r == R_VOLUME || r == R_WINR || r == R_WING || r == R_WINB) {  /* a bar, as the old menu */
        int num = r == R_VOLUME ? g_settings.volume : g_settings.window_color >> (r == R_WINR ? 10 : r == R_WING ? 5 : 0) & 31, den = r == R_VOLUME ? 100 : 31;
        uint32_t fc = r == R_WINR ? V2C(232, 56, 56) : r == R_WING ? V2C(72, 200, 56) : r == R_WINB ? V2C(56, 112, 232) : V2C(250, 245, 225);
        float bx = vx0 + 36, bw = vx1 - vx0 - 150, by = y + rh / 2 - 7;
        bp_rect(bx, by, bw, 14, 4, V2C(20, 28, 90), V2C(20, 28, 90), 1);
        if (num > 0) bp_rect(bx, by, bw * (float)num / (float)den, 14, 4, fc, fc, 1);
        bp_text_vc(vx1 - 24, y, rh, v, 29, V2_WHITE, 2);
    } else {
        float z = v2_value_fit(r, v, sizeof v, 34, 20, vx1 - vx0 - 2 * ah - (font_menu ? 6 : 20));  /* (a pixel font has whole sizes only: a hair too wide would be a third smaller) */  /* a long value steps down (shorter, cut) to stay between the arrows */
        bp_text_box(vx0 + ah / 2, y, vx1 - vx0 - ah, rh, v, z, fixed ? V2_DIM : V2_WHITE);  /* between the arrows, by the ink */
    }
    int *lr = g_left_rect[r], *rt = g_right_rect[r];
    lr[0] = (int)(g_v2_ox + (vx0 - 20) * g_v2_k); lr[1] = rr[1]; lr[2] = (int)((ah + 40) * g_v2_k); lr[3] = rr[3];
    rt[0] = (int)(g_v2_ox + (vx1 - ah / 2 - 20) * g_v2_k); rt[1] = rr[1]; rt[2] = (int)((ah + 40) * g_v2_k); rt[3] = rr[3];
}

/* step 5, redone (owner 12-20: "use actual images for the settings, not grids"): the Picture rows (Widescreen, Size, Field zoom) show the
 * REAL game picture laid out by the chosen values, in a box shaped like this window. The picture is a copy of the frame the menu opened
 * over (gl1_capture: window-sized, before the host overlays), with the settings it was drawn with (g_v2_cap_set). Each box pixel is a
 * game point: where the chosen layout shows it, from the copy at the copy's own scale; a point the copy does not hold (a wider view,
 * zoomed out) stays dark. Same rules as wsaxis.h / settings.c's zoom lock. Built only when a value or the copy changes */
typedef struct { float s, vw, vh, zf; } v2_geo;
static v2_geo v2_geo_of(const settings_t *st, int W, int H) {
    v2_geo g;
    int pk = st->scaling == SC_PIXEL ? (W / 640 < H / 384 ? W / 640 : H / 384) : 0;
    if (pk < 2) pk = 0;
    g.s = pk ? (float)pk : fminf((float)W / 640, (float)H / 384);
    if (pk) { g.vw = (float)W; g.vh = (float)H; }  /* pixel-perfect: the view fills both axes */
    else {
        static const float asp[WS_COUNT] = {0, 16.0f / 9, 21.0f / 9, -1};
        float a = asp[st->widescreen >= 0 && st->widescreen < WS_COUNT ? st->widescreen : 0], win = (float)W / H;
        a = a < 0 ? win : a > win ? win : a;
        g.vw = a > 640.0f / 384 ? fminf(384 * a * g.s, (float)W) : 640 * g.s;
        g.vh = st->widescreen != WS_OFF && win < 640.0f / 384 ? (float)H : 384 * g.s;  /* a window taller than 5:3: the view grows down */
    }
    g.zf = k_fzoom_factor[st->field_zoom < 0 || st->field_zoom >= FZ_COUNT ? 0 : st->field_zoom];
    { const char *pd = getenv("FFD_PIXEL_DIR"), *cd = getenv("FFD_CUSTOM_DIR");
      if (st->pixel_mode && !st->pix_zoom && ((pd && *pd) || (cd && *cd && st->custom_assets))) g.zf = 1; }
    return g;
}
static settings_t g_v2_cap_set;  /* the settings the copied frame was drawn with */
static int g_v2_cap_asked;
static struct { uint8_t *px; int w, h, serial, key[6]; } g_v2_pv;
static void v2_capture(void) { g_v2_cap_set = g_settings; gl1_capture_request(); g_v2_cap_asked = 1; }
/* B 12-20: a draw-only frame (game_redraw) re-lays out the picture with the live settings; the menu asks for one after a change to a row
 * the picture depends on, and copies that frame for the preview */
static int g_v2_redraw, g_v2_redraw_key[15];
int settings_ui_take_redraw(void) {
    if (!g_open || !v2_on()) return 0;
    int key[15] = {g_settings.widescreen, g_settings.scaling, g_settings.field_zoom, g_settings.battle_full, g_settings.battle_lower,
                   g_settings.battle_large, g_settings.dialog_full, g_settings.dialog_lower, g_settings.dialog_large, g_settings.pixel_mode, g_settings.custom_assets, g_settings.font_custom, g_settings.menu_style, settings_language(), v2_pxkey()};
    if (memcmp(key, g_v2_redraw_key, sizeof key)) { memcpy(g_v2_redraw_key, key, sizeof key); g_v2_redraw = 1; }
    int r = g_v2_redraw;
    g_v2_redraw = 0;
    if (r) v2_capture();  /* this frame's picture, drawn with these settings */
    return r;
}
static int v2_battle_row(int r) {
    int c = r - R_PXSRC0 + 1;
    return r >= R_PXSRC0 && r <= R_PXSRC_LAST && (c == PXC_BATTLECHR || c == PXC_MON || c == PXC_BTLBG || c == PXC_EFFECT);
}
/* owner 12-20: a row the current scene can't show uses a picture saved from the player's own play (savedpics.c). The Battle backgrounds
 * row outside a battle: the last battle, drawn twice when it was saved (background in pixel art / in 1.2.0), so the swap is exact.
 * M's RP5 pass 12-20: the other battle art rows (Party in battle, Monsters, Effects) before any battle of this run (no replay, the title
 * screen): that saved battle too, rather than the live title (v2_mini tries the replay first) */
static const char *v2_saved_name(void) {
    if (v2_battle_row(g_sel) && padui_scene() != 4)
        return g_settings.pix_src[PXC_BTLBG] == PXS_ORIG ? "battle-orig" : "battle";
    return NULL;
}
static struct { char name[16]; int64_t mt; uint8_t *px; int w, h; } g_v2_sv;
static void v2_px_draw(ov_canvas *c, const uint8_t *px, int W, int H, float bx, float by, float bw, float bh);
/* ORCH 12-20 (the draw-list replay): a battle art row outside a battle: the last battle of this run, drawn again with today's art */
static int v2_replay_draw(ov_canvas *c, float bx, float by, float bw, float bh) {
    if (!v2_battle_row(g_sel) || padui_scene() == 4) return 0;
    int key = (int)(src_hash() >> 13) * 2 + g_settings.pixel_mode, w, h;  /* (19 bits, 1, then 11 below) */
    for (int i = 1; i < PXC_COUNT; i++) key = key * 2 + (g_settings.pix_src[i] == PXS_ORIG);
    key = key * 2 + (g_settings.pix_src[PXC_BTLBG] == PXS_ORIG || !g_settings.pixel_mode);  /* bit 0: the kept frame (savedpics_menu_frame) */
    const uint8_t *px = savedpics_replay(key, &w, &h);
    if (!px) return 0;
    v2_px_draw(c, px, w, h, bx, by, bw, bh);
    return 1;
}
static int v2_saved_draw(ov_canvas *c, const char *name, float bx, float by, float bw, float bh) {
    char path[1300];
    SDL_PathInfo pi;
    if (!savedpics_path(name, path, sizeof path) || !SDL_GetPathInfo(path, &pi)) return 0;
    if (strcmp(g_v2_sv.name, name) || g_v2_sv.mt != (int64_t)pi.modify_time || !g_v2_sv.px) {
        int n;
        if (g_v2_sv.px) stbi_image_free(g_v2_sv.px);
        size_t len = 0;
        void *file = SDL_LoadFile(path, &len);  /* (stb is built without stdio) */
        g_v2_sv.px = file ? stbi_load_from_memory(file, (int)len, &g_v2_sv.w, &g_v2_sv.h, &n, 4) : NULL;
        SDL_free(file);
        snprintf(g_v2_sv.name, sizeof g_v2_sv.name, "%s", name);
        g_v2_sv.mt = (int64_t)pi.modify_time;
        if (!g_v2_sv.px) return 0;
    }
    v2_px_draw(c, g_v2_sv.px, g_v2_sv.w, g_v2_sv.h, bx, by, bw, bh);
    return 1;
}
static void v2_px_draw(ov_canvas *c, const uint8_t *px, int W, int H, float bx, float by, float bw, float bh) {
    const float k = g_v2_k, fr = 3;
    float f = fminf((bw - 2 * fr) / W, (bh - 2 * fr) / H), cx = bx + bw / 2, top = by + (bh - H * f) / 2;
    bp_rect(cx - W * f / 2 - fr, top - fr, W * f + 2 * fr, H * f + 2 * fr, 0, V2_WHITE, V2_WHITE, 1);
    int pw = (int)(W * f * k + .5f), ph = (int)(H * f * k + .5f), X0 = (int)(g_v2_ox + cx * k - pw / 2.f + .5f), Y0 = (int)(g_v2_oy + top * k + .5f);
    for (int y = 0; y < ph; y++) {
        int cy = Y0 + y, sy = (int)((y + .5f) * H / ph);
        if (cy < 0 || cy >= c->h) continue;
        for (int x = 0; x < pw; x++) {
            int cxp = X0 + x, sx = (int)((x + .5f) * W / pw);
            if (cxp < 0 || cxp >= c->w) continue;
            memcpy(c->px + ((size_t)cy * c->w + cxp) * 4, px + ((size_t)sy * W + sx) * 4, 4);
        }
    }
}
/* the picture in a box (page units): the window's shape fitted in it, centred, in a white frame */
static void v2_mini(ov_canvas *c, float bx, float by, float bw, float bh) {
    if (v2_winprev_draw(c, bx, by, bw, bh)) return;
    if (v2_replay_draw(c, bx, by, bw, bh)) return;
    { const char *sv = v2_saved_name(); if (sv && v2_saved_draw(c, sv, bx, by, bw, bh)) return; }
    int W = g_pix_w, H = g_pix_h, cw, ch, serial;
    const uint8_t *cap = gl1_capture(&cw, &ch, &serial);
    if (W <= 0 || H <= 0) return;
    const float k = g_v2_k, fr = 3;
    float f = fminf((bw - 2 * fr) / W, (bh - 2 * fr) / H), cx = bx + bw / 2, top = by + (bh - H * f) / 2;
    bp_rect(cx - W * f / 2 - fr, top - fr, W * f + 2 * fr, H * f + 2 * fr, 0, V2_WHITE, V2_WHITE, 1);  /* the frame */
    bp_rect(cx - W * f / 2, top, W * f, H * f, 0, V2C(0, 0, 0), V2C(0, 0, 0), 1);
    if (!cap || cw != W || ch != H) return;
    int pw = (int)(W * f * k + .5f), ph = (int)(H * f * k + .5f), X0 = (int)(g_v2_ox + cx * k - pw / 2.f + .5f), Y0 = (int)(g_v2_oy + top * k + .5f);
    int key[6] = {g_settings.widescreen, g_settings.scaling, g_settings.field_zoom, g_settings.pixel_mode, W, H};
    if (!g_v2_pv.px || g_v2_pv.w != pw || g_v2_pv.h != ph || g_v2_pv.serial != serial || memcmp(key, g_v2_pv.key, sizeof key)) {
        free(g_v2_pv.px);
        g_v2_pv.px = malloc((size_t)pw * ph * 4);
        if (!g_v2_pv.px) return;
        g_v2_pv.w = pw; g_v2_pv.h = ph; g_v2_pv.serial = serial; memcpy(g_v2_pv.key, key, sizeof key);
        v2_geo n = v2_geo_of(&g_settings, W, H), o = v2_geo_of(&g_v2_cap_set, W, H);
        float un = n.s / n.zf, uo = o.s / o.zf;  /* window pixels per game unit: chosen, copy */
        float step = (float)W / pw;              /* window pixels per box pixel */
        for (int y = 0; y < ph; y++) {
            for (int x = 0; x < pw; x++) {
                uint8_t *d = g_v2_pv.px + ((size_t)y * pw + x) * 4;
                float wx = (x + .5f) * step, wy = (y + .5f) * step;  /* the window point in the chosen layout */
                if (fabsf(wx - W / 2.f) > n.vw / 2 || fabsf(wy - H / 2.f) > n.vh / 2) { d[0] = d[1] = d[2] = 0; d[3] = 255; continue; }  /* bars */
                float gx = (wx - W / 2.f) / un, gy = (wy - H / 2.f) / un;  /* game units from the centre */
                float sx = W / 2.f + gx * uo, sy = H / 2.f + gy * uo, r = step * uo / un / 2;  /* the copy's point and footprint */
                if (fabsf(sx - W / 2.f) > o.vw / 2 || fabsf(sy - H / 2.f) > o.vh / 2) { d[0] = 14; d[1] = 16; d[2] = 30; d[3] = 255; continue; }
                int x0 = (int)(sx - r), x1 = (int)(sx + r), y0 = (int)(sy - r), y1 = (int)(sy + r), n2 = 0;
                if (x1 < x0) x1 = x0;
                if (y1 < y0) y1 = y0;
                unsigned acc[3] = {0, 0, 0};
                for (int yy = y0; yy <= y1; yy += 1 + (y1 - y0) / 4)
                    for (int xx = x0; xx <= x1; xx += 1 + (x1 - x0) / 4) {
                        int qx = xx < 0 ? 0 : xx >= W ? W - 1 : xx, qy = yy < 0 ? 0 : yy >= H ? H - 1 : yy;
                        const uint8_t *q = cap + ((size_t)qy * W + qx) * 4;
                        acc[0] += q[0]; acc[1] += q[1]; acc[2] += q[2]; n2++;
                    }
                d[0] = (uint8_t)(acc[0] / n2); d[1] = (uint8_t)(acc[1] / n2); d[2] = (uint8_t)(acc[2] / n2); d[3] = 255;
            }
        }
    }
    for (int y = 0; y < ph; y++) {
        int cy = Y0 + y;
        if (cy < 0 || cy >= c->h) continue;
        int x0 = X0 < 0 ? -X0 : 0, x1 = X0 + pw > c->w ? c->w - X0 : pw;
        if (x1 > x0) memcpy(c->px + ((size_t)cy * c->w + X0 + x0) * 4, g_v2_pv.px + ((size_t)y * pw + x0) * 4, (size_t)(x1 - x0) * 4);
    }
}

/* over either layout: a pop-up, the Yes / No window, the large preview (not cached: they change) */
static void v2_overlays(ov_canvas *c, int w, int h, int pv) {
    float k = g_v2_k;
    /* a pop-up over the menu (not cached: its rows change) */
    if (g_v2_pop) {
        const int *pr = k_pops[g_v2_pop].rows;
        int n = 0;
        while (pr[n] >= 0) n++;
        const float pw = 1100, rh = 56, sample = g_v2_pop == 1 ? 110 : 0, ph = 160 + n * rh + sample + 40, px = (1920 - pw) / 2, py = (1030 - ph) / 2;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2_window(c, px, py, pw, ph);
        bp_text_box(px, py + 20, pw, 92, k_pops[g_v2_pop].title, 44, V2_WHITE);
        bp_rect(px + 60, py + 112, pw - 120, 2, 0, V2_LINE, V2_LINE, 1);
        for (int i = 0; i < n; i++) v2_row_at(pr[i], px, pw, py + 132 + i * rh, rh, pr[i] == g_sel);
        if (sample) v2_swatch(px + pw / 2 - 160, py + 140 + n * rh + 10, 320, sample - 30);  /* the colour as the menus show it */
    }

    if (g_v2_cf) {  /* the Yes / No window */
        char q[200], v[96];
        if (g_v2_cf == R_QUIT) snprintf(q, sizeof q, "Quit the game?");
        else if (g_v2_cf == R_REMOVE) snprintf(q, sizeof q, "Remove the %s game files?", datadir_version_name((ffd_ver_t)other_version()));
        else if (g_v2_cf == R_CUSTRM) rmset_question(q, sizeof q);
        else if (g_v2_cf == R_KEEPRM) snprintf(q, sizeof q, "Remove the kept download?");
        else { row_value(R_RESTORE, v, sizeof v); snprintf(q, sizeof q, "Restore the backup %s?", v); }
        const float pw = 960, ph = 320, px = (1920 - pw) / 2, py = (1030 - ph) / 2;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2_window(c, px, py, pw, ph);
        float z = 44;
        while (z > 26 && bp_text_width(q, z) > pw - 120) z -= 1;
        bp_text_box(px, py + 40, pw, 120, q, z, V2_WHITE);
        static const char *const ans[2] = {"No", "Yes"};
        memset(g_v2_cf_rect, 0, sizeof g_v2_cf_rect);
        for (int i = 0; i < 2; i++) {
            float bx = px + pw / 2 + (i ? 30 : -30 - 260), by = py + 172;  /* each answer centred in its half's box, the hand tight at its left */
            bp_text_box(bx, by, 260, 76, ans[i], 44, i == g_v2_cf_yes ? V2_WHITE : V2_SOFT);
            if (i == g_v2_cf_yes) bp_hand(bx + 130 - bp_text_width(ans[i], 44) / 2 - 8, by + 38, .85f);
            int *cr = g_v2_cf_rect[i];
            cr[0] = (int)(g_v2_ox + bx * k); cr[1] = (int)(g_v2_oy + by * k); cr[2] = (int)(260 * k); cr[3] = (int)(76 * k);
        }
    }

    if (g_v2_big && pv) {  /* X held (owner 12-20): the preview large over the menu, still following Left / Right */
        ov_fill(c, 0, 0, w, h, 0xC0100806u);
        v2_mini(c, 160, 60, 1600, 920);
    }
}
/* B ANDROID-SETTINGS-B.md 4: the page (1920 x 1080 units) fitted and centred inside the window's safe area (cutouts, gesture insets);
 * the backdrop still fills the window. TEST: FFD_TEST_SAFE_INSET=l,t,r,b (window pixels) as an inset on the desktop */
static int g_v2_lift;
static void v2_fit(int w, int h) {
    float l = 0, t = 0, r = 0, b = 0;
    int n = 0;
    SDL_Window **ws = SDL_GetWindows(&n);
    if (ws && n > 0) {
        SDL_Rect sa;
        int ww = 0, wh = 0;
        SDL_GetWindowSize(ws[0], &ww, &wh);
        if (ww > 0 && wh > 0 && SDL_GetWindowSafeArea(ws[0], &sa) && sa.w > 0 && sa.h > 0) {
            float kx = (float)w / ww, ky = (float)h / wh;
            l = sa.x * kx; t = sa.y * ky; r = (ww - sa.x - sa.w) * kx; b = (wh - sa.y - sa.h) * ky;
        }
        const char *e = test_getenv("FFD_TEST_SAFE_INSET");
        int il, it, ir, ib;
        if (e && sscanf(e, "%d,%d,%d,%d", &il, &it, &ir, &ib) == 4 && ww > 0 && wh > 0) {
            float kx = (float)w / ww, ky = (float)h / wh;
            l = fmaxf(l, il * kx); t = fmaxf(t, it * ky); r = fmaxf(r, ir * kx); b = fmaxf(b, ib * ky);
        }
    }
    SDL_free(ws);
    l = fmaxf(l, 0); t = fmaxf(t, 0); r = fmaxf(r, 0); b = fmaxf(b, 0);
    float aw = w - l - r, ah = h - t - b;
    if (aw < w * .5f || ah < h * .5f) { l = t = 0; aw = (float)w; ah = (float)h; }  /* a nonsense inset: the whole window */
    float k = aw / 1920 < ah / 1080 ? aw / 1920 : ah / 1080;
    g_v2_k = k; g_v2_ox = l + (aw - 1920 * k) / 2; g_v2_oy = t + (ah - 1080 * k) / 2;
    g_v2_lift = (int)(b + .5f);  /* the desktop layout's key line (bp_keys_z) above the inset */
    static ov_canvas none;
    bp_view(&none, k, g_v2_ox, g_v2_oy);  /* 12-22: texts are measured (v2_help_fit) before the canvas is set up: with this scale, not the last page's */
}
#include "settings_touch.inc"  /* step 9: the touch layout */
#include "settings_winprev.inc"  /* owner 12-20: the window rows' drawn Preview */
static int g_v2d_stale = 1;  /* the touch layout drew since (they share g_v2_cat_rect): the desktop layout draws again */
static void v2_draw(int w, int h) {
    v2_note_row();  /* the row each category is left on (v2_set_cat) */
    if (v2t_on()) { g_v2d_stale = 1; v2t_draw(w, h); return; }
    g_v2t_stale = 1;
    static ov_canvas base, cv;
    static int bw, bh, bc = -1, bs = -1, bp = -1;
    v2_fit(w, h);
    float k = g_v2_k;
    static float box, boy;
    if (box != g_v2_ox || boy != g_v2_oy) { box = g_v2_ox; boy = g_v2_oy; bw = 0; }  /* the safe area moved: draw the windows again */
    if (!g_v2_pop && !g_v2_cf && g_v2_left < NCATS) {  /* a row that went away (Remove custom assets): the category's first row */
        int l[V2_NG * V2_NR], n = v2_rows(g_v2_cat, l), i = 0;
        while (i < n && l[i] != g_sel) i++;
        if (i == n && n) select_row(l[0]);
    }
    int pv = g_v2_col == 1 && !g_v2_pop && !g_v2_cf && v2_has_preview(g_sel);  /* this row has a preview: the Preview window */
    if (!pv) g_v2_big = 0;
    const char *hs = g_v2_pop || g_v2_col == 1 || g_v2_left >= NCATS ? row_help(g_sel) : k_cats[g_v2_cat].help;
    if ((g_v2_pop || g_v2_col == 1) && row_value_help(g_sel)) hs = row_value_help(g_sel);  /* owner 12-20: the highlighted value's help */
    if (!hs) hs = "";
    char note[160];
    note[0] = 0;
    {
        int want = settings_language();
        if (g_host.choose_version && g_version != g_host.running_version) snprintf(note, sizeof note, "Restart the game to play version %s.", datadir_version_name((ffd_ver_t)g_version));
        else if (g_host.lang_now ? g_host.lang_now() == -2 : want != g_boot_lang)
            snprintf(note, sizeof note, g_host.lang_now ? "%s: once the battle, message or event ends." : "Restart the game to play in %s.", k_lang_names[settings_lang_index(want)]);
        else if ((g_host.features & SHF_WS_RESTART) && g_settings.widescreen != g_boot_ws) snprintf(note, sizeof note, "Restart the game to apply the widescreen change.");
        else if (g_v2_cat == V2_PIXEL_CAT && (pk_running() || pk_failed())) keep_note(note, sizeof note);
        else if (g_v2_col == 1 && !v2_has_preview(g_sel) && !row_off(g_sel)) v2_window_note(g_sel, note, sizeof note);  /* no picture yet */
    }
    /* Fable 12-20 (menu fps, owner: 60 -> 30): the page is drawn again only when something it shows changed, else last time's picture is
     * shown without an upload (as the touch layout, v2t_key) */
#ifndef __ANDROID__
    const int kstyle = g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style();
#else
    const int kstyle = ctrlui_pad_style();
#endif
    {
        struct { unsigned in, sig; int w, h, st, fg, ser, sg, wg, pop, cf, cfy, sel, cat, col, left, big, peek, pv, style, lift; float ox, oy; settings_t set; } key;
        memset(&key, 0, sizeof key);
        int cw, ch;
        key.in = g_ui_inputs; key.w = w; key.h = h; key.st = v2_style_now(); key.fg = font_gen * 2 + font_menu; gl1_capture(&cw, &ch, &key.ser);
        key.sg = savedpics_gen(); key.wg = g_wp_gen; key.pop = g_v2_pop; key.cf = g_v2_cf; key.cfy = g_v2_cf_yes; key.sel = g_sel; key.cat = g_v2_cat;
        key.col = g_v2_col; key.left = g_v2_left; key.big = g_v2_big; key.peek = g_v2_peek; key.pv = pv; key.style = kstyle; key.lift = g_v2_lift;
        key.ox = g_v2_ox; key.oy = g_v2_oy;
        memcpy(&key.set, &g_settings, sizeof g_settings);
        unsigned hsh = 2166136261u;
#define V2D_SIG(str) do { const char *s_ = (str); for (; s_ && *s_; s_++) hsh = (hsh ^ (unsigned char)*s_) * 16777619u; hsh = (hsh ^ 0xff) * 16777619u; } while (0)
        V2D_SIG(hs); V2D_SIG(note); V2D_SIG(pv ? v2_pv_note() : ""); V2D_SIG(row_label(R_BACK)); V2D_SIG(row_label(R_QUIT));
        {
            int l[V2_NG * V2_NR], n = v2_rows(g_v2_cat, l);
            for (int i = 0; i < n; i++) {
                char v[96] = "";
                if (value_row(l[i])) row_value(l[i], v, sizeof v);
                V2D_SIG(row_label(l[i])); V2D_SIG(v); V2D_SIG(row_off(l[i]) ? "off" : "on");
            }
        }
        for (int i = 0; g_v2_pop && k_pops[g_v2_pop].rows[i] >= 0; i++) { char v[96] = ""; int r = k_pops[g_v2_pop].rows[i]; if (value_row(r)) row_value(r, v, sizeof v); V2D_SIG(row_label(r)); V2D_SIG(v); }
#undef V2D_SIG
        key.sig = hsh;
        static unsigned char last[sizeof key];
        if (!g_v2d_stale && cv.px && cv.w == w && cv.h == h && !memcmp(last, &key, sizeof key)) { gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 2, 0); return; }
        memcpy(last, &key, sizeof key);
        g_v2d_stale = 0;
    }
    /* the help's fit: the Preview window's text column (6 lines from 128 to the window's bottom, the note under them; the generic note goes
     * first when space is short); the help window grows up to 4 lines (the rows' window gets shorter) */
    char hl[6][640];
    float hz = 31;
    int hn, shownote = 1, hlines;
    float HYv = HY, HHv = HH;
    if (pv) {
        hn = v2_help_fit(hs, 31, 24, BOXX - PX - 48 - 40, note[0] ? 4 : 5, hl, &hz);  /* with the note: 4 lines above it */
        if (!hn && !note[0]) { shownote = 0; hn = v2_help_fit(hs, 31, 24, BOXX - PX - 48 - 40, 6, hl, &hz); }
        if (!hn) { int cut; hz = 24; hn = v2_wrap_n(hs, 24, BOXX - PX - 48 - 40, hl, 6, &cut); shownote = 0; }
    } else {
        hn = v2_help_fit(hs, 31, 28, HW - 96, note[0] ? 1 : 2, hl, &hz);  /* a line more (the window grows) before a size below 28 */
        if (!hn) hn = v2_help_fit(hs, 31, 28, HW - 96, note[0] ? 2 : 3, hl, &hz);
        if (!hn) hn = v2_help_fit(hs, 31, 24, HW - 96, 4, hl, &hz);
        if (!hn) { int cut; hz = 24; hn = v2_wrap_n(hs, 24, HW - 96, hl, 4, &cut); }
        hlines = hn + (note[0] != 0);
        if (hlines > 2) { HHv = 40 + hlines * (hz + 10) + 20; HYv = HY + HH - HHv; }
    }
    float RH = pv ? RH_P : RH_H - (HY - HYv);
    static float bhy = -1;
    static int bgen = -1;
    if (bw != w || bh != h || bc != g_settings.window_color || bs != v2_style_now() || bp != pv || bhy != HYv || bgen != font_gen * 2 + font_menu) {  /* the windows: drawn once, copied every frame */
        ov_begin(&base, w, h, 0xB4220E0Bu);  /* the mockup's dark background: the game dimmed under navy (with the host's own dim) */
        bp_view(&base, k, g_v2_ox, g_v2_oy);
        v2_window(&base, TX, TY, TW, TH);  /* owner 12-19: the menu colour (live while the sliders move) and the menu style */
        v2_window(&base, LX, LY, LW, LH);
        v2_window(&base, RX, RY, RW, RH);
        if (pv) v2_window(&base, PX, PY, PW, PH);
        else v2_window(&base, HX, HYv, HW, HHv);
        bw = w; bh = h; bc = g_settings.window_color; bs = v2_style_now(); bp = pv; bhy = HYv; bgen = font_gen * 2 + font_menu;
    }
    ov_begin(&cv, w, h, 0);
    memcpy(cv.px, base.px, (size_t)w * h * 4);
    bp_view(&cv, k, g_v2_ox, g_v2_oy);
    for (int r = 0; r < R_COUNT; r++) { memset(g_row_rect[r], 0, sizeof g_row_rect[r]); memset(g_left_rect[r], 0, sizeof g_left_rect[r]); memset(g_right_rect[r], 0, sizeof g_right_rect[r]); }
    memset(g_v2_cat_rect, 0, sizeof g_v2_cat_rect);

    /* right: the title window; the categories, a line, Back / Quit. The hand marks the category shown (the cursor while they have the focus) */
    bp_text_box(TX, TY, TW, TH, "Settings", 53, V2_WHITE);
    float y = LY + 80;  /* M's recheck 2: rows 60 apart (were 62) and a little higher, so Quit's descenders clear the window's bottom frame */
    for (int c = 0; c < NCATS; c++) {
        if (!v2_cat_shown(c)) continue;
        int cur = c == g_v2_cat;
        float cz = 36;
        while (cz > 24 && bp_text_width(k_cats[c].name, cz) > LW - 94 - 24) cz -= 1;  /* (a wider font: the imported pixel font) */
        bp_text_vc(LX + 94, y - 44, 62, k_cats[c].name, cz, V2_WHITE, 0);
        if ((g_v2_col == 0 && g_v2_left == c) || (g_v2_col == 1 && cur)) bp_hand(LX + 86, y - 13, .8f);
        int *cr = g_v2_cat_rect[c];
        cr[0] = (int)(g_v2_ox + (LX + 20) * k); cr[1] = (int)(g_v2_oy + (y - 43) * k); cr[2] = (int)((LW - 40) * k); cr[3] = (int)(60 * k);
        y += 60;
    }
    bp_rect(LX + 38, LY + 586, LW - 76, 2, 0, V2_LINE, V2_LINE, 1);
    for (int i = 0; i < 2; i++) {
        int r = i ? R_QUIT : R_BACK;
        float by = LY + 642 + 60 * i;
        float bz = 36;
        while (bz > 24 && bp_text_width(row_label(r), bz) > LW - 94 - 24) bz -= 1;  /* (the imported pixel font is wider) */
        bp_text_vc(LX + 94, by - 44, 62, row_label(r), bz, r == R_QUIT && g_quit_armed ? V2_ARMED : V2_WHITE, 0);
        if (g_v2_col == 0 && g_v2_left == NCATS + i) bp_hand(LX + 86, by - 13, .8f);
        int *rr = g_row_rect[r];
        rr[0] = (int)(g_v2_ox + (LX + 20) * k); rr[1] = (int)(g_v2_oy + (by - 43) * k); rr[2] = (int)((LW - 40) * k); rr[3] = (int)(60 * k);
    }

    /* left: the category's name, a line, its groups and rows, scrolled so that the selected row shows (a down / up arrow when more) */
    bp_text_box(RX, RY + 8, RW, 84, k_cats[g_v2_cat].name, 46, V2_WHITE);
    bp_rect(RX + 48, RY + 92, RW - 96, 2, 0, V2_LINE, V2_LINE, 1);
    {
        const float top = RY + 96, avail = RH - 96 - 34, rh = pv ? 50 : 52;
        struct { int row; const char *head; } it[V2_NG * (V2_NR + 1)];
        int ni = 0;
        const v2_cat_t *C = &k_cats[g_v2_cat];
        for (int g = 0; g < V2_NG && C->g[g].name; g++) {
            int first = 1;
            for (int i = 0; i < V2_NR && C->g[g].rows[i] >= 0; i++) {
                if (!row_visible(C->g[g].rows[i])) continue;
                if (first && C->g[g].name[0]) { it[ni].row = -1; it[ni++].head = C->g[g].name; }
                first = 0;
                it[ni].row = C->g[g].rows[i]; it[ni++].head = NULL;
            }
        }
        /* a heading takes 46 units, 52 after a group (the mockup's gap); when the rows do not all fit, the selected row's group starts at the top */
        float tot = 0, sely = 0, groupy = 0, hy = 0;
        for (int i = 0; i < ni; i++) {
            if (it[i].row < 0) hy = tot;
            if (it[i].row == g_sel) { sely = tot; groupy = hy; }
            tot += it[i].row < 0 ? (i ? 52 : 46) : rh;
        }
        static float scroll;
        if (tot <= avail) scroll = 0;
        else {
            scroll = groupy;
            if (sely + rh - scroll > avail) scroll = sely + rh - avail;
            if (scroll < 0) scroll = 0;
            if (scroll > tot - avail) scroll = tot - avail;
        }
        float yy = top - scroll;
        for (int i = 0; i < ni; i++) {
            float ih = it[i].row < 0 ? (i ? 52 : 46) : rh;
            if (yy >= top - 1 && yy + ih <= top + avail + 1) {
                if (it[i].row < 0) bp_text(RX + 68, yy + ih - 6, it[i].head, 27, V2_GROUP, 0);
                else v2_row_at(it[i].row, RX, RW, yy, rh, g_v2_col == 1 && !g_v2_pop && it[i].row == g_sel);
            }
            yy += ih;
        }
        if (scroll < tot - avail - .5f) v2_arrow_ud(RX + RW / 2, RY + RH - 30, 1);
    }

    /* below: the Preview window (help left, the real picture right) or the help window; a note that needs a restart */
    {
        float pitch = hz + 11, last, g_hb = 0, g_nt = 0, g_wb = 0;  /* TEST numbers: help bottom, note top (0 none), window bottom */
        if (pv) {
            bp_text(PX + 48, PY + 58, "Preview", 28, V2_GROUP, 0);
            for (int i = 0; i < hn; i++) bp_text(PX + 48, PY + 128 + pitch * i, hl[i], hz, V2_WHITE, 0);
            last = PY + 128 + pitch * (hn - 1);
            float ny = PY + 318 > last + 52 ? PY + 318 : last + 52;  /* the note: its own place, or a clear gap under the help */
            g_hb = last + hz * .3f; g_wb = PY + PH;
            if (shownote && ny <= PY + PH - 30) g_nt = ny - 25 * .8f;
            if (shownote && ny <= PY + PH - 30) {  /* one line left of the picture: a long note steps down in size */
                const char *nt = note[0] ? note : v2_pv_note();
                float nz = 25;
                while (nz > 19 && bp_text_width(nt, nz) > BOXX - 20 - (PX + 48)) nz -= 1;
                bp_text(PX + 48, ny, nt, nz, note[0] ? V2_NOTE : V2_SOFT, 0);
            }
            else if (shownote) shownote = 0;
            if (!g_v2_big) v2_mini(&cv, BOXX, BOXY, BOXW, BOXH);
        } else {
            int lines = hn + (note[0] != 0);
            float y0 = HYv + (HHv - lines * pitch) / 2 + hz * .8f;
            for (int i = 0; i < hn; i++) bp_text(HX + 48, y0 + pitch * i, hl[i], hz, V2_WHITE, 0);
            if (note[0]) bp_text(HX + 48, y0 + pitch * hn, note, hz, V2_NOTE, 0);
            g_hb = y0 + pitch * (hn - 1) + hz * .3f; g_nt = note[0] ? y0 + pitch * hn - hz * .8f : 0; g_wb = HYv + HHv;
        }
        if (test_getenv("FFD_SETTINGS_LOG")) {  /* TEST: every row the hand reaches once (the navigation pass) with its help fit; help that does not fit */
            static int seen[R_COUNT], cutl[R_COUNT];
            int fit = 1;
            { int c2; char t[6][640]; v2_wrap_n(hs, hz, pv ? BOXX - PX - 48 - 40 : HW - 96, t, 6, &c2); fit = !c2 && hn <= 6; for (int i = 0; i < hn; i++) if (bp_text_width(hl[i], hz) > (pv ? BOXX - PX - 48 - 40 : HW - 96) + 1) fit = 0; }
            if ((g_nt && g_nt <= g_hb) || (g_nt ? g_nt : g_hb) >= g_wb - 8) fit = 0;  /* overlap / clip: help bottom < note top < window bottom */
            if (g_v2_col == 1 && g_sel >= 0 && g_sel < R_COUNT && !seen[g_sel]++)
                rt_log("settings: row reached: %s / %s (help %s: size %.0f, %d lines, note %s; help bottom %.0f, note top %.0f, window bottom %.0f)\n",
                       k_cats[g_v2_cat].name, row_label(g_sel), pv ? "preview" : "window", hz, hn, pv ? (shownote ? "shown" : "dropped") : note[0] ? "shown" : "none", g_hb, g_nt, g_wb);
            if (!fit && g_sel >= 0 && g_sel < R_COUNT && !cutl[g_sel]++) rt_log("settings: help cut: %s (%zu characters)\n", row_label(g_sel), strlen(hs));
        }
    }

    v2_overlays(&cv, w, h, pv);

    /* the key bar: what the player used last (pad buttons or keys), the mockup's words */
    const int style = kstyle;
    g_bp_keys_lift = g_v2_lift;
    if (g_v2_pop || g_v2_cf) { static const int pb[3] = {OVG_DPAD_UD, OVG_A, OVG_B}; const char *const pl[3] = {"Select", "Choose", g_v2_cf ? "No" : "Close"}; bp_keys_z(&cv, k, style, pb, pl, 3, 27); }
    else if (g_v2_col == 0) { static const int b0[6] = {OVG_DPAD_UD, OVG_L, OVG_R, OVG_Y, OVG_A, OVG_B}; const char *const l0[6] = {"Select", "", "Category", "Hold: see the game", "Open", "Close"}; bp_keys_z(&cv, k, style, b0, l0, 6, 27); }
    else if (pv) { static const int b1[7] = {OVG_DPAD_UD, OVG_DPAD_LR, OVG_L, OVG_R, OVG_X, OVG_A, OVG_B}; const char *const l1[7] = {"Select", "Change", "", "Category", "Hold: larger preview", "Choose", "Back"}; bp_keys_z(&cv, k, style, b1, l1, 7, 27); }
    else { static const int b2[7] = {OVG_DPAD_UD, OVG_DPAD_LR, OVG_L, OVG_R, OVG_Y, OVG_A, OVG_B}; const char *const l2[7] = {"Select", "Change", "", "Category", "Hold: see the game", "Choose", "Back"}; bp_keys_z(&cv, k, style, b2, l2, 7, 27); }
    g_bp_keys_lift = 0;  /* (the remap page's old draw places its own) */
    gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 2, 1);
}
