/* "New default buttons" (owner 12-28): a page over the game for whoever comes from a version before 0.9.4, once: after a save is loaded, as soon as the party can
 * walk, and only when the player's last press was a key or a real gamepad's button. remap.c says who that is (remap_news, kept in settings.ini). Part of
 * settings_ui.c; like the map page, the menu below it is never seen: Continue goes back to the game, Remap buttons opens that page, and its Back goes back too */
#include "../runtime/anyjob.h"  /* rt_field_idle */
#include "../runtime/mapseen.h"

enum { BTNS_CONTINUE, BTNS_REMAP, BTNS_WAIT = 30, BTNS_DEAF_MS = 400 };  /* frames the party must stand free; a press meant for the game does not close the page */
static uint64_t g_btns_since;
static int sign_of(int glyph, int style) {  /* the sprint may be only on the button that sprints everywhere (keyboard: Shift). -1: on no button of this device */
    if (style == CTRLUI_KEYBOARD) return remap_glyph_key(glyph) ? glyph : glyph == OVG_P_SPRINT && remap_glyph_key(OVG_ZL) ? OVG_ZL : -1;
    return remap_glyph_pad(glyph) >= 0 ? glyph : glyph == OVG_P_SPRINT && (remap_pad[RM_RUN] >= 0 || remap_pad2[RM_RUN] >= 0) ? OVG_ZL : -1;
}
static void btns_page(int log) {  /* the signs of what the player uses now, their own buttons, no row for what is on none */
    static const struct { const char *where; int glyph; const char *after, *what; } k[] = {
        {"Walking", OVG_P_MAP, NULL, "Map (towns and dungeons)"}, {"Walking", OVG_P_SPRINT, "(hold)", "Sprint"}, {"Battle", OVG_P_AUTO, NULL, "Auto on / off"}, {"Battle", OVG_P_NEXT, NULL, "Next hero"}};
    const char *was = "";
    memset(&g_pgp, 0, sizeof g_pgp);
    g_pgp.title = "New default buttons";
    g_pgp.style = g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style();
    bp_line(&g_pgp, BP_BODY, "The buttons now work like in the", NULL);
    bp_line(&g_pgp, BP_BODY, "Final Fantasy Pixel Remasters.", NULL);
    for (size_t i = 0; i < SDL_arraysize(k); i++) {
        const int g = sign_of(k[i].glyph, g_pgp.style), o = g < 0 ? -1 : remap_glyph_pad(g);
        const char *const key = g < 0 ? NULL : remap_glyph_key(g);
        if (log) rt_log("settings: new buttons: %s, %s: %s %d\n", k[i].where, k[i].what, g < 0 ? "no button" : g_pgp.style == CTRLUI_KEYBOARD ? key : "sign", g_pgp.style == CTRLUI_KEYBOARD ? 0 : o);
        if (g < 0) continue;
        bp_key(&g_pgp, strcmp(was, k[i].where) ? k[i].where : "", g, k[i].after, k[i].what);
        was = k[i].where;
    }
    bp_line(&g_pgp, BP_BODY, "Did you change your buttons before? They stay as they are.", NULL);
    g_pgp.btn[BTNS_CONTINUE] = g_pgp.esc = "Continue"; g_pgp.btn[BTNS_REMAP] = "Remap buttons"; g_pgp.nbtn = 2;
}
static void btns_fill(void) { btns_page(0); }  /* before each drawing: the player may take another device */
static void btns_press(int pb) {
    if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { g_pg_focus = !g_pg_focus; return; }
    if ((pb != PB_A && pb != PB_B && pb != PB_START) || SDL_GetTicks() - g_btns_since < BTNS_DEAF_MS) return;
    if (pb == PB_A && g_pg_focus == BTNS_REMAP) {
        g_pg = PG_NONE;
        g_page_only = 0;  /* (what is changed there is saved when it closes) */
        rm_open();
        rm_page(1);       /* walking and battle: the new ones */
        g_rm_only = 1;
        rt_log("settings: new buttons: Remap buttons\n");
        return;
    }
    settings_ui_close();
}
static void btns_poll(void) {
    static int stood;
    if (!remap_news || g_open) return;
#ifdef __ANDROID__
    const int touch = ctrlui_by_pointer() || SDL_GetBooleanProperty(SDL_GetGlobalProperties(), "ffd.touch_pad", false);  /* (the on-screen gamepad is touch) */
#else
    const int touch = ctrlui_by_pointer();
#endif
    if (touch || !mapseen_loads() || padui_scene() != 3 || !rt_field_idle() || rt_field_shown() != 1) { stood = 0; return; }
    if (++stood < BTNS_WAIT) return;
    remap_news = 0;
    settings_save();  /* shown: whatever happens now, it does not come again */
    padui_release_all();  /* (a direction held on: as map_poll) */
    g_ui_inputs++;
    open_begin();
    g_page_only = ONLY_BTNS;
    v2_rest();
    g_pg = PG_BTNS;
    g_pg_keys = ctrlui_glyph_style() == CTRLUI_KEYBOARD;
    g_pg_focus = BTNS_CONTINUE;
    g_pg_x = g_pg_y = -1;
    g_btns_since = SDL_GetTicks();
    rt_log("settings: page \"New default buttons\"\n");
    btns_page(1);
}
