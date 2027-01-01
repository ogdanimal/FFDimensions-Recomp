/* The map of the place the party is in (mappage.h), as one of the pages over the menu: g_pg PG_MAP (part of settings_ui.c). R on the field asks for it
 * (padui.c); the menu below it is never seen: leaving the page closes it */
#include "mappage.h"
#include "twofinger.h"
#include "../runtime/bstnote.h"
#include "../runtime/mapseen.h"
#include "../runtime/battlenext.h"

int settings_ui_map_close(void) { if (!g_open || g_pg != PG_MAP) return 0; settings_ui_close(); return 1; }
static void map_closed(void) { if (g_pg == PG_MAP) { g_pg = PG_NONE; mappage_close(); } }  /* settings_ui_close, by whatever way */
static void map_press(int pb) { if (mappage_press(pb)) settings_ui_close(); }
static void map_release(int pb) { mappage_release(pb); }
static void map_touch(int action, float x, float y) { if (mappage_touch(action, x, y)) settings_ui_close(); }
/* two fingers on the page: closer or farther apart (the first one alone is the pointer) */
static tf_t g_two;
void settings_ui_finger(int action, uint64_t id, float x, float y, int known) {
    float grown, mx, my;
    if (tf_event(&g_two, action, id, x, y, known, g_open && g_pg == PG_MAP, &grown, &mx, &my)) mappage_pinch(grown, mx, my);
}
int settings_ui_map(void) { return g_open && g_pg == PG_MAP; }
static void map_draw(int w, int h) { mappage_draw(w, h, v2t_on(), g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()); }
static int g_map_new;
int settings_ui_map_new(void) { const int n = g_map_new; g_map_new = 0; return n; }
static void map_poll(void) {
    mapseen_tick();
    battlenext_tick();
    bst_tick();
    if (!padui_take_map()) return;
    if (g_open || !mappage_open()) { rt_log("map page: not now\n"); return; }
    padui_release_all();  /* the button is let go on the page, so the game never hears of it: the hero walked on, the next R did nothing (1.1.3; W 12-28) */
    g_ui_inputs++;
    open_begin();
    g_page_only = ONLY_MAP;
    v2_rest();
    g_pg = PG_MAP;
    g_pg_keys = ctrlui_glyph_style() == CTRLUI_KEYBOARD;  /* opened with E: the keyboard's signs at once */
    g_pg_focus = 0;
    g_map_new = 1;
    tf_clear(&g_two);
}
