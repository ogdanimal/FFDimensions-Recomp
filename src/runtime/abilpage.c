/* THE ABILITY PAGE AROUND THE PORTRAITS (M, 0.9.3; the owner's "Yes, like this" 12-26, ORCH's drawing and decisions, B's reading). In the controller
 * look, on menu page 2: with portraits, and without them (owner 12-26, "Yes, like this") with the game's figure in the face's place; the touch look has the game's page.
 *   top     as on the Job page (portraits.c places the records 0x17 .. 0x22, the window 0x86 and the title 0x89; here: the face and the ailment sign)
 *   left    one window: the job's fixed abilities, a thin line, the player's slots (an ability of size 2 keeps two rows). The game draws two boxes from
 *           literals, with a function the status page shares: its calls are moved off the screen, the rows are drawn by the game's own row draw at our places
 *   right   the list in TWO columns, read line by line. The game's list machinery stays: MenuClass + 0xbfc is its number of columns (the shop's sell list
 *           has 2), so a touched cell is id + 2 * the first line; the scroll is in lines, the pitch is the one ctrlui_w.c's rows_g gives (+ 0xbf4)
 *   bottom  the description and "Slots needed"
 * Hooks: ffdrecomp.py CTRLUI_PRE, block "the Ability page"; 1.1.3's sites in cui_eng113.c. */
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
#define abilpage_pre abilpage_pre113
#define abilpage_job_level abilpage_job_level113
#define ctrlui_ail_mine ctrlui_ail_mine113
#endif
int ctrlui_active(void);

/* a member's record and an ability's (B; the member's fields are the same in both versions) */
enum { MEM_NFIX = 0x2f4, MEM_FIX = 0x2f6, MEM_NOWN = 0x302, MEM_OWN = 0x304 };
#ifdef FFD_V113
enum { AB_SIZE = 8 };
#else
enum { AB_SIZE = 0x10 };
#endif

/* game units; a DrawString's x = px / 1.875 - 21.3, the middle of its line y = px / 1.875 - 16 (measured) */
enum { ROWS = PT_AB_LINES, CELLS = 2 * (ROWS + 1) };  /* cells drawn and touched: one line more than fits, for a list between two lines */
static const int k_col[2] = PT_AB_COL_X;
#define FIG_OWN_X_PX 258.5f  /* the middle of the game's figure on this page where its record puts it (measured) */
#define FIG_OWN_Y_PX 126.0f

static uint64_t g_menu, g_mem;  /* the page's draw: MenuClass, the member shown */
static int g_k;                 /* the list loop's cell */
static int g_total = -1;        /* MoveWidget runs with lines in the list's count: the count to put back */
static uint64_t g_total_menu;
static int g_pick = -1;         /* where a key leads in the list; -1 = no key */
static int g_fit;               /* gl1_text_fit is on for a list name */
static int g_lab_end;           /* where the words "Slots needed" end */

static int page_on(void) { return portraits_rows_on() && cmdlay_menu_mode() == 2; }
static int top_on(void) { return page_on() || (portraits_rows_on() && cmdlay_menu_mode() == 4); }  /* the Magic page has the same top window */
/* the Job page's top window: the hero's level, by DrawMemberInfoSub's own two records (the page has set the member); placed by portraits.c */
void abilpage_job_level(cui_hook_t c, int slide) {
    const uint64_t gc = game_of(), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
    if (!gfx) return;
    const uint64_t col[2] = {gc, 0xffffffffu};
    call(c, CUI_FN_SET_COLOR, 2, col);
    for (int id = 0x19; id <= 0x1a; id++) { const uint64_t a[5] = {gc, gfx, (uint64_t)id, U32(slide), 0}; call(c, CUI_FN_DRAW_LAYOUT, 5, a); }
}

/* ---- the left window's rows: n1 fixed ones, then n2 of the player's; all the same height, 25 units (the list's own) or less when they would not fit */
static int left_rows(int *n1, int *n2) {
    *n1 = s16(g_mem + MEM_NFIX); *n2 = s16(g_mem + MEM_NOWN);
    *n1 = *n1 < 0 ? 0 : *n1 > 6 ? 6 : *n1;  /* the member's record has room for six ids of each kind; left_step packs the rows closer when there are many */
    *n2 = *n2 < 0 ? 0 : *n2 > 6 ? 6 : *n2;
    return *n1 + *n2;
}
static float left_step(int rows) { const float most = PT_AB_LEFT_ROOM; return rows > 0 && most / (float)rows < PT_AB_STEP ? most / (float)rows : PT_AB_STEP; }
static float left_mid(float row, float step) { return PT_AB_ROW0 + row * step; }
static int slot_size(cui_hook_t c, uint64_t gc, int id, uint64_t *rec) {
    *rec = 0;
    if (id < 1) return 1;
    uint64_t a[2] = {gc, U32(id)};
    *rec = call(c, CUI_FN_PASSIVE_DATA, 2, a);
    const int s = *rec ? (int)cui_rd8(*rec + AB_SIZE) : 1;
    return s < 1 ? 1 : s > 6 ? 6 : s;
}

/* the rows (after the game drew its own ones off the screen: its font size is set then) */
static void left_draw(cui_hook_t c) {
    const uint64_t gc = game_of(), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
    int n1, n2;
    const int rows = gfx && g_mem ? left_rows(&n1, &n2) : 0;
    if (!rows) return;
    const float st = left_step(rows);
    for (int i = 0; i < n1 + n2; ) {
        const int own = i >= n1, id = s16(g_mem + (own ? MEM_OWN + 2u * (uint32_t)(i - n1) : MEM_FIX + 2u * (uint32_t)i));
        uint64_t rec;
        const int size = own ? slot_size(c, gc, id, &rec) : (slot_size(c, gc, id, &rec), 1);
        const int y = (int)lroundf(left_mid((float)i + (float)(size - 1) / 2, st));
        uint64_t a[7] = {g_menu, gfx, rec, U32(PT_AB_LEFT_X), U32(y), own ? 0xffffffffu : 0xffcc00ffu, 0x11};
        const int fit = name_fit(c, rec ? cui_rd_ptr(rec) : 0, PT_AB_LEFT_NAME);
        call(c, CUI_FN_ABILITY_DRAW, 7, a);
        if (fit) gl1_text_fit_off();
        i += size;
    }
    if (n1 && n2 && portraits_white()) {  /* the line between the two kinds (a host picture's place on this page: portraits.h) */
        static const float rgb[3] = {PT_ST_LINE_RGB};
        gl1_host_quad(portraits_white(), PT_AB_LINE_X0 / 1.875f + PT_AB_HOST_X, left_mid((float)n1 - 0.5f, st) + 16 + PT_AB_HOST_Y - 0.5f, (PT_AB_LINE_X1 - PT_AB_LINE_X0) / 1.875f, 2 / 1.875f, rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1);
    }
}

/* ---- the list */
static int lines_of(int n) { return (n + 1) / 2; }
static void scroll_clamp(uint64_t m, int show) {  /* show: the line under the hand comes into view */
    const int p = (int)cui_rd32(m + O(CUI_MENU_BF4)), v = (int)cui_rd32(m + O(CUI_MENU_BF8)), was = (int)cui_rd32(m + O(CUI_MENU_BE4));
    const int most = p * lines_of((int)cui_rd32(m + O(CUI_MENU_BE8))) - v, line = (int)cui_rd32(m + 0x2c) / 2;
    int s = was;
    if (show && p * (line + 1) - v > s) s = p * (line + 1) - v;
    if (show && p * line < s) s = p * line;
    if (s > most) s = most;
    if (s < 0) s = 0;
    if (s != was) cui_wr32(m + O(CUI_MENU_BE4), s);
}
/* the page's touch cells and the list's numbers, at every draw: ResetWidget lays the game's own ones whenever the page's state changes */
static void zones(cui_hook_t c) {
    const uint64_t m = g_menu, t = m + O(CUI_MENU_ZONES), gc = game_of();
    const int p = (int)cui_rd32(m + O(CUI_MENU_BF4)), n = (int)cui_rd32(m + O(CUI_MENU_BE8)), state = cmdlay_menu_state();
    if (p <= 0) return;
    const int fresh = (int)cui_rd32(m + O(CUI_MENU_BFC)) != 2;
    cui_wr32(m + O(CUI_MENU_BFC), 2);
    cui_wr32(m + O(CUI_MENU_BF0), PT_AB_VIEW_Y);
    scroll_clamp(m, fresh);
    const int first = (int)cui_rd32(m + O(CUI_MENU_BE4)) / p * 2;
    int n1, n2, have = 0;
    const int rows = left_rows(&n1, &n2);
    const float st = left_step(rows);
    for (int e = 0; e < 32; e++) {
        const uint64_t w = t + O(CUI_ZONE_STRIDE) * (uint64_t)e;
        const int id = (int)cui_rd32(w);
        if (id >= 20000 && id < 20100) { have = 1; cui_wr32(w, 0); }
        else if (id >= 10000 && id < 10000 + rows) {
            const int i = id - 10000;
            uint64_t rec;
            const int size = i < n1 ? 1 : slot_size(c, gc, s16(g_mem + MEM_OWN + 2u * (uint32_t)(i - n1)), &rec);
            const int y0 = (int)lroundf(left_mid((float)i - 0.5f, st)), y1 = (int)lroundf(left_mid((float)(i + size) - 0.5f, st));
            cui_wr32(w + 4, 2); cui_wr32(w + 8, y0); cui_wr32(w + 12, PT_AB_LEFT_W - 4); cui_wr32(w + 16, y1 - y0);
        }
    }
    if (state == 1 && have)
        for (int k = 0, e = 0; k < CELLS && first + k < n; k++) {
            while (e < 32 && cui_rd32(t + O(CUI_ZONE_STRIDE) * (uint64_t)e)) e++;
            if (e == 32) break;
            const uint64_t w = t + O(CUI_ZONE_STRIDE) * (uint64_t)e;
            cui_wr32(w, 20000 + k); cui_wr32(w + 4, k_col[k & 1] - PT_AB_CELL_LEFT); cui_wr32(w + 8, PT_AB_VIEW_Y + k / 2 * p); cui_wr32(w + 12, PT_AB_CELL_W); cui_wr32(w + 16, p); cui_wr32(w + 20, 8);
        }
    {   /* TEST FFD_PORTRAITS_LOG: every move of the hands and every state, for the check of all keys and touches */
        static int on = -1, was[7];
        if (on < 0) on = test_getenv("FFD_PORTRAITS_LOG") != NULL;
        const int now[7] = {(int)cui_rd32(m + 0x38), state, (int)cui_rd32(m + O(CUI_MENU_28)), (int)cui_rd32(m + 0x2c), n, (int)cui_rd32(m + O(CUI_MENU_BE4)) / p, n1 * 10 + n2};
        if (on && memcmp(now, was, sizeof now)) {
            memcpy(was, now, sizeof now);
            rt_log("portraits: ability: hero %d state %d slot %d list %d of %d, first line %d + %d, %d fixed + %d own\n", now[0], now[1], now[2], now[3], now[4], now[5], (int)cui_rd32(m + O(CUI_MENU_BE4)) % p, n1, n2);
        }
    }
}
static int cell_mid(int k) {  /* cell k's middle as the list stands now */
    const int p = (int)cui_rd32(g_menu + O(CUI_MENU_BF4)), s = (int)cui_rd32(g_menu + O(CUI_MENU_BE4));
    return PT_AB_VIEW_Y + (k >> 1) * p - (p > 0 ? s % p : 0) + p / 2;
}
/* Up / Down by a line, Down from the last full line to the last entry, Left / Right to the neighbour in the line; no wrap (ORCH 12-26) */
static int list_move(int at, int n, int dx, int dy) {
    if (dy < 0) return at >= 2 ? at - 2 : at;
    if (dy > 0) return at + 2 < n ? at + 2 : at / 2 < (n - 1) / 2 ? n - 1 : at;
    if (dx < 0) return at & 1 ? at - 1 : at;
    if (dx > 0) return !(at & 1) && at + 1 < n ? at + 1 : at;
    return at;
}

/* the ailment signs, one at a time by the battle bar's clock, right of the level: ctrlui_hooks.c (the member rows' rule) */
int ctrlui_ail_mine(int pic, unsigned st);

int abilpage_pre(cui_hook_t c, uint64_t addr) {
    switch (addr) {
    case 0x3fa9d4:  /* MenuClass::MoveWidget (this): a finger's scrolling and its limits count rows: lines, while it runs */
        if (g_total >= 0) cui_wr32(g_total_menu + O(CUI_MENU_BE8), g_total);  /* (never seen: the function has one return, 0x3fadfc) */
        g_total = -1;
        if (page_on() && (int)cui_rd32(cui_hook_arg(c, 0) + O(CUI_MENU_BFC)) == 2) {
            g_total_menu = cui_hook_arg(c, 0); g_total = (int)cui_rd32(g_total_menu + O(CUI_MENU_BE8));
            cui_wr32(g_total_menu + O(CUI_MENU_BE8), lines_of(g_total));
        }
        return 1;
    case 0x3fadfc:  /* .. its end */
        if (g_total >= 0) { cui_wr32(g_total_menu + O(CUI_MENU_BE8), g_total); g_total = -1; }
        return 1;
    case 0x3fdf2c: {  /* AbilityFunc: MenuKeySelect(menu, the list's index, 1 = Up / Down, count, no wrap): where the four keys lead */
        g_pick = -1;
        if (!page_on()) return 1;
        const uint64_t m = cui_hook_arg(c, 0);
        const int at = (int)(int32_t)cui_hook_arg(c, 1), n = (int)(int32_t)cui_hook_arg(c, 3);
        uint64_t a[5] = {m, 1, 1, 3, 0};
        const int dy = (int)(int32_t)call(c, CUI_FN_KEY_SELECT, 5, a) - 1;
        a[2] = 0;
        const int dx = (int)(int32_t)call(c, CUI_FN_KEY_SELECT, 5, a) - 1;
        g_pick = list_move(at, n, dx, dy);
        return 1;
    }
    case 0x3fdf38:  /* .. its answer, before the game stores it */
        if (g_pick >= 0) cui_hook_set_reg(c, 0, U32(g_pick));
        g_pick = -1;
        return 1;
    case 0x3fdf78:  /* .. the scroll that brings the index (w9) into view: its line */
        if (page_on()) cui_hook_set_reg(c, 9, U32((int32_t)cui_hook_reg(c, 9) / 2));
        return 1;
    case 0x40b85c: {  /* DrawAbility: the list's and the description's windows (records 0x87, 0x88): the left window beside them */
        if (!page_on()) return 1;
        static const int b[4] = PT_AB_LEFT_BOX;
        const uint64_t gc = game_of(), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
        uint64_t a[7] = {gc, gfx, U32(b[0]), U32(b[1]), U32(b[2]), U32(b[3]), 0xff};
        if (gfx) call(c, CUI_FN_DRAW_WINDOW, 7, a);
        return 1;
    }
    case 0x40b8c8: case 0x40b904:  /* the game's two boxes there (1.1.3: DrawAbilityWindow, frames only) */
        if (page_on()) cui_hook_set_arg(c, 1, U32(-2000));
        return 1;
    case 0x40b934:  /* DrawAbilityWindow(menu, gfx, member, x w3, ..), the slots' texts: ours are drawn instead; the touch cells and the list follow */
        if (!page_on()) return 1;
        g_menu = game_of() + O(CUI_GAME_MENU); g_mem = cui_hook_arg(c, 2);  /* (its own this is not set: the function does not use it) */
        zones(c);
        cui_hook_set_arg(c, 3, U32(-2000));
        return 1;
    case 0x40b98c: {  /* the hand at the slots: DrawCursor(gc, x w1, y w2, ..) */
        if (!page_on()) return 1;
        int n1, n2;
        const float st = left_step(left_rows(&n1, &n2));
        const int at = (int)cui_rd32(g_menu + O(CUI_MENU_28));
        uint64_t rec;
        const int size = at >= n1 && at < n1 + n2 ? slot_size(c, game_of(), s16(g_mem + MEM_OWN + 2u * (uint32_t)(at - n1)), &rec) : 1;
        cui_hook_set_arg(c, 1, U32(PT_AB_LEFT_X - PT_AB_HAND_DX)); cui_hook_set_arg(c, 2, U32(lroundf(left_mid((float)at + (float)(size - 1) / 2, st)) - 15));
        return 1;
    }
    case 0x40b9a0:  /* the next call after the slots */
        if (page_on()) left_draw(c);
        return 1;
    case 0x40bb70:  /* the list's loop: the entry = cell + w19 (the first row): the first line's */
        if (!page_on()) return 1;
        g_k = (int)(int32_t)cui_hook_reg(c, 28) + 1;
        { const int p = (int)cui_rd32(g_menu + O(CUI_MENU_BF4)); if (p > 0) cui_hook_set_reg(c, 19, U32(2 * ((int)cui_rd32(g_menu + O(CUI_MENU_BE4)) / p))); }
        return 1;
    case 0x40bb0c:  /* .. an ability: DrawAbilityData(.., rec x2, x w3, y w4, ..) */
        if (!page_on()) return 1;
        cui_hook_set_arg(c, 3, U32(k_col[g_k & 1])); cui_hook_set_arg(c, 4, U32(cell_mid(g_k)));
        g_fit = name_fit(c, cui_hook_arg(c, 2) ? cui_rd_ptr(cui_hook_arg(c, 2)) : 0, PT_AB_NAME);
        return 1;
    case 0x40bbbc:  /* .. the first entry, "Remove": DrawString(.., x w2, y w3) */
        if (page_on()) { cui_hook_set_arg(c, 2, U32(k_col[g_k & 1] + 0x18)); cui_hook_set_arg(c, 3, U32(cell_mid(g_k))); }
        return 1;
    case 0x40bb28:  /* .. `cmp w28, w8`: on while the next cell - 1 is under w8 */
        if (g_fit) { gl1_text_fit_off(); g_fit = 0; }
        if (page_on()) cui_hook_set_reg(c, 8, U32(CELLS - 1));
        return 1;
    case 0x40bc14: {  /* the hand in the list: DrawCursor(gc, x w1, y w2, ..) */
        if (!page_on()) return 1;
        const int at = (int)cui_rd32(g_menu + 0x2c), p = (int)cui_rd32(g_menu + O(CUI_MENU_BF4));
        const int k = p > 0 ? at - 2 * ((int)cui_rd32(g_menu + O(CUI_MENU_BE4)) / p) : at;
        cui_hook_set_arg(c, 1, U32(k_col[at & 1] - PT_AB_HAND_DX)); cui_hook_set_arg(c, 2, U32(cell_mid(k) - 15));
        return 1;
    }
    case 0x40bc60:  /* the dark layer over the list while a slot is picked: FillRect(gfx, x w1, y w2, w w3, h w4): over both columns (then ctrlui_hooks.c's rule: grey text) */
        if (page_on()) {
            static const int b[4] = PT_AB_LIST_BOX;
            cui_hook_set_arg(c, 1, U32(b[0] + 2)); cui_hook_set_arg(c, 2, U32(b[1] + 2)); cui_hook_set_arg(c, 3, U32(b[2] - 4)); cui_hook_set_arg(c, 4, U32(b[3] - 4));
        }
        return 0;
    case 0x40bf40:  /* "Slots needed": DrawString(gc, str, x w2, y w3, anchor w4): at the left, its number after it */
        if (!page_on()) return 1;
        g_lab_end = PT_AB_LOW_X + cui_str_width(c, cui_hook_arg(c, 1));
        cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3)); cui_hook_set_arg(c, 4, 9);
        return 1;
    case 0x40c000:
        if (page_on()) { cui_hook_set_arg(c, 2, U32(g_lab_end + PT_AB_NEED_GAP)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y3)); }
        return 1;
    case 0x40bde0:  /* the order's name after Sort: DrawString(gc, str, x w2, the window's middle, ..) */
        if (page_on()) { cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); cui_hook_set_arg(c, 3, U32(PT_LOW_Y)); cui_hook_set_arg(c, 4, 9); }  /* .. on line 1 */
        return 1;
    case 0x40c028: {  /* the description: DrawStringMultiLine(gc, str, x w2, y w3, anchor, width) */
        if (!page_on()) return 1;
        cui_hook_set_arg(c, 2, U32(PT_AB_LOW_X)); low_text(c, 0);
        return 1;
    }
    case 0x3efa90: {  /* DrawMemberInfoSub: DrawLayoutData(gc, gfx, 0x23, dx w3, dy w4), the member's figure (the member: x20): the face */
        if (!top_on() || cui_hook_arg(c, 2) != 0x23) return 1;
        const uint64_t mem = cui_hook_reg(c, 20);
        if (mem <= 0x10000) return 1;
        if (page_face(mem, (float)(int32_t)cui_hook_arg(c, 3), PT_MID_TOP_PX)) { cui_hook_set_arg(c, 4, U32(-2000)); return 1; }
        /* no face: the game's figure stands there */
        cui_hook_set_arg(c, 3, U32((int32_t)cui_hook_arg(c, 3) + (int)lroundf((PT_HERO_FIG_PX - FIG_OWN_X_PX) / 1.875f)));
        cui_hook_set_arg(c, 4, U32((int32_t)cui_hook_arg(c, 4) + (int)lroundf((PT_MID_TOP_PX - FIG_OWN_Y_PX) / 1.875f)));
        return 1;
    }
    case 0x3efb28: {  /* .. an ailment sign: DrawUVData(.., the picture w3, its place: two floats): one at a time, right of the level */
        if (!top_on()) return 1;
#ifdef FFD_V113
        enum { SX = 0x3c, SY = 0x40 };
        const uint64_t mem = cui_hook_reg(c, 20) > MEM_ERR ? cui_hook_reg(c, 20) - MEM_ERR : 0;  /* (its frame keeps the status word's address) */
#else
        enum { SX = 8, SY = 0xc };
        const uint64_t mem = cui_hook_reg(c, 20);
#endif
        const uint64_t sp = cui_hook_sp(c);
        const int mine = mem ? ctrlui_ail_mine((int)(int32_t)cui_hook_arg(c, 3) - 0x34, cui_rd8(mem + MEM_ERR)) : 0;
        cui_wrf(sp + SX, PT_AB_AIL_X); cui_wrf(sp + SY, mine ? PT_AB_AIL_Y : -2000.0f);
        return 1;
    }
    }
    return 0;
}
