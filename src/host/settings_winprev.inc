/* owner 12-20 (OK for A): the Preview of the battle / dialog window rows with no battle / message on screen shows the game's own windows:
 * pictures of the player's last battle / message, drawn by the game once per combination of the three values (savedpics.c win_frames),
 * used only while the window size, look, Picture size and Widescreen match the ones saved with them. None yet: a note instead of a
 * Preview. In a battle (battle rows) or with a message up (dialog rows) the Preview keeps the live picture (v2_mini).
 * wp_layout: where the windows go (wsaxis.h, the same functions as the hooks), only to tell which combinations look the same here. */
enum { WPK_CMD, WPK_ENEMY, WPK_PARTY, WPK_MSG, WPK_YN };
typedef struct { int n, kind[4]; float s, ox, oy, r[4][4]; } wp_lay;  /* rects in game units; s, ox, oy: units -> window pixels */
static int wp_battle_row(int r) { return r == R_BWIDTH || r == R_BPOS || r == R_BSIZE; }
static int wp_dialog_row(int r) { return r == R_DWIDTH || r == R_DPOS || r == R_DSIZE; }
/* the row's Preview is a saved picture (else the live game). Dialog rows with a Picture size change that waits for the open message (gl1_pixel_pending):
 * the game still draws the old size, so the live picture would show these rows for a size that is on its way out: a saved one of the new size, or a note */
static int wp_drawn(int r) { return (wp_battle_row(r) && padui_scene() != 4) || (wp_dialog_row(r) && (!rt_msg_shown() || gl1_pixel_pending())); }

/* the windows of a battle (battle = 1) or a bottom message with its Yes / No list, for the settings S at a dw x dh window */
static wp_lay wp_layout(const settings_t *S, int battle, int dw, int dh, int cui) {
    static const float asp[WS_COUNT] = {0, 16.0f / 9, 21.0f / 9, -1};  /* settings.c settings_apply */
    wp_lay L;
    memset(&L, 0, sizeof L);
    if (dw <= 0 || dh <= 0) return L;
    int pk = ws_pixel_k_for(settings_scaling(S) == SC_PIXEL, dw, dh);
    ws_axes_t ax = ws_axes_k(asp[S->widescreen >= 0 && S->widescreen < WS_COUNT ? S->widescreen : 0], dw, dh, pk);
    float fx = ax.w > 640 ? ax.fx : 0, fy = ax.fy > 0 ? ax.fy : 384;
    int dxc = ax.w > 640 && fx > 640 ? (int)ceilf((fx - 640) * .5f) : 0;  /* enhance.c ws_dx */
    int full = battle ? S->battle_full : S->dialog_full, large = battle ? S->battle_large : S->dialog_large;
    int dx = ws_win_dx(full, ws_large_in_use(large, dw, dh, pk, dxc, fx, fy, battle ? 6 : 0), dxc, fx, fy, ws_side_inset_u(dw, dh, pk));  /* ws_ui_dx / fm_ui_dx (B FULLWIDTH-FIT) */
    float fs = fminf((float)dw / 640, (float)dh / 384);
    float lf = battle ? ws_large_f(dw, dh, dx, ws_fit_dy(dw, dh), 6) : ws_large_f(dw, dh, ws_ui_margin(dxc, fx, fy), ws_fit_dy(dw, dh), 0);
    int lg = large && ws_large_beats(dw, dh, pk, lf);
    L.s = lg ? fs * lf : pk ? (float)pk : fs;
    L.ox = (dw - 640 * L.s) / 2; L.oy = (dh - 384 * L.s) / 2;
#define WP_ADD(k, x, y, w, h) do { L.kind[L.n] = (k); L.r[L.n][0] = (x); L.r[L.n][1] = (y); L.r[L.n][2] = (w); L.r[L.n][3] = (h); L.n++; } while (0)
    if (battle) {
        int dy = (lg ? ws_fit_dy(dw, dh) : ws_margin(fy, 384)) + (cui ? 0 : -6);  /* enhance.c ws_bdy (PANEL_LIFT in the touch look) */
        if (cui) {  /* ctrlui_hooks.c: [command][enemy][party] across the band, 109 high, 20 (Lower: 4) above the 384 line */
            int el, ew, pl, pw, y = 275 - (S->battle_lower ? 4 : 20) + dy;
            ws_band_rects(dx, &el, &ew, &pl, &pw);
            WP_ADD(WPK_CMD, -dx + 4, y, WS_BAND_CMD_W, 109);
            WP_ADD(WPK_ENEMY, el, y, ew, 109);
            WP_ADD(WPK_PARTY, pl, y, pw, 109);
        } else {  /* the game's touch panel (B32 / B41 / B69): a window on a screen edge reaches the margin, the command list moves right */
            WP_ADD(WPK_ENEMY, -dx, 275 + dy, 168 + dx, 109);
            WP_ADD(WPK_PARTY, 168, 275 + dy, 472 + dx, 109);
            WP_ADD(WPK_CMD, 498 + dx, 54 + dy, 140, 220);
        }
    } else {  /* enhance.c: the bottom message 292 .. 382, -dx .. 640 + dx when the field is wider than 5:3 (bm_wide_on), else 80 .. 560 */
        int wide = ws_ui_margin_canvas(dxc, fy) > 0, x0 = wide ? -dx : 80, x1 = wide ? 640 + dx : 560;
        int low = S->dialog_lower ? ws_fm_lower_by(dw, dh, pk, lg ? lf : 0, 382) : 0;
        int yw = 86;  /* the Yes / No window (Yes / No: 82 wide + 4), 70 high, above the message */
        WP_ADD(WPK_YN, cui || !wide ? x1 - yw : 600 - 82 + (wide ? dx : 0), 292 - 70 + low, yw, 70);
        WP_ADD(WPK_MSG, x0, 292 + low, x1 - x0, 90);
    }
#undef WP_ADD
    return L;
}
static int wp_same(const wp_lay *a, const wp_lay *b) {
    if (a->n != b->n || fabsf(a->s - b->s) > .001f) return 0;
    for (int i = 0; i < a->n; i++)
        for (int j = 0; j < 4; j++) if (fabsf(a->r[i][j] - b->r[i][j]) > .01f) return 0;
    return 1;
}
static void wp_combo(settings_t *a, int battle, int c) {  /* combination c = full | lower << 1 | large << 2 */
    if (battle) { a->battle_full = c & 1; a->battle_lower = c >> 1 & 1; a->battle_large = c >> 2 & 1; }
    else { a->dialog_full = c & 1; a->dialog_lower = c >> 1 & 1; a->dialog_large = c >> 2 & 1; }
}
static int wp_combo_now(int battle) {
    const settings_t *S = &g_settings;
    return battle ? (S->battle_full != 0) | (S->battle_lower != 0) << 1 | (S->battle_large != 0) << 2 : (S->dialog_full != 0) | (S->dialog_lower != 0) << 1 | (S->dialog_large != 0) << 2;
}
int settings_win_canon(int battle, int combo, int dw, int dh) {
    settings_t a = g_settings, b = g_settings;
    const int cui = ctrlui_active();
    wp_combo(&b, battle, combo);
    wp_lay lb = wp_layout(&b, battle, dw, dh, cui);
    for (int i = 0; i < combo; i++) {
        wp_combo(&a, battle, i);
        wp_lay la = wp_layout(&a, battle, dw, dh, cui);
        if (wp_same(&la, &lb)) return i;
    }
    return combo;
}
void settings_win_values(int battle, int combo) {
    settings_t a = g_settings;
    if (combo >= 0) wp_combo(&a, battle, combo);
    if (battle) { g_bui_full = a.battle_full != 0; g_bui_lower = a.battle_lower != 0; g_bui_large = a.battle_large != 0; }
    else { g_dlg_full = a.dialog_full != 0; g_dlg_lower = a.dialog_lower != 0; g_dlg_large = a.dialog_large != 0; }
}
void settings_win_key(char *out, size_t n) { snprintf(out, n, "look %d scaling %d ws %d", ctrlui_active(), settings_scaling(&g_settings), g_settings.widescreen); }
/* .. and of a dialog picture: the rows of "Talks" on top (their start values add nothing: pictures saved before 0.9.7.5 stay good) */
void settings_talk_key(char *out, size_t n) {
    const settings_t *const s = &g_settings;
    const size_t l = strlen(out);
    if (l < n && (s->talk_inside || s->talk_outside || s->dialog_portraits > TALK_FACE_SMALL)) snprintf(out + l, n - l, " talk %d%d%d%d", s->talk_inside, s->dialog_portraits, s->talk_outside, s->talk_height);
}

/* the two values of the row give the same windows on this screen (B: Width without pixel scaling, Size where Large is not larger,
 * Position for the touch look's battle windows) */
static int wp_no_change(int r, int dw, int dh, int cui) {
    settings_t a = g_settings, b = g_settings;
    int battle = wp_battle_row(r);
    int *pa = r == R_BWIDTH ? &a.battle_full : r == R_BPOS ? &a.battle_lower : r == R_BSIZE ? &a.battle_large : r == R_DWIDTH ? &a.dialog_full : r == R_DPOS ? &a.dialog_lower : &a.dialog_large;
    int *pb = (int *)((char *)&b + ((char *)pa - (char *)&a));
    *pa = 0; *pb = 1;
    wp_lay la = wp_layout(&a, battle, dw, dh, cui), lb = wp_layout(&b, battle, dw, dh, cui);
    return wp_same(&la, &lb);
}
/* Large makes the windows larger on this screen (pixel scaling, and its box beats the whole scale): settings_ui.c row_off */
static int wp_large_works(int battle, int dw, int dh) {
    settings_t a = g_settings;
    if (battle) a.battle_large = 1; else a.dialog_large = 1;
    int pk = ws_pixel_k_for(settings_scaling(&a) == SC_PIXEL, dw, dh);
    return pk > 0 && fabsf(wp_layout(&a, battle, dw, dh, 1).s - (float)pk) > .001f;
}
static const char *v2_pv_note(void) {  /* the line under the Preview's help */
    if ((g_sel == R_DFACES || g_sel == R_TPLACE || (g_sel == R_MFACES && g_settings.menu_portraits)) && !portraits_dir()) return "This is how it looks with faces.";
    if (g_sel == R_MFACES && !portraits_dir()) return "";
    if (row_off(g_sel)) return "";  /* greyed: the help says why */
    /* the battle art rows before a battle of this run (no replay): the saved battle as it was drawn then (settings_menu.inc v2_saved_name) */
    if (v2_battle_row(g_sel) && g_sel != R_PXSRC0 + PXC_BTLBG - 1 && padui_scene() != 4 && !savedpics_replay_possible()) {
        static int have = -1, age;  /* the file looked at again at most every 60 calls (the touch layout reads this note every frame) */
        if (have < 0 || age++ >= 60) {
            char path[1300];
            SDL_PathInfo pi;
            age = 0;
            have = savedpics_path(v2_saved_name(), path, sizeof path) && SDL_GetPathInfo(path, &pi);
        }
        return have ? "Your last saved battle. Fight one to see changes." : "Fight a battle once to see this here.";
    }
    if (g_sel == R_TURNMARK) return "From your last battle.";
    if (g_sel == R_PXPERFECT && px_no_diff()) return "";  /* (the help says it makes no difference here: no "changes with the value") */
    return "The picture changes with the value.";  /* short: one line in a pixel font too, at every window size */
}
/* no picture yet for this screen: the help says where to get one */
static void v2_window_note(int r, char *note, size_t n) {
    if (wp_battle_row(r)) snprintf(note, n, "Open this in a battle once.");
    else if (wp_dialog_row(r) && rt_msg_shown() && gl1_pixel_pending()) snprintf(note, n, "The open message keeps the old picture size. Close it, then look here.");
    else if (wp_dialog_row(r)) snprintf(note, n, "Open this while a message is shown once.");
    else if (v2_battle_row(r) || r == R_TURNMARK) snprintf(note, n, "Fight a battle once to see this here.");  /* owner 12-21: no picture yet: no Preview */
    else if (v2_preview_row(r)) snprintf(note, n, "Play a little to see a preview here.");
}

/* the saved picture for the chosen values, if its size and key match this screen: cached by name; the file is looked at again at most
 * every 60 menu frames (B review: no file opens every frame) */
static struct { char name[16]; int64_t mt; uint8_t *px; int w, h, ok, age; char key[96]; } g_wp_pic;
static const uint8_t *wp_pic(int r, int *W, int *H) {
    if (!(wp_battle_row(r) || wp_dialog_row(r)) || !wp_drawn(r)) return NULL;
    const int battle = wp_battle_row(r), dw = g_pix_w, dh = g_pix_h;
    if (dw <= 0 || dh <= 0) return NULL;
    char name[16], want[96], key[64];
    snprintf(name, sizeof name, "%s-%d", battle ? "bwin" : "dwin", settings_win_canon(battle, wp_combo_now(battle), dw, dh));
    settings_win_key(key, sizeof key);
    if (!battle) settings_talk_key(key, sizeof key);
    snprintf(want, sizeof want, "%d %d %s%s", dw, dh, key, battle ? "" : SAVEDPICS_DWIN_WORD);  /* (dialog pictures of v0.9.0 / v0.9.1 lack the word: not used) */
    if (strcmp(g_wp_pic.name, name) || g_wp_pic.age++ >= 60) {
        g_wp_pic.age = 0;
        char path[1300], tp[1310];
        SDL_PathInfo pi;
        int have = savedpics_path(name, path, sizeof path) && SDL_GetPathInfo(path, &pi);
        if (!have) { if (g_wp_pic.px) { stbi_image_free(g_wp_pic.px); g_wp_gen++; } g_wp_pic.px = NULL; g_wp_pic.mt = 0; }
        else if (strcmp(g_wp_pic.name, name) || g_wp_pic.mt != (int64_t)pi.modify_time) {
            if (g_wp_pic.px) stbi_image_free(g_wp_pic.px);
            g_wp_pic.px = NULL;
            size_t len = 0;
            int n;
            void *file = SDL_LoadFile(path, &len);
            if (file) g_wp_pic.px = stbi_load_from_memory(file, (int)len, &g_wp_pic.w, &g_wp_pic.h, &n, 4);
            SDL_free(file);
            snprintf(tp, sizeof tp, "%.*s.txt", (int)strlen(path) - 4, path);
            char *t = SDL_LoadFile(tp, &len);
            snprintf(g_wp_pic.key, sizeof g_wp_pic.key, "%s", t ? t : "");
            SDL_free(t);
            g_wp_pic.key[strcspn(g_wp_pic.key, "\r\n")] = 0;
            g_wp_pic.mt = (int64_t)pi.modify_time;
            g_wp_gen++;
        }
        snprintf(g_wp_pic.name, sizeof g_wp_pic.name, "%s", name);
    }
    if (!g_wp_pic.px || strcmp(g_wp_pic.key, want)) return NULL;
    *W = g_wp_pic.w; *H = g_wp_pic.h;
    return g_wp_pic.px;
}
static int v2_winprev_has(int r) { int w, h; return wp_pic(r, &w, &h) != NULL; }

/* a picture stretched over a page rect (the saved picture: 960 x 540 of a window of any shape) */
static void wp_px_fill(ov_canvas *c, const uint8_t *px, int W, int H, float x, float y, float w, float h) {
    const float k = g_v2_k;
    int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), pw = (int)(w * k + .5f), ph = (int)(h * k + .5f);
    for (int yy = 0; yy < ph; yy++) {
        int cy = Y0 + yy, sy = (int)((yy + .5f) * H / ph);
        if (cy < 0 || cy >= c->h) continue;
        for (int xx = 0; xx < pw; xx++) {
            int cx = X0 + xx, sx = (int)((xx + .5f) * W / pw);
            if (cx >= 0 && cx < c->w && !ov_clipped(cx, cy)) memcpy(c->px + ((size_t)cy * c->w + cx) * 4, px + ((size_t)sy * W + sx) * 4, 4);
        }
    }
}
/* the saved picture in a box (page units), the window's shape: 1 if drawn */
static int v2_winprev_draw(ov_canvas *c, float bx, float by, float bw, float bh) {
    int pw, ph;
    const uint8_t *px = wp_pic(g_sel, &pw, &ph);
    const int W = g_pix_w, H = g_pix_h;
    if (!px) return 0;
    const float fr = 3, f = fminf((bw - 2 * fr) / W, (bh - 2 * fr) / H), x0 = bx + (bw - W * f) / 2, y0 = by + (bh - H * f) / 2;
    bp_rect(x0 - fr, y0 - fr, W * f + 2 * fr, H * f + 2 * fr, 0, V2_WHITE, V2_WHITE, 1);  /* the frame */
    wp_px_fill(c, px, pw, ph, x0, y0, W * f, H * f);
    return 1;
}
