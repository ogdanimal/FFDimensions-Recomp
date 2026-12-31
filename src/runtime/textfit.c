/* Text fit (owner 12-13, docs/orch/ES-WIDTH-AUDIT.md): a label wider than its room is drawn smaller so it fits, instead of running
 * over the next column. Uniform scale down to 75% (keeps the font's look), then narrower only; vertically centred on its line.
 * Only when the label overflows: every label that fits is drawn exactly as before (the scale is never set for it).
 *
 * 1.2.0 sites (ENHANCE_PRE before the call: set, after it: clear; gl1_text_fit scales that call's glyph quads):
 *   JobsMenuButton::Draw (0x3ac178): the list buttons (Magic page category list, battle command list, ...). Label at x w3, anchor w5
 *     (0x11 left, 0x12 centre); the button (x19): width +0x30, cursor shown +0xb4. Room: to the button's right edge (left labels), or the
 *     button's width (centred), less the cursor hand's width on both sides while it is shown.
 *   GameClass::DrawLayoutData (0x3e82a0, entry: the record id): the type 1 / 4 string call (0x3e8600) for the records in k_lay_room
 *     (the Save / Load list's place name: up to the "Time" label).
 * TEST FFD_FIT_LOG=1 logs every label these sites draw (id, text, x, width, room). */
#include "runtime.h"
#include "../gfx/gl1.h"
#include "cmdlay.h"
#include "portraits.h"

#include <stdio.h>
#include <string.h>
#include "testhooks.h"

int statuspage_slots(ctx_t *c, int id, int dy);  /* statuspage.c */
static float rdf(uint64_t a) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static uint8_t rd8(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }

int padui_scene(void);
int padui_list_hand(uint64_t list, int *col, int *row);
int rt_menu_label(int id, const char *label, char *o, size_t n);  /* fourjob_hook.c */
int rt_str_width(ctx_t *c, uint64_t str);  /* enhance.c: MtxGraphics3D::GetStringWidth at the current font size */

enum { FIT_MIN_UNIFORM_PCT = 75, CURSOR_W = 34, MENU_BTN_ROOM = 118, MENU_ROW_ROOM = 140 };  /* the main menu's label: in the touch look's button (130), in the controller look from the hand to the frame */
static int g_lay_id = -1, g_fit_set, g_fit_log = -1;

static int fit_log(void) {
    if (g_fit_log < 0) g_fit_log = test_getenv("FFD_FIT_LOG") != NULL;
    return g_fit_log;
}

/* scale the next string down to `room` virtual units when its width w is more (halign 0 left, 1 centre, 2 right) */
static void fit_set(int w, int room, int halign) {
    static int off = -1;  /* TEST FFD_TEXTFIT_OFF=1: never fit (before shots) */
    if (off < 0) off = test_getenv("FFD_TEXTFIT_OFF") != NULL;
    if (off || w <= 0 || room <= 0 || w <= room) return;
    float s = (float)room / (float)w, u = FIT_MIN_UNIFORM_PCT / 100.0f;
    gl1_text_fit(s, s >= u ? s : u, halign);
    g_fit_set = 1;
}
static void fit_clear(void) {
    if (g_fit_set) gl1_text_fit_off();
    g_fit_set = 0;
}

/* the layout records whose string gets a room: id, the x its room ends at (the same units and dx as the record's x) */
static const struct { int id, end_x; } k_lay_room[] = {
    {0x137, 480},  /* the Save / Load list's place name (x 280): up to the "Time" label (record 0x129, x 488) less a gap */
};
/* MenuClass::DrawMagic's command-ability list (the Magic page's category column): text at the list's x + 0x37; its room ends at the
 * scrollbar, MAGIC_CAT_END units right of the list's x (measured on the 16:9 shots, ES-WIDTH-AUDIT.md) */
enum { MAGIC_CAT_X = 0x37, MAGIC_CAT_END = 203 };

void textfit_layout_entry(ctx_t *c) {
    g_lay_id = (int)(int32_t)c->x[2]; fit_clear();
    if (g_lay_id == 0x10f || g_lay_id == 0x114) g_fit_set = statuspage_slots(c, g_lay_id, (int)(int32_t)c->x[4]);
    int ddx, ddy = (int32_t)c->x[4];  /* portraits: a record of a page laid out around the faces, at its place there (DrawLayoutData(gc, gfx, id, dx, dy)) */
    if (portraits_layout_delta(g_lay_id, &ddx, &ddy)) { c->x[3] = (uint64_t)(uint32_t)((int32_t)c->x[3] + ddx); c->x[4] = (uint64_t)(uint32_t)((int32_t)c->x[4] + ddy); }
}

uint64_t menu_label_str(int id, uint64_t str) {  /* cmdlay.h */
    static char left[2][96];
    if (id == CMDLAY_OWN) return (uint64_t)(uintptr_t)cmdlay_own_word();
    if ((id != 0x3b && id != 0x3c) || !str) return str;
    char *t = left[id - 0x3b];
    return rt_menu_label(id, (const char *)str, t, sizeof left[0]) ? (uint64_t)(uintptr_t)t : str;
}

int textfit_pre(ctx_t *c, uint64_t addr) {
    switch (addr) {
    case 0x3ac788: case 0x3ac7ec: {  /* JobsMenuButton::Draw: the label (DrawString / DrawStringMultiLine) */
        uint64_t b = c->x[19], str = c->x[2];
        int x = (int)(int32_t)c->x[3], anchor = (int)(c->x[5] & 0xff);
        if (!str || strchr((const char *)str, '\n')) return 1;
        {   /* TEST FFD_FIT_TEST_LABEL=from|to: a button labelled `from` shows `to` (a long label on a screen that has a short one) */
            static char from[128], to[256];
            static int init;
            if (!init) {
                init = 1;
                const char *t = test_getenv("FFD_FIT_TEST_LABEL"), *bar = t ? strchr(t, '|') : NULL;
                if (bar && bar - t < (long)sizeof from) { memcpy(from, t, (size_t)(bar - t)); from[bar - t] = 0; snprintf(to, sizeof to, "%s", bar + 1); }
            }
            if (from[0] && !strcmp((const char *)str, from)) c->x[2] = str = (uint64_t)(uintptr_t)to;
        }
        int bw = (int)rdf(b + 0x30), cur = rd8(b + 0xb4) != 0, w = rt_str_width(c, str), room;
        if (anchor & 2) room = bw - 4 - (cur ? 2 * CURSOR_W : 0);
        else room = bw - x - 2;
        if (fit_log() && w > 0) rt_log("fit: button '%s' x %d w %d room %d (button w %d cursor %d)%s\n", (const char *)str, x, w, room, bw, cur, w > room ? " FIT" : "");
        fit_set(w, room, anchor & 2 ? 1 : anchor & 4 ? 2 : 0);
        return 1;
    }
    case 0x3e8500: case 0x3e8728:  /* DrawLayoutData: DrawString of a type 5 / 12 record; DrawStringMultiLine of a type 1 / 4 / 5 / 12 */
    case 0x3e8600: {  /* DrawLayoutData: DrawString(gfx, str, x, y, anchor) of a type 1 / 4 record */
        if (addr == 0x3e8600) padui_title_pre(c, g_lay_id, 2, 3, 4, 5);  /* finding 14: a sub-menu title in its title window */
        uint64_t str = c->x[2];
        int x = (int)(int32_t)c->x[3], anchor = (int)(c->x[5] & 0xff);
        if (!str) return 1;
        if (addr == 0x3e8728 && portraits_low_rec(g_lay_id) && *(const char *)str) portraits_low_next(portraits_low_rec(g_lay_id));
        if (addr != 0x3e8728) {
            int pdx = 0;
            if (portraits_row_text(g_lay_id, portraits_wants_width(g_lay_id) ? rt_str_width(c, str) : 0, &pdx)) g_fit_set = 1;
            if (pdx) c->x[3] = (uint64_t)(uint32_t)(x += pdx);
        }  /* portraits: a member row's name (bigger) and labels (smaller, light blue) */
        if (g_lay_id == 0x137) {  /* TEST FFD_FIT_TEST_PLACE=text: every Save / Load row shows this place name (the longest names' maps) */
            const char *t = test_getenv("FFD_FIT_TEST_PLACE");
            if (t && *t) c->x[2] = str = (uint64_t)(uintptr_t)t;
        }
        int room = 0;
        for (size_t i = 0; i < sizeof k_lay_room / sizeof k_lay_room[0]; i++)
            if (k_lay_room[i].id == g_lay_id) room = k_lay_room[i].end_x - x;
        if (cmdlay_own_drawing()) c->x[2] = str = menu_label_str(CMDLAY_OWN, 0);
        if (g_lay_id == 0x3b || g_lay_id == 0x3c) {  /* the main menu's Quick Save and Save: a run with limited saving shows what is left */
            const uint64_t t = menu_label_str(g_lay_id, str);
            if (t != str) { c->x[2] = str = t; room = anchor & 2 ? MENU_BTN_ROOM : MENU_ROW_ROOM; }
        }
        if (fit_log()) rt_log("fit: layout %#x '%s' x %d y %d anchor %#x w %d room %d\n", g_lay_id, (const char *)str, x, (int)(int32_t)c->x[4], anchor,
                              rt_str_width(c, str), room);
        if (room > 0 && !strchr((const char *)str, '\n')) fit_set(rt_str_width(c, str), room, anchor & 2 ? 1 : anchor & 4 ? 2 : 0);
        return 1;
    }
    case 0x3f4ed0: case 0x3f4edc: {  /* JobsMenuListControl::Draw: a cell's label (battle commands, item / equip lists, ...) */
        /* x20 = the list, s14 = the cell's left (+2), s12 = its width, x27 = the row (+0x14 > 0: a count drawn right-aligned at the
         * cell's right - 32), w3 = x, w5 = anchor (0x11 left, 0x12 centre) */
        uint64_t str = c->x[2], row = c->x[27];
        int x = (int)(int32_t)c->x[3], anchor = (int)(c->x[5] & 0xff);
        if (!str || strchr((const char *)str, '\n')) return 1;
        {   /* TEST FFD_FIT_TEST_LABEL (above) for list cells too */
            const char *t = test_getenv("FFD_FIT_TEST_LABEL"), *bar = t ? strchr(t, '|') : NULL;
            if (bar && strlen((const char *)str) == (size_t)(bar - t) && !memcmp((const char *)str, t, (size_t)(bar - t))) c->x[2] = str = (uint64_t)(uintptr_t)(bar + 1);
        }
        float left = c->v[14].f[0], cw = c->v[12].f[0];
        if ((anchor & 2) && (ctrlui_docked_cell(cw) || padui_worldmap_on())) {  /* + B69 the world-map place list */  /* owner 12-14: docked battle lists left-aligned after the hand (FF6PR) */
            x = (int)left + 38; anchor = (anchor & ~7) | 1;
            c->x[3] = (uint64_t)(uint32_t)x; c->x[5] = (c->x[5] & ~(uint64_t)0xff) | (uint64_t)anchor;
        }
        /* the hand cursor (DrawMoveCursor, list +0xb1) sits over the selected cell's left 30 units: centred labels keep clear of it on
         * both sides; otherwise 8 / 10 units inside the cell (its selection frame is inset) */
        int count = row && *(const int32_t *)(uintptr_t)(row + 0x14) > 0, hand = rd8(c->x[20] + 0xb1) != 0, hc, hr;
        /* the controller look's hand in battle: on the focused list's cells (the docked command list; padui.c) */
        if (!hand && padui_scene() == 4 && padui_list_hand(c->x[20], &hc, &hr)) hand = 1;
        int right = (int)(left + cw) - (count ? 32 + 24 : 10), w = rt_str_width(c, str), room;
        if (anchor & 2) { int m = hand ? 30 : 8, a = x - (int)left - m, b = (int)(left + cw) - (hand ? 30 : 10) - x; room = 2 * (a < b ? a : b); }
        else if (anchor & 4) room = 0;
        else room = right - x;
        if (fit_log() && w > 0) rt_log("fit: list '%s' x %d w %d room %d (cell %d+%d count %d hand %d anchor %#x)%s\n", (const char *)str, x, w, room, (int)left,
                                       (int)cw, count, hand, anchor, w > room ? " FIT" : "");
        fit_set(w, room, anchor & 2 ? 1 : 0);
        return 1;
    }
    case 0x40a5d8: {  /* MenuClass::DrawMainMenu: MtxGraphics3D::DrawString(gfx, place name, x, y, anchor) in the location box (layout
                       * record 0x24; w25 = its width). A name wider than the box is drawn centred on it (anchor 0xa): fit it to the width */
        {   /* TEST FFD_FIT_TEST_PLACE=text: the menu's place name too (issue #12) */
            const char *t = test_getenv("FFD_FIT_TEST_PLACE");
            if (t && *t) c->x[1] = (uint64_t)(uintptr_t)t;
        }
        uint64_t str = c->x[1];
        int room = (int)(int32_t)c->x[25] - 4, w = str ? rt_str_width(c, str) : 0, left, cr = cmdlay_place_room(&left);
        if (cr > 0) {  /* issue #12: the controller look's narrower window: left-aligned at the record's x (the game centres a name wider
                        * than 168 on the record), fitted to the window's inside (cmdlay.c) */
            room = cr;
            c->x[2] = (uint64_t)(uint32_t)left;
            c->x[4] = (c->x[4] & ~(uint64_t)0xff) | 9;
        }
        if (fit_log() && w > 0) rt_log("fit: menu place '%s' w %d room %d%s\n", (const char *)str, w, room, w > room ? " FIT" : "");
        fit_set(w, room, (c->x[4] & 2) ? 1 : 0);
        return 1;
    }
    case 0x40d8a4: {  /* MenuClass::DrawMagic: GameClass::DrawString(gc, name, list x + 0x37, y, 0x11) of the category list */
        uint64_t str = c->x[1];
        if (portraits_rows_on()) return 1;  /* the page around the portraits has its own places and room (magicpage.c) */
        int x = (int)(int32_t)c->x[2], room = MAGIC_CAT_END - MAGIC_CAT_X, w = str ? rt_str_width(c, str) : 0;
        if (fit_log() && w > 0) rt_log("fit: magic category '%s' x %d w %d room %d%s\n", (const char *)str, x, w, room, w > room ? " FIT" : "");
        fit_set(w, room, 0);
        return 1;
    }
    case 0x3ac78c: case 0x3ac7f0: case 0x3e8604: case 0x3e8504: case 0x3e872c: case 0x40a5dc: case 0x40d8a8: case 0x3f4ed4: case 0x3f4ee0:  /* after the call: nothing else is scaled */
        if (addr == 0x3e8604) padui_title_post();
        fit_clear();
        return 1;
    default:
        return 0;
    }
}
