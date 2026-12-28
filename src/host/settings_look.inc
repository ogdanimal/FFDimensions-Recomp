/* "How should your game look?" in the menu (part of settings_ui.c): one of the pages over it, g_pg PG_LOOK. The page itself: lookpage.c */
#include "lookpage.h"
#include "lookpic.h"
#include "menukit.h"

static int g_look_from, g_look_card;  /* where it was opened from; the card the hand comes back to from "Customize..." */
void settings_ui_look(int from) {
    if (!g_open) settings_ui_open();
    if (from != LOOK_FROM_LIST) { g_look_from = from; g_look_card = 0; }
    g_pg = PG_LOOK;
    g_pg_focus = from == LOOK_FROM_LIST ? LOOK_CUSTOM : look_now(&g_settings);
    if (g_pg_focus != LOOK_CUSTOM) g_look_card = g_pg_focus;
    rt_log("settings: page \"How should your game look?\" (from %d)\n", from);
}
static void look_end(void) {  /* back to where it was opened: the Pixel Mode page is still below, after an import the game is */
    g_pg = PG_NONE;
    if (g_look_from == LOOK_FROM_IMPORT) settings_ui_close();
}
static void look_press(int pb) {
    if (pb == PB_LEFT || pb == PB_RIGHT) { if (g_pg_focus < LOOK_CUSTOM) { const int to = g_pg_focus + (pb == PB_LEFT ? -1 : 1); if (to >= 0 && to < LOOK_CUSTOM) g_pg_focus = to; } }
    else if (pb == PB_DOWN) { if (g_pg_focus != LOOK_CUSTOM) g_look_card = g_pg_focus; g_pg_focus = LOOK_CUSTOM; }
    else if (pb == PB_UP) { if (g_pg_focus == LOOK_CUSTOM) g_pg_focus = g_look_card; }
    else if (pb == PB_A && g_pg_focus == LOOK_CUSTOM) settings_ui_customize();
    else if (pb == PB_A) {
        look_set(&g_settings, g_pg_focus);
        rt_log("settings: look %d\n", g_pg_focus);
        apply_settings();
        settings_save();
        look_end();
    } else if (pb == PB_B || pb == PB_START) look_end();
}
static int look_hit(float x, float y) {  /* a LOOK_*, LOOK_BUTTONS = "Back" or beside the window, -1 nothing */
    float px, py;
    return mk_point(x, y, &px, &py) && !mk_back_at(x, y) ? lookpage_at(px, py) : LOOK_BUTTONS;
}
static void look_pointer(float x, float y, int click) {
    const int b = look_hit(x, y);
    if (b == LOOK_BUTTONS) { if (click) look_end(); return; }  /* a tap beside the window: Back, as in the menu's own windows */
    if (b < 0) return;
    g_pg_focus = b;
    if (click) look_press(PB_A);
}
static void look_draw(int w, int h) {
    static const int btn[2] = {OVG_A, OVG_B};
    static const char *const label[2] = {"Select", "Back"};
    lookpage_t g = {g_pg_focus, v2t_on(), g_look_from == LOOK_FROM_IMPORT, look_pack(&g_settings)};
    bp_way_style = v2t_on() ? BP_WAY_TOUCH : g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style();
    const mk_page_t p = {.x = MK_WIN_X, .y = MK_WIN_Y, .w = MK_WIN_W, .h = g.hint ? MK_WIN_H : MK_WIN_H - 40, .draw = lookpage_draw, .user = &g, .back = g.touch, .nkey = g.touch ? 0 : 2, .btn = btn, .label = label, .style = g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()};
    mk_page(&p, w, h);
}
/* once, after the first pixel art: art that was imported while there was none, and never again in this data folder */
static int g_look_had = 1, g_look_due;
static void look_import(int begins, const pa_report_t *r) {
    if (begins) { g_look_had = pix2010_ready() || custom_any(); return; }
    if (!g_look_had && ((r->imode && r->imode_rc == 0) || (r->custom && r->custom_rc == 0 && r->cu.total))) g_look_due = 1;
    g_look_had = 1;
}
static int look_will(void) {  /* it comes after the import's last page (look_first) */
    char mk[1300];
    snprintf(mk, sizeof mk, "%s/.look-asked", datadir_root());
    return g_look_due && pinv_any_kind() && !SDL_GetPathInfo(mk, NULL);
}
static int look_first(void) {  /* 1 = it is open now */
    char mk[1300];
    if (!g_look_due) return 0;
    g_look_due = 0;
    if (!pinv_any_kind()) return 0;  /* a font or menu styles only: no look to choose */
    snprintf(mk, sizeof mk, "%s/.look-asked", datadir_root());
    if (SDL_GetPathInfo(mk, NULL)) return 0;
    SDL_IOStream *f = SDL_IOFromFile(mk, "wb");
    if (f) SDL_CloseIO(f);
    settings_ui_look(LOOK_FROM_IMPORT);
    return 1;
}
static void look_poll(void) {
    static int frames;
    if (frames < 60) {
        if (++frames < 60) return;
        if (getenv("FFD_FIRST_ART")) { unsetenv("FFD_FIRST_ART"); g_look_due = 1; }  /* the desktop's first start imported it before the game began (main_sdl.c) */
        char due[1300];  /* the first run's own look page was open and the app was closed on it (import.c first_run_look): .look-asked is still missing then */
        snprintf(due, sizeof due, "%s/.look-due", datadir_root());
        if (datadir_root()[0] && SDL_GetPathInfo(due, NULL)) g_look_due = 1;
    }
    static int test, at = -1;  /* TEST FFD_TEST_LOOK=from[:frame]: open it, LOOK_FROM_* */
    if (at < 0) { const char *t = test_getenv("FFD_TEST_LOOK"), *c = t ? strchr(t, ':') : NULL; at = t && *t ? c ? atoi(c + 1) : 60 : 0; }
    if (at > 0 && ++test + 59 == at) settings_ui_look(atoi(test_getenv("FFD_TEST_LOOK")));
    if (g_look_due && !g_open) look_first();  /* (also when the menu was closed over the import's last page) */
}
