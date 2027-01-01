/* THE STATUS PAGE AND THE PAGE BESIDE IT (M; the owner's "Version A" 12-28, drawings of 12-28). In the controller look, on menu page 6, with portraits and
 * with the game's figure in the face's place; the touch look has the game's pages. Both are one family: the hero on the left (picture, name, and Job, LV, HP, MP,
 * Stats on the lines of EXP .. AP), the same plain and dotted lines, the commands and "Equip OK" at the same places.
 *   Status         the game's records at their places (portraits.c PT_STATUS_RECS); here: picture, lines, the word "Job", the commands
 *   the page beside it  right: the five slots, the game's own labels and items (records 0x10f .. 0x114 in portraits.c), so their colours, "2H" and every language stay
 *                  the game's; below: the job's abilities, the player's, the commands. The game's windows with the same things are moved off the screen
 *                  (records 0x115, 0x116), and so is what it draws from their places.
 * All of it is drawn when the game draws the hero's figure (record 0xd4), before the other records of either page.
 * Hook: 0x40e920 (1.1.3 0xe552c), DrawLayoutData(gc, 0xd4, slide, 0); the member's record x21. */
#include "../gfx/gl1.h"
#include "runtime.h"
#include "cui_eng.h"
#include "cmdlay.h"
#include "font.h"
#include "portraits.h"
#include "testhooks.h"
#include "portpage.h"

#include <math.h>
#include <string.h>

#ifdef FFD_V113
#define statuspage_pre statuspage_pre113
#define statuspage_title_str statuspage_title_str113
#define statuspage_slots statuspage_slots113
#endif

enum { MEM_JOB = 0x34, MEM_EQUIP = 0x4e, MEM_JOBLV = 0xc4, MEM_NFIX = 0x2f4, MEM_FIX = 0x2f6, MEM_NOWN = 0x302, MEM_OWN = 0x304, MEM_NCMD = 0x412, MEM_CMD = 0x414 };
#ifdef FFD_V113
enum { AB_SIZE = 8, ANM = 0x48a18, ANM_POS = 0x40, ANM_SCALE = 0x64, JOB_EQUIP = 0x10, JOB_FLAGS = 0x89, CMD_TAB = 0x32010, CMD_N = 0x3200c, CMD_REC = 0x28 };
#else
enum { AB_SIZE = 0x10, ANM = 0x4e048, ANM_POS = 0x54, ANM_SCALE = 0x78, JOB_EQUIP = 0x18, JOB_FLAGS = 0x91, CMD_TAB = 0x343e8, CMD_N = 0x343e4, CMD_REC = 0x30 };
#endif  /* ANM: the figure the game draws for a record of type 6 (GameClass::SetUserAnimation); two floats each: what is added to its place, its scale */
enum { CMD_DEFEND = 3, CMD_ROW = 4, CMD_MOST = 11 };  /* (the game's own list has eleven rows) */

static uint64_t g_gc, g_gfx, g_mem;
static int g_size;  /* the page's letter size */
static float g_sx, g_sy;  /* the page slides in when the hero changes */

/* a window pixel at 1280 x 720 on this page: for a string (its line's middle), for a picture of the host's (both measured) */
static uint64_t tx(float px) { return U32(lroundf(px / 1.875f - 21.3f + g_sx)); }
static uint64_t ty(float py) { return U32(lroundf(py / 1.875f - 24.0f + g_sy)); }
static float du(float px) { return px / 1.875f - 21.34f + g_sx; }
static float dv(float py) { return py / 1.875f - 16.54f + g_sy; }

static void dots(int x0, int x1, int y) {  /* the dotted line under the row whose middle is y */
    static const float rgb[3] = {PT_ST_DOT_RGB};
    const uint32_t d = portraits_dots();
    if (d) gl1_host_quad_uv(d, du((float)x0), dv((float)(y + PT_ST_DOT_DY - 1)), (float)(x1 - x0) / 1.875f, 3 / 1.875f, 0, 0, (float)(x1 - x0) / 512, 1, rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1);
}
static void bar(int x0, int y0, int w, int h) {
    static const float rgb[3] = {PT_ST_LINE_RGB};
    const uint32_t t = portraits_white();
    if (t) gl1_host_quad(t, du((float)x0), dv((float)y0), (float)w / 1.875f, (float)h / 1.875f, rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1);
}

static uint64_t host_str(int k, const char *own) {  /* a string of ours as the game's functions take it */
#ifdef FFD_V113  /* a copy in the guest's memory, made again when the language changes */
    enum { ROOM = 64 };
    static uint32_t at[PT_SW_N + 1];
    if (k < 0 || k > PT_SW_N || strlen(own) >= ROOM || (!at[k] && !(at[k] = g_malloc(ROOM)))) return 0;
    memcpy(G2H(at[k]), own, strlen(own) + 1);
    return at[k];
#else
    (void)k;
    return (uint64_t)(uintptr_t)own;
#endif
}
/* one of the page's own words (portraits_status_word): the game's string, or ours where the game has none in this language */
static uint64_t word(int k) {
    int id = 0;
    const char *own = portraits_status_word(k, &id);
    if (!own) {
        const uint64_t strs = g_gc ? cui_rd_ptr(g_gc + O(CUI_GAME_4DE00)) : 0;
        return strs ? cui_rd_ptr(strs + cui_ptr_size * (uint64_t)id) : 0;
    }
    return host_str(k, own);
}
uint64_t statuspage_title_str(int id) {  /* the tab of the page beside Status; 0 = another page's */
    if (id != 0xd2 || !portraits_rows_on() || cmdlay_menu_mode() != 6 || !cmdlay_status_view()) return 0;
    g_gc = game_of();
    return word(PT_SW_TITLE);
}

static void text(cui_hook_t c, uint64_t s, int px, int py, int room, int label) {
    if (!s) return;
    const uint64_t a[4] = {g_gc, s, tx((float)px), ty((float)py)};
    const int w = cui_str_width(c, s);
    static const float rgb[3] = {PT_LABEL_RGB};
    float f = label && font_custom_started <= 0 ? PT_ROW_LABEL_PX / PT_FONT_PX : 1;
    if ((float)w * f > (float)room / 1.875f) f = (float)room / 1.875f / (float)w;  /* longer than its room: smaller, never cut */
    if (label || f < 1) gl1_text_fit(f, f, 0);
    if (label) gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
    call(c, CUI_FN_DRAW_STRING, 4, a);
    if (label || f < 1) gl1_text_fit_off();
}
static void colour(cui_hook_t c, uint32_t rgba) { const uint64_t a[2] = {g_gc, rgba}; call(c, CUI_FN_SET_COLOR, 2, a); }
static void heading(cui_hook_t c, int k, int x0, int x1) { colour(c, 0xffffffffu); text(c, word(k), x0, PT_ST_ROW_Y0, x1 - x0, 1); dots(x0, x1, PT_ST_ROW_Y0); }
static void record(cui_hook_t c, int id) { const uint64_t a[5] = {g_gc, g_gfx, U32(id), U32(lroundf(g_sx)), U32(lroundf(g_sy))}; call(c, CUI_FN_DRAW_LAYOUT, 5, a); }
static void user_value(cui_hook_t c, int v) { const uint64_t a[3] = {g_gc, 0, U32(v)}; call(c, CUI_FN_USER_VALUE, 3, a); }
static uint64_t job_data(cui_hook_t c) { const uint64_t a[2] = {g_gc, cui_rd8(g_mem + MEM_JOB)}; return call(c, CUI_FN_JOB_DATA, 2, a); }
static int job_bonus(uint64_t job) {  /* "Stats +n %": the job's level where the job gives it (the game's own test), else 0 */
    const int lv = (int8_t)cui_rd8(g_mem + MEM_JOBLV + cui_rd8(g_mem + MEM_JOB));
    return job && (cui_rd8(job + JOB_FLAGS) & 1) && lv > 0 ? lv : 0;
}

/* the battle commands from the member's list: a count, then 16-bit ids; ids 0 and above 0x3f left out as the battle does, a command once; the names from the
 * game's own table in the language in use (read at every draw). all: also Defend and the row change, which Status leaves out */
static void commands(cui_hook_t c, int all) {
    const uint64_t tab = cui_rd_ptr(g_gc + CMD_TAB);
    const int nrec = (int)cui_rd32(g_gc + CMD_N), cnt = s16(g_mem + MEM_NCMD);
    int ids[CMD_MOST], n = 0;
    for (int i = 0; tab && i < cnt && i < 64 && n < CMD_MOST; i++) {
        const int id = s16(g_mem + MEM_CMD + 2u * (uint32_t)i);
        int out = id <= 0 || id > 0x3f || id >= nrec || (!all && (id == CMD_DEFEND || id == CMD_ROW));
        for (int k = 0; k < n; k++) out |= ids[k] == id;
        if (!out) ids[n++] = id;
    }
    {   /* TEST FFD_PORTRAITS_CMDS="1,5,6,.." (command ids): this list in place of the member's, to see up to eleven */
        static int tn = -1, tid[CMD_MOST];
        if (tn < 0) { const char *e = test_getenv("FFD_PORTRAITS_CMDS"); tn = 0; while (e && *e && tn < CMD_MOST) { tid[tn++] = atoi(e); e = strchr(e, ','); if (e) e++; } }
        if (tn) { n = 0; for (int k = 0; k < tn; k++) if (tid[k] > 0 && tid[k] < nrec) ids[n++] = tid[k]; }
    }
    if (!n) return;
    static const struct { int per, y0, step; } k_lay[3] = {{4, PT_ST_CMD_Y, PT_ST_CMD_STEP}, {5, PT_ST_CMD_Y9, PT_ST_CMD_STEP9}, {6, PT_ST_CMD_Y11, PT_ST_CMD_STEP11}};
    const int l = n > 10 ? 2 : n > 8 ? 1 : 0;
    heading(c, PT_SW_COMMANDS, PT_ST_CMD_X0, PT_ST_TOP_X1);
    for (int k = 0; k < n; k++) {
        const uint64_t name = cui_rd_ptr(tab + (uint64_t)ids[k] * CMD_REC);
        const int px = k / k_lay[l].per ? PT_ST_CMD_X1 : PT_ST_CMD_X0, py = k_lay[l].y0 + k_lay[l].step * (k % k_lay[l].per);
        if (!name) continue;
        text(c, name, px, py, font_custom_started > 0 ? PT_ST_CMD_X1 - PT_ST_CMD_X0 : PT_ST_CMD_ROOM, 0);  /* (the player's own font: a shrunken word loses strokes, so only beyond the next column) */
        dots(px, px + PT_ST_CMD_W, py);
    }
}

static void ability(cui_hook_t c, uint64_t rec, int px, int py, uint32_t rgba) {  /* the game's own draw: the sign and the name, or "-" */
    const uint64_t a[7] = {g_gc + O(CUI_GAME_MENU), g_gfx, rec, tx((float)px), U32(lroundf((float)py / 1.875f - 16.0f + g_sy)), rgba, 0x11};
    const int fit = name_fit(c, rec ? cui_rd_ptr(rec) : 0, PT_AB_LEFT_NAME);
    call(c, CUI_FN_ABILITY_DRAW, 7, a);
    if (fit) gl1_text_fit_off();
}
/* textfit.c, textfit113.c: the game is about to draw a slot's label (0x10f .. 0x113) or an item (0x114, dy: 20 a slot). Before the first it has taken a smaller
 * letter size; here the slots are lines as all the others (it sets its size again after them). 1 = the item's name is longer than its line and is drawn smaller
 * now (gl1_text_fit_off after it); the player's own font loses strokes then, so it may use the page's edge first */
int statuspage_slots(cui_hook_t c, int id, int dy) {
    if (!portraits_rows_on() || cmdlay_menu_mode() != 6 || !g_size) return 0;
    if (id == 0x114) {
        const int item = dy >= 0 && dy <= 80 && g_mem ? s16(g_mem + MEM_EQUIP + 2u * (uint32_t)(dy / 20)) : 0;
        return item > 0 && item < 0x280 && name_fit(c, cui_rd_ptr(g_gc + O(CUI_GAME_ITEMS) + (uint64_t)item * O(CUI_ITEMDATA_SIZE)), font_custom_started > 0 ? PT_ST2_ITEM_ROOM_OWN : PT_ST2_ITEM_ROOM);
    }
    const uint64_t app = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)), font = app ? cui_rd_ptr(app + cui_ptr_size) : 0, a[3] = {font, U32(g_size), 1};
    if (font) call(c, CUI_FN_FONT_SET_SIZE, 3, a);
    return 0;
}
/* a column of abilities: n ids from `at`; own: the player's slots, a free one shows "-" (an ability of size 2 takes two slots, but one row here) */
static void abilities(cui_hook_t c, uint64_t at, int n, int own, const int col[2]) {
    n = n < 0 ? 0 : n > 6 ? 6 : n;  /* the record has room for six of each */
    const int first = n > 5 ? PT_ST_CMD_Y11 : n > 4 ? PT_ST_CMD_Y9 : PT_ST_ROW_Y0 + PT_ST_ROW_STEP, step = n > 5 ? PT_ST_CMD_STEP11 : n > 4 ? PT_ST_CMD_STEP9 : PT_ST_ROW_STEP;  /* as the commands beside them */
    heading(c, own ? PT_SW_OWN_ABIL : PT_SW_JOB_ABIL, col[0], col[1]);
    for (int i = 0, row = 0; i < n; row++) {
        const int id = s16(at + 2u * (uint32_t)i);
        const uint64_t p[2] = {g_gc, U32(id)}, rec = id > 0 ? call(c, CUI_FN_PASSIVE_DATA, 2, p) : 0;
        int size = own && rec ? (int)cui_rd8(rec + AB_SIZE) : 1;
        size = size < 1 ? 1 : size;
        const int y = first + step * row;
        ability(c, rec, col[0], y, own ? 0xffffffffu : 0xffcc00ffu);
        dots(col[0], col[1], y);
        i += size;
    }
}

int statuspage_pre(cui_hook_t c, uint64_t addr) {
    if (addr != 0x40e920) return 0;
    if (!portraits_rows_on()) return 1;
    g_gc = game_of(); g_mem = cui_hook_reg(c, 21); g_gfx = g_gc ? cui_rd_ptr(g_gc + O(CUI_GAME_172F8)) : 0;
    if (!g_gfx || g_mem <= 0x10000 || cui_hook_arg(c, 1) != 0xd4) return 1;
    g_sx = (float)(int32_t)cui_hook_arg(c, 2); g_sy = (float)(int32_t)cui_hook_arg(c, 3);
    { const uint64_t a[1] = {g_gfx}; g_size = (int)(int32_t)call(c, CUI_FN_FONT_SIZE, 1, a); }
    portraits_status_digits(cui_str_width(c, host_str(PT_SW_N, "0000")));
    const uint64_t mn = g_gc + O(CUI_GAME_MENU);
    if (test_getenv("FFD_PORTRAITS_SCAN")) {  /* TEST: the menu object's bytes that change (it found the page's view, + 0x3ec) */
        static uint8_t was[0xc40]; static int have, said;
        for (int k = 0; k < 0xc40; k++) { const uint8_t b = cui_rd8(mn + (uint64_t)k); if (have && b != was[k] && said < 60 && (k < 8 || k > 0x1b)) { rt_log("portraits: scan: menu +%#x: %d -> %d\n", k, was[k], b); said++; } was[k] = b; }
        have = 1;
    }
    const int beside = cmdlay_status_view();
    static const int hy[2] = PT_ST_LINE_Y, col[2][2] = PT_ST_STAT_COLS;
    const uint64_t job = job_data(c);
    const int bonus = job_bonus(job);

    for (int i = 0; i < 2; i++) bar(PT_ST_LINE_X0, hy[i] - 1, PT_ST_LINE_X1 - PT_ST_LINE_X0, 2);
    bar(PT_ST_LINE_VX - 1, hy[0], 2, hy[1] - hy[0]);
    for (int r = 0; r < 5; r++) {  /* the upper part's rows: the hero's (the fifth only with something in it), the right block's */
        const int y = portraits_status_top() + PT_ST_TOP_STEP * r;
        if (r < 4 || bonus) dots(PT_HERO_NAME_PX, PT_ST_HERO_X1, y);
        dots(PT_ST_TOP_X0, PT_ST_TOP_X1, y);
        if (!beside) for (int k = 0; k < 2; k++) dots(col[k][0], col[k][1], PT_ST_ROW_Y0 + PT_ST_ROW_STEP * r);  /* the ten stats */
    }
    colour(c, 0xffffffffu);
    text(c, word(PT_SW_JOB), PT_HERO_NAME_PX, portraits_status_top(), PT_ST_JOB_ROOM, 1);
    commands(c, beside);
    if (beside) {
        abilities(c, g_mem + MEM_FIX, s16(g_mem + MEM_NFIX), 0, col[0]);
        abilities(c, g_mem + MEM_OWN, s16(g_mem + MEM_NOWN), 1, col[1]);
        for (int i = 0; i < 5; i++) if (!s16(g_mem + MEM_EQUIP + 2u * (uint32_t)i)) ability(c, 0, PT_ST2_ICON_X, portraits_status_top() + PT_ST_TOP_STEP * i, 0xffffffffu);  /* an empty slot: "-" where a name starts */
        /* the hero's rows and "Equip OK" by the records Status has them in (the game draws them there only), with its colours */
        static const uint8_t ids[] = {0xdd, 0xd5, 0xd6, 0xe9, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0};
        colour(c, 0xffffffffu);
        for (size_t i = 0; i < sizeof ids; i++) record(c, ids[i]);
        record(c, 0x105);
        if (job) { user_value(c, (int)cui_rd32(job + JOB_EQUIP)); record(c, 0x106); }
        if (bonus) {
            user_value(c, bonus);  /* (first: the message is made with it) */
            const uint64_t s[2] = {g_gc, 0x5b}, m[3] = {g_gc, 0, call(c, CUI_FN_SYSTEM_MESSAGE, 2, s)};
            call(c, CUI_FN_USER_MESSAGE, 3, m);
            record(c, 0xe7); record(c, 0xe8);
        }
        const int hp = (int)cui_rd32(g_mem + MEM_HP), most = (int)cui_rd32(g_mem + MEM_HPMAX);
        colour(c, hp == 0 ? 0xff0000ffu : hp <= most / 8 ? 0xf26522ffu : 0xffffffffu);
        record(c, 0xea);
        colour(c, 0xffffffffu);
    }

    int ko, low;
    const int id = page_state(g_mem, &ko, &low);
    float l = 0, r = 1;
    if (id < 24) portraits_span(id, &l, &r);
    /* the face, what is drawn of it in the middle of its corner; no picture of this member: the game's figure there, bigger */
    if (!(portraits_crop_on() ? portraits_crop_face(id, ko, low, du(PT_ST_PIC_X), dv(PT_PX_ST_Y), PT_AT_STATUS)
                               : portraits_face_at(id, ko, low, du(PT_ST_PIC_X) - (r - l) / 2 * PT_ST_FACE_PX / 1.875f, dv(PT_ST_PIC_Y + PT_HD_ST_DY) + portraits_font_dy(PT_AT_STATUS), PT_ST_FACE_PX))) {
        const uint64_t anm = cui_rd_ptr(g_gc + ANM), a[5] = {g_gc, g_gfx, 0xd4, U32(lroundf(g_sx) + PT_ST_FIG_DX), U32(lroundf(g_sy) + PT_ST_FIG_DY)};
        if (anm) {
            /* a pixel of the figure is PT_ST_FIG_TEXEL units; here it is as many whole pixels of the picture as come nearest to PT_ST_FIG_SCALE times that, and
             * starts on a whole one: sharp in every window */
            float px, py, u, was[4];
            gl1_place_px((float)(PT_ST_FIG_X + PT_ST_FIG_DX) + g_sx, (float)(PT_ST_FIG_Y + PT_ST_FIG_DY) + g_sy, &px, &py, &u);
            const float own = PT_ST_FIG_TEXEL * u, now = roundf(own * PT_ST_FIG_SCALE), k = own > 0.5f ? now / own : PT_ST_FIG_SCALE;
            const float half = fmodf(now, 2) == 1 ? 0.5f : 0;  /* (its edges lie an odd number of units from its place: half a pixel of its own) */
            const float add[2] = {u > 0 ? (floorf(px) + half - px) / u : 0, u > 0 ? (floorf(py) + half - py) / u : 0};
            for (int i = 0; i < 2; i++) {
                was[i] = cui_rdf(anm + ANM_SCALE + 4u * (uint32_t)i); was[2 + i] = cui_rdf(anm + ANM_POS + 4u * (uint32_t)i);
                cui_wrf(anm + ANM_SCALE + 4u * (uint32_t)i, was[i] * k); cui_wrf(anm + ANM_POS + 4u * (uint32_t)i, was[2 + i] + add[i]);
            }
            { static int on = -1, told; if (on < 0) on = test_getenv("FFD_PORTRAITS_LOG") != NULL; if (on && told++ < 3) rt_log("portraits: status figure: place %.2f %.2f px, unit %.4f px, own scale %.2f %.2f, k %.3f, add %.3f %.3f\n", px, py, u, was[0], was[1], k, add[0], add[1]); }
            call(c, CUI_FN_DRAW_LAYOUT, 5, a);
            for (int i = 0; i < 2; i++) { cui_wrf(anm + ANM_SCALE + 4u * (uint32_t)i, was[i]); cui_wrf(anm + ANM_POS + 4u * (uint32_t)i, was[2 + i]); }
        }
    }
    cui_hook_set_arg(c, 3, U32(-2000));  /* the game's own draw of it: off the screen */
    return 1;
}
