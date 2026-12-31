/* Text fit, 1.1.3 (the 1.2.0 version and its rules: src/runtime/textfit.c). Call hooks before the label draws (set the fit: they call
 * MtxGraphics3D::GetStringWidth), observe hooks after them (clear). Sites (Thumb file addresses, docs/orch/ES-WIDTH-AUDIT.md):
 *   GameClass::DrawLayoutData 0xc7444 entry: the record id (r2) and gfx (r1); its DrawString 0xc7754 / DrawStringMultiLine 0xc778a
 *     for record 0x137 (the Save / Load place name: up to "Time", x 480).
 *   JobsMenuListControl::Draw 0xd042e / 0xd0444: a cell's label; centred labels only (the battle commands; no left label overflows).
 *   MenuClass::DrawMagic 0xe4770: the 5-argument GameClass::DrawString of the category list (room to the scrollbar).
 *   MenuClass::DrawMainMenu 0xe1f46: MtxGraphics3D::DrawString of the location box's place name (record 0x24, width 168; the
 *     controller look's narrower window: cmdlay_place_room, issue #12).
 * TEST FFD_FIT_LOG, FFD_TEXTFIT_OFF, FFD_FIT_TEST_PLACE, FFD_FIT_TEST_LABEL as in 1.2.0. */
#include "g32.h"
#include "../gfx/gl1.h"
#include "../runtime/testhooks.h"
#include "../runtime/cmdlay.h"
#include "../runtime/portraits.h"
int padui_title_pre(void *hook, int lay_id, int si, int xi, int yi, int ai);  /* padui.c, finding 14 */
void padui_title_post(void);

#include <stdio.h>
#include <string.h>


enum { FIT_MIN_UNIFORM_PCT = 75 };
static uint32_t g_gfx, g_test_place, g_test_label;
static int g_lay_id = -1, g_fit_set, g_log = -1;
static char g_from[128];
int ctrlui_active(void);
int ctrlui_docked_cell(float w);
int padui_worldmap_on(void);
int ctrlui_band_any(void);
int ctrlui_band_list(uint64_t l);
void ctrlui_head_note(int cx, int tw, int left);
int ctrlui_head_hand_dx(int row, int col);
int padui_scene(void);

static int fit_log(void) {
    if (g_log < 0) g_log = test_getenv("FFD_FIT_LOG") != NULL;
    return g_log;
}
static float f32(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static const char *gs(uint32_t a) { return a ? (const char *)G2H(a) : ""; }

static int width(g32 *c, uint32_t str) {
    if (!g_gfx || !str) return 0;
    uint32_t sv[16], a[2] = {g_gfx, str};
    memcpy(sv, c->r, sizeof sv);
    int w = (int)(int32_t)g32_call(c, IMG32(0x750c9), 2, a);  /* MtxGraphics3D::GetStringWidth(gfx, str) */
    memcpy(c->r, sv, sizeof sv);
    return w > 0 && w < 400 ? w : 0;
}
static void fit_set(int w, int room, int halign) {
    static int off = -1;
    if (off < 0) off = test_getenv("FFD_TEXTFIT_OFF") != NULL;
    if (off || w <= 0 || room <= 0 || w <= room) return;
    float s = (float)room / (float)w, u = FIT_MIN_UNIFORM_PCT / 100.0f;
    gl1_text_fit(s, s >= u ? s : u, halign);
    g_fit_set = 1;
}
static void hk_clear(g32 *c, gaddr pc, void *u) {
    (void)c; (void)pc; (void)u;
    if (pc == IMG32(0xc7758)) padui_title_post();  /* finding 14: after a title's DrawString */
    if (g_fit_set) gl1_text_fit_off();
    g_fit_set = 0;
}
/* a guest copy of a test string (FFD_FIT_TEST_*), made once in the guest heap */
static uint32_t guest_str(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1, a = g_malloc(n);
    if (a) memcpy(G2H(a), s, n);
    return a;
}

int statuspage_slots113(g32 *c, int id, int dy);  /* statuspage.c */
static int hk_lay_entry(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    g_gfx = c->r[1];
    g_lay_id = (int)c->r[2];
    hk_clear(c, 0, NULL);
    if (g_lay_id == 0x10f || g_lay_id == 0x114) g_fit_set = statuspage_slots113(c, g_lay_id, (int32_t)gld32(c->r[13]));
    int ddx, ddy = (int32_t)gld32(c->r[13]);  /* portraits: a record of a page laid out around the faces (1.2.0 twin: textfit.c). DrawLayoutData(gc, gfx, id, dx r3, dy [sp]) */
    if (portraits_layout_delta(g_lay_id, &ddx, &ddy)) { c->r[3] = (uint32_t)((int32_t)c->r[3] + ddx); gst32(c->r[13], (uint32_t)((int32_t)gld32(c->r[13]) + ddy)); }
    return G32_HOOK_CONTINUE;
}
int fourjob113_menu_label(int id, const char *label, char *o, size_t n);
uint64_t menu_label_str(int id, uint64_t str) {  /* cmdlay.h */
    static uint32_t left[2], own;
    char t[96];
    if (id == CMDLAY_OWN) {
        const char *w = cmdlay_own_word();
        if (!own && !(own = g_malloc(sizeof t))) return 0;
        snprintf((char *)G2H(own), sizeof t, "%s", w);
        return own;
    }
    if ((id != 0x3b && id != 0x3c) || !str) return str;
    uint32_t *a = &left[id - 0x3b];
    if (!fourjob113_menu_label(id, gs((uint32_t)str), t, sizeof t) || (!*a && !(*a = g_malloc(sizeof t)))) return str;
    memcpy(G2H(*a), t, sizeof t);
    return *a;
}
static int hk_lay_str(g32 *c, gaddr pc, void *u) {  /* GameClass::DrawString / DrawStringMultiLine(gc, gfx, str, x, [sp] y, [sp+4] anchor) */
    (void)pc; (void)u;
    if (pc == IMG32(0xc7754)) padui_title_pre(c, g_lay_id, 2, 3, 4, 5);  /* finding 14: a sub-menu title in its title window */
    if (g_lay_id == 0x137 && g_test_place) c->r[2] = g_test_place;
    int x = (int)c->r[3], anchor = (int)gld32(c->r[13] + 4), room = g_lay_id == 0x137 ? 480 - x : 0;
    if (cmdlay_own_drawing()) { const uint32_t t = (uint32_t)menu_label_str(CMDLAY_OWN, 0); if (t) c->r[2] = t; }
    if (g_lay_id == 0x3b || g_lay_id == 0x3c) {  /* 1.2.0 twin: textfit.c, what is left of the saves */
        const uint32_t t = (uint32_t)menu_label_str(g_lay_id, c->r[2]);
        if (t != c->r[2]) { c->r[2] = t; room = anchor & 2 ? 118 : 140; }
    }
    if (fit_log()) g32_log("fit: layout %#x '%s' x %d anchor %#x room %d\n", g_lay_id, gs(c->r[2]), x, anchor, room);
    if (pc != IMG32(0xc7754) && portraits_low_rec(g_lay_id) && c->r[2] && *gs(c->r[2])) portraits_low_next(portraits_low_rec(g_lay_id));
    if (pc == IMG32(0xc7754)) {
        int pdx = 0;
        if (portraits_row_text(g_lay_id, portraits_wants_width(g_lay_id) ? width(c, c->r[2]) : 0, &pdx)) g_fit_set = 1;
        if (pdx) c->r[3] = (uint32_t)((int32_t)c->r[3] + pdx);
    }  /* portraits: a member row's name and labels (1.2.0 twin: textfit.c) */
    if (room > 0 && !strchr(gs(c->r[2]), '\n')) fit_set(width(c, c->r[2]), room, anchor & 2 ? 1 : 0);
    return G32_HOOK_CONTINUE;
}
static int hk_list(g32 *c, gaddr pc, void *u) {  /* JobsMenuListControl::Draw: GameClass::DrawString(gc, gfx, str, x, [sp] y, [sp+4] anchor) */
    (void)u;
    uint32_t str = c->r[2], sp = c->r[13];
    if (g_test_label && !strcmp(gs(str), g_from)) c->r[2] = str = g_test_label;
    int x = (int)c->r[3], anchor = (int)gld32(sp + 4);
    float a = f32(gld32(sp + 0x70)), b = f32(gld32(sp + 0xcc));
    g_gfx = c->r[1];
    if (fit_log()) g32_log("fit: list %#x '%s' x %d anchor %#x sp70 %.1f spcc %.1f\n", (unsigned)(pc - IMG32(0)), gs(str), x, anchor, a, b);
    if ((anchor & 2) && (ctrlui_docked_cell(b) || padui_worldmap_on())) {  /* + B69 the world-map place list */  /* owner 12-14: docked battle lists left-aligned after the hand (FF6PR) */
        x = (int)a + 38; anchor = (anchor & ~7) | 1;
        c->r[3] = (uint32_t)x; gst32(sp + 4, (uint32_t)anchor);
        int w = width(c, str), room = (int)(a + b) - 10 - x;
        if (fit_log()) g32_log("fit: docked label w %d room %d%s\n", w, room, w > room ? " FIT" : "");
        if (!strchr(gs(str), '\n')) fit_set(w, room, 0);
        return G32_HOOK_CONTINUE;
    }
    if (!(anchor & 2) || strchr(gs(str), '\n')) return G32_HOOK_CONTINUE;
    /* [sp+0x70] = the cell's left (+2), [sp+0xcc] = its width (as the count's x = left + width - 32); centred labels keep clear of the
     * controller look's hand in battle (30 units at the cell's left) on both sides, else 8 / 10 units inside the cell */
    int hand = ctrlui_active() && padui_scene() == 4, l = x - (int)a - (hand ? 30 : 8), r = (int)(a + b) - (hand ? 30 : 10) - x;
    int room = 2 * (l < r ? l : r), w = width(c, str);
    if (fit_log()) g32_log("fit: list label w %d room %d%s\n", w, room, w > room ? " FIT" : "");
    fit_set(w, room, 1);
    return G32_HOOK_CONTINUE;
}
void cui113_pre_at(g32 *c, uint32_t pc113);
int g_fit113_magic;  /* textfit owns 0xe4770: the controller look's row (finding 22b) runs from here */
static int hk_magic(g32 *c, gaddr pc, void *u) {  /* GameClass::DrawString(gc, str, x, y, [sp] anchor); 0xe4770 = the category list */
    (void)u;
    if (pc - IMG32(0) != 0xe4770) return G32_HOOK_CONTINUE;
    if (!portraits_rows_on()) {  /* (the page around the portraits has its own places and room: magicpage.c) */
        const int w = width(c, c->r[1]), room = 203 - 0x37;  /* to the scrollbar, as 1.2.0 (textfit.c MAGIC_CAT_END) */
        if (fit_log()) g32_log("fit: magic category '%s' x %d w %d room %d\n", gs(c->r[1]), (int)c->r[2], w, room);
        fit_set(w, room, 0);
    }
    cui113_pre_at(c, 0xe4770);  /* the name's place (finding 22b) and colour: after the fit, as in 1.2.0 */
    return G32_HOOK_CONTINUE;
}
static int hk_menu_place(g32 *c, gaddr pc, void *u) {  /* MtxGraphics3D::DrawString(gfx, str, x, y, [sp] anchor) */
    (void)pc; (void)u;
    g_gfx = c->r[0];
    if (g_test_place) c->r[1] = g_test_place;  /* TEST FFD_FIT_TEST_PLACE: the menu's place name too (issue #12) */
    int w = width(c, c->r[1]), room = 168 - 4, anchor = (int)gld32(c->r[13]), left, cr = cmdlay_place_room(&left);
    if (cr > 0) {  /* issue #12: the controller look's narrower window (cmdlay.c): left-aligned at the record's x, fitted to the window */
        room = cr; anchor = (anchor & ~0xff) | 9;
        c->r[2] = (uint32_t)left; gst32(c->r[13], (uint32_t)anchor);
    }
    if (fit_log()) g32_log("fit: menu place '%s' w %d room %d anchor %#x\n", gs(c->r[1]), w, room, anchor);
    fit_set(w, room, anchor & 2 ? 1 : 0);
    return G32_HOOK_CONTINUE;
}

/* v0.1.5 (owner 12-14): JobsMenuListControl::Draw's header label (0xd02f0 sets anchor 0x12 then joins the count's DrawString at 0xd04b0; the
 * battle item list's full-width "Equipment" cell) stays centred; in a battle band list it is noted (cells are list-local, left 2) and the hand
 * on that row (DrawMoveCursor 0xd0706: r1 = x, r6 = the list; row / column [sp+0x68] / [sp+0x64], B49) moves next to it, as 1.2.0's 0x3f4db0 / 0x3f5018 */
int ctrlui_band_dx(void);  /* ctrlui_hooks.c */
static int hk_head(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    uint32_t sp = c->r[13];
    if (gld32(sp + 4) == 0x12 && padui_scene() == 4 && ctrlui_band_any()) {  /* noted; the hand hook checks the list itself */
        c->r[3] = (uint32_t)((int)c->r[3] + ctrlui_band_dx());  /* #16: centred on the wider band window (rows start at its left, 1.2.0 0x3f4db0) */
        ctrlui_head_note((int)c->r[3], width(c, c->r[2]), 2);
        if (fit_log()) g32_log("fit: head note x %d w %d\n", (int)c->r[3], width(c, c->r[2]));
    }
    return G32_HOOK_CONTINUE;
}
int ctrlui_hand_dx(uint64_t list);  /* ctrlui_hooks.c: #16 hand rule */
int ctrlui_hand_dy(uint64_t list);
static int hk_headhand(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    { int hd = ctrlui_hand_dx(c->r[6]); if (hd) c->r[1] = (uint32_t)((int)c->r[1] + hd); }
    { int hd = ctrlui_hand_dy(c->r[6]); if (hd) c->r[2] = (uint32_t)((int)c->r[2] + hd); }
    if (padui_scene() == 4 && ctrlui_band_list(c->r[6])) {  /* r6 = the list (back from r4 at 0xd06e2) */
        uint32_t sp = c->r[13];
        int dx = ctrlui_head_hand_dx((int)gld32(sp + 0x68), (int)gld32(sp + 0x64));
        if (fit_log()) g32_log("fit: head hand x %d row %d col %d dx %d\n", (int)c->r[1], (int)gld32(sp + 0x68), (int)gld32(sp + 0x64), dx);
        if (dx) c->r[1] = (uint32_t)((int)c->r[1] + dx);
    }
    return G32_HOOK_CONTINUE;
}
void textfit113_install(void) {
    const char *t = test_getenv("FFD_FIT_TEST_PLACE");
    if (t && *t) g_test_place = guest_str(t);
    t = test_getenv("FFD_FIT_TEST_LABEL");
    const char *bar = t ? strchr(t, '|') : NULL;
    if (bar && bar - t < (long)sizeof g_from) { memcpy(g_from, t, (size_t)(bar - t)); g_test_label = guest_str(bar + 1); }
    g32_hook_call(IMG32(0xc7445), hk_lay_entry, NULL, "textfit: DrawLayoutData entry");
    g32_hook_call(IMG32(0xc7754), hk_lay_str, NULL, "textfit: DrawLayoutData DrawString");
    g32_hook_call(IMG32(0xc778a), hk_lay_str, NULL, "textfit: DrawLayoutData DrawStringMultiLine");
    g32_hook_observe(IMG32(0xc7758), hk_clear, NULL, "textfit: after it");
    g32_hook_observe(IMG32(0xc778e), hk_clear, NULL, "textfit: after it");
    g32_hook_call(IMG32(0xd042e), hk_list, NULL, "textfit: JobsMenuListControl label (multi-line)");
    g32_hook_call(IMG32(0xd0444), hk_list, NULL, "textfit: JobsMenuListControl label");
    g32_hook_call(IMG32(0xd04b0), hk_head, NULL, "textfit: JobsMenuListControl header label (battle band list)");
    g32_hook_call(IMG32(0xd0706), hk_headhand, NULL, "textfit: JobsMenuListControl hand next to the header label");
    g32_hook_observe(IMG32(0xd0432), hk_clear, NULL, "textfit: after it");
    g32_hook_observe(IMG32(0xd0448), hk_clear, NULL, "textfit: after it");
    g32_hook_call(IMG32(0xe4770), hk_magic, NULL, "textfit: DrawMagic category DrawString");
    g_fit113_magic = 1;
    g32_hook_observe(IMG32(0xe4774), hk_clear, NULL, "textfit: after it");
    g32_hook_call(IMG32(0xe1f46), hk_menu_place, NULL, "textfit: DrawMainMenu place name");
    g32_hook_observe(IMG32(0xe1f4a), hk_clear, NULL, "textfit: after it");
}
