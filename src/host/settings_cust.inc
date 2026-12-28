/* "Customize Pixel Mode" (owner 12-24; part of settings_ui.c): the list behind "Customize..." of "How should your game look?", one of the pages over the menu,
 * g_pg PG_CUST. g_pg_focus is its row; the row's value is changed as any row of the menu (change, on g_sel). The page itself: custpage.c */
#include "custpage.h"

static int g_cust_was;       /* the menu's row while the list was open */
static int cust_rows(int out[CUST_ROWS]) {  /* the kinds with pixel art (also while Pixel Mode is off, after "All HD") */
    int n = 0;
    for (int c = 1; c < PXC_COUNT && n < CUST_ROWS; c++) if (c != PXC_BATTLECHR && c != PXC_PORTRAIT && pinv_src_has(c)) out[n++] = c;  /* those two: in the one Characters row */
    return n;
}
static void cust_focus(int i) {
    int l[CUST_ROWS];
    const int n = cust_rows(l);
    if (n) { g_pg_focus = (i + n) % n; select_row(R_PXSRC0 + l[g_pg_focus] - 1); }
}
void settings_ui_customize(void) {
    int l[CUST_ROWS];
    if (!g_open || !cust_rows(l)) return;
    if (g_pg != PG_CUST) g_cust_was = g_sel;
    memset(g_held, 0, sizeof g_held);
    g_pg = PG_CUST;
    cust_focus(0);
    rt_log("settings: page \"Customize Pixel Mode\"\n");
}
/* The game's own pictures follow a value once the player pauses or leaves the list, not at every step: loading them takes several frames (RP5, 12-24).
 * The page's picture and the settings themselves change at once */
#define CUST_PAUSE_MS 600
static void cust_apply(void) {
    if (!g_cust_at) return;
    g_cust_at = 0;
    settings_apply_enhancements();
    g_v2_redraw = 1;  /* the game draws once, now that its pictures follow the choice (settings_ui_take_redraw; v0.9.1 asked at the change, 600 ms too early) */
    rt_log("settings: customize page, the game shows the choice\n");
}
static void cust_keep(void) {  /* leaving: the game shows the last choice, and Art pack what the kinds make now */
    if (g_pg != PG_CUST) return;
    cust_apply();
    g_settings.pix_preset = settings_pix_preset_of(&g_settings);
}
static void cust_back(void) {
    cust_keep();
    memset(g_held, 0, sizeof g_held);
    select_row(g_cust_was);
    settings_ui_look(LOOK_FROM_LIST);
}
static void cust_change(int d) {
    g_settings.pixel_mode = 1;  /* (a mix is what the player sees) */
    g_apply_defer = 1;
    change(d);
    g_apply_defer = 0; g_apply_pending = 0;
    g_cust_at = SDL_GetTicks();
    if (!g_cust_at) g_cust_at = 1;  /* (0 = none) */
}
/* the app goes to the background, where the system may end it, or another window is used: what was changed in the open menu is in the file (M 12-26: closing the
 * menu wrote it before, and nothing else did). Nothing changed: nothing is written */
void settings_ui_flush(void) {
    if ((!g_open && !g_cust_at) || dd_state() == DM_RUNNING || !settings_changed()) return;  /* (the data folder is being moved: the old one's file stays as it is) */
    moved_path();
    if (settings_save() == 0) rt_log("settings: saved with the menu open\n");
}
static void cust_press(int pb) {
    if (pb == PB_UP || pb == PB_DOWN) cust_focus(g_pg_focus + (pb == PB_UP ? -1 : 1));
    else if (pb == PB_LEFT || pb == PB_RIGHT || pb == PB_A) cust_change(pb == PB_LEFT ? -1 : 1);
    else if (pb == PB_B || pb == PB_START) cust_back();
}
/* "Pixel Mix*" and the foot line "* Art by Jorsall1 and ogdanimal" (owner 12-25): whose art the mix shows for THIS kind of picture: the makers
 * (Set.txt) of the sets the mix takes at least MIX_SHARE of the kind's pictures from, the largest share first, each name once. Counted from the
 * player's own pack (pls_read), so another pack says what is true for it. "" = nobody to name: no star and no line */
#define MIX_SHARE 5  /* a fifth: a few stray pictures from a set do not bring its maker's name */
static const char *mix_credit(int c) {
    static char t[PXC_COUNT][200];
    static int gen[PXC_COUNT];
    const artset_t *s;
    char who[6][48];
    int n, k = 0, by[ARTSETS_MAX] = {0}, total = 0;
    pinv();  /* (pls_read: g_pls.mixby) */
    if (mix_digits(c)) return "";  /* the 2010 game's */
    if (gen[c] == custom_art_gen() + 1) return t[c];
    gen[c] = custom_art_gen() + 1;
    t[c][0] = 0;
    n = artset_mixed() ? artsets(&s) : 0;
    /* (g_pls.id is artsets' list, in its order. Characters: the field pictures count; the menu's portraits come from the default set in every pack
     * so far and look like the i-mode ones: the owner names the characters' artist, 12-25) */
    for (int i = 0; i < n && i < g_pls.n; i++) { by[i] = g_pls.mixby[i][c]; total += by[i]; }
    for (;;) {  /* the largest share first */
        int best = -1;
        for (int i = 0; i < n && i < g_pls.n; i++) if (by[i] > 0 && by[i] * MIX_SHARE >= total && (best < 0 || by[i] > by[best])) best = i;
        if (best < 0) break;
        by[best] = 0;
        for (const char *m = s[best].maker; *m && k < 6; ) {  /* a maker field may hold several names: "Jorsall1 and ogdanimal" */
            const char *e = strstr(m, " and "), *e2 = strchr(m, ',');
            if (e2 && (!e || e2 < e)) e = e2;
            const size_t len = e ? (size_t)(e - m) : strlen(m);
            char one[48];
            snprintf(one, sizeof one, "%.*s", (int)len, m);
            while (one[0] == ' ') memmove(one, one + 1, strlen(one));
            while (one[0] && one[strlen(one) - 1] == ' ') one[strlen(one) - 1] = 0;
            int dup = !one[0];
            for (int j = 0; j < k; j++) dup |= !strcmp(who[j], one);
            if (!dup) snprintf(who[k++], sizeof who[0], "%s", one);
            m += len;
            if (*m == ',') m++; else if (!strncmp(m, " and ", 5)) m += 5;
        }
    }
    for (int j = 0, o = 0; j < k && o < (int)sizeof t[c]; j++)
        o += snprintf(t[c] + o, sizeof t[c] - (size_t)o, "%s%s", j == 0 ? "* Art by " : j == k - 1 ? " and " : ", ", who[j]);
    return t[c];
}
static void cust_fill(custpage_t *g, int focus) {  /* the list as it is now: rows, values, the chosen row's words and picture */
    static const int k_kind[PXC_COUNT] = {[PXC_TILES] = LP_TOWN, [PXC_FIELDCHR] = LP_PEOPLE, [PXC_MON] = LP_MONSTERS, [PXC_BTLBG] = LP_BATTLE, [PXC_EFFECT] = LP_MAGIC,
                                          [PXC_CARDS] = LP_TITLES, [PXC_ICONS] = LP_ICONS, [PXC_DIGITS] = LP_NUMBERS};
    int l[CUST_ROWS];
    memset(g, 0, sizeof *g);
    g->n = cust_rows(l);
    g->focus = focus;
    for (int i = 0; i < g->n; i++) {
        g->row[i].name = k_pxcat_names[l[i]];
        const char *credit = !strcmp(src_now(l[i]), PXSET_MIXED) ? mix_credit(l[i]) : "";  /* only the shown word gets the star: the saved value stays */
        snprintf(g->row[i].value, sizeof g->row[i].value, "%s%s", !strcmp(src_now(l[i]), PXSET_IMODE) ? "Original i-mode" : src_name(src_now(l[i])), credit[0] ? "*" : "");
        if (credit[0]) { g->stars = 1; if (i == focus) g->credit = credit; }
    }
    const int c = g->n ? l[g->focus < g->n ? g->focus : 0] : PXC_TILES;
    g->text = src_help(c);
    g->kind = k_kind[c];
    g->src = g_settings.pix_src[c];
    g->id = settings_art_set(&g_settings, c);
}
static void cust_page(custpage_t *g) { cust_fill(g, g_pg_focus); g->touch = v2t_on(); }
/* The same list for a page outside the menu: the first run's "Customize" (firstrun.c fr_cust), before any game runs. The rows, their words and the
 * rule that changes a value are the menu's own (cust_rows, src_step): nothing of them exists twice. Only g_settings changes: no game, no file */
static void rows_log(void) {  /* TEST FFD_TEST_ROWS=1: the choices on offer, a line a row, at the first run's page (tools/smoke/cust-rows.sh) */
    static int done;
    if (done || !test_getenv("FFD_TEST_ROWS")) return;
    done = 1;
    for (int c = 0; c < PXC_COUNT; c++) {
        const char *v[ARTSETS_MAX + 3];
        char t[600] = "";
        if (c == PXC_BATTLECHR || c == PXC_PORTRAIT) continue;
        const int n = c ? src_list(c, v) : art_list(v);
        for (int i = 0; i < n; i++) snprintf(t + strlen(t), sizeof t - strlen(t), " %s", v[i]);
        rt_log("rows: %s:%s\n", !c ? "pack" : c == PXC_FIELDCHR ? "characters" : k_pxcat_tags[c], t);
    }
}
int custpage_fill(custpage_t *g, int focus) {
    settings_pix_kinds(pinv_kind_counts);  /* (settings_ui_init does it at the game's start: look_now asks which kinds have pictures) */
    rows_log();
    cust_fill(g, focus);
    return g->n;
}
void custpage_step(int row, int d) {
    int l[CUST_ROWS];
    if (row < 0 || row >= cust_rows(l)) return;
    g_settings.pixel_mode = 1;  /* (a mix is what the player sees: cust_change) */
    src_step(l[row], d);
    g_settings.pix_preset = settings_pix_preset_of(&g_settings);
}
static int cust_hit(float x, float y) {
    custpage_t g;
    float px, py;
    cust_page(&g);
    return mk_back_at(x, y) || !mk_point(x, y, &px, &py) ? CUST_BACK : custpage_at(&g, px, py);  /* (a tap beside the window: Back, as on the look screen) */
}
static void cust_pointer(float x, float y, int click) {
    const int b = cust_hit(x, y);
    if (b == CUST_BACK) { if (click) cust_back(); return; }
    if (b < 0) return;
    if (b / 4 != g_pg_focus) cust_focus(b / 4);
    if (click && b % 4) cust_change(b % 4 == CUST_LEFT ? -1 : 1);
}
static void cust_draw(int w, int h) {
    static const int btn[2] = {OVG_DPAD_LR, OVG_B};
    static const char *const label[2] = {"Change", "Back"};
    custpage_t g;
    if (g_cust_at && SDL_GetTicks() >= g_cust_at + CUST_PAUSE_MS) { cust_apply(); settings_save(); }
    cust_page(&g);
    const mk_page_t p = {.back = g.touch, .draw = custpage_draw, .user = &g, .nkey = g.touch ? 0 : 2, .btn = btn, .label = label, .style = g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()};
    mk_page(&p, w, h);
}
