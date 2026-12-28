/* step 9 (owner 12-20 approved D:\ffd-win-build\scratch-w\setv2\touch\mock-sheet.png): the touch layout of the new menu, the game's own touch
 * Config look, used while the game's touch look is on (controller look off). Parts from the game's UI sheet sysimg0_0, decoded from the
 * player's own main.obb (pix2010_sheet; nothing shipped), as B SETTINGS-B.md "Touch Config parts" lists them (same on 1.2.0 and 1.1.3):
 *   window skin 16x16 at 0,80; button skin (raised) 16x16 at 16,80; chosen (sunken) 64x56 at 192,112, all 9-slice margin 8;
 *   label / value frames 4x4 pieces at 17..27,81..91; pill 152x40 at 0,128 (held 0,168); Back arrow 22x22 at 1,209 (button x + 16);
 *   slider: black ground, button-skin frame, a gradient 0x00C8C8 -> white (inset 2), knob = 3x3 pieces.
 * Owner picks (12-20): categories as a column of the game's menu tiles; pages 1-2-3 as the game's Config (plus swipe left / right);
 * the Preview window only on pages that have a row with one (the rows use the full width otherwise). Layout units: the 1920x1080 page;
 * one game unit = 2.8125 page units (1080 / 384), so the art is the size the game draws it. */
#define TP 2.8125f
/* owner 12-23: "Settings: the list is on the right, like the main menu (controller look). Can we do the same for touch ui so both uis match": the category
 * tiles on the right, the rows (and the Preview) left of them. The bottom line stayed: Quit at the left end, the page tabs, Back at the right end, where the
 * game's own touch pages have it: as far apart as can be */
enum { T_ROWS = 5, T_TOP = 206, T_RH = 146, T_LX = 1528, T_LW = 330, T_RX = 62, T_RXE = 1516, T_QX = 62, T_TX = 404, T_PW = 542, T_BY = 962, T_BH = 112 };
static struct { uint8_t *px; int w, h, tried; uint8_t *sty[3], *cur; int sty_tried[3]; } g_v2t;  /* sty: the sheet per menu style (owner 12-20), cur: this frame's */
static int v2t_sheet(void) {
    if (!g_v2t.tried) {
        g_v2t.tried = 1;
        g_v2t.px = pix2010_sheet(g_host.running_version == FFD_V113, "sysimg0_0.dat", &g_v2t.w, &g_v2t.h);
        if (!g_v2t.px || g_v2t.w < 256 || g_v2t.h < 240) { free(g_v2t.px); g_v2t.px = NULL; rt_log("settings: touch layout: no game UI sheet, the desktop layout\n"); }
    }
    return g_v2t.px != NULL;
}
static int v2t_on(void) {
    const char *f = test_getenv("FFD_SETTINGS_TOUCH");  /* TEST: 1 / 0 forces the layout */
    if (f && *f) return *f == '1' && v2t_sheet();
    return !ctrlui_live_active() && v2t_sheet();  /* owner 12-20 (b): the last input, also where the game holds its look */
}

/* ---- drawing the game's parts */
static const uint8_t *v2t_at(int x, int y) { return (g_v2t.cur ? g_v2t.cur : g_v2t.px) + ((size_t)y * g_v2t.w + x) * 4; }
/* owner 12-20: the touch layout follows the menu style (Pixel mode on, i-mode thin / thick: v2_style_now). The parts come from the style's
 * own sysimg0_0.png where it has art there that differs from 1.2.0's; every other part stays the 1.2.0 one */
static const int k_v2t_parts[][4] = {{16, 80, 16, 16}, {192, 112, 64, 56}, {17, 81, 14, 14}, {0, 128, 152, 40}, {0, 168, 152, 40}, {1, 209, 22, 22},
                                     {109, 224, 3, 3}, {112, 224, 16, 3}, {128, 224, 3, 3}, {141, 225, 3, 3}, {144, 225, 16, 3}, {160, 225, 3, 3},
                                     {77, 229, 3, 3}, {80, 229, 16, 3}, {96, 229, 3, 3}};
static const char *const k_v2t_part_names[] = {"button", "sunken button", "label frame", "pill", "pill held", "back icon", "knob", "knob", "knob", "knob", "knob", "knob", "knob", "knob", "knob"};
static void v2t_style_sheet(int st) {
    g_v2t.cur = g_v2t.px;
    static int gen;
    if (gen != custom_art_gen()) {  /* an import or a removal: read again */
        gen = custom_art_gen();
        for (int i = 1; i <= 2; i++) { free(g_v2t.sty[i]); g_v2t.sty[i] = NULL; g_v2t.sty_tried[i] = 0; }
    }
    if (st < 1 || st > 2 || !g_v2t.px) return;
    if (!g_v2t.sty_tried[st]) {
        g_v2t.sty_tried[st] = 1;
        char p[1300];
        snprintf(p, sizeof p, "%s/%s/sysimg0_0.png", custom_styles_dir(), st == 1 ? "thin" : "thick");
        size_t len = 0;
        void *d = SDL_LoadFile(p, &len);
        int w = 0, h = 0, n;
        uint8_t *px = d ? stbi_load_from_memory(d, (int)len, &w, &h, &n, 4) : NULL;
        SDL_free(d);
        uint8_t *o = px && w == g_v2t.w && h >= 240 ? malloc((size_t)g_v2t.w * g_v2t.h * 4) : NULL;
        if (o) {
            memcpy(o, g_v2t.px, (size_t)g_v2t.w * g_v2t.h * 4);
            int took = 0;
            for (size_t q = 0; q < sizeof k_v2t_parts / sizeof k_v2t_parts[0]; q++) {
                const int *R = k_v2t_parts[q];
                int art = 0, differs = 0;
                for (int y = R[1]; y < R[1] + R[3] && y < h; y++)
                    for (int x = R[0]; x < R[0] + R[2]; x++) {
                        const uint8_t *a = px + ((size_t)y * w + x) * 4, *b = g_v2t.px + ((size_t)y * g_v2t.w + x) * 4;
                        art |= a[3] != 0;
                        differs |= memcmp(a, b, 4) != 0;
                    }
                if (!art || !differs) continue;
                for (int y = R[1]; y < R[1] + R[3] && y < h; y++) memcpy(o + ((size_t)y * g_v2t.w + R[0]) * 4, px + ((size_t)y * w + R[0]) * 4, (size_t)R[2] * 4);
                took |= 1 << q;
                if (test_getenv("FFD_SETTINGS_LOG")) rt_log("settings: touch style %s: %s from the style sheet\n", st == 1 ? "thin" : "thick", k_v2t_part_names[q]);
            }
            if (!took && test_getenv("FFD_SETTINGS_LOG")) rt_log("settings: touch style %s: no part differs from 1.2.0\n", st == 1 ? "thin" : "thick");
            g_v2t.sty[st] = o;
        } else rt_log("settings: touch style %d: %s unusable\n", st, p);
        stbi_image_free(px);
    }
    if (g_v2t.sty[st]) g_v2t.cur = g_v2t.sty[st];
}
/* a 9-slice of the sheet rect (sx, sy, sw, sh) with margin m (sheet pixels) over the page rect; centre = 0: the middle stays empty */
static void v2t_skin(ov_canvas *c, float x, float y, float w, float h, int sx, int sy, int sw, int sh, int m, int centre) {
    const float k = g_v2_k, s = TP * k * g_v2_art_m;
    int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), X1 = (int)(g_v2_ox + (x + w) * k + .5f), Y1 = (int)(g_v2_oy + (y + h) * k + .5f);
    int W = X1 - X0, H = Y1 - Y0, MX = (int)(m * s + .5f), MY = MX;
    if (W <= 0 || H <= 0 || ov_clip_misses(X0, Y0, X1, Y1)) return;
    if (2 * MX > W) MX = W / 2;
    if (2 * MY > H) MY = H / 2;
    for (int yy = 0; yy < H; yy++) {
        int my = yy >= MY && yy < H - MY;
        int ty = yy < MY ? (int)(yy / s) : yy >= H - MY ? sh - m + (int)((yy - (H - MY)) / s) : m + (int)((float)(yy - MY) * (sh - 2 * m) / (H - 2 * MY > 0 ? H - 2 * MY : 1));
        if (ty < 0) ty = 0;
        if (ty >= sh) ty = sh - 1;
        for (int xx = 0; xx < W; xx++) {
            int mx = xx >= MX && xx < W - MX;
            if (mx && my && !centre) { xx = W - MX - 1; continue; }
            int tx = xx < MX ? (int)(xx / s) : xx >= W - MX ? sw - m + (int)((xx - (W - MX)) / s) : m + (int)((float)(xx - MX) * (sw - 2 * m) / (W - 2 * MX > 0 ? W - 2 * MX : 1));
            if (tx < 0) tx = 0;
            if (tx >= sw) tx = sw - 1;
            v2_px(c, X0 + xx, Y0 + yy, v2t_at(sx + tx, sy + ty));
        }
    }
}
static void v2t_pic(ov_canvas *c, float x, float y, float w, float h, int sx, int sy, int sw, int sh) { v2t_skin(c, x, y, w, h, sx, sy, sw, sh, 0, 1); }
/* a 3x3-piece frame (the label / value frames, the knob): pieces TL T TR L C R BL B BR at the given sheet points, p x p each */
static void v2t_pieces(ov_canvas *c, float x, float y, float w, float h, const int pc[9][2], int p) {
    const float k = g_v2_k, s = TP * k;
    int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), X1 = (int)(g_v2_ox + (x + w) * k + .5f), Y1 = (int)(g_v2_oy + (y + h) * k + .5f);
    int W = X1 - X0, H = Y1 - Y0, M = (int)(p * s + .5f);
    if (W <= 0 || H <= 0 || ov_clip_misses(X0, Y0, X1, Y1)) return;
    if (2 * M > W) M = W / 2;
    if (2 * M > H) M = H / 2;
    for (int yy = 0; yy < H; yy++) {
        int row = yy < M ? 0 : yy >= H - M ? 2 : 1, ty = row == 0 ? (int)(yy / s) : row == 2 ? (int)((yy - (H - M)) / s) : p / 2;
        for (int xx = 0; xx < W; xx++) {
            int col = xx < M ? 0 : xx >= W - M ? 2 : 1, tx = col == 0 ? (int)(xx / s) : col == 2 ? (int)((xx - (W - M)) / s) : p / 2;
            if (row == 1 && col == 1 && pc[4][0] < 0) { xx = W - M - 1; continue; }
            if (tx >= p) tx = p - 1;
            if (ty >= p) ty = p - 1;
            const int *q = pc[row * 3 + col];
            v2_px(c, X0 + xx, Y0 + yy, v2t_at(q[0] + tx, q[1] + ty));
        }
    }
}
static const int k_lblframe[9][2] = {{17, 81}, {22, 81}, {27, 81}, {17, 86}, {-1, -1}, {27, 86}, {17, 91}, {22, 91}, {27, 91}};  /* B: 4x4 pieces */
static const int k_knob[9][2] = {{109, 224}, {112, 224}, {128, 224}, {141, 225}, {144, 225}, {160, 225}, {77, 229}, {80, 229}, {96, 229}};  /* B: 3x3 */
/* the game's held gradient (B): (118,139,204) -> (127,168,225) -> (107,138,227), top half then bottom half */
static void v2t_held(float x, float y, float w, float h) {
    bp_rect(x, y, w, h / 2, 0, V2C(118, 139, 204), V2C(127, 168, 225), 1);
    bp_rect(x, y + h / 2, w, h - h / 2, 0, V2C(127, 168, 225), V2C(107, 138, 227), 1);
}
static void v2_window(ov_canvas *c, float x, float y, float w, float h);
static void v2t_window(ov_canvas *c, float x, float y, float w, float h) {  /* the menu's gradient inside the game's window skin */
    if (v2_style_now()) { v2_window(c, x, y, w, h); return; }  /* i-mode thin / thick: the style's window, as the controller look */
    bp_window_rgb555(x, y, w, h, g_settings.window_color);
    v2t_skin(c, x, y, w, h, 0, 80, 16, 16, 8, 0);
}
static void v2t_button(ov_canvas *c, float x, float y, float w, float h, int chosen, int held) {
    if (held) v2t_held(x + 6, y + 6, w - 12, h - 12);
    if (chosen) v2t_skin(c, x, y, w, h, 192, 112, 64, 56, 8, 0);
    else v2t_skin(c, x, y, w, h, 16, 80, 16, 16, 8, 0);
}
static void v2t_pill_c(ov_canvas *c, float x, float y, float w, int held, int icon, const char *label, float z, uint32_t col) {
    v2t_skin(c, x, y, w, 40 * TP, 0, held ? 168 : 128, 152, 40, 20, 1);
    float tx = x + w / 2;
    if (icon) { v2t_pic(c, x + 16 * TP, y + 9 * TP, 22 * TP, 22 * TP, 1, 209, 22, 22); tx = x + 16 * TP + 22 * TP + (w - 38 * TP - 16 * TP) / 2; }
    while (z > 22 && bp_text_width(label, z) > w - (icon ? 60 * TP : 24 * TP)) z -= 1;
    float bx0 = icon ? x + 38 * TP : x, bw0 = icon ? w - 38 * TP - 16 * TP : w;
    (void)tx;
    bp_text_box(bx0, y, bw0, 40 * TP, label, z, col);  /* owner 12-20: centred by the ink */
}
static void v2t_pill(ov_canvas *c, float x, float y, float w, int held, int icon, const char *label, float z) { v2t_pill_c(c, x, y, w, held, icon, label, z, V2_WHITE); }
static void v2t_slider(ov_canvas *c, float x, float y, float w, float h, float v) {
    bp_rect(x, y, w, h, 0, V2C(0, 0, 0), V2C(0, 0, 0), 1);
    float ix = x + 2 * TP, iy = y + 2 * TP, iw = w - 4 * TP, ih = h - 4 * TP, kw = 24 * TP, fill = (iw - kw) * v;  /* the knob as wide as the game's */
    for (float sx = 0; sx < fill; sx += 2) {  /* 0x00C8C8 -> white, left to right */
        float t = fill > 0 ? sx / (iw - kw) : 0;
        uint32_t col = V2C((int)(255 * t), (int)(200 + 55 * t), (int)(200 + 55 * t));
        bp_rect(ix + sx, iy, sx + 3 > fill ? fill - sx : 3, ih, 0, col, col, 1);  /* overlapping strips: no seams */
    }
    v2t_pieces(c, ix + fill, iy, kw, ih, k_knob, 3);
    v2t_skin(c, x, y, w, h, 16, 80, 16, 16, 8, 0);
}
static void v2t_tri(float x, float y, int d, int dim) {  /* a page's < > arrow (white triangle; dim on a greyed row) */
    uint32_t c = dim ? V2_DIM : V2_WHITE;
    if (bp_arrow_art(x + 10, y, 40, d < 0 ? 'l' : 'r', c)) return;  /* the i-mode style's, from the imported art */
    for (int i = 0; i < 20; i++) bp_rect(x + (d < 0 ? 20 - i : i), y - (20 - i), 1.6f, 2 * (20 - i), 0, c, c, 1);
}

/* ---- which control a row gets: segmented buttons for a short list of values (the menu's own words), On / Off, the slider (volume),
 * < value > for longer lists, a whole-width button for actions */
static const struct { int r; const char *v[5]; } k_tseg[] = {
    {R_VSYNC, {"On", "Off"}}, {R_PAUSE, {"On", "Off"}}, {R_SOUNDS, {"On", "Off"}}, {R_RUNCODE, {"On", "Off"}}, {R_MOTION, {"On", "Off"}}, {R_INVINCIBLE, {"On", "Off"}}, {R_ANYJOB, {"On", "Off"}}, {R_RUN, {"On", "Off"}},
    {R_PIXEL, {"On", "Off"}}, {R_LOWLAT, {"On", "Off"}}, {R_PXVARIANTS, {"On", "Off"}}, {R_PXCOLOURS, {"i-mode", V2_HD " colours"}},
    {R_MUSRES, {"Continue", "Restart"}}, {R_SS, {"Off", "2x"}}, {R_SCALING, {"Fit", "Pixel-perfect"}},
    {R_BWIDTH, {"Compact", "Full"}}, {R_BPOS, {"Standard", "Lower"}}, {R_BSIZE, {"Standard", "Large"}},
    {R_DWIDTH, {"Compact", "Full"}}, {R_DPOS, {"Standard", "Lower"}}, {R_DSIZE, {"Standard", "Large"}}, {R_MFACES, {"On", "Off"}}, {R_DFACES, {"On", "Off"}}, {R_MTEXT, {"Fast", "Instant"}},
    {R_MMSIZE, {"75%", "100%", "125%", "150%"}}, {R_MMAREA, {"4:3", "16:9", "Full width"}},
    {R_FONT, {"Game", "Custom"}}, {R_FFMODE, {"Hold", "Toggle"}}, {R_TMOVE, {"Stick", "D-pad"}}, {R_TBATTLE, {"Auto", "All"}}, {R_TMENUS, {"Auto", "All"}},
    {R_PXMISSING, {V2_HD " as is", "Half size"}}, {R_PXGRID, {"Sharp", "Smooth"}}, {R_PXZOOM, {"Off", "1.25x", "1.5x"}}, {R_PXPERFECT, {"Off", "On"}},
    {R_FILTER, {"Original", "Sharp", "Nearest"}}, {R_POST, {"Off", "CRT-lite", "Sharp pixels"}}, {R_FZOOM, {"Off", "1.25x", "1.5x"}},
    {R_TURNMARK, {"Side", "Above head", "Auto"}}, {R_DIFF, {"Easy", "Normal", "Hard"}}, {R_FOLLOW, {"On", "Off"}}, {R_TOUCH, {"Off", "Auto", "Always"}},
    {R_CUI, {"Off", "Auto", "On"}},
    {R_MSTYLE, {V2_HD, "i-mode thin", "i-mode thick"}},
    {R_WS, {"Off", "16:9", "21:9", "Fit window"}},
};
/* the options shown for row r now (0: not a segmented row, or its value is outside the list) */
static int v2t_options(int r, const char *out[5]) {
    char cur[96];
    row_value(r, cur, sizeof cur);
    if (r == R_PXPRESET) {  /* the art: buttons with one art set, < name > with several */
        const char *w[ARTSETS_MAX + 3];
        if (src_multi()) return 0;
        int n = art_list(w);
        for (int i = 0; i < n; i++) out[i] = art_word(w, n, i);
        for (const int all = art_steps(w, n), k = n; n < all && n < 5; n++) out[n] = art_word(w, k, n);
        if (n > 2) return 0;  /* three words on buttons get tiny with the pixel font: < value > */
        return n;
    }
    if (r == R_MSTYLE) {  /* owner 12-20: the styles imported */
        static const char *const nm[3] = {V2_HD, "i-mode thin", "i-mode thick"};
        int n = 0, has = 0;
        for (int st = 0; st < 3; st++) if (pinv_style_ok(st)) { out[n] = nm[st]; has |= !strcmp(cur, nm[st]); n++; }
        return has ? n : 0;
    }
    for (size_t i = 0; i < sizeof k_tseg / sizeof *k_tseg; i++) {
        if (k_tseg[i].r != r) continue;
        int n = 0, has = 0;
        while (n < 5 && k_tseg[i].v[n]) { out[n] = k_tseg[i].v[n]; has |= !strcmp(cur, out[n]); n++; }
        return has ? n : 0;
    }
    return 0;
}
static void v2t_choose(int r, const char *want) {  /* the same steps as Right until the row shows it; the settings applied once (Fable 12-20) */
    char cur[96];
    select_row(r);
    if (r == R_PXPRESET) {  /* one step: nothing in between may be chosen on the way */
        const char *w[ARTSETS_MAX + 3];
        int n = art_list(w);
        for (int t = 0, all = art_steps(w, n); t < all; t++) if (!strcmp(want, art_word(w, n, t)) && t != art_now(w, n)) { art_choose(t); apply_settings(); break; }
        return;
    }
    g_apply_defer = 1; g_apply_pending = 0;
    for (int i = 0; i < 8; i++) { row_value(r, cur, sizeof cur); if (!strcmp(cur, want)) break; change(1); }
    g_apply_defer = 0;
    if (g_apply_pending) settings_apply_enhancements();
}

/* ---- pages: a group's rows, at most T_ROWS a page (the game's Config: pages 1-2-3, no scrolling). A group never leaves ONE row alone on
 * its last page: the page before gives it one (six rows read 4 + 2, eleven 5 + 4 + 2; 2 to 5 and 7 to 10 rows are untouched). A group that
 * HAS only one row keeps its page (Interface's Battle). 12-26, when Display's Window group got its sixth row */
typedef struct { const char *group; int rows[T_ROWS], n; } v2t_page_t;
static int v2t_pages(int cat, v2t_page_t *pg, int max) {
    int np = 0;
    const v2_cat_t *C = &k_cats[cat];
    for (int g = 0; g < V2_NG && C->g[g].name; g++) {
        int v[V2_NR], n = 0;
        for (int i = 0; i < V2_NR && C->g[g].rows[i] >= 0; i++) if (row_visible(C->g[g].rows[i])) v[n++] = C->g[g].rows[i];
        for (int i = 0; i < n;) {
            const int left = n - i, take = left == T_ROWS + 1 ? T_ROWS - 1 : left > T_ROWS ? T_ROWS : left;
            if (np == max) return np;
            v2t_page_t *p = &pg[np++];
            p->group = C->g[g].name; p->n = take;
            for (int j = 0; j < take; j++) p->rows[j] = v[i + j];
            i += take;
        }
    }
    return np;
}
static int g_v2t_page, g_v2t_cat = -1;
static int v2t_page_of(const v2t_page_t *pg, int np, int r) { for (int p = 0; p < np; p++) for (int i = 0; i < pg[p].n; i++) if (pg[p].rows[i] == r) return p; return -1; }

/* ---- hit rects (window pixels), rebuilt each draw */
enum { T_OPT_MAX = 5 };
static int g_v2t_opt[T_ROWS][T_OPT_MAX][4], g_v2t_optn[T_ROWS], g_v2t_rowof[T_ROWS], g_v2t_slide[4], g_v2t_tab[8][4], g_v2t_info[T_ROWS][4], g_v2t_ntab, g_v2t_back[4], g_v2t_quit[4], g_v2t_home[4], g_v2t_hold[4], g_v2t_pic[4];
static float g_v2t_dx = -1, g_v2t_dy, g_v2t_px, g_v2t_py;  /* the press (window pixels; dx < 0: none) and the pointer now */
static int g_v2t_swallow;
static float g_v2t_rx;  /* the rows' left edge on the page shown */
static void v2t_rect(int *r, float x, float y, float w, float h) { r[0] = (int)(g_v2_ox + x * g_v2_k); r[1] = (int)(g_v2_oy + y * g_v2_k); r[2] = (int)(w * g_v2_k); r[3] = (int)(h * g_v2_k); }
static int g_v2t_sliding;  /* a finger drags the volume slider (v2t_press) */
static int g_wp_gen;  /* settings_winprev.inc: a window picture loaded or dropped (the page redraws on a change) */
static int v2t_held_on(const int *r) { return g_v2t_dx >= 0 && inside(r, g_v2t_dx, g_v2t_dy) && inside(r, g_v2t_px, g_v2t_py); }

/* one row band: the label frame (the hand's place at its left), the value frame and its control; slot = the page row (option rects), -1 in a
 * pop-up (its taps use the row / arrow rects) */
static const char *v2t_plain(const char *t) {  /* "Dimensional Rifts..." without the dots: the button beside it says Open (12-23) */
    static char b[160];
    const size_t n = strlen(t);
    if (n < 4 || n >= sizeof b || strcmp(t + n - 3, "...")) return t;
    memcpy(b, t, n - 3); b[n - 3] = 0;
    return b;
}
static const char *v2t_label(int r) {
    if (r == R_TITLE) return "Title screen";  /* its button says Return */
    if (r == R_KEEPRM && !g_keep_armed && !g_keep_failed) return "Kept download";  /* its button says Remove */
    return r == R_PIXIMP ? (strncmp(row_label(r), "Importing", 9) ? "Import pixel art" : "Importing...") :  /* B: a running import shows on the button */ r == R_DATADIR ? "Data folder" : v2t_plain(v2_label(r));  /* the help line / the button says the rest */
}
/* the volume slider while a finger drags it (owner 12-20): the band under the slider and its % (saved at the last full redraw), the slider
 * and % drawn over it, shown as a small picture over the kept page */
static struct { ov_canvas bg, now; int x, y, w, h, saved, on; float px, py, pw, ph; } g_v2t_patch;
static void v2t_patch_save(ov_canvas *c, float x, float y, float w, float h) {
    int X0 = (int)floorf(g_v2_ox + x * g_v2_k) - 2, Y0 = (int)floorf(g_v2_oy + y * g_v2_k) - 2, X1 = (int)ceilf(g_v2_ox + (x + w) * g_v2_k) + 2, Y1 = (int)ceilf(g_v2_oy + (y + h) * g_v2_k) + 2;
    if (X0 < 0) X0 = 0;
    if (Y0 < 0) Y0 = 0;
    if (X1 > c->w) X1 = c->w;
    if (Y1 > c->h) Y1 = c->h;
    g_v2t_patch.saved = 0;
    if (X1 <= X0 || Y1 <= Y0) return;
    ov_begin(&g_v2t_patch.bg, X1 - X0, Y1 - Y0, 0);
    for (int yy = Y0; yy < Y1; yy++) memcpy(g_v2t_patch.bg.px + (size_t)(yy - Y0) * (X1 - X0) * 4, c->px + ((size_t)yy * c->w + X0) * 4, (size_t)(X1 - X0) * 4);
    g_v2t_patch.x = X0; g_v2t_patch.y = Y0; g_v2t_patch.w = X1 - X0; g_v2t_patch.h = Y1 - Y0;
    g_v2t_patch.px = x; g_v2t_patch.py = y; g_v2t_patch.pw = w; g_v2t_patch.ph = h;
    g_v2t_patch.saved = 1;
}
static int v2t_patch_draw(float k) {
    if (!g_v2t_patch.saved) return 0;
    ov_begin(&g_v2t_patch.now, g_v2t_patch.w, g_v2t_patch.h, 0);
    memcpy(g_v2t_patch.now.px, g_v2t_patch.bg.px, (size_t)g_v2t_patch.w * g_v2t_patch.h * 4);
    const float ox = g_v2_ox, oy = g_v2_oy;  /* the sheet pieces (v2t_skin / v2t_pieces) place by g_v2_ox / oy: moved by whole pixels */
    g_v2_ox -= (float)g_v2t_patch.x; g_v2_oy -= (float)g_v2t_patch.y;
    bp_view(&g_v2t_patch.now, k, g_v2_ox, g_v2_oy);
    char cur[96];
    row_value(R_VOLUME, cur, sizeof cur);
    v2t_slider(&g_v2t_patch.now, g_v2t_patch.px, g_v2t_patch.py, g_v2t_patch.pw - 120, g_v2t_patch.ph, g_settings.volume / 100.f);  /* as v2t_row */
    bp_text_box(g_v2t_patch.px + g_v2t_patch.pw - 120, g_v2t_patch.py, 120, g_v2t_patch.ph, cur, 33, V2_WHITE);
    g_v2_ox = ox; g_v2_oy = oy;
    g_v2t_patch.on = 1;
    return 1;
}
static void v2t_patch_show(void) {
    if (g_v2t_patch.on) gl1_overlay_rgba(g_v2t_patch.now.px, g_v2t_patch.w, g_v2t_patch.h, g_v2t_patch.x, g_v2t_patch.y);
}
/* a button text on two lines: split at the space that makes the longer line shortest (owner 12-20 "HD Redrawn art": "HD Redrawn" / "art",
 * not "HD" / "Redrawn art"); NULL = no space */
static const char *v2t_split(const char *o, float z) {
    const char *best = NULL;
    float bw = 1e9f;
    for (const char *sp = strchr(o, ' '); sp; sp = strchr(sp + 1, ' ')) {
        char a[64];
        snprintf(a, sizeof a, "%.*s", (int)(sp - o), o);
        float wa = bp_text_width(a, z), wb = bp_text_width(sp + 1, z), w = wa > wb ? wa : wb;
        if (w < bw) { bw = w; best = sp; }
    }
    return best;
}
static void v2t_row(ov_canvas *c, int slot, int r, float X, float RW, float y, float bh, int sel) {
    const float LW = 360, x0 = X + 14 + LW + 18, x1 = X + RW - 22, lx = X + 14 + 16;  /* lx: the label's room starts (the whole cell, owner 12-20) */
    if (slot >= 0) g_v2t_rowof[slot] = r;
    v2t_rect(g_row_rect[r], X, y, RW, bh);
    /* each band its own fill (as the game's Config rows), so the last row is not darker than the first: the menu colour */
    if (v2_style_now() && v2_style_load(v2_style_now()))  /* an i-mode style: its own band colours (owner 12-20 (a): no menu colour tint) */
        bp_rect(X + 14, y, RW - 28, bh, 0, V2C(g_v2s.bands[1][0], g_v2s.bands[1][1], g_v2s.bands[1][2]), V2C(g_v2s.bands[5][0], g_v2s.bands[5][1], g_v2s.bands[5][2]), 1);
    else bp_rect(X + 14, y, RW - 28, bh, 0, V2C(v2_scale(60, 0), v2_scale(66, 1), v2_scale(150, 2)), V2C(v2_scale(36, 0), v2_scale(40, 1), v2_scale(108, 2)), 1);
    v2t_pieces(c, X + 14, y, LW, bh, k_lblframe, 4);
    v2t_pieces(c, X + 14 + LW + 4, y, RW - LW - 32, bh, k_lblframe, 4);
    const char *lab = v2t_label(r);
    float lz = 33, lend;
    const int off = row_off(r) != NULL;  /* greyed: label, values and arrows dim */
    uint32_t lc = r == R_QUIT && g_quit_armed ? V2_ARMED : off ? V2_DIM : V2_WHITE;
    /* owner 12-20: the label centred in its cell, the hand tight at its left (0.6x, 4 units off the first letter), reaching at most over the
     * window's frame: so a label is at most LT wide, longer ones wrap to two lines at the same size */
    const float HK = .6f, HW = 126 * HK, HG = 4, cc = X + 14 + LW / 2, LT = 2 * (cc - (X - 8) - HW - HG);
    (void)lx;
    float lw = 0;  /* the widest line, for the hand's place */
    if (bp_text_width(lab, lz) > LT) {  /* ORCH 12-20: one label size; two lines at it, a smaller size only as a last resort */
        char l2[3][640];
        float z2 = 33;
        int n2 = v2_help_fit(lab, 33, 22, LT, 2, l2, &z2), cut;
        if (n2 < 2 && bp_text_width(lab, 18) > LT) n2 = v2_wrap_n(lab, z2 = 22, LT, l2, 2, &cut);  /* too long even so (a pixel font's whole sizes): two lines and "...", never over its neighbours */
        if (n2 >= 2) { lend = 0; for (int q = 0; q < n2; q++) { float lh = z2 + 6; bp_text_box(cc - LT / 2, y + bh / 2 + (q - n2 / 2.f) * lh, LT, lh, l2[q], z2, lc); float wq = bp_text_width(l2[q], z2); if (wq > lend) lend = wq; } lw = lend; lend = cc + lend / 2; }
        else { while (lz > 18 && bp_text_width(lab, lz) > LT) lz -= 1; bp_text_box(cc - LT / 2, y, LT, bh, lab, lz, lc); lw = bp_text_width(lab, lz); lend = cc + lw / 2; }
    } else { bp_text_box(cc - LT / 2, y, LT, bh, lab, lz, lc); lw = bp_text_width(lab, lz); lend = cc + lw / 2; }  /* owner 12-20: centred in the label's cell */
    if (slot >= 0 && v2_more_has(r)) {  /* the "i" at the label cell's right end (the labels end before it); where a finger counts: as wide as an arrow button, as high as the row */
        int *ir = g_v2t_info[slot];
        v2t_rect(ir, X + 14 + LW - 92, y, 96, bh);
        v2_info_i(X + 14 + LW - 32, y + bh / 2, 38, v2t_held_on(ir));
    }
    const char *opt[5];
    int n = value_row(r) ? v2t_options(r, opt) : 0;
    float ch = bh - 34, cyy = y + 17;
    char cur[96];
    row_value(r, cur, sizeof cur);
    if (n && slot >= 0) {  /* the game's buttons: chosen sunken (white text), the others raised (grey text) */
        float gap = 12, avail = x1 - x0 - gap * (n - 1), need[5], tot = 0, bws[5], bx = x0;
        for (int j = 0; j < n; j++) {  /* the room each text needs at the one size (its longest line when it wraps at the first space) */
            const char *o = opt[j], *sp = v2t_split(o, 31);
            float wfull = bp_text_width(o, 31), w1 = wfull;
            if (sp) { char a[48]; snprintf(a, sizeof a, "%.*s", (int)(sp - o), o); float wa = bp_text_width(a, 31), wb = bp_text_width(sp + 1, 31); w1 = wa > wb ? wa : wb; }
            need[j] = (wfull + 24 <= avail / n ? wfull : w1) + 24;
            tot += need[j];
        }
        if (tot > avail)  /* M's recheck 2 (a wide font: the imported pixel font): too little room even on two lines: each its share of it */
            for (int j = 0; j < n; j++) bws[j] = need[j] * avail / tot;
        else {  /* equal widths when they fit; otherwise the wide texts get their room and the rest share what is left */
            float wide = 0; int nw = 0;
            for (int j = 0; j < n; j++) { bws[j] = need[j] > avail / n ? need[j] : 0; if (bws[j] > 0) { wide += bws[j]; nw++; } }
            for (int j = 0; j < n; j++) if (bws[j] <= 0) bws[j] = nw ? (avail - wide) / (n - nw) : avail / n;
        }
        float zrow = 31;  /* one size for the row's texts (ORCH 12-20): the size the tightest of them needs */
        for (int j = 0; j < n; j++) {
            const char *o = opt[j], *sp = v2t_split(o, 31);
            float z = 31, bw = bws[j];
            if (bp_text_width(o, z) > bw - 20 && sp) {
                char a[48];
                snprintf(a, sizeof a, "%.*s", (int)(sp - o), o);
                while (z > 20 && (bp_text_width(a, z) > bw - 16 || bp_text_width(sp + 1, z) > bw - 16)) z -= 1;
            } else while (z > 20 && bp_text_width(o, z) > bw - 16) z -= 1;
            if (z < zrow) zrow = z;
        }
        g_v2t_optn[slot] = n;
        for (int j = 0; j < n; j++) {
            float bw = bws[j];
            if (j) bx += bws[j - 1] + gap;
            int *orc = g_v2t_opt[slot][j], chosen = !strcmp(cur, opt[j]);
            const uint32_t tc = off ? (chosen ? V2_DIM : V2C(84, 90, 124)) : chosen ? V2_WHITE : V2_DIM;  /* greyed: the set value still reads lighter than the rest */
            v2t_rect(orc, bx, cyy, bw, ch);
            v2t_button(c, bx, cyy, bw, ch, chosen, v2t_held_on(orc));
            float z = zrow;
            const char *o = opt[j], *sp = v2t_split(o, 31);
            if (bp_text_width(o, 31) > bw - 20 && sp) {  /* one size (ORCH 12-20): two lines at it, smaller only as a last resort */
                char a[48];
                snprintf(a, sizeof a, "%.*s", (int)(sp - o), o);
                bp_text_box(bx, cyy + ch / 2 - (z + 4), bw, z + 4, a, z, tc);
                bp_text_box(bx, cyy + ch / 2, bw, z + 4, sp + 1, z, tc);
            } else bp_text_box(bx, cyy, bw, ch, o, z, tc);
        }
    } else if (r == R_VOLUME) {  /* the game's slider */
        if (slot >= 0) v2t_patch_save(c, x0, cyy, x1 - x0, ch);  /* the band under the slider and its %, for a drag (v2t_patch_draw) */
        v2t_rect(g_v2t_slide, x0, cyy, x1 - x0 - 120, ch);
        v2t_slider(c, x0, cyy, x1 - x0 - 120, ch, g_settings.volume / 100.f);
        bp_text_box(x1 - 120, cyy, 120, ch, cur, 33, V2_WHITE);
    } else if (value_row(r)) {  /* < value >: the game's buttons as arrows */
        float aw = 96;
        v2t_rect(g_left_rect[r], x0, cyy, aw, ch);
        v2t_rect(g_right_rect[r], x1 - aw, cyy, aw, ch);
        v2t_button(c, x0, cyy, aw, ch, 0, v2t_held_on(g_left_rect[r]));
        v2t_button(c, x1 - aw, cyy, aw, ch, 0, v2t_held_on(g_right_rect[r]));
        v2t_tri(x0 + aw / 2 - 10, cyy + ch / 2, -1, off);
        v2t_tri(x1 - aw / 2 - 10, cyy + ch / 2, 1, off);
        float z = v2_value_fit(r, cur, sizeof cur, 33, 22, x1 - x0 - 2 * aw - (font_menu ? 6 : 30));
        bp_text_box(x0 + aw, cyy, x1 - x0 - 2 * aw, ch, cur, z, off ? V2_DIM : V2_WHITE);
    } else {  /* an action: one whole-width button */
        if (slot >= 0) { g_v2t_optn[slot] = -1; v2t_rect(g_v2t_opt[slot][0], x0, cyy, x1 - x0, ch); }
        int held = slot >= 0 && v2t_held_on(g_v2t_opt[slot][0]);
        v2t_button(c, x0, cyy, x1 - x0, ch, 1, held);
        char t[120];
        if (r == R_REFILL) snprintf(t, sizeof t, "%s", g_help_armed[0] ? "Press again to refill" : "Refill");
        else if (r == R_ADDGIL) snprintf(t, sizeof t, "%s", g_help_armed[1] ? "Press again to add" : "Add 10,000 Gil");
        else snprintf(t, sizeof t, "%s", r == R_DATADIR || r == R_RESTORE ? cur : r == R_WINRESET ? "Reset" : r == R_KEEPRM ? "Remove" : r == R_TITLE ? "Return" : "Open");
        float z = 31;
        while (z > 22 && bp_text_width(t, z) > x1 - x0 - 30) z -= 1;
        bp_text_box(x0, cyy, x1 - x0, ch, t, z, V2_WHITE);
    }
    if (sel) {
        const float lstart = cc - lw / 2, HT = lstart - HG - 13 * HK;  /* the tip HG units left of the first letter (bp hand box: 113 left, 13 right of the tip) */
        (g_v2_cf ? bp_hand_dim : bp_hand)(HT, y + bh / 2, HK);
        if (test_getenv("FFD_SETTINGS_LOG") && (HT + 13 * HK > lstart || HT - 113 * HK < X - 9))  /* TEST: the hand's box against the label / past the window's frame */
            rt_log("settings: touch hand overlap: %s (hand %.0f..%.0f, label %.0f..%.0f)\n", row_label(r), HT - 113 * HK, HT + 13 * HK, lstart, lend);
    }
}
/* over the touch layout: a pop-up (its rows as bands), the Yes / No window (two pills), the large preview */
static void v2t_overlays(ov_canvas *c, int w, int h, int pv) {
    float k = g_v2_k;
    if (g_v2_pop || g_v2_cf) bp_rect(-g_v2_ox / k, -g_v2_oy / k, w / k, h / k, 0, V2C(0, 0, 0), V2C(0, 0, 0), .5f);  /* dimmed under (ov_fill would replace) */
    if (g_v2_pop) {
        const int *pr = k_pops[g_v2_pop].rows;
        int n = 0;
        while (pr[n] >= 0) n++;
        const float pw = 1200, bh = 130, sample = g_v2_pop == 1 ? 120 : 0, ph = 130 + n * bh + sample + 40, px = (1920 - pw) / 2, py = (1080 - ph) / 2;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2t_window(c, px, py, pw, ph);
        bp_text_box(px, py + 20, pw, 90, k_pops[g_v2_pop].title, 40, V2_WHITE);
        for (int i = 0; i < n; i++) v2t_row(c, -1, pr[i], px + 10, pw - 20, py + 110 + i * bh, bh - 8, pr[i] == g_sel);
        if (sample) v2_swatch(px + pw / 2 - 160, py + 120 + n * bh + 10, 320, sample - 30);
    }
    if (g_v2_cf) {
        char q[200], v[96];
        if (g_v2_cf == R_QUIT) snprintf(q, sizeof q, "Quit the game?");
        else if (g_v2_cf == R_TITLE || g_v2_cf == R_TITLE_B) snprintf(q, sizeof q, "%s", k_title_ask);
        else if (g_v2_cf == R_REMOVE) snprintf(q, sizeof q, "Remove the %s game files?", datadir_version_name((ffd_ver_t)other_version()));
        else if (g_v2_cf == R_CUSTRM) rmset_question(q, sizeof q);
        else if (g_v2_cf == R_KEEPRM) snprintf(q, sizeof q, "Remove the kept download?");
        else { row_value(R_RESTORE, v, sizeof v); snprintf(q, sizeof q, "Restore the backup %s?", v); }
        char left[120];
        const int more = v2_cf_saves(left, sizeof left);  /* (a line more: the window is taller, so it stands clear of the buttons) */
        const float pw = 1000, ph = more ? 400 : 360, px = (1920 - pw) / 2, py = (1080 - ph) / 2, bw = 152 * TP * .9f;
        g_v2_pop_box[0] = px; g_v2_pop_box[1] = py; g_v2_pop_box[2] = pw; g_v2_pop_box[3] = ph;
        v2t_window(c, px, py, pw, ph);
        v2_cf_text(q, px, py + 40, pw, 130, 40);
        if (more) bp_text_box(px, py + ph - 62, pw, 36, left, fp_fit(left, 28, pw - 80), V2_SOFT);
        static const char *const ans[2] = {"No", "Yes"};
        memset(g_v2_cf_rect, 0, sizeof g_v2_cf_rect);
        for (int i = 0; i < 2; i++) {  /* the game's pills, the one the hand is on lit */
            float bx = px + pw / 2 + (i ? 40 : -40 - bw), by = py + 190;
            int *cr = g_v2_cf_rect[i];
            v2t_rect(cr, bx, by, bw, 40 * TP);
            v2t_pill(c, bx, by, bw, i == g_v2_cf_yes || v2t_held_on(cr), 0, ans[i], 36);
        }
    }
    if (g_v2_more) v2_more_draw(c, w, h, 1);
    if (g_v2_big && pv) { ov_fill(c, 0, 0, w, h, 0xC0100806u); v2_mini(c, 160, 60, 1600, 920); }
    (void)k;
}
static void v2t_draw(int w, int h) {
    static ov_canvas cv;
    v2_fit(w, h);
    float k = g_v2_k;
    v2t_style_sheet(v2_style_now());  /* the parts of the menu style shown now */
    v2t_page_t pg[16];
    int np = v2t_pages(g_v2_cat, pg, 16);
    if (g_v2t_cat != g_v2_cat) {
        g_v2t_cat = g_v2_cat; g_v2t_page = 0;
        if (test_getenv("FFD_SETTINGS_LOG")) {  /* TEST: the rows on each page of the category shown (tools/smoke/menu-controls.sh) */
            char t[96]; int o = 0;
            for (int i = 0; i < np && o < (int)sizeof t - 4; i++) o += snprintf(t + o, sizeof t - o, " %d", pg[i].n);
            rt_log("settings: touch pages of %s:%s\n", k_cats[g_v2_cat].name, np ? t : " none");
        }
    }
    if (!g_v2_pop && !g_v2_cf && g_v2_left < NCATS) {  /* the page follows the selected row (pad, a row that went away) */
        int p = v2t_page_of(pg, np, g_sel);
        if (p >= 0) g_v2t_page = p;
        else if (np) { if (g_v2t_page >= np) g_v2t_page = np - 1; if (g_v2_col == 1) select_row(pg[g_v2t_page].rows[0]); }
    }
    const v2t_page_t *P = np ? &pg[g_v2t_page] : NULL;
    int pv = 0;
    for (int i = 0; P && i < P->n; i++) pv |= v2_has_preview(P->rows[i]);
    if (!pv || g_v2_more) g_v2_big = 0;

    uint64_t rt0 = SDL_GetTicksNS();  /* FFD_MENU_TIME=2: each redraw's own time (the page drawn, before the upload) */

    /* the layout first (nothing drawn): the help box's text and height, the categories' tiles, the rows' bands */
    const char *hs = g_v2_col == 1 || g_v2_pop || (g_v2_left >= NCATS && g_sel == R_TITLE_B) ? row_help(g_sel) : k_cats[g_v2_cat].help;
    if ((g_v2_col == 1 || g_v2_pop) && row_value_help(g_sel)) hs = row_value_help(g_sel);  /* owner 12-20: the highlighted value's help */
    if (!hs) hs = "";
    char note[160] = "";
    {
        int want = settings_language();
        if (g_host.choose_version && g_version != g_host.running_version) snprintf(note, sizeof note, "Restart the game to play version %s.", datadir_version_name((ffd_ver_t)g_version));
        else if (g_host.lang_now ? g_host.lang_now() == -2 : want != g_boot_lang)
            snprintf(note, sizeof note, g_host.lang_now ? "%s: once the battle, message or event ends." : "Restart the game to play in %s.", k_lang_names[settings_lang_index(want)]);
        else if (g_v2_cat == V2_PIXEL_CAT && (pk_running() || pk_failed())) keep_note(note, sizeof note);
        else if (g_v2_col == 1 && !v2_has_preview(g_sel) && !row_off(g_sel)) v2_window_note(g_sel, note, sizeof note);  /* no picture yet */
    }
    char hl[6][640];
    float hz = 33;
    int hn = v2_help_fit(hs, 33, 26, 1700, note[0] ? 1 : 2, hl, &hz);
    if (!hn) hn = v2_help_fit(hs, 30, 24, 1700, note[0] ? 2 : 3, hl, &hz);
    if (!hn) { int cut; hz = 24; hn = v2_wrap_n(hs, 24, 1700, hl, 3, &cut); }
    int lines = hn + (note[0] != 0);
    float HHt = lines <= 2 ? 132 : 132 + (lines - 2) * (hz + 8);
    if (lines > 2 && font_menu && v2_style_now() == 2) HHt += 16;  /* the thick frame and the lines of the pixel font: clear of each other */
    const float top = T_TOP + (HHt - 132);
    int nc = 0;
    unsigned shown = 0;
    for (int c = 0; c < NCATS; c++) if (v2_cat_shown(c)) { nc++; shown |= 1u << c; }
    float th = (T_BY - 26 - top) / (nc ? nc : 1);
    if (th > 82) th = 82;
    const float RX = pv ? T_RX + T_PW + 12 : T_RX, RW = T_RXE - RX, bandh = (T_BY - 26 - top) / T_ROWS;  /* the Preview on the far left, the rows beside it (owner 12-23) */
    g_v2t_rx = RX;

    /* W 12-20 (M's RP5 pass: 192-196 ms a frame idle, the page redrawn and 8 MB uploaded every frame): draw and upload only when what the
     * page shows changed: an input to the menu, a setting, the window, the menu style or font, a held button, the texts (help, note, row
     * labels and values: an import's progress, a timer's message), a preview picture (a game frame copied, a replay or a window picture
     * read). Else last frame's texture, not sent again */
    typedef struct { unsigned in, sig, held, ex; int w, h, st, fg, ser, sg, wg, pop, cf, cfy, more, sel, cat, col, left, page, big, peek, slide; settings_t set; } v2t_key;
    v2t_key key;
    memset(&key, 0, sizeof key);
    {
        int cw, ch;
        key.in = g_ui_inputs; key.w = w; key.h = h; key.st = v2_style_now(); key.fg = font_gen * 2 + font_menu; gl1_capture(&cw, &ch, &key.ser);
        key.sg = savedpics_gen(); key.wg = g_wp_gen; key.ex = ex_tick(pv); key.pop = g_v2_pop; key.cf = g_v2_cf; key.cfy = g_v2_cf_yes; key.sel = g_sel; key.cat = g_v2_cat;
        key.col = g_v2_col; key.left = g_v2_left; key.page = g_v2t_page; key.big = g_v2_big; key.peek = g_v2_peek; key.slide = g_v2t_sliding; key.more = g_v2_more;
        memcpy(&key.set, &g_settings, sizeof g_settings);
        unsigned hsh = 2166136261u;
#define V2T_SIG(str) do { const char *s_ = (str); for (; s_ && *s_; s_++) hsh = (hsh ^ (unsigned char)*s_) * 16777619u; hsh = (hsh ^ 0xff) * 16777619u; } while (0)
        V2T_SIG(hs); V2T_SIG(note); V2T_SIG(pv ? v2_pv_note() : "");  V2T_SIG(!row_visible(R_TITLE_B) ? "" : row_off(R_TITLE_B) ? "off" : "on");
        for (int i = 0; P && i < P->n; i++) {
            int r = P->rows[i];
            char v[96] = "";
            if (value_row(r) && r != R_VOLUME) row_value(r, v, sizeof v);  /* (the volume is key.set: a drag on it only moves the slider) */
            V2T_SIG(v2t_label(r)); V2T_SIG(v); V2T_SIG(row_off(r) ? "off" : "on"); V2T_SIG(v2_has_preview(r) ? "p" : "-");
        }
        for (int i = 0; g_v2_pop && k_pops[g_v2_pop].rows[i] >= 0; i++) { char v[96] = ""; int r = k_pops[g_v2_pop].rows[i]; if (value_row(r)) row_value(r, v, sizeof v); V2T_SIG(v); }
#undef V2T_SIG
        key.sig = hsh;
        unsigned hb = 0, bit = 0;  /* the held buttons (press and finger on the same one) */
#define V2T_HELD(rect) do { if (v2t_held_on(rect)) hb = (hb ^ (bit + 1)) * 16777619u; bit++; } while (0)
        for (int c = 0; c < NCATS; c++) V2T_HELD(g_v2_cat_rect[c]);
        for (int r = 0; r < R_COUNT; r++) { V2T_HELD(g_left_rect[r]); V2T_HELD(g_right_rect[r]); }
        for (int i = 0; i < T_ROWS; i++) for (int j = 0; j < T_OPT_MAX; j++) V2T_HELD(g_v2t_opt[i][j]);
        for (int i = 0; i < T_ROWS; i++) V2T_HELD(g_v2t_info[i]);
        for (int p = 0; p < 8; p++) V2T_HELD(g_v2t_tab[p]);
        V2T_HELD(g_v2t_quit); V2T_HELD(g_v2t_home); V2T_HELD(g_v2t_back); V2T_HELD(g_v2t_hold); V2T_HELD(g_v2t_pic); V2T_HELD(g_v2_cf_rect[0]); V2T_HELD(g_v2_cf_rect[1]);
#undef V2T_HELD
        key.held = hb;
    }
    static v2t_key last;
    static int have;
    if (g_v2t_stale) have = 0;  /* the desktop layout drew in between (g_v2t_stale): the tiles' rects are its own */
    if (have && cv.px && cv.w == w && cv.h == h) {
        if (!memcmp(&last, &key, sizeof key)) { gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 1, 0); v2t_patch_show(); return; }
        /* the owner (12-20): while the finger drags the volume slider only its knob, fill and % move (a small picture over the kept page),
         * the whole page when the finger lifts */
        v2t_key t = key;  /* (memset first: the padding compares equal) */
        t.set.volume = last.set.volume;
        if (g_v2t_sliding && !memcmp(&last, &t, sizeof t) && v2t_patch_draw(k)) {
            last = key;
            gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 1, 0);
            v2t_patch_show();
            return;
        }
    }
    char why[160] = "";
    {   /* FFD_MENU_TIME=2: what made this redraw */
        const char *mt = getenv("FFD_MENU_TIME");
        if (mt && *mt == '2') {
#define V2T_WHY(f) if (!have || memcmp(&last.f, &key.f, sizeof key.f)) snprintf(why + strlen(why), sizeof why - strlen(why), " " #f)
            V2T_WHY(in); V2T_WHY(sig); V2T_WHY(held); V2T_WHY(w); V2T_WHY(h); V2T_WHY(st); V2T_WHY(fg); V2T_WHY(ser); V2T_WHY(sg); V2T_WHY(wg); V2T_WHY(pop);
            V2T_WHY(cf); V2T_WHY(cfy); V2T_WHY(more); V2T_WHY(sel); V2T_WHY(cat); V2T_WHY(col); V2T_WHY(left); V2T_WHY(page); V2T_WHY(big); V2T_WHY(peek); V2T_WHY(slide); V2T_WHY(set);
#undef V2T_WHY
        }
    }
    memcpy(&last, &key, sizeof key);
    have = 1;
    g_v2t_patch.on = 0;

    /* W 12-20 (M's RP5 pass): the parts that stay while the player moves through the rows are drawn once into a base and copied: the
     * backdrop, the help box's window, the categories (tiles, names, the hand), the rows' and the Preview's windows. Rebuilt when one of
     * them changes (window, style, colour, font, the help box's height, the category, the hand, a finger on a tile) */
    static ov_canvas base;
    typedef struct { int w, h, st, col5, fg, pv, cat, col, left, held; unsigned shown; float k, ox, oy, HHt; char title[160]; } v2t_bkey;
    v2t_bkey bk;
    memset(&bk, 0, sizeof bk);
    /* the title line, as the game's "Config 1" (under the help box's shadow) */
    snprintf(bk.title, sizeof bk.title, "Settings  \xc2\xb7  %s%s%s", k_cats[g_v2_cat].name, P && P->group[0] ? "  \xc2\xb7  " : "", P && P->group[0] ? P->group : "");
    if (v2_cat_data(g_v2_cat)) { const size_t n = strlen(bk.title); snprintf(bk.title + n, sizeof bk.title - n, "  \xc2\xb7  %s", app_version_line()); }  /* the app's own number, for a report */
    bk.w = w; bk.h = h; bk.st = v2_style_now(); bk.col5 = g_settings.window_color; bk.fg = font_gen * 2 + font_menu; bk.pv = pv; bk.cat = g_v2_cat;
    bk.col = g_v2_col + (g_v2_cf ? 2 : 0); bk.left = g_v2_left; bk.shown = shown; bk.k = k; bk.ox = g_v2_ox; bk.oy = g_v2_oy; bk.HHt = HHt;
    for (int c = 0; c < NCATS; c++) if (v2t_held_on(g_v2_cat_rect[c])) bk.held |= 1 << c;
    static unsigned char blast[sizeof bk];
    static int bhave;
    if (g_v2t_stale) { bhave = 0; g_v2t_stale = 0; }
    uint64_t bt0 = SDL_GetTicksNS(), bt1 = bt0;
    if (!bhave || !base.px || base.w != w || base.h != h || memcmp(blast, &bk, sizeof bk)) {
        /* ORCH 12-21 (M's RP5 pass: a tap on a category ~190 ms, the base built twice, at the press and the release): when only the tiles'
         * look (held, chosen, the hand) and the title changed, the base is drawn again only over those (a clip, ov_clip: the same pixels
         * as a full build there); else in full */
        int rc[16][4], nrc = 0, part = bhave && base.px && base.w == w && base.h == h;
        if (part) {
            v2t_bkey a = bk, b;
            memcpy(&b, blast, sizeof b);
            a.held = b.held; a.cat = b.cat; a.col = b.col; a.left = b.left; a.pv = b.pv; memcpy(a.title, b.title, sizeof a.title);
            part = !memcmp(&a, &b, sizeof a);
            if (part && bk.pv != b.pv) {  /* the Preview window comes or goes: the rows' and the Preview's windows with their shadows (30 + 1 units
                                           * around, 10 lower; a menu style's: 6 right, 12 lower) */
                rc[nrc][0] = (int)floorf(g_v2_ox + (T_RX - 32) * k) - 3; rc[nrc][1] = (int)floorf(g_v2_oy + (top - 32) * k) - 3;
                rc[nrc][2] = (int)ceilf(g_v2_ox + (T_RXE + 32) * k) + 4; rc[nrc][3] = (int)ceilf(g_v2_oy + (top + bandh * T_ROWS + 44) * k) + 4; nrc++;
            }
            if (part && strcmp(bk.title, b.title)) {  /* the title line: the strip above the help box (the help box's shadow under it is drawn again too) */
                int y1 = (int)ceilf(g_v2_oy + 66 * k) + 2;
                rc[nrc][0] = 0; rc[nrc][1] = 0; rc[nrc][2] = w; rc[nrc][3] = y1; nrc++;
            }
            for (int c = 0; part && c < NCATS; c++) {
                if (!(shown >> c & 1)) continue;
                const int on_b = (b.held >> c & 1) || c == b.cat, on_a = (bk.held >> c & 1) || c == bk.cat;
                #define T_HAND(q) (((q).col & 1 ? c == (q).cat : (q).left == c) ? (q).col ? 2 : 1 : 0)
                const int hb = T_HAND(b), ha = T_HAND(bk);  /* 0 no hand, 1 the hand, 2 dimmed */
                if (on_a == on_b && ha == hb) continue;
                const int *cr = g_v2_cat_rect[c];  /* (the same place: the help box's height and the tiles shown are unchanged) */
                if (nrc + 2 > 16) { part = 0; break; }
                rc[nrc][0] = cr[0] - 3; rc[nrc][1] = cr[1] - 3; rc[nrc][2] = cr[0] + cr[2] + 4; rc[nrc][3] = cr[1] + cr[3] + 4; nrc++;
                if (ha != hb) {  /* the hand's box (bluepage.c hand: 110 x 80 units at .6, its shadow), wherever the name begins */
                    const float s = .6f * k, ty = cr[1] + cr[3] / 2.f;
                    rc[nrc][0] = (int)floorf(g_v2_ox + (T_LX + 16) * k - 130 * s) - 3; rc[nrc][1] = (int)floorf(ty - 30 * s) - 3;
                    rc[nrc][2] = cr[0] + cr[2] + 4; rc[nrc][3] = (int)ceilf(ty + 62 * s) + 4; nrc++;
                }
            }
            if (part && !nrc) part = 0;  /* (nothing found: in full) */
        }
        memcpy(blast, &bk, sizeof bk);
        bhave = 1;
        if (!part) ov_begin(&base, w, h, 0xFF100A08u);  /* opaque (ORCH 12-20: nothing of the game shows through, as the game's own Config page) */
        for (int pass = 0; pass < (part ? nrc : 1); pass++) {
        if (part) {
            int *r = rc[pass];
            if (r[0] < 0) r[0] = 0;
            if (r[1] < 0) r[1] = 0;
            if (r[2] > w) r[2] = w;
            if (r[3] > h) r[3] = h;
            if (r[2] <= r[0] || r[3] <= r[1]) continue;
            ov_fill(&base, r[0], r[1], r[2] - r[0], r[3] - r[1], 0xFF100A08u);
            ov_clip = (ov_clip_t){1, r[0], r[1], r[2], r[3]};
        }
        bp_view(&base, k, g_v2_ox, g_v2_oy);
        bp_rect(-g_v2_ox / k, -g_v2_oy / k, w / k, h / k / 2, 0, V2C(22, 26, 58), V2C(66, 78, 150), 1);  /* the game's backdrop: light in the middle */
        bp_rect(-g_v2_ox / k, -g_v2_oy / k + h / k / 2, w / k, h / k / 2, 0, V2C(66, 78, 150), V2C(22, 26, 58), 1);
        bp_text(94, 46, bk.title, 34, V2_WHITE, 0);
        v2t_window(&base, 62, 68, 1796, HHt);  /* the help box (the game's 640x48 box at the top) */
        /* the categories: the game's menu tiles (button skin), the chosen one held; the hand on the one shown */
        memset(g_v2_cat_rect, 0, sizeof g_v2_cat_rect);
        float y = top;
        for (int c = 0; c < NCATS; c++) {
            if (!(shown >> c & 1)) continue;
            int *cr = g_v2_cat_rect[c];
            v2t_rect(cr, T_LX, y, T_LW, th - 6);
            bp_window_rgb555(T_LX, y, T_LW, th - 6, g_settings.window_color);
            v2t_button(&base, T_LX, y, T_LW, th - 6, 0, (bk.held >> c & 1) || c == g_v2_cat);
            float z = 31;
            while (z > 22 && bp_text_width(k_cats[c].name, z) > T_LW - 40) z -= 1;
            bp_text_box(T_LX, y, T_LW, th - 6, k_cats[c].name, z, V2_WHITE);
            if ((g_v2_col == 0 && g_v2_left == c) || (g_v2_col == 1 && c == g_v2_cat))  /* tight at the name's left, as at a row's */
                (g_v2_col || g_v2_cf ? bp_hand_dim : bp_hand)(T_LX + T_LW / 2.f - bp_text_width(k_cats[c].name, z) / 2 - 4 - 13 * .6f, y + (th - 6) / 2, .6f);
            y += th;
        }
        v2t_window(&base, RX, top, RW, bandh * T_ROWS);  /* the rows' window */
        if (pv) {  /* the Preview's window and title */
            v2t_window(&base, T_RX, top, T_PW, bandh * T_ROWS);
            bp_text_box(T_RX, top + 18, T_PW, 48, "Preview", 30, V2_GROUP);  /* owner 12-20: the Preview window's parts centred */
        }
        ov_clip.on = 0;
        }
        bt1 = SDL_GetTicksNS();
    }
    {   /* the page starts as the base (no fill first: every pixel is copied) */
        size_t need = (size_t)w * h * 4;
        if (need > cv.cap) { uint8_t *p = realloc(cv.px, need); if (!p) return; cv.px = p; cv.cap = need; }
        cv.w = w; cv.h = h;
        memcpy(cv.px, base.px, need);
    }
    bp_view(&cv, k, g_v2_ox, g_v2_oy);
    for (int r = 0; r < R_COUNT; r++) { memset(g_row_rect[r], 0, sizeof g_row_rect[r]); memset(g_left_rect[r], 0, sizeof g_left_rect[r]); memset(g_right_rect[r], 0, sizeof g_right_rect[r]); }
    memset(g_v2t_opt, 0, sizeof g_v2t_opt); memset(g_v2t_optn, 0, sizeof g_v2t_optn); memset(g_v2t_info, 0, sizeof g_v2t_info);
    memset(g_v2t_slide, 0, sizeof g_v2t_slide); memset(g_v2t_rowof, 0xff, sizeof g_v2t_rowof); memset(g_v2t_tab, 0, sizeof g_v2t_tab); memset(g_v2t_hold, 0, sizeof g_v2t_hold); memset(g_v2t_pic, 0, sizeof g_v2t_pic);

    {   /* the help box's text: the row's help, the note in yellow */
        const float pitch = hz + 10, y1 = 68 + (HHt - lines * pitch) / 2, y0 = y1 + hz * .78f;
        for (int i = 0; i < lines; i++) {
            const char *const t = i < hn ? hl[i] : note;
            const uint32_t col = i < hn ? V2_WHITE : V2_NOTE;
            if (font_menu) bp_text_line(110, y1 + pitch * i, pitch, t, hz, col); else bp_text(110, y0 + pitch * i, t, hz, col, 0);  /* (the pixel font's real height) */
        }
    }

    /* the rows: a band per row (the label frame, the value frame and its control) */
    for (int i = 0; P && i < P->n; i++) {
        int r = P->rows[i];
        /* inside the window's frame (M's RP5 pass 12-20: a full 5-row page covered the bottom frame): the bands share the height less the
         * frame at the top and the bottom (10 each), 8 between */
        const float pitch = (bandh * T_ROWS - 20 + 8) / T_ROWS;
        v2t_row(&cv, i, r, RX, RW, top + 10 + i * pitch, pitch - 8, g_v2_col == 1 && !g_v2_pop && !g_v2_cf && r == g_sel);
    }

    /* the Preview (only on a page with a preview row): the real picture, press-and-hold for larger, Hold: see the game */
    if (pv) {
        float px = T_RX, pw = T_PW, bx = px + 26, bwid = pw - 52, bht = bwid * 9 / 16;
        (void)pw;
        v2t_rect(g_v2t_pic, bx, top + 74, bwid, bht);
        if (!g_v2_big) v2_mini(&cv, bx, top + 74, bwid, bht);
        const char *pn = v2_pv_note();
        char pl[3][640];
        float pz = 26;
        int pnn = v2_help_fit(pn, 26, 22, bwid, 3, pl, &pz);
        for (int i = 0; i < pnn; i++) bp_text_box(bx, top + 74 + bht + 20 + i * (pz + 8), bwid, pz + 8, pl[i], pz, V2_SOFT);
        float hy = top + bandh * T_ROWS - 40 * TP - 46;  /* (clear of "Quit the game" under it: a thumb) */
        v2t_rect(g_v2t_hold, bx, hy, bwid, 40 * TP);
        v2t_pill(&cv, bx, hy, bwid, g_v2_peek || v2t_held_on(g_v2t_hold), 0, "Hold: see the game", 31);
    }

    /* the bottom: Quit, the page tabs (the game's 64x40 buttons, the page shown sunken), Back */
    v2t_rect(g_v2t_quit, T_QX, T_BY, T_LW, 40 * TP);
    v2t_pill(&cv, T_QX, T_BY, T_LW, v2t_held_on(g_v2t_quit), 0, "Quit the game", 31);
    const int home = row_visible(R_TITLE_B);  /* Return to title, while a game is loaded */
    v2t_rect(g_v2t_home, T_TX, T_BY, home ? T_LW : 0, home ? 40 * TP : 0);
    if (home) v2t_pill_c(&cv, T_TX, T_BY, T_LW, v2t_held_on(g_v2t_home), 0, row_label(R_TITLE_B), 31, row_off(R_TITLE_B) ? V2_DIM : V2_WHITE);
    const float ttx = T_TX + (home ? T_LW + 12 : 0);
    g_v2t_ntab = np > 1 ? (np > 8 ? 8 : np) : 0;
    /* the tabs share the room between Quit and Back (6+ pages: narrower than the game's 64-unit button, never under Back) */
    const float troom = 1920 - 12 - 152 * TP - 16 - ttx, tw = g_v2t_ntab ? fminf(64 * TP, (troom - 12 * (g_v2t_ntab - 1)) / g_v2t_ntab) : 0;
    for (int p = 0; p < g_v2t_ntab; p++) {
        float tx = ttx + p * (tw + 12);
        int *tr = g_v2t_tab[p];
        v2t_rect(tr, tx, T_BY, tw, 40 * TP);
        bp_window_rgb555(tx, T_BY, tw, 40 * TP, g_settings.window_color);
        v2t_button(&cv, tx, T_BY, tw, 40 * TP, p == g_v2t_page, v2t_held_on(tr));
        char t[8];
        snprintf(t, sizeof t, "%d", p + 1);
        bp_text_box(tx, T_BY, tw, 40 * TP, t, 34, p == g_v2t_page ? V2_WHITE : V2_DIM);
    }
    v2t_rect(g_v2t_back, 1920 - 12 - 152 * TP, T_BY, 152 * TP, 40 * TP);
    v2t_pill(&cv, 1920 - 12 - 152 * TP, T_BY, 152 * TP, v2t_held_on(g_v2t_back), 1, "Back", 34);

    v2t_overlays(&cv, w, h, pv);
    if (test_getenv("FFD_SETTINGS_LOG") && g_v2_col == 1 && g_sel >= 0 && g_sel < R_COUNT) {
        static int seen[R_COUNT];
        if (!seen[g_sel]++) rt_log("settings: touch row reached: %s / %s (page %d of %d, %s)\n", k_cats[g_v2_cat].name, row_label(g_sel), g_v2t_page + 1, np,
                                   value_row(g_sel) && P ? (v2t_options(g_sel, (const char *[5]){0}) ? "buttons" : g_sel == R_VOLUME ? "slider" : "arrows") : "action");
    }
    { const char *mt = getenv("FFD_MENU_TIME"); if (mt && *mt == '2') SDL_Log("menu redraw (touch): %.2f ms, base %.2f ms (%s)", (double)(SDL_GetTicksNS() - rt0) / 1e6, (double)(bt1 - bt0) / 1e6, why[0] ? why + 1 : "-"); }
    gl1_overlay_rgba_keep(cv.px, w, h, 0, 0, 1, 1);
}

/* ---- the pointer: taps act on release (as the game's buttons); a swipe across the rows turns the page */
static void v2t_set_page(int p) {
    v2t_page_t pg[16];
    int np = v2t_pages(g_v2_cat, pg, 16);
    if (p < 0 || p >= np) return;
    v2_disarm();
    g_v2t_page = p; g_v2_col = 1;
    select_row(pg[p].rows[0]);
}
/* the volume slider follows the finger (B ANDROID-SETTINGS-B.md 2.1: it acted on release only, and a drag on it turned the page) */
static void v2t_slide_to(float x) {
    float v = (x - g_v2t_slide[0]) / (float)(g_v2t_slide[2] > 0 ? g_v2t_slide[2] : 1);
    int vol = (int)(v * 20 + .5f) * 5;
    vol = vol < 0 ? 0 : vol > 100 ? 100 : vol;
    if (vol == g_settings.volume) return;
    g_settings.volume = vol;
    if (g_host.apply_volume) g_host.apply_volume();
}
static void v2t_reset(void) {  /* v2_open: nothing held over from a press the menu closed under */
    g_v2t_dx = -1; g_v2t_swallow = 0; g_v2t_sliding = 0; g_v2_big = g_v2_bigpress = 0;
}
static void v2t_press(float x, float y, int down) {
    if (down && g_v2t_stale) { g_v2t_swallow = 1; return; }  /* the tap that switches from the desktop layout: only switches (as a pad's first press) */
    if (g_v2_more) { g_v2t_dx = -1; return; }  /* the box: only a tap closes it (v2_pointer) */
    if (down) {
        g_v2t_dx = x; g_v2t_dy = y; g_v2t_px = x; g_v2t_py = y;
        if (!g_v2_cf && !g_v2_pop && inside(g_v2t_slide, x, y)) { g_v2t_sliding = 1; select_row(R_VOLUME); g_v2_col = 1; v2t_slide_to(x); return; }
        if (!g_v2_cf && !g_v2_pop && inside(g_v2t_hold, x, y)) g_v2_peek = 1;
        if (!g_v2_cf && !g_v2_pop && inside(g_v2t_pic, x, y)) g_v2_big = g_v2_bigpress = 1;
        return;
    }
    if (g_v2_peek) g_v2_peek = 0;
    if (g_v2_bigpress) g_v2_big = 0;
    if (g_v2t_sliding) { v2t_slide_to(x); g_v2t_sliding = 0; g_v2t_swallow = 1; g_v2t_dx = -1; return; }  /* the release ends the drag (no swipe, no tap) */
    float dx = (x - g_v2t_dx) / g_v2_k, dy = (y - g_v2t_dy) / g_v2_k;
    float sx = (g_v2t_dx - g_v2_ox) / g_v2_k;
    if (g_v2t_dx >= 0 && !g_v2_cf && !g_v2_pop && sx >= g_v2t_rx && sx < T_LX && fabsf(dx) > 160 && fabsf(dx) > 2 * fabsf(dy)) {  /* a swipe on the rows: the next / previous page */
        v2t_set_page(g_v2t_page + (dx < 0 ? 1 : -1));
        g_v2t_swallow = 1;
    }
    g_v2t_dx = -1;
}
static void v2t_pointer_end(void) { g_v2t_swallow = 0; }
static int v2t_hit(float x, float y) {  /* what is under the point, for v2_hit */
    for (int c = 0; c < NCATS; c++) if (inside(g_v2_cat_rect[c], x, y)) return 1100 + c;
    if (inside(g_v2t_back, x, y)) return 1200;
    if (inside(g_v2t_quit, x, y)) return 1201;
    if (inside(g_v2t_home, x, y)) return 1202;
    for (int p = 0; p < g_v2t_ntab; p++) if (inside(g_v2t_tab[p], x, y)) return 1300 + p;
    if (inside(g_v2t_hold, x, y)) return 1400;
    if (inside(g_v2t_pic, x, y)) return 1401;
    for (int i = 0; i < T_ROWS; i++) {
        const int r = g_v2t_rowof[i];
        if (r < 0 || r >= R_COUNT || !inside(g_row_rect[r], x, y)) continue;
        if (inside(g_v2t_info[i], x, y)) return 1600 + r;
        for (int j = 0; j < T_OPT_MAX; j++) if (inside(g_v2t_opt[i][j], x, y)) return 1500 + i * 16 + j;
        return 1500 + i * 16 + (inside(g_left_rect[r], x, y) ? 13 : inside(g_right_rect[r], x, y) ? 14 : 15);
    }
    return -1;
}
static void v2t_pointer(float x, float y, int click) {
    g_v2t_px = x; g_v2t_py = y;
    if (g_v2t_sliding && !click) { v2t_slide_to(x); return; }
    if (g_v2t_swallow) { if (click) g_v2t_swallow = 0; return; }
    if (g_v2_bigpress) { if (click) g_v2_bigpress = 0; return; }
    if (inside(g_v2t_hold, x, y)) { if (click) g_v2_peek = 0; return; }
    if (!click) {  /* hover (a mouse): the row under it, as the desktop layout */
        for (int i = 0; i < T_ROWS; i++) { int r = g_v2t_rowof[i]; if (r >= 0 && r < R_COUNT && row_visible(r) && inside(g_row_rect[r], x, y)) { if (g_sel != r) { g_v2_col = 1; select_row(r); } return; } }
        return;
    }
    for (int c = 0; c < NCATS; c++) if (inside(g_v2_cat_rect[c], x, y)) { v2_disarm(); g_v2_left = c; v2_set_cat(c); g_v2_col = 1; return; }
    if (inside(g_v2t_back, x, y)) { settings_ui_close(); return; }
    if (inside(g_v2t_quit, x, y)) { int e[3]; g_v2_col = 0; g_v2_left = NCATS + v2_ends(e) - 1; v2_cf_open(R_QUIT); return; }
    if (inside(g_v2t_home, x, y)) { g_v2_col = 0; g_v2_left = NCATS + 1; if (row_off(R_TITLE_B)) select_row(R_TITLE_B); else v2_cf_open(R_TITLE_B); return; }
    for (int p = 0; p < g_v2t_ntab; p++) if (inside(g_v2t_tab[p], x, y)) { v2t_set_page(p); return; }
    if (inside(g_v2t_slide, x, y)) { select_row(R_VOLUME); g_v2_col = 1; v2t_slide_to(x); return; }  /* (a mouse click without a press event) */
    for (int i = 0; i < T_ROWS; i++) {
        int r = g_v2t_rowof[i];
        if (r < 0 || r >= R_COUNT || !inside(g_row_rect[r], x, y)) continue;
        g_v2_col = 1;
        select_row(r);
        if (inside(g_v2t_info[i], x, y)) { v2_more_open(r); return; }
        if (g_v2t_optn[i] > 0) {
            const char *opt[5];
            int n = v2t_options(r, opt);
            for (int j = 0; j < n && j < T_OPT_MAX; j++) if (inside(g_v2t_opt[i][j], x, y)) { v2t_choose(r, opt[j]); return; }
            return;
        }
        if (g_v2t_optn[i] < 0) {  /* the action button: as A on the row */
            if (!inside(g_v2t_opt[i][0], x, y)) return;
            if (r == R_DATADIR) { dd_activate(); return; }
            if (r == R_RESTORE) { v2_cf_open(r); return; }
            v2_activate();
            return;
        }
        if (inside(g_left_rect[r], x, y)) change(-1);
        else if (inside(g_right_rect[r], x, y)) change(1);
        else if (v2_confirm_row(r)) v2_cf_open(r);  /* the value between the arrows: Restore a backup, Remove an art set */
        return;
    }
}
