/* THE EQUIPMENT PAGE AROUND THE PORTRAITS (M, 0.9.3; the owner's "Yes, like this" 12-26, ORCH's drawing after FF6, B's reading). Only while
 * portraits_rows_on() (the controller look) and on menu page 5; otherwise nothing here acts and the page is the game's.
 *   top     the face, name and job beside it, then the five slots (sliding together when the hero changes)
 *   left    what the slot can take, six lines; the game's own list code: record 0xa3 has the new place (portraits.c), the pitch comes from ctrlui_w.c's rows_g
 *   right   the ten stats: now, and with the item under the hand
 *   bottom  the description
 * The records' places are in portraits.c (equip_rec, portraits_rec_box); here is what DrawEquip 0x40db44 (1.1.3 0xe48f4) takes from literals: the slots'
 * rows, the hands, the stats' second numbers and arrows, the counts, the touch cells. The moves are the game's.
 * Hooks: ffdrecomp.py CTRLUI_PRE, block "the Equipment page"; 1.1.3's sites in cui_eng113.c. */
#include "../gfx/gl1.h"
#include "runtime.h"
#include "cui_eng.h"
#include "cmdlay.h"
#include "portraits.h"
#include "testhooks.h"
#include "portpage.h"

#include <math.h>

#ifdef FFD_V113
#define equippage_pre equippage_pre113
#endif

enum { MEM_TWO = 0x12c };  /* a member's word with the hands' signs: 2 = "Double Hand", 4 = "Dual Wield" */

static uint64_t g_menu;
static int g_fit;
static int g_two = -1;  /* TEST: the last member's signs, for the log */

static int page_on(void) { return portraits_rows_on() && cmdlay_menu_mode() == 5; }
static int slide(void) { return (int)cui_rd32(g_menu + O(CUI_MENU_BD4)); }  /* the top window's, while another hero comes in */
static float slot_y(int i) { return PT_EQ_SLOT_Y0 + PT_EQ_SLOT_STEP * (float)i; }

/* the page's touch cells, at every draw: ResetWidget lays the game's own ones whenever the page's state changes */
static void zones(void) {
    const uint64_t m = g_menu, t = m + O(CUI_MENU_ZONES);
    static const int list[4] = PT_EQ_LIST_BOX, tab[4] = PT_PAGE_TAB_BOX;
    const int p = (int)cui_rd32(m + O(CUI_MENU_BF4)), n = (int)cui_rd32(m + O(CUI_MENU_BE8)), sc = (int)cui_rd32(m + O(CUI_MENU_BE4));
    if (p <= 0) return;
    for (int e = 0; e < 32; e++) {
        const uint64_t w = t + O(CUI_ZONE_STRIDE) * (uint64_t)e;
        const int id = (int)cui_rd32(w);
        if (id >= 10000 && id < 10005) {
            const int y0 = (int)lroundf(slot_y(id - 10000) - 4), y1 = (int)lroundf(slot_y(id - 9999) - 4);
            cui_wr32(w + 4, PT_EQ_LABEL_X - 4); cui_wr32(w + 8, y0); cui_wr32(w + 12, tab[0] - PT_EQ_LABEL_X); cui_wr32(w + 16, y1 - y0);
        } else if (id >= 20000 && id < 20100) {
            const int k = id - 20000;
            if (k + sc / p >= n || k * p >= PT_EQ_LINES * p + (sc % p ? p : 0)) { cui_wr32(w, 0); continue; }  /* no item there: nothing to touch */
            cui_wr32(w + 4, list[0] + 2); cui_wr32(w + 12, list[2] - 24);  /* (up to the strip at the right edge that scrolls) */
        }
    }
    {   /* TEST FFD_PORTRAITS_LOG: every move of the hands and every state, for the check of all keys and touches */
        static int on = -1, was[6];
        if (on < 0) on = test_getenv("FFD_PORTRAITS_LOG") != NULL;
        const int now[6] = {(int)cui_rd32(m + 0x38), cmdlay_menu_state(), (int)cui_rd32(m + 0x2c), (int)cui_rd32(m + 0x30), n, sc};
        int same = 1;
        for (int i = 0; i < 6; i++) { same &= now[i] == was[i]; was[i] = now[i]; }
        if (on && !same) rt_log("portraits: equip: hero %d state %d slot %d list %d of %d, first line %d + %d\n", now[0], now[1], now[2], now[3], n, sc / p, sc % p);
    }
}

int equippage_pre(cui_hook_t c, uint64_t addr) {
    static const int stat_x[2] = PT_EQ_STAT_X;
    switch (addr) {
    case 0x40dc14:  /* DrawEquip: DrawWidget(menu, gfx), after the four windows */
        if (!page_on()) return 1;
        g_menu = cui_hook_arg(c, 0);
        zones();
        return 1;
    case 0x40dc7c: {  /* .. the name, the job and the figure: DrawLayoutDataList(gc, 0xaf, 0xb1, dx, dy) (the member: x21) */
        if (!page_on()) return 1;
        const uint64_t mem = cui_hook_reg(c, 21);
        if (mem <= 0x10000) return 1;
        const int two = (int)cui_rd32(mem + MEM_TWO);
        if (two != g_two && test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: equip: hands %#x\n", two);
        g_two = two;
        portraits_no_face(!page_face(mem, (float)(int32_t)cui_hook_arg(c, 3), PT_MID_EQ_PX));
        return 1;
    }
    case 0x40dcb0: case 0x40df40:  /* .. the stats' labels and their values: they have a window of their own, which does not slide */
        if (page_on()) cui_hook_set_arg(c, 3, 0);
        return 1;
    case 0x40dec4:  /* .. a slot's label: DrawLayoutData(gc, 0xaa + i, dx, dy) */
        if (page_on()) cui_hook_set_arg(c, 2, U32(slide()));
        return 1;
    case 0x40def4: {  /* .. its item: DrawLayoutData(gc, 0xbe, dx, dy = 44 i) */
        int rx, ry;
        if (!page_on() || !cmdlay_rec_xy(0xbe, &rx, &ry)) return 1;
        cui_hook_set_arg(c, 2, U32(PT_EQ_ICON_X + slide() - rx)); cui_hook_set_arg(c, 3, U32(lroundf(slot_y((int)(int32_t)cui_hook_arg(c, 3) / 44)) - ry));
        return 1;
    }
    case 0x40e014: case 0x40e10c:  /* .. the hand at the slots, and the pale one while the other is in the list: DrawCursor(gc, x w1, y w2, ..) */
        if (page_on()) { cui_hook_set_arg(c, 1, U32(PT_EQ_HAND_X + slide())); cui_hook_set_arg(c, 2, U32(lroundf(slot_y((int)cui_rd32(g_menu + 0x2c)) + PT_EQ_HAND_Y + 18))); }
        return 1;
    case 0x40e24c: {  /* .. a stat's arrow: DrawIcon(gc, gfx, icon w2, x s0, y s1, anchor, 0, alpha w5, ..); the stat's record: x21 */
        if (!page_on()) return 1;
        const int i = (int)cui_hook_reg(c, 21) - 0xbf;
        if (i < 0 || i > 9) return 1;
        cui_hook_set_argf(c, 0, (float)(stat_x[i / 5] + PT_EQ_ARROW_DX)); cui_hook_set_argf(c, 1, (float)lroundf(PT_EQ_STAT_Y0 + PT_EQ_STAT_STEP * (float)(i % 5)));
        if ((int)cui_hook_arg(c, 2) == 0x83) cui_hook_set_arg(c, 5, 0x60);  /* no change: pale */
        return 1;
    }
    case 0x40e25c:  /* .. the new value's colour: SetColor(gc, w1) */
        if (page_on()) {
            const uint32_t col = (uint32_t)cui_hook_arg(c, 1);
            if (col == 0x4aff4affu) cui_hook_set_arg(c, 1, PT_EQ_BETTER);
            if (col == 0xff423affu) cui_hook_set_arg(c, 1, PT_EQ_WORSE);
        }
        return 1;
    case 0x40e29c: {  /* .. the new value: DrawLayoutData(gc, 0xcc, dx, dy) */
        const int i = (int)cui_hook_reg(c, 21) - 0xbf;
        int rx, ry;
        if (!page_on() || i < 0 || i > 9 || !cmdlay_rec_xy(0xcc, &rx, &ry)) return 1;
        cui_hook_set_arg(c, 2, U32(stat_x[i / 5] + PT_EQ_NEW_DX - rx)); cui_hook_set_arg(c, 3, U32(lroundf(PT_EQ_STAT_Y0 + PT_EQ_STAT_STEP * (float)(i % 5)) - ry));
        return 1;
    }
    case 0x40e46c:  /* the list: an item's count: DrawValueString(gc, n, x w2, y, anchor) */
        if (page_on()) cui_hook_set_arg(c, 2, U32(PT_EQ_COUNT_X));
        return 1;
    case 0x40e48c:  /* .. its name: DrawString(gc, str, x, y, anchor); 0x40e490 after it */
        g_fit = page_on() && name_fit(c, cui_hook_arg(c, 1), PT_EQ_LIST_NAME);
        return 1;
    case 0x40e490:
        if (g_fit) { gl1_text_fit_off(); g_fit = 0; }
        return 1;
    case 0x40e6f0:  /* the dark layer over the list while a slot is picked: FillRect(gfx, x w1, y, w w3, h): as wide as the window (then ctrlui_hooks.c's rule: grey text) */
        if (page_on()) {
            static const int b[4] = PT_EQ_LIST_BOX;
            cui_hook_set_arg(c, 1, U32(b[0] + 2)); cui_hook_set_arg(c, 3, U32(b[2] - 4));
        }
        return 0;
    }
    return 0;
}
