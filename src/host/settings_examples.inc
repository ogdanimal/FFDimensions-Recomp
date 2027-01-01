/* Settings > Interface: the examples of the Talks, Portraits and Mini map rows (owner 12-27). Pictures of the game (lookpic.c: the player's own files, as the game
 * shows its art now) with the game's windows drawn over them; the faces are the player's art pack's (runtime/portraits.c), a plain head without one.
 * The line in the message window is made up. The battle and dialog window rows have the game's own saved pictures (settings_winprev.inc). */
static int ex_row(int r) { return r == R_MFACES || ex_talk_row(r) || r == R_MMPLACE || r == R_MMSIZE || r == R_MMAREA || r == R_BSTSHOW; }
static const struct { const char *name; int id, lv, hp, mp; } k_ex_hero[3] = {{"Sol", 0, 3, 71, 21}, {"Diana", 6, 1, 38, 25}, {"Glaive", 7, 3, 81, 16}};

/* the pictures the last drawing asked for: they are made between two frames, and the page is drawn again when one is ready */
static struct { int kind, w, h; } g_ex_ask[8];
static int g_ex_n, g_ex_sel = -1;  /* for the row g_ex_sel: another row asks anew */
static lookpic_t ex_pic(int kind, int w, int h) {
    int i = 0;
    if (g_ex_sel != g_sel || g_ex_n == 8) { g_ex_n = 0; g_ex_sel = g_sel; }
    while (i < g_ex_n && (g_ex_ask[i].kind != kind || g_ex_ask[i].w != w || g_ex_ask[i].h != h)) i++;
    if (i == g_ex_n) { g_ex_ask[i].kind = kind; g_ex_ask[i].w = w; g_ex_ask[i].h = h; g_ex_n++; }
    return lookpic_get(kind, 0, "", w, h);
}
static unsigned ex_tick(int shown) {  /* every frame of the menu; another number = draw the page again */
    unsigned sum = 1;
    if (shown && g_sel == R_BSTSHOW) return 1 + bst_change();  /* (the names are there as soon as the book is read) */
    if (!shown || !ex_row(g_sel) || g_ex_sel != g_sel) return 0;
    int wait = 0;
    for (int i = 0; i < g_ex_n; i++) wait |= lookpic_get(g_ex_ask[i].kind, 0, "", g_ex_ask[i].w, g_ex_ask[i].h).wait;
    if (wait) lookpic_step();
    for (int i = 0; i < g_ex_n; i++) sum = sum * 31 + lookpic_get(g_ex_ask[i].kind, 0, "", g_ex_ask[i].w, g_ex_ask[i].h).gen;
    return sum;
}

static uint8_t *g_ex_face[3];
static int g_ex_face_gen = -1;  /* custom_art_gen of the faces read */
static void ex_faces_free(void) {
    for (int i = 0; i < 3; i++) { if (g_ex_face[i]) stbi_image_free(g_ex_face[i]); g_ex_face[i] = NULL; }
    g_ex_face_gen = -1;
}
static uint64_t g_ex_type_t;  /* when its first letter came, 0 = not begun */
static void ex_free(void) { ex_faces_free(); g_ex_n = 0; g_ex_sel = -1; g_ex_type = -1; g_ex_type_t = 0; }  /* the menu closes */
static uint8_t *g_ex_soft;  /* the speaker's face with soft edges (softface.h) as the example last had it */
static soft_face_t g_ex_soft_s;
static int g_ex_soft_gen = -1;
static const uint8_t *ex_face(int i);
static const uint8_t *ex_face_soft(int i, const soft_face_t *s) {
    const uint8_t *const px = ex_face(i);
    if (!px || (g_ex_soft && g_ex_soft_gen == g_ex_face_gen && !memcmp(&g_ex_soft_s, s, sizeof *s))) return px ? g_ex_soft : NULL;
    if (!g_ex_soft) g_ex_soft = malloc(160 * 160 * 4);
    if (!g_ex_soft) return px;
    memcpy(g_ex_soft, px, 160 * 160 * 4);
    soft_face(g_ex_soft, 160, s);
    g_ex_soft_s = *s;
    g_ex_soft_gen = g_ex_face_gen;
    return g_ex_soft;
}
static const uint8_t *ex_face(int i) {
    if (g_ex_face_gen != custom_art_gen()) { ex_faces_free(); g_ex_face_gen = custom_art_gen(); for (int k = 0; k < 3; k++) g_ex_face[k] = portraits_member_any(k_ex_hero[k].id); }
    return g_ex_face[i];
}
/* the HD head for the menus, smooth at n x n window pixels, as the page has it; NULL: the pack has none */
static uint8_t *g_ex_hd[3];
static int g_ex_hd_n[3], g_ex_hd_gen = -1;
static const uint8_t *ex_hd(int i, int n) {
    int m = 0;
    const uint8_t *const px = portraits_head_px(k_ex_hero[i].id, &m);
    if (!px || n < 1) return NULL;
    if (g_ex_hd_gen != custom_art_gen()) { memset(g_ex_hd_n, 0, sizeof g_ex_hd_n); g_ex_hd_gen = custom_art_gen(); }
    if (g_ex_hd_n[i] != n) {
        free(g_ex_hd[i]);
        g_ex_hd[i] = malloc((size_t)n * (size_t)n * 4);
        g_ex_hd_n[i] = g_ex_hd[i] ? n : 0;
        if (g_ex_hd[i]) portraits_head_cut(px, m, n, 0, g_ex_hd[i]);
    }
    return g_ex_hd[i];
}
/* RGBA over what is there, stretched to a page rect: each pixel the part of the picture below it, averaged */
typedef struct { ov_canvas *c; const uint8_t *px; int W, H, X0, Y0, pw, ph; float alpha; } ex_blit_t;
static void ex_blit_rows(void *user, int from, int to) {  /* (par_rows) */
    const ex_blit_t *const b = user;
    ov_canvas *const c = b->c;
    const uint8_t *const px = b->px;
    const int W = b->W, H = b->H, X0 = b->X0, Y0 = b->Y0, pw = b->pw, ph = b->ph;
    const float alpha = b->alpha;
    for (int yy = from; yy < to; yy++) for (int xx = 0; xx < pw; xx++) {
        const int cx = X0 + xx, cy = Y0 + yy;
        if (cx < 0 || cy < 0 || cx >= c->w || cy >= c->h || ov_clipped(cx, cy)) continue;
        int u0 = xx * W / pw, u1 = (xx + 1) * W / pw, v0 = yy * H / ph, v1 = (yy + 1) * H / ph;
        if (u1 <= u0) u1 = u0 + 1;
        if (v1 <= v0) v1 = v0 + 1;
        unsigned sum[3] = {0}, a = 0, n = 0;
        for (int v = v0; v < v1; v++) for (int u = u0; u < u1; u++) {
            const uint8_t *q = px + ((size_t)v * (size_t)W + (size_t)u) * 4;
            for (int i = 0; i < 3; i++) sum[i] += q[i] * (unsigned)q[3];
            a += q[3]; n++;
        }
        if (!a) continue;
        uint8_t *d = c->px + ((size_t)cy * (size_t)c->w + (size_t)cx) * 4;
        const float t = (float)a / (float)n / 255 * alpha;
        for (int i = 0; i < 3; i++) d[i] = (uint8_t)((float)sum[i] / (float)a * t + (float)d[i] * (1 - t) + .5f);
        d[3] = 255;
    }
}
static void ex_blit(ov_canvas *c, const uint8_t *px, int W, int H, float x, float y, float w, float h, float alpha) {
    const float k = g_v2_k;
    const int X0 = (int)(g_v2_ox + x * k + .5f), Y0 = (int)(g_v2_oy + y * k + .5f), pw = (int)(w * k + .5f), ph = (int)(h * k + .5f);
    if (!px || pw < 1 || ph < 1) return;
    ex_blit_t b = {c, px, W, H, X0, Y0, pw, ph, alpha};
    par_rows(ph, 16, ex_blit_rows, &b);
}
static void ex_head(float x, float y, float s) {  /* no art pack: a plain head and shoulders in a square of s */
    const uint32_t col = V2C(126, 146, 214);
    bp_rect(x + .30f * s, y + .12f * s, .40f * s, .44f * s, .20f * s, col, col, 1);
    bp_rect(x + .14f * s, y + .62f * s, .72f * s, .38f * s, .17f * s, col, col, 1);
    bp_rect(x + .14f * s, y + .82f * s, .72f * s, .18f * s, 0, col, col, 1);
}
static void ex_frame(float x, float y, float w, float h) { bp_rect(x - 3, y - 3, w + 6, h + 6, 0, V2_WHITE, V2_WHITE, 1); }
static void ex_window(ov_canvas *c, float x, float y, float w, float h, float scale) {  /* the player's window style and colour, its frame as thin as the picture is small */
    if (!v2_style_now()) {  /* the game's own HD window: a thin light line around the colour's two shades */
        const float e = fmaxf(2 * scale, 1.5f);
        const uint32_t top = V2C(v2_scale(58, 0), v2_scale(82, 1), v2_scale(204, 2)), low = V2C(v2_scale(14, 0), v2_scale(20, 1), v2_scale(58, 2)), edge = V2C(214, 226, 244);
        bp_rect(x, y, w, h, 0, edge, edge, 1);
        bp_rect(x + e, y + e, w - 2 * e, h - 2 * e, 0, top, low, 1);
        return;
    }
    const float m = g_v2_art_m;
    g_v2_art_m = scale;
    v2_window(c, x, y, w, h);
    g_v2_art_m = m;
}
/* the game's picture behind an example, filling x, y, w, h (page units) */
static void ex_scene(ov_canvas *c, int kind, float x, float y, float w, float h) {
    const lookpic_t p = ex_pic(kind, (int)(w * g_v2_k + .5f), (int)(h * g_v2_k + .5f));
    bp_rect(x, y, w, h, 0, V2C(22, 32, 96), V2C(22, 32, 96), 1);
    if (p.px) ex_blit(c, p.px, p.w, p.h, x, y, w, h, 1);
}

/* a message in the first town with the rows of "Talks" (runtime/talkbox.h, the game's own numbers); f: page units per window pixel */
static const char *const k_ex_say[2] = {"Let us rest at the inn first.", "We can go on in the morning!"};
static void ex_talk(ov_canvas *c, float px, float py, float f, int part) {  /* part: 0 all of it, 1 without the lines, 2 only the lines, as far as they are typed */
    const settings_t *const S = &g_settings;
    const int W = g_pix_w, H = g_pix_h, cui = ctrlui_active(), about = g_sel == R_DFACES || g_sel == R_TPLACE;
    /* without an art pack: a plain head where the row is about the faces (the note below says so), else none, as in the game */
    const int face = portraits_dir() ? S->dialog_portraits : !about ? 0 : S->dialog_portraits ? S->dialog_portraits : TALK_FACE_SMALL;
    const talk_set_t set = {S->talk_inside, face, S->talk_outside, S->talk_height};
    const talk_box_t b = talk_box(&set, 1, 1, cui);
    const wp_lay L = wp_layout(S, 0, W, H, cui);
    if (part != 2) ex_scene(c, LP_TALK, px, py, W * f, H * f);
    for (int i = 0; i < L.n; i++) {
        if (L.kind[i] != WPK_MSG) continue;
        const int narrow = L.r[i][2] == 480;
        const float room = talk_room(narrow, ws_pixel_k_for(settings_scaling(S) == SC_PIXEL, W, H), L.ox + L.r[i][0] * L.s - (float)g_ws_side_inset, L.s);
        const talk_face_t t = talk_face(face, set.outside, room, narrow, 1, cui);
        const float u = L.s * f, x = px + (L.ox + L.r[i][0] * L.s) * f, w = L.r[i][2] * u, y0 = py + (L.oy + (L.r[i][1] - TALK_TOP) * L.s) * f, z = 16 * u, tx = x + (float)t.text * u;
#define EX_Y(v) (y0 + (float)(v) * u)
#define EX_LINE(v) (EX_Y(v) - 2.3f * u)  /* the game's letters have their middle 9.7 under the y it is given */
        g_ex_lines[0] = tx - 2 * u; g_ex_lines[1] = EX_Y(b.line) - 6 * u; g_ex_lines[2] = x + w - tx; g_ex_lines[3] = EX_Y(TALK_BOTTOM) - g_ex_lines[1];
        if (part == 2) goto lines;
        if (!b.inside) {
            ex_window(c, x + (float)t.name_box * u, EX_Y(b.top - 28), 150 * u, 29 * u, .5f * u);
            bp_text_box(x + (float)t.name_box * u, EX_Y(b.top - 28), 150 * u, 30 * u, "Diana", z, V2_WHITE);
        }
        ex_window(c, x + (float)t.shift * u, EX_Y(b.top), w - (float)t.shift * u, (float)b.h * u, .5f * u);
        if (t.size) {
            soft_face_t s;
            const int soft = talk_soft(&s, &t, &b, 1, 4);
            if (soft) ctrlui_window_fill(1, b.h, s.fill, SOFT_ROWS);
            const uint8_t *px1 = !portraits_dir() ? NULL : soft ? ex_face_soft(1, &s) : ex_face(1);
            if (px1) ex_blit(c, px1, 160, 160, x + (float)t.x * u, EX_Y(t.y), (float)t.size * u, (float)t.size * u, 1);
            else ex_head(x + (float)t.x * u, EX_Y(t.y), (float)t.size * u);
        }
        if (b.inside) bp_text_line(tx, EX_LINE(b.name_y), 24 * u, "Diana", z, V2C(165, 205, 250));
        if (part == 1) continue;
    lines:;
        int left = part == 2 ? g_ex_type : 1 << 20;
        for (int j = 0; j < 2; j++) {
            char cut[64];
            const char *const s = tt_cut(k_ex_say[j], left > 0 ? left : 0, cut, sizeof cut) ? cut : k_ex_say[j];
            if (*s) bp_text_line(tx, EX_LINE(b.line + j * b.step), 24 * u, s, z, V2_WHITE);
            left -= tt_letters(k_ex_say[j]);
        }
        if (left >= 0) for (int j = 0; j < 6; j++) bp_rect(x + w - (22 - j) * u, EX_Y(TALK_BOTTOM - 16 + j), (12 - 2 * j) * u, u + .5f, 0, V2_WHITE, V2_WHITE, 1);  /* the arrow: it goes on */
#undef EX_LINE
#undef EX_Y
    }
}
/* three rows of the game's main menu, with its own numbers (runtime/portraits.h: pixels at 1280 x 720) */
static void ex_menu(ov_canvas *c, float x, float y, float w, float h) {
    static const float ROW = 124, SHIFT = 30;
    const int faces = g_settings.menu_portraits;  /* the three choices, each as the menu would draw it */
    const float u = w / 715, top = y + (h - 3 * ROW * u) / 2;
    /* a pixel font has whole sizes only: where three lines are too tall for a row, the name and the HP are enough */
    const int lines = bp_text_width("Glaive", 30 * u) > 100 * u ? 2 : 3;
    ex_window(c, x, y, w, h, 1);
    for (int i = 0; i < 3; i++) {
        const float ry = top + (float)i * ROW * u, name = 30 * u, lab = 26 * u;
        const float line[3] = {ry + (lines == 3 ? 12 : 22) * u, ry + (lines == 3 ? 46 : 68) * u, ry + 80 * u}, X = x + (SHIFT - 20) * u, lv = (lines == 3 ? 500 : 480) * u;
        char t[16];
        const uint8_t *const small = faces == PT_PIXEL ? portraits_small_px(k_ex_hero[i].id) : NULL;
        const uint8_t *hd;
        const int n = (int)(120 * u * g_v2_k + .5f);
        if (small) {  /* a whole multiple, on whole pixels, as on the page (portraits_small_size) */
            const float s = (float)portraits_small_size(120 * u * g_v2_k) / g_v2_k;
            ex_blit(c, small, PT_SMALL, PT_SMALL, x + 164 * u - s / 2, ry + (ROW * u - s) / 2, s, s, 1);
        } else if (faces && (hd = ex_hd(i, n))) {
            const float s = (float)n / g_v2_k;
            ex_blit(c, hd, n, n, x + 164 * u - s / 2, ry + (ROW * u - s) / 2, s, s, 1);
        } else if (faces) {
            const uint8_t *face = ex_face(i);
            const float s = 118 * u, fx = x + (45 + SHIFT) * u, fy = ry + (ROW - 118) / 2 * u;
            if (face) ex_blit(c, face, 160, 160, fx, fy, s, s, 1); else ex_head(fx, fy, s);
        } else {
            const float s = 93.75f * u;  /* the figure's cell: 50 units */
            const int d = (int)(s * g_v2_k + .5f);
            const lookpic_t p = ex_pic(LP_HERO + i, d, d);
            if (p.px) ex_blit(c, p.px, p.w, p.h, x + (104 + SHIFT) * u - s / 2, ry + (ROW * u - s) / 2, s, s, 1);
            if (i) bp_rect(x + 42 * u, ry - u, w - 84 * u, 2 * u, 0, V2C(110, 132, 215), V2C(110, 132, 215), 1);  /* the real menu's line, there only without faces */
        }
        bp_text_line(X + 318 * u, line[0], 34 * u, k_ex_hero[i].name, name, V2_WHITE);
        bp_text_line(X + lv, line[0], 34 * u, "LV", lab, V2_GROUP);
        snprintf(t, sizeof t, "%d", k_ex_hero[i].lv);
        bp_text_vc(X + 572 * u, line[0], 34 * u, t, name, V2_WHITE, 2);
        for (int k = 0; k < lines - 1; k++) {
            snprintf(t, sizeof t, "%d", k ? k_ex_hero[i].mp : k_ex_hero[i].hp);
            bp_text_line(X + 318 * u, line[1 + k], 34 * u, k ? "MP" : "HP", lab, V2_GROUP);
            bp_text_vc(X + 440 * u, line[1 + k], 34 * u, t, name, V2_WHITE, 2);
            bp_text_vc(X + 456 * u, line[1 + k], 34 * u, "/", name, V2_WHITE, 1);
            bp_text_vc(X + 572 * u, line[1 + k], 34 * u, t, name, V2_WHITE, 2);
        }
    }
}
/* four lines of the bestiary's list as its page draws them, with what is known about each: made up, not from the player's own list */
static void ex_beasts(ov_canvas *c, float x, float y, float w, float h) {
    static const char *const what[4] = {"beaten", "met", "in your story", "not met yet"};
    static const uint8_t white[BST_SHOWS] = {1, 3, 7, 3};
    const uint32_t gray = V2C(144, 154, 176);
    const int show = bst_show();
    const float row = h / 5, u = w / 715, z = 34 * u;
    ex_window(c, x, y, w, h, 1);
    float fit = z;  /* one size for all the names, beside the longest word at the right */
    for (int i = 0; i < 4; i++) fit = fminf(fit, fp_fit(bst_example(i) ? bst_example(i) : "???", z, w - 160 * u - bp_text_width(what[2], 26 * u)));
    for (int i = 0; i < 4; i++) {
        const int own = white[show] >> i & 1, seen = own || show == BST_SHOW_ALL;
        const float ry = y + row * ((float)i + .5f);
        char t[8];
        snprintf(t, sizeof t, "%d", i + 1);
        bp_text_vc(x + 70 * u, ry, row, t, z, own ? V2_SOFT : gray, 2);
        const char *s = seen ? bst_example(i) : "???";
        bp_text_line(x + 100 * u, ry, row, s, fit, own ? V2_WHITE : gray);
        bp_text_vc(x + w - 40 * u, ry, row, what[i], 26 * u, V2_GROUP, 2);
    }
}
static int ex_draw(ov_canvas *c, float bx, float by, float bw, float bh) {
    const int W = g_pix_w, H = g_pix_h;
    if (g_sel == R_BSTSHOW) {
        const float w = fminf(bw - 6, (bh - 6) * 16 / 9), h = w * 9 / 16;
        ex_beasts(c, bx + (bw - w) / 2, by + (bh - h) / 2, w, h);
        return 1;
    }
    if (g_sel != R_MFACES && !ex_talk_row(g_sel)) return 0;
    if (W <= 0 || H <= 0) return 1;
    const float fr = 3;
    if (g_sel == R_MFACES) {
        const float w = fminf(bw - 2 * fr, (bh - 2 * fr) * 16 / 9), h = w * 9 / 16, x = bx + (bw - w) / 2, y = by + (bh - h) / 2;
        bp_rect(x, y, w, h, 0, V2C(6, 8, 24), V2C(6, 8, 24), 1);
        ex_menu(c, x, y, w, h);
        return 1;
    }
    const float f = fminf((bw - 2 * fr) / W, (bh - 2 * fr) / H), x = bx + (bw - W * f) / 2, y = by + (bh - H * f) / 2;
    ex_frame(x, y, W * f, H * f);
    ex_talk(c, x, y, f, g_ex_type >= 0);
    return 1;
}
/* the example of "Text" (Settings > Interface > Dialog windows): it types at the chosen speed, waits a moment, and again. Whole and still with Instant, under a
 * window over the page, in the large picture, and in tests (their clock is not the real one) */
static int ex_type_tick(int shown) {
    static int speed;
    const int rate = tt_rate(g_settings.message_text), all = tt_letters(k_ex_say[0]) + tt_letters(k_ex_say[1]);
    if (!shown || g_sel != R_MTEXT || !rate || g_v2_pop || g_v2_cf || g_v2_more || g_v2_big || g_pix_w <= 0 || v2_glides() != 1) { g_ex_type_t = 0; return g_ex_type = -1; }
    const uint64_t now = SDL_GetTicksNS();
    if (!g_ex_type_t || speed != g_settings.message_text) { g_ex_type_t = now; speed = g_settings.message_text; }
    const double s = (double)(now - g_ex_type_t) / 1e9;
    if (s * rate > all + 1.6 * rate) g_ex_type_t = now;
    return g_ex_type = s * rate < all ? (int)(s * rate) : all;
}
static void ex_type_draw(ov_canvas *c, float bx, float by, float bw, float bh) {
    if (g_ex_type < 0) return;
    const float fr = 3, f = fminf((bw - 2 * fr) / g_pix_w, (bh - 2 * fr) / g_pix_h);  /* (as ex_draw) */
    ex_talk(c, bx + (bw - g_pix_w * f) / 2, by + (bh - g_pix_h * f) / 2, f, 2);
}
