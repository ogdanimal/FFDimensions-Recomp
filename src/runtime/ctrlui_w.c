/* #11 controller-first UI part 2, worker W's slice (docs/orch/ui11/PROPOSAL.md): P7 compact title, P2 menu list density.
 * Pre-instruction hooks (tools/recomp/ffdrecomp.py CTRLUI_PRE; 1.1.3 sites: src/v113/cui_eng113.c, block "W #11"), called first from
 * rt_ctrlui_pre (ctrlui_hooks.c). With controller_ui=off these hooks never run (g_cui_on); with auto / on, what is built in the
 * controller look (ctrlui_active() when the title menu or a menu page is built) stays until the next build, so draw and touch agree.
 * Return 1 = handled (rt_ctrlui_pre returns). */
#include "savelimit.h"
#include "../gfx/gl1.h"
#include "runtime.h"
#include "cui_eng.h"
#include "cmdlay.h"
#include "portraits.h"
#include "fourjob.h"
#include "testhooks.h"
#include "font.h"

#include <stdlib.h>
#include <string.h>

#ifdef FFD_V113
#define ctrlui_w_pre ctrlui_w_pre113
#endif
#define O(id) cui_off(id)

/* ---- P7 compact title (owner 12-13: the logo centred on black, a small New Game / Continue / Help window under it).
 * GameClass::SetTitleSceneSelectMode builds the menu: JobsMenuButton(4, id, -1, label, x 448, y, w 144, h 40) per entry, 48 units apart,
 * label colour +0x74 = 0x404040ff (dark grey on the white background). TitleSceneDraw fills the screen with a colour that fades to white
 * in the menu, draws the logo effect at GameClass+0x169f8 (x, y; x slides left as the menu opens) and the copyright plate at that x.
 * In the controller look: the entries become rows of TITLE_ROW units in a window under the logo (TITLE_WIN_*), white labels, the
 * background stays black, the logo stays centred and moves up TITLE_LIFT units to leave room (logo 48..292 -> 18..262; the copyright
 * plate keeps 358..382). The items' rects are the touch and pad targets, so taps and the hand follow the rows. */
enum { TITLE_ROW = 22, TITLE_LIFT = 30, TITLE_WIN_Y = 268, TITLE_WIN_W = 188, TITLE_PAD = 6, TITLE_ITEM_W = 164, TITLE_WIN_END = 354 };
static int g_title_n;        /* the entries of the compact menu built last (0 = the game's own layout) */
static int g_mem_both, g_mem_dx, g_mem_dy;  /* v0.1.5 member rows: this DrawMemberInfo draws both blocks (0x3ef4c0 -> 0x3ef6b8) */
static uint64_t g_mem_member;
static int g_title_built = -1;  /* the look the title menu was built in (1 controller, 0 touch, -1 not built) */
static int g_title_saved;    /* TitleSceneDraw is running with the logo position replaced */
static float g_title_pos[2];
static uint64_t g_title_p;   /* GameClass+0x169f8 while replaced */

/* "Dimensional Rifts" (owner 12-23) is an entry of the game's own kind between New Game and Help, in both looks: SetTitleSceneSelectMode has its list of ids ready
 * before it builds the first button and reads the list and its length again for every one, so the id goes in at the first. 3 is not used by the game (its
 * switch does nothing for it, both versions) */
enum { TITLE_ID_RIFTS = 3 };
static int title_row(int n) { return n > 4 ? 18 : TITLE_ROW; }
/* the 2 more at the bottom: the same room above the first row as below the last by the ink of the letters, the "p" of Help included (both fonts) */
static int title_win_h(int n) { return n * title_row(n) + 2 * TITLE_PAD + 2; }
/* the window's top: 268, or higher when n rows would reach the copyright plate (358..382; 4 entries = Resume / Load Game / New Game /
 * Help: top 254); the logo lifts by as much more (TITLE_LIFT + 268 - top) */
static int title_win_y(int n) { int y = TITLE_WIN_END - title_win_h(n); return y < TITLE_WIN_Y ? y : TITLE_WIN_Y; }
/* the touch look: the game's own column, its rule for the pitch, the last entry's end stays */
static int title_pitch(int n) { return 28 + 20 / (n / 2 > 1 ? n / 2 : 1); }
/* the touch look in a run with a save: "Resume Quick Save" and "Continue your run" reach the hand, which stands at the entry's left end. The entries are this
 * much wider to the right: the labels, centred in them, move away from it by half, the hand stays clear of the logo */
enum { TITLE_RUN_WIDER = 28 };
static int g_title_wider;
/* the controller look in such a run (0.9.2): the hand stands 5.5 units further right, and "Resume Quick Save" would touch it. The window and its rows are this
 * much wider, the lines stay in the middle */
enum { TITLE_RUN_WIDE = 12 };
static int g_title_wide;
static int title_win_w(void) { return TITLE_WIN_W + g_title_wide; }
/* 0.9.2 (owner 12-25): the logo at 95 % of its size above the compact menu, about 14 px under the top edge and 18 px over the window at 1280x720 (five
 * entries: it touched the top edge, 10 px over the window). One size for three, four and five entries; the word "Recomp" follows the logo's corners
 * (gl1.cpp title_word). The logo's box is 48..292 at the game's place: its middle is at 170 - the lift, and it is made smaller about that middle */
#define TITLE_LOGO_SCALE 0.95f
#define TITLE_LOGO_SCALE_JA 0.88f
enum { TITLE_LOGO_MID = 170, TITLE_HAND_DX10 = 55 /* the hand 5.5 units (10 px at 1280x720) further right: inside the window's frame */ };
static int title_lift(int n) { return TITLE_LIFT + TITLE_WIN_Y - title_win_y(n) - 2; }
static uint64_t g_logo_gfx;   /* the logo draw runs with our matrix */
static int g_cp_mid2 = -1;    /* the copyright plate's middle x, doubled, as its first FillRect was asked this frame */
static float g_cp_ink;        /* the copyright words' drawn width (the frame before), 0 = not known yet */
static int g_cp_img = -1;     /* the (C) image's width + the gap of 2 before the words (the frame before) */
static float g_cp_x;          /* the image's x this frame */
static int g_cp_tc;

/* the menu of the title as it is built now, in game units (x, y, w, h): the window of the compact rows, or the touch look's column; its rows, 0 = no menu */
int ctrlui_title_menu_box(int r[4]) {
    const uint64_t app = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)), gc = app ? cui_rd_ptr(app) : 0;
    if (!gc || g_title_built < 0 || cui_rd32(gc + O(CUI_GAME_175F8)) != 1 || cui_rd32(gc + O(CUI_GAME_17634)) != 3 || !cui_rd_ptr(gc + O(CUI_GAME_169E8))) return 0;
    const int n = g_title_built ? g_title_n : (int)cui_rd32(gc + O(CUI_GAME_17654));
    if (n < 1 || n > 5) return 0;
    if (g_title_built) { r[0] = 320 - title_win_w() / 2; r[1] = title_win_y(n); r[2] = title_win_w(); r[3] = title_win_h(n); }
    else { r[0] = 448 + g_title_wider / 2; r[1] = 336 - n * title_pitch(n); r[2] = 144; r[3] = n * title_pitch(n); }
    return n;
}

int padui_title_rifts(void) {  /* the host asks after each frame of the title */
    const uint64_t app = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)), gc = app ? cui_rd_ptr(app) : 0;
    if (!gc || cui_rd32(gc + O(CUI_GAME_175F8)) != 1 || cui_rd32(gc + O(CUI_GAME_17634)) != 3 || cui_rd32(gc + O(CUI_GAME_17648)) != TITLE_ID_RIFTS) return 0;
    cui_wr32(gc + O(CUI_GAME_17648), 0);
    return 1;
}

/* ---- P2 classic density on the menu lists (owner 12-13: shorter rows, ~62 px at 1080p = ~22 units). B58: one global,
 * s_ListRowCountAdj g (0 in the game), sets the row pitch of the menu pages' lists: (window h - 4) / (g + 5), the Item page
 * (h - 4) / (g + 6). MenuClass::ResetWidget lays the touch rects (ids 20000+i) and the scroll pitch (SetScroll) from it, and the
 * DrawItem / DrawMagic / DrawAbility / DrawEquip draws read it every frame, so taps, the hand and scrolling follow the drawn rows.
 * The battle lists read it too (M's): g is set only inside those five functions (entry .. every exit), outside a battle, and the
 * game's own value is back after each. One g per page (MenuClass+0x10), so each list gets its own pitch. */
enum { ROWS_G_ITEM = 5, ROWS_G_MAGIC = 4, ROWS_G_ABILITY = 3, ROWS_G_EQUIP = 3 };  /* one constant per screen (MenuClass+0x10 page 3 / 4 / 2 / 5) */
static int g_rows_saved = -1000;  /* the game's g while a menu function runs with ours (-1000 = not replaced) */
static uint64_t g_rows_menu;  /* the MenuClass of the draw running with our g */
static int g_rows_page = -1, g_rows_g;  /* the page ResetWidget built last and the g it used: the draws use the same (touch rects and
                                         * the scroll pitch were laid with it), so a look flip on an open page changes nothing until the next build */

static int rows_g(uint64_t menu) {
    const char *e = getenv("FFD_UI11_G");  /* test knob: one g for every page */
    int page = (int)cui_rd32(menu + 0x10);
    if (getenv("FFD_UI11_LOG")) { static int last = -1; if (page != last) { last = page; rt_log("ui11: menu page %d\n", page); } }
    if (e) return atoi(e);
    /* measured at 1080p (16:9): Item 59 px (record 0x8e, 240 / 11 = 21 units), Magic categories 59 px, Ability / Equip lists
     * (h 180: 176 / 8 = 22 units, 62 px); page 0 (main menu) and the rest keep the game's rows */
    switch (page) {
    case 3: return ROWS_G_ITEM;
    case 4: return portraits_rows_on() ? PT_AB_ROWS_G : ROWS_G_MAGIC;  /* .. seven (magicpage.c) */
    case 2: return portraits_rows_on() ? PT_AB_ROWS_G : ROWS_G_ABILITY;  /* the controller look's page: seven lines (abilpage.c) */
    case 5: return portraits_rows_on() ? PT_EQ_ROWS_G : ROWS_G_EQUIP;  /* .. six (equippage.c) */
    }
    return 0;
}

/* ---- P2 second pass, shop buy / sell lists. Their rows are inline (B33): DrawShopItemBuy / DrawShopItemSeal draw 6 rows 44 units
 * apart (sell: 6 rows x 2 columns), ResetWidget lays the touch widgets 20000+i with the same literals and SetScroll(record 0x153 /
 * 0x157, pitch 44, columns 1 / 2). In the controller look (as built): after ResetWidget the list gets pitch SHOP_ROW_LIST, the view whole
 * rows (N = h / pitch) and N x columns touch widgets; the draw loop runs N rows (a virtual row counter) and each row's draws
 * move to the new pitch. A look flip relayouts as the pages do. */
enum { SHOP_ROW = 22, SHOP_ROW0 = 44, SHOP_ROW_MIN = 20, SHOP_ROW_LIST = 21 };  /* LIST: buy and sell. Ten rows of 22 are the whole view (220), and the last one lay on the
                                                                                    * window's frame (0.9.3.1); of 21 they leave the room below that the first one has above, as the Item page */
static int g_shop_p = SHOP_ROW; /* dense: the list's pitch (buy, sell 21; Help 22, or a little less when that fits every topic) */
static uint64_t g_rw_menu;      /* the MenuClass of the ResetWidget running */
static int g_shop_built = -1;   /* the look the shop list was laid in (1 dense, 0 the game's, -1 none) */
static int g_shop_n;            /* dense: rows in view */
static int g_shop_k;            /* the draw loop's row (virtual counter) */
static uint64_t g_shop_menu;    /* dense: the MenuClass laid out */

static void shop_relayout(uint64_t m) {
    /* buy 0x153 (6 rows), sell 0x157 (6 x 2), Help's column list 0x179 (8 rows; its page text has pitch 24, left alone) */
    int rec = (int)cui_rd32(m + O(CUI_MENU_BEC)), cols = rec == 0x153 || rec == 0x179 ? 1 : rec == 0x157 ? 2 : 0, rows0 = rec == 0x179 ? 8 : 6;
    if (!cols || cui_rd32(m + O(CUI_MENU_BF4)) != SHOP_ROW0) { g_shop_built = -1; g_shop_menu = 0; return; }  /* another list: not the shop's */
    g_shop_built = ctrlui_active() ? -1 : 0; g_shop_menu = 0;  /* -1 until it is laid out: the draw hooks read g_shop_menu when it is 1 (Fable E5) */
    if (!g_shop_built) return;
    int top = (int)cui_rd32(m + O(CUI_MENU_BF0)), h = (int)cui_rd32(m + O(CUI_MENU_BF8)), p = rec == 0x179 ? SHOP_ROW : SHOP_ROW_LIST, cx[2] = {0, 0}, cw = 0, have = 0;
    /* Help (ORCH 12-14): 14 of 15 topics with a one-row scroll looked like an accident; when every topic fits at >= 20 units (the Item
     * list's density), the pitch is view / topics and nothing scrolls */
    int count = (int)cui_rd32(m + O(CUI_MENU_BE8));
    if (rec == 0x179 && count > h / SHOP_ROW && count > 0 && h / count >= SHOP_ROW_MIN) p = h / count;
    int n = h / p;
    uint64_t t = m + O(CUI_MENU_8A4);
    for (int i = 0; i < 32; i++) {  /* the game's row widgets: the column x / width */
        uint64_t w = t + 0x18 * (uint64_t)i; int id = (int)cui_rd32(w);
        if (id >= 20000 && id < 20000 + rows0 * cols) { if (id - 20000 < cols) { cx[id - 20000] = (int)cui_rd32(w + 4); cw = (int)cui_rd32(w + 12); have++; } }
    }
    if (have != cols || n < 1) return;  /* not laid out as expected: the game's rows stay */
    for (int i = 0; i < 32; i++) { uint64_t w = t + 0x18 * (uint64_t)i; int id = (int)cui_rd32(w); if (id >= 20000 && id < 20000 + rows0 * cols) cui_wr32(w, 0); }
    for (int r = 0, k = 0; r < n * cols; r++) {
        for (; k < 32 && cui_rd32(t + 0x18 * (uint64_t)k); k++) {}
        if (k == 32) break;
        uint64_t w = t + 0x18 * (uint64_t)k;
        cui_wr32(w, 20000 + r); cui_wr32(w + 4, cx[r % cols]); cui_wr32(w + 8, top + r / cols * p); cui_wr32(w + 12, cw); cui_wr32(w + 16, p); cui_wr32(w + 20, 8);
    }
    cui_wr32(m + O(CUI_MENU_BF4), p);
    cui_wr32(m + O(CUI_MENU_BF8), n * p);
    g_shop_n = n; g_shop_menu = m; g_shop_p = p; g_shop_built = 1;
}
static int shop_y(int y) { return y - g_shop_k * (SHOP_ROW0 - g_shop_p) - (SHOP_ROW0 - g_shop_p) / 2; }  /* a row draw's y at the new pitch, the same offset from the row centre */

static int g_svm_lines;        /* finding 8: lines of the save message still to draw (gl1_text_centre per line) */
static uint64_t g_low_sp;     /* the stack to go back to after a DrawString with a text of ours on it (the Ability page's three-line texts) */
static int g_dlg_msg;          /* finding 18b: DialogDraw's message is the next DrawStringMultiLine */
static int g_dlg_tc;           /* finding 18: a popup Yes / No label is being drawn centred */
static int g_title_tc;         /* 0.9.2: a title menu line is */
static int g_title_run;        /* the host: a Rift run is on (its sign stands on the title's window) */
void padui_title_run(int on) { g_title_run = on; }
static int g_dlg_win[4], g_dlg_arrow;  /* 0.9.3: the fitted window of a message with an arrow */
static uint64_t g_dlg_title;   /* its title (drawn by us after the fitted window), 0 = none */
static int g_dlg_tx, g_dlg_ty; /* the title's own x / y (DialogDraw 0x3dc180) */

/* Fable N1: the game's own popup window (DialogDraw's DrawWindow(gc, gfx, 96, 96, 448, 160, 0xff), both engines) and its title where the
 * game puts them, for when the fitted one cannot be laid out: the game's were moved off screen (0x3dc124 / 0x3dc180) */
static void dlg_game_window(cui_hook_t c, uint64_t gc, uint64_t gfx) {
    uint64_t sp = cui_hook_sp(c);
    uint64_t a[7] = {gc, gfx, 96, 96, 448, 160, 0xff};
    cui_hook_set_sp(c, (sp - 0x80) & ~(uint64_t)15);  /* the nested calls' stack arguments below this frame */
    cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
    if (g_dlg_title) {
        uint64_t col[2] = {gc, 0xffffffffu};
        cui_call_nested(c, CUI_FN_SET_COLOR, 2, col);
        uint64_t t[4] = {gc, g_dlg_title, (uint64_t)(uint32_t)g_dlg_tx, (uint64_t)(uint32_t)g_dlg_ty};
        cui_call_nested(c, CUI_FN_DRAW_STRING, 4, t);
    }
    cui_hook_set_sp(c, sp);
}
int ctrlui_w_pre(cui_hook_t c, uint64_t addr) {
    switch (addr) {
    /* shop buy / sell: DrawShopItemBuy / DrawShopItemSeal entry (x0 = menu): a look flip since the layout -> ResetWidget again; the
     * buy row counter starts */
    case 0x408768: case 0x409214: case 0x405abc: {
        uint64_t m = cui_hook_arg(c, 0);
        if (g_shop_built >= 0 && ctrlui_active() != g_shop_built) {
            int op = (int)cui_rd32(m + O(CUI_MENU_BF4)), sc = (int)cui_rd32(m + O(CUI_MENU_BE4));
            uint64_t a[3] = {m, 0, 0};
            cui_call_nested(c, CUI_FN_RESET_WIDGET, 3, a);
            int np = (int)cui_rd32(m + O(CUI_MENU_BF4));
            if (op > 0 && np > 0) cui_wr32(m + O(CUI_MENU_BE4), sc / op * np);
        }
        g_shop_k = 0;
        return 1;
    }
    case 0x4088b0:  /* the text loop's `cmp w19, #6` (x19 = the next row): N rows instead of 6 */
        if (g_shop_built == 1) { g_shop_k = (int)cui_hook_reg(c, 19); cui_hook_set_reg(c, 19, g_shop_k >= g_shop_n ? 6 : (uint64_t)-1); }  /* -1: on (1.2.0 b.eq, 1.1.3 bge) */
        return 1;
    case 0x4088b8:  /* the loop top (also the entry with x19 = 0): the row back in x19 */
        if (g_shop_built == 1) cui_hook_set_reg(c, 19, (uint64_t)g_shop_k);
        return 1;
    case 0x4089b0: case 0x408a00:  /* DrawString / DrawValueString (y w3) */
        if (g_shop_built == 1) cui_hook_set_arg(c, 3, (uint32_t)shop_y((int)(int32_t)cui_hook_arg(c, 3)));
        return 1;
    case 0x4089e0:  /* DrawIcon (y s1) */
        if (g_shop_built == 1) cui_hook_set_argf(c, 1, (float)shop_y((int)cui_hook_argf(c, 1)));
        return 1;
    case 0x408a2c:  /* DrawCursor (y w2) */
        if (padui_shop_choice()) cui_hook_set_arg(c, 1, (uint32_t)-2000);  /* the hand is on Buy / Sell */
        if (g_shop_built == 1) cui_hook_set_arg(c, 2, (uint32_t)shop_y((int)(int32_t)cui_hook_arg(c, 2)));
        return 1;
    /* Help's column list (DrawHelpColumn): `cmp w28, #8` (w28 = the next row) runs min(N, rows left) rows; the loop top puts the row
     * back; the row text DrawLayoutData(0x17b, 0x20, dy w3) and the row mark DrawLayoutData(0x17c, 0, dy w3) move to the new pitch
     * (the mark's call is also part 1's hook in ctrlui_hooks.c: return 0 so it runs too) */
    case 0x405bd4:
        if (g_shop_built == 1) {
            int p = (int)cui_rd32(g_shop_menu + O(CUI_MENU_BF4)), first = p > 0 ? (int)cui_rd32(g_shop_menu + O(CUI_MENU_BE4)) / p : 0;
            g_shop_k = (int)cui_hook_reg(c, 28);
            int stop = g_shop_k >= g_shop_n || first + g_shop_k >= (int)cui_rd32(g_shop_menu + O(CUI_MENU_BE8));
            cui_hook_set_reg(c, 28, stop ? 8 : (uint64_t)-1);
        }
        return 1;
    case 0x405bdc:
        if (g_shop_built == 1) cui_hook_set_reg(c, 28, (uint64_t)g_shop_k);
        return 1;
    case 0x405c8c: case 0x405cb0:
        if (g_shop_built == 1) cui_hook_set_arg(c, 3, (uint32_t)shop_y((int)(int32_t)cui_hook_arg(c, 3)));
        return addr == 0x405c8c;
    /* shop sell (DrawShopItemSeal): its rows already follow the list pitch (+0xbf4); the cell loop's `cmp w19, w11, lsl #1` (w11 =
     * columns x 3: 6 rows) runs N rows, and the row draws move up to the centre of the shorter row */
    case 0x4092e8:
#ifdef FFD_V113
        if (g_shop_built == 1) cui_hook_set_reg(c, 11, (uint64_t)(g_shop_n * (int)cui_rd32(g_shop_menu + O(CUI_MENU_BFC))));  /* 1.1.3 `cmp r3, r2`: r2 = columns x 6 */
#else
        if (g_shop_built == 1) cui_hook_set_reg(c, 11, (uint64_t)(g_shop_n * (int)cui_rd32(g_shop_menu + O(CUI_MENU_BFC)) / 2));
#endif
        return 1;
    case 0x4094b0: case 0x4094d4:  /* DrawString / DrawValueString (y w3) */
        if (g_shop_built == 1) cui_hook_set_arg(c, 3, (uint32_t)((int)(int32_t)cui_hook_arg(c, 3) - (SHOP_ROW0 - g_shop_p) / 2));
        return 1;
    case 0x409454:  /* DrawIcon (y s1) */
        if (g_shop_built == 1) cui_hook_set_argf(c, 1, cui_hook_argf(c, 1) - (float)((SHOP_ROW0 - g_shop_p) / 2));
        return 1;
    case 0x40950c:  /* DrawCursor (y w2) */
        if (padui_shop_choice()) cui_hook_set_arg(c, 1, (uint32_t)-2000);  /* the hand is on Buy / Sell */
        if (g_shop_built == 1) cui_hook_set_arg(c, 2, (uint32_t)((int)(int32_t)cui_hook_arg(c, 2) - (SHOP_ROW0 - g_shop_p) / 2));
        return 1;
    /* MenuClass::ResetWidget / DrawAbility / DrawItem / DrawMagic / DrawEquip entry (x0 = MenuClass) */
    case 0x3fae04: case 0x40b7c4: case 0x40c080: case 0x40cf48: case 0x40db44: {
        uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), menu = cui_hook_arg(c, 0);
        if (addr == 0x3fae04) g_rw_menu = 0;
        if (!gc || !menu || cui_rd32(gc + O(CUI_GAME_175F8)) == 4) return 1;  /* in a battle: M's lists */
        if (addr == 0x3fae04) { g_rw_menu = menu; cmdlay_page_recs_sync(); }  /* portraits: the page's windows, before the game reads them */
        int page = (int)cui_rd32(menu + 0x10), g;
        if (addr == 0x3fae04) { g_rows_page = page; g_rows_g = g = ctrlui_active() ? rows_g(menu) : 0; }
        else if (page == g_rows_page && (ctrlui_active() ? rows_g(menu) : 0) != g_rows_g) {
            /* controller_ui=auto flipped on an open page: the game lays the page again (ResetWidget(menu, false, false): rects + scroll
             * pitch, no item / scroll state reset) with the new look's g, so the touch look is the game's own page; the scroll keeps its row */
            const int was = g_rows_g;
            int op = (int)cui_rd32(menu + O(CUI_MENU_BF4)), sc = (int)cui_rd32(menu + O(CUI_MENU_BE4));
            uint64_t a[3] = {menu, 0, 0};
            cui_call_nested(c, CUI_FN_RESET_WIDGET, 3, a);  /* its entry hook above sets g_rows_g */
            int np = (int)cui_rd32(menu + O(CUI_MENU_BF4));
            int row = op > 0 ? sc / op : 0;
            if (page == 2 && (was == PT_AB_ROWS_G) != (g_rows_g == PT_AB_ROWS_G) && np > 0) {  /* Ability, the page around the portraits came or went: two entries a line <-> one; the hand stays in view */
                const int cols = g_rows_g == PT_AB_ROWS_G ? 2 : 1, at = (int)cui_rd32(menu + 0x2c) / cols, view = (int)cui_rd32(menu + O(CUI_MENU_BF8)) / np;
                int last = ((int)cui_rd32(menu + O(CUI_MENU_BE8)) + cols - 1) / cols - view;
                row = row * (3 - cols) / cols;
                if (cui_rd32(menu + 0x40) == 1) row = at < row ? at : at >= row + view ? at - view + 1 : row;
                row = row > last ? last : row; row = row < 0 ? 0 : row;
            }
            if (page == 5 && (was == PT_EQ_ROWS_G) != (g_rows_g == PT_EQ_ROWS_G) && np > 0) {  /* Equipment: fewer or more lines in view: the same */
                const int at = (int)cui_rd32(menu + 0x30), view = (int)cui_rd32(menu + O(CUI_MENU_BF8)) / np, last = (int)cui_rd32(menu + O(CUI_MENU_BE8)) - view;
                if (cui_rd32(menu + 0x40) == 2) row = at < row ? at : at >= row + view ? at - view + 1 : row;
                row = row > last ? last : row; row = row < 0 ? 0 : row;
            }
            if (op > 0 && np > 0) cui_wr32(menu + O(CUI_MENU_BE4), row * np);
            g = g_rows_g;
        } else g = page == g_rows_page ? g_rows_g : 0;
        if (!g) return 1;
        uint64_t ga = cui_img(CUI_IMG_LIST_ROW_ADJ);
        if (g_rows_saved == -1000) g_rows_saved = cui_rd32(ga);
        g_rows_menu = menu;
        cui_wr32(ga, g);
        return 1;
    }
    /* MenuClass::DrawWidget's GameClass::DrawScrollBar(gc, gfx, .., x w6, y w7, h [sp]) call, inside a page draw running with our g (ORCH 12-13,
     * one style with M's battle lists): the drag bar is not drawn (moved off screen; its touch rect in the widget table stays, so a drag
     * on it still scrolls) and the menu's own small arrows are drawn instead (MenuClass::DrawScrollCursor: up when scrolled, down when
     * more rows follow, centred on the list record) */
    case 0x4062a8: {
        uint64_t m = g_rows_saved != -1000 ? g_rows_menu : 0;
        if (!m && g_shop_built == 1 && g_shop_menu) {  /* the dense shop list (still the list laid: its record) */
            int rec = (int)cui_rd32(g_shop_menu + O(CUI_MENU_BEC));
            if (rec == 0x153 || rec == 0x157 || rec == 0x179) m = g_shop_menu;
        }
        if (!m && rt_save_compact()) {  /* B69 (M, 12-14): the save / load list (args: scroll w2, content w3, view w4; 0 / 396 / 264): its drag bar
                                         * off as above, the same small arrows (up when scrolled, down while content follows the view) */
            int bx = (int)(int32_t)cui_hook_arg(c, 5), by = (int)(int32_t)cui_hook_arg(c, 6), bh = (int)(int32_t)cui_hook_arg(c, 7);
            int sc = (int)(int32_t)cui_hook_arg(c, 2), tot = (int)(int32_t)cui_hook_arg(c, 3), view = (int)(int32_t)cui_hook_arg(c, 4);
            cui_hook_set_arg(c, 6, (uint32_t)-2000);
            uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
            uint64_t a[5] = {gc, cui_hook_arg(c, 1), 1, (uint64_t)(uint32_t)(bx - 4), (uint64_t)(uint32_t)(by - 4)};
            if (gc && sc > 0) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
            a[2] = 2; a[4] = (uint64_t)(uint32_t)(by + bh - SCROLL_DOWN);
            if (gc && sc + view < tot) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
            return 1;
        }
        if (!m) return 1;
        /* DrawScrollBar(gc, gfx, .., .., view, x w5 = record right - 40, y w6 = record y + 8, h w7 = record h - 16, alpha): the bar is
         * moved off screen (y), the arrows go where it was, as MenuClass::DrawScrollCursor decides them (up when scrolled, down when
         * rows follow the view); its own place, the list's centre, sat on the left column's numbers */
        int bx = (int)(int32_t)cui_hook_arg(c, 5), by = (int)(int32_t)cui_hook_arg(c, 6), bh = (int)(int32_t)cui_hook_arg(c, 7);
        cui_hook_set_arg(c, 6, (uint32_t)-2000);
        int sc = (int)cui_rd32(m + O(CUI_MENU_BE4)), end = (int)cui_rd32(m + O(CUI_MENU_BF4)) * (int)cui_rd32(m + O(CUI_MENU_BE8)) - (int)cui_rd32(m + O(CUI_MENU_BF8));
        if (portraits_rows_on() && cmdlay_menu_mode() == 2)  /* the Ability page: its list has two entries a line (abilpage.c) */
            end = (int)cui_rd32(m + O(CUI_MENU_BF4)) * (((int)cui_rd32(m + O(CUI_MENU_BE8)) + 1) / 2) - (int)cui_rd32(m + O(CUI_MENU_BF8));
        uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
        uint64_t a[5] = {gc, cui_hook_arg(c, 1), 1, (uint64_t)(uint32_t)(bx - 4), (uint64_t)(uint32_t)(by - 4)};
        if (gc && sc > 0) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
        a[2] = 2; a[4] = (uint64_t)(uint32_t)(by + bh - SCROLL_DOWN);  /* as far from the frame as the up arrow (owner 12-26, ctrlui_hooks.c list_arrow) */
        if (gc && sc < end) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
        if (getenv("FFD_UI11_LOG")) { static int n; if (n++ < 3) rt_log("ui11: scroll arrows page %d: rec %d scroll %d pitch %d rows %d view %d\n", (int)cui_rd32(m + 0x10),
            (int)cui_rd32(m + O(CUI_MENU_BEC)), (int)cui_rd32(m + O(CUI_MENU_BE4)), (int)cui_rd32(m + O(CUI_MENU_BF4)), (int)cui_rd32(m + O(CUI_MENU_BE8)), (int)cui_rd32(m + O(CUI_MENU_BF8))); }
        return 1;
    }
    /* their exits (ret / the tail calls to DrawItemDetail and DrawPlayerIconList): the game's value back */
    case 0x3fc0cc: case 0x40c078: case 0x40ce10: case 0x40ce34: case 0x40db40: case 0x40e7cc:
        if (addr == 0x3fc0cc && g_rw_menu) shop_relayout(g_rw_menu);
        if (addr == 0x3fc0cc && g_rows_saved != -1000 && g_rows_menu) {
            /* ResetWidget laid the page with our g: the list view height (+0xbf8, from the layout record) is no whole number of rows
             * (Item 240 / 21, Magic 192 / 21), so a row showed cut at the bottom edge and ScrollTo, which brings the cursor row to the
             * view's bottom, left one cut at the top (ORCH 12-13). The view ends after the last whole row: the clip (SetScissor reads it),
             * the scroll limits and ScrollTo all follow. A relayout in the touch look sets the game's value again. */
            int p = (int)cui_rd32(g_rows_menu + O(CUI_MENU_BF4)), h = (int)cui_rd32(g_rows_menu + O(CUI_MENU_BF8));
            if (p > 0 && h > p) cui_wr32(g_rows_menu + O(CUI_MENU_BF8), h / p * p);
        }
        if (g_rows_saved != -1000) { cui_wr32(cui_img(CUI_IMG_LIST_ROW_ADJ), g_rows_saved); g_rows_saved = -1000; g_rows_menu = 0; }
        return 1;
    /* SetTitleSceneSelectMode: JobsMenuButton ctor (this, 4, id, -1, label, x w5, y w6, w w7, h [sp]); y = 0x150 - n * 48 + k * 48 */
    case 0x3e0ba8: {
        g_title_built = ctrlui_active();
        g_title_n = 0;
        uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), ids = gc + O(CUI_GAME_1766C);
        const int id = (int)(int32_t)cui_hook_arg(c, 2);
        int n = gc ? (int)cui_rd32(gc + O(CUI_GAME_17654)) : 0, k, have = 0;
        if (n < 1 || n > 5) return 1;
        for (k = 0; k < n; k++) have |= (int)cui_rd32(ids + 4u * (uint32_t)k) == TITLE_ID_RIFTS;
        if (!have && n < 5 && (int)cui_rd32(ids + 4u * (uint32_t)(n - 1)) == 6 && !(test_getenv("FFD_TEST_TITLE_ROW") && *test_getenv("FFD_TEST_TITLE_ROW") == '0')) {
            cui_wr32(ids + 4u * (uint32_t)n, 6);
            cui_wr32(ids + 4u * (uint32_t)(n - 1), TITLE_ID_RIFTS);
            cui_wr32(gc + O(CUI_GAME_17654), ++n);
        }
        for (k = 0; k < n && (int)cui_rd32(ids + 4u * (uint32_t)k) != id; k++) {}
        if (k == n) return 1;
        /* in a run, "New Game" (id 0) begins the run: "Enter the rift", with a save of the run in the list "Start over"; "Load Game"
         * (id 1) reads "Continue your run", "Resume" (id 2) names what it resumes (owner 12-23). The same actions */
        int saved = 0;
        for (int j = 0; j < n; j++) { const int e = (int)cui_rd32(ids + 4u * (uint32_t)j); saved |= e == 1 || e == 2; }  /* Load Game, Resume */
        const int own = id == TITLE_ID_RIFTS ? 0 : !fj_lock_on() ? -1 : id == 0 ? 1 + saved : id == 1 ? 3 : id == 2 ? 4 + sl_on() : -1;  /* with limited saving it is not only the Quick Save: "Resume" */
        if (own >= 0) {
            static const char *const name[6] = {"Dimensional Rifts", "Enter the rift", "Start over", "Continue your run", "Resume Quick Save", "Resume"};  /* (the button copies it) */
#ifdef FFD_V113
            static gaddr label[6];
            const unsigned len = (unsigned)strlen(name[own]) + 1;
            if (!label[own] && (label[own] = g_data_alloc(len, 4)) != 0) for (unsigned i = 0; i < len; i++) gst8(label[own] + i, (uint8_t)name[own][i]);
            if (label[own]) cui_hook_set_arg(c, 4, label[own]);
#else
            cui_hook_set_arg(c, 4, (uint64_t)(uintptr_t)name[own]);
#endif
        }
        g_title_wider = !g_title_built && saved && fj_lock_on() ? TITLE_RUN_WIDER : 0;
        g_title_wide = g_title_built && saved && fj_lock_on() ? TITLE_RUN_WIDE : 0;
        if (!g_title_built) {
            if (g_title_wider) cui_hook_set_arg(c, 7, (uint32_t)(144 + g_title_wider));
            cui_hook_set_arg(c, 6, (uint32_t)(336 - (n - k) * title_pitch(n)));
            return 1;
        }
        g_title_n = n;
        cui_hook_set_arg(c, 5, (uint32_t)(320 - (TITLE_ITEM_W + g_title_wide) / 2));
        cui_hook_set_arg(c, 6, (uint32_t)(title_win_y(n) + TITLE_PAD + k * title_row(n)));
        cui_hook_set_arg(c, 7, (uint32_t)(TITLE_ITEM_W + g_title_wide));
#ifdef FFD_V113
        cui_hook_set_arg(c, 8, (uint32_t)title_row(n));
#else
        cui_wr32(cui_hook_sp(c), title_row(n));  /* h: the 9th argument, [sp] */
#endif
        return 1;
    }
    case 0x3e0bbc:  /* after the label colour store (str w24, [x22, #0x74]): white on the window */
        if (g_title_n) cui_wr32(cui_hook_reg(c, 22) + O(CUI_TBTN_74), (int32_t)0xffffffffu);
        return 1;
    /* TitleSceneDraw entry (x0 = GameClass): the logo position held centred and lifted for this draw (restored at the ret) */
    case 0x3db8f4: {
        /* controller_ui=auto flipped since the menu was built: the game builds it again (in the new look; the hand index stays), so the
         * touch look is the game's own title again and the controller look the compact one */
        if (g_title_built >= 0 && ctrlui_active() != g_title_built && cui_rd_ptr(cui_hook_arg(c, 0) + O(CUI_GAME_169E8))) {
            uint64_t a[1] = {cui_hook_arg(c, 0)};
            cui_call_nested(c, CUI_FN_TITLE_SELECT_MODE, 1, a);
        }
        if (!g_title_n) return 1;  /* the draw follows the menu as built (a look flip mid-title keeps it until the next build) */
        uint64_t p = cui_hook_arg(c, 0) + O(CUI_GAME_169F8);
        g_title_pos[0] = cui_rdf(p); g_title_pos[1] = cui_rdf(p + 4);
        cui_wrf(p, 0.0f); cui_wrf(p + 4, g_title_pos[1] - (float)title_lift(g_title_n));
        g_title_p = p; g_title_saved = 1;
        return 1;
    }
    case 0x3dc000:  /* TitleSceneDraw's ret: the game's own logo position back (its animation keeps running) */
        if (g_title_saved) { cui_wrf(g_title_p, g_title_pos[0]); cui_wrf(g_title_p + 4, g_title_pos[1]); g_title_saved = 0; }
        return 1;
    case 0x3db9e4:  /* the logo: MtxEfcCtrl::Draw(efc, gfx x1, 0) */
        if (g_title_n && !(test_getenv("FFD_TEST_TITLE_LOGO") && *test_getenv("FFD_TEST_TITLE_LOGO") == '0')) {
            g_logo_gfx = cui_hook_arg(c, 1);
            const float cy = (float)(TITLE_LOGO_MID - title_lift(g_title_n));
            float k = TITLE_LOGO_SCALE, up = 0.0f;
            /* the Japanese logo (FINAL FANTASY LEGENDS with its second title) is taller in the same sheet: 133 units above and 137 below the middle (the
             * English one: 122 and 124), no wider. ORCH 12-25: its own size, so that its top is not cut (about 14 px under the edge with five entries)
             * and it ends 8 px over the window */
            const int ja = font_language == 0;
            if (ja) { k = TITLE_LOGO_SCALE_JA; up = 0.4f; }
            /* in a Rift run the host puts a green sign with the run's name on the window's top edge (rifts_title.c sign: 12 % of the window's width high).
             * Nothing may cover the logo (owner): it ends 8 px (4.3 units) above the sign, smaller for that: about 87 % (Japanese 79 %). A run begins and
             * ends with a new start of the program, so the size never changes while the title is in view */
            if (g_title_run) {
                const float below = ja ? 137.3f : 124.0f;  /* the logo's lower end under its middle, at full size */
                k = ja ? 0.79f : 0.87f;
                up = 126.0f - 0.12f * (float)title_win_w() - 4.3f - below * k;  /* (the middle is at the window's top - 126) */
            }
            const char *t = test_getenv("FFD_TEST_TITLE_LOGO");  /* TEST: "<percent>[,<units down>]" */
            if (t && atoi(t) > 0) { k = (float)atoi(t) * 0.01f; if (strchr(t, ',')) up = (float)atof(strchr(t, ',') + 1); }
            cui_gfx_matrix(c, g_logo_gfx, 0, 0);
            cui_gfx_translate(c, g_logo_gfx, 320.0f * (1.0f - k), cy * (1.0f - k) + up);
            cui_gfx_scale(c, g_logo_gfx, k, k);
        }
        return 1;
    case 0x3db9e8:
        if (g_logo_gfx) { cui_gfx_matrix(c, g_logo_gfx, 2, 0); g_logo_gfx = 0; }
        return 1;
    /* 0.9.2 (owner 12-25): the copyright words in the middle of their plate, both looks. The game lays the plate out by its own measure of the
     * words, which is wider than the drawn letters: (C) and the words stood 15 px left of the plate's middle at 1280x720. The plate stays; the
     * image and the words are placed about its middle by the drawn width (known from the frame before; the first frame keeps the game's place) */
    case 0x3dbad8:  /* the plate's first FillRect(gfx, x w1, y, w w3, ...) */
        g_cp_mid2 = 2 * (int)(int32_t)cui_hook_arg(c, 1) + (int)(int32_t)cui_hook_arg(c, 3);
        return 1;
    case 0x3dbbb4: {  /* the (C) image: DrawUVData(anm, gfx, tex, 0xa8, vector3 &pos x4, ...) */
        const uint64_t pos = cui_hook_arg(c, 4);
        g_cp_x = pos ? cui_rdf(pos) : -1.0f;
        if (pos && g_cp_mid2 >= 0 && g_cp_ink > 1.0f && g_cp_img > 0 && g_cp_x > -700.0f && g_cp_x < 700.0f && !(test_getenv("FFD_TEST_TITLE_COPYRIGHT") && *test_getenv("FFD_TEST_TITLE_COPYRIGHT") == '0'))
            cui_wrf(pos, floorf((float)g_cp_mid2 * 0.5f - ((float)g_cp_img + g_cp_ink) * 0.5f + 0.5f));
        return 1;
    }
    case 0x3dbc14: {  /* the words: drawString(gc, str x1, x w2, y w3) */
        const int x = (int)(int32_t)cui_hook_arg(c, 2);
        if (g_cp_mid2 < 0 || g_cp_x < -700.0f || (test_getenv("FFD_TEST_TITLE_COPYRIGHT") && *test_getenv("FFD_TEST_TITLE_COPYRIGHT") == '0')) return 1;
        const int img = x - (int)g_cp_x;  /* the image's width + 2 */
        if (img > 0 && img < 64) g_cp_img = img;
        int mid;
        if (g_cp_ink > 1.0f && g_cp_img > 0) mid = (int)lroundf(floorf((float)g_cp_mid2 * 0.5f - ((float)g_cp_img + g_cp_ink) * 0.5f + 0.5f) + (float)g_cp_img + g_cp_ink * 0.5f);
        else { const int m = cui_str_width(c, cui_hook_arg(c, 1)); mid = x + (m > 0 ? m : 0) / 2; }
        cui_hook_set_arg(c, 2, (uint64_t)(uint32_t)mid);
        padui_centre_text(1); g_cp_tc = 1;
        return 1;
    }
    case 0x3dbc18:
        if (g_cp_tc) { g_cp_tc = 0; const float w = padui_centre_text(0); if (w > 1.0f && w < 640.0f) g_cp_ink = w; }
        g_cp_mid2 = -1;
        return 1;
    case 0x3dbddc: {  /* the menu's hand: DrawUVData(.., vector3 &pos x4, ..), x = the item's x - 16 + its little movement */
#ifdef FFD_V113  /* 1.1.3 0xbe610: its hand draw takes x and y by value, as whole numbers (r1, r2) */
        if (g_title_n) { const int x = (int)(int32_t)cui_hook_arg(c, 1); if (x > 0 && x < 640) cui_hook_set_arg(c, 1, (uint32_t)(x + (TITLE_HAND_DX10 + 5) / 10)); }
#else
        const uint64_t pos = cui_hook_arg(c, 4);
        if (g_title_n && pos) { const float x = cui_rdf(pos); if (x > 0.0f && x < 640.0f) cui_wrf(pos, x + (float)TITLE_HAND_DX10 * 0.1f); }
#endif
        return 1;
    }
    case 0x3db9c4:  /* the full-screen FillRect (gfx x0, 0, 0, 640, 384) with gfx+0x4ac = the fade-to-white colour: black instead */
        if (g_title_n) cui_wr32(cui_hook_arg(c, 0) + O(CUI_GFX_4AC), 0xff);
        return 1;
    /* ---- v0.1.5 main-menu party rows (owner, ORCH 12-14): no Change toggle in the controller look, every field at once (layout: cmdlay.c
     * mem_mid_x). GameClass::DrawMemberInfo(gc, member, anm, dx, dy, mode = MenuClass+0x5f0): records 1..4 (name, job, LV), then mode 0
     * = the HP / MP records 5..0xc or mode 1 = the JLV / AP records 0xd..0x15, then the portrait and the status icons. At the mode test
     * the HP / MP block is chosen; at the join after the blocks the JLV / AP records are drawn as the game's mode 1 does (JLV current,
     * "/" and max only while the job is not mastered, else "Master" 0x11 in yellow). */
    case 0x3ef4c0:  /* cbz w24 (1.1.3 cmp r0, #0): member x19, dx w20, dy w21 */
        g_mem_both = cmdlay_member_rows();
        if (!g_mem_both) return 1;
        cui_hook_set_reg(c, 24, 0);
        g_mem_member = cui_hook_reg(c, 19); g_mem_dx = (int32_t)cui_hook_reg(c, 20); g_mem_dy = (int32_t)cui_hook_reg(c, 21);
        return 1;
    case 0x3e88c8: {  /* finding 8: GameClass::DrawStringMultiLine with its block measured (y w19, height [sp] / 1.1.3 [sp+0x30], wrap width
                       * w25): the save scene's message (record 0x141, the only 244-wide multi-line text there) is centred with its Yes / No */
        portraits_low_block((int)(int32_t)cui_rd32(cui_hook_sp(c) + (cui_ptr_size == 4 ? 0x38 : 8)), (int)(int32_t)cui_rd32(cui_hook_sp(c) + (cui_ptr_size == 4 ? 0x34 : 4)));
        if (g_dlg_msg) {  /* owner finding 18b: DialogDraw's message (0x3dc1a0): the fitted window, the title, then the message moved */
            g_dlg_msg = 0;
            uint64_t sp = cui_hook_sp(c);
            int p4 = cui_ptr_size == 4, h = (int)(int32_t)cui_rd32(sp + (p4 ? 0x30 : 0)), tw = (int)(int32_t)cui_rd32(sp + (p4 ? 0x34 : 4));
            int lines = (int)(int32_t)cui_rd32(sp + (p4 ? 0x38 : 8)), titw = g_dlg_title ? cui_str_width(c, g_dlg_title) : 0;
            uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), gfx = gc ? cui_rd_ptr(gc + cui_off(CUI_GAME_172F8)) : 0;
            if (!gfx) return 1;
            if (h < 0 || h > 300 || lines < 0 || lines > 12 || tw < 0 || tw > 640) { dlg_game_window(c, gc, gfx); return 1; }  /* N1 */
            int win[4], my, ty;
            padui_dialog_layout(h, tw, lines, titw, win, &my, &ty);
            memcpy(g_dlg_win, win, sizeof win); g_dlg_arrow = padui_dialog_fit() == 2; padui_dialog_count(1);
            /* the message's registers first: on 1.1.3 the register map is set only around this case, and the nested draws below run other
             * hooked sites that reset it */
            cui_hook_set_reg(c, 19, (uint64_t)(uint32_t)my);
            cui_hook_set_reg(c, 23, (cui_hook_reg(c, 23) & ~(uint64_t)7) | 1);  /* every line centred by its drawn width (x w20 = 320) */
            g_svm_lines = lines;
            uint64_t a[7] = {gc, gfx, (uint64_t)(uint32_t)win[0], (uint64_t)(uint32_t)win[1], (uint64_t)(uint32_t)win[2], (uint64_t)(uint32_t)win[3], 0xff};
            cui_hook_set_sp(c, (sp - 0x80) & ~(uint64_t)15);  /* the nested calls' stack arguments below this frame (1.1.3 keeps y / flags in it) */
            cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
            if (g_dlg_title) {  /* drawn from the centre, left-anchored, and centred there by the renderer */
                uint64_t col[2] = {gc, 0xffffffffu};
                cui_call_nested(c, CUI_FN_SET_COLOR, 2, col);
                uint64_t t[4] = {gc, g_dlg_title, 320, (uint64_t)(uint32_t)ty};
                padui_centre_text(1);
                cui_call_nested(c, CUI_FN_DRAW_STRING, 4, t);
                padui_dialog_line(padui_centre_text(0));
            }
            cui_hook_set_sp(c, sp);
            return 1;
        }
        if ((int)(int32_t)cui_hook_reg(c, 25) != 244) return 1;
        int h = (int)(int32_t)cui_rd32(cui_hook_sp(c) + (cui_ptr_size == 4 ? 0x30 : 0));  /* the block height (1.1.3: [sp+0x30]) */
        int on, y = (int)(int32_t)cui_hook_reg(c, 19), ny = padui_save_msg(y, h, &on);
        if (!on) return 1;
        cui_hook_set_reg(c, 19, (uint64_t)(uint32_t)ny);
        /* every line centred on the window (owner): each line drawn from the window's centre (x w20: the record's left 396 + 111), left
         * anchored (w23 & 7 = 1), and the renderer centres its glyphs on that origin (gl1_text_centre, per line below): the game's own centre
         * anchor subtracts half a measure that runs ~0.65 units per glyph wider than the drawn text */
        cui_hook_set_reg(c, 20, (uint64_t)(uint32_t)padui_save_msg_x((int)(int32_t)cui_hook_reg(c, 20)));
        cui_hook_set_reg(c, 23, (cui_hook_reg(c, 23) & ~(uint64_t)7) | 1);
        g_svm_lines = (int)cui_rd32(cui_hook_sp(c) + (cui_ptr_size == 4 ? 0x38 : 8));
        return 1;
    }
    case 0x3ac788:  /* owner finding 18: JobsMenuButton::Draw's label DrawString(gc, gfx, str, x w3 = half the width, y, flags w5) (1.1.3 0x9e1e2):
                     * the popup's Yes / No drawn from the button's centre and centred there by the renderer, which gives its drawn width (padui dialog_yn_row) */
        g_dlg_tc = padui_dialog_lab_on() != 0;
        if (g_dlg_tc) { cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)padui_dialog_lab_x()); padui_centre_text(1); }  /* the game passes its own left x (half
                                                                                                               * the width - half its measure): the centre instead */
        else {
            const int x = padui_title_lab_x();  /* 0.9.2: the title's menu lines the same way, in both looks */
            if (test_getenv("FFD_LABEL_LOG")) padui_label_log(cui_cstr(cui_hook_arg(c, 2)), (int)(int32_t)cui_hook_arg(c, 3));
            if (x >= 0 && !(test_getenv("FFD_TEST_TITLE_CENTRE") && *test_getenv("FFD_TEST_TITLE_CENTRE") == '0')) { cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)x); padui_centre_text(1); g_title_tc = 1; }
        }
        return 1;
    case 0x3ac78c:  /* after it (1.1.3 0x9e1e6) */
        if (g_dlg_tc) { g_dlg_tc = 0; padui_dialog_ink(padui_centre_text(0)); }
        if (g_title_tc) { g_title_tc = 0; padui_centre_text(0); }
        return 1;
    case 0x40db14: case 0x407fc4:  /* owner finding 14: DrawMagic's title / DrawShopBg's shop name (record 0x14f, centred) DrawString(gc, str x1,
                                    * x w2, y w3, anchor w4) (1.1.3 0xe4876 / 0xe028c): in the title window */
        padui_title_pre(c, addr == 0x40db14 && portraits_rows_on() ? 0x99 : -1, 1, 2, 3, 4);
        return 1;
    case 0x40db18: case 0x407fc8:  /* after them (1.1.3 0xe487a / 0xe0290) */
        padui_title_post();
        return 1;
    case 0x3dc124:  /* owner finding 18b: DialogDraw's DrawWindow(gc, gfx, x w2, y w3, w, h, a) (1.1.3 0xbe888): the Yes / No popup's window is
                     * drawn at the message's measure instead (0x3e88c8), fitted to the text */
        g_dlg_title = 0; g_dlg_arrow = 0;
        if (padui_dialog_fit()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        return 1;
    case 0x3dc180:  /* its title drawString(gc, str x1, x w2, y w3) (1.1.3 0xbe8f0): drawn after the fitted window */
        if (padui_dialog_fit()) {
            g_dlg_title = cui_hook_arg(c, 1);
            g_dlg_tx = (int)(int32_t)cui_hook_arg(c, 2); g_dlg_ty = (int)(int32_t)cui_hook_arg(c, 3);
            cui_hook_set_arg(c, 2, (uint32_t)-2000);
        }
        return 1;
    case 0x3dc1a0:  /* its message DrawStringMultiLine (1.1.3 0xbe914) */
        g_dlg_msg = padui_dialog_fit();
        return 1;
    case 0x3dc20c: {  /* 0.9.3: its arrow, DrawUVData(.., vector3 &pos x4 = sp + 8, ..) (1.1.3 0xbe96e, sp + 0x2c) */
        if (!g_dlg_arrow) return 1;
        g_dlg_arrow = 0;
        const uint64_t pos = cui_hook_sp(c) + (cui_ptr_size == 4 ? 0x2c : 8);
        float x = cui_rdf(pos), y = cui_rdf(pos + 4);
        padui_dialog_arrow(g_dlg_win, &x, &y);
        cui_wrf(pos, x); cui_wrf(pos + 4, y);
        return 1;
    }
    case 0x3dc1a4: {  /* after it (1.1.3 0xbe918), Fable N1: DrawStringMultiLine left early (no font 0x3e8830, no lines 0x3e8874) without
                       * reaching 0x3e88c8: the game's window and title, and the flag no longer waits for the next multi-line text */
        padui_dialog_count(0);
        if (!g_dlg_msg) return 1;
        g_dlg_msg = 0;
        uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), gfx = gc ? cui_rd_ptr(gc + cui_off(CUI_GAME_172F8)) : 0;
        if (gfx) dlg_game_window(c, gc, gfx);
        return 1;
    }
    case 0x3e8900:  /* DrawStringMultiLine's per-line GameClass::DrawString (1.1.3 0xc7974): the save message's line, centred by the renderer */
        if (g_svm_lines > 0) padui_centre_text(1);
        if (portraits_low_on()) {  /* portraits: the bottom window's lines (M, 0.9.3) */
            /* the Ability page's line 3 is "Slots needed", the Job page's "Equip OK": a third line of text (Spanish) goes on after the second. The second is drawn empty and kept; the third
             * call draws both from the stack, below what the game has there (the sp goes back after it) */
            static char two[256];
            const int join = portraits_low_join(), y = (int)(int32_t)cui_hook_arg(c, 4);
            const uint64_t str = cui_hook_arg(c, 2);
            const size_t n = strlen(cui_cstr(str));
            if (join == 1) two[0] = 0;
            if (join == 1 && n < sizeof two / 2) { memcpy(two, cui_cstr(str), n); two[n] = ' '; two[n + 1] = 0; cui_hook_set_arg(c, 2, str + n); }
            if (join == 2 && two[0] && strlen(two) + n < sizeof two) {
                memcpy(two + strlen(two), cui_cstr(str), n + 1);
                const uint64_t sp = cui_hook_sp(c), buf = (sp - sizeof two - 0x20) & ~(uint64_t)15;
                for (size_t k = 0; k <= strlen(two); k++) cui_wr8(buf + k, (uint8_t)two[k]);
                for (int k = 0; k < 16; k += 4) cui_wr32(buf - 0x40 + (uint64_t)k, cui_rd32(sp + (uint64_t)k));  /* 1.1.3: y and the anchor are there */
                g_low_sp = sp;
                cui_hook_set_sp(c, buf - 0x40);
                cui_hook_set_arg(c, 2, buf);
            }
            cui_hook_set_arg(c, 4, (uint64_t)(uint32_t)portraits_low_line(y));
        }
        return 1;
    case 0x3e8904:  /* after it (1.1.3 0xc7978) */
        if (g_low_sp) { cui_hook_set_sp(c, g_low_sp); g_low_sp = 0; }
        portraits_low_line_end();
        if (g_svm_lines > 0) { padui_dialog_line(padui_centre_text(0)); g_svm_lines--; }
        return 1;
    case 0x3ef6b8: {  /* the join (cbz x23 / ldr r0, [sp, #0x24]) */
        if (!g_mem_both) return 1;
        g_mem_both = 0;
        uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
        if (!gfx || !g_mem_member) return 1;
        uint64_t q[3] = {gc + O(CUI_GAME_MENU), g_mem_member, cui_rd8(g_mem_member + 0x34)};  /* check_jobMaster(menu, member, job) */
        int master = (int)(cui_call_nested(c, CUI_FN_JOB_MASTER, 3, q) & 0xff) == 1;
        for (int id = 0xd; id <= 0x15; id++) {
            if (id >= 0xe && id <= 0x10 && master) continue;
            if (id == 0x11 && !master) continue;
            uint64_t col[2] = {gc, id == 0x11 ? 0xffff00ffu : 0xffffffffu};
            cui_call_nested(c, CUI_FN_SET_COLOR, 2, col);
            uint64_t a[5] = {gc, gfx, (uint64_t)id, (uint64_t)(uint32_t)g_mem_dx, (uint64_t)(uint32_t)g_mem_dy};
            cui_call_nested(c, CUI_FN_DRAW_LAYOUT, 5, a);
        }
        uint64_t w[2] = {gc, 0xffffffffu};
        cui_call_nested(c, CUI_FN_SET_COLOR, 2, w);
        return 1;
    }
    case 0x3dbd4c: {  /* MenuWidget::Draw(the title menu x0, gfx x1): the window behind the compact rows first */
        if (!g_title_n) return 1;
        uint64_t a[7] = {0, cui_hook_arg(c, 1), (uint64_t)(uint32_t)(320 - title_win_w() / 2), (uint64_t)(uint32_t)title_win_y(g_title_n), (uint64_t)(uint32_t)title_win_w(),
                         (uint64_t)(uint32_t)title_win_h(g_title_n), 0xff};
        a[0] = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));  /* the GameClass (g_myApplet) */
        cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
        return 1;
    }
    }
    return 0;
}
