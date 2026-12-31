/* Equipment page: a question before all gear comes off (Start, Backspace, a tap on the button; the game asks nothing). The game's own Yes / No window
 * (GameClass::StartDialog; No first and B = No as in all of them, padui.c). At the end of MenuClass::MoveWidget, before EquipFunc reads the button let go in
 * this tick: "Remove all" is taken out and the window opens; after its Yes the button is put back once, and the game does the rest itself. */
#include "runtime.h"
#include "cui_eng.h"
#include "equipask.h"
#include "mapnow.h"

#define O(k) cui_off(k)
enum { PAGE_EQUIP = 5, REMOVE_ALL = 0xa9, YES = 100, SLOTS = 5, M_SIZE = 0x4c4, M_ITEMS = 0x4e, M_LOCK = 0x58 };
#ifdef FFD_V113
enum { GC_MEMBERS = 0x19208, GC_PARTY = 0x2049c };
#else
enum { GC_MEMBERS = 0x1a180, GC_PARTY = 0x21424 };
#endif

static int g_asked;

static uint64_t game(void) { const uint64_t a = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)); return a ? cui_rd_ptr(a) : 0; }
static int slots_up(uint64_t gc) {  /* the page with the five slots, where the button works (EquipFunc state 1) */
    const uint64_t m = gc + O(CUI_GAME_MENU);
    return cui_rd8(m) && cui_rd32(m + O(CUI_MENU_10)) == PAGE_EQUIP && cui_rd32(m + O(CUI_MENU_40)) == 1;
}
static int worn(uint64_t gc) {  /* anything the button would take off (EquipTakeOffAll leaves the locked slots) */
    const int p = (int)cui_rd32(gc + GC_PARTY), slot = (int)cui_rd32(gc + O(CUI_GAME_MENU) + 0x38);
    if (p < 0 || p > 2 || slot < 0 || slot > 7) return 1;
    const int id = (int)cui_rd32(gc + GC_PARTY + 4 + 0x20u * (uint32_t)p + 4u * (uint32_t)slot);
    if (id < 0 || id > 31) return 1;
    const uint64_t mem = gc + GC_MEMBERS + (uint64_t)id * M_SIZE;
    const uint32_t lock = (uint32_t)cui_rd32(mem + M_LOCK);
    for (uint32_t i = 0; i < SLOTS; i++)
        if (!(lock >> i & 1) && (int16_t)(cui_rd8(mem + M_ITEMS + 2 * i) | cui_rd8(mem + M_ITEMS + 2 * i + 1) << 8) > 0) return 1;
    return 0;
}
static const char *question(void) {
    static const char *const t[] = {"装備をすべて外しますか？", "Take off all gear?", "Retirer tout l'équipement ?", "要卸下所有装备吗？", "要卸下所有裝備嗎？", "모든 장비를 해제하시겠습니까?"};
    const int l = mapnow_lang();
    return l == 1 && langpack_active() ? "¿Quitar todo el equipo?" : t[l >= 0 && l < (int)(sizeof t / sizeof *t) ? l : 1];
}
static void ask(cui_hook_t c, uint64_t gc) {
    const char *t = question();
    const uint64_t sp = cui_hook_sp(c), buf = (sp - 0x80) & ~(uint64_t)15;  /* (the game keeps a copy) */
    for (int i = 0; ; i++) { cui_wr8(buf + (uint64_t)i, (uint8_t)t[i]); if (!t[i]) break; }
    cui_hook_set_sp(c, buf - 0x40);
    const uint64_t a[7] = {gc, 1, 0, buf, 0x65, 0, 1};  /* as the game's other questions */
    cui_call_nested(c, CUI_FN_START_DIALOG, 7, a);
    cui_hook_set_sp(c, sp);
    padui_sound(1);
}
void equipask_widget(cui_hook_t c) {
    const uint64_t gc = game();
    if (!gc || !slots_up(gc)) { g_asked = 0; return; }
    if (cui_rd8(gc + O(CUI_GAME_4DEF0))) return;  /* a window is up: the page stands still */
    const uint64_t id = gc + O(CUI_GAME_MENU) + O(CUI_MENU_BA8);
    if (g_asked) {
        const int yes = cui_rd32(gc + O(CUI_GAME_4DF10)) == YES;
        g_asked = 0;
        cui_wr32(id, yes ? REMOVE_ALL : 0);
        rt_log("equipask: %s, frame %d\n", yes ? "yes" : "no", g_hook_frame);
    } else if (cui_rd32(id) == REMOVE_ALL) {
        cui_wr32(id, 0);
        g_asked = worn(gc);
        if (g_asked) ask(c, gc);
        rt_log("equipask: %s, frame %d\n", g_asked ? "asked" : "nothing on", g_hook_frame);
    }
}
int equipask_page(void) { const uint64_t gc = game(); return gc && slots_up(gc); }
