/* THE MAGIC PAGE AROUND THE PORTRAITS (M, 0.9.3; ORCH's drawing 12-26, "the same tab from the start"). Only while portraits_rows_on() and on menu page 4;
 * otherwise nothing here acts and the page is the game's.
 *   top     as on the Ability page: the face, name, job, LV, HP and MP of the hero who casts, in every step (the game has them only in the first two)
 *   left    the kinds of magic, in every step; the hand is pale while the other one is in the spells or at the heroes
 *   right   the spells, two or three a line as the game counts them; when a spell is cast, the heroes in their place: face, name, HP, MP, ailment
 *   bottom  the description; the cost and the kind and level (with the spell's name while the heroes stand over the list)
 * DrawMagic draws the kinds only in its state 0 (MenuClass + 0x40: 0 kinds, 1 spells, 2 whom, 3 done) and the caster in 0 and 1: the two places where it reads
 * the state get the answer that draws them, and what it leaves out then (the spell's text, the heroes) is called at the end of that part. The keys, lists,
 * costs and the casting are the game's. The records' places are in portraits.c.
 * Hooks: ffdrecomp.py CTRLUI_PRE, block "the Magic page"; 1.1.3's sites in cui_eng113.c (DrawMagic 0xe3fec, DrawMagicHelp 0xe7384). */
#include "../gfx/gl1.h"
#include "runtime.h"
#include "cui_eng.h"
#include "cmdlay.h"
#include "portraits.h"
#include "testhooks.h"
#include "portpage.h"

#include <math.h>
#include <string.h>

#ifdef FFD_V113
#define magicpage_pre magicpage_pre113
#define ctrlui_ail_mine ctrlui_ail_mine113
#endif
int ctrlui_ail_mine(int pic, unsigned st);
uint64_t cmdlay_rec_string(int id);

/* fields only this page uses: GameClass: the spells' columns, the spell under the hand, the kinds' count, which of them the hero has as a command (a byte for each id), their ids by row; a spell's record: what it costs (1 MP, 2 HP) */
#ifdef FFD_V113
enum { GC_COLS = 0x1672c, GC_SPELLS = 0x16730, GC_SPELL = 0x16734, GC_KINDS = 0x32034, GC_KIND_HAVE = 0x32038, GC_KIND_LIST = 0x3203c, MG_COST = 0x10 };
#else
enum { GC_COLS = 0x17650, GC_SPELLS = 0x17654, GC_SPELL = 0x17658, GC_KINDS = 0x34430, GC_KIND_HAVE = 0x34438, GC_KIND_LIST = 0x34440, MG_COST = 0x18 };
#endif
enum { KIND_F_ABILITY = 5 };
enum { LINES = PT_AB_LINES, OFF = -2000 };
enum { KEY_LEFT_BITS = 0x10010, KEY_RIGHT_BITS = 0x40040 };  /* the game's key bits: the pad's and the old phone key's */

static uint64_t g_menu;
static int g_scroll = -1;      /* the spells' scroll, while the kinds are drawn with their own */
static int g_pitch = -1;       /* the heroes' step has no list of the page's own and the game leaves its line height 0: ours stands there while the kinds are drawn */
static int g_help;             /* DrawMagicHelp runs for this page */
static int g_name_end;         /* where the spell's name ends in the bottom window; 0 = it is not shown */
static int g_label_end;
static int g_fit, g_tint;

static int page_on(void) { return portraits_rows_on() && cmdlay_menu_mode() == 4; }
static int state(void) { return cmdlay_menu_state(); }
static int pitch(void) { return (int)cui_rd32(g_menu + O(CUI_MENU_BF4)); }
static int columns(uint64_t gc) { return (int)cui_rd32(gc + GC_COLS) == 3 ? 3 : 2; }
static int spell_x(int cols, int col) {
    static const int two[2] = PT_AB_COL_X, three[3] = PT_MG_COL3_X;
    return cols == 3 ? three[col % 3] : two[col & 1];
}
static int spell_room(int cols, int col) { return cols == 3 ? (col == 2 ? PT_MG_NAME3_LAST : PT_MG_NAME3) : PT_AB_NAME; }
/* the middle of line i of a list as it stands now */
static int line_mid(int i) { const int p = pitch(), s = (int)cui_rd32(g_menu + O(CUI_MENU_BE4)); return PT_AB_VIEW_Y + i * p - (p > 0 ? s % p : 0) + p / 2; }
static int spell_mid(int i) { return state() == 1 ? line_mid(i) : PT_AB_VIEW_Y + i * pitch() + pitch() / 2; }  /* (while a kind is picked the spells stand at their first line) */
static void fit_end(void) { if (g_fit) { gl1_text_fit_off(); g_fit = 0; } }

/* the touch cells and the list's view, at every draw: ResetWidget lays the game's own whenever the step changes */
static void zones(uint64_t gc) {
    const uint64_t m = g_menu, t = m + O(CUI_MENU_ZONES);
    const int p = pitch(), st = state(), cols = st == 1 ? columns(gc) : 1, n = (int)cui_rd32(gc + (st == 1 ? GC_SPELLS : GC_KINDS));
    if (p <= 0 || st > 1) return;
    cui_wr32(m + O(CUI_MENU_BF0), PT_AB_VIEW_Y);
    const int s = (int)cui_rd32(m + O(CUI_MENU_BE4)), first = s / p * cols, lines = LINES + (s % p != 0);
    int have = 0;
    for (int e = 0; e < 32; e++) {
        const uint64_t w = t + O(CUI_ZONE_STRIDE) * (uint64_t)e;
        const int id = (int)cui_rd32(w);
        if (id >= 20000 && id < 20100) { have = 1; cui_wr32(w, 0); }
    }
    for (int k = 0, e = 0; have && k < lines * cols && (first + k < n || !k); k++) {  /* (one cell stays when there is no spell: the page's cells are never all gone) */
        while (e < 32 && cui_rd32(t + O(CUI_ZONE_STRIDE) * (uint64_t)e)) e++;
        if (e == 32) break;
        const uint64_t w = t + O(CUI_ZONE_STRIDE) * (uint64_t)e;
        const int x = st == 1 ? spell_x(cols, k % cols) - PT_AB_CELL_LEFT : 2, cw = st == 0 ? PT_AB_LEFT_W - 4 : cols == 3 ? PT_MG_CELL3_W : PT_AB_CELL_W;
        cui_wr32(w, 20000 + k); cui_wr32(w + 4, x); cui_wr32(w + 8, PT_AB_VIEW_Y + k / cols * p); cui_wr32(w + 12, cw); cui_wr32(w + 16, p); cui_wr32(w + 20, 8);
    }
}

/* the heroes: the list of the game's widget (MenuClass + CUI_MENU_C18) and its rows take their places in the right window, so what is drawn and what is
 * touched agree; the game's own height and rows come back when the page is not this one any more (its x: ctrlui_hooks.c tp_layout) */
static void heroes(int on) {
    static uint64_t list;
    static float own[4];
    static const int box[4] = PT_AB_LIST_BOX, f[4] = {CUI_ITEM_2C, CUI_ITEM_30, CUI_ITEM_34, CUI_ITEM_4C};
    const float want[3] = {(float)(box[1] + PT_MG_ROWS_Y), (float)(box[2] - 4), (float)(5 * PT_MG_ROW_H)};
    const uint64_t w = cui_rd_ptr(g_menu + O(CUI_MENU_C18));
    if (!w) { list = 0; return; }
    for (uint64_t node = cui_rd_ptr(w + O(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        const uint64_t it = cui_rd_ptr(node + O(CUI_NODE_ITEM)), vt = it ? cui_rd_ptr(it) : 0;
        if (!vt || cui_rd_ptr(vt + O(CUI_VT_TOUCHDOWN)) != cui_img(CUI_IMG_TD_ITEMLIST)) continue;
        const int mine = it == list && cui_rdf(it + O(CUI_ITEM_30)) == want[1];  /* (a new list can have an old one's address: its width is the game's then) */
        if (on == mine) return;
        const uint64_t arr = cui_rd_ptr(it + O(CUI_ITEM_B0));
        const int n = arr ? (int)cui_rd32(it + O(CUI_ITEM_AC)) : 0;
        if (on) for (int i = 0; i < 4; i++) own[i] = cui_rdf(it + O(f[i]));
        for (int i = 0; i < 4; i++) cui_wrf(it + O(f[i]), !on ? own[i] : i == 3 ? own[3] / PT_MG_GAME_ROW_H * PT_MG_ROW_H : want[i]);  /* (the last: all rows' height) */
        cui_wrf(it + O(CUI_ITEM_54), 0);  /* its scroll */
        for (int i = 0; i < n && i < 8; i++) {
            const uint64_t r = cui_rd_ptr(arr + cui_ptr_size * (uint64_t)i);
            if (!r) continue;
            cui_wrf(r + O(CUI_ITEM_2C), (float)(i * (on ? PT_MG_ROW_H : PT_MG_GAME_ROW_H)));
            cui_wrf(r + O(CUI_ITEM_30), on ? want[1] : own[1]); cui_wrf(r + O(CUI_ITEM_34), on ? PT_MG_ROW_H : PT_MG_GAME_ROW_H);
        }
        list = on ? it : 0;
        if (test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: magic: the heroes' list %s (own y %.0f, %.0f x %.0f, all %.0f)\n", on ? "moved" : "put back", own[0], own[1], own[2], own[3]);
        return;
    }
}

static void moves_log(uint64_t gc) {  /* TEST FFD_PORTRAITS_LOG: every move of the hands and every state, for the check of all keys and touches */
    static int on = -1, was[8];
    if (on < 0) on = test_getenv("FFD_PORTRAITS_LOG") != NULL;
    const uint64_t m = g_menu;
    const int now[8] = {(int)cui_rd32(m + 0x38), state(), (int)cui_rd32(m + O(CUI_MENU_28)), (int)cui_rd32(gc + GC_KINDS), (int)cui_rd32(gc + GC_SPELL), (int)cui_rd32(gc + GC_SPELLS),
                        (int)cui_rd32(m + O(CUI_MENU_30)) * 10 + (int)cui_rd32(m + O(CUI_MENU_2B4)), (int)cui_rd32(m + O(CUI_MENU_BE4))};
    if (!on || !memcmp(now, was, sizeof now)) return;
    memcpy(was, now, sizeof now);
    rt_log("portraits: magic: hero %d state %d kind %d of %d, spell %d of %d in %d, whom %d all %d, scroll %d\n", now[0], now[1], now[2], now[3], now[4], now[5], columns(gc), now[6] / 10, now[6] % 10, now[7]);
}

/* what the game leaves out when it draws the kinds: the spell's text and, in the last step, the heroes */
/* the small figures: the game draws a member's figure through its animation object, whose own scale (x, y) is set for that one draw */
#ifdef FFD_V113
enum { ANM_SCALE = 0x54 };
#else
enum { ANM_SCALE = 0x68 };
#endif
static struct { uint64_t at; float x, y; } g_fig[8];
static int g_figs;
static void fig_small(uint64_t anm) {
    if (anm <= 0x10000 || g_figs == 8) return;
    const uint64_t at = anm + ANM_SCALE;
    g_fig[g_figs].at = at; g_fig[g_figs].x = cui_rdf(at); g_fig[g_figs].y = cui_rdf(at + 4);
    cui_wrf(at, g_fig[g_figs].x * PT_MG_FIG_SCALE); cui_wrf(at + 4, g_fig[g_figs].y * PT_MG_FIG_SCALE);
    g_figs++;
}
static void figs_back(void) { while (g_figs) { g_figs--; cui_wrf(g_fig[g_figs].at, g_fig[g_figs].x); cui_wrf(g_fig[g_figs].at + 4, g_fig[g_figs].y); } }
static void rest_draw(cui_hook_t c) {
    const uint64_t gc = game_of(), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
    if (!gfx) return;
    const int at = (int)cui_rd32(gc + GC_SPELL), n = (int)cui_rd32(gc + GC_SPELLS);
    const uint64_t spell = at >= 0 && at < n ? cui_rd32(gc + O(CUI_GAME_1766C) + 4u * (uint32_t)at) & 0xffffffffu : 0;
    uint64_t a[6] = {g_menu, gfx, spell, 0, 0, 0};
    g_help = 1; g_name_end = 0;
    if (spell) call(c, CUI_FN_MAGIC_HELP, 5, a);
    g_help = 0;
    if (g_tint) { gl1_text_fit_off(); g_tint = 0; }
    if (state() < 2) return;
    a[2] = 0; a[5] = (int)cui_rd32(g_menu + O(CUI_MENU_2B4)) == 1;
    portraits_cast_rows(1);
    call(c, CUI_FN_USE_SELECT_DRAW, 6, a);
    figs_back();
    portraits_cast_rows(0);
}
static void tint(int on) {
    static const float rgb[3] = {PT_LABEL_RGB};
    if (g_tint) gl1_text_fit_off();
    if (on) { gl1_text_fit(1, 1, 0); gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255); }
    g_tint = on;
}

/* is the kind on this row of the list one of the hero's commands in battle now? The game's own answer: CreateMemberMenuCommand marks the kinds the job and the
 * set abilities give (that was the "E"). F-Ability never has the mark, its ability has no levels, but whoever knows one always has the command
 * (SetMemberPassiveAbility), so it is usable whenever it is listed. The same in 1.1.3 (0xc54c0, 0xc5a2c) */
static int kind_usable(uint64_t gc, int row) {
    const uint64_t list = gc ? cui_rd_ptr(gc + GC_KIND_LIST) : 0, have = gc ? cui_rd_ptr(gc + GC_KIND_HAVE) : 0;
    const uint64_t m = gc + O(CUI_GAME_MENU);
    const int p = list && have ? (int)cui_rd32(m + O(CUI_MENU_BF4)) : 0, i = p > 0 ? row + (int)cui_rd32(m + O(CUI_MENU_BE4)) / p : -1;
    if (i < 0 || i >= (int)cui_rd32(gc + GC_KINDS)) return 1;
    const uint32_t id = cui_rd32(list + 4u * (uint32_t)i);
    static int log = -1;
    if (log < 0) log = test_getenv("FFD_KINDS_LOG") != NULL;
    if (log) rt_log("kinds: %d of %d id %u have %d\n", i, (int)cui_rd32(gc + GC_KINDS), id, (int)cui_rd8(have + id));  /* TEST */
    return id == KIND_F_ABILITY || cui_rd8(have + id) != 0;
}

int magicpage_pre(cui_hook_t c, uint64_t addr) {
    switch (addr) {
    case 0x3ff6cc:  /* MagicFunc, "whom", with the portraits or without: KeyTrigger(gc, X or Left or Right) turns one hero <-> all over, for a spell that can go to all. Owner
                     * 12-26: Right = all of them (a second Right does not take it back), Left = back to the one hero; X goes on turning it over, Up / Down take all back */
        cui_hook_set_arg(c, 1, cui_hook_arg(c, 1) & ~(uint64_t)((int)cui_rd32(game_of() + O(CUI_GAME_MENU) + O(CUI_MENU_2B4)) == 1 ? KEY_RIGHT_BITS : KEY_LEFT_BITS));
        return 1;
    case 0x40d028: {  /* DrawMagic: DrawWidget(menu, gfx), after the page's windows */
        g_menu = cui_hook_arg(c, 0);
        const uint64_t gc = game_of(), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
        g_scroll = g_pitch = -1;
        portraits_cast_rows(0);
        heroes(page_on() && state() >= 2);
        if (gfx) moves_log(gc);
        if (!page_on() || !gfx) return 1;
        zones(gc);
        if (state() >= 2) {  /* the bottom window: the game has the spell's text in another one then */
            static const int b[4] = PT_AB_LOW_BOX;
            uint64_t a[7] = {gc, gfx, U32(b[0]), U32(b[1]), U32(b[2]), U32(b[3]), 0xff};
            call(c, CUI_FN_DRAW_WINDOW, 7, a);
        }
        return 1;
    }
    case 0x40d034:  /* .. `state <= 1`: the caster and the spells: always (the spells' texts go off the screen when the heroes are there) */
        if (page_on() && (int)(int32_t)cui_hook_reg(c, 8) > 1) {
            cui_hook_set_reg(c, 8, 1);
            g_pitch = pitch();
            cui_wr32(g_menu + O(CUI_MENU_BF4), (int)PT_AB_STEP);
        }
        return 1;
    case 0x40d0fc:  /* .. the spells' window, once more: DrawWindow(gc, x w1, ..) */
        if (page_on() && state() >= 2) cui_hook_set_arg(c, 1, U32(OFF));
        return 1;
    case 0x40d2b0: case 0x40d334: case 0x40d36c: {  /* .. a spell's sign DrawIcon(.., x s0, y s1), its name DrawString(gc, str, x w2, y w3), the hand DrawCursor(gc, x w1, y w2) */
        if (!page_on()) return 0;
        const int cols = columns(game_of()), i = (int)(int32_t)cui_hook_reg(c, 28), x = state() >= 2 ? OFF : spell_x(cols, i % cols), y = spell_mid(i / cols);
        if (addr == 0x40d2b0) { cui_hook_set_argf(c, 0, (float)x); cui_hook_set_argf(c, 1, (float)y); }
        else if (addr == 0x40d334) {
            fit_end();
            cui_hook_set_arg(c, 2, U32(x + PT_MG_NAME_DX)); cui_hook_set_arg(c, 3, U32(y));
            g_fit = name_fit(c, cui_hook_arg(c, 1), spell_room(cols, i % cols));
        } else { cui_hook_set_arg(c, 1, U32(state() == 1 ? x - PT_AB_HAND_DX : OFF)); cui_hook_set_arg(c, 2, U32(y - 15)); }
        return 1;
    }
    case 0x40d338:  /* .. after the name */
        fit_end();
        return 1;
    case 0x40d3bc:  /* .. `state == 0`: the kinds: always */
        if (page_on()) cui_hook_set_reg(c, 8, 0);
        return 1;
    case 0x40d670: {  /* .. the dark layer over the spells: FillRect(gc, x w1, y w2, w w3, h w4) (then ctrlui_hooks.c's rule: grey text) */
        if (!page_on()) return 0;
        static const int b[4] = PT_AB_LIST_BOX;
        if (state() > 0) { cui_hook_set_arg(c, 1, U32(OFF)); return 1; }
        cui_hook_set_arg(c, 1, U32(b[0] + 2)); cui_hook_set_arg(c, 2, U32(b[1] + 2)); cui_hook_set_arg(c, 3, U32(b[2] - 4)); cui_hook_set_arg(c, 4, U32(b[3] - 4));
        return 0;
    }
    case 0x40d710: {  /* .. the kinds' view: SetScissor(gfx, 0, y, 640, h): from here on their own scroll */
        if (!page_on() || state() == 0) return 1;
        const int p = pitch(), at = (int)cui_rd32(g_menu + O(CUI_MENU_28));
        g_scroll = (int)cui_rd32(g_menu + O(CUI_MENU_BE4));
        cui_wr32(g_menu + O(CUI_MENU_BE4), at >= LINES ? (at - LINES + 1) * p : 0);
        cui_hook_set_arg(c, 2, U32(PT_AB_VIEW_Y)); cui_hook_set_arg(c, 4, U32(LINES * p));
        return 1;
    }
    /* a kind's row, on this page and on the game's own in the controller look (owner 12-26, "Yes, gray"): no "E" any more; the names of the kinds the hero
     * can't use, not even in battle, are grey. Which kinds there are, their order and what opens stay the game's. The touch look keeps the game's "E" */
    case 0x40d950:  /* .. the "E": DrawIcon(gc, gfx, .., x s0, y s1, ..), just before the name of a kind the hero has as a command */
        if (!ctrlui_active()) return 0;
        cui_hook_set_argf(c, 0, (float)OFF);
        return 1;
    case 0x40d8a4: {  /* .. its name: DrawString(gc, str, x w2, y w3, ..); the game's own page has its fit from textfit.c by now */
        if (!ctrlui_active()) return 0;
        const int row = (int)(int32_t)cui_hook_reg(c, 20);
        if (page_on()) {
            cui_hook_set_arg(c, 2, U32(PT_MG_KIND_X)); cui_hook_set_arg(c, 3, U32(line_mid(row)));
            const int w = cui_hook_arg(c, 1) ? cui_str_width(c, cui_hook_arg(c, 1)) : 0;
            if (w > PT_MG_KIND_ROOM) {  /* a long name is narrower, but never lower than three quarters (Spanish "Artes marciales de combate"; textfit.c has the same rule) */
                const float s = (float)PT_MG_KIND_ROOM / (float)w;
                gl1_text_fit(s, s > 0.75f ? s : 0.75f, 0);
                g_fit = 1;
            }
        }
        if (!kind_usable(game_of(), row)) { gl1_text_tint(128 / 255.0f, 128 / 255.0f, 128 / 255.0f); g_fit = 1; }  /* the grey of the spells: 0x808080 */
        return page_on();
    }
    case 0x40d8a8:  /* .. after it */
        fit_end();
        return page_on();
    case 0x40d9ac:  /* .. the hand at the kinds: DrawCursor(gc, x w1, y w2, w3, alpha w4, ..): pale when it waits */
        if (!page_on()) return 0;
        { const int p = pitch(), s = (int)cui_rd32(g_menu + O(CUI_MENU_BE4));
          cui_hook_set_arg(c, 1, U32(PT_MG_KIND_X - PT_AB_HAND_DX)); cui_hook_set_arg(c, 2, U32(PT_AB_VIEW_Y + (int)cui_rd32(g_menu + O(CUI_MENU_28)) * p - s + p / 2 - 15)); }
        if (state() > 0) cui_hook_set_arg(c, 4, PT_MG_PALE);
        return 1;
    case 0x40da68: {  /* .. what a kind is: DrawStringMultiLine(gc, str, x w2, y w3, anchor, width); in the other steps the spell's text (and the heroes) */
        if (!page_on()) return 1;
        if (g_scroll >= 0) { cui_wr32(g_menu + O(CUI_MENU_BE4), g_scroll); g_scroll = -1; }
        if (g_pitch >= 0) { cui_wr32(g_menu + O(CUI_MENU_BF4), g_pitch); g_pitch = -1; }
        if (state() > 0) { rest_draw(c); cui_hook_set_arg(c, 3, U32(OFF)); return 1; }
        cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); low_text(c, 1);
        return 1;
    }
    /* DrawMagicHelp(menu, gfx, spell, 0, 0): all DrawString(gc, str, x w2, y w3, anchor w4) */
    case 0x410d8c:  /* the spell's name: in the list and with the heroes over it alike, so that its kind stays in one place (ORCH 12-26) */
        if (!g_help) return 1;
        tint(0);
        cui_hook_set_arg(c, 2, U32(PT_MG_INFO_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3));
        g_name_end = PT_MG_INFO_X + cui_str_width(c, cui_hook_arg(c, 1)) + PT_MG_INFO_GAP;
        return 1;
    case 0x410ef0: case 0x410e70: case 0x410e98: {  /* its kind and level (x + 0x154); the two things a fusion is made of (0x1b8 right-aligned, 0x1cc between, 0x1e0) */
        if (!g_help) return 1;
        const int x = (int)(int32_t)cui_hook_arg(c, 2), fus = x != 0x154;
        tint(!fus);
        cui_hook_set_arg(c, 2, U32(fus ? x + PT_MG_FUSION_DX : g_name_end ? g_name_end : PT_MG_INFO_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3));
        return 1;
    }
    case 0x410f68: {  /* the cost's label ("MP req."): "MP", or "HP" */
        if (!g_help) return 1;
        const uint64_t rec = cui_hook_reg(c, 21), s = rec > 0x10000 ? cmdlay_rec_string(cui_rd8(rec + MG_COST) == 2 ? 0x1b : 0x1f) : 0;
        tint(1);
        if (s) cui_hook_set_arg(c, 1, s);
        g_label_end = PT_AB_LOW_X + cui_str_width(c, cui_hook_arg(c, 1));
        cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3));
        return 1;
    }
    case 0x410f90:  /* the cost: its right edge */
        if (!g_help) return 1;
        tint(0);
        cui_hook_set_arg(c, 2, U32(PT_MG_COST_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3));
        return 1;
    case 0x410fb0:  /* the description: DrawStringMultiLine(gc, str, x w2, y w3, ..) */
        if (!g_help) return 1;
        tint(0);
        cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); low_text(c, 0);
        return 1;
    /* DrawMemberInfoSub2(gc, member x20, ..), a hero's row: its records are placed by portraits.c */
    case 0x3efdcc: {  /* the figure: DrawLayoutData(gc, gfx, 0x23, dx w3, dy w4): the face */
        const int item = portraits_item_pick();  /* the Item page's heroes ("use it on whom"): the game's rows, only the face stands in the figure's place */
        if (!item && !portraits_cast_rows(-1)) return 1;
        const uint64_t mem = cui_hook_reg(c, 20);
        if (mem <= 0x10000) return 1;
        int ko, low;
        const int id = page_state(mem, &ko, &low);
        if (item) {
            if (portraits_crop_on() ? portraits_crop_face(id, ko, low, PT_PX_IT_MID, PT_PX_IT_MID_Y, PT_AT_ITEM)
                                     : portraits_face_at(id, ko, low, PT_IT_FACE_X, PT_IT_FACE_MID + PT_HD_IT_DY / 1.875f + portraits_font_dy(PT_AT_ITEM), PT_IT_FACE_PX)) cui_hook_set_arg(c, 4, U32(OFF));
            return 1;
        }
        if (!(portraits_crop_on() ? portraits_crop_face(id, ko, low, PT_PX_CAST_MID / 1.875f + PT_AB_FACE_X - (float)PT_MG_ROW_X, PT_PX_CAST_MID_Y, PT_AT_CAST)
                                   : portraits_face_at(id, ko, low, PT_MG_FACE_LEFT_PX / 1.875f + PT_AB_FACE_X - (float)PT_MG_ROW_X, PT_MG_ROW_H / 2 + PT_HD_CAST_DY / 1.875f + portraits_font_dy(PT_AT_CAST), PT_MG_FACE_PX))) {  /* no face: the figure */
#ifdef FFD_V113
            fig_small(cui_rd32(cui_hook_sp(c) + 0x18));
#else
            fig_small(cui_hook_reg(c, 23));
#endif
            cui_hook_set_arg(c, 4, U32((int32_t)cui_hook_arg(c, 4) + PT_MG_FIG_DY));
            return 1;
        }
        cui_hook_set_arg(c, 4, U32(OFF));
        return 1;
    }
    case 0x3efe64: {  /* .. an ailment sign, as in the top window (abilpage.c): one at a time */
        const int item = portraits_item_pick();
        if (!item && !portraits_cast_rows(-1)) return 1;
#ifdef FFD_V113
        enum { SX = 0x3c, SY = 0x40 };
        const uint64_t mem = cui_hook_reg(c, 20) > MEM_ERR ? cui_hook_reg(c, 20) - MEM_ERR : 0;
#else
        enum { SX = 8, SY = 0xc };
        const uint64_t mem = cui_hook_reg(c, 20);
#endif
        const int mine = mem ? ctrlui_ail_mine((int)(int32_t)cui_hook_arg(c, 3) - 0x34, cui_rd8(mem + MEM_ERR)) : 0;
        const uint64_t sp = cui_hook_sp(c);
        if (item && test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: item sign %d at %.1f, %.1f\n", (int)(int32_t)cui_hook_arg(c, 3) - 0x34, cui_rdf(sp + SX), cui_rdf(sp + SY));
        cui_wrf(sp + SX, item ? PT_IT_AIL_X + (portraits_crop_on() ? PT_PX_IT_TEXT_DX : 0) : PT_MG_AIL_X); cui_wrf(sp + SY, !mine ? (float)OFF : item ? PT_IT_AIL_Y : PT_MG_AIL_Y);
        return 1;
    }
    }
    return 0;
}
