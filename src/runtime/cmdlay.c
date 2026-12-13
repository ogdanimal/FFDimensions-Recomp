/* cmdlay.c: the main-menu layout system shared by both engines (see cmdlay.h). Moved out of enhance.c (1.2.0) unchanged in behaviour; the engine
 * access is cui_eng.h (cui_rd* / cui_off / cui_hptr), so the same code runs on 1.1.3 (layout.dat is byte-identical in both versions). */
#include "runtime.h"
#include "cui_eng.h"
#include "cmdlay.h"
#include "font.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define rd64 cui_rd_ptr
#define rd32 cui_rd32
#define rd8 cui_rd8
#define rdf cui_rdf
#define wrf cui_wrf
#define LAYOUT_TAB cui_off(CUI_GAME_4DE60)
#define MENU cui_off(CUI_GAME_MENU)
#define ZX cui_off(CUI_ZONE_X)
#define ZY cui_off(CUI_ZONE_Y)
#define ZW cui_off(CUI_ZONE_W)
#define ZH cui_off(CUI_ZONE_H)
#define IX cui_off(CUI_ITEM_28)
#define IW cui_off(CUI_ITEM_30)

static int g_enh_log;
static void cl_log(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void cl_log(const char *f, ...) { char b[256]; va_list ap; va_start(ap, f); vsnprintf(b, sizeof b, f, ap); va_end(ap); rt_log("%s", b); }
static uint64_t game_class(void) {
    uint64_t app = rd64(cui_img(CUI_IMG_MYAPPLET));
    return app ? rd64(app) : 0;
}
/* side: -1 = moved -dx (left edge), 1 = +dx (right edge), 0 = stays in the centred 640 box. ORCH 12-13 (owner report "the menu isn't centred",
 * v0.1.0): the main menu (command window 0x2b..0x31, Time / Gil 0x24..0x29, command rows 0x33..0x3c), its member-pick pages and the Job page's
 * Change-jobs popup (0x43, 0x45, 0x46) stay in the box with the party list (0x2a), like every submenu; before, they went +dx to the right edge
 * while the party list stayed, so the menu sat right of centre (1920x1080 pixel: 320 px left, 0 px right). The records are still listed: the
 * controller look rewrites them (base / width) and AddWidget leaves patched ids alone. */
static const struct { int id, side, scoped; } g_lay[] = {
    {0x93, -1, 0}, {0x33, 0, 0}, {0x34, 0, 0}, {0x35, 0, 0}, {0x36, 0, 0}, {0x37, 0, 0}, {0x38, 0, 0}, {0x39, 0, 0}, {0x3a, 0, 0}, {0x3b, 0, 0}, {0x3c, 0, 0},
    {0x43, 0, 0}, {0x45, 0, 0}, {0x46, 0, 0},
    {0x2a, 0, 1}, {0x1, 0, 2}, {0x3, 0, 2}, {0x4, 0, 2}, {0x2, 0, 2}, {0x5, 0, 2}, {0x9, 0, 2}, {0xd, 0, 2}, {0x12, 0, 2}, {0x6, 0, 2}, {0x7, 0, 2}, {0x8, 0, 2}, {0xa, 0, 2}, {0xb, 0, 2}, {0xc, 0, 2},
    {0xe, 0, 2}, {0xf, 0, 2}, {0x10, 0, 2}, {0x11, 0, 2}, {0x13, 0, 2}, {0x14, 0, 2}, {0x15, 0, 2},
    {0x2b, 0, 1}, {0x2c, 0, 1}, {0x2d, 0, 1}, {0x2e, 0, 1}, {0x2f, 0, 1}, {0x30, 0, 1}, {0x31, 0, 1}, {0x24, 0, 1}, {0x25, 0, 1}, {0x26, 0, 1}, {0x27, 0, 1}, {0x28, 0, 1}, {0x29, 0, 1},
};
#define LAY_N ((int)(sizeof g_lay / sizeof g_lay[0]))
static int16_t g_lay_pristine[LAY_N], g_lay_applied[LAY_N], g_lay_py[LAY_N];  /* g_lay_py: pristine y (member rows only) */
static char g_lay_have[LAY_N];
static int g_lay_dx, g_lay_scope;

/* Controller UI step 4a (docs/NOTES.md): with ctrlui_active() the ten main-menu command records 0x33..0x3c (2 columns of 130 x 55
 * buttons) become one column of plain text rows inside the command window (record 0x2b, 375,0,264x279): x / y / w / h / label flags
 * come from CMD_* below instead of layout.dat. The widescreen +dx is added on top of the new x (layout_apply), the other fields are
 * written by layout_ctrl from their own pristine copy, and the hit cells of the widget table follow (widget_ctrl). */
#define CMD_X 424
#define CMD_Y 14
#define CMD_PITCH 25
#define CMD_W 200
#define CMD_H 25
#define CMD_FLAGS 0x10  /* label anchor: left, vertically centred (0x12 = centred in the button) */
static int g_cmd_on, g_cmd_last;  /* wanted / last applied controller state */
static int g_cmd_hold;            /* frames the window look is kept after the pointer took over (see layout_sync) */
#define CMD_HOLD 30
int rt_cmd_layout(void) { return g_cmd_on; }  /* ctrlui_hooks.c: the single-window layout is what this frame draws and hits */
/* Controller UI: the command window is sized to its widest label (measured with the game's own string width, MtxGraphics3D 0x3749c8, the
 * function FieldSceneInit sizes its buttons with): the window records 0x2b..0x31 move right and shrink by g_cmd_s, the party list record 0x2a
 * grows by it (inside DrawMainMenu / InitMenuItemCtrl only, scoped like the other ids) and the member-row columns right of the name follow
 * (records 1..0x16 at x >= 199: the label column half, the number columns all of it), so portraits and names stay and the rows spread. */
#define CMD_WIN_W 264   /* record 0x2b width in layout.dat */
#define CMD_PAD_L 49    /* window left edge to the label x (CMD_X - 375) */
#define CMD_PAD_R 19    /* the hand's margin on the left (label x - 22 - 375 + 8 ...) repeated on the right */
static int g_cmd_tw[10];                /* measured label widths (0 = not yet) */
static uint64_t g_cmd_str[10];    /* the string pointers they were measured from */
static int g_cmd_s;               /* window shrink in layout units, 0 until all ten labels are measured */
static int g_cmd_rw = 200;        /* hit / draw width of a row */
static int16_t g_lay_wp[LAY_N], g_lay_wa[LAY_N];  /* pristine / applied w of the g_lay records (u16 at rec + 11) */
static int g_lay_wscoped(int id) { return id == 0x2a || (id >= 0x2b && id <= 0x31); }
static int16_t g_cmd_pr[10][4];   /* pristine y, w, h, flags of 0x33..0x3c */
static int16_t g_cmd_ap[10][4];
static char g_cmd_have[10];

static int layout_id_patched(int id) {
    for (int i = 0; i < LAY_N; i++) if (g_lay[i].id == id) return 1;
    return 0;
}

/* scope: 1 = the scoped ids are patched too (inside DrawMainMenu / InitMenuItemCtrl), 0 = pristine */
static void layout_apply(int dx, int scope) {
    uint64_t gc = game_class();
    if (!gc) return;
    uint64_t tp = rd64(gc + LAYOUT_TAB);  /* a pointer to the table (LoadBootData) */
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    int count = (tab[0] << 8) | tab[1];
    if (count < 0x100) return;  /* layout.dat not loaded yet (LoadBootData): try again next frame */
    for (int i = 0; i < LAY_N; i++) {
        if (g_lay[i].id >= count) continue;
        if (scope >= 2 ? g_lay[i].scoped != 2 : (scope == 1 && g_lay[i].scoped == 2)) continue;  /* 2 / 3 = only the member-row records (DrawMemberInfo): spread / restored */
        uint8_t *p = tab + 14 * g_lay[i].id + 5;
        int16_t cur = (int16_t)((p[0] << 8) | p[1]);
        if (!g_lay_have[i] || cur != g_lay_applied[i]) {
            g_lay_py[i] = (int16_t)((p[2] << 8) | p[3]);
            g_lay_pristine[i] = cur;  /* first sight (or the game reloaded the table): this is the original */
            g_lay_have[i] = 1;
        }
        int e = g_lay[i].scoped ? ((scope & 1) ? dx : 0) : dx;
        int16_t base = g_lay_pristine[i];
        if (g_cmd_on && g_lay[i].id >= 0x33 && g_lay[i].id <= 0x3c) base = (int16_t)(CMD_X + g_cmd_s);
        int sh = 0;
        if (g_cmd_on && scope && scope != 3 && g_cmd_s) {
            int id = g_lay[i].id;
            if (id >= 0x2b && id <= 0x31) sh = g_cmd_s;
            else if (id >= 0x24 && id <= 0x29 && base == 423) sh = g_cmd_s > 28 ? g_cmd_s - 28 : 0;  /* the Time / Gil labels (closer to the window edge: the right-anchored values stay and need the room) */
            else if (id == 2 && base == 199) sh = (g_cmd_s > 11 ? (g_cmd_s - 11) / 2 : 0) - 31;  /* the job name: the middle of three evenly spaced groups (name + LV, job, HP / MP block; widths ~72 / 80 / 126) */
            else if (id <= 0x16 && base == 199) sh = g_cmd_s + 38;  /* HP / MP labels sit one em before their 4-digit current field (right edge 299 + s: 62 from the label x) */
            else if (id <= 0x16 && base >= 299) sh = g_cmd_s;
        }
        int16_t want = (int16_t)(base + g_lay[i].side * e + sh);
        if (g_enh_log && want != cur) cl_log("enh: layout id %#x x %d -> %d (scope %d)\n", g_lay[i].id, cur, want, scope);
        p[0] = (uint8_t)((uint16_t)want >> 8); p[1] = (uint8_t)want;
        if (g_lay[i].scoped == 2) {  /* member rows (pitch 20: name / job y 8, LV / HP y 28, MP y 48): two shared lines centred on the row (y 18 / 38) */
            int id = g_lay[i].id, dy = 0;  /* job (id 2) centred between the two lines (owner pick B, 12-08) */
            if (scope == 2 && g_cmd_on && g_cmd_s) dy = id == 2 ? 20 : id <= 4 ? 10 : -10;
            int16_t wy = (int16_t)(g_lay_py[i] + dy);
            p[2] = (uint8_t)((uint16_t)wy >> 8); p[3] = (uint8_t)wy;
        }
        g_lay_applied[i] = want;
        if (g_lay_wscoped(g_lay[i].id)) {  /* the width: 0x2a grows, 0x2b..0x31 shrink by g_cmd_s while the command window is sized */
            int16_t wc = (int16_t)((p[6] << 8) | p[7]);
            if (!g_lay_have[i] || wc != g_lay_wa[i] || g_lay_wp[i] == 0) g_lay_wp[i] = wc;
            int16_t ww = g_lay_wp[i];
            if (g_cmd_on && scope && g_cmd_s) ww = (int16_t)(ww + (g_lay[i].id == 0x2a ? g_cmd_s : -g_cmd_s));
            p[6] = (uint8_t)((uint16_t)ww >> 8); p[7] = (uint8_t)ww;
            g_lay_wa[i] = ww;
        }
    }
}

/* y, w, h and the label flags of 0x33..0x3c (rec + 5 / 9 / 11 / 13: BE s16 y at p + 2, u16 w at p + 6, h at p + 8, flags at p + 10) */
static void layout_ctrl(int on) {
    uint64_t gc = game_class();
    if (!gc) return;
    uint64_t tp = rd64(gc + LAYOUT_TAB);
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    if (((tab[0] << 8) | tab[1]) < 0x100) return;
    for (int k = 0; k < 10; k++) {
        uint8_t *p = tab + 14 * (0x33 + k) + 5;
        int16_t cur[4] = {(int16_t)((p[2] << 8) | p[3]), (int16_t)((p[6] << 8) | p[7]), (int16_t)((p[8] << 8) | p[9]), p[10]};
        if (!g_cmd_have[k] || memcmp(cur, g_cmd_ap[k], sizeof cur)) {
            memcpy(g_cmd_pr[k], cur, sizeof cur);
            g_cmd_have[k] = 1;
        }
        int16_t w[4];
        memcpy(w, g_cmd_pr[k], sizeof w);
        if (on) { w[0] = (int16_t)(CMD_Y + CMD_PITCH * k); w[1] = (int16_t)g_cmd_rw; w[2] = CMD_H; w[3] = CMD_FLAGS; }
        p[2] = (uint8_t)((uint16_t)w[0] >> 8); p[3] = (uint8_t)w[0];
        p[6] = (uint8_t)((uint16_t)w[1] >> 8); p[7] = (uint8_t)w[1];
        p[8] = (uint8_t)((uint16_t)w[2] >> 8); p[9] = (uint8_t)w[2];
        p[10] = (uint8_t)w[3];
        memcpy(g_cmd_ap[k], w, sizeof w);
    }
}

static void cmd_rects(int32_t r[10][4]) {  /* the records 0x33..0x3c as they are now: x, y, w, h */
    memset(r, 0, 10 * 4 * sizeof(int32_t));
    uint64_t gc = game_class();
    uint64_t tp = gc ? rd64(gc + LAYOUT_TAB) : 0;
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    for (int k = 0; k < 10; k++) {
        uint8_t *p = tab + 14 * (0x33 + k) + 5;
        r[k][0] = (int16_t)((p[0] << 8) | p[1]); r[k][1] = (int16_t)((p[2] << 8) | p[3]);
        r[k][2] = (p[6] << 8) | p[7]; r[k][3] = (p[8] << 8) | p[9];
    }
}

/* the main menu's hit cells (MenuClass = GameClass + 0x34460, widget table +0x8a4, 32 x 0x18 bytes {id, x, y, w, h, flags}) were built from
 * the old records: an entry of 0x33..0x3c that still holds the old rect is rewritten to the new one (a flip of the controller UI in auto
 * mode, or a window resize while it is on) */
static void widget_ctrl(int32_t o[10][4], int32_t n[10][4]) {
    uint64_t gc = game_class();
    if (!gc) return;
    for (int e = 0; e < 32; e++) {
        uint64_t a = gc + MENU + cui_off(CUI_MENU_ZONES) + cui_off(CUI_ZONE_STRIDE) * e;
        int32_t id = rd32(a);
        if (id < 0x33 || id > 0x3c) continue;
        int k = id - 0x33;
        if (rd32(a + ZX) != o[k][0] || rd32(a + ZY) != o[k][1] || rd32(a + ZW) != o[k][2] || rd32(a + ZH) != o[k][3]) continue;
        cui_wr32(a + ZX, n[k][0]); cui_wr32(a + ZY, n[k][1]); cui_wr32(a + ZW, n[k][2]); cui_wr32(a + ZH, n[k][3]);
    }
}

/* the widest of the ten labels with the game's string width, once every label string is loaded (the pointers are kept: a different language
 * or a reload measures again); g_cmd_s = the window's slack, 0 until then */
static void cmd_measure(void) {
    uint64_t gc = game_class();
    void *c = cui_cur_hook();
    if (!gc || !c) return;
    uint64_t tp = rd64(gc + LAYOUT_TAB), tbl = rd64(gc + cui_off(CUI_GAME_4DE00)), gfx = rd64(gc + cui_off(CUI_GAME_172F8));
    if (!tp || !tbl || !gfx) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    if (((tab[0] << 8) | tab[1]) < 0x100) return;
    uint64_t str[10];
    for (int k = 0; k < 10; k++) {
        uint8_t *r = tab + 14 * (0x33 + k);
        int idx = r[4] | ((int8_t)r[3] << 8);
        str[k] = rd64(tbl + cui_ptr_size * (int64_t)idx);
        if (!str[k]) return;
    }
    if (!memcmp(str, g_cmd_str, sizeof str) && g_cmd_s >= 0 && g_cmd_tw[0]) return;
    int mx = 0;
    for (int k = 0; k < 10; k++) {
        int w = cui_str_width(c, str[k]);
        if (w <= 0 || w > 400) return;
        g_cmd_tw[k] = w;
        if (w > mx) mx = w;
    }
    memcpy(g_cmd_str, str, sizeof str);
    int need = CMD_PAD_L + mx + CMD_PAD_R;
    g_cmd_s = need < CMD_WIN_W ? CMD_WIN_W - need : 0;
    g_cmd_rw = CMD_WIN_W - g_cmd_s - CMD_PAD_L - 8;
    if (g_enh_log) cl_log("enh: cmd window label width %d -> shrink %d row w %d\n", mx, g_cmd_s, g_cmd_rw);
}

/* the main page's two item lists (JobsMenuItemListControl: the party list at x 3, w 369 [+ g_cmd_s], and the member-pick prompt list at the command
 * window) are sized once, when InitMenuItemCtrl builds them; a look flip while the page stays open (controller_ui=auto) moves them in place from
 * their recorded grid-look geometry. An entry is dropped when the item's vtable, id or last written x / w no longer match (freed memory). */
static struct { uint64_t it, vt; int id; float bx, bw, lx, lw; int kind; } g_pl[2];
static void pl_note(int k, uint64_t it) {
    int on = g_cmd_on && g_cmd_s;
    float x = rdf(it + IX), w = rdf(it + IW);
    g_pl[k].it = it; g_pl[k].vt = rd64(it); g_pl[k].id = (int)rd32(it + cui_off(CUI_ITEM_8)); g_pl[k].kind = k;
    g_pl[k].bx = k ? x - (on ? g_cmd_s : 0) : x;
    g_pl[k].bw = k ? w + (on ? g_cmd_s : 0) : w - (on ? g_cmd_s : 0);
    g_pl[k].lx = x; g_pl[k].lw = w;
}
static void pl_sync(void) {
    int on = g_cmd_on && g_cmd_s;
    for (int k = 0; k < 2; k++) {
        if (!g_pl[k].it) continue;
        uint64_t it = g_pl[k].it;
        if (rd64(it) != g_pl[k].vt || (int)rd32(it + cui_off(CUI_ITEM_8)) != g_pl[k].id || rdf(it + IX) != g_pl[k].lx || rdf(it + IW) != g_pl[k].lw) { g_pl[k].it = 0; continue; }
        float x = k ? g_pl[k].bx + (on ? g_cmd_s : 0) : g_pl[k].bx;
        float w = k ? g_pl[k].bw - (on ? g_cmd_s : 0) : g_pl[k].bw + (on ? g_cmd_s : 0);
        if (x == g_pl[k].lx && w == g_pl[k].lw) continue;
        { /* the child items (array +0xb0, count +0xac, rects relative to the list) were built to the list's width: follow its change; only
           * children that still span the list (w == its last width) are touched */
          uint64_t ca = rd64(it + cui_off(CUI_ITEM_B0)); int cn = (int)rd32(it + cui_off(CUI_ITEM_AC));
          if (ca && cn > 0 && cn <= 16)
              for (int i = 0; i < cn; i++) { uint64_t c = rd64(ca + cui_ptr_size * i); if (c && rdf(c + IW) == g_pl[k].lw) wrf(c + IW, w); } }
        wrf(it + IX, x); wrf(it + IW, w);
        g_pl[k].lx = x; g_pl[k].lw = w;
        if (g_enh_log) cl_log("enh: item list %d x %g w %g\n", k, x, w);
    }
}

void cmdlay_sync(int dx, int cmd) {
    if (!g_enh_log) g_enh_log = getenv("FFD_ENH_LOG") || getenv("FFD113_ENH_LOG") ? 1 : 0;
    static int s_last;
    if (cmd) cmd_measure();
    /* a tap in auto mode switches the presentation at once, but its hit test runs a few frames later: the window rows stay the hit cells (and
     * the look) for CMD_HOLD frames so the tap lands on the row the player saw, then the grid comes back */
    if (!cmd && g_cmd_last && g_cmd_hold < CMD_HOLD) { g_cmd_hold++; cmd = 1; }
    else if (cmd || !g_cmd_last) g_cmd_hold = 0;
    if (!dx && !g_lay_dx && !cmd && !g_cmd_last) return;
    int32_t o[10][4], n[10][4];
    int hit = cmd != g_cmd_last || (cmd && (dx != g_lay_dx || g_cmd_s != s_last));
    s_last = g_cmd_s;
    if (hit) cmd_rects(o);
    g_cmd_on = cmd;
    layout_apply(dx, 0);
    layout_ctrl(cmd);
    if (hit) { cmd_rects(n); widget_ctrl(o, n); }
    g_lay_dx = dx;
    g_cmd_last = cmd;
    pl_sync();
}

/* DrawMemberInfo: the member-row records spread only on the main menu's own party list (menu mode 0 / 7 / 9). Walk leftover (12-08 night):
 * MenuClass+0x10 keeps its last value while the menu is closed, so the save scene's overwrite confirm (DrawSaveSlotInfo's party list, window
 * 0x2a not widened there) got the spread HP / MP columns under its File panel: only with the menu up (+0x34460) and no save scene (+0x4e0c8). */
void cmdlay_member_scope(int on) {
    uint64_t gc = game_class();
    int mode = gc && rd8(gc + MENU) && !rd8(gc + cui_off(CUI_GAME_4E0C8)) ? (int)rd32(gc + MENU + cui_off(CUI_MENU_10)) : -1;
    if (!g_cmd_on || !g_cmd_s || (mode != 0 && mode != 7 && mode != 9)) return;
    if (on) layout_apply(g_lay_dx, 2);
    else layout_apply(g_lay_dx, 3);
}

void cmdlay_scope(int on, int dx) {
    if (on) { if (g_lay_scope++ == 0 && (dx || (g_cmd_on && g_cmd_s))) layout_apply(dx, 1); }
    else if (--g_lay_scope == 0 && (g_lay_dx || (g_cmd_on && g_cmd_s))) layout_apply(g_lay_dx, 0);
}

int cmdlay_id_patched(int id) { return layout_id_patched(id); }
int cmdlay_wanted(int dx) { return dx || g_lay_dx || (g_cmd_on && g_cmd_s); }
int cmdlay_dx(void) { return g_lay_dx; }
void cmdlay_list_note(int k, uint64_t item) { pl_note(k, item); }

/* owner 12-08 (walk W16, mockup B with the owner's changes): the name entry screen (menu mode 0xf) in controller mode, one centred column:
 * portrait (record 0x15f) + name line (0x160) with the hint (0x161) right under the line as the top group, the character description
 * (0x15d, multi-line, left-anchored) below it, the Reset | Accept row (padui name_row, y 240) at the bottom; even gaps. The records' x / y are
 * patched from pristine copies while the screen is up in controller mode and put back otherwise. The description is centred by a per-language
 * width (the longest line of the three-line descriptions measured in en / ja / fr shots). Moved here from enhance.c (12-10) for 1.1.3 parity. */
#define NM_N 4
static const int k_nm_id[NM_N] = {0x15d, 0x15f, 0x160, 0x161};
static uint8_t g_nm_pr[NM_N][4], g_nm_ap[NM_N][4];
static char g_nm_have;
void cmdlay_name(void) {
    uint64_t gc = game_class();
    uint64_t tp = gc ? rd64(gc + LAYOUT_TAB) : 0;
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    if (((tab[0] << 8) | tab[1]) <= 0x161) return;
    for (int k = 0; k < NM_N; k++) {
        uint8_t *p = tab + 14 * k_nm_id[k] + 5;
        if (!g_nm_have || memcmp(p, g_nm_ap[k], 4)) memcpy(g_nm_pr[k], p, 4);
    }
    g_nm_have = 1;
    int on = ctrlui_active() && (rd32(gc + MENU) & 0xff) && rd32(gc + MENU + cui_off(CUI_MENU_10)) == 0xf;
    int dw = font_language == 0 ? 248 : font_language == 2 ? 236 : 208;  /* description width (virtual) */
    const int16_t xy[NM_N][2] = {{(int16_t)(320 - dw / 2), 145}, {220, 58}, {268, 42}, {268, 76}};
    for (int k = 0; k < NM_N; k++) {
        uint8_t *p = tab + 14 * k_nm_id[k] + 5, w[4];
        memcpy(w, g_nm_pr[k], 4);
        if (on) { w[0] = (uint8_t)((uint16_t)xy[k][0] >> 8); w[1] = (uint8_t)xy[k][0]; w[2] = (uint8_t)((uint16_t)xy[k][1] >> 8); w[3] = (uint8_t)xy[k][1]; }
        memcpy(p, w, 4);
        memcpy(g_nm_ap[k], w, 4);
    }
}

/* moved here from enhance.c (12-10) for 1.1.3 parity: the compact save list rows and the config page-0 body */
/* the compact row: line 1 (y 72) File / chapter / place 0x137 / Time label + value, line 2 (y 90) name, LV, job, HP block (x 330), MP block (x 470);
 * the JLV (0x133-0x135) and the portrait (0x136) are dropped. p = rec + 5: x at p[0..1], y at p[2..3] (BE s16) */
#define SAVE_ROW_H 44
#define SAVE_DY 3  /* the two lines (and the hand, which follows 0x120) centred in the 44-high row */
static void save_rec(int id, uint8_t *p) {
    int x = (int16_t)((p[0] << 8) | p[1]), y = (int16_t)((p[2] << 8) | p[3]);
    switch (id) {
    case 0x120: x = 32; y = 72 + SAVE_DY; break;
    case 0x123: x = 132; y = 72 + SAVE_DY; break;
    case 0x137: x = 280; y = 72 + SAVE_DY; break;  /* backlog #2 (B53): was 304 / 410 / 526, the longest place names (en 200 units, */
    case 0x129: x = 488; y = 72 + SAVE_DY; break;  /* fr 196, ja 191) ran into "Time"; now they end by 480, "Temps" by 531, the */
    case 0x138: x = 580; y = 72 + SAVE_DY; break;  /* value is right-aligned at 580 (the row frame ends near 592), the chapter by 269 */
    case 0x12a: x = 36; y = 90 + SAVE_DY; break;
    case 0x126: x = 140; y = 90 + SAVE_DY; break;
    case 0x12c: x = 204; y = 90 + SAVE_DY; break;
    case 0x12b: x = 226; y = 90 + SAVE_DY; break;
    case 0x127: case 0x12d: case 0x12e: case 0x12f: x += 294; y = 90 + SAVE_DY; break;
    case 0x128: case 0x130: case 0x131: case 0x132: x += 254; y = 90 + SAVE_DY; break;
    case 0x133: case 0x134: case 0x135: case 0x136: y = -2000; break;
    case 0x122: y -= (88 - SAVE_ROW_H) / 2 - SAVE_DY; break;  /* "Empty" label, centred in an 88-high box (h is not read): centre it in the compact row */
    default: return;
    }
    p[0] = (uint8_t)((uint16_t)x >> 8); p[1] = (uint8_t)x; p[2] = (uint8_t)((uint16_t)y >> 8); p[3] = (uint8_t)y;
}

/* Controller UI step 6c: the compact save list (6 rows of 44, two text lines). Records 0x120..0x138 (x, y, w, h, flags) are replaced while
 * ctrlui_active(), from a pristine copy of the whole record (restored when off); no effect when off. */
#define SAVE_R0 0x120
#define SAVE_RN 25
static uint8_t g_sv_pr[SAVE_RN][14], g_sv_ap[SAVE_RN][14];
static char g_sv_have[SAVE_RN];
void cmdlay_save(int on) {
    uint64_t gc = game_class();
    if (!gc) return;
    uint64_t tp = rd64(gc + LAYOUT_TAB);
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    if (((tab[0] << 8) | tab[1]) <= SAVE_R0 + SAVE_RN) return;
    for (int k = 0; k < SAVE_RN; k++) {
        uint8_t *p = tab + 14 * (SAVE_R0 + k);
        if (!g_sv_have[k] || memcmp(p, g_sv_ap[k], 14)) { memcpy(g_sv_pr[k], p, 14); g_sv_have[k] = 1; memcpy(g_sv_ap[k], p, 14); }
        uint8_t w[14];
        memcpy(w, g_sv_pr[k], 14);
        if (on) save_rec(k + SAVE_R0, w + 5);
        memcpy(p, w, 14);
        memcpy(g_sv_ap[k], w, 14);
    }
}

/* Backlog #2 (B53, 12-13): the save / load confirm page's member list (a JobsMenuItemListControl drawn by DrawSaveSlotInfo's MenuWidget::Draw)
 * draws its down arrow bottom-centre at y = the list height, over the last row's "MP"; SAVEINFO_ARROW_DY lower it sits on the window frame.
 * The list class is used elsewhere, so only while DrawSaveSlotInfo draws that list (both looks, both engines). One log line the first time. */
#define SAVEINFO_ARROW_DY 8.0f
static int g_saveinfo_list;
void cmdlay_saveinfo_list(int on) { g_saveinfo_list = on; }
float cmdlay_saveinfo_arrow_y(float y) {
    if (!g_saveinfo_list) return y;
    static int logged;
    if (!logged) { logged = 1; rt_log("saveinfo: confirm-page down arrow y %.0f -> %.0f\n", y, y + SAVEINFO_ARROW_DY); }
    return y + SAVEINFO_ARROW_DY;
}
#ifndef FFD_V113
/* the generator's SAVEUI_PRE: around DrawSaveSlotInfo's bl MenuWidget::Draw (0x3ee8bc, return at 0x3ee8c0) and the down arrow's
 * bl DrawIcon in JobsMenuItemListControl::Draw (0x3f6460, flags 0x22; y in s1) */
void rt_saveui_pre(ctx_t *c, uint64_t addr) {
    if (addr == 0x3ee8bc) g_saveinfo_list = 1;
    else if (addr == 0x3ee8c0) g_saveinfo_list = 0;
    else if (addr == 0x3f6460) c->v[1].f[0] = cmdlay_saveinfo_arrow_y(c->v[1].f[0]);
}
#endif

/* Config page 1 in controller mode (B41): the Control row is dropped (6d), so the page body (record 0x19a, (0, 72, 640, 264), shared by the three
 * pages) ends one row (65) earlier while MenuClass (GameClass + 0x34460) shows the config (+0x10 == 8) on page 0 (+0x28); restored otherwise */
static uint8_t g_cb_pr[16], g_cb_ap[16];  /* tab + 14 * id spans the record from 2 bytes before it (the table's 2-byte header): h is bytes 13..14 */
static char g_cb_have;
void cmdlay_cfgbody(void) {
    uint64_t gc = game_class();
    if (!gc) return;
    uint64_t tp = rd64(gc + LAYOUT_TAB);
    if (!tp) return;
    uint8_t *tab = (uint8_t *)cui_hptr(tp);
    if (((tab[0] << 8) | tab[1]) <= 0x19a) return;
    uint8_t *p = tab + 14 * 0x19a;
    if (!g_cb_have || memcmp(p, g_cb_ap, 16)) { memcpy(g_cb_pr, p, 16); g_cb_have = 1; memcpy(g_cb_ap, p, 16); }
    int on = ctrlui_active() && (rd32(gc + MENU) & 0xff) && rd32(gc + MENU + cui_off(CUI_MENU_10)) == 8 && rd32(gc + MENU + cui_off(CUI_MENU_28)) == 0;
    uint8_t w[16];
    memcpy(w, g_cb_pr, 16);
    if (on) { int h = (w[13] << 8 | w[14]) - 65; w[13] = (uint8_t)(h >> 8); w[14] = (uint8_t)h; }
    memcpy(p, w, 16);
    memcpy(g_cb_ap, w, 16);
}
