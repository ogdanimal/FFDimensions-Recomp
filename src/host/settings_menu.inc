/* The new settings menu (owner 12-19, docs/SETTINGS-BUILD.md step 2), included at the end of settings_ui.c: it draws and steers the same
 * rows (row_visible / row_label / row_value / row_help / change) in three windows of the first-start look: the categories on the right
 * (owner 12-22: as the main menu's commands), the chosen category's groups on the left, one help window below, the key line at the bottom. The default since 12-20 (owner);
 * FFD_SETTINGS_V2=0 brings back the old tabbed menu in test builds only (v2_on). Page units: a 1920 x 1080 page scaled to the window (bp_view), as the first start. */

#define V2_NG 8
#define V2_NR 12
typedef struct { const char *name; int rows[V2_NR]; } v2_group_t;  /* name NULL = unused, "" = no heading; rows end with -1 */
typedef struct { const char *name, *help; v2_group_t g[V2_NG]; } v2_cat_t;
/* B ANDROID-SETTINGS (W 12-20): on Android the group holds only Frame rate and Low latency (the window rows are desktop-only) */
#ifdef __ANDROID__
#define V2_SCREEN_GROUP "Screen"
#define V2_DISPLAY_HELP "The screen and the picture."
#define V2_SCREEN_ROWS R_MODE, R_SIZE, R_FPS, R_VSYNC, R_LOWLAT, R_PAUSE  /* (no window rows there: the last row of Screen) */
#else
#define V2_SCREEN_GROUP "Window"
#define V2_DISPLAY_HELP "The window and the picture."
#define V2_SCREEN_ROWS R_MODE, R_SIZE, R_PAUSE, R_FPS, R_VSYNC, R_LOWLAT
#endif
static const v2_cat_t k_cats[] = {  /* SETTINGS-REDESIGN-DRAFT.md: every existing row (R_CUSTIMP is gone: one import); owner 12-23: Gameplay is part of Game (8 categories) */
    {"Game", "Version, language, ways to play, challenge and rewards.",
     {{"", {R_TITLE, R_VER, R_LANG, R_FOLLY, R_RUNCODE, -1}}, {"Challenge", {R_DIFF, R_FOLLOW, R_LVCAP, R_ENC, R_BSPEED, R_RUN, -1}},
      {"Rewards", {R_EXP, R_GIL, R_JP, R_DROPRATE, R_STEALRATE, R_JOBPTS, -1}}, {"Help", {R_INVINCIBLE, R_ANYJOB, R_CHEATS, -1}}, {"Updates", {R_UPD, R_UPDNOW, R_UPDPAGE, R_UPDNEWS, -1}}}},
    {"Saves & Data", "Save backups, importing and exporting saves, the game files and the data folder.",
     {{"Saves", {R_SAVEANY, R_RESTORE, R_SAVEIMP, R_SAVEEXP, -1}}, {"Game files", {R_IMPORT, R_REMOVE, -1}}, {"Data", {R_DATADIR, R_SHORTCUT, R_LOGDIR, -1}}}},
    /* owner 12-25: "Pause in background" is a display matter: after Window mode and Window size; on Android the last row of Screen */
    {"Display", V2_DISPLAY_HELP, {{V2_SCREEN_GROUP, {V2_SCREEN_ROWS, -1}}, {"Picture", {R_WS, R_SCALING, R_FZOOM, -1}}}},
    {"Graphics", "Filters, supersampling, the art upscaler and motion smoothing.", {{"", {R_FILTER, R_SS, R_POST, R_UPSCALE, R_MOTION, -1}}}},
    {"Pixel Mode", "Classic pixel art, the menu style and the font.",
     {{"", {R_PIXEL, R_PXPRESET, R_PXCUST, R_PIXIMP, R_PXRM, -1}},
      {"Rules", {R_PXMISSING, R_PXGRID, R_PXZOOM, R_PXPERFECT, R_PXCOLOURS, R_PXVARIANTS, -1}},
      {"Look", {R_MSTYLE, R_FONT, -1}}}},
    {"Interface", "The controller look, the menu colour, the turn marker, the battle and dialog windows, the portraits, the mini map and the bestiary.",
     {{"Look", {R_CUI, R_GLYPH, R_WINPOP, -1}}, {"Battle", {R_TURNMARK, -1}}, {"Battle windows", {R_BWIDTH, R_BPOS, R_BSIZE, -1}}, {"Dialog windows", {R_MTEXT, R_TNAME, R_DFACES, R_TPLACE, R_THEIGHT, R_DWIDTH, R_DPOS, R_DSIZE, -1}},
      {"Portraits", {R_MFACES, -1}}, {"Mini map", {R_MMPLACE, R_MMSIZE, R_MMAREA, -1}}, {"Bestiary", {R_BSTSHOW, R_BSTNOTE, R_BSTRESET, R_BSTUNDO, -1}}}},  /* (owner 12-31: the rows of talks and of the dialog windows go together; runtime/talkbox.h) */
    {"Controls", "Buttons and keys, fast-forward and the touch controls.",
     {{"Buttons", {R_REMAP, R_DEADZONE, -1}}, {"Fast-forward", {R_FF, R_FFMODE, -1}}, {"Touch", {R_TOUCH, R_TSIZE, R_TMOVE, R_TBATTLE, R_TMENUS, -1}}}},
    {"Sound", "Volume, menu sounds and music.", {{"", {R_VOLUME, R_SOUNDS, R_MUSRES, -1}}}},
};
#define NCATS (int)(sizeof k_cats / sizeof k_cats[0])
#define V2_PIXEL_CAT 4
static int g_v2_mouse;  /* the last thing the player did here was with the mouse */
static int g_v2_cat, g_v2_col, g_v2_left;  /* the category shown; focus 0 = the category window, 1 = the rows; g_v2_left = the category window's cursor: a category, then NCATS + an entry of v2_ends */
static int g_v2_cat_rect[NCATS][4];
/* step 3 (draft "Menu colour: one row, opens the sliders + Reset in a pop-up"; "Cheats in a pop-up, so they can't be pressed by accident"):
 * a centred window over the menu with its own rows; B closes it, back on the row that opened it */
static const struct { const char *title; int rows[6]; } k_pops[] = {{NULL, {-1}}, {"Menu colour", {R_WINR, R_WING, R_WINB, R_WINRESET, -1}},
                                                                     {"Cheats", {R_REFILL, R_ADDGIL, -1}}, {"Remove pixel art", {R_CUSTRM, R_KEEPRM, -1}}};
static void rule_rows_check(void) {  /* TEST builds: a row added to Game or to a pop-up later must be decided in rule_row (settings_ui.c) */
    static int done;
    if (done++ || !test_getenv("FFD_FJ_LOG")) return;
    for (int g = 0; g < V2_NG + 2; g++) {
        const int *l = g < V2_NG ? k_cats[0].g[g].rows : k_pops[g - V2_NG + 1].rows;
        for (int i = 0; (g >= V2_NG || k_cats[0].g[g].name) && l[i] >= 0; i++) rt_log("rule row %d: %d%s\n", l[i], rule_row(l[i]), rule_row(l[i]) < 0 ? " UNDECIDED" : "");
    }
}
static int g_v2_pop, g_v2_pop_from;
static float g_v2_pop_box[4];  /* page units: x, y, w, h */
/* owner 12-20: the four press-twice rows ask in a Yes / No window instead (No preselected; B or a tap outside = No); Yes gives the row its
 * two presses, so each row keeps its own code and its result label */
static const char k_title_ask[] = "Return to the title screen? What you haven't saved is lost.";
static int g_v2_cf, g_v2_cf_yes;  /* the row asking (0 none), the hand on Yes */
static int g_v2_cf_rect[2][4];
/* "More info" (owner 12-24): X (short), or the small "i" for the mouse and the finger, opens a box about the row; X, A, B, Start or a tap anywhere closes it */
#include "settings_more.inc"
static int g_v2_more;  /* the row it is about + 1, 0 none */
static uint64_t g_v2_xt;  /* X is down on a row with a preview since then (ms; 0: no): let go within V2_XHOLD More info, else the larger preview */
static int g_v2_xr;
enum { V2_XHOLD = 300 };
static int v2_more_has(int r) { return r >= 0 && r < R_COUNT && k_row_more[r] != NULL; }
/* the row's text. Import pixel art also offers our pack where this build can download it (B's review 12-24: the box only spoke of the player's own art) */
static const char *v2_more_of(int r, int download) {
    static const char get[] = "Get pixel art into the game.\n"
        "\xe2\x80\xa2 Get our pixel art, from Google Drive\n"
        "\xe2\x80\xa2 Or bring your own: pick a folder or a .zip\n"
        "\xe2\x80\xa2 Old phone game files, pictures and fonts all work\n"
        "\xe2\x80\xa2 Your files are copied.";
    return r == R_PIXIMP && download ? get : k_row_more[r];
}
/* the question of a row that asks before it does something, for both looks. A row asks only if it has one here (v2_confirm_row, v2_cf_open): so none can ask in the
 * words of another (M 12-28: the touch look asked "Restore the backup ..?" and Yes emptied the bestiary). 0 = it doesn't ask */
static int v2_question(int r, char *q, size_t n) {
    char v[96];
    switch (r) {
    case R_QUIT: snprintf(q, n, "Quit the game?"); return 1;
    case R_TITLE: case R_TITLE_B: snprintf(q, n, "%s", k_title_ask); return 1;
    case R_REMOVE: snprintf(q, n, "Remove the %s game files?", datadir_version_name((ffd_ver_t)other_version())); return 1;
    case R_RESTORE: row_value(R_RESTORE, v, sizeof v); snprintf(q, n, "Restore the backup %s?", v); return 1;
    case R_CUSTRM: rmset_question(q, n); return 1;
    case R_KEEPRM: snprintf(q, n, "Remove the kept download?"); return 1;
    case R_BSTRESET: snprintf(q, n, "%s You have found %d of %d. You can undo it.", bst_in_run() ? "Empty this Rift's bestiary?" : "Empty your bestiary?", bst_kept(), bst_count()); return 1;
    default: q[0] = 0; return 0;
    }
}
static int v2_confirm_row(int r) { char q[200]; return v2_question(r, q, sizeof q); }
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
    if (down && g_v2_col == 1 && !g_v2_pop && !g_v2_cf && !g_v2_more && v2_has_preview(g_sel) && px >= BOXX && px < BOXX + BOXW && py >= BOXY && py < BOXY + BOXH) g_v2_big = g_v2_bigpress = 1;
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
static int v2_turn_pics(void) {  /* the two close views of the last battle (savedpics.c turn_take) */
    static int have = -1, age;
    if (have < 0 || age++ >= 60) { char p[1300]; age = 0; have = savedpics_path("turn-side", p, sizeof p) && savedpics_path("turn-above", p, sizeof p); }
    return have;
}
static int ex_talk_row(int r) { return r == R_TNAME || r == R_DFACES || r == R_TPLACE || r == R_THEIGHT || r == R_MTEXT; }  /* the rows of runtime/talkbox.h, in the group "Dialog windows" */
static int v2_has_preview(int r) {
    if (!v2_preview_row(r)) return 0;
    if (r == R_TURNMARK) return v2_turn_pics();
    if (r == R_MMPLACE || r == R_MMSIZE || r == R_MMAREA) return !row_off(r);  /* the live map, else an example (v2_mm_draw) */
    if (r == R_MFACES || ex_talk_row(r) || r == R_BSTSHOW) return 1;  /* their examples (settings_examples.inc), without an art pack too */
    if (r == R_BWIDTH || r == R_BPOS || r == R_BSIZE || r == R_DWIDTH || r == R_DPOS || r == R_DSIZE) return 1;  /* (their own condition, below) */
    if (v2_battle_row(r)) return padui_scene() == 4 || savedpics_replay_possible() || v2_saved_battle();
    return v2_live_scene();
}
static int v2_preview_row(int r) {  /* the rows that can show a picture */
    return r == R_WS || r == R_SCALING || r == R_FZOOM || r == R_TURNMARK || r == R_PIXEL || r == R_FONT || r == R_MSTYLE || r == R_PXPRESET || (r >= R_PXSRC0 && r <= R_PXVARIANTS && r != R_PXGRID && r != R_PXVARIANTS) ||
           r == R_MMPLACE || r == R_MMSIZE || r == R_MMAREA || r == R_MFACES || ex_talk_row(r) || r == R_BSTSHOW ||
           ((r == R_BWIDTH || r == R_BPOS || r == R_BSIZE) && (padui_scene() == 4 || v2_winprev_has(r))) ||
           ((r == R_DWIDTH || r == R_DPOS || r == R_DSIZE) && ((rt_msg_shown() && !gl1_pixel_pending()) || v2_winprev_has(r)));  /* live, else the saved pictures (settings_winprev.inc); a Picture size that waits for the open message: its box is of the old size, not live */
}
#define V2C(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
static const uint32_t V2_WHITE = V2C(255, 255, 255), V2_SOFT = V2C(190, 200, 232), V2_GROUP = V2C(130, 200, 255), V2_DIM = V2C(150, 158, 196),
                      V2_ARMED = V2C(255, 208, 96), V2_NOTE = V2C(255, 208, 96), V2_LINE = V2C(120, 134, 206);
/* the question of a Yes / No window: one line, or two when it goes on after the "?" (one of them alone fits the player's pixel font too, which has whole sizes only) */
static void v2_cf_text(const char *q, float x, float y, float w, float h, float z) {
    char a[200];
    const char *b = strstr(q, "? ");
    snprintf(a, sizeof a, "%.*s", b ? (int)(b + 1 - q) : (int)strlen(q), q);
    b = b ? b + 2 : "";
    while (z > 26 && (bp_text_width(a, z) > w - 120 || bp_text_width(b, z) > w - 120)) z -= 1;
    const char *c = *b && bp_text_width(b, z) > w - 80 ? strstr(b, ". ") : NULL;  /* a wide font of the player's own: its two sentences below each other */
    if (c) {
        char d[200];
        snprintf(d, sizeof d, "%.*s", (int)(c + 1 - b), b);
        const char *const line[3] = {a, d, c + 2};
        for (int i = 0; i < 3; i++) bp_text_box(x, y - 14 + (h + 14) / 3 * (float)i, w, (h + 14) / 3, line[i], z, V2_WHITE);
        return;
    }
    bp_text_box(x, y, w, *b ? h / 2 : h, a, z, V2_WHITE);
    if (*b) bp_text_box(x, y + h / 2, w, h / 2, b, z, V2_WHITE);
}
/* Return to title in a run with limited saves: what is left, a line below the answers. 0 = no such line */
static int v2_cf_saves(char *t, size_t n) {
    const datadir_run_t *r = datadir_run_info();
    t[0] = 0;
    if ((g_v2_cf != R_TITLE && g_v2_cf != R_TITLE_B) || !r || !g_host.folly_state || !g_host.folly_state(&g_fp_st) || !g_fp_st.in_game) return 0;
    return sl_left_text(&r->set, &r->used, g_fp_st.chapter, t, n) != 0;
}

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
    static int gen;
    if (g_v2s.st == st && gen == custom_art_gen()) return g_v2s.ok;  /* (read again after an import or a removal) */
    g_v2s.st = st; g_v2s.ok = 0; gen = custom_art_gen();
    char p[1300];
    snprintf(p, sizeof p, "%s/%s/sysimg0_0.png", custom_styles_dir(), st == 1 ? "thin" : "thick");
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
    snprintf(p, sizeof p, "%s/%s/Bands.csv", custom_styles_dir(), st == 1 ? "thin" : "thick");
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
    if (s[3] == 255) { memcpy(d, s, 4); return; }  /* (solid: what the lines below come to) */
    float a = s[3] / 255.f, under = d[3] / 255.f * (1 - a), all = a + under;
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)((s[i] * a + d[i] * under) / all + .5f);
    d[3] = (uint8_t)(all * 255 + .5f);
}
static void v2_run(ov_canvas *c, int x0, int x1, int y, const uint8_t *s) {  /* the same for a run of a row */
    if (s[3] != 255) { if (s[3]) for (int x = x0; x < x1; x++) v2_px(c, x, y, s); return; }
    const int lo = ov_clip.on && ov_clip.x0 > 0 ? ov_clip.x0 : 0, hi = ov_clip.on && ov_clip.x1 < c->w ? ov_clip.x1 : c->w;
    if (y < 0 || y >= c->h || (ov_clip.on && (y < ov_clip.y0 || y >= ov_clip.y1))) return;
    if (x0 < lo) x0 = lo;
    if (x1 > hi) x1 = hi;
    uint32_t v;
    memcpy(&v, s, 4);
    if (x0 < x1) SDL_memset4(c->px + ((size_t)y * (size_t)c->w + (size_t)x0) * 4, v, (size_t)(x1 - x0));
}
static int v2_scale(int v, int i) { static const int def[3] = {7, 10, 25}; int c = (g_settings.window_color >> (10 - 5 * i)) & 31, o = v * c / def[i]; return o > 255 ? 255 : o; }
/* the canvas pixels a window of the selected style covers for certain; 0 = none. In the view set last (bp_view) */
static int v2_window_solid(float k, float ox, float oy, float x, float y, float w, float h, dirty_box_t *o) {
    const int st = v2_style_now();
    if (!st || !v2_style_load(st)) return bp_window_solid(x, y, w, h, o);
    int a = (int)(3 * k * g_v2_art_m + .5f);
    a = a < 1 ? 1 : a;
    const int in = a * ((g_v2s.cs == 16 ? 3 : 6) - 1);
    *o = (dirty_box_t){(int)(ox + x * k + .5f) + in, (int)(oy + y * k + .5f) + in, (int)(ox + (x + w) * k + .5f) - in, (int)(oy + (y + h) * k + .5f) - in};
    return o->x0 < o->x1 && o->y0 < o->y1;
}
/* a window of the selected style; page units */
static void v2_window(ov_canvas *c, float x, float y, float w, float h) {
    int st = v2_style_now();
    if (!st || !v2_style_load(st)) { bp_window_rgb555(x, y, w, h, g_settings.window_color); return; }
    if (bp_dirty) { dirty_box_t in; if (v2_window_solid(g_v2_k, g_v2_ox, g_v2_oy, x, y, w, h, &in)) bp_solid(in); }
    if (bp_shape('W', (uint32_t)settings_ui_window_key(), (uint32_t)custom_art_gen(), x, y, w, h)) return;
    float k = g_v2_k;
    int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), X1 = (int)(g_v2_ox + (x + w) * k + .5f), Y1 = (int)(g_v2_oy + (y + h) * k + .5f);
    int a = (int)(3 * k * g_v2_art_m + .5f), cs = g_v2s.cs, pc = cs / 2;
    if (ov_clip_misses(X0 - (int)(10 * k), Y0 - (int)(10 * k), X1 + (int)(10 * k) + 2, Y1 + (int)(16 * k) + 2)) return;  /* (its shadow included) */  /* screen pixels per art pixel (the game shows i-mode art at ~3x at 1080p) */
    if (a < 1) a = 1;
    int in = a * ((cs == 16 ? 3 : 6) - 1);  /* the fill starts under the frame's inner pixels, so the cell's clear outer corner stays clear */
    /* This was most of the time of every page (W 12-29): so each dot is written once. The fill is solid: written by the row, and no shadow is drawn below it */
    const int cx0 = ov_clip.on && ov_clip.x0 > 0 ? ov_clip.x0 : 0, cx1 = ov_clip.on && ov_clip.x1 < c->w ? ov_clip.x1 : c->w, cy0 = ov_clip.on && ov_clip.y0 > 0 ? ov_clip.y0 : 0, cy1 = ov_clip.on && ov_clip.y1 < c->h ? ov_clip.y1 : c->h;
    const int fx0 = X0 + in > cx0 ? X0 + in : cx0, fx1 = X1 - in < cx1 ? X1 - in : cx1;
    bp_covered(X0 + in, Y0 + in, X1 - in, Y1 - in);
    bp_rect(x + 6, y + 12, w, h, 4, 0xff000000u, 0xff000000u, .45f);  /* a plain shadow */
    bp_covered(0, 0, 0, 0);
    for (int b = 0; b < 8; b++) {  /* the eight bands, top first */
        int y0 = Y0 + (Y1 - Y0) * b / 8, y1 = Y0 + (Y1 - Y0) * (b + 1) / 8;
        uint8_t col[4] = {g_v2s.bands[b][0], g_v2s.bands[b][1], g_v2s.bands[b][2], 255};  /* the style's own bands, as the game draws them (owner 12-20 (a): no menu colour tint) */
        uint32_t solid;
        memcpy(&solid, col, 4);
        for (int yy = y0 < Y0 + in ? Y0 + in : y0; yy < y1 && yy < Y1 - in; yy++) {
            if (yy < cy0 || yy >= cy1) continue;
            if (fx0 < fx1) SDL_memset4(c->px + ((size_t)yy * (size_t)c->w + (size_t)fx0) * 4, solid, (size_t)(fx1 - fx0));  /* (by the byte it took four times as long) */
        }
    }
    /* the frame: the cell's four corners, its edges by repeating the corner pieces' inner row / column */
    int W = X1 - X0, H = Y1 - Y0, pw = pc * a;
    for (int yy = cy0 > Y0 ? cy0 - Y0 : 0; yy < H && Y0 + yy < cy1; yy++) {
        int sy = yy < pw ? yy / a : yy >= H - pw ? pc + (yy - (H - pw)) / a : -1;
        const int n = sy < 0 ? 2 : 3, small = W < 2 * pw;  /* left, right, and at the top and bottom what lies between them */
        for (int part = 0; part < n; part++) {
            const int from = part == 1 ? (small ? pw : W - pw) : part ? pw : 0, to = part == 1 ? W : part ? W - pw : pw < W ? pw : W;
            for (int xx = from, end; xx < to; xx = end) {
                const int sx = part == 2 ? pc - 1 : part ? pc + (xx - (W - pw)) / a : xx / a;  /* between them: the corners' inner column; left and right edge: their inner row */
                end = part == 2 ? to : part ? W - pw + (sx - pc + 1) * a : (sx + 1) * a;
                if (end > to) end = to;
                v2_run(c, X0 + xx, X0 + end, Y0 + yy, g_v2s.cell + ((size_t)(sy < 0 ? pc - 1 : sy) * cs + sx) * 4);
            }
        }
    }
}

static void v2_capture(void);
static int g_v2_redraw_key[18];  /* (tentative; set below) */
static int v2_mmkey(void) { return mm_drawn(g_settings.mini_map_place, mm_touch()) * 1000 + g_settings.mini_map_size + g_settings.mini_map_area * 10000; }  /* the mini map as it is drawn */
static int v2_talkkey(void) { return g_settings.talk_inside * 1000 + g_settings.dialog_portraits * 100 + g_settings.talk_outside * 10 + g_settings.talk_height; }  /* the window of an open message */
static int v2_pxkey(void) { uint32_t k = src_hash(); return (int)((k * 64 + (uint32_t)(g_settings.pix_missing * 8 + g_settings.pix_smooth * 4 + g_settings.pix_novariants)) * 2 + (uint32_t)g_settings.pix_c120); }  /* the art sources, one number */
static int g_v2_peek;
static void v2_peek(int down) { g_v2_peek = down; }
int settings_ui_peek(void) { return g_open && v2_on() && g_v2_peek && !g_rm; }
static int v2_on(void) {  /* owner 12-20: the new menu is the default; FFD_SETTINGS_V2=0 = the old one, a test-only switch (test_getenv: not in release builds) */
    static int on = -1;
    if (on < 0) { const char *e = test_getenv("FFD_SETTINGS_V2"); on = !(e && *e == '0'); }
    return on;
}
int settings_ui_new_menu(void) { return v2_on(); }  /* savedpics.c: the saved pictures serve the new menu's Preview only */
/* which rows a category shows now. Within one drawn frame of the menu worked out once (row_visible is dear: the art rows look up the environment for
 * every kind of art; a frame asked five times, 4 ms on Windows): a bit a row, bit 15 = known */
static uint16_t g_v2_vis[NCATS][V2_NG];
static int g_v2_vis_keep;
_Static_assert(V2_NR < 15, "g_v2_vis");
static unsigned v2_shown(int c, int g) {
    if (g_v2_vis_keep && g_v2_vis[c][g]) return g_v2_vis[c][g];
    unsigned m = 1u << 15;
    for (int i = 0; i < V2_NR && k_cats[c].g[g].rows[i] >= 0; i++) if (row_visible(k_cats[c].g[g].rows[i])) m |= 1u << i;
    return g_v2_vis[c][g] = (uint16_t)m;
}
static int v2_rows(int c, int *out) {  /* the category's visible rows in order */
    int n = 0;
    for (int g = 0; g < V2_NG && k_cats[c].g[g].name; g++) {
        const unsigned m = v2_shown(c, g);
        for (int i = 0; i < V2_NR && k_cats[c].g[g].rows[i] >= 0; i++) if (m >> i & 1) out[n++] = k_cats[c].g[g].rows[i];
    }
    return n;
}
static int v2_cat_shown(int c) { int l[V2_NG * V2_NR]; return v2_rows(c, l) > 0; }  /* a category without a visible row is not listed */
static void v2_disarm(void) { g_bst_armed = g_title_armed = g_quit_armed = g_remove_armed = g_bk_armed = g_help_armed[0] = g_help_armed[1] = 0; }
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
/* the entries under the categories: Back, Return to title (while a game is loaded), Quit; the scene cannot change while the menu is open */
static int v2_ends(int out[3]) {
    int n = 0;
    out[n++] = R_BACK;
    if (row_visible(R_TITLE_B)) out[n++] = R_TITLE_B;
    out[n++] = R_QUIT;
    return n;
}
static int v2_end_row(int left) { int e[3], n = v2_ends(e), i = left - NCATS; return e[i < 0 ? 0 : i < n ? i : n - 1]; }
static void v2_left_step(int d) {
    int e[3];
    const int all = NCATS + v2_ends(e);
    for (int k = 0; k < all; k++) {
        g_v2_left = (g_v2_left + d + all) % all;
        if (g_v2_left >= NCATS || v2_cat_shown(g_v2_left)) break;
    }
    if (g_v2_left < NCATS) v2_set_cat(g_v2_left);
    else select_row(v2_end_row(g_v2_left));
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
static void v2_glide_stop(void);
static void v2_rest(void) { g_v2_pop = g_v2_cf = g_v2_peek = g_v2_more = g_v2_big = g_v2_bigpress = 0; g_v2_xt = 0; }  /* (closed with a button held) */
static void v2_open(void) {
    if (g_v2_cat < 0 || g_v2_cat >= NCATS || !v2_cat_shown(g_v2_cat)) { g_v2_cat = 0; while (g_v2_cat < NCATS - 1 && !v2_cat_shown(g_v2_cat)) g_v2_cat++; }
    g_v2_col = 0;
    v2_glide_stop();
    g_v2_pop = g_v2_cf = g_v2_peek = g_v2_more = 0; g_v2_xt = 0;
    v2t_reset();
    v2_capture();  /* the frame the menu opens over, for the picture previews */
    memcpy(g_v2_redraw_key, (int[18]){g_settings.widescreen, settings_scaling(&g_settings), settings_field_zoom(&g_settings), g_settings.battle_full, g_settings.battle_lower,
                                      g_settings.battle_large, g_settings.dialog_full, g_settings.dialog_lower, g_settings.dialog_large, g_settings.pixel_mode,
                                      g_settings.custom_assets, g_settings.font_custom, g_settings.menu_style, settings_language(), v2_pxkey(), ctrlui_host_pad_on(), v2_mmkey(), v2_talkkey()}, sizeof g_v2_redraw_key);
    g_v2_left = g_v2_cat;
    v2_set_cat(g_v2_cat);
    if (test_getenv("FFD_TEST_F1_PIXIMP")) { g_v2_cat = g_v2_left = 4; g_v2_col = 1; select_row(R_PIXIMP); }  /* TEST: on the pixel assets import row */
    { const char *e = test_getenv("FFD_TEST_SETTINGS_CAT");  /* TEST: open on this category (0-7), focus on its rows */
      if (e && *e && atoi(e) >= 0 && atoi(e) < NCATS && v2_cat_shown(atoi(e))) { g_v2_left = atoi(e); v2_set_cat(g_v2_left); g_v2_col = 1; } }
}
static void v2_pop_open(int p) { v2_disarm(); g_v2_pop = p; g_v2_pop_from = g_sel; select_row(k_pops[p].rows[0]); }
static void v2_pop_close(void) { v2_disarm(); g_v2_pop = 0; select_row(g_v2_pop_from); }
static int g_v2_cf_from;  /* the row the hand was on when the question came */
static void v2_cf_open(int r) {
    char q[200];
    if (!v2_question(r, q, sizeof q)) { rt_log("settings: '%s' has no question: nothing is done\n", row_label(r)); return; }
    rt_log("settings: asks: %s\n", q);
    v2_disarm(); g_cu_rm_armed = g_keep_armed = 0; g_v2_cf_from = g_sel; select_row(r); g_v2_cf = r; g_v2_cf_yes = 0;
}
static void v2_cf_answer(int yes) {
    int r = g_v2_cf;
    g_v2_cf = 0;
    if (yes) {
        select_row(r);
        for (int i = 0; i < 2; i++) { if (r == R_RESTORE) bk_activate(); else if (r == R_CUSTRM) rm_activate(); else if (r == R_KEEPRM) keep_activate(); else change(1); }  /* the row's own two presses */
    }
    /* asked from "Remove pixel art...", in its pop-up or at once when there is one thing to remove: the question's own row is in no list, so the hand
     * goes back there, also after No (it stood on the page's first row then, and a second A switched Pixel Mode off; B's review 12-24) */
    if (g_v2_pop == 3 ? yes : g_v2_cf_from == R_PXRM && r != R_PXRM) { g_v2_pop = 0; select_row(row_visible(R_PXRM) ? R_PXRM : R_PIXIMP); }
}
static void v2_activate(void) {  /* A on a row: as the old menu */
    if (row_off(g_sel)) return;  /* greyed (row_off) */
    if (v2_confirm_row(g_sel)) v2_cf_open(g_sel);
    else if (g_sel == R_WINPOP) v2_pop_open(1);
    else if (g_sel == R_CHEATS) v2_pop_open(2);
    else if (g_sel == R_JOBPTS) jobs_open();
    else if (g_sel == R_PXCUST) settings_ui_look(LOOK_FROM_SETTINGS);
    else if (g_sel == R_PXRM) {  /* one thing to remove: its question; else the player chooses */
        g_rmset = 0;
        if (!row_visible(R_KEEPRM) && !artsets_several()) v2_cf_open(R_CUSTRM);
        else if (!row_visible(R_CUSTRM)) v2_cf_open(R_KEEPRM);
        else v2_pop_open(3);
    }
    else if (g_sel == R_DATADIR) dd_activate();
    else if (g_sel == R_RESTORE) bk_activate();
    else if (g_sel == R_REMAP) rm_open();
    else change(1);
}
static void v2_more_open(int r) { v2_disarm(); g_v2_xt = 0; g_v2_big = g_v2_bigpress = g_v2_peek = 0; g_v2_more = r + 1; }
static int v2_x_row(void) { return g_v2_col == 1 && !g_v2_pop && !g_v2_cf && !g_v2_more && row_visible(g_sel); }  /* the hand is on a row, nothing over the menu */
static void v2_x(int down, uint64_t ms) {  /* the X button: short More info, held the larger preview (a row without a preview: More info at once) */
    if (!down) {
        const int was = g_v2_xt != 0;
        g_held[PB_X] = 0; g_v2_xt = 0; g_v2_big = 0;
        if (was && g_v2_xr == g_sel && v2_x_row() && v2_more_has(g_sel)) v2_more_open(g_sel);
        return;
    }
    if (g_held[PB_X]) return;  /* (a key's own repeat) */
    g_held[PB_X] = 1;
    if (g_v2_more) { g_v2_more = 0; return; }  /* it closes the box and does nothing else, however long it is held */
    if (!v2_x_row()) return;
    if (v2_has_preview(g_sel)) { g_v2_xt = ms ? ms : 1; g_v2_xr = g_sel; }
    else if (v2_more_has(g_sel)) v2_more_open(g_sel);
}
static void v2_x_clock(uint64_t ms) {  /* every frame: X is still held */
    if (!g_v2_xt || ms < g_v2_xt + V2_XHOLD) return;
    g_v2_xt = 0;
    if (g_v2_xr == g_sel && v2_x_row() && v2_has_preview(g_sel)) g_v2_big = 1;
}
static void v2_press(int pb) {
    if (g_v2_more) { if (pb == PB_A || pb == PB_B || pb == PB_START) g_v2_more = 0; return; }
    if (pb != PB_LEFT && pb != PB_RIGHT) g_v2_xt = 0;  /* (Left / Right: the value changes, X stays held on this row) */
    g_v2_mouse = 0;
    const int to_rows = PB_LEFT;  /* the direction from the categories to the rows, as the player sees it: both looks have the categories on the right */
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
        case PB_A: if (v2_confirm_row(g_sel)) v2_cf_open(g_sel); else change(1); break;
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
            else if (v2_end_row(g_v2_left) == R_BACK) change(1);  /* Back closes, the others ask */
            else if (!row_off(v2_end_row(g_v2_left))) v2_cf_open(v2_end_row(g_v2_left));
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
        else if (pb == PB_LEFT && pb != to_rows) { v2_disarm(); g_v2_col = 0; }  /* a row without a value: Right does nothing (owner 12-23); Left leads back where the categories are on the left */
        break;
    case PB_A: v2_activate(); break;
    case PB_L: case PB_R: v2_cat_step(pb == PB_L ? -1 : 1); break;
    case PB_B: v2_disarm(); g_v2_col = 0; g_v2_left = g_v2_cat; break;
    case PB_START: settings_ui_close(); break;
    default: break;
    }
}
/* the first press of the pad after a touch: 1 = it would do something the player has not seen in this layout: change a value, say Yes, start an action (what
 * only opens a page or asks first is fine) */
static int g_v2_cf_open(void) { return g_v2_cf || g_v2_more; }
static int v2_switch_only(int pb) {
    if (g_v2_more) return 0;  /* (it can only close the box) */
    if (g_v2_cf) return pb == PB_A;
    if (!g_v2_pop && g_v2_col == 0) return 0;
    if (pb == PB_LEFT || pb == PB_RIGHT) return value_row(g_sel);
    return pb == PB_A && !(g_sel == R_FOLLY || g_sel == R_REMAP || g_sel == R_WINPOP || g_sel == R_CHEATS || g_sel == R_JOBPTS || g_sel == R_PXCUST || g_sel == R_PXRM || v2_confirm_row(g_sel));
}
static int v2t_hit(float x, float y);
static void v2t_pointer_end(void);
static void v2t_moved(float x, float y);
static void v2_pointer_end(void) { g_v2_bigpress = g_v2_peek = 0; v2t_pointer_end(); }  /* a release that is no tap */
static int v2_info_at(int r, float x, float y) {  /* on the "i" of row r: drawn on the row under the mouse only (v2_info_shown) */
    const int *rr = g_row_rect[r];
    return g_v2_mouse && g_v2_col == 1 && r == g_sel && v2_more_has(r) && inside(rr, x, y) && x >= (float)(rr[0] + rr[2]) - 70 * g_v2_k;
}
/* what is under the point: a row its number, everything else from 1000 on; < 0 nothing. at: a row's place */
static int v2_hit(float x, float y, int at[4]) {
    if (g_v2_more) return 1700;  /* anywhere closes the box */
    if (g_v2_cf || g_v2_pop) {
        for (int k = 0; k < 2 && g_v2_cf; k++) if (inside(g_v2_cf_rect[k], x, y)) return 1000 + k;
        for (const int *pr = k_pops[g_v2_pop].rows; g_v2_pop && !g_v2_cf && *pr >= 0; pr++)
            if (inside(g_row_rect[*pr], x, y)) return 2000 + *pr * 4 + (inside(g_left_rect[*pr], x, y) ? 1 : inside(g_right_rect[*pr], x, y) ? 2 : 0);
        const float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k, *b = g_v2_pop_box;
        return px < b[0] || px > b[0] + b[2] || py < b[1] || py > b[1] + b[3] ? -1 : -2;
    }
    if (v2t_on()) return v2t_hit(x, y);
    for (int c = 0; c < NCATS; c++) if (inside(g_v2_cat_rect[c], x, y)) return 1100 + c;
    int e[3];
    for (int k = 0, n = v2_ends(e); k < n; k++) if (inside(g_row_rect[e[k]], x, y)) return 1200 + k;
    for (int r = 0; r < R_BACK; r++) if (inside(g_row_rect[r], x, y)) { if (v2_info_at(r, x, y)) return 1600 + r; memcpy(at, g_row_rect[r], sizeof g_row_rect[r]); return r; }
    return -1;
}
static void v2_pointer(float x, float y, int click) {
    v2t_moved(x, y);
    if (g_v2_more) { if (click) g_v2_more = 0; return; }
    g_v2_mouse = 1;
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
            else if (v2_confirm_row(r) && !(value_row(r) && inside(g_right_rect[r], x, y))) v2_cf_open(r);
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
    int e[3];
    for (int k = 0, n = v2_ends(e); k < n; k++) {
        int r = e[k];
        if (!inside(g_row_rect[r], x, y)) continue;
        g_v2_col = 0; g_v2_left = NCATS + k; select_row(r);
        if (click) { if (r == R_BACK) change(1); else if (!row_off(r)) v2_cf_open(r); }
        return;
    }
    for (int r = 0; r < R_COUNT; r++) {
        if (r >= R_BACK || !row_visible(r) || !inside(g_row_rect[r], x, y)) continue;
        const int info = v2_info_at(r, x, y);
        g_v2_col = 1;
        select_row(r);
        if (!click) return;
        if (info) { v2_more_open(r); return; }
        if (r == R_DATADIR && !(value_row(r) && (inside(g_left_rect[r], x, y) || inside(g_right_rect[r], x, y)))) { dd_activate(); return; }
        if (r == R_RESTORE && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y)) { v2_cf_open(r); return; }
        if (r == R_REMOVE || r == R_KEEPRM || (r == R_CUSTRM && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y))) { v2_cf_open(r); return; }
        if (r == R_REMAP) { rm_open(); return; }
        if (r == R_WINPOP || r == R_CHEATS || r == R_JOBPTS || r == R_PXCUST || r == R_PXRM) { v2_activate(); return; }
        if (value_row(r) && inside(g_left_rect[r], x, y)) change(-1);
        else if (!value_row(r) || x >= g_left_rect[r][0]) change(1);
        return;
    }
    /* a tap outside the three windows closes the menu, as outside the old panel */
    float px = (x - g_v2_ox) / g_v2_k, py = (y - g_v2_oy) / g_v2_k;
    if (click && (px < RX || px > LX + LW || py < TY || py > HY + HH)) settings_ui_close();
}

/* the wheel, one step (settings_ui_wheel): over the categories, Back and Quit through those, else through the rows, as Up / Down. It stops at the first and the last
 * one (a flick of a trackpad would run round and round), never answers a Yes / No and changes no value. */
static void v2_wheel(int d, float x) {
    const int pb = d < 0 ? PB_UP : PB_DOWN;
    if (g_v2_more || g_v2_cf || g_v2_bigpress || g_v2_big || g_v2_peek) return;
    if (g_v2_pop) {
        const int *pr = k_pops[g_v2_pop].rows;
        int n = 0, i = 0;
        while (pr[n] >= 0) n++;
        while (i < n && pr[i] != g_sel) i++;
        if (i + d >= 0 && i + d < n) v2_press(pb);
        return;
    }
    int over = 0;
    for (int c = 0; c < NCATS; c++) over |= g_v2_cat_rect[c][2] > 0 && x >= (float)g_v2_cat_rect[c][0] && x < (float)(g_v2_cat_rect[c][0] + g_v2_cat_rect[c][2]);
    if (over) {
        int e[3];
        const int from = v2t_on() || g_v2_col ? g_v2_cat : g_v2_left, end = v2t_on() ? NCATS : NCATS + v2_ends(e);  /* (the touch layout: its rows show at once, Back and Quit are tapped) */
        int to = from + d;
        while (to >= 0 && to < NCATS && !v2_cat_shown(to)) to += d;
        if (to < 0 || to >= end) return;
        v2_disarm();
        g_v2_mouse = 0;
        g_v2_left = to; g_v2_col = 0;
        if (to < NCATS) v2_set_cat(to); else select_row(v2_end_row(to));
        if (v2t_on()) g_v2_col = 1;
        return;
    }
    int l[V2_NG * V2_NR], i = 0;
    if (g_v2_col == 0) {  /* first into the rows */
        g_v2_mouse = 0;
        g_v2_left = g_v2_cat; g_v2_col = 1;
        v2_set_cat(g_v2_cat);
        return;
    }
    const int n = v2_rows(g_v2_cat, l);
    while (i < n && l[i] != g_sel) i++;
    if (i == n || (i + d >= 0 && i + d < n)) v2_press(pb);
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
    case R_MMPLACE: return "Place";  /* under the heading "Mini map" */
    case R_MMSIZE: return "Size";
    case R_MMAREA: return "Screen area";
    case R_BSTSHOW: return "Show";  /* under the heading "Bestiary" */
    case R_BSTNOTE: return "Notice";
    case R_BSTUNDO: return g_bst_failed == 2 ? row_label(r) : "Undo reset";
    case R_MFACES: return "Menus";  /* under the heading "Portraits" */
    case R_DFACES: return "Portraits";  /* under the heading "Dialog windows" */
    case R_THEIGHT: return "Height";
    case R_MTEXT: return "Text";  /* under the heading "Dialog windows" */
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
/* the scroll arrows (owner 12-26, scroll-arrows.png): the game's own, as large and in the same place as on its menu pages: at the window's right edge, up
 * under the title's line, down at the bottom; black and white change places as they blink. lit: the white one. With the imported i-mode art: its steps */
#define V2_SM_W 86.f
#define V2_SM_H 26.f
static void v2_scroll_mark(float cx, float y, int down, int lit) {
    const uint32_t in = lit ? V2_WHITE : V2C(0, 0, 0), edge = lit ? V2C(0, 0, 0) : V2_WHITE;
    y = (floorf(g_v2_oy + y * g_v2_k + .5f) - g_v2_oy) / g_v2_k;  /* whole pixels, or its rows shine through each other */
    if (style_art(SA_DOWN)) {
        const float a = 6;  /* one of its pixels */
        for (int i = 0; i < 5; i++) {
            const float n = i < 4 ? (float)(2 * i + 2) : 8, yy = y - 2 + a * (float)(down ? 4 - i : i);
            bp_rect(cx - n / 2 * a, yy, n * a, a, 0, edge, edge, 1);
            if (i) bp_rect(cx - (n / 2 - 1) * a, yy + (i == 4 && down ? a / 2 : 0), (n - 2) * a, i == 4 ? a / 2 : a, 0, in, in, 1);
        }
        return;
    }
    const int rows = (int)(V2_SM_H * g_v2_k + .5f);
    for (int i = 0; i < rows; i++) {
        const float t = ((float)i + .5f) / (float)rows, u = down ? 1 - t : t, w = 10 + (V2_SM_W - 10) * u;  /* u: 0 at the tip */
        const float yy = y + (float)i / g_v2_k, px = 1 / g_v2_k, iw = u * V2_SM_H < 3 || (1 - u) * V2_SM_H < 2.5f ? 0 : w - 19;
        bp_rect(cx - w / 2, yy, w, px, 0, edge, edge, 1);
        if (iw > 0) bp_rect(cx - iw / 2, yy, iw, px, 0, in, in, 1);
    }
}
static int v2_scroll_lit(void) {  /* the game's blink; a test with the fixed clock: always lit */
    return getenv("FFD_FIXED_CLOCK") || getenv("FFD113_FIXED_CLOCK") || (SDL_GetTicks() / 267 & 1);
}

/* a small solid triangle (the value arrows), page units, pointing left (d < 0) or right */
static void v2_arrow(float x, float y, float h, int d, uint32_t c) {
    if (bp_arrow_art(x + h / 4, y + h / 2, h, d < 0 ? 'l' : 'r', c)) return;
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
    {
        const char *const w = g_bk[g_bk_sel].when;
        static const char *const mon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        int m = 0, d = 0, hh = 0, mm = 0;
        snprintf(cand[nc++], sizeof cand[0], "%s", w);
        /* owner 12-28, "2026-12-2816:08": a pixel font's letters keep their size while a text shrinks to fit, only its spaces go. The same short form for every
         * date where the widest one does not fit at the full size */
        if (font_menu && sscanf(w, "%*4d-%2d-%2d, %2d:%2d", &m, &d, &hh, &mm) == 4 && m >= 1 && m <= 12 && bp_text_width("2000-00-00, 00:00", z) > room) {
            nc = 0;
            snprintf(cand[nc++], sizeof cand[0], "%s %d, %02d:%02d", mon[m - 1], d, hh, mm);
        }
    }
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
static void v2_row_rects(int r, float x0, float w0, float y, float rh) {  /* where a click on the row and its arrows counts */
    int *rr = g_row_rect[r], *lr = g_left_rect[r], *rt = g_right_rect[r];
    rr[0] = (int)(g_v2_ox + (x0 + 30) * g_v2_k); rr[1] = (int)(g_v2_oy + y * g_v2_k); rr[2] = (int)((w0 - 60) * g_v2_k); rr[3] = (int)(rh * g_v2_k);
    memset(g_left_rect[r], 0, sizeof g_left_rect[r]);
    memset(g_right_rect[r], 0, sizeof g_right_rect[r]);
    if (!value_row(r)) return;
    const float vx0 = x0 + w0 - 460, vx1 = x0 + w0 - 146, ah = 24;
    lr[0] = (int)(g_v2_ox + (vx0 - 20) * g_v2_k); lr[1] = rr[1]; lr[2] = (int)((ah + 40) * g_v2_k); lr[3] = rr[3];
    rt[0] = (int)(g_v2_ox + (vx1 - ah / 2 - 20) * g_v2_k); rt[1] = rr[1]; rt[2] = (int)((ah + 40) * g_v2_k); rt[3] = rr[3];
}
static void v2_row_bar(float x0, float w0, float y, float rh) { bp_rect(x0 + 38, y + 4, w0 - 78, rh - 8, 8, V2C(255, 255, 255), V2C(255, 255, 255), .16f); }  /* the selected row's bar */
static void v2_row_arrows(float x0, float w0, float y, float rh, uint32_t c) {  /* a value row's two arrows */
    const float vx0 = x0 + w0 - 460, vx1 = x0 + w0 - 146, ah = 24;
    v2_arrow(vx0, y + (rh - ah) / 2, ah, -1, c);
    v2_arrow(vx1 - ah / 2, y + (rh - ah) / 2, ah, 1, c);
}
enum { V2_AR_DIM, V2_AR_ON, V2_AR_OFF, V2_AR_N };  /* the arrows: a row, the selected row, a greyed row (row_off) */
static const uint32_t k_v2_arrow[V2_AR_N] = {V2C(150, 158, 196), V2C(255, 255, 255), V2C(90, 96, 130)};
static int v2_row_arrow(int r) { return row_off(r) ? V2_AR_OFF : r == g_sel ? V2_AR_ON : V2_AR_DIM; }
/* hand: 1 = the bar and the hand; 0 = without; -1 = also without the arrows (the live menu places those three itself) */
static void v2_row_at(int r, float x0, float w0, float y, float rh, int hand) {  /* one row in a window x0..x0 + w0, its top at y (mockup sizes) */
    float tx = x0 + 118;
    int armed = (r == R_QUIT && g_quit_armed) || (r == R_REMOVE && g_remove_armed) || (r == R_RESTORE && g_bk_armed) || (r == R_REFILL && g_help_armed[0]) ||
                (r == R_ADDGIL && g_help_armed[1]);
    if (hand > 0) v2_row_bar(x0, w0, y, rh);
    float lz = 34, lroom = (value_row(r) ? x0 + w0 - 460 - 24 : x0 + w0 - 40) - tx;  /* the label stays left of the values (a wider font) */
    while (lz > 22 && bp_text_width(v2_label(r), lz) > lroom) lz -= 1;
    if (test_getenv("FFD_CENTRE_LOG") && bp_text_width(v2_label(r), lz) > lroom) fprintf(stderr, "centre: \"%s\" row label OVERFLOW\n", v2_label(r));
    bp_text_vc(tx, y, rh, v2_label(r), lz, armed ? V2_ARMED : row_off(r) ? V2_DIM : V2_WHITE, 0);  /* owner 12-20: centred in the row by the ink */
    if (hand > 0) (g_v2_cf ? bp_hand_dim : bp_hand)(tx - 10, y + rh / 2, .8f);
    v2_row_rects(r, x0, w0, y, rh);
    const float vx0 = x0 + w0 - 460, vx1 = x0 + w0 - 146, ah = 24;
    if (r == R_WINPOP) v2_swatch((vx0 + vx1) / 2 - 70, y + 10, 140, rh - 20);
    if (r == R_PIXIMP && art_sign()[0]) bp_text_box(vx0 + ah / 2, y, vx1 - vx0 - ah, rh, art_sign(), 31, V2_NOTE);
    if (!value_row(r)) return;
    char v[96];
    row_value(r, v, sizeof v);
    int fixed = row_off(r) != NULL;  /* greyed (row_off): dim, the arrows too */
    if (hand >= 0) v2_row_arrows(x0, w0, y, rh, k_v2_arrow[v2_row_arrow(r)]);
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
}

/* step 5, redone (owner 12-20: "use actual images for the settings, not grids"): the Picture rows (Widescreen, Size, Field zoom) show the
 * REAL game picture laid out by the chosen values, in a box shaped like this window. The picture is a copy of the frame the menu opened
 * over (gl1_capture: window-sized, before the host overlays), with the settings it was drawn with (g_v2_cap_set). Each box pixel is a
 * game point: where the chosen layout shows it, from the copy at the copy's own scale; a point the copy does not hold (a wider view,
 * zoomed out) stays dark. Same rules as wsaxis.h / settings.c's zoom lock. Built only when a value or the copy changes */
typedef struct { float s, vw, vh, zf; } v2_geo;
static v2_geo v2_geo_of(const settings_t *st, int W, int H) {
    v2_geo g;
    int pk = settings_scaling(st) == SC_PIXEL ? (W / 640 < H / 384 ? W / 640 : H / 384) : 0;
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
    g.zf = k_fzoom_factor[settings_field_zoom(st)];
    return g;
}
/* Pixel Mode > Pixel-perfect display: does On give another picture than Off at this window? Worked out from the two layouts, not from a list of
 * window sizes. 0 = yes. 1 = no: Fit's scale is a whole number here and its view the same. 2 = no: too small for a whole scale of 2 (the
 * picture is Fit's). 3 = no: Display's Picture size is Pixel-perfect already */
static int px_no_diff(void) {
    if (g_settings.scaling == SC_PIXEL) return 3;
    if (g_pix_w <= 0 || g_pix_h <= 0) return 0;
    settings_t off = g_settings, on = g_settings;
    off.pix_perfect = 0; on.pix_perfect = 1;
    const v2_geo a = v2_geo_of(&off, g_pix_w, g_pix_h), b = v2_geo_of(&on, g_pix_w, g_pix_h);
    if (a.s != b.s || a.vw != b.vw || a.vh != b.vh) return 0;
    return ws_pixel_k_for(1, g_pix_w, g_pix_h) ? 1 : 2;
}
static settings_t g_v2_cap_set;  /* the settings the copied frame was drawn with */
static int g_v2_cap_asked;
static struct { uint8_t *px; int w, h, serial, key[6]; } g_v2_pv;
static void v2_capture(void) {
    g_v2_cap_set = g_settings;
    /* the size the game really drew with: a Picture size change waits while a field message is open (gl1_pixel_pending). v0.9.1 noted the chosen
     * one, so the Preview laid a Fit frame out as a Pixel-perfect one (owner 12-25) */
    g_v2_cap_set.scaling = gl1_pixel_on() ? SC_PIXEL : SC_FIT; g_v2_cap_set.pix_perfect = 0;  /* (settings_scaling: the copy's size is the drawn one alone) */
    gl1_capture_request(); g_v2_cap_asked = 1;
}
/* B 12-20: a draw-only frame (game_redraw) re-lays out the picture with the live settings; the menu asks for one after a change to a row
 * the picture depends on, and copies that frame for the preview */
static Uint64 g_cust_at;  /* settings_cust.inc: when the last value was changed that the game does not show yet; 0 = none */
static int g_v2_redraw, g_v2_redraw_key[18];
int settings_ui_take_redraw(void) {
    if (!g_open || !v2_on() || g_pg == PG_MAP) return 0;
    int key[18] = {g_settings.widescreen, settings_scaling(&g_settings), settings_field_zoom(&g_settings), g_settings.battle_full, g_settings.battle_lower,
                   g_settings.battle_large, g_settings.dialog_full, g_settings.dialog_lower, g_settings.dialog_large, g_settings.pixel_mode, g_settings.custom_assets, g_settings.font_custom, g_settings.menu_style, settings_language(), v2_pxkey(), ctrlui_host_pad_on(), v2_mmkey(), v2_talkkey()};
    /* Customize: a choice the game's pictures don't follow yet asks for no draw (it would show the choice before); cust_apply asks when they do */
    const int waits = g_pg == PG_CUST && g_cust_at;
    if (memcmp(key, g_v2_redraw_key, sizeof key)) { memcpy(g_v2_redraw_key, key, sizeof key); if (!waits) g_v2_redraw = 1; }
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
    /* owner 12-25: the Active turn marker row: the member whose turn it was in the last battle, close, with the marker of the chosen value */
    if (g_sel == R_TURNMARK) return g_settings.turn_marker == 1 || (g_settings.turn_marker == 2 && ctrlui_active()) ? "turn-above" : "turn-side";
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
            if (cxp < 0 || cxp >= c->w || ov_clipped(cxp, cy)) continue;
            memcpy(c->px + ((size_t)cy * c->w + cxp) * 4, px + ((size_t)sy * W + sx) * 4, 4);
        }
    }
}
/* settings_examples.inc: the examples of the Portraits and Mini map rows */
static lookpic_t ex_pic(int kind, int w, int h);
static int ex_row(int r);
static unsigned ex_tick(int shown);
static unsigned g_ex_now;  /* this frame's number (ex_tick works on the pictures: once a frame) */
static void ex_blit(ov_canvas *c, const uint8_t *px, int W, int H, float x, float y, float w, float h, float alpha);
static void ex_scene(ov_canvas *c, int kind, float x, float y, float w, float h);
static int ex_draw(ov_canvas *c, float bx, float by, float bw, float bh);
static int g_ex_type = -1;  /* the example of "Text" types: its letters that are out now. -1 = it stands still, whole */
static int ex_type_tick(int shown);
static void ex_type_draw(ov_canvas *c, float bx, float by, float bw, float bh);  /* only the typed lines, over the picture (which leaves them out then) */
static float g_ex_lines[4];  /* .. and where they are (page units) */
/* Interface > Mini map away from the world map (owner 12-26: the picture changes with the choice, everywhere): a piece of the game's world map
 * (owner 12-27: in-game art; until then plain shapes) with the small map of that place on it. Place and size come from the same
 * function the game's own map uses (runtime/minimap.h), for this window and the chosen Picture size and Widescreen */
static int v2_mm_draw(ov_canvas *c, float bx, float by, float bw, float bh) {
    const int W = g_pix_w, H = g_pix_h;
    if ((g_sel != R_MMPLACE && g_sel != R_MMSIZE && g_sel != R_MMAREA) || padui_minimap() == 2) return 0;
    if (W <= 0 || H <= 0) return 1;
    const float fr = 3, f = fminf((bw - 2 * fr) / W, (bh - 2 * fr) / H), px = bx + (bw - W * f) / 2, py = by + (bh - H * f) / 2;
    const v2_geo g = v2_geo_of(&g_settings, W, H);
    const float vx = px + (W - g.vw) / 2 * f, vy = py + (H - g.vh) / 2 * f, vw = g.vw * f, vh = g.vh * f;
    bp_rect(px - fr, py - fr, W * f + 2 * fr, H * f + 2 * fr, 0, V2_WHITE, V2_WHITE, 1);
    bp_rect(px, py, W * f, H * f, 0, V2C(0, 0, 0), V2C(0, 0, 0), 1);
    ex_scene(c, LP_WORLD, vx, vy, vw, vh);
    const float fy = g.vh / g.s;  /* the field's own margins: enhance.c ws_ui_dx / ws_dy */
    const int wide = ws_margin(g.vw / g.s, 640), dx = ws_ui_margin_canvas(wide, fy), dy = ws_margin(fy, 384);
    const mm_in_t in = {1, dx, dy, wide - (int)ceilf((float)g_ws_side_inset / g.s), mm_touch(), 0, 0, (float)g_ws_hint_inset / g.s};
    float tx, ty, k;
    mm_free_layout(g_settings.mini_map_place, g_settings.mini_map_size, g_settings.mini_map_area, &in, (float)W, (float)H, g.s, &tx, &ty, &k);
    const float u = g.s * f, side = MM_SIDE * k * u, mx = px + W * f / 2 + (514 * k + tx - 320) * u, my = py + H * f / 2 + (52 * k + ty - 192) * u;
    bp_rect(mx, my, side, side, 0, V2C(0, 0, 0), V2C(0, 0, 0), .5f);
    { const lookpic_t m = ex_pic(LP_MINIMAP, 64, 64); if (m.px) ex_blit(c, m.px, m.w, m.h, mx, my, side, side, .62f); }  /* see-through, as the game's */
    bp_rect(mx + .47f * side, my + .47f * side, .06f * side, .06f * side, 0, V2C(244, 226, 60), V2C(244, 226, 60), 1);  /* where the party is */
    return 1;
}
typedef struct { uint8_t *px; const uint8_t *cap; int pw, W, H; float un, uo, step; v2_geo n, o; } v2_mini_t;
static void v2_mini_rows(void *user, int from, int to) {  /* rows of the copy of the frame, in the chosen layout (par_rows) */
    const v2_mini_t *const m = user;
    const uint8_t *const cap = m->cap;
    const int pw = m->pw, W = m->W, H = m->H;
    const float un = m->un, uo = m->uo, step = m->step;
    const v2_geo n = m->n, o = m->o;
    for (int y = from; y < to; y++) {
        for (int x = 0; x < pw; x++) {
            uint8_t *d = m->px + ((size_t)y * pw + x) * 4;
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
/* the picture in a box (page units): the window's shape fitted in it, centred, in a white frame */
static void v2_mini(ov_canvas *c, float bx, float by, float bw, float bh) {
    if (v2_mm_draw(c, bx, by, bw, bh)) return;
    if (ex_draw(c, bx, by, bw, bh)) return;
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
    int key[6] = {g_settings.widescreen, settings_scaling(&g_settings), settings_field_zoom(&g_settings), g_settings.pixel_mode, W, H};
    if (!g_v2_pv.px || g_v2_pv.w != pw || g_v2_pv.h != ph || g_v2_pv.serial != serial || memcmp(key, g_v2_pv.key, sizeof key)) {
        free(g_v2_pv.px);
        g_v2_pv.px = malloc((size_t)pw * ph * 4);
        if (!g_v2_pv.px) return;
        g_v2_pv.w = pw; g_v2_pv.h = ph; g_v2_pv.serial = serial; memcpy(g_v2_pv.key, key, sizeof key);
        v2_geo n = v2_geo_of(&g_settings, W, H), o = v2_geo_of(&g_v2_cap_set, W, H);
        float un = n.s / n.zf, uo = o.s / o.zf;  /* window pixels per game unit: chosen, copy */
        float step = (float)W / pw;              /* window pixels per box pixel */
        v2_mini_t m = {g_v2_pv.px, cap, pw, W, H, un, uo, step, n, o};
        par_rows(ph, 16, v2_mini_rows, &m);
    }
    for (int y = 0; y < ph; y++) {
        int cy = Y0 + y;
        if (cy < 0 || cy >= c->h || (ov_clip.on && (cy < ov_clip.y0 || cy >= ov_clip.y1))) continue;
        int x0 = X0 < 0 ? -X0 : 0, x1 = X0 + pw > c->w ? c->w - X0 : pw;
        if (ov_clip.on) { x0 = ov_clip.x0 - X0 > x0 ? ov_clip.x0 - X0 : x0; x1 = ov_clip.x1 - X0 < x1 ? ov_clip.x1 - X0 : x1; }
        if (x1 > x0) memcpy(c->px + ((size_t)cy * c->w + X0 + x0) * 4, g_v2_pv.px + ((size_t)y * pw + x0) * 4, (size_t)(x1 - x0) * 4);
    }
}

/* the box: the Rifts pages' (bluepage.c), in the menu's own window, the whole page dimmed */
static const char *v2_more_title(int r) {
    static char t[160];
    if (r == R_PIXIMP) return "Import pixel art";
    if (r == R_DATADIR) return "Data folder";  /* (its label is the path) */
    if (r == R_KEEPRM) return "Kept download";
    if (r == R_MMPLACE || r == R_MMSIZE || r == R_MMAREA) return row_label(r);
    if (r == R_BSTNOTE || r == R_BSTSHOW || r == R_BSTUNDO) return row_label(r);
    if (r == R_MFACES || r == R_DFACES || r == R_THEIGHT) return row_label(r);  /* (their labels in the groups are "Menus", "Portraits" and "Height") */
    if (r == R_MTEXT) return row_label(r);
    const char *const w = r == R_BWIDTH || r == R_BPOS || r == R_BSIZE ? "Battle windows: " : r == R_DWIDTH || r == R_DPOS || r == R_DSIZE ? "Dialog windows: " :
                          r == R_FF || r == R_FFMODE ? "Fast-forward: " : r == R_TSIZE || r == R_TMOVE || r == R_TBATTLE || r == R_TMENUS ? "Touch controls: " : "";  /* (these labels need their group's name) */
    snprintf(t, sizeof t, "%s%s", w, v2_label(r));
    const size_t n = strlen(t);
    if (n > 3 && !strcmp(t + n - 3, "...")) t[n - 3] = 0;
    return t;
}
static void v2t_window(ov_canvas *c, float x, float y, float w, float h);
static void v2_more_draw(ov_canvas *c, int w, int h, int touch) {
    const float k = g_v2_k;
    const int r = g_v2_more - 1;
    if (!v2_more_has(r)) return;
    const char *const why = row_off(r), *const text = v2_more_of(r, pack_source() != NULL);
    const bp_info_t b = bp_info_fit(why, text);
    bp_rect(-g_v2_ox / k, -g_v2_oy / k, w / k, h / k, 0, V2C(0, 0, 0), V2C(0, 0, 0), .5f);
    (touch ? v2t_window : v2_window)(c, 420, b.y, 1080, b.h);
    bp_info_text(&b, v2_more_title(r), why, text);
    if (test_getenv("FFD_SETTINGS_LOG")) {  /* TEST */
        static int gen = -1;  /* every row's box, once for each font: does it fit, has every row that shows a text */
        for (int q = 0, n = 0; gen != font_gen * 2 + font_menu && q <= R_COUNT; q++) {
            if (q == R_COUNT) { rt_log("settings: more info: %d texts looked at\n", n); gen = font_gen * 2 + font_menu; break; }
            if (!k_row_more[q]) { if (row_visible(q) && q < R_BACK) rt_log("settings: more info: NO TEXT for '%s'\n", row_label(q)); continue; }
            const bp_info_t t = bp_info_fit("The i-mode menu style has its own colours.", v2_more_of(q, 1));
            const float tw = bp_text_width(v2_more_title(q), 46);
            n++;
            rt_log("settings: more info '%s': size %.0f, height %.0f, title %.0f%s\n", v2_more_title(q), t.z, t.h, tw, t.h > 940 || tw > 960 ? " TOO BIG" : "");
        }
    }
}
static void v2_info_i(float cx, float cy, float d, int on) {  /* the small "i", as on the Rifts pages */
    const uint32_t c = on ? V2C(150, 232, 170) : V2C(96, 110, 190);
    bp_rect(cx - d / 2, cy - d / 2, d, d, d / 2, c, c, 1);
    bp_text_box(cx - d / 2, cy - d / 2, d, d, "i", d * .875f, on ? V2C(8, 12, 52) : V2_WHITE);
}
static int v2_info_shown(int r) { return g_v2_mouse && g_v2_col == 1 && r == g_sel && !g_v2_pop && !g_v2_cf && v2_more_has(r); }
/* the "i" stands where the up arrow would be (the row under the mouse is the first one): it goes first */
static int v2_info_near(float y) { return g_sel >= 0 && v2_info_shown(g_sel) && g_v2_oy + y * g_v2_k > (float)g_row_rect[g_sel][1] && g_row_rect[g_sel][3] > 0; }
/* over either layout: a pop-up, the Yes / No window, the large preview (not cached: they change) */
static void v2_fill_all(ov_canvas *c, int w, int h, uint32_t col) {  /* the whole canvas */
    if (!bp_shape('m', 0x46494c4cu, col, -g_v2_ox / g_v2_k, -g_v2_oy / g_v2_k, (float)w / g_v2_k, (float)h / g_v2_k)) ov_fill(c, 0, 0, w, h, col);
}
/* the Preview's picture as one shape; what: a number for all it is made of ('W': a message window in it casts its shadow over the edge) */
static void v2_mini_shape(ov_canvas *c, uint64_t what, float x, float y, float w, float h) { if (!bp_shape('W', (uint32_t)what, (uint32_t)(what >> 32), x, y, w, h)) v2_mini(c, x, y, w, h); }
static int g_wp_gen;  /* settings_winprev.inc: a window picture loaded or dropped */
static int v2_glides(void);
static uint64_t v2_mini_key(uint64_t h) {  /* a number for all the Preview's picture is made of */
    int cw, ch, ser = 0;
    gl1_capture(&cw, &ch, &ser);
    const int which = v2_winprev_has(g_sel) || ex_row(g_sel) ? g_sel + 1 : v2_battle_row(g_sel) ? -1 : 0;  /* (most rows show the same one: v2_mini) */
    /* (the examples: also when one of their pictures is ready, other faces are read, or the look changes. Owner 12-28: "Menus" kept its picture on "Dialogue") */
    const int n[12] = {ser, (int)savedpics_gen(), (int)g_wp_gen, which, padui_scene(), g_pix_w, g_pix_h, cw, (int)g_ex_now, ex_row(g_sel) ? custom_art_gen() : 0, ex_row(g_sel) && ctrlui_active(), g_ex_type >= 0};
    const char *const saved = v2_saved_name();
    return dirty_mix(dirty_mix(dirty_mix(h, n, sizeof n), &g_settings, sizeof g_settings), saved ? saved : "", saved ? strlen(saved) + 1 : 0);
}
static void v2_overlays(ov_canvas *c, int w, int h, int pv, uint64_t mini) {
    float k = g_v2_k;
    /* a pop-up over the menu (not cached: its rows change) */
    if (g_v2_pop) {
        const int *pr = k_pops[g_v2_pop].rows;
        int n = 0;
        while (pr[n] >= 0) n++;
        const float pw = 1100, rh = 56, sample = g_v2_pop == 1 ? 84 : 0, ph = 160 + n * rh + sample + 40, px = (1920 - pw) / 2, py = (1030 - ph) / 2;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2_window(c, px, py, pw, ph);
        bp_text_box(px, py + 20, pw, 92, k_pops[g_v2_pop].title, 44, V2_WHITE);
        bp_rect(px + 60, py + 112, pw - 120, 2, 0, V2_LINE, V2_LINE, 1);
        for (int i = 0; i < n; i++) v2_row_at(pr[i], px, pw, py + 132 + i * rh, rh, pr[i] == g_sel);
        if (sample) {  /* the colour as the menus show it: a row like the others, but only to look at. As wide as the sliders with their numbers */
            const float sy = py + 132 + n * rh, x0 = px + pw - 460 + 36, x1 = px + pw - 146 - 24;
            bp_text_vc(px + 118, sy, sample, "Preview", 34, V2_WHITE, 0);
            v2_swatch(x0, sy + 14, x1 - x0, sample - 28);
        }
    }

    if (g_v2_cf) {  /* the Yes / No window */
        char q[200];
        v2_question(g_v2_cf, q, sizeof q);
        const float pw = 960, ph = 320, px = (1920 - pw) / 2, py = (1030 - ph) / 2;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2_window(c, px, py, pw, ph);
        v2_cf_text(q, px, py + 40, pw, 120, 44);
        char left[120];
        if (v2_cf_saves(left, sizeof left)) bp_text_box(px, py + ph - 58, pw, 36, left, fp_fit(left, 28, pw - 80), V2_SOFT);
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

    if (g_v2_more) v2_more_draw(c, w, h, 0);
    if (g_v2_big && pv) {  /* X held (owner 12-20): the preview large over the menu, still following Left / Right */
        v2_fill_all(c, w, h, 0xC0100806u);
        v2_mini_shape(c, mini, 160, 60, 1600, 920);
    }
}
/* B ANDROID-SETTINGS-B.md 4: the page (1920 x 1080 units) fitted and centred inside the window's safe area (cutouts, gesture insets);
 * the backdrop still fills the window. TEST: FFD_TEST_SAFE_INSET=l,t,r,b (window pixels) as an inset on the desktop */
static float v2_mark_x(void) { return RX + RW - (v2_style_now() == 2 ? 80 : 72); }  /* the scroll arrows' middle */
static float v2_mark_y(float RHnow, int down) { return down ? RY + RHnow - (v2_style_now() == 2 ? 49 : 41) : RY + 103; }  /* clear of the thick frame */
static int v2_left_in(void) { return v2_style_now() == 2 ? 14 : 0; }  /* the thick style's frame is wider: the categories stand further left, clear of it (12-24) */
static int g_v2_lift, g_v2_inr;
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
    if (aw < w * .5f || ah < h * .5f) { l = t = r = 0; aw = (float)w; ah = (float)h; }  /* a nonsense inset: the whole window */
    float k = aw / 1920 < ah / 1080 ? aw / 1920 : ah / 1080;
    g_v2_k = k; g_v2_ox = l + (aw - 1920 * k) / 2; g_v2_oy = t + (ah - 1080 * k) / 2;
    g_v2_inr = (int)(r + .5f);
    g_v2_lift = (int)(b + .5f);  /* the desktop layout's key line (bp_keys_z) above the inset */
    static ov_canvas none;
    bp_view(&none, k, g_v2_ox, g_v2_oy);  /* 12-22: texts are measured (v2_help_fit) before the canvas is set up: with this scale, not the last page's */
}
#include "settings_touch.inc"  /* step 9: the touch layout */
#include "settings_winprev.inc"  /* owner 12-20: the window rows' drawn Preview */
#include "settings_examples.inc"
/* ---- the glide (owner 12-23: "It's easy to lose your place when scrolling"): the rows' window is 486 high over a Preview, 773 over the help line, so going from a
 * row with a Preview to one without moved everything at once. Now the window's height, the rows' height and the selected row's place run to their new values in
 * V2_GLIDE_MS, the lower window fades over, and the selected row stays where it is on the screen: only where the list or the window ends does it move. A new
 * move starts from what is on the screen, so input never waits. With a fixed clock (scripted pictures) nothing glides and every picture is the old
 * layout at rest. TEST: FFD_TEST_GLIDE=1 glides there too, a sixtieth of a second a frame;
 * FFD_TEST_GLIDE=rest: drawn by the glide's layers (below) in the old layout at rest, to compare with the pictures drawn in one piece */
#define V2_GLIDE_MS 150.f
#define V2_ROWFADE_MS 110.f
#define V2_ITEMS (V2_NG * (V2_NR + 1))
typedef struct { int row; const char *head; } v2_item_t;  /* row -1 = a group's heading; -2 = the app's own version, a quiet line under the last row of Saves & Data */
static const char *app_version_line(void) { static char t[48]; if (!t[0]) snprintf(t, sizeof t, "Version %s", datadir_app_version()); return t; }
static int v2_cat_data(int c) { return k_cats[c].g[2].rows[2] == R_LOGDIR; }  /* Saves & Data */
static int v2_items(v2_item_t *it) {
    int ni = 0;
    const v2_cat_t *C = &k_cats[g_v2_cat];
    for (int g = 0; g < V2_NG && C->g[g].name; g++) {
        int first = 1;
        const unsigned m = v2_shown(g_v2_cat, g);
        for (int i = 0; i < V2_NR && C->g[g].rows[i] >= 0; i++) {
            if (!(m >> i & 1)) continue;
            if (first && C->g[g].name[0]) { it[ni].row = -1; it[ni++].head = C->g[g].name; }
            first = 0;
            it[ni].row = C->g[g].rows[i]; it[ni++].head = NULL;
        }
    }
    if (v2_cat_data(g_v2_cat)) { it[ni].row = -2; it[ni++].head = app_version_line(); }
    return ni;
}
/* a heading takes 46 units, 52 after a group (the mockup's gap) */
static float v2_item_h(const v2_item_t *it, int i, float rh) { return it[i].row == -2 ? 42.f : it[i].row < 0 ? (i ? 52.f : 46.f) : rh; }
typedef struct { float tot, sely, groupy, showy, before, after, tail; } v2_place_t;  /* tail: what stands under the selected row when it is the last (the version), to be seen with it; */ /* the list's height; the selected row, its group's heading; what must show above it (its heading if it is the group's first); the row before it (as far as the pointer needs, below), the end of the row after it */
/* the list's row while a pop-up is open: the one that opened it (M 12-23: with the pop-up's own row, which is not in the list, the page went back to its top) */
static int v2_list_row(void) { return g_v2_pop ? g_v2_pop_from : g_sel; }
static v2_place_t v2_place(const v2_item_t *it, int ni, float rh) {
    const int sel = v2_list_row();
    v2_place_t p = {0, 0, 0, 0, 0, 0, 0};
    float hy = 0, last = 0, line = 0;  /* line: where the last row begins; last: the same, or the row before when it is under a heading (a pointer at the top edge must
                                       * meet a row, not the heading) */
    int next = 0;
    for (int i = 0; i < ni; i++) {
        if (it[i].row < 0) hy = p.tot;
        const float show = i && it[i - 1].row < 0 ? hy : p.tot;
        if (next && it[i].row >= 0) { p.after = p.tot + rh; next = 0; p.tail = 0; }
        else if (next) p.tail += v2_item_h(it, i, rh);
        if (it[i].row >= 0 && it[i].row == sel) { p.before = last; p.after = p.tot + rh; next = 1; p.sely = p.tot; p.groupy = hy; p.showy = show; }
        if (it[i].row >= 0) { last = show < p.tot ? line : p.tot; line = p.tot; }
        p.tot += v2_item_h(it, i, rh);
    }
    return p;
}
static float v2_scroll_rest(const v2_place_t *p, float rh, float avail) {  /* when the rows do not all fit, the selected row's group starts at the top */
    if (p->tot <= avail) return 0;
    float s = p->groupy;
    if (p->sely + rh + p->tail - s > avail) s = p->sely + rh + p->tail - avail;
    if (s < 0) s = 0;
    if (s > p->tot - avail) s = p->tot - avail;
    return s;
}
/* chosen with the mouse: the row before and the one after stay in view too. The list has no other way to go on for a mouse (the pad steps past the last row) */
static float v2_scroll_near(const v2_place_t *p, float rh, float avail, float s) {  /* as near to s as the row's own place allows */
    if (p->tot <= avail) return 0;
    const float a = g_v2_mouse ? p->before : p->showy, b = (g_v2_mouse ? p->after : p->sely + rh) + p->tail;
    if (s > a) s = a;
    if (s < b - avail) s = b - avail;
    if (s > p->tot - avail) s = p->tot - avail;
    return s < 0 ? 0 : s;
}
enum { GL_RH, GL_ROW, GL_Y, GL_MIX, GL_N };  /* the window's height, a row's height, the selected row's top on the page, the lower window: 0 the old, 1 the new */
static struct {
    int on, cat, sel, moving, low;   /* on: there is something on the screen to start from; low: which lower window (its key) */
    double t0, last;
    float from[GL_N], to[GL_N], now[GL_N], scroll, tot, alpha[V2_ITEMS];
} g_gl;
static void v2_glide_stop(void) { g_gl.on = 0; }  /* the next draw starts at rest */
static int v2_glides(void) {
    static int on = -1;
    const char *e = test_getenv("FFD_TEST_GLIDE");
    if (on < 0) on = e ? (strcmp(e, "rest") ? 2 : 3) : !getenv("FFD_FIXED_CLOCK") && !getenv("FFD113_FIXED_CLOCK");
    return on;
}
static double v2_glide_clock(void) {
    static double n;
    return v2_glides() == 2 ? (n += 1000. / 60) : (double)SDL_GetTicksNS() / 1e6;
}
/* one frame: where everything is now. RH, rh = the layout at rest; low = the lower window's key; top = the rows' top on the page */
static void v2_glide(const v2_item_t *it, int ni, float RH, float rh, int low, float top) {
    const double t = v2_glide_clock();
    const float avail = RH - 96 - 34;
    const v2_place_t p = v2_place(it, ni, rh);
    float to[GL_N] = {RH, rh, 0, 1};
    if (v2_glides() == 3) g_gl.on = 0;
    if (!g_gl.on) {  /* the menu opens, or the window has another size: at rest */
        to[GL_Y] = top + p.sely - v2_scroll_rest(&p, rh, avail);
        memcpy(g_gl.to, to, sizeof to); memcpy(g_gl.from, to, sizeof to);
        g_gl.t0 = t - 1000;
    } else if (g_gl.cat != g_v2_cat || g_gl.sel != v2_list_row() || g_gl.to[GL_RH] != RH || g_gl.to[GL_ROW] != rh || g_gl.tot != p.tot || g_gl.low != low) {
        memcpy(g_gl.from, g_gl.now, sizeof g_gl.from);
        if (g_gl.cat != g_v2_cat) {  /* another list: it is simply there, only the windows glide */
            to[GL_Y] = top + p.sely - v2_scroll_rest(&p, rh, avail);
            g_gl.from[GL_Y] = to[GL_Y];
        } else {
            const v2_place_t q = v2_place(it, ni, g_gl.now[GL_ROW]);  /* the row the hand is on now, where the screen has it */
            g_gl.from[GL_Y] = top + q.sely - g_gl.scroll;
            to[GL_Y] = top + p.sely - v2_scroll_near(&p, rh, avail, top + p.sely - g_gl.from[GL_Y]);
        }
        if (g_gl.low != low) g_gl.from[GL_MIX] = 0;
        memcpy(g_gl.to, to, sizeof to);
        g_gl.t0 = fmax(g_gl.last, t - 17);  /* already one step on its way in this frame */
    }
    float x = (float)((t - g_gl.t0) / V2_GLIDE_MS);
    x = x > 1 ? 1 : x < 0 ? 0 : x;
    const float e = 1 - (1 - x) * (1 - x) * (1 - x), step = g_gl.on ? (float)((t - g_gl.last) / V2_ROWFADE_MS) : 1;
    for (int i = 0; i < GL_N; i++) g_gl.now[i] = x >= 1 ? g_gl.to[i] : g_gl.from[i] + (g_gl.to[i] - g_gl.from[i]) * e;
    const float h = g_gl.now[GL_ROW], room = g_gl.now[GL_RH] - 96 - 34;
    g_gl.scroll = top + v2_place(it, ni, h).sely - g_gl.now[GL_Y];
    g_gl.moving = x < 1;
    float yy = top - g_gl.scroll;
    for (int i = 0; i < ni; i++) {  /* a row that is not whole in the window fades out, and back in (whole = its text: there is air above it) */
        const float ih = v2_item_h(it, i, h);
        const int in = yy >= top - (v2_glides() == 3 ? 1 : it[i].row < 0 ? 16 : 6) && yy + ih + (it[i].row == -1 ? h : 0) <= top + room + 1;
        float *a = &g_gl.alpha[i];
        if (!g_gl.on || g_gl.cat != g_v2_cat || it[i].row == g_sel) *a = (float)in;
        else if (*a != (float)in) { *a += in ? step : -step; *a = *a > 1 ? 1 : *a < 0 ? 0 : *a; if (*a != (float)in) g_gl.moving = 1; }
        if (it[i].row == g_sel) *a = 1;
        yy += ih;
    }
    g_gl.on = 1; g_gl.cat = g_v2_cat; g_gl.sel = v2_list_row(); g_gl.tot = p.tot; g_gl.low = low; g_gl.last = t;
}
/* the lower window: the Preview (help left, the real picture right) or the help lines; a note that needs a restart */
typedef struct { int pv, hn, shownote; float hz, HYv, HHv; const char *hs, *note; char hl[6][640]; } v2_low_t;
static int g_v2d_stale = 1;  /* the touch layout drew since (they share g_v2_cat_rect): the desktop layout draws again */
static void v2_low_draw(ov_canvas *c, v2_low_t *L, int parts) {  /* parts: 1 the texts, 2 the picture */
    if (!(parts & 1)) { v2_mini(c, BOXX, BOXY, BOXW, BOXH); return; }
    const int pv = L->pv, hn = L->hn;
    const float hz = L->hz, HYv = L->HYv, HHv = L->HHv;
    const char *hs = L->hs, *note = L->note;
    char (*hl)[640] = L->hl;
    int shownote = L->shownote;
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
            if ((parts & 2) && !g_v2_big) v2_mini(c, BOXX, BOXY, BOXW, BOXH);
        } else {
            int lines = hn + (note[0] != 0);
            float y0 = HYv + (HHv - lines * pitch) / 2 + hz * .8f;
            for (int i = 0; i < lines; i++) {
                const char *const t = i < hn ? hl[i] : note;
                const uint32_t col = i < hn ? V2_WHITE : V2_NOTE;
                if (font_menu) bp_text_line(HX + 48, HYv + (HHv - lines * pitch) / 2 + pitch * i, pitch, t, hz, col);  /* the pixel font's real height: clear of the frame */
                else bp_text(HX + 48, y0 + pitch * i, t, hz, col, 0);
            }
            g_hb = y0 + pitch * (hn - 1) + hz * .3f; g_nt = note[0] ? y0 + pitch * hn - hz * .8f : 0; g_wb = HYv + HHv;
        }
        if (test_getenv("FFD_SETTINGS_LOG")) {  /* TEST: every row the hand reaches once (the navigation pass) with its help fit; help that does not fit */
            static int seen[R_COUNT], cutl[R_COUNT];
            int fit = 1;
            { int c2; char t[6][640]; v2_wrap_n(hs, hz, pv ? BOXX - PX - 48 - 40 : HW - 96, t, 6, &c2); fit = !c2 && hn <= 6; for (int i = 0; i < hn; i++) if (bp_text_width(hl[i], hz) > (pv ? BOXX - PX - 48 - 40 : HW - 96) + 1) fit = 0; }
            if ((g_nt && g_nt <= g_hb) || (g_nt ? g_nt : g_hb) >= g_wb - 8) fit = 0;  /* overlap / clip: help bottom < note top < window bottom */
            if (g_v2_col == 1 && g_sel >= 0 && g_sel < R_COUNT && !seen[g_sel]++)
                rt_log("settings: row reached: %s / %s (help %s: size %.0f, %d lines, note %s; help bottom %.0f, note top %.0f, window bottom %.0f)%s%s | help: %s | preview line: %s\n",
                       k_cats[g_v2_cat].name, row_label(g_sel), pv ? "preview" : "window", hz, hn, pv ? (shownote ? "shown" : "dropped") : note[0] ? "shown" : "none", g_hb, g_nt, g_wb,
                       note[0] ? " note: " : "", note, hs, pv && shownote ? v2_pv_note() : "");
            if (!fit && g_sel >= 0 && g_sel < R_COUNT && !cutl[g_sel]++) rt_log("settings: help cut: %s (%zu characters)\n", row_label(g_sel), strlen(hs));
        }
    }
}
static float v2_end_room(void) { return LW - 94 + v2_left_in() - 24; }
static const char *v2_end_word(int r) {  /* "Back to game" in a wide font of the player's own: a pixel font's next smaller size is half as large */
    const char *t = row_label(r);
    return r == R_BACK && bp_text_width(t, 24) > v2_end_room() ? "Back to game" : t;
}
/* the right side: the title window's word, the categories, Back / Quit. parts: 1 the words, 2 the hand, 4 where clicks count; returns the hand's height on the page, < 0 none */
static float v2_right(int parts) {
    float hy = -1;
    /* right: the title window; the categories, a line, Back / Quit. The hand marks the category shown (the cursor while they have the focus) */
    if (parts & 1) bp_text_box(TX, TY, TW, TH, "Settings", 53, V2_WHITE);
    const float k = g_v2_k;
    float y = LY + 80;  /* M's recheck 2: rows 60 apart (were 62) and a little higher, so Quit's descenders clear the window's bottom frame */
    for (int c = 0; c < NCATS; c++) {
        if (!v2_cat_shown(c)) continue;
        int cur = c == g_v2_cat;
        float cz = 36;
        while (cz > 24 && bp_text_width(k_cats[c].name, cz) > LW - 94 + v2_left_in() - 24) cz -= 1;  /* (a wider font: the imported pixel font) */
        if (parts & 1) bp_text_vc(LX + 94 - v2_left_in(), y - 44, 62, k_cats[c].name, cz, V2_WHITE, 0);
        if ((g_v2_col == 0 && g_v2_left == c) || (g_v2_col == 1 && cur)) { hy = y - 13; if (parts & 2) (g_v2_col || g_v2_cf ? bp_hand_dim : bp_hand)(LX + 86 - v2_left_in(), hy, .8f); }
        y += 60;
        if (!(parts & 4)) continue;
        int *cr = g_v2_cat_rect[c];
        cr[0] = (int)(g_v2_ox + (LX + 20) * k); cr[1] = (int)(g_v2_oy + (y - 103) * k); cr[2] = (int)((LW - 40) * k); cr[3] = (int)(60 * k);
    }
    int e[3];
    const int ne = v2_ends(e);  /* the last entry stays where it is; a third one goes above, and the line with it */
    if (parts & 1) bp_rect(LX + 38, LY + (ne > 2 ? 532 : 586), LW - 76, 2, 0, V2_LINE, V2_LINE, 1);
    float bz = 36;  /* one size for all of them, the smallest that fits each (the imported pixel font is wider) */
    for (int i = 0; i < ne; i++) while (bz > 24 && bp_text_width(v2_end_word(e[i]), bz) > v2_end_room()) bz -= 1;
    for (int i = 0; i < ne; i++) while (bz > 20 && bp_text_width(v2_end_word(e[i]), bz) > v2_end_room() + 12) bz -= 1;  /* (smaller only when it would touch the frame) */
    for (int i = 0; i < ne; i++) {
        int r = e[i];
        float by = LY + 702 - 60 * (ne - 1 - i);
        if (parts & 1) bp_text_vc(LX + 94 - v2_left_in(), by - 44, 62, v2_end_word(r), bz, r == R_QUIT && g_quit_armed ? V2_ARMED : row_off(r) ? V2_DIM : V2_WHITE, 0);
        if (g_v2_col == 0 && g_v2_left == NCATS + i) { hy = by - 13; if (parts & 2) (g_v2_cf ? bp_hand_dim : bp_hand)(LX + 86 - v2_left_in(), hy, .8f); }
        if (!(parts & 4)) continue;
        int *rr = g_row_rect[r];
        rr[0] = (int)(g_v2_ox + (LX + 20) * k); rr[1] = (int)(g_v2_oy + (by - 43) * k); rr[2] = (int)((LW - 40) * k); rr[3] = (int)(60 * k);
    }
    return hy;
}
static int v2_no_change(void) { return g_v2_col == 1 && !value_row(g_sel); }  /* a row without a value: left / right do nothing there */
static void v2_keybar(ov_canvas *c, int style, int pv) {
    /* the key bar: what the player used last (pad buttons or keys), the mockup's words */
    const float k = g_v2_k;
    g_bp_keys_lift = g_v2_lift; g_bp_keys_right = g_v2_inr;
    if (g_v2_more) { static const int mb[1] = {OVG_B}; const char *const ml[1] = {"Close"}; bp_keys_z(c, k, style, mb, ml, 1, 27); }
    else if (g_v2_pop || g_v2_cf) { static const int pb[3] = {OVG_DPAD_UD, OVG_A, OVG_B}; const char *const pl[3] = {"Select", "Choose", g_v2_cf ? "No" : "Close"}; bp_keys_z(c, k, style, pb, pl, 3, 27); }
    else if (g_v2_col == 0) { static const int b0[6] = {OVG_DPAD_UD, OVG_L, OVG_R, OVG_Y, OVG_A, OVG_B}; const char *const l0[6] = {"Select", "", "Category", "Hold: see the game", "Open", "Close"}; bp_keys_z(c, k, style, b0, l0, 6, 27); }
    else {
        /* X does two things on a row with a preview: both are named; too long a line (a wide font): the preview's words get shorter, then "see the game" goes */
        static const char *const xl[3] = {"More info (hold: larger preview)", "More info (hold: larger)", "More info"};
        const int b[8] = {OVG_DPAD_UD, OVG_DPAD_LR, OVG_L, OVG_R, OVG_X, OVG_Y, OVG_A, OVG_B}, nc = v2_no_change(), info = v2_more_has(g_sel);
        const char *rm = test_getenv("FFD_TEST_KEYROOM");  /* TEST: only this percentage of the line's room */
        const float room = ((float)(c->w - g_v2_inr) - 12 * k) * (rm ? (float)atof(rm) / 100 : 1);
        for (int t = 0; t < 3; t++) {
            const char *const l[8] = {"Select", "Change", "", "Category", !pv ? "More info" : info ? xl[t] : "Hold: larger preview", "Hold: see the game", "Choose", "Back"};
            int bs[8], n = 0;
            const char *ls[8];
            for (int i = 0; i < 8; i++) if (!(i == 1 && nc) && !(i == 4 && !info && !pv) && !(i == 5 && (pv || t))) { bs[n] = b[i]; ls[n++] = l[i]; }
            if (t < 2 && bp_keys_width(k, style, bs, ls, n, 27) > room) continue;
            bp_keys_z(c, k, style, bs, ls, n, 27);
            break;
        }
    }
    g_bp_keys_lift = g_bp_keys_right = 0;  /* (the remap page's old draw places its own) */
}
/* ---- the live menu in layers (12-23, the glide at 4K): drawing the whole page in software for every step of the glide took ~45 ms at 3840x2160. So every
 * piece (a window, a row, a line of help, the hand ..) is drawn once into a picture of its own, kept by the graphics card and drawn again only when what it
 * shows changes (its hash); a step of the glide only places the pictures. All positions are whole pixels: at rest the page is the one drawn in one piece */
enum { VL_RIGHT, VL_KEYS, VL_TITLE = VL_KEYS + 2, VL_PWIN, VL_PIC, VL_HWIN, VL_LTXT = VL_HWIN + 3, VL_BAR = VL_LTXT + 4 /* two for the help, two for the Preview's text: each always of one size */, VL_BAR1 /* (the bar beside a Preview, and without one) */, VL_HAND, VL_MARK, VL_ARROWS = VL_MARK + 4, VL_RWIN = VL_ARROWS + V2_AR_N, VL_OVER = VL_RWIN + 2, VL_INFO, VL_TYPE /* the example's typed lines */, VL_HEAD, VL_ROW = VL_HEAD + NCATS * V2_NG, VL_N = VL_ROW + R_COUNT };
_Static_assert(VL_N <= GL1_LAYER_MAP, "gl1.h: more layers");
static struct { int x, y, w, h; uint64_t hash; } g_vl[VL_N];  /* window pixels */
static struct { int id; float x, y, w, h, u0, v0, u1, v1, a; } g_vq[128];  /* what the last page is made of */
static int g_vqn, g_vq_w, g_vq_h, g_vl_drawn;  /* (g_vl_drawn: TEST, layers drawn anew) */
#define VL_FAR (1 << 20)  /* no edge */
typedef struct { int pv, slot, win; float top; } v2l_low_t;  /* a lower window from `top` down: the Preview, or the help window for up to 2, 3, 4 lines (win 0..2); its texts in slot 0 / 1 */
static uint64_t v2l_h(uint64_t h, const void *p, size_t n) { for (const uint8_t *b = p; n--; b++) h = (h ^ *b) * 1099511628211ull; return h; }
static uint64_t v2l_hs(uint64_t h, const char *s) { return s ? v2l_h(h, s, strlen(s) + 1) : h * 31 + 7; }
static uint64_t v2l_hi(uint64_t h, int v) { return v2l_h(h, &v, sizeof v); }
static struct { ov_canvas c; float ox, oy; } g_vld;  /* the layer being drawn */
/* a layer's place on the page; 1: it must be drawn now (to &g_vld.c, with the page's own coordinates), then v2l_end */
static uint64_t g_vl_t;
static int v2l_begin(int id, float x, float y, float w, float h, uint64_t hash) {
    const float k = g_v2_k;
    const int x0 = (int)floorf(g_v2_ox + x * k), y0 = (int)floorf(g_v2_oy + y * k), x1 = (int)ceilf(g_v2_ox + (x + w) * k), y1 = (int)ceilf(g_v2_oy + (y + h) * k);
    if (g_vl[id].hash == hash && g_vl[id].x == x0 && g_vl[id].y == y0 && g_vl[id].w == x1 - x0 && g_vl[id].h == y1 - y0 && gl1_overlay_layer_has(id, x1 - x0, y1 - y0)) return 0;
    g_vl[id].hash = hash; g_vl[id].x = x0; g_vl[id].y = y0; g_vl[id].w = x1 - x0; g_vl[id].h = y1 - y0;
    g_vl_t = SDL_GetTicksNS();
    ov_begin(&g_vld.c, x1 - x0, y1 - y0, 0);
    g_vld.ox = g_v2_ox; g_vld.oy = g_v2_oy;
    g_v2_ox -= (float)x0; g_v2_oy -= (float)y0;
    bp_view(&g_vld.c, k, g_v2_ox, g_v2_oy);
    ov_over = 1;
    return 1;
}
static void v2l_end(int id) {
    ov_over = 0;
    g_v2_ox = g_vld.ox; g_v2_oy = g_vld.oy;
    bp_view(&g_vld.c, g_v2_k, g_v2_ox, g_v2_oy);
    const uint64_t t = SDL_GetTicksNS();
    gl1_overlay_layer_put(id, g_vld.c.px, g_vld.c.w, g_vld.c.h);
    g_vl_drawn++;
    static int slow = -1;  /* FFD_PARTS_SLOW=ms, as bp_parts: a line for each piece that took so long */
    if (slow < 0) { const char *e = getenv("FFD_PARTS_SLOW"); slow = e ? atoi(e) : 0; }
    if (slow > 0 && SDL_GetTicksNS() - g_vl_t >= (uint64_t)slow * 1000000)
        rt_log("parts: layer %d, %dx%d: drawn in %.1f ms, sent in %.1f (%s)\n", id, g_vld.c.w, g_vld.c.h, (double)(t - g_vl_t) / 1e6, (double)(SDL_GetTicksNS() - t) / 1e6, g_sel >= 0 && g_sel < R_COUNT ? row_label(g_sel) : "");
}
/* a layer moved by dx, dy pixels, only its part between the window's rows c0 and c1 */
static void v2l_put(int id, int dx, int dy, int c0, int c1, float a) {
    const int y = g_vl[id].y + dy, y0 = y > c0 ? y : c0, y1 = y + g_vl[id].h < c1 ? y + g_vl[id].h : c1, n = g_vqn;
    if (y1 <= y0 || a <= 0 || n >= (int)(sizeof g_vq / sizeof g_vq[0])) return;
    const float H = (float)g_vl[id].h;
    g_vq[n].id = id; g_vq[n].x = (float)(g_vl[id].x + dx); g_vq[n].y = (float)y0; g_vq[n].w = (float)g_vl[id].w; g_vq[n].h = (float)(y1 - y0);
    g_vq[n].u0 = 0; g_vq[n].u1 = 1; g_vq[n].v0 = (float)(y0 - y) / H; g_vq[n].v1 = (float)(y1 - y) / H; g_vq[n].a = a;
    g_vqn++;
}
static void v2l_put_all(int id) { v2l_put(id, 0, 0, -VL_FAR, VL_FAR, 1); }
/* a window drawn for another height: its ends as they are, its middle stretched */
static void v2l_put_tall(int id, int h, int cap0, int cap1) {
    const int H = g_vl[id].h, y = g_vl[id].y, n = g_vqn;
    if (h == H || H <= cap0 + cap1 || h <= cap0 + cap1 || n + 3 > (int)(sizeof g_vq / sizeof g_vq[0])) { v2l_put_all(id); return; }
    const int d[4] = {0, cap0, h - cap1, h}, u[4] = {0, cap0, H - cap1, H};
    for (int i = 0; i < 3; i++) {
        g_vq[n + i].id = id; g_vq[n + i].x = (float)g_vl[id].x; g_vq[n + i].w = (float)g_vl[id].w; g_vq[n + i].y = (float)(y + d[i]); g_vq[n + i].h = (float)(d[i + 1] - d[i]);
        g_vq[n + i].u0 = 0; g_vq[n + i].u1 = 1; g_vq[n + i].v0 = (float)u[i] / (float)H; g_vq[n + i].v1 = (float)u[i + 1] / (float)H; g_vq[n + i].a = 1;
    }
    g_vqn += 3;
}
/* what lies over the menu (a pop-up, Yes / No, More info, the large preview): not a layer but a kept overlay as large as the page, where bp_parts draws and sends only what changed */
enum { OVER_SLOT = 3 };  /* gl1_overlay_rgba_keep's */
static struct { ov_canvas c; dirty_t parts; int send; } g_vov;
typedef struct { int w, h, pv; uint64_t mini; } v2l_over_t;
static void v2l_over_draw(void *user, ov_canvas *c) {
    const v2l_over_t *const o = user;
    bp_view(c, g_v2_k, g_v2_ox, g_v2_oy);
    v2_overlays(c, o->w, o->h, o->pv, o->mini);
}
static void v2l_over(int w, int h, uint64_t env, int pv, unsigned page) {
    v2l_over_t o = {w, h, pv, v2l_hi(env, (int)page)};
    ov_over = 1;
    g_vov.send |= bp_parts(&g_vov.parts, &g_vov.c, w, h, OVER_SLOT, env, v2l_over_draw, &o);
    ov_over = 0;
    bp_view(&g_vld.c, g_v2_k, g_v2_ox, g_v2_oy);
    if (g_vov.c.px && g_vqn < (int)(sizeof g_vq / sizeof g_vq[0])) g_vq[g_vqn++].id = VL_OVER;
}
static int v2l_show(void) {  /* the page as it was put together last; 0: a picture is gone (a new graphics device), draw again */
    if (!g_vqn) return 0;
    for (int i = 0; i < g_vqn; i++) if (g_vq[i].id != VL_OVER && !gl1_overlay_layer_has(g_vq[i].id, g_vl[g_vq[i].id].w, g_vl[g_vq[i].id].h)) return 0;
    if (!g_v2_big) gl1_overlay_fill(0, 0, g_vq_w, g_vq_h, 11 / 255.f, 14 / 255.f, 34 / 255.f, 180 / 255.f);  /* the mockup's dark background */
    const int lit = v2_scroll_lit();
    for (int i = 0; i < g_vqn; i++) if (g_vq[i].id == VL_OVER) { gl1_overlay_rgba_keep(g_vov.c.px, g_vov.c.w, g_vov.c.h, 0, 0, OVER_SLOT, g_vov.send); g_vov.send = 0; }
    else gl1_overlay_layer_draw(g_vq[i].id + (g_vq[i].id == VL_MARK || g_vq[i].id == VL_MARK + 2 ? lit : 0), g_vq[i].x, g_vq[i].y, g_vq[i].w, g_vq[i].h, g_vq[i].u0, g_vq[i].v0, g_vq[i].u1, g_vq[i].v1, g_vq[i].a);
    return 1;
}
static void v2l_put_low(const v2l_low_t *s, int split, float a, float b) {  /* a lower window: alpha a above the row `split`, b from there down */
    const int l[3] = {s->pv ? VL_PWIN : VL_HWIN + s->win, VL_LTXT + s->slot + (s->pv ? 2 : 0), VL_PIC};
    for (int i = 0; i < (s->pv ? 3 : 2); i++) { v2l_put(l[i], 0, 0, -VL_FAR, split, a); v2l_put(l[i], 0, 0, split, VL_FAR, b); }
    if (s->pv && g_ex_type >= 0) { v2l_put(VL_TYPE, 0, 0, -VL_FAR, split, a); v2l_put(VL_TYPE, 0, 0, split, VL_FAR, b); }
}
/* the windows, each at the size it has at rest; 1: it was drawn just now. RH: the rows' window over the help line is drawn once, at its usual height (a longer
 * help takes a little of it: stretched, v2l_put_tall) */
static struct { unsigned turn; int only, late; } g_vlw;  /* only: just the colour changed, below a pop-up: the windows follow one a frame (turn); late: one of them still has to */
static int v2l_later(int which, int id, uint64_t hash) {  /* which: 0 the right side, 1 the help's window, 2 the rows' window */
    if (!g_vlw.only || g_vl[id].hash == hash || !gl1_overlay_layer_has(id, g_vl[id].w, g_vl[id].h) || g_vlw.turn % 3 == (unsigned)which) return 0;
    return g_vlw.late = 1;
}
static int v2l_window(int id, float x, float y, float w, float h, uint64_t env) {
    if (v2l_later(id >= VL_RWIN ? 2 : 1, id, env)) return 0;
    if (!v2l_begin(id, x - 34, y - 26, w + 68, h + 70, env)) return 0;
    v2_window(&g_vld.c, x, y, w, h);
    v2l_end(id);
    return 1;
}
static uint64_t v2l_env(int w, int h, int colour) {  /* what every piece depends on */
    const float f[3] = {g_v2_k, g_v2_ox, g_v2_oy};
    const int n[6] = {w, h, v2_style_now(), font_gen, font_menu, colour ? g_settings.window_color : 0};
    return v2l_h(v2l_h(14695981039346656037ull, f, sizeof f), n, sizeof n);
}
static void v2l_mark(int down, float top, uint64_t env) {  /* a scroll arrow, dark and lit (VL_MARK + 2 down + lit); placed as the dark one, v2l_show takes the one of now */
    for (int lit = 0; lit < 2; lit++) {
        const int id = VL_MARK + 2 * down + lit;
        if (v2l_begin(id, v2_mark_x() - V2_SM_W / 2 - 2, top - 4, V2_SM_W + 4, V2_SM_H + 10, env)) { v2_scroll_mark(v2_mark_x(), top, down, lit); v2l_end(id); }
    }
}
static unsigned g_vl_page;  /* a new number for every page that is not the last one */
enum { VL_REST = 52 };  /* how high a row is drawn */
static int v2l_row(int r, uint64_t env_t) {  /* a row as if it were the list's first; 1: drawn just now */
    const float top = RY + 96;
    char v[96] = "";
    if (value_row(r)) row_value(r, v, sizeof v); else if (r == R_PIXIMP) snprintf(v, sizeof v, "%s", art_sign());
    const int armed = (r == R_QUIT && g_quit_armed) || (r == R_REMOVE && g_remove_armed) || (r == R_RESTORE && g_bk_armed) || (r == R_REFILL && g_help_armed[0]) || (r == R_ADDGIL && g_help_armed[1]);
    const int n[6] = {r, armed, value_row(r), row_off(r) != NULL, r == R_VOLUME ? g_settings.volume : r == R_WINPOP || r == R_WINR || r == R_WING || r == R_WINB ? g_settings.window_color : 0, r == R_DATADIR || r == R_RESTORE ? (int)g_vl_page : 0};
    if (!v2l_begin(VL_ROW + r, RX + 100, top, RW - 130, VL_REST, v2l_hs(v2l_hs(v2l_h(env_t, n, sizeof n), v2_label(r)), v))) return 0;
    int at[3][4];  /* where clicks on it count: v2_row_at notes that for the place it draws at, but the page shows it elsewhere or (v2l_ahead) not at all */
    memcpy(at[0], g_row_rect[r], sizeof at[0]); memcpy(at[1], g_left_rect[r], sizeof at[1]); memcpy(at[2], g_right_rect[r], sizeof at[2]);
    v2_row_at(r, RX, RW, top, VL_REST, -1);
    memcpy(g_row_rect[r], at[0], sizeof at[0]); memcpy(g_left_rect[r], at[1], sizeof at[1]); memcpy(g_right_rect[r], at[2], sizeof at[2]);
    v2l_end(VL_ROW + r);
    return 1;
}
static int v2l_head(int id, const v2_item_t *it, uint64_t env_t) {  /* a group's heading, the same way */
    const float top = RY + 96;
    if (!v2l_begin(id, RX + 60, top, RW - 80, 52, v2l_hs(env_t, it->head))) return 0;
    bp_text(RX + 68, top + 46 - 6, it->head, it->row == -2 ? 24 : 27, it->row == -2 ? V2_DIM : V2_GROUP, 0);
    v2l_end(id);
    return 1;
}
static void v2l_rows_drop(void) {  /* the menu closes: the rows' pictures go (the windows stay for the next time: they are what makes opening it long) */
    size_t all = 0, rows = 0;
    int n = 0;
    for (int id = 0; id < VL_N; id++) {
        if (g_vl[id].w < 1 || !gl1_overlay_layer_has(id, g_vl[id].w, g_vl[id].h)) continue;
        const size_t b = (size_t)g_vl[id].w * (size_t)g_vl[id].h * 4;
        all += b;
        if (id < VL_HEAD) continue;
        rows += b; n++;
        gl1_overlay_layer_put(id, (const uint8_t[4]){0}, 1, 1);
        g_vl[id].w = g_vl[id].h = 0;
    }
    if (all) rt_log("settings: %.1f MB of pictures were kept, %d rows of them given back with %.1f MB\n", (double)all / 1e6, n, (double)rows / 1e6);
    g_vqn = 0;
}
static void v2l_ahead(int w, int h) {  /* the menu rests: one piece a frame that a later press may need, so that no press has to draw it */
    static unsigned done;
    if (g_v2_pop) return;  /* (the colour sliders: between two steps it would draw windows for a colour that is gone at the next) */
    const uint64_t env = v2l_env(w, h, 1), env_t = v2l_env(w, h, 0);
    if (v2l_window(VL_PWIN, PX, PY, PW, PH, env) || v2l_window(VL_RWIN, RX, RY, RW, RH_P, env) || v2l_window(VL_RWIN + 1, RX, RY, RW, RH_H, env) || v2l_window(VL_HWIN, HX, HY, HW, HH, env)) return;
    if (done == g_vl_page) return;
    const int cat = g_v2_cat;
    int drew = 0;
    bp_view(&g_vld.c, g_v2_k, g_v2_ox, g_v2_oy);
    for (int d = 0; d < 3 && !drew; d++) {  /* the rows of this category, of the next one and of the one before */
        int c = cat;
        if (d) do c = (c + (d == 1 ? 1 : NCATS - 1)) % NCATS; while (!v2_cat_shown(c) && c != cat);
        v2_item_t it[V2_ITEMS];
        g_v2_cat = c;
        const int ni = v2_items(it);
        for (int i = 0, heads = 0; i < ni && !drew; i++) drew = it[i].row < 0 ? v2l_head(VL_HEAD + c * V2_NG + heads++, &it[i], env_t) : v2l_row(it[i].row, env_t);
        g_v2_cat = cat;
    }
    if (!drew) done = g_vl_page;
}
static void v2l_draw(int w, int h, const v2_item_t *it, int ni, float RH, float rh, v2_low_t *L, int style, int same) {
    const float k = g_v2_k, top = RY + 96;
    const int pv = L->pv;
    static v2l_low_t lo, was;
    if (!same) g_vl_page++;
    const unsigned page = g_vl_page;
    if (g_vq_w != w || g_vq_h != h) g_gl.on = 0;
    g_vq_w = w; g_vq_h = h; g_vqn = 0;
    const uint64_t env = v2l_env(w, h, 1), env_t = v2l_env(w, h, 0);  /* (the texts do not follow the menu colour) */
    const Uint64 t0 = SDL_GetTicksNS();
    static uint64_t last_t;
    g_vlw.turn++; g_vlw.late = 0; g_vlw.only = g_v2_pop && last_t == env_t;
    last_t = env_t;

    for (int r = 0; r < R_COUNT; r++) { memset(g_row_rect[r], 0, sizeof g_row_rect[r]); memset(g_left_rect[r], 0, sizeof g_left_rect[r]); memset(g_right_rect[r], 0, sizeof g_right_rect[r]); }
    memset(g_v2_cat_rect, 0, sizeof g_v2_cat_rect);
    bp_view(&g_vld.c, k, g_v2_ox, g_v2_oy);
    const float hand = v2_right(4);

    /* the glide; which lower window it fades from */
    const int low = pv ? -1 : (int)(L->HYv * 16);
    if (!g_gl.on || low != g_gl.low) {
        was = lo;
        lo.slot = !was.slot; lo.pv = pv; lo.top = pv ? PY : L->HYv; lo.win = L->HHv <= HH ? 0 : L->HHv <= 40 + 3 * 41 + 20 ? 1 : 2;
        if (!g_gl.on) was = lo;
    }
    v2_glide(it, ni, RH, rh, low, top);
    const float RHn = g_gl.now[GL_RH], rhn = g_gl.now[GL_ROW];
#define VPX(units) ((int)lroundf((units) * k))

    if (g_v2_big && pv) {  /* X held: only the large picture and the key bar */
        v2l_over(w, h, env_t, pv, page);
    } else {
        {   /* the title window and the categories */
            uint64_t q = v2l_hi(env, g_quit_armed);
            for (int c = 0; c < NCATS; c++) if (v2_cat_shown(c)) q = v2l_hs(v2l_hi(q, c), k_cats[c].name);
            q = v2l_hi(v2l_hs(v2l_hs(q, row_label(R_BACK)), row_label(R_QUIT)), !row_visible(R_TITLE_B) ? 0 : row_off(R_TITLE_B) ? 1 : 2);
            if (!v2l_later(0, VL_RIGHT, q) && v2l_begin(VL_RIGHT, LX - 34, TY - 26, LW + 68, LY + LH + 44 - (TY - 26), q)) { v2_window(&g_vld.c, TX, TY, TW, TH); v2_window(&g_vld.c, LX, LY, LW, LH); v2_right(1); v2l_end(VL_RIGHT); }
            v2l_put_all(VL_RIGHT);
        }
        {   /* the lower window */
            uint64_t q = v2l_hs(v2l_hi(v2l_hi(env_t, L->shownote), (int)(L->hz * 16)), L->note);
            for (int i = 0; i < L->hn; i++) q = v2l_hs(q, L->hl[i]);
            if (pv) {
                v2l_window(VL_PWIN, PX, PY, PW, PH, env);
                if (v2l_begin(VL_LTXT + 2 + lo.slot, PX + 40, PY + 26, BOXX - 10 - (PX + 40) /* (always as wide: a texture of another size has to be made first, that takes longer than to send this one) */, PH - 30, v2l_hs(q, v2_pv_note()))) { v2_low_draw(&g_vld.c, L, 1); v2l_end(VL_LTXT + 2 + lo.slot); }
                if (v2l_begin(VL_PIC, BOXX - 6, BOXY - 6, BOXW + 12, BOXH + 12, v2_mini_key(env_t))) { v2_low_draw(&g_vld.c, L, 2); v2l_end(VL_PIC); }
                if (g_ex_type >= 0 && v2l_begin(VL_TYPE, g_ex_lines[0], g_ex_lines[1], g_ex_lines[2], g_ex_lines[3], v2l_hi(v2_mini_key(env_t), g_ex_type))) { ex_type_draw(&g_vld.c, BOXX, BOXY, BOXW, BOXH); v2l_end(VL_TYPE); }  /* (a letter more: only this piece is drawn) */
            } else {
                v2l_window(VL_HWIN + lo.win, HX, L->HYv, HW, L->HHv, env);
                if (v2l_begin(VL_LTXT + lo.slot, HX + 40, L->HYv + 4, HW - 60, L->HHv - 6, q)) { v2_low_draw(&g_vld.c, L, 1); v2l_end(VL_LTXT + lo.slot); }
            }
            const float m = g_gl.now[GL_MIX], b = m < .5f ? 1 : 2 * (1 - m);  /* where both windows are, the old one stays whole under the new one until it covers it: no dip */
            const int split = (int)lroundf(g_v2_oy + (lo.top > was.top ? lo.top : was.top) * k);
            if (m < 1) v2l_put_low(&was, split, was.top < lo.top ? 1 - m : b, b);
            v2l_put_low(&lo, split, m, m);
        }
        {   /* the rows' window */
            const int id = VL_RWIN + !pv;
            const float full = pv ? RH_P : RH_H;
            v2l_window(id, RX, RY, RW, full, env);
            v2l_put_tall(id, g_vl[id].h + VPX(RHn - full), VPX(26 + 22), VPX(44 + 22));
            if (v2l_begin(VL_TITLE, RX + 20, RY + 8, RW - 40, 88, v2l_hs(env_t, k_cats[g_v2_cat].name))) {
                bp_text_box(RX, RY + 8, RW, 84, k_cats[g_v2_cat].name, 46, V2_WHITE);
                bp_rect(RX + 48, RY + 92, RW - 96, 2, 0, V2_LINE, V2_LINE, 1);
                v2l_end(VL_TITLE);
            }
            v2l_put_all(VL_TITLE);
        }
        {   /* the rows: each drawn as if it were the list's first, then moved; kept when another category is shown */
            const float avail = RHn - 96 - 34, rest = VL_REST;
            const int c0 = (int)(g_v2_oy + top * k) - 1, c1 = (int)(g_v2_oy + (top + avail + 22) * k) + 2;
            float yy = top - g_gl.scroll;
            for (int i = 0, heads = 0; i < ni; i++) {
                const float ih = v2_item_h(it, i, rhn), al = g_gl.alpha[i];
                const int r = it[i].row, id = r < 0 ? VL_HEAD + g_v2_cat * V2_NG + heads++ : VL_ROW + r;
                if (al > 0 && r < 0) {
                    v2l_head(id, &it[i], env_t);
                    v2l_put(id, 0, VPX(yy + ih - 46 - top), c0, c1, al);
                } else if (al > 0) {
                    const int sel = r == g_sel;
                    if (sel && g_v2_col == 1 && !g_v2_pop) {
                        const int bar = pv ? VL_BAR : VL_BAR1;
                        if (v2l_begin(bar, RX + 34, top, RW - 70, rh, env_t)) { v2_row_bar(RX, RW, top, rh); v2l_end(bar); }
                        v2l_put(bar, 0, VPX(yy - top + (rhn - rh) / 2), c0, c1, al);
                    }
                    v2l_row(r, env_t);
                    const int dy = VPX(yy - top + (rhn - rest) / 2);
                    v2l_put(id, 0, dy, c0, c1, al);
                    if (value_row(r)) {
                        const int ar = v2_row_arrow(r);
                        if (v2l_begin(VL_ARROWS + ar, RX + RW - 466, top, 326, rest, env_t)) { v2_row_arrows(RX, RW, top, rest, k_v2_arrow[ar]); v2l_end(VL_ARROWS + ar); }
                        v2l_put(VL_ARROWS + ar, 0, dy, c0, c1, al);
                    }
                    if (v2_info_shown(r)) {
                        if (v2l_begin(VL_INFO, RX + RW - 84, top, 40, rest, env_t)) { v2_info_i(RX + RW - 64, top + rest / 2, 32, 1); v2l_end(VL_INFO); }
                        v2l_put(VL_INFO, 0, dy, c0, c1, al);
                    }
                    if (al >= .5f) v2_row_rects(r, RX, RW, yy, rhn);
                    else { memset(g_row_rect[r], 0, sizeof g_row_rect[r]); memset(g_left_rect[r], 0, sizeof g_left_rect[r]); memset(g_right_rect[r], 0, sizeof g_right_rect[r]); }
                }
                yy += ih;
            }
            const float hx = RX + 118 - 10, hy = top + rest / 2;  /* the hand: one picture for the rows and the categories */
            if (v2l_begin(VL_HAND, hx - 92, hy - 26, 104, 78, env_t)) { bp_hand(hx, hy, .8f); v2l_end(VL_HAND); }
            if (g_v2_col == 1 && !g_v2_pop) v2l_put(VL_HAND, 0, VPX(g_gl.now[GL_Y] + rhn / 2 - hy), -VL_FAR, VL_FAR, g_v2_cf ? BP_HAND_DIM : 1);
            if (hand >= 0) v2l_put(VL_HAND, VPX(LX + 86 - v2_left_in() - hx), VPX(hand - hy), -VL_FAR, VL_FAR, g_v2_col || g_v2_cf ? BP_HAND_DIM : 1);  /* (dimmed: the hand is on the rows, or on the Yes / No) */
            if (g_gl.scroll < yy + g_gl.scroll - top - avail - .5f) {
                v2l_mark(1, top, env_t);
                v2l_put(VL_MARK + 2, 0, VPX(v2_mark_y(RHn, 1) - top), -VL_FAR, VL_FAR, 1);
            }
            if (g_gl.scroll > .5f && !v2_info_near(top + 34)) { v2l_mark(0, top, env_t); v2l_put(VL_MARK, 0, VPX(v2_mark_y(RHn, 0) - top), -VL_FAR, VL_FAR, 1); }
        }
        if (g_v2_pop || g_v2_cf || g_v2_more) {
            v2l_over(w, h, env_t, pv, page);
        }
    }
#undef VPX
    {   /* the key bar */
        const float bar = (float)(g_v2_lift + (int)(50 * k + .5f));  /* (bp_keys_z's own height) */
        int n[10 + RM_COUNT * 4] = {style, pv, g_v2_pop, g_v2_cf, g_v2_col, g_v2_lift, g_settings.button_glyphs, v2_no_change(), g_v2_inr, g_v2_more ? 1 : v2_more_has(g_sel) ? 2 : 0};
        memcpy(n + 10, remap_pad, sizeof remap_pad); memcpy(n + 10 + RM_COUNT, remap_key, sizeof remap_key); memcpy(n + 10 + RM_COUNT * 3, remap_pad2, sizeof remap_pad2);  /* (the buttons are drawn as bound) */
        const float ox = g_v2_ox, oy = g_v2_oy;
        g_v2_ox = 0; g_v2_oy = (float)h - bar;  /* (in window pixels: the bar is as wide as the window) */
        const int id = VL_KEYS + pv, must = v2l_begin(id, 0, 0, (float)w / k - .001f, bar / k - .001f, v2l_h(env_t, n, sizeof n));
        if (must) { v2_keybar(&g_vld.c, style, pv); v2l_end(id); }
        g_v2_ox = ox; g_v2_oy = oy;
        bp_view(&g_vld.c, k, ox, oy);
        v2l_put_all(id);
    }
    v2l_show();
    if (v2_glides() == 1 && g_gl.moving) {  /* drawing pieces anew must not eat steps of the glide: its clock stands still for that long */
        const double ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
        if (ms > 5) { g_gl.t0 += ms - 5; g_gl.last += ms - 5; }
    }
}
static void v2_draw_page(int w, int h) {
    if (g_v2_more && (g_v2_more != g_sel + 1 || !row_visible(g_sel))) g_v2_more = 0;  /* its row went away */
    v2_note_row();  /* the row each category is left on (v2_set_cat) */
    if (v2t_on()) { g_v2d_stale = 1; g_gl.on = 0; v2t_draw(w, h); return; }
    g_v2t_stale = 1;
    static ov_canvas base, cv;
    static int bw, bh, bc = -1, bs = -1, bp = -1;
    v2_fit(w, h);
    float k = g_v2_k;
    static float box, boy;
    if (box != g_v2_ox || boy != g_v2_oy) { box = g_v2_ox; boy = g_v2_oy; bw = 0; g_gl.on = 0; }  /* the safe area moved: draw the windows again */
    if (!g_v2_pop && !g_v2_cf && g_v2_left < NCATS) {  /* a row that went away (Remove custom assets): the category's first row */
        int l[V2_NG * V2_NR], n = v2_rows(g_v2_cat, l), i = 0;
        while (i < n && l[i] != g_sel) i++;
        if (i == n && n) select_row(l[0]);
    }
    int pv = g_v2_col == 1 && !g_v2_pop && !g_v2_cf && v2_has_preview(g_sel);  /* this row has a preview: the Preview window */
    if (!pv || g_v2_more) g_v2_big = 0;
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
    const int live = v2_glides() != 0;
    int same;  /* only the glide goes on */
    {
        struct { unsigned in, sig, ex; int ty, w, h, st, fg, ser, sg, wg, pop, cf, cfy, more, mouse, sel, cat, col, left, big, peek, pv, style, lift; float ox, oy; settings_t set; } key;
        memset(&key, 0, sizeof key);
        int cw, ch;
        key.in = g_ui_inputs; key.w = w; key.h = h; key.st = v2_style_now(); key.fg = font_gen * 2 + font_menu; gl1_capture(&cw, &ch, &key.ser);
        key.sg = savedpics_gen(); key.wg = g_wp_gen; key.ex = g_ex_now = ex_tick(pv); key.ty = ex_type_tick(pv); key.pop = g_v2_pop; key.cf = g_v2_cf; key.cfy = g_v2_cf_yes; key.sel = g_sel; key.cat = g_v2_cat;
        key.col = g_v2_col; key.left = g_v2_left; key.big = g_v2_big; key.peek = g_v2_peek; key.pv = pv; key.style = kstyle; key.lift = g_v2_lift;
        key.ox = g_v2_ox; key.oy = g_v2_oy; key.more = g_v2_more; key.mouse = g_v2_mouse;
        memcpy(&key.set, &g_settings, sizeof g_settings);
        unsigned hsh = 2166136261u;
#define V2D_SIG(str) do { const char *s_ = (str); for (; s_ && *s_; s_++) hsh = (hsh ^ (unsigned char)*s_) * 16777619u; hsh = (hsh ^ 0xff) * 16777619u; } while (0)
        V2D_SIG(hs); V2D_SIG(note); V2D_SIG(pv ? v2_pv_note() : ""); V2D_SIG(row_label(R_BACK)); V2D_SIG(row_label(R_QUIT)); V2D_SIG(!row_visible(R_TITLE_B) ? "" : row_off(R_TITLE_B) ? "off" : "on");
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
        same = !g_v2d_stale && !memcmp(last, &key, sizeof key);
        if (same && live && !g_gl.moving && !g_vlw.late && v2l_show()) { v2l_ahead(w, h); return; }
        if (same && !live && cv.px && cv.w == w && cv.h == h) { gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 2, 0); return; }
        memcpy(last, &key, sizeof key);
        g_v2d_stale = 0;
    }
    /* the help's fit: the Preview window's text column (6 lines from 128 to the window's bottom, the note under them; the generic note goes
     * first when space is short); the help window grows up to 4 lines (the rows' window gets shorter) */
    static v2_low_t L;
    L.pv = pv; L.hs = hs; L.note = note;
    char (*hl)[640] = L.hl;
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
        if (hlines > 2) HHv = 40 + hlines * (hz + 10) + 20;
        if (hlines > 1 && font_menu && v2_style_now() == 2) HHv += 22;  /* the thick frame and the lines of the pixel font: clear of each other */
        HYv = HY + HH - HHv;
    }
    float RH = pv ? RH_P : RH_H - (HY - HYv);
    L.hn = hn; L.hz = hz; L.shownote = shownote; L.HYv = HYv; L.HHv = HHv;
    const float top = RY + 96, rh = pv ? 50 : 52;
    v2_item_t it[V2_ITEMS];
    const int ni = v2_items(it);
    if (live) { v2l_draw(w, h, it, ni, RH, rh, &L, kstyle, same); return; }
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
    v2_right(7);

    /* left: the category's name, a line, its groups and rows, scrolled so that the selected row shows (a down / up arrow when more) */
    bp_text_box(RX, RY + 8, RW, 84, k_cats[g_v2_cat].name, 46, V2_WHITE);
    bp_rect(RX + 48, RY + 92, RW - 96, 2, 0, V2_LINE, V2_LINE, 1);
    {
        const float avail = RH - 96 - 34;
        const v2_place_t pl = v2_place(it, ni, rh);
        const float scroll = v2_scroll_rest(&pl, rh, avail);
        float yy = top - scroll;
        for (int i = 0; i < ni; i++) {
            const float ih = v2_item_h(it, i, rh);
            if (yy >= top - 1 && yy + ih <= top + avail + 1) {
                if (it[i].row == -2) bp_text(RX + 68, yy + ih - 6, it[i].head, 24, V2_DIM, 0);
                else if (it[i].row < 0) { if (yy + ih + rh <= top + avail + 1) bp_text(RX + 68, yy + ih - 6, it[i].head, 27, V2_GROUP, 0); }  /* (not a heading alone at the bottom) */
                else {
                    v2_row_at(it[i].row, RX, RW, yy, rh, g_v2_col == 1 && !g_v2_pop && it[i].row == g_sel);
                    if (v2_info_shown(it[i].row)) v2_info_i(RX + RW - 64, yy + rh / 2, 32, 1);
                }
            }
            yy += ih;
        }
        if (scroll < pl.tot - avail - .5f) v2_scroll_mark(v2_mark_x(), v2_mark_y(RH, 1), 1, 1);  /* (drawn in one piece: tests only, no blink) */
        if (scroll > .5f && !v2_info_near(top + 34)) v2_scroll_mark(v2_mark_x(), v2_mark_y(RH, 0), 0, 1);
    }

    v2_low_draw(&cv, &L, 3);
    v2_overlays(&cv, w, h, pv, 0);

    v2_keybar(&cv, kstyle, pv);
    gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 2, 1);
}
static void v2_draw(int w, int h) {
    static int lg = -1;
    if (lg < 0) lg = test_getenv("FFD_MENU_TIME") != NULL;  /* TEST: what every drawn frame of the menu takes on the processor */
    const Uint64 t = SDL_GetTicksNS();
    g_vl_drawn = 0;
    memset(g_v2_vis, 0, sizeof g_v2_vis);
    g_v2_vis_keep = 1;
    v2_draw_page(w, h);
    g_v2_vis_keep = 0;
    if (!lg) return;
    fprintf(stderr, "menu: %.2f ms, %d layers drawn, %s, row %d\n", (double)(SDL_GetTicksNS() - t) / 1e6, g_vl_drawn, g_gl.moving ? "moving" : "at rest", g_sel);
}
