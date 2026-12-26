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
static int g_cust_filed;  /* it is in the file already */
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
    g_cust_filed = 0;
}
/* the app goes to the background, where the system may end it: a choice of the last moment is in the file. (Called every frame while the game stands still
 * behind the menu: written once) */
void settings_ui_flush(void) { if (g_cust_at && !g_cust_filed) { g_cust_filed = 1; settings_save(); } }
static void cust_press(int pb) {
    if (pb == PB_UP || pb == PB_DOWN) cust_focus(g_pg_focus + (pb == PB_UP ? -1 : 1));
    else if (pb == PB_LEFT || pb == PB_RIGHT || pb == PB_A) cust_change(pb == PB_LEFT ? -1 : 1);
    else if (pb == PB_B || pb == PB_START) cust_back();
}
static void cust_page(custpage_t *g) {
    static const int k_kind[PXC_COUNT] = {[PXC_TILES] = LP_TOWN, [PXC_FIELDCHR] = LP_PEOPLE, [PXC_MON] = LP_MONSTERS, [PXC_BTLBG] = LP_BATTLE, [PXC_EFFECT] = LP_MAGIC,
                                          [PXC_CARDS] = LP_TITLES, [PXC_ICONS] = LP_ICONS, [PXC_DIGITS] = LP_NUMBERS};
    int l[CUST_ROWS];
    memset(g, 0, sizeof *g);
    g->n = cust_rows(l);
    g->focus = g_pg_focus;
    g->touch = v2t_on();
    for (int i = 0; i < g->n; i++) {
        g->row[i].name = k_pxcat_names[l[i]];
        snprintf(g->row[i].value, sizeof g->row[i].value, "%s", !strcmp(src_now(l[i]), PXSET_IMODE) ? "Original i-mode" : src_name(src_now(l[i])));
    }
    const int c = g->n ? l[g->focus < g->n ? g->focus : 0] : PXC_TILES;
    g->text = src_help(c);
    g->kind = k_kind[c];
    g->src = g_settings.pix_src[c];
    g->id = settings_art_set(&g_settings, c);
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
