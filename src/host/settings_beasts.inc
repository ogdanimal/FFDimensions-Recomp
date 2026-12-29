/* The bestiary (beastpage.h) as one of the pages over the menu: g_pg PG_BEASTS (part of settings_ui.c). The main menu's row asks for it; leaving the page goes back there */
static void beasts_closed(void) { if (g_pg == PG_BEASTS) { g_pg = PG_NONE; beastpage_close(); } }  /* settings_ui_close, by whatever way */
static void beasts_press(int pb) { if (beastpage_press(pb)) settings_ui_close(); }
static void beasts_touch(int action, float x, float y) {
#ifndef __ANDROID__
    if (action) g_pg_keys = 1;
#endif
    if (beastpage_touch(action, x, y)) settings_ui_close();
}
static void beasts_draw(int w, int h) { beastpage_draw(w, h, v2t_on(), g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()); }
static void beasts_poll(void) {
    static int ask;
    const char *t = test_getenv("FFD_TEST_BESTIARY");  /* TEST: once, as soon as the party can walk (without the menu) */
    int now = padui_take_beasts();
    if (t && !ask && !g_open && padui_scene() == 3 && rt_field_idle() && rt_field_shown() == 1) ask = now = 1;
    if (!now || g_open) return;
    if (!beastpage_open()) { rt_log("bestiary: nothing to show\n"); return; }
    padui_release_all();
    g_ui_inputs++;
    open_begin();
    g_page_only = ONLY_BEASTS;
    v2_rest();
    g_pg = PG_BEASTS;
    g_pg_keys = ctrlui_glyph_style() == CTRLUI_KEYBOARD;
    g_pg_focus = 0;
}
