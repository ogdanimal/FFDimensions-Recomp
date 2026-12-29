/* Controller UI step 2a (docs/NOTES.md, docs/CONTROLLER-UI.md): hide the touch-only furniture of the field and the title while
 * ctrlui_active(). Hide = skip the draw only; hit tests and the items' visible byte are never touched (B31 Q2/Q6/Q8).
 * The generator emits `if (g_cui_on && rt_ctrlui(c, off)) return;` / `if (g_cui_on) rt_ctrlui_pre(c, addr);` (CTRLUI_HOOKS, CTRLUI_PRE);
 * g_cui_on is 0 with controller_ui=off, so the default game path is unchanged. */
#include "win32.h"  /* clock_gettime on Windows; before runtime.h */
#include "runtime.h"
#include "cui_eng.h"
#include "wsaxis.h"
#include "textwrap.h"
#include "../gfx/gl1.h"
#include "cmdlay.h"
#include "portraits.h"
#include "font.h"
#include "testhooks.h"

#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>

#ifdef FFD_V113  /* 1.1.3: the same cases, a g32 call hook per address (cui_eng113.c); ffd_rt.h declares the 1.2.0 ctx_t signatures */
#define rt_ctrlui rt_ctrlui113
#define rt_ctrlui_pre rt_ctrlui_pre113
#endif
#define O(id) cui_off(id)  /* struct offset of a named id (cui_eng.h) */
#ifdef FFD_V113
int ctrlui_w_pre113(cui_hook_t c, uint64_t addr);
#define ctrlui_w_pre ctrlui_w_pre113
int abilpage_pre113(cui_hook_t c, uint64_t addr);
#define abilpage_pre abilpage_pre113
void abilpage_job_level113(cui_hook_t c, int slide);
#define abilpage_job_level abilpage_job_level113
int equippage_pre113(cui_hook_t c, uint64_t addr);
#define equippage_pre equippage_pre113
int magicpage_pre113(cui_hook_t c, uint64_t addr);
#define magicpage_pre magicpage_pre113
#else
int ctrlui_w_pre(cui_hook_t c, uint64_t addr);
int abilpage_pre(cui_hook_t c, uint64_t addr);
void abilpage_job_level(cui_hook_t c, int slide);
int equippage_pre(cui_hook_t c, uint64_t addr);
int magicpage_pre(cui_hook_t c, uint64_t addr);
#endif
extern int g_band_nobleed;
static int g_bl_nobleed;  /* the band skill / item list window (0x38886c) set g_band_nobleed: cleared after its list's rows */

/* Fix 5 step 1: the battle bottom band (controller mode). It spans -dx+4 .. 640+dx-4 (game units), three slots 120 : 252 : 140 with 4-unit gaps;
 * enemy names in slot 1, the party window in slot 2 (slot 3 = commands, step 2). All band windows keep the party window's h 109; the band sits band_up()
 * above the game's y 275 so the prompt bar (5% of the height = 19.2 units) leaves all five party rows visible (B41: ActivePartyCount 5, guests fill row 5) */
static const int k_battle_bar = 0;  /* promptbar.c draws no bar in battle (only the Auto / Escape badge at the top) */
/* the raise is the prompt bar's overlap with the picture (bar = 5% of the window height, at least 24 px, as promptbar.c; the picture is (640 + 2dx) x 384
 * fitted and centred): 20 units at 16:9, 0 when the letterbox below the picture holds the bar (a 4:3 window) */
static int bar_up(void) {
    if (!k_battle_bar) return 0;  /* owner 12-08: no prompt bar in battle, the band keeps the original y 275 (the scene shift / tap mapping are idle) */
    int dw = 0, dh = 0;
    cui_window_size(&dw, &dh);
    if (dw <= 0 || dh <= 0) return 20;
    float W = 640.0f + 2.0f * (float)cui_ws_dx(), sx = (float)dw / W, sy = (float)dh / 384.0f, sc = sx < sy ? sx : sy;
    int bh = dh * 5 / 100;
    if (bh < 24) bh = 24;
    if (bh > dh / 3) bh = dh / 3;
    float over = (float)bh - ((float)dh - 384.0f * sc) * 0.5f;
    if (over <= 0) return 0;
    int up = (int)(over / sc + 0.999f);
    return up > 40 ? 40 : up;
}
/* owner 12-13 night (the FF6 Pixel Remaster layout): the band sits BAND_LIFT units off the bottom edge (the owner-approved
 * margin; v0.1.5: not a workaround, the RP5 strip was ours, BACKLOG #13); the battlefield itself is not moved (bar_up, 0 with no prompt bar) */
#define BAND_LIFT 20
/* owner 12-18 (F1 "Battle window position: Lower", mockup pixtest/p2/battle-menu-options.png): the band BAND_LOWER units closer to the edge */
#define BAND_LOWER 16
static int band_up(void) { return bar_up() + BAND_LIFT - (rt_bui_lower() ? BAND_LOWER : 0); }
#define BAND_UP band_up()
#define BAND_Y (275 - band_up())
/* order B (owner 12-11): below 5:3 the battle UI sits flush with the bottom edge, dy lower. The window draws (party / enemy / target mode)
 * run inside BattleDraw's translate by dy (enhance.c / enhance113.c), so they keep BAND_Y; widget items (docked list, name tab, L / R
 * arrows) are not translated and take BAND_YI. */
#define BAND_YI (BAND_Y + cui_ws_dy())
/* owner 12-13 night (FF6 Pixel Remaster layout): [command][enemy][party] side by side across the band. The command slot (CMD_W, band left) is
 * empty while waiting; the enemy window takes what the party window (PARTY_W: name .. status columns, 360 + margins) leaves */
#define CMD_W WS_BAND_CMD_W  /* owner 12-14: "Black Magic" at full size: labels left-aligned after the hand (textfit), ~82 units of room */
#define ENEMY_W WS_BAND_ENEMY_W  /* owner 12-13 night ("even out the spacing"): the enemy window keeps 140, the party window gets the rest (404 .. 440) */
/* #16 hand rule (owner 12-14, spacing A: text 32 in, hand 22 before it; in ink: label 33.5 from the frame, hand-left to label-left 27.7):
 * BL_HAND_IN moves a band list's rows (hand and labels: the list's own spacing is already 28) 2 left; the equip change's candidate list
 * moves its labels EQ_LIST_IN left and its hand back right by the same (its hand sat 31.3 before the label) */
#define DOCK_IN 6   /* #16 hand rule (owner spacing A): a docked list's rows (command / target) start this far left of its window */
#define DOCK_HAND 5  /* ... and its hand comes this much closer to the label (the docked rows had the hand 32..33 before the label) */
/* a docked list's text lies 1 lower than half the pitch (the game cuts 10.5 to 10), level with the party window's rows; its hand 2 lower, so
 * the first row's stays inside the frame */
#define DOCK_TEXT_DY 1.0f
#define DOCK_HAND_DY 2
#define WM_IN 15    /* #16 hand rule: the world-map viewer's place list */
#define WM_HAND 8
static uint64_t g_wm_list;
#define MI_PORTRAIT 9   /* #16: member-list portraits (look 0): hand-left -> portrait-left 18.8 + 9 */
#ifdef FFD_V113
#define MI_HAND 5       /* #16: target-pick hand (looks 1 / 2); 1.1.3's hand sits ~2 further right (measured 12-15) */
#else
#define MI_HAND 7       /* #16: target-pick hand (looks 1 / 2) */
#endif
/* Portraits (M, 0.9.3): the thin line between a member row and the one above it, drawn with the row (the party's first member has none above). The rows'
 * records are no guide to the order (they lie by member id at times, by the party's order at others): the party list says who is first. */
static void pt_row_line(cui_hook_t c, int id, int back);
static int g_mi_draw, g_mi_look;
#define BL_HAND_IN 2
static int is_docked(uint64_t list);
static uint64_t g_cc_list;  /* #16: the chapter prompt's choice list (0x3b5e38) */
int ctrlui_hand_dx(uint64_t list) {
    if (!ctrlui_active() || !list) return 0;
    if (list == g_wm_list) return WM_HAND;
#ifdef FFD_V113
    if (list == g_cc_list) return 1;  /* #16: 1.1.3's chapter-prompt hand sits 1 further left (measured 12-15) */
#endif
    return is_docked(list) ? DOCK_HAND : 0;
}
int ctrlui_hand_dy(uint64_t list) { return ctrlui_active() && is_docked(list) ? DOCK_HAND_DY : 0; }
/* #16 (owner 12-14, B5): the equip header's two groups on their own sides and centred in their halves: L-Hand <icon> <item> on the
 * left half, R-Hand <icon> <item> on the right (hand 1 = L-Hand, hand 0 = R-Hand; vis = 1 - hand). The header item sits at the window's
 * left (0x3887fc), so its local x runs 0 .. 640 + 2 dx; each group = pill (EQ_PILL) + 8 + label + 10 + icon + item name (icon -> name 22,
 * the game's), placed by drawn widths: the labels are drawn with the renderer's drawn-width centring (padui_centre_text), the names' drawn
 * width = game width x the labels' drawn / game ratio; widths are the last frame's (names are stable while the screen is up). */
#define EQ_PILL 26  /* the room before a hand's label: the hand cursor (12-24; it was the LB / RB pill) */
static struct { float wl[2], wn[2], ratio; int has[2], seen[2], lab_i, lab_on, frame; } g_eqh = {{40, 40}, {80, 80}, 0.85f, {1, 1}, {0, 0}, -1, 0, -1};
/* owner 12-24 (issue #24): the equipment change stands in the band as the item list: the header in the place of the item list's name window */
#define HELP_H 30  /* the battle help line's window */
#define EQ_HDR_H 25
#define EQ_HDR_Y (BAND_Y - HELP_H - EQ_HDR_H)
static int band_left(void);
int ctrlui_eq_left(void) { return band_left(); }
int ctrlui_eq_width(void) { return ws_band_w(cui_ws_dx()); }
float ctrlui_eq_mid_y(void) { return (float)(EQ_HDR_Y + cui_ws_dy()) + (float)EQ_HDR_H * 0.5f; }  /* the header's middle (widget units) */
static float eqh_L0(int h) {  /* the label's left (header-local) for hand h */
    float H = (float)ws_band_w(cui_ws_dx()) * 0.5f, vis = (float)(1 - h);
    float G = EQ_PILL + 8.0f + g_eqh.wl[h] + (g_eqh.has[h] ? 10.0f + 22.0f + g_eqh.wn[h] : 0.0f);
    return vis * H + (H - G) * 0.5f + EQ_PILL + 8.0f;
}
float ctrlui_eq_label_left(int h) { return (float)band_left() + eqh_L0(h); }  /* game x of hand h's label (padui) */
float ctrlui_eq_right(int h) { return (float)band_left() + eqh_L0(h) + g_eqh.wl[h] + 32.0f + g_eqh.wn[h]; }  /* the right end of hand h's item name */
int ctrlui_eq_swap(void) { return ctrlui_active(); }
static int band_left(void) { return -cui_ws_dx() + WS_BAND_IN; }
int ctrlui_band_dx(void) { return cui_ws_dx(); }  /* #16: the band window's extra width each side (textfit113.c's header) */
static void band_rects(int *el, int *ew, int *pl, int *pw) { ws_band_rects(cui_ws_dx(), el, ew, pl, pw); }  /* (wsaxis.h, shared with the settings Preview) */
static int cmd_w(void) { return CMD_W; }
static int party_shift(void) {  /* the translate of DrawPlayerParamWindow's contents: window (168) at pl, so name (x 180) at pl + 12 */
    int el, ew, pl, pw;
    band_rects(&el, &ew, &pl, &pw);
    return pl - 168;
}
#ifndef TAB_H
#define TAB_H 32  /* the battle name tab height (was 24: the button frame's fill kept its inset and poked out of the rounded ends) */
#endif
static int g_band_pushed, g_band_name_w;
static uint64_t g_bg_gfx;  /* set between the DrawBtlBg push and pop (owner 12-08) */
static int g_field_shift;  /* the battlefield shift the last BattleDraw used (game units), for taps (rt_battle_tap_y) */
static uint64_t g_band_gfx;
/* fix 5 step 2: slot 3 (the command / target list), right of the party window up to 640 + dx - 4 */
static void band_slot3(int *cl, int *cw) {
    int el, ew, pl, pw, dx = cui_ws_dx();
    band_rects(&el, &ew, &pl, &pw);
    *cl = pl + pw + 4;
    *cw = 640 + dx - 4 - *cl;
}
static uint64_t g_dock_list;  /* the docked command / target list (its frame is drawn without the edge bleed) */

/* fix 5 step 2: dock a battle JobsMenuListControl (command or target list, both read rodata 0x16fbb0 = (498, 54, 140, 220), pitch 216/(g+5) = 43,
 * cell 136) into band slot 3: rect = slot 3 (y BAND_Y, h 109; the list draws its rows 2 below its top inside a (w-4, h-4) scissor, so rows start at 277 as the
 * party rows do), pitch = the party rows' (105 / ActivePartyCount, 21 with the usual 5 slots), cell width = the slot, the frame = one DrawWindow. */
/* rows of a docked list = the party window's rows (g_ActivePartyCount via the GOT 0x45ca60, 5 here), pitch = 105 / rows as the party rows */
static void dock_rows(int *n, int *pitch) {
    uint64_t pp = cui_rd_ptr(cui_img(CUI_IMG_ACTIVEPARTY_GOT));
    int k = pp ? cui_rd32(pp) : 5;
    static int logged = -1;
    if (k != logged) { logged = k; rt_log("ctrlui: battle band, g_ActivePartyCount %d\n", k); }
    if (k < 1 || k > 5) k = 5;
    int p = 105 / k;
    if (p < 21) p = 21;
    if (p > 26) p = 26;
    *n = k; *pitch = p;
}
static void dock_list_at(uint64_t list, int cl, int cw) {
    int n, pitch;
    dock_rows(&n, &pitch);
    /* #16 hand rule: the rows sit DOCK_IN left of the window (drawn at local DOCK_IN, 0x3f4980), so the labels are 32 in (were 38) */
    cui_wrf(list + O(CUI_ITEM_28), (float)(cl - DOCK_IN)); cui_wrf(list + O(CUI_ITEM_2C), (float)BAND_YI);
    cui_wrf(list + O(CUI_ITEM_30), (float)cw); cui_wrf(list + O(CUI_ITEM_34), (float)(n * pitch + 4));  /* one row per party row (the band is above the prompt bar); the window (109 high) is drawn at the list's Draw entry */
    cui_wrf(list + O(CUI_ITEM_D0), (float)cw); cui_wrf(list + O(CUI_ITEM_D8), (float)cw * 0.5f);
    cui_wrf(list + O(CUI_ITEM_D4), (float)pitch); cui_wrf(list + O(CUI_ITEM_DC), (float)pitch * 0.5f + DOCK_TEXT_DY);
    cui_wr32(list + O(CUI_ITEM_AC), 0);  /* no list frame of its own */
    g_dock_list = list;
}
static void dock_list(uint64_t list) { dock_list_at(list, band_left(), CMD_W); }  /* the command list: the band's left slot */
static void dock_target(uint64_t list) { int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw); dock_list_at(list, el, ew); }  /* the target list: over the enemy window */

/* FieldClass = GameClass + 0x350d0 (GameClass = *g_myApplet, as enhance.c / padui.c) */
static int g_shop_hand[2];  /* x of the hand before the shop's Buy / Sell label (0x4081c0 / 0x4082a4, drawn before it) */
static uint64_t field_class(void) {
    uint64_t app = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET));
    uint64_t gc = app ? cui_rd_ptr(app) : 0;
    return gc ? gc + O(CUI_GAME_FIELD) : 0;
}

/* a docked list: the last one docked, or the battle command list (BattleClass+0x6e50). B from target select returns to the command list without a
 * new SetBtlPlayerCommand, so g_dock_list still named the target list and the command list lost its window */
static int is_docked(uint64_t list) {
    if (!list) return 0;
    if (list == g_dock_list) return 1;
    uint64_t f = field_class();
    if (!f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
    return list == cui_rd_ptr(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E50));
}

/* fix 5 step 2 / 3: in a battle the Back pill (500 + dx, 8, 136 x 40; B is the pad's Back: target select, skill / item / equip screens) and, in target select,
 * the touch-only group-swipe pill (icon 0xa3 at item +0xa8, y 233) are not drawn; their hit rects stay. The "all" button (icon 0xa1) stays drawn */
static int btl_hidden_pill(uint64_t item) {
    uint64_t gc = field_class();
    if (!gc) return 0;
    gc -= O(CUI_GAME_FIELD);
    if (cui_rd32(gc + O(CUI_GAME_175F8)) != 4) return 0;
    float y = cui_rdf(item + O(CUI_ITEM_2C)), w = cui_rdf(item + O(CUI_ITEM_30)), h = cui_rdf(item + O(CUI_ITEM_34)), dy = (float)cui_ws_dy();
    if (y > 8.0f) y -= dy;  /* order B: battle items sit dy lower (AddItem) */
    if (y == 8.0f && w == 136.0f && h == 40.0f) return 1;
    if (cui_rdf(item + O(CUI_ITEM_28)) < -1000.0f) return 1;  /* #11 P4: the capsule and its arrows, parked off screen */
    if (ctrlui_active() && y == 233.0f) {  /* FF6PR layout (owner 12-13 night): the target select's all pill (ids -2 / -4) and side pill (-5 / -3) are not drawn
                                            * either; X / Left / Right still tap them (padui), the hint line above the target window names them */
        int32_t id = (int32_t)cui_rd32(item + O(CUI_ITEM_8));
        if (id == -2 || id == -3 || id == -4 || id == -5) return 1;
    }
    return (cui_rd32(gc + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_7C4C)) & 0xff) && cui_rd32(item + O(CUI_ITEM_A8)) == 0xa3 && y == 233.0f;
}
int ctrlui_btl_hidden(uint64_t item) { return btl_hidden_pill(item); }
/* owner 12-14 (the turn marker at Aigis's gap over every head; B: anim rects are 48x48 at (-24, -24), sprites differ by transparent rows):
 * the acting member's head top relative to its anim point = min over the parts of frame 0 of its current anim of (part y + the first opaque
 * row of the part's rect in the paletted sheet). 0 = not found (the caller keeps its fixed offset). */
int ctrlui_battlefield_up(void) { return ctrlui_active() ? band_up() : 0; }  /* how far the 0x37ba38 group below draws the battlefield higher */
/* savedpics.c (the Active turn marker row's pictures): the party slot of the member whose turn it is, 0 = the one standing highest (nobody
 * stands over its head); -1 = none, or not a party member */
int ctrlui_actor_slot(void) {
    uint64_t f = field_class();
    if (!f) return -1;
    const uint64_t bc = f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE), who = cui_rd_ptr(bc + O(CUI_BATTLE_6E20)), acts = bc + O(CUI_BATTLE_ACTS);
    if (!who || who < acts || (who - acts) % O(CUI_BTLACT_SIZE)) return -1;
    const uint64_t i = (who - acts) / O(CUI_BTLACT_SIZE);
    return i < 5 ? (int)i : -1;
}
int ctrlui_actor_head_top(int *top) {
    uint64_t f = field_class();
    if (!f) return 0;
    uint64_t who = cui_rd_ptr(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E20)), obj = who ? cui_rd_ptr(who + O(CUI_WHO_OBJ)) : 0;
    if (!obj) return 0;
#ifdef FFD_V113
    enum { A1 = 0xdc, A0 = 0xd4, ANIMS = 0x108, FRAMES = 0x110, PARTS = 0x114, RECTS = 0x104, TEXP = 0x7c };
#else
    enum { A1 = 0xfc, A0 = 0xf4, ANIMS = 0x138, FRAMES = 0x148, PARTS = 0x150, RECTS = 0x130, TEXP = 0x98 };
#endif
    int32_t anim = (int32_t)cui_rd32(obj + A1);
    if (anim < 0) anim = (int32_t)cui_rd32(obj + A0);
    uint64_t anims = cui_rd_ptr(obj + ANIMS), frames = cui_rd_ptr(obj + FRAMES), parts = cui_rd_ptr(obj + PARTS), rects = cui_rd_ptr(obj + RECTS),
             texp = cui_rd_ptr(obj + TEXP);
    if (anim < 0 || anim > 512 || !anims || !frames || !parts || !rects || !texp) return 0;
    uint64_t fr = frames + (uint64_t)((int32_t)cui_rd32(anims + (uint64_t)anim * 16 + 4)) * 8;
    int np = (int16_t)cui_rd16(fr + 2), first = (int32_t)cui_rd32(fr + 4), best = 1000;
    if (np <= 0 || np > 16 || first < 0) return 0;
    for (int p = 0; p < np; p++) {
        uint64_t pt = parts + (uint64_t)(first + p) * 20, rc;
        int ri = (int16_t)cui_rd16(pt), py = (int16_t)cui_rd16(pt + 4);
        if (ri < 0) continue;
        rc = rects + (uint64_t)ri * 10;
        int ti = (int16_t)cui_rd16(rc), sx = (int16_t)cui_rd16(rc + 2), sy = (int16_t)cui_rd16(rc + 4), w = (int16_t)cui_rd16(rc + 6), h = (int16_t)cui_rd16(rc + 8);
        uint64_t tex = cui_rd_ptr(texp + (uint64_t)(ti < 0 ? 0 : ti) * (uint64_t)cui_ptr_size);
        if (!tex || cui_rd32(tex + 0x10) != 2 || w <= 0 || h <= 0 || w > 128 || h > 128 || sx < 0 || sy < 0) continue;
        int tw = (int32_t)cui_rd32(tex + 0x40);
        uint64_t px = cui_rd_ptr(tex + 0x48);
        if (!px || tw <= 0 || tw > 4096 || sx + w > tw) continue;
        for (int r = 0; r < h && py + r < best; r++)
            for (int x = sx; x < sx + w; x++) {
                uint8_t i = cui_rd8(px + 0x404 + (uint64_t)(sy + r) * (uint64_t)tw + (uint64_t)x);
                if (i && cui_rd8(px + 4 + (uint64_t)i * 4 + 3)) { if (py + r < best) best = py + r; break; }
            }
    }
    if (best >= 1000) return 0;
    *top = best;
    return 1;
}
/* owner 12-14: a battle list cell of this width is a docked list (the command window or the target list over the enemy window): its labels are
 * drawn left-aligned after the hand (textfit.c / textfit113.c), as FF6PR, so "Black Magic" keeps its full size */
int ctrlui_docked_cell(float w) {
    uint64_t f = field_class();
    if (!ctrlui_active() || !f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
    int el, ew, pl, pw;
    band_rects(&el, &ew, &pl, &pw);
    return (w > CMD_W - 1.5f && w < CMD_W + 1.5f) || (w > ew - 1.5f && w < ew + 1.5f);
}
int ctrlui_target_hint_pos(float *gx, float *gy) {
    if (!ctrlui_active()) return 0;
    int el, ew, pl, pw;
    band_rects(&el, &ew, &pl, &pw);
    *gx = (float)el; *gy = (float)BAND_YI;
    return 1;
}  /* walk W17: padui keeps the hidden pills out of d-pad moves */

/* issue #14 (12-17): the battle lists' help line is one line high, but the descriptions are broken by hand for the game's own two-line box
 * ("Reduces physical damage received by a\nsingle/all target(s)."): the second line was cut off. A description with a break is joined to one line
 * (textwrap.c) and drawn here, the game's own draw goes off screen; a line wider than the box (Bonecrusher, en / fr) is drawn smaller. Stat lines
 * in Chinese / Japanese ("... \u4f53\u529b\uff11\uff10\n\u77e5\u6027...") separate their values with spaces, so their join gets one too. 1 = drawn */
static int help_log(void) { static int on = -1; if (on < 0) on = test_getenv("FFD_FIT_LOG") != NULL; return on; }
static int battle_equip_state(void) {  /* the equipment change (4 R-Hand, 5 L-Hand) */
    const uint64_t f = field_class();
    const int st = f ? (int)cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18)) : 0;
    return st == 4 || st == 5;
}
/* issue #24: the description line tells about what the hand is on: the list's item, or on "Remove" the item in the chosen hand. The game takes the
 * menu holder's current widget (the list or the header), which a controller doesn't move: it is set for the one draw, equip_info_back after it.
 * An empty hand: an empty line. The list's rows: an item id, -1 = "Remove" or an empty cell */
static int g_info_pushed;  /* DrawSkillInfoWindow is moved: 1 above the band list, 2 above the equipment change */
static struct { uint64_t menu, cur, list; int row; } g_eqi;
static uint64_t g_eqi_name;  /* the item's name, noted where the game draws it */
static float g_eqi_w[2];  /* drawn widths: that name, "Remove" */
float ctrlui_eq_row_w(int remove) { return g_eqi_w[remove]; }
static int equip_info_pick(void) {
    const uint64_t f = field_class(), bc = f ? f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) : 0;
    if (!bc) return 0;
    const uint64_t menu = cui_rd_ptr(bc + O(CUI_BATTLE_6E70)), hdr = cui_rd_ptr(bc + O(CUI_BATTLE_EQLIST)), lists = cui_rd_ptr(bc + O(CUI_BATTLE_6E50));
    if (!menu || !hdr || !lists) return 0;
    const uint64_t list = lists + O(CUI_EQLIST_ROWS), rows = cui_rd_ptr(list + O(CUI_ITEM_C8));
    const int row = padui_list_row(list);
    const int id = row >= 0 && rows ? (int)cui_rd32(rows + (uint64_t)row * O(CUI_ROW_SIZE) + O(CUI_ROW_ID)) : 0;
    const int item = id > 0;
    g_eqi.menu = menu; g_eqi.cur = cui_rd_ptr(menu + O(CUI_EQMENU_CUR)); g_eqi.list = list; g_eqi.row = (int)cui_rd32(list + O(CUI_ITEM_F8));
    cui_wr_ptr(menu + O(CUI_EQMENU_CUR), item ? list : hdr);
    if (item) cui_wr32(list + O(CUI_ITEM_F8), (uint32_t)row);
    return 1;
}
static void equip_info_back(void) {
    if (!g_eqi.menu) return;
    cui_wr_ptr(g_eqi.menu + O(CUI_EQMENU_CUR), g_eqi.cur);
    cui_wr32(g_eqi.list + O(CUI_ITEM_F8), (uint32_t)g_eqi.row);
    g_eqi.menu = 0;
}
static int help_one_line(cui_hook_t c) {
    uint64_t str = cui_hook_arg(c, 2), gc = cui_hook_arg(c, 0);
    const char *t = str ? cui_cstr(str) : "", *test = test_getenv("FFD_TEST_HELP");  /* TEST: this text in place of every description ("|" = a break) */
    static char tb[700];
    if (test) { snprintf(tb, sizeof tb, "%s", test); for (char *q = tb; *q; q++) if (*q == '|') *q = '\n'; t = tb; }
    const char *nl = strchr(t, '\n'), *name = g_info_pushed == 2 && g_eqi_name ? cui_cstr(g_eqi_name) : NULL;
    if ((!nl && !name) || strlen(t) > 700) return 0;
    char in[1024], out[1024];
    size_t o = 0;
    if (name) {  /* the equipment change: "Healing Staff: ATK 15 .." (issue #24) */
        const unsigned char l = (unsigned char)name[0];
        o = (size_t)snprintf(in, 200, "%s%s", name, l >= 0xe3 && l <= 0xe9 ? "\xef\xbc\x9a" : ": ");
        if (o >= 200) o = 0;
    }
    int spaced = strchr(t, ' ') != NULL || strstr(t, "\xe3\x80\x80") != NULL;
    for (const char *q = t; *q && o + 2 < sizeof in; q++) {
        if (*q == '\r') continue;
        if (*q != '\n') { in[o++] = *q; continue; }
        while (o && in[o - 1] == ' ') o--;
        while (q[1] == ' ' || q[1] == '\r' || q[1] == '\n') q++;
        if (!q[1]) break;
        in[o++] = spaced ? ' ' : '\n';  /* no spaces in the text: tw_reflow joins by its CJK rule */
    }
    in[o] = 0;
    const char *line = tw_reflow(in, out, sizeof out) ? out : in;
    size_t len = strlen(line);
    uint64_t sp = cui_hook_sp(c), buf = (sp - len - 0x20) & ~(uint64_t)15;
    for (size_t i = 0; i <= len; i++) cui_wr8(buf + i, (uint8_t)line[i]);
    cui_hook_set_sp(c, buf - 0x40);
    int w = cui_str_width(c, buf), room = ws_band_w(cui_ws_dx()) - 28 - 14;
    if (w > room) { float f = (float)room / (float)w; gl1_text_fit(f, f >= 0.75f ? f : 0.75f, 0); }
    uint64_t a[4] = {gc, buf, 28, (uint64_t)(uint32_t)(300 + (HELP_H - 18) / 2)};
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
    if (w > room) gl1_text_fit_off();
    cui_hook_set_sp(c, sp);
    if (help_log()) { static char last[80]; if (strncmp(last, line, sizeof last - 1)) { snprintf(last, sizeof last, "%s", line); rt_log("help line: \"%s\" %d of %d\n", line, w, room); } }
    cui_hook_set_arg(c, 4, (uint32_t)-2000);
    return 1;
}

/* owner 12-10 (ORCH): the title's "TOUCH TO START" becomes "PRESS (A) TO START" in the controller look, centred where the original was
 * (320, 332 in game coordinates), in the game's font, size and colour: "PRESS" and "TO START" go through the game's own
 * GameClass::drawString (both engines: (gc, str, x, y), top-left; the colour is the one TitleSceneDraw set). The gap between them holds
 * the confirm glyph of the shown pad style, drawn by the host over the frame (padui_title_glyph_set -> promptbar.c), so it blinks with
 * the text. The strings live in a scratch area below sp (guest memory on both engines); sp is lowered past it for the nested calls. */
static void title_prompt(cui_hook_t c) {
    /* French (owner via ORCH 12-10): the original line is "Touchez l'ecran" (sentence case, no "start" part), so it becomes "Appuyez sur (A)";
     * every other language keeps the English line, as the game's own message 38 is English there (or "PUSH ANY KEY") */
    uint64_t orig = cui_hook_arg(c, 1);
    const char *os = orig ? cui_cstr(orig) : "";
    int fr = !strncmp(os, "Touchez", 7);
    const char *const part[2] = {fr ? "Appuyez sur" : "PRESS", fr ? "" : "TO START"};
    uint64_t gc = cui_hook_arg(c, 0), gfx = gc ? cui_rd_ptr(gc + O(CUI_GAME_172F8)) : 0;
    if (!gfx) return;
    uint64_t sp = cui_hook_sp(c), buf = (sp - 0x40) & ~(uint64_t)15, str[2] = {buf, buf + 32};
    for (int k = 0; k < 2; k++) for (int i = 0; ; i++) { cui_wr8(str[k] + (uint64_t)i, (uint8_t)part[k][i]); if (!part[k][i]) break; }
    cui_hook_set_sp(c, buf - 0x40);
    uint64_t a[4] = {gfx};
    int fs = (int)(int32_t)cui_call_nested(c, CUI_FN_FONT_SIZE, 1, a);
    if (fs <= 0 || fs > 64) fs = 20;
    int w0 = cui_str_width(c, str[0]), w1 = part[1][0] ? cui_str_width(c, str[1]) : 0;
    int ww, wh;
    cui_window_size(&ww, &wh);
    float s = ww > 0 && wh > 0 ? ws_box(ww, wh, NULL, NULL) : 1.0f;  /* fit box, or the whole-scale box with scaling=pixel */
    int gh = (int)((float)fs * s + 0.5f), gl = fs / 3 - fs / 8, gr = fs / 3 + fs / 8;  /* the gaps: an advance width carries ~fs/4 of trailing space (16: "PRESS" 42, ink 38), so the left gap is narrower to look even */
    float gw = (float)(padui_glyph_width ? padui_glyph_width(gh, ctrlui_glyph_style(), 0) : gh) / s;  /* 0 = OVG_A, the confirm button */
    if (!part[1][0]) gr = 0;  /* the glyph ends the line */
    float total = (float)w0 + gl + gw + gr + (float)w1, x = 320.0f - total * 0.5f;
    int y = 332 - ((fs + (fs < 0)) >> 1);  /* the game's own y for the original line */
    a[0] = gc; a[1] = str[0]; a[2] = (uint64_t)(uint32_t)(int)lroundf(x); a[3] = (uint64_t)(uint32_t)y;
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
    a[1] = str[1]; a[2] = (uint64_t)(uint32_t)(int)lroundf(x + (float)w0 + gl + gw + gr);
    if (part[1][0]) cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
    cui_hook_set_sp(c, sp);
    { static int logged; if (!logged++) rt_log("title prompt: original \"%s\", font %d, \"%s\" %d, \"%s\" %d, glyph %.1f (game units)\n", os, fs, part[0], w0, part[1], w1, gw); }
    padui_title_glyph_set(x + (float)w0 + gl, 332.0f - (float)fs * 0.5f, gw, (float)fs);
}

/* the name tab in target select: the menu is rebuilt there without the command mode's name button, so add the same button (as
 * SetBtlPlayerCommand 0x393ff0..0x394030 builds it: new 0xc0, ctor(3, 7, -1, [BattleClass+0x6e20]+8, ...), AddItem) at the tab's place. The ctor's 8th
 * argument goes on the stack: a scratch slot below sp, so InitTargetCursor's own frame is untouched */
#define E_SLOT 22      /* #16 hand rule (spacing A; was 12): finding 22b: the type names move 22 left (they were 0x18 past the E slot); owner (hand clipped): the hand moves E_HAND right */
#define E_HAND 0       /* the type list's hand (#16 spacing A: was 4, the names moved 10 more left; the hand stays inside the frame) */
#define MG_DX 0        /* ... and the spell grid's circles / names (#16 hand rule, spacing A: was 4; labels 33.5 in) */
#define MG_DX_HAND 1   /* ... its hand (was MG_DX 4): 22 before the circle, inside the frame */
#define MG_DY 6        /* finding 22a: the Magic page's spell grid and type list rows 6 lower: their window starts at y 140, the first row's text box
                        * at 156 = 16 below it (LIST_TOP: the one top inset every 22a list uses, = the side inset, B72 M4) */
#define LIST_TOP 16
#define MSG_UP 6       /* finding 24 (3): the field message text 6 higher (its first line at LIST_TOP) */
#define IL_DY 4        /* the menu lists (Item, Equipment candidates, Ability, shops): their first row 12 -> 16 below the frame */
static __attribute__((unused)) void target_tab(cui_hook_t c) {
    uint64_t f = field_class();
    if (!f) return;
    uint64_t gc = f - O(CUI_GAME_FIELD), bc = gc + O(CUI_GAME_BATTLE);
    if (cui_rd32(gc + O(CUI_GAME_175F8)) != 4) return;
    uint64_t who = cui_rd_ptr(bc + O(CUI_BATTLE_6E20)), menu = cui_rd_ptr(cui_hook_sp(c) + CUI_TGT_MENU_SLOT);
    if (!who || !menu || !cui_rd_ptr(who + O(CUI_WHO_8))) return;
    int cl, cw;
    band_slot3(&cl, &cw);
    uint64_t sv[32], sp = cui_hook_sp(c);
    cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
    cui_hook_set_arg(c, 0, CUI_BTN_SIZE); cui_hook_set_lr(c, cui_site(CUI_SITE_TARGET_INIT));
    cui_hook_invoke(c, CUI_HF_NEW);
    uint64_t btn = cui_hook_arg(c, 0);
    if (btn) {
        cui_hook_set_sp(c, sp - 0x40);
#ifdef FFD_V113  /* 1.1.3: ctor(this r0, 3, 7, -1, then the stack words [sp] = who string, x, y, w, h) */
        cui_hook_set_arg(c, 0, btn); cui_hook_set_arg(c, 1, 3); cui_hook_set_arg(c, 2, 7); cui_hook_set_arg(c, 3, (uint32_t)-1);
        cui_wr32(cui_hook_sp(c), (int32_t)cui_rd_ptr(who + O(CUI_WHO_8)));
        cui_wr32(cui_hook_sp(c) + 4, cl + (cw - 100) / 2); cui_wr32(cui_hook_sp(c) + 8, BAND_YI - 3 - TAB_H); cui_wr32(cui_hook_sp(c) + 12, 100); cui_wr32(cui_hook_sp(c) + 16, TAB_H);
        cui_hook_set_lr(c, cui_site(CUI_SITE_TARGET_INIT));
        cui_hook_invoke(c, CUI_HF_BUTTON_CTOR);
#else
        { uint32_t h = TAB_H; cui_wr32(cui_hook_sp(c), (int32_t)h); }
        cui_hook_set_arg(c, 0, btn); cui_hook_set_arg(c, 1, 3); cui_hook_set_arg(c, 2, 7); cui_hook_set_arg(c, 3, (uint32_t)-1); cui_hook_set_arg(c, 4, cui_rd_ptr(who + O(CUI_WHO_8)));
        cui_hook_set_arg(c, 5, (uint32_t)(cl + (cw - 100) / 2)); cui_hook_set_arg(c, 6, BAND_YI - 3 - TAB_H); cui_hook_set_arg(c, 7, 100);  /* as the command mode's tab (0x394034) */
        cui_hook_set_lr(c, cui_site(CUI_SITE_TARGET_INIT));
        cui_hook_invoke(c, CUI_HF_BUTTON_CTOR);
#endif
        cui_hook_set_sp(c, sp);
        cui_hook_set_arg(c, 0, menu); cui_hook_set_arg(c, 1, btn); cui_hook_set_lr(c, cui_site(CUI_SITE_TARGET_INIT));
        cui_hook_invoke(c, CUI_HF_ADD_ITEM);
        cui_wrf(btn + O(CUI_ITEM_28), (float)(cl + (cw - 100) / 2)); cui_wrf(btn + O(CUI_ITEM_2C), (float)(BAND_YI - 3 - TAB_H));  /* after AddItem (it may add dx), as 0x394034 */
        cui_wrf(btn + O(CUI_ITEM_30), 100.0f); cui_wrf(btn + O(CUI_ITEM_34), (float)TAB_H);
    }
    cui_hook_set_sp(c, sp);
    cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
}

/* cosmetic (12-08): the focused row of a battle list (frames hidden since 6e, the hand alone marked it) gets a bar like the party window's selected
 * row: FillRect(gfx, x, y, w, h, top-left, top-right, bottom-left, [sp] bottom-right) over the cell (DrawBorderWindow's x1 gfx, w2..w5 rect), drawn
 * before the row text; the stack colour goes in a scratch slot below sp (the caller's [sp] holds DrawBorderWindow's own arguments) */
/* B69 (owner 12-14): the world-map viewer's right panel in the controller look: the windows drawn at 0x40fc78 (tab window y 0..44, list window
 * 44..308, from the map's right edge 384 - dx to the screen edge); its widgets' items are put inside them each frame before they draw (their hit
 * rects follow): the Town / Dungeon tabs share the tab window between the LB / RB glyphs, the place list fills the list window (one column, left
 * text after the hand). The rects are written absolutely, so a rebuilt list (tab switch) gets them on its first draw. */
static struct { int frame, L, W; } g_wm = {-1, 0, 0};
int ctrlui_wm_rect(int *L, int *W) {  /* the panel windows' left / width this frame (or the last: the overlay runs after the draw) */
    if (g_wm.frame < 0 || g_hook_frame - g_wm.frame > 2) return 0;
    *L = g_wm.L; *W = g_wm.W;
    return 1;
}
static void wm_layout(uint64_t w) {
    int L = g_wm.L, W = g_wm.W, tw = (W - 80) / 2;
    for (uint64_t node = cui_rd_ptr(w + O(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + O(CUI_NODE_ITEM));
        if (!it) continue;
        uint32_t id = cui_rd32(it + O(CUI_ITEM_8));
        float y = cui_rdf(it + O(CUI_ITEM_2C)), h = cui_rdf(it + O(CUI_ITEM_34));
        if ((id == 1 || id == 2) && y < 10.0f && h == 40.0f) {  /* the tabs */
            cui_wrf(it + O(CUI_ITEM_28), (float)(L + 40 + (int)(id - 1) * tw)); cui_wrf(it + O(CUI_ITEM_30), (float)tw);
        } else if (id == 2 && h > 100.0f) {  /* the place list */
            float lw = (float)(W - 16 + 2 * WM_IN);  /* #16: as much wider as it moved left, so its centre (the scroll arrow) stays */
            /* #16 hand rule: rows WM_IN further left (labels 32 in, were 47), the hand WM_HAND back right (ctrlui_hand_dx) */
            cui_wrf(it + O(CUI_ITEM_28), (float)(L + 8 - WM_IN)); cui_wrf(it + O(CUI_ITEM_2C), 48.0f);
            g_wm_list = it;
            cui_wrf(it + O(CUI_ITEM_30), lw); cui_wrf(it + O(CUI_ITEM_34), 256.0f);  /* 8 rows (the scroll arrow below them, in the window) */
            cui_wrf(it + O(CUI_ITEM_D0), lw); cui_wrf(it + O(CUI_ITEM_D8), lw * 0.5f);
        }
    }
}

/* owner 12-15 (U8 / U5, controller look): the field target pick (MenuClass+0xc18, Magic and Item) loses its left "All" column (the item id 1
 * at x 2..144: off screen; X / All in the hint bar still works, the game's own key), and its member list (a JobsMenuItemListControl at x 144,
 * 494 x 250: 5 slot rows of 50 fill it, evenly) is centred in the 640 window: the group (hand .. the MP numbers: list-local 13.9 .. 472.5)
 * at list x TP_LX. Owner (12-15, 2nd look): each member stays in its own slot row (an empty slot leaves its row empty, as the main menu), so
 * the rows are the game's. Layout only; the game's values come back in the touch look. */
#define TP_LX 77.0f
static struct { uint64_t w, list, all; float lx, ax; int applied; } g_tp;
static void tp_layout(uint64_t w, uint64_t gc) {
    uint64_t m = gc + O(CUI_GAME_MENU);
    if (!(cui_rd32(m) & 0xff) || w != cui_rd_ptr(m + O(CUI_MENU_C18))) return;
    uint64_t list = 0, all = 0;
    for (uint64_t node = cui_rd_ptr(w + O(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + O(CUI_NODE_ITEM)), vt = it ? cui_rd_ptr(it) : 0;
        if (!vt) continue;
        if (cui_rd_ptr(vt + O(CUI_VT_TOUCHDOWN)) == cui_img(CUI_IMG_TD_ITEMLIST)) list = it;
        else if (cui_rd32(it + O(CUI_ITEM_8)) == 1) all = it;
    }
    if (!list) return;
    if (g_tp.w != w || g_tp.list != list || g_tp.all != all) {  /* a new pick: the game's own values */
        g_tp.w = w; g_tp.list = list; g_tp.all = all; g_tp.applied = 0;
        g_tp.lx = cui_rdf(list + O(CUI_ITEM_28)); g_tp.ax = all ? cui_rdf(all + O(CUI_ITEM_28)) : 0.0f;
    }
    if (!ctrlui_active()) {
        if (g_tp.applied) {
            cui_wrf(list + O(CUI_ITEM_28), g_tp.lx);
            if (all) cui_wrf(all + O(CUI_ITEM_28), g_tp.ax);
            g_tp.applied = 0;
        }
        return;
    }
    cui_wrf(list + O(CUI_ITEM_28), cmdlay_menu_mode() == 4 ? (float)PT_MG_ROW_X : TP_LX);  /* (the Magic page: magicpage.c) */
    if (all) cui_wrf(all + O(CUI_ITEM_28), -3000.0f);
    g_tp.applied = 1;
}

/* finding 15: the battle results group (BattleScaduleWinDraw) */
#define CC_IN 2.0f  /* #16 hand rule: the chapter prompt's rows (label 35 -> 33 from the frame; whole units: the window x is an int) */
static int g_cc_centre;  /* finding 12: the chapter prompt's message is being drawn centred */
#define SP_Y 40        /* owner finding 23 (approved 12-14): the spoils block's top (the results' y) */
#define SP_W1 372      /* its width with one column (the results') */
#define SP_CW 200      /* owner 12-14: past the max rows a second column; each column 200 wide (block 400, clear of the party sprites) */
#define SP_P 32        /* row pitch */
#define SP_TY 16       /* the first row's text 16 below the list's top (LIST_TOP) */
#define SP_X 0         /* owner: not at the screen edge: the menus' left edge (the 640 box's left) */
static int sp_max(void) { int m = (BAND_YI - 8 - (SP_Y + 32) - 20) / SP_P; return m < 1 ? 1 : m; }  /* rows that end 8 above the party window */
#define SP_MAX sp_max()
static int g_sp_n, g_sp_page;  /* the rows filled (slots in use), latched at the header; the page shown (owner: A shows the rest past 2 columns) */
static int sp_cols(void) { return g_sp_n > SP_MAX ? 2 : 1; }
#define SP_W (sp_cols() == 2 ? 2 * SP_CW : SP_W1)
static int sp_on(void) { return 1; }  /* owner approved 12-14 (was the FFD_F23 mock gate) */
static int sp_rows(uint64_t bc) { int n = 0; for (int i = 0; i < 10; i++) if ((int32_t)cui_rd32(bc + O(CUI_BATTLE_7E30) + 4u * (uint32_t)i) >= 1) n = i + 1; return n; }
#define RES_X ((uint32_t)0)  /* owner 12-14: at the menus' left edge, as the spoils (SP_X; was band_left(); centred covered the party sprites) */
static struct { int frame, h1, y2, rows, last, ox; } g_res = {-1, 72, 128, 0, -1, 0};  /* ox: the game's own x of the windows (0, 268 after a back attack) */
static int res_up(void) {
    uint64_t f = field_class();
    return f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4 && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6DFC)) == 3;
}
static int res_slots(void) {
    uint64_t pp = cui_rd_ptr(cui_img(CUI_IMG_ACTIVEPARTY_GOT));
    int k = pp ? (int)cui_rd32(pp) : 5;
    return k < 1 || k > 5 ? 5 : k;
}
static void list_sel_bar(cui_hook_t c) {
    uint64_t sv[32], sp = cui_hook_sp(c);
    cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
    int32_t x = (int32_t)cui_hook_arg(c, 2), y = (int32_t)cui_hook_arg(c, 3), w = (int32_t)cui_hook_arg(c, 4), h = (int32_t)cui_hook_arg(c, 5);  /* args (1.1.3: w / h on the stack) */
    uint32_t top = 0x6482a6ff, bot = 0x587aacff;
    cui_hook_set_sp(c, sp - 0x40);
    cui_wr32(cui_hook_sp(c), (int32_t)bot);
    cui_hook_set_arg(c, 0, sv[1]); cui_hook_set_arg(c, 1, (uint32_t)(x + 2)); cui_hook_set_arg(c, 2, (uint32_t)y); cui_hook_set_arg(c, 3, (uint32_t)(w - 4)); cui_hook_set_arg(c, 4, (uint32_t)h);
    cui_hook_set_arg(c, 5, top); cui_hook_set_arg(c, 6, top); cui_hook_set_arg(c, 7, bot);
    cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_ROW));
    cui_hook_invoke(c, CUI_HF_FILL_RECT);
    cui_hook_set_sp(c, sp);
    cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
}
/* "HP" / "MP" beside the numbers in battle: the game's own words, as in its menus (French and Spanish: PV, PM) */
static const char *hpmp_word(int mp) { const char *t = padui_sysmsg(mp ? 84 : 83); return t && strlen(t) < 12 ? t : mp ? "MP" : "HP"; }

/* FF6PR layout step 2: target select's small info window above the party window's right end: the acting member's name and "MP cur/max"
 * (BattleClass+0x6e20 = the BTLACT whose command is being aimed; +8 its name, MP +0x38 / +0x34; B60). GameClass::DrawWindow + drawString
 * through nested calls; the strings live in a scratch area below sp. Drawn inside BattleDraw's translate, as the band windows (BAND_Y). */
static void target_info(cui_hook_t c, uint64_t bc, uint64_t gfx) {
    uint64_t who = cui_rd_ptr(bc + O(CUI_BATTLE_6E20)), name = who ? cui_rd_ptr(who + O(CUI_WHO_8)) : 0;
    if (!who || !name || !gfx) return;
    int mp = (int)cui_rd32(who + O(CUI_WHO_MP)), mx = (int)cui_rd32(who + O(CUI_WHO_MPMAX));
    if (mx <= 0 || mx > 9999 || mp < 0 || mp > 9999) return;
    char t[32];
    snprintf(t, sizeof t, "MP %d/%d", mp, mx);
    uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
    if (!gc) return;
    uint64_t sp = cui_hook_sp(c), buf = (sp - 0x40) & ~(uint64_t)15;
    for (int i = 0; ; i++) { cui_wr8(buf + (uint64_t)i, (uint8_t)t[i]); if (!t[i]) break; }
    cui_hook_set_sp(c, buf - 0x40);
    int wn = cui_str_width(c, name), wm = cui_str_width(c, buf);
    if (wn <= 0) wn = 60;
    if (wm <= 0) wm = 70;
    /* owner 12-14 ("the bottom character is blocked", 5 members): not above the party window (it covered the lowest battler) but in the band's
     * command slot, which target select leaves empty: the name, then "MP" and cur/max right-aligned on the next lines */
    (void)wn;
    int x = band_left(), y = BAND_Y, w = CMD_W, h = 109;
    uint64_t a[7] = {gc, gfx, (uint64_t)(uint32_t)x, (uint64_t)(uint32_t)y, (uint64_t)(uint32_t)w, (uint64_t)(uint32_t)h, 0xa0};
    g_band_nobleed = 1;
    cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
    g_band_nobleed = 0;
    uint64_t b[4] = {gc, name, (uint64_t)(uint32_t)(x + 12), (uint64_t)(uint32_t)(y + 6)};
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, b);
    snprintf(t, sizeof t, "%d/%d", mp, mx);  /* the value alone, under an "MP" label */
    for (int i = 0; ; i++) { cui_wr8(buf + (uint64_t)i, (uint8_t)t[i]); if (!t[i]) break; }
    wm = cui_str_width(c, buf);
    if (wm <= 0) wm = 60;
    uint64_t lab = buf + 0x20;
    const char *m = hpmp_word(1);
    for (int i = 0; ; i++) { cui_wr8(lab + (uint64_t)i, (uint8_t)m[i]); if (!m[i]) break; }
    b[1] = lab; b[2] = (uint64_t)(uint32_t)(x + 12); b[3] = (uint64_t)(uint32_t)(y + 34);
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, b);
    b[1] = buf; b[2] = (uint64_t)(uint32_t)(x + w - 12 - wm); b[3] = (uint64_t)(uint32_t)(y + 58);
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, b);
    cui_hook_set_sp(c, sp);
}

/* owner 12-13 night ("add back in MP next to HP", picked "MP cur/max, labelled"): the party rows read  name  HP cur/max  MP cur/max  gauge.
 * The game draws each column as its own string (DrawString via the "%d" formatter; anchor 12 = right, 9 = left) at fixed x relative to the
 * name (normal window: name 180, target mode: name 12); the columns move to PR_* (from the name), and the "HP" / "MP" labels, the MP "/" and
 * the MP max (member +0x1dc, next to MP +0x1e0, HP max / HP +0x1d4 / +0x1d8) are drawn with GameClass::drawString in the current colour (white:
 * the game set it just before the "/" and the MP draws). Strings in a scratch area below sp. */
/* the columns as groups with even gaps g across the party window's content (window - 24): name 80 | "HP" 22 +10 cur 30 +3 "/" 6 +6 max 30 |
 * "MP" 26 +10 cur 23 +3 "/" 6 +6 max 23 | gauge 49 (340 in all; the HP max +4); positions are from the name's x */
enum { PR_HPL, PR_HP, PR_SL, PR_HPM, PR_MPL, PR_MP, PR_SL2, PR_MPM, PR_GAUGE, PR_N };
static void pr_layout(int *o) {
    int el, ew, pl, pw;
    band_rects(&el, &ew, &pl, &pw);
    int g = (pw - 24 - 340) / 3;
    if (g < 4) g = 4;
    o[PR_HPL] = 80 + g; o[PR_HP] = o[PR_HPL] + 62; o[PR_SL] = o[PR_HP] + 3; o[PR_HPM] = o[PR_SL] + 46;
    o[PR_MPL] = o[PR_HPM] + g; o[PR_MP] = o[PR_MPL] + 59; o[PR_SL2] = o[PR_MP] + 3; o[PR_MPM] = o[PR_SL2] + 35;
    o[PR_GAUGE] = o[PR_MPM] + g;
}
static int g_hp_wait, g_hp_y;
static void pr_text(cui_hook_t c, const char *t, int x, int y, int right) {
    uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
    if (!gc) return;
    uint64_t sp = cui_hook_sp(c), buf = (sp - 0x40) & ~(uint64_t)15;
    for (int i = 0; ; i++) { cui_wr8(buf + (uint64_t)i, (uint8_t)t[i]); if (!t[i]) break; }
    cui_hook_set_sp(c, buf - 0x40);
    if (right) { int w = cui_str_width(c, buf); x -= w > 0 ? w : 8 * (int)strlen(t); }
    uint64_t a[4] = {gc, buf, (uint64_t)(uint32_t)x, (uint64_t)(uint32_t)y};
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
    cui_hook_set_sp(c, sp);
}
/* one column draw of a party row: k 0 HP, 1 the "/", 2 HP max, 3 MP; n = the name's x in that window, mxa = the MP max's address, y = the row's y */
static void pr_col(cui_hook_t c, int k, int n, uint64_t mxa) {
    int y = (int)(int32_t)cui_hook_arg(c, 4), o[PR_N];
    pr_layout(o);
    const int xs[4] = {o[PR_HP], o[PR_SL], o[PR_HPM], o[PR_MP]};
    if (k == 1) {
        if (n == 180) { g_hp_wait = 1; g_hp_y = y; }  /* the normal window's "HP" is drawn at the row's end: it steps aside for ailments that need its room (ail_row) */
        else pr_text(c, hpmp_word(0), n + o[PR_HPL], y, 0);
        pr_text(c, hpmp_word(1), n + o[PR_MPL], y, 0);
    }
    if (k == 3 && mxa) {
        char t[16];
        int mx = (int)cui_rd32(mxa);
        if (mx >= 0 && mx <= 9999) { pr_text(c, "/", n + o[PR_SL2], y, 0); snprintf(t, sizeof t, "%d", mx); pr_text(c, t, n + o[PR_MPM], y, 1); }
    }
    cui_hook_set_arg(c, 3, (uint32_t)(n + xs[k]));
}
static int gauge_dx(void) { int o[PR_N]; pr_layout(o); return 180 + o[PR_GAUGE] - 422; }
#define GAUGE_DX gauge_dx()

/* fix 5 step 3: the 4:3 party gauge (frame + fill) ends 3 units before the narrow party window's edge */
static int gauge_pad(void) {
    int el, ew, pl, pw;
    band_rects(&el, &ew, &pl, &pw);
    return pw < 320 ? 3 : 0;
}

/* the status icons of the party rows (DrawPlayerMagicStatusIcon: seven fixed places, 14 apart, from x 478, in target select 278): the touch look
 * has them right of its gauge; here that is the MP max (owner / ORCH 12-22: no number covered). Drawn at 0.6 from the gauge's left edge, where all
 * seven fit, at the top of the row; the row's gauge goes 5 down below them while the member has any (as of the last drawn frame; an icon that
 * blinks before it ends counts). In target select there is no gauge, the place is the same */
#define ST_SCALE 0.6f
static uint8_t g_st_has[8];  /* per party row */
static int g_st_row, g_st_pushed;
static uint64_t g_st_gfx, g_st_m, g_st_this;  /* the BTLACT at the last call; the BattleClass */
static int g_st_y, g_st_fit;
static int st_any(uint64_t m) {  /* the BTLACT has an icon to show */
#ifdef FFD_V113
    enum { ATK = 0x13c, DEF = 0x140, MAG = 0x148, SPD = 0x134, FL = 0xb4, EL = 0x214 };
#else
    enum { ATK = 0x140, DEF = 0x144, MAG = 0x14c, SPD = 0x138, FL = 0xb8, EL = 0x220 };
#endif
    return cui_rd32(m + ATK) != 0x20 || cui_rd32(m + DEF) != 0x20 || cui_rd32(m + MAG) != 0x20 || cui_rd32(m + SPD) != 0x10 ||
           (cui_rd32(m + FL) & 0xa2) || (int32_t)cui_rd32(m + EL) > 0;
}
static void st_icons(cui_hook_t c, int name_x, int x0) {  /* at the call: args gfx 1, BTLACT 2, x 3 = x0, y 4 */
    int o[PR_N];
    pr_layout(o);
    if (x0 == 478 && g_st_row > 0 && g_st_row <= 8) g_st_has[g_st_row - 1] = (uint8_t)st_any(cui_hook_arg(c, 2));  /* (the row's gauge was drawn before) */
    g_st_gfx = cui_hook_arg(c, 1); g_st_pushed = 1; g_st_m = cui_hook_arg(c, 2); g_st_y = (int)(int32_t)cui_hook_arg(c, 4);
    g_st_this = cui_hook_arg(c, 0);
    cui_gfx_matrix(c, g_st_gfx, 0, 0);
    cui_gfx_translate(c, g_st_gfx, (float)(name_x + o[PR_GAUGE] - gauge_pad()) - ST_SCALE * (float)x0, (1 - ST_SCALE) * (float)(int32_t)cui_hook_arg(c, 4));
    cui_gfx_scale(c, g_st_gfx, ST_SCALE, ST_SCALE);
}
static void st_pop(cui_hook_t c) { if (g_st_fit) { g_st_fit = 0; gl1_text_fit_off(); } if (g_st_pushed) { g_st_pushed = 0; cui_gfx_matrix(c, g_st_gfx, 2, 0); } }
/* target select's second half of a row: the ailments (seven icon places, 14 apart, from x 374, then one word, "Berserk", at 504) lie right of the
 * window here (ORCH 12-22: who picks a target to heal needs them). A second line under the icons above: from the first ailment's icon, the word
 * right after the last one, squeezed when both are too long for the window */
static void st_ailments(cui_hook_t c, int word) {  /* word 0: before the icon loop, 1: at the word's call */
#ifdef FFD_V113
    enum { ST = 0xb0, FL = 0xb4 };
#else
    enum { ST = 0xb4, FL = 0xb8 };
#endif
    static const uint8_t k_bit[7] = {64, 2, 1, 4, 8, 16, 32};  /* the game's order (0x418740) */
    static const struct { uint32_t bit; int id; } k_word[] = {{0x80, 0x11f}, {0, 0x127}, {0x1000, 0x124}, {0x800, 0x123}, {0x200, 0x121}, {0x4000, 0x126}, {0x400, 0x122}, {0x100, 0x120}};
    st_pop(c);
    if (!g_st_m || !ctrlui_active()) return;
    const uint32_t st = (uint32_t)cui_rd32(g_st_m + ST), fl = (uint32_t)cui_rd32(g_st_m + FL);
    int first = 7, last = -1, id = fl & 0x40 ? 0x152 : 0;
    for (int i = 0; i < 7; i++) if (st & k_bit[i]) { if (first == 7) first = i; last = i; }
    for (int i = 0; i < (int)(sizeof k_word / sizeof k_word[0]); i++) if (k_word[i].bit ? st & k_word[i].bit : fl & 1) { id = k_word[i].id; break; }  /* DrawPlayerErrorStatus2Msg's order */
    const int span = last < 0 ? 0 : (last - first) * 14 + 16;
    float w = (float)span;
    if (id) {
        uint64_t tab = cui_rd_ptr(field_class() - O(CUI_GAME_FIELD) + O(CUI_GAME_4DE00)), s = tab ? cui_rd_ptr(tab + cui_ptr_size * (uint64_t)id) : 0;
        w += (float)((span ? 4 : 0) + (s ? cui_str_width(c, s) : 0));
    }
    int o[PR_N], el, ew, pl, pw;
    pr_layout(o);
    band_rects(&el, &ew, &pl, &pw);
    const float x = (float)(12 + o[PR_GAUGE] - gauge_pad()), room = (float)(pw - 4) - x, sx = w * ST_SCALE > room ? room / w : ST_SCALE;
    g_st_pushed = 1;
    cui_gfx_matrix(c, g_st_gfx, 0, 0);
    if (word) {  /* text takes its size from the font, not from the matrix: its glyphs are drawn smaller, about the line's middle */
        cui_gfx_translate(c, g_st_gfx, x + (span ? sx * (float)(span + 4) : 0.0f) - 504.0f, 6.5f);
        gl1_text_fit(sx, ST_SCALE, 0); g_st_fit = 1;
        return;
    }
    cui_gfx_translate(c, g_st_gfx, x - sx * (float)(374 + (first < 7 ? first : 0) * 14), 10.0f + (1 - ST_SCALE) * (float)g_st_y);
    cui_gfx_scale(c, g_st_gfx, sx, ST_SCALE);
}
/* Owner 12-25 (0.9.2, "place A"): a party row's ailments as full-size signs between the name and "HP"; nothing else in the row moves. All fit: they
 * stand still. Too many for the room after that name: as many as fit, the next ones 1.5 s later, and round again; every ailment that is a
 * word (Berserk, ...) takes a turn of its own (ORCH 12-25: Doom must not hide behind another word), made smaller when the room is less. KO shows
 * only KO. The turns go by the clock, not by game frames (the same pace with fast-forward and battle speed), and every row turns at the same
 * moment. Beside a very long name a single sign is made smaller too; the name is never cut. Target select keeps its own small line (st_ailments).
 * Drawn with the game's own two functions on a made-up BTLACT that holds only the bits wanted: DrawPlayerErrorStatusIcon puts sign i at x + 14 i
 * (it reads the status word only), DrawPlayerErrorStatus2Msg writes the first word of its order (status word and flags only).
 * TEST FFD_TEST_AILMENTS=<status hex>[:<flags hex>][,<the next row's>...] the rows have these (the last entry for the rest); FFD_TEST_AIL_TURN=<n> the turn, in place of the clock */
#ifdef FFD_V113
enum { AIL_ST = 0xb0, AIL_FL = 0xb4, AIL_IDX = 0xc, AIL_NAMES = 0x19208 };
#else
enum { AIL_ST = 0xb4, AIL_FL = 0xb8, AIL_IDX = 0x10, AIL_NAMES = 0x1a180 };
#endif
enum { AIL_STEP = 14, AIL_W = 16, AIL_GAP = 5, AIL_GAP_MIN = 3, AIL_SEP = 4, AIL_NWORD = 9, AIL_TURN_MS = 1500,
       AIL_HP_ROOM = 25 /* "HP" and its gap, up to a number of four digits */ };  /* the game's own step and sign width; the room left
                                                                                                              * free beside the name and "HP"; between signs and a word */
static int ail_turn(void) {  /* one clock for every row: they all change at the same moment, 1.5 s a turn, in real time (fast-forward and battle speed move
                               * the game's clock, not this one; the bar is drawn while the menu is open too) */
    static int test = -2;
    if (test == -2) { const char *e = test_getenv("FFD_TEST_AIL_TURN"); test = e && *e ? atoi(e) : -1; }
    if (test >= 0) return test;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const int64_t ms = (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
    const int turn = (int)(ms / AIL_TURN_MS % 30030);
    if (help_log()) { static int last = -1; static int64_t at; if (turn != last) { rt_log("ail: turn %d, %lld ms after the one before, clock speed %d\n", turn, last < 0 ? 0LL : (long long)(ms - at), rt_ff_factor()); last = turn; at = ms; } }  /* TEST */
    return turn;  /* (30030: a multiple of every number of turns up to 16) */
}
static void ail_call(cui_hook_t c, int fn, uint32_t st, uint32_t fl, int x, int y) {  /* the game's draw on a BTLACT of these two words */
    uint64_t sp = cui_hook_sp(c), buf = (sp - 0x40) & ~(uint64_t)15;
    cui_wr32(buf, (int32_t)st); cui_wr32(buf + (AIL_FL - AIL_ST), (int32_t)fl);
    cui_hook_set_sp(c, buf - 0x40);
    uint64_t a[5] = {g_st_this, g_st_gfx, buf - AIL_ST, (uint64_t)(uint32_t)x, (uint64_t)(uint32_t)y};
    cui_call_nested(c, fn, 5, a);
    cui_hook_set_sp(c, sp);
}
static void ail_word(cui_hook_t c, uint32_t st, uint32_t fl, int x, int y, int w, int room) {  /* one word, made smaller when the room is less than its width */
    const float sx = w > room && room > 0 ? (float)room / (float)w : 1.0f;
    if (sx < 1.0f) gl1_text_fit(sx, sx < 0.8f ? (sx > 0.48f ? sx / 0.8f : 0.6f) : 1.0f, 0);  /* a little narrower first, then smaller as a whole */
    ail_call(c, CUI_FN_ERR_WORD, st, fl, x, y);
    if (sx < 1.0f) gl1_text_fit_off();
}
static int ail_row(cui_hook_t c) {  /* 1 = the row's "HP" label gives its place */
    static const uint8_t k_bit[7] = {64, 2, 1, 4, 8, 16, 32};  /* the game's order (0x418740) */
    static const struct { uint32_t st, fl; int id; } k_word[AIL_NWORD] = {  /* DrawPlayerErrorStatus2Msg's order; it writes the first one it finds, so one bit a call */
        {0x80, 0, 0x11f}, {0, 1, 0x127}, {0x1000, 0, 0x124}, {0x800, 0, 0x123}, {0x200, 0, 0x121}, {0x4000, 0, 0x126}, {0x400, 0, 0x122}, {0x100, 0, 0x120}, {0, 0x40, 0x152}};
    if (!ctrlui_active() || !g_st_m || !g_st_gfx || !g_st_this) return 0;
    uint32_t st = (uint32_t)cui_rd32(g_st_m + AIL_ST), fl = (uint32_t)cui_rd32(g_st_m + AIL_FL);
    { static int test = -1; static uint32_t ts[8], tf[8];  /* TEST: a list by row, the last entry for the rows after it */
      if (test < 0) {
          const char *e = test_getenv("FFD_TEST_AILMENTS");
          test = 0;
          while (e && *e && test < 8) { char *q; ts[test] = (uint32_t)strtoul(e, &q, 16); tf[test] = *q == ':' ? (uint32_t)strtoul(q + 1, &q, 16) : 0; test++; e = *q == ',' ? q + 1 : NULL; }
      }
      if (test) { const int r = g_st_row >= 1 && g_st_row <= test ? g_st_row - 1 : test - 1; st = ts[r]; fl = (fl & ~0x41u) | tf[r]; } }
    int ic[7], n = 0, wd[AIL_NWORD], nwd = 0, ww[AIL_NWORD];
    for (int i = 0; i < 7; i++) if (st & k_bit[i]) ic[n++] = i;
    for (int i = 0; i < AIL_NWORD; i++) if ((st & k_word[i].st) || (fl & k_word[i].fl)) wd[nwd++] = i;
    if (st & 0x80) { n = 0; nwd = 1; }  /* ORCH 12-25: KO shows only KO, nothing takes turns with it */
    if (!n && !nwd) return 0;
    uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
    if (!gc) return 0;
    const int32_t idx = (int32_t)cui_rd32(g_st_m + AIL_IDX);
    int nw = idx >= 0 && idx < 64 ? cui_str_width(c, gc + AIL_NAMES + 0x4c4u * (uint64_t)idx) : 0;
    if (nw <= 0) nw = 48;  /* (not measured: a name of six letters) */
    int o[PR_N];
    pr_layout(o);
    const int y = g_st_y;
    int free_w = o[PR_HPL] - nw, wide = 0;  /* from the name's end to "HP" */
    uint64_t tab = cui_rd_ptr(field_class() - O(CUI_GAME_FIELD) + O(CUI_GAME_4DE00));
    int total = n ? AIL_STEP * (n - 1) + AIL_W : 0;
    for (int k = 0; k < nwd; k++) {
        uint64_t s = tab ? cui_rd_ptr(tab + cui_ptr_size * (uint64_t)k_word[wd[k]].id) : 0;
        ww[k] = s ? cui_str_width(c, s) : 0;
        if (ww[k] <= 0) ww[k] = 56;
        total += (total ? AIL_SEP : 0) + ww[k];
        if ((float)(free_w - 2 * AIL_GAP_MIN) < 0.55f * (float)ww[k]) wide = 1;
    }
    /* ORCH 12-25: a sign that would be under 70 % or a word under 55 % of its size (six wide letters; "Petrificacion lenta") gets the "HP" label's
     * place too. Steady: for as long as the member has such an ailment, not coming and going with the turns. Nothing is made smaller than the room
     * then asks for */
    if (n && (float)(free_w - 2 * AIL_GAP_MIN) < 0.7f * (float)AIL_W) wide = 1;
    if (wide) free_w += AIL_HP_ROOM;
    if (help_log()) { static int said; if (!said) { said = 1; char t[160]; int q = 0;  /* TEST: every word's width in this language */
        for (int k = 0; k < AIL_NWORD && tab; k++) { uint64_t w = cui_rd_ptr(tab + cui_ptr_size * (uint64_t)k_word[k].id); q += snprintf(t + q, sizeof t - (size_t)q, " %d", w ? cui_str_width(c, w) : -1); }
        rt_log("ail: word widths%s (KO, flag 1, 0x1000, 0x800, 0x200, 0x4000, 0x400, 0x100, flag 0x40); a sign is %d\n", t, AIL_W); } }
    /* the room: AIL_GAP free on both sides when that costs no sign, AIL_GAP_MIN at the least */
    int cap = free_w - 2 * AIL_GAP_MIN >= AIL_W ? (free_w - 2 * AIL_GAP_MIN - AIL_W) / AIL_STEP + 1 : 1;
    const int turns = total <= free_w - 2 * AIL_GAP_MIN ? 1 : (n + cap - 1) / cap + nwd, turn = turns > 1 ? ail_turn() % turns : 0;
    int from = 0, to = n, wfrom = 0, wto = nwd;
    if (turns > 1) {
        const int icon_turns = (n + cap - 1) / cap;
        if (turn < icon_turns) { from = turn * cap; to = from + cap < n ? from + cap : n; wto = 0; }
        else { to = 0; wfrom = turn - icon_turns; wto = wfrom + 1; }
    }
    int used = to > from ? AIL_STEP * (to - from - 1) + AIL_W : 0;
    for (int k = wfrom; k < wto; k++) used += (used ? AIL_SEP : 0) + ww[k];
    const int gap = free_w - used >= 2 * AIL_GAP ? AIL_GAP : free_w - used >= 2 * AIL_GAP_MIN ? (free_w - used) / 2 : AIL_GAP_MIN;
    const int x0 = 180 + nw + gap, room = free_w - 2 * gap;
    int x = x0;
    if (help_log()) { static int said; if (said < 24) { said++; rt_log("ail: member %d name %d free %d%s gap %d room %d signs %d words %d cap %d turn %d of %d: signs %d..%d words %d..%d, %d wide\n", (int)idx, nw, free_w, wide ? " (with HP's place)" : "", gap, room, n, nwd, cap, turn, turns, from, to, wfrom, wto, used); } }
    if (to > from) {
        const float s = used > room && to - from == 1 && room > 0 ? (float)room / (float)AIL_W : 1.0f;  /* one sign beside a very long name: smaller */
        if (s < 1.0f) {
            cui_gfx_matrix(c, g_st_gfx, 0, 0);
            cui_gfx_translate(c, g_st_gfx, (float)x0, (1.0f - s) * (float)(y + AIL_W / 2));
            cui_gfx_scale(c, g_st_gfx, s, s);
            ail_call(c, CUI_FN_ERR_ICONS, k_bit[ic[from]], 0, -AIL_STEP * ic[from], y);
            cui_gfx_matrix(c, g_st_gfx, 2, 0);
        } else
            for (int j = from; j < to; j++) ail_call(c, CUI_FN_ERR_ICONS, k_bit[ic[j]], 0, x0 + AIL_STEP * (j - from) - AIL_STEP * ic[j], y);
        x = x0 + AIL_STEP * (to - from - 1) + AIL_W + AIL_SEP;
    }
    for (int k = wfrom; k < wto; k++) {
        ail_word(c, k_word[wd[k]].st, k_word[wd[k]].fl, x, y, ww[k], wto - wfrom == 1 ? x0 + room - x : ww[k]);
        x += ww[k] + AIL_SEP;
    }
    return wide;
}
static int st_gauge_dy(void) { return g_st_row > 0 && g_st_row <= 8 && g_st_has[g_st_row - 1] ? 5 : 0; }

/* a tap (window pixels) on the battlefield as last drawn: the game hit-tests fighters at their unshifted place, so a tap above the band moves down
 * by the shift the last frame was drawn with (not the current mode: in auto the tap itself flips to the touch look before the game reads it) */
float rt_battle_tap_y(float y) {
    uint64_t f = field_class();
    if (!g_field_shift || !f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return y;
    int dw = 0, dh = 0;
    cui_window_size(&dw, &dh);
    if (dw <= 0 || dh <= 0) return y;
    float sc = fminf((float)dw / 640.0f, (float)dh / 384.0f), oy = ((float)dh - 384.0f * sc) * 0.5f;  /* y is in the game's own fit box, also with Pixel-perfect */
    float band_top = oy + (float)(275 - g_field_shift) * sc;
    return y < band_top ? y + (float)g_field_shift * sc : y;
}

/* issue #6: scroll the target pick's member list (the JobsMenuItemListControl in widget w; +0x54 = its y scroll, 0 at the top, negative
 * further down, as padui.c itemlist_show) so the row of the pad's cursor is in view; once per cursor move, so a touch drag still scrolls */
static uint64_t g_tgt_show_w;
static uint64_t tgt_show(uint64_t w, int cur) {  /* returns the cursor's row */
    static int last_cur = -1;
    int moved = w != g_tgt_show_w || cur != last_cur;
    g_tgt_show_w = w;
    last_cur = cur;
    for (uint64_t node = cui_rd_ptr(w + O(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + O(CUI_NODE_ITEM)), vt = it ? cui_rd_ptr(it) : 0;
        if (!vt || cui_rd_ptr(vt + O(CUI_VT_TOUCHDOWN)) != cui_img(CUI_IMG_TD_ITEMLIST)) continue;
        uint64_t arr = cui_rd_ptr(it + O(CUI_ITEM_B0)), row = 0;  /* the rows (as padui.c itemlist_children): a row out of view is not drawn */
        if (arr && cur >= 0 && cur < cui_rd32(it + O(CUI_ITEM_AC))) row = cui_rd_ptr(arr + cui_ptr_size * (uint64_t)cur);
        if (!row || !moved) return row;
        float vh = cui_rdf(it + O(CUI_ITEM_34)), s = cui_rdf(it + O(CUI_ITEM_54)), ns = s;
        float ry = cui_rdf(row + O(CUI_ITEM_2C)), rh = cui_rdf(row + O(CUI_ITEM_34));  /* list-local, before the scroll */
        if (ry + s < 0) ns = -ry;
        else if (ry + rh + s > vh) ns = vh - ry - rh;
        if (ns > 0) ns = 0;
        if (ns != s) {
            uint32_t v;
            memcpy(&v, &ns, 4);
            cui_wr32(it + O(CUI_ITEM_54), (int32_t)v);
            rt_log("ctrlui: target pick scroll %.0f -> %.0f for member %d\n", s, ns, cur);
        }
        return row;
    }
    return 0;
}

/* the battle's target hand (DrawTargetCursor(battle, i, j), drawn on the battler with the game's gfx, GameClass+0x172f8): BattleDraw calls it inside the
 * window block that order B draws dy lower, but the battlefield stays, so that shift is taken back, in both looks and every window shape (12-14
 * finding 6 did it in the controller look and with side margins only; M 12-17: Pixel-perfect 1080p, touch look, 78 units below the target). The
 * controller look's battlefield is band_up() higher, the hand with it. */
static int target_hand(cui_hook_t c, uint64_t off, uint64_t f) {
    static int inside;
    if (inside || !f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
    int up = (ctrlui_active() ? band_up() : 0) + rt_ui_pushed(), fb = gl1_get_fitbox();
    uint64_t gfx = cui_rd_ptr(f - O(CUI_GAME_FIELD) + O(CUI_GAME_172F8)), lr = cui_hook_lr(c);
    if ((!up && !fb) || !gfx) return 0;
    cui_gfx_matrix(c, gfx, 0, 0);
    cui_gfx_translate(c, gfx, 0, (float)-up);
    gl1_set_fitbox(0);  /* F1 Large: the hand is on the battlefield, at the whole scale (owner 12-18) */
    inside = 1;
    cui_hook_call_orig(c, off);
    inside = 0;
    gl1_set_fitbox(fb);
    cui_hook_set_lr(c, lr);
    cui_gfx_matrix(c, gfx, 2, 0);
    return 1;
}

int padui_pad_nav(void);
void padui_battle_side_cmds(int bits);
/* issue #16: BattleClass::CheckBattleMenuCommand(BattleClass, BTLACT &actor) builds the command list from the member's ids (actor+0x2b4, -1
 * ends), then (while BattleClass+0x6e20 is set) writes `count` rows into the list widget (+0x6e50, rows +0xc0) with no size check. In the
 * controller look Defend 3 / Row 4 leave the list (Left / Right open their side windows, padui.c): taken out of the member's ids for the call
 * and put back after (B 12-21: never shorten its result, the widget would be overrun).
 * M 12-21 (a look switch on the same turn kept the greyed rows; the other way would overrun): the hiding follows the look only when the
 * widget is (re)built: rows 0 = a fresh build (the game's widget is reused, its rows cleared), then the current look; else the mode the
 * widget was built with, so the count always fits its rows. A look flip rebuilds the list (battle_flip_rebuild) with g_cmd_force */
static int g_cmd_mode = -1, g_cmd_force = -1;
static int bcmd_hook(cui_hook_t c, uint64_t off, uint64_t bc) {
    static int inside;
    if (inside) return 0;
    uint64_t act = cui_hook_arg(c, 1), list = cui_rd_ptr(bc + O(CUI_BATTLE_6E50));
    const int rows = list ? (int)cui_rd32(list + O(CUI_ITEM_C0)) : 0;
    int mode = g_cmd_force >= 0 ? g_cmd_force : rows == 0 || g_cmd_mode < 0 ? ctrlui_active() : g_cmd_mode;
    if (g_cmd_force >= 0 || rows == 0 || g_cmd_mode < 0) g_cmd_mode = mode;
    if (!mode || !act) { padui_battle_side_cmds(0); return 0; }  /* (the game's list as it is) */
    int32_t ids[64];
    int n = 0, had = 0;
    for (; n < 64; n++) { ids[n] = (int32_t)cui_rd32(act + O(CUI_BTLACT_2B4) + 4u * (uint32_t)n); if (ids[n] < 0) break; }
    if (n >= 64) return 0;  /* (no end found: left alone) */
    for (int i = 0, m = 0; i <= n; i++) {
        if (i < n && (ids[i] == 3 || ids[i] == 4)) { had |= ids[i] == 3 ? 1 : 2; continue; }
        cui_wr32(act + O(CUI_BTLACT_2B4) + 4u * (uint32_t)m++, (uint32_t)ids[i]);  /* (the -1 end too) */
    }
    inside = 1;
    cui_hook_call_orig(c, off);
    inside = 0;
    for (int i = 0; i <= n; i++) cui_wr32(act + O(CUI_BTLACT_2B4) + 4u * (uint32_t)i, (uint32_t)ids[i]);  /* the member's ids as they were */
    /* (no cui_hook_set_lr: call_orig restores the registers, and the return address may be a host call's (ARM, 1.1.3 g32_call: the nested
     * call from battle_flip_rebuild); forcing the Thumb bit on it hung 1.1.3, 12-21) */
    padui_battle_side_cmds(had);
    return 1;
}
int padui_battle_side_win(int *row);
/* issue #16 (owner 12-21): the Row / Defend side window (padui.c side_keys): the game's window, the command's own name (its record: Row is
 * system_message 457 there, padui row_command_name) and the game's hand, level with the focused command; drawn after BattleMenuDraw in the
 * band space (B, BATTLEMENU-B.md 5). Placement (owner to pick, B's mockup sheet b144): Row over the command window's left edge, Defend
 * just right of it */
/* owner 12-21: the full frame with its border padding, the word inside the inner area as the command window's rows (the frame never on the
 * glyphs); Row at the command window's left edge, Defend at its right edge (never over the enemy window), level with the focused row */
enum { SIDE_H = 40, SIDE_TEXT_X = 34, SIDE_PAD_R = 14, SIDE_TEXT_Y = 10 };
static void side_window(cui_hook_t c, uint64_t bc, uint64_t gfx) {
    int row = 0;
    const int which = padui_battle_side_win(&row);  /* 1 Defend, 2 Row */
    uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
    if (!which || !gc || !gfx) return;
    uint64_t recs = cui_rd_ptr(gc + O(CUI_GAME_343E8));
#ifdef FFD_V113
    const uint64_t stride = 0x28;
#else
    const uint64_t stride = 0x30;
#endif
    uint64_t name = recs ? cui_rd_ptr(recs + (which == 2 ? 4 : 3) * stride) : 0;
    if (!name || !*cui_cstr(name)) return;
    int n, pitch;
    dock_rows(&n, &pitch);
    if (row < 0) row = 0;
    if (row > n - 1) row = n - 1;
    uint64_t sp = cui_hook_sp(c);
    cui_hook_set_sp(c, (sp - 0x80) & ~(uint64_t)15);
    int tw = cui_str_width(c, name);
    if (tw <= 0 || tw > 300) tw = 60;
    const int w = SIDE_TEXT_X + tw + SIDE_PAD_R, y = BAND_Y + 2 + pitch * row + pitch / 2 + (int)DOCK_TEXT_DY - SIDE_H / 2;
    const int x = which == 2 ? band_left() : band_left() + CMD_W - w;
    uint64_t a[7] = {gc, gfx, (uint64_t)(uint32_t)x, (uint64_t)(uint32_t)y, (uint64_t)(uint32_t)w, (uint64_t)SIDE_H, 0xa0};
    g_band_nobleed = 1;
    cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
    g_band_nobleed = 0;
    uint64_t col[2] = {gc, 0xffffffffu};
    cui_call_nested(c, CUI_FN_SET_COLOR, 2, col);
    uint64_t s[4] = {gc, name, (uint64_t)(uint32_t)(x + SIDE_TEXT_X), (uint64_t)(uint32_t)(y + SIDE_TEXT_Y)};
    cui_call_nested(c, CUI_FN_DRAW_STRING, 4, s);
    uint64_t h[4] = {gc, (uint64_t)(uint32_t)(x + 2), (uint64_t)(uint32_t)(y + SIDE_H / 2 - 16), (uint64_t)(uint32_t)cui_rd32(gc + O(CUI_GAME_17540))};
    cui_call_nested(c, CUI_FN_HAND_DRAW, 4, h);
    cui_hook_set_sp(c, sp);
}
/* FieldClass+0xfbe8 = its Menu button (id 2), +0xfbf0 = Save (id 3). Only in the field scene: later the two pointers are stale, and a battle's or the
 * title's new button can get the same address (M 12-24: "Back" or the target list's small button was not drawn on Android, now and then) */
static int field_button(uint64_t f, uint64_t item) {
    return cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 3 && (item == cui_rd_ptr(f + O(CUI_FIELD_FBE8)) || item == cui_rd_ptr(f + O(CUI_FIELD_FBF0)));
}
static uint64_t field_menu(void) {  /* not 0 = the game's Menu button is there now (also where the look or the on-screen gamepad leaves it undrawn): not in a scene, a banner, a message */
    const uint64_t f = field_class(), it = f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 3 ? cui_rd_ptr(f + O(CUI_FIELD_FBE8)) : 0;
    return it && cui_rd8(it + O(CUI_ITEM_C)) && cui_rd8(it + O(CUI_ITEM_14)) && cui_rd8(it + O(CUI_ITEM_D)) ? it : 0;
}
int ctrlui_field_menu(void) { return field_menu() != 0; }
int ctrlui_field_menu_box(float r[4]) {  /* x, y, width, height in the game's units; 0 = not there */
    const uint64_t it = field_menu();
    if (!it) return 0;
    r[0] = cui_rdf(it + O(CUI_ITEM_28)); r[1] = cui_rdf(it + O(CUI_ITEM_2C)); r[2] = cui_rdf(it + O(CUI_ITEM_30)); r[3] = cui_rdf(it + O(CUI_ITEM_34));
    return r[2] > 0 && r[3] > 0;
}
int rt_ctrlui(cui_hook_t c, uint64_t off) {
    uint64_t item = cui_hook_arg(c, 0), f = field_class();
    if (off == 0x3921f8) return item ? bcmd_hook(c, off, item) : 0;  /* issue #16 (every look: the widget's mode decides) */
    if (off == 0x3ac178 && item) padui_button_draw(item);  /* JobsMenuButton::Draw, every look: whose label the DrawString hook 0x3ac788 centres (ctrlui_w.c) */
    if (off == 0x397850) return target_hand(c, off, f);
    if (off == 0x419458 && ctrlui_pad_hidden()) return item == cui_rd_ptr(f + O(CUI_FIELD_FBE0));  /* ctrlui_hide_pad (ctrlui.c) */
    if (off == 0x3ac178 && f && item && ctrlui_host_pad_on() && field_button(f, item)) return 1;  /* ctrlui_host_pad */
    if (off == 0x3ac178 && f && item && ctrlui_own_map_on() && !ctrlui_active() && cui_rd32(item + O(CUI_ITEM_8)) == 0x10001 && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 3) return 1;  /* the host's stands for it (host/mapbtn.c) */
    if (!ctrlui_active()) {
        /* owner 12-14 (v0.1.5, BACKLOG #15): touch look + a pad in use. The member pick (Job / Ability / Magic / Equipment / Status): the
         * pad moved the game's member (+0x38) but the hands stayed on the touch selection. The row hand follows the pad (0x3ae7fc below) and
         * the name column's touch hand (type 5, +0xb4) is not drawn, as in the controller look */
        if (!f || !item || !padui_pad_nav()) return 0;
        if (off == 0x3ac178) {
            static int in_off;
            uint64_t gc = f - O(CUI_GAME_FIELD), m = gc + O(CUI_GAME_MENU);
            uint32_t ty = cui_rd32(item + O(CUI_ITEM_A4)), mode = cui_rd32(m + O(CUI_MENU_10));
            int pick = ty == 5 && mode == 0 && cui_rd32(m + O(CUI_MENU_40)) == 1;
            int cfg = ty == 7 && mode == 8;  /* v0.1.5 (ORCH): Config's row labels (type 7, +0xb4 = the current row): the game's row hand off, ours (padui) marks the focus: one hand */
            if (in_off || !(cui_rd32(m) & 0xff) || (!pick && !cfg)) return 0;
            uint8_t cur = cui_rd8(item + O(CUI_ITEM_B4)), nocur = 0;
            uint64_t lr64 = cui_hook_lr(c);
            cui_wr8(item + O(CUI_ITEM_B4), nocur);
            in_off = 1;
            cui_hook_call_orig(c, off);
            in_off = 0;
            cui_wr8(item + O(CUI_ITEM_B4), cur);
            cui_hook_set_lr(c, lr64);
            return 1;
        }
        if (off != 0x3ae7fc) return 0;
    }
    if (!f || !item) return 0;
    switch (off) {
    case 0x40ffa4: {  /* MenuClass::DrawScrollCursor(menu, gfx): the abilities of the Job page's two jobs: the arrows at the right edge like every list's (ctrlui_w.c 0x4062a8) */
        if (!portraits_rows_on() || cmdlay_menu_mode() != 1) return 0;
        const int sc = (int)cui_rd32(item + O(CUI_MENU_BE4)), end = (int)cui_rd32(item + O(CUI_MENU_BF4)) * (int)cui_rd32(item + O(CUI_MENU_BE8)) - (int)cui_rd32(item + O(CUI_MENU_BF8));
        uint64_t a[5] = {cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), cui_hook_arg(c, 1), 1, SCROLL_X, PT_CMP_UP_Y};
        if (sc > 0) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
        a[2] = 2; a[4] = PT_CMP_DOWN_Y;
        if (sc < end) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
        return 1; }
    case 0x388740:  /* issue #16: BattleClass::BattleMenuDraw(B, gfx): run it, then the Row / Defend side window over it (the command list's own
                     * hand not drawn while it is open: the cursor is in the window) */
        { static int inside;
          if (inside || !padui_battle_side_win(NULL)) return 0;
          if (cui_rd32(item + O(CUI_BATTLE_6E18)) != 1 || (int32_t)cui_rd32(item + O(CUI_BATTLE_6E30)) > 0 || cui_rd8(item + O(CUI_BATTLE_7C4C))) return 0;
          uint64_t gfx = cui_hook_arg(c, 1), lr = cui_hook_lr(c);
          inside = 1;
          cui_hook_call_orig(c, off);
          inside = 0;
          cui_hook_set_lr(c, lr);
          side_window(c, item, gfx);
          return 1;
        }

    case 0x4187e4:  /* #11 P4: JobsMenuScrollBar::Draw (item x0): in a battle the fat drag bar beside the skill / item list is not drawn; the list's own
                     * small blinking arrows (+0xb0, set where its pitch is halved) show that it scrolls. Touch drags on the bar's rect still work */
        return cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4 || padui_worldmap_on();  /* + B69 the world-map place list */
    case 0x4138e4:  /* MenuWidget::Draw: step 2c, the battle drawer widget (BattleClass = GameClass + 0x44d80, widget at +0x6e38), only in a battle */
        { uint64_t gc = f - O(CUI_GAME_FIELD);
          if ((cui_rd32(gc + O(CUI_GAME_175F8)) == 4 && item == cui_rd_ptr(gc + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E38))) || padui_config_tab(item)) return 1;  /* + step 6h config page tabs */
          if (g_wm.frame == g_hook_frame) wm_layout(item);  /* B69: the world-map panel's tabs and place list in the two windows */
          tp_layout(item, gc);  /* owner 12-15: the Magic / Item target pick without the All column, its member rows centred */
          /* walk batch A: run the draw with g_draw_widget = this widget, so JobsMenuButton::Draw knows whose rows it draws (no parent link) */
          static int bypass;
          if (bypass) { bypass = 0; return 0; }
          uint64_t prev = g_draw_widget, lr64 = cui_hook_lr(c);
          g_draw_widget = item;
          bypass = 1;
          cui_hook_call_orig(c, off);
          g_draw_widget = prev;
          cui_hook_set_lr(c, lr64);
          return 1; }
    case 0x3ac178: {  /* JobsMenuButton::Draw: FieldClass+0xfbe8 = Menu (id 2), +0xfbf0 = Save (id 3) */
        if (field_button(f, item) || btl_hidden_pill(item) || padui_worldmap_back(item) || padui_config_tab(item))  /* + step 6g world-map Back, 6h config tabs */
            return 1;
        /* owner 12-11: the field's script button 0 (AddScriptButton id 0 | 0x10000, event op 0xa0: Embark sysmsg 488 / Disembark 484, the only
         * texts it has in all 16 scenarios) is hidden as the Menu button; X taps it (padui field_tap), the Controls page lists it */
        { uint32_t id = cui_rd32(item + O(CUI_ITEM_8));  /* + script button 1 (0x10001, sysmsg 489 Map, the world-map viewer; R taps it) */
          if ((id == 0x10000 || id == 0x10001) && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 3) return 1; }
        /* walk batch A (W2 / W13 / W15): frameless buttons. The draw runs with type (+0xa4) 0, which draws no frame / pill / line and the
         * label at full alpha (the switch's default), then the type is put back; hit rects and states are untouched. */
        static int inside;
        if (!inside) padui_config_row(c, item);  /* gap step: config option values re-spaced (controller mode) / put back (off) */
        if (!inside && cmdlay_pick_name(item)) return 1;
        if (inside || !padui_frameless_button(item)) return 0;
        uint32_t type = cui_rd32(item + O(CUI_ITEM_A4)), zero = 0;
        uint8_t cur = cui_rd8(item + O(CUI_ITEM_B4)), nocur = 0;
        uint64_t lr64 = cui_hook_lr(c);
        padui_dialog_lab(item);  /* owner finding 18: the popup's Yes / No label is centred by the renderer (ctrlui_w.c 0x3ac788); before the type goes 0 */
        cui_wr32(item + O(CUI_ITEM_A4), (int32_t)zero);
        if (type == 5) cui_wr8(item + O(CUI_ITEM_B4), nocur);  /* walk W1: the name column's hand never followed the pad (touch only): one hand, on the party rows (0x3ae7fc) */
        int dim = padui_worldmap_tab_dim(item);  /* B69: the world-map viewer's other tab: its label grey (SetColor 0x3ac744 reads +0x74) */
        uint32_t col = cui_rd32(item + O(CUI_ITEM_74));
        if (dim) cui_wr32(item + O(CUI_ITEM_74), (int32_t)0x808080ffu);
        inside = 1;
        cui_hook_call_orig(c, off);
        inside = 0;
        padui_dialog_lab(0);
        if (dim) cui_wr32(item + O(CUI_ITEM_74), (int32_t)col);
        cui_wr32(item + O(CUI_ITEM_A4), (int32_t)type);
        if (type == 5) cui_wr8(item + O(CUI_ITEM_B4), cur);
        cui_hook_set_lr(c, lr64);
        return 1; }
    case 0x3ae7fc: {  /* walk W1: JobsMenuMemberInfoItem::Draw in the member pick (mode 0, +0x40 == 1): the row hand (+0xb8) stood on the touch
                       * selection and ignored the pad; it is drawn on the row of the pad's member +0x38 (row index from its list-local y) and the blink hand (+0xb9) is off */
        uint64_t gc = f - O(CUI_GAME_FIELD), m = gc + O(CUI_GAME_MENU);
        static int inside;
        if (inside || !(cui_rd32(m) & 0xff)) return 0;
        int pick = cui_rd32(m + O(CUI_MENU_10)) == 0 && cui_rd32(m + O(CUI_MENU_40)) == 1;
        /* walk W9: the field target pick in All mode (+0x2b4, X / Left / Right) showed no mark at all in controller mode: every member row gets the hand */
        int all = !pick && cui_rd32(m + O(CUI_MENU_2B4)) == 1 && g_draw_widget && g_draw_widget == cui_rd_ptr(m + O(CUI_MENU_C18)) && cui_rd_ptr(item + O(CUI_ITEM_A8));
        /* issue #6 (12-13): the Magic target pick (mode 4, +0x40 == 2; widget +0xc18). The pad moves the game's cursor +0x30 (A casts on that
         * member) but the row hand stood on the touch selection and the list never scrolled: the hand goes on the row of +0x30, scrolled into view */
        int tgt = !pick && !all && cui_rd32(m + O(CUI_MENU_10)) == 4 && cui_rd32(m + O(CUI_MENU_40)) == 2 && g_draw_widget &&
                  g_draw_widget == cui_rd_ptr(m + O(CUI_MENU_C18)) && cui_rd32(m + O(CUI_MENU_2B4)) != 1;
        if (!pick && !all && !tgt) return 0;
        uint8_t b8 = cui_rd8(item + O(CUI_ITEM_MB8)), b9 = cui_rd8(item + O(CUI_ITEM_B9));
        uint64_t lr64 = cui_hook_lr(c);
        if (all) cui_wr8(item + O(CUI_ITEM_MB8), 1);
        else { float y = cui_rdf(item + O(CUI_ITEM_2C)), h = cui_rdf(item + O(CUI_ITEM_34));  /* rows have id 0; row index = list-local y / row height */
          int row = h > 0 ? (int)(y / h + 0.5f) : -1, cur = (int)cui_rd32(m + O(CUI_MENU_30));
          if (tgt) cui_wr8(item + O(CUI_ITEM_MB8), (uint8_t)(item == tgt_show(g_draw_widget, cur)));  /* the row itself (y / h rounding put the hand one row off) */
          else cui_wr8(item + O(CUI_ITEM_MB8), (uint8_t)(h > 0 && row == (int)cui_rd32(m + O(CUI_MENU_38)))); }
        cui_wr8(item + O(CUI_ITEM_B9), 0);
        inside = 1;
        cui_hook_call_orig(c, off);
        inside = 0;
        cui_wr8(item + O(CUI_ITEM_MB8), b8); cui_wr8(item + O(CUI_ITEM_B9), b9);
        cui_hook_set_lr(c, lr64);
        return 1; }
    case 0x40f06c: case 0x40fcc0:  /* walk W7: MenuClass::DrawLR / DrawPlayerIconList (x0 = MenuClass): the header's edge arrows and portrait tabs are
                                     * touch-only (raw touch hit tests, B42 Q-w6); LB / RB switch members (bar "LB RB Change") */
        return 1;
    case 0x419458:  /* JobsMenuSlidePad::Draw: FieldClass+0xfbe0 */
        return item == cui_rd_ptr(f + O(CUI_FIELD_FBE0));
    /* owner 12-08: with the band raised over the prompt bar, the battlefield moves up with it (the top band_up() units of the background leave the
     * picture, like the original layout above the band). Fighters (MtxSpriteManager::Draw, both managers), particles, status icons and the turn marker
     * (GameClass::DrawBtlIconAnime; x1 = gfx) are drawn through a translate (the target hand: target_hand above); the background by the CTRLUI_PRE pair around BattleDraw's DrawBtlBg call. The top message / screen flashes stay. */
    case 0x37ba38: case 0x3776b8: case 0x386f3c: case 0x3f3a04: {
        static int inside;
        int up = band_up();
        if (inside || !up || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
        uint64_t gfx = cui_hook_arg(c, 1), lr = cui_hook_lr(c);
        if (!gfx) return 0;
        cui_gfx_matrix(c, gfx, 0, 0);
        cui_gfx_translate(c, gfx, 0, (float)-up);
        inside = 1;
        cui_hook_call_orig(c, off);
        inside = 0;
        cui_hook_set_lr(c, lr);
        cui_gfx_matrix(c, gfx, 2, 0);
        return 1; }
    }
    return 0;
}

#define SAVE_P 44
static uint64_t g_sv_menu;
static uint64_t g_tgt_list;  /* the last target list InitTargetCursor built (x21 at 0x3971e8) */
static int32_t g_sv_x, g_sv_y;
static int g_sv_pend;
/* the compact layout is chosen when the save scene builds its row widgets (first AddWidget) and kept until the next build, so the widgets,
 * the scroll pitch, the drawn rows and the text records always agree, also when controller_ui=auto switches in between */
static int g_sv_on;
static int g_yn_lab;  /* finding 8b: the save Yes / No label being drawn (0x406000 .. 0x406004) */
int rt_save_compact(void) { return g_sv_on; }

/* look flip in a battle (ORCH 12-11): the command list (SetBtlPlayerCommand, 0x394034) and the target list (InitTargetCursor, 0x3971e8) take the
 * docked or the touch geometry when the game builds them, so an `auto` flip while one is up left the old geometry. On an actual change of
 * ctrlui_active() (never per frame) both are marked stale; at the start of BattleDraw (before any UI draws) the target list is rebuilt at once
 * with the game's own builder and the group it was built with (+0x7c54; the chosen command is not touched), the command list once target
 * select is over (SetBtlPlayerCommand writes only the list widget and its arrows; deferring keeps the target mode's state alone). The
 * game's own builds clear the marks. The target row is kept when the rebuilt list has the same rows. */
static int g_flip_last = -1, g_cmd_stale, g_tgt_stale;
/* Fable 2.4: a window resize / Picture size change in a battle (1.1.3 enhance113.c resync): the docked command / target lists were sized
 * for the old dx (the band slots follow the canvas), so they are rebuilt the same way as on a look flip */
void ctrlui_battle_relayout(void) { if (ctrlui_active()) g_cmd_stale = g_tgt_stale = 1; }
void ws_enemy_resync(void);  /* enhance.c / enhance113.c */
/* the controller look's battle list (commands, skills, items, equipment) is on screen: a layout change builds the command list again, its rows
 * grey and closed to input for five frames, so the hidden frames in other layouts wait for its end (savedpics.c win_frames) */
int ctrlui_battle_list_open(void) {
    uint64_t f = ctrlui_active() ? field_class() : 0;
    if (!f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
    return (int32_t)cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18)) > 0;
}
static void battle_flip_rebuild(cui_hook_t c) {
    int a = ctrlui_active();
    if (g_flip_last >= 0 && a != g_flip_last) { g_cmd_stale = g_tgt_stale = 1; ws_enemy_resync(); }  /* (a back attack's enemies take the look's k) */
    g_flip_last = a;
    if (!g_cmd_stale && !g_tgt_stale) return;
    uint64_t f = field_class();
    if (!f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) { g_cmd_stale = g_tgt_stale = 0; return; }
    uint64_t bc = f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE);
    if (!cui_rd8(bc + O(CUI_BATTLE_6E0D))) { g_cmd_stale = g_tgt_stale = 0; return; }  /* no battle menu open: the next one is built fresh */
    int tmode = cui_rd8(bc + O(CUI_BATTLE_7C4C)) != 0;
    uint64_t sv[32];
    if (tmode && g_tgt_stale) {
        uint64_t list = g_tgt_list;
        int32_t sel = list ? (int32_t)cui_rd32(list + O(CUI_ITEM_F8)) : -1, rows = list ? (int32_t)cui_rd32(list + O(CUI_ITEM_C0)) : 0;
        cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
        cui_hook_set_arg(c, 0, bc); cui_hook_set_arg(c, 1, cui_rd32(bc + O(CUI_BATTLE_7C54)));
        cui_hook_invoke(c, CUI_HF_INIT_TARGET);
        cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        g_tgt_stale = 0;
        if (g_tgt_list && g_tgt_list == list && sel >= 0 && sel < rows && (int32_t)cui_rd32(list + O(CUI_ITEM_C0)) == rows) cui_wr32(list + O(CUI_ITEM_F8), (uint32_t)sel);
        if (getenv("FFD_FLIP_LOG")) rt_log("ctrlui flip: target list rebuilt (active %d, group %d, row %d of %d)\n", a, (int)cui_rd32(bc + O(CUI_BATTLE_7C54)), sel, rows);
    }
    if (!tmode && g_cmd_stale) {
        g_tgt_stale = 0;  /* target select is over: its next list is built fresh */
        cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
        /* issue #16 (M 12-21): the command ids for the new look first (Defend / Row hidden or back), with +0x6e20 cleared for the call so it
         * writes no rows into the widget built for the old look (the row loop's only gate); the builder then makes a widget of that size */
        uint64_t act = cui_rd_ptr(bc + O(CUI_BATTLE_6E20));
        if (act) {
            uint64_t ca[2] = {bc, act};
            g_cmd_force = a;
            cui_wr_ptr(bc + O(CUI_BATTLE_6E20), 0);
            cui_call_nested(c, CUI_FN_CHECK_BTL_CMD, 2, ca);
            cui_wr_ptr(bc + O(CUI_BATTLE_6E20), act);
            g_cmd_force = -1;
        }
        cui_hook_set_arg(c, 0, bc);
        cui_hook_set_reg(c, 19, bc);  /* 1.2.0: its tail AddItem (0x3940c4) runs after the epilogue, with the CALLER's x19, which the game's callers hold = BattleClass (BattleDraw's x19 is gfx) */
        cui_hook_invoke(c, CUI_HF_SET_BTL_CMD);
        cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        g_cmd_stale = 0;
        if (getenv("FFD_FLIP_LOG")) rt_log("ctrlui flip: command list rebuilt (active %d)\n", a);
    }
}

/* #11 P1 (owner 12-13: style A, colour set by the player): GameClass::DrawWindow 0x3e1998 fills the window with two vertical gradients
 * (top -> mid, mid -> bottom; colours 0xRRGGBBAA built from literals, alpha = the caller's) before its frame. In the controller look the
 * three colours come from window_color: top = the colour, mid = 55 %, bottom = 30 % (the classic darker foot). */
static int g_win_rgb = 7 << 10 | 10 << 5 | 25;
void ctrlui_window_color(int rgb15) { g_win_rgb = rgb15 & 0x7fff; }
static uint32_t win_col(int pct, uint32_t alpha_from) {
    int r = (g_win_rgb >> 10 & 31) * 255 / 31, g = (g_win_rgb >> 5 & 31) * 255 / 31, b = (g_win_rgb & 31) * 255 / 31;
    r = r * pct / 100; g = g * pct / 100; b = b * pct / 100;
    return (uint32_t)r << 24 | (uint32_t)g << 16 | (uint32_t)b << 8 | (alpha_from & 0xff);
}
static void win_fill(cui_hook_t c, int top_pct, int bot_pct) {  /* FillRect(gfx, x, y, w, h, c0 w5, c1 w6, c2 w7, c3 [sp]): c0 / c1 top, c2 / c3 bottom */
    uint32_t a = (uint32_t)cui_hook_arg(c, 5) & 0xff;
    if (a >= 0x40) a = 0xff;  /* P1 solid windows (the battle band passes a see-through alpha); a fade's first frames keep theirs */
    uint32_t t = win_col(top_pct, a), bo = win_col(bot_pct, a);
    cui_hook_set_arg(c, 5, t); cui_hook_set_arg(c, 6, t); cui_hook_set_arg(c, 7, bo);
#ifdef FFD_V113
    cui_hook_set_arg(c, 8, bo);  /* 1.1.3: c3 = [sp+0x10] (B59) */
#else
    cui_wr32(cui_hook_sp(c), (int32_t)bo);
#endif
}

/* #11 P2 / owner 12-13 ("the magic menus in the bottom part, like the older games"): a battle skill / item list (StartBattleMenuSkill, rect
 * (0, 56, 592, 216), pitch 212 / 5 = 42, 2 or 3 columns) moves into the bottom band: the band's full width, the band's 109 units high, half the
 * pitch (21: 5 rows), the same column count. Draw, scissor, scrolling and CalcTouchIndex read these fields (B58), so touch follows. The fields as
 * the game built them are kept per list, and the touch look (auto) gets them back. */
enum { BL_X, BL_Y, BL_W, BL_H, BL_D0, BL_D4, BL_D8, BL_DC, BL_N };
static const int k_bl_ids[BL_N] = {CUI_ITEM_28, CUI_ITEM_2C, CUI_ITEM_30, CUI_ITEM_34, CUI_ITEM_D0, CUI_ITEM_D4, CUI_ITEM_D8, CUI_ITEM_DC};
static struct { uint64_t l; float v[BL_N]; uint32_t ac; } g_bl[8];
static uint64_t g_banner_gfx;  /* finding 9: the banner translate pushed at 0x3873b0 */
/* #16 (M, B6 measured 12-14): the game centres the banner contents by its own width measure (icon path: (638 - (icon + name)) / 2 on 319,
 * name left-anchored after the icon + 2; name only: anchor centre on 320), and that measure runs wider than the drawn glyphs: the drawn
 * contents sat 1.4..3.9 units left of the window centre. Now the name is drawn by the renderer's drawn-width centring (padui_centre_text)
 * and the icon placed so icon + 2 + drawn name are centred on 320; the drawn width is the last draw's (the game width until then). */
static float g_banner_ink;   /* the name's drawn width at the last draw (units) */
static int g_banner_sw, g_banner_icon, g_banner_ct;  /* the game width it belongs to; this draw has an icon; centring on */
static float g_banner_tx;    /* the name's centre x when an icon leads */
static int g_cur_banner_sw;  /* the game width of this draw's name (set at the window, 0x3873b0) */
static int bl_find(uint64_t l) { for (int i = 0; i < 8; i++) if (g_bl[i].l == l) return i; return -1; }
/* owner 12-14 (v0.1.5): a list moved into the band (bl_to_band): its centred cell (the item list's full-width "Equipment" header) is drawn
 * left-aligned after the hand as its other rows (textfit.c / textfit113.c) */
int ctrlui_band_list(uint64_t l) { return ctrlui_active() && l && bl_find(l) >= 0; }
/* v0.1.5 (owner 12-14, "centred on its own row, the hand next to it"): the band list's centred header label ("Equipment") is noted where the
 * game draws it (centre x, width, the cell's left; list-local units, this frame), and the hand on that header row (row 0, column 0) moves so
 * it sits the usual 38 units before the label's start, as on the rows (label at cell left + 38) */
static struct { int frame, cx, tw, left; } g_head = {-1, 0, 0, 0};
void ctrlui_head_note(int cx, int tw, int left) { g_head.frame = g_hook_frame; g_head.cx = cx; g_head.tw = tw; g_head.left = left; }
int ctrlui_head_hand_dx(int row, int col) {  /* consumed by the list's one hand draw (B66b: a later list never sees another's header) */
    int ok = row == 0 && col == 0 && g_head.frame == g_hook_frame && g_head.tw > 0;
    g_head.frame = -1;
    return ok ? (g_head.cx - g_head.tw / 2) - (g_head.left + 38) : 0;
}
int ctrlui_band_any(void) {  /* 1.1.3 (textfit113 hk_head): no list pointer at its header call; a band list is up in this battle */
    if (!ctrlui_active()) return 0;
    for (int i = 0; i < 8; i++) if (g_bl[i].l) return 1;
    return 0;
}
static int mp_column(uint64_t l, int on);
static void bl_to_band(uint64_t l) {
    int i = bl_find(l);
    if (i < 0) {
        for (i = 0; i < 8 && g_bl[i].l; i++) {}
        if (i == 8) i = 0;
        g_bl[i].l = l;
        for (int k = 0; k < BL_N; k++) g_bl[i].v[k] = cui_rdf(l + O(k_bl_ids[k]));
        g_bl[i].ac = (uint32_t)cui_rd32(l + O(CUI_ITEM_AC));
    }
    const float *o = g_bl[i].v;
    int el, ew, pl, pw, dx = cui_ws_dx();
    band_rects(&el, &ew, &pl, &pw);
    float w = (float)ws_band_w(dx), cols = o[BL_D0] > 1.0f ? (float)(int)(o[BL_W] / o[BL_D0] + 0.5f) : 2.0f, p = o[BL_D4] * 0.5f;
    if (cols < 1.0f) cols = 1.0f;
    (void)w; (void)cols;  /* the game's own x / width / cell width stay (wider cells pushed the text away from the hand) */
    /* #16 (owner via ORCH 12-14): the rows start from the band window's own left (band_left = 4 - dx), as at 4:3, so the text sits 32 in at
     * every shape; was band_left + dx (the 4:3 position: 58 units in at 16:9). The touch rects follow the item x. */
    cui_wrf(l + O(CUI_ITEM_28), o[BL_X] + (float)(band_left() - BL_HAND_IN)); cui_wrf(l + O(CUI_ITEM_2C), (float)BAND_YI);
    cui_wrf(l + O(CUI_ITEM_34), 109.0f);
    cui_wr32(l + O(CUI_ITEM_AC), 0);  /* no inner frame: the band window (0x38886c) is its window */
    cui_wrf(l + O(CUI_ITEM_D4), p); cui_wrf(l + O(CUI_ITEM_DC), p * 0.5f);
    cui_wr8(l + O(CUI_ITEM_B0), 1);  /* its own small scroll arrows (the drag bar is not drawn in a battle) */
    mp_column(l, 1);
}
static void bl_restore(uint64_t l) {
    int i = bl_find(l);
    if (i < 0) return;
    for (int k = 0; k < BL_N; k++) cui_wrf(l + O(k_bl_ids[k]), g_bl[i].v[k]);
    cui_wr32(l + O(CUI_ITEM_AC), (int32_t)g_bl[i].ac);
    mp_column(l, 0);
    g_bl[i].l = 0;
}
/* FF6PR layout (owner 12-13 night, B60): the MP cost column. JobsMenuListControl::Draw draws a row's count right-aligned (x + w - 32) in the
 * row's colour when it is > 0; skill rows have -1. In the band skill list (BattleClass+0x6e18 == 2) each row with an id gets its base MP cost
 * (GetMgcData(id): table + id * stride; cost type 1 / 2 = MP, base byte = "MP req."), the touch look gets -1 back. The game greys a row by its own
 * rule (IsUseMagic, status, MP short), so the number greys with it. */
#ifdef FFD_V113
enum { ROW_STRIDE = 0x14, ROW_ID = 0xc, ROW_COUNT = 0x10, MGC_STRIDE = 0x50, MGC_TYPE = 0x10, MGC_BASE = 0x11 };
#else
enum { ROW_STRIDE = 0x18, ROW_ID = 0x10, ROW_COUNT = 0x14, MGC_STRIDE = 0x58, MGC_TYPE = 0x18, MGC_BASE = 0x19 };
#endif
static int mp_column(uint64_t l, int on) {
    uint64_t f = field_class();
    if (!f) return 0;
    uint64_t gc = f - O(CUI_GAME_FIELD);
    if (cui_rd32(gc + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18)) != 2) return 0;
    uint64_t rows = cui_rd_ptr(l + O(CUI_ITEM_C8)), tab = cui_rd_ptr(gc + O(CUI_GAME_343C0));
    int n = (int)cui_rd32(l + O(CUI_ITEM_C0));
    if (!rows || !tab || n <= 0 || n > 256) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t r = rows + (uint64_t)i * ROW_STRIDE;
        int32_t id = (int32_t)cui_rd32(r + ROW_ID);
        if (id <= 0 || id > 2000) continue;
        int32_t v = -1;
        if (on) {
            uint64_t m = tab + (uint64_t)id * MGC_STRIDE;
            uint8_t t = cui_rd8(m + MGC_TYPE);
            if (t == 1 || t == 2) v = cui_rd8(m + MGC_BASE);
            if (v <= 0) v = -1;
        }
        cui_wr32(r + ROW_COUNT, v);
    }
    return 1;
}
/* the party's shift right (game units): the top member's sprite (left edge = home - 12) at 69.3 % of the picture width, as FF6PR (W measured
 * 1330 of 1920); FFD_PARTY_K overrides (tuning); never past the box's right margin (the 5th slot's sprite, x 460 + ~32, stays inside 640 + dx) */
static int g_party_k;
/* the party BTLACTs whose home this file shifted (noted at the home writes; a list older than ~10 s of game frames starts over) */
static uint64_t g_party_who[6];
static int g_party_n, g_party_frame;
static void party_note(uint64_t who) {
    if (g_hook_frame - g_party_frame > 600) g_party_n = 0;
    g_party_frame = g_hook_frame;
    for (int i = 0; i < g_party_n; i++) if (g_party_who[i] == who) return;
    if (g_party_n < 6) g_party_who[g_party_n++] = who;
}
/* Fable E4 (12-22): the lists and widgets this file keeps by address, dropped when the guest frees them (freed.c). Kept, a new object at the
 * same address got the old one's state: bl_to_band's saved rect of another list, the docked look, a hand offset */
int ctrlui_freed(uint64_t p, size_t n) {
    int d = 0;
#define DROP(v) do { if ((v) >= p && (v) < p + n) { (v) = 0; d++; } } while (0)
    DROP(g_dock_list); DROP(g_wm_list); DROP(g_cc_list); DROP(g_tgt_list); DROP(g_tgt_show_w); DROP(g_sv_menu);
    DROP(g_tp.w); DROP(g_tp.list); DROP(g_tp.all);  /* (any of them 0: the next pick starts fresh) */
    for (int i = 0; i < 8; i++) DROP(g_bl[i].l);
    for (int i = 0; i < g_party_n; i++) if (g_party_who[i] >= p && g_party_who[i] < p + n) { g_party_n = 0; d++; }
#undef DROP
    return d;
}
static int party_k(void);
/* owner 12-14 / B c64e3c5: the auto look flipped mid-battle: move the party by the difference while nobody moves (every object's moving byte
 * 0); home int, the object's home, current, move start and target x (floats) all get d, so a member standing forward stays forward */
/* 12-23: a hidden frame in another window layout (savedpics.c win_frames): that layout's place of the party is for this one picture. Left in, the next
 * logic step drew the party there and the one after moved it back: a jump of about five shown frames at a battle's first turn. So the frame moves
 * the drawn x (written once per step) too, and every value is put back right after it, before the game runs on */
static struct { uint64_t w, o; uint32_t home, x[5]; } g_hl[6];
static int g_hl_on, g_hl_n, g_hl_k;
static const int k_party_x[5] = {CUI_OBJ_HX, CUI_OBJ_CX, CUI_OBJ_MS, CUI_OBJ_MT, CUI_OBJ_DX};
void ctrlui_hidden_layout(int on) {
    if (!on && g_hl_n) {
        for (int i = 0; i < g_hl_n; i++) {
            cui_wr32(g_hl[i].w + O(CUI_WHO_HOME), (int32_t)g_hl[i].home);
            for (int k = 0; k < 5; k++) cui_wr32(g_hl[i].o + O(k_party_x[k]), (int32_t)g_hl[i].x[k]);
        }
        g_party_k = g_hl_k;
    }
    g_hl_on = on; g_hl_n = 0;
}
static void party_flip(void) {
    int want = ctrlui_active() ? party_k() : 0, d = want - g_party_k;
    if (!d || !g_party_n) return;
    for (int i = 0; i < g_party_n; i++) {
        uint64_t o = cui_rd_ptr(g_party_who[i] + O(CUI_WHO_OBJ));
        if (!o || cui_rd8(o + O(CUI_OBJ_MOV))) return;
    }
    if (g_hl_on && g_hl_n) return;  /* (moved for this hidden frame already) */
    if (g_hl_on) g_hl_k = g_party_k;
    for (int i = 0; i < g_party_n; i++) {
        uint64_t w = g_party_who[i], o = cui_rd_ptr(w + O(CUI_WHO_OBJ));
        if (g_hl_on) {
            g_hl[g_hl_n].w = w; g_hl[g_hl_n].o = o; g_hl[g_hl_n].home = cui_rd32(w + O(CUI_WHO_HOME));
            for (int k = 0; k < 5; k++) g_hl[g_hl_n].x[k] = cui_rd32(o + O(k_party_x[k]));
            g_hl_n++;
        }
        cui_wr32(w + O(CUI_WHO_HOME), (int32_t)cui_rd32(w + O(CUI_WHO_HOME)) + d);
        for (int k = 0; k < (g_hl_on ? 5 : 4); k++) cui_wrf(o + O(k_party_x[k]), cui_rdf(o + O(k_party_x[k])) + (float)d);
    }
    g_party_k = want;
}
static int party_k_raw(void);
static int party_k(void) {
    /* issue #9 (B94): a back attack mirrors the actor pass (screen x = 490 - x), so +k would move the party LEFT, off screen: none then.
     * BattleClass+0x7de8 bit 2 is set before the homes are written (AppearBtlCharacter). Owner 12-21 (B, BACKATTACK-B.md 6-7): the enemies
     * take this k instead (enhance.c en_shift_for, ctrlui_back_k), so the gap is the normal battle's */
    { uint64_t f = field_class();
      if (f && (cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_7DE8)) >> 2) & 1) return 0; }
    return party_k_raw();
}
/* the party's k in a normal battle of this look (0 in the touch look): what a back attack's enemies move by in addition (enhance.c / enhance113.c) */
int ctrlui_back_k(void) { return ctrlui_active() ? party_k_raw() : 0; }
static int party_k_raw(void) {
    const char *e = getenv("FFD_PARTY_K");
    int dx = cui_ws_dx(), k = e ? atoi(e) : (int)((640.0f + 2.0f * (float)dx) * 0.693f + 0.5f) - dx - 388;
    int mx = 640 + dx - 4 - (412 + 4 * 12) - 32;
    if (k > mx) k = mx;
    return k < 0 ? 0 : k;
}
static uint64_t g_info_gfx;

static void pt_row_line(cui_hook_t c, int id, int back) {
#ifdef FFD_V113
    enum { PARTY = 0x2049c };  /* GameClass: the party in use, then three lists of member ids (anyjob.c GC_PARTY) */
#else
    enum { PARTY = 0x21424 };
#endif
    static const float rgb[3] = {PT_ROW_LINE_RGB};
    const uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
    const int p = gc ? (int)cui_rd32(gc + PARTY) : -1;
    if (p < 0 || p > 2 || (int)cui_rd32(gc + PARTY + 4 + 0x20u * (uint32_t)p) == id || !portraits_white()) return;
    const float x = (float)((int32_t)cui_hook_arg(c, 3) - (back ? 16 : 0) - (g_mi_draw ? MI_PORTRAIT : 0)), y = (float)(int32_t)cui_hook_arg(c, 4), h = portraits_units(PT_ROW_LINE_H);
    gl1_host_quad(portraits_white(), x + portraits_units(PT_ROW_LINE_X0), y + 2.16f - h / 2, portraits_units(PT_ROW_LINE_X1) - portraits_units(PT_ROW_LINE_X0), h, rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1);
}
#ifdef FFD_V113
#define ctrlui_ail_mine ctrlui_ail_mine113
#endif
/* a member's ailment signs (pictures 0 .. 5 from 0x34; st = MEMBER_STATUS + 0x120, 0x02 and 0x80 have no sign) take turns by the battle bar's clock: 1 = it is pic's */
int ctrlui_ail_mine(int pic, unsigned st) {
    static const uint8_t k_mask[6] = {0x01, 0x04, 0x08, 0x10, 0x20, 0x40};
    int set[6], n = 0;
    for (int i = 0; i < 6; i++) if (st & k_mask[i]) set[n++] = i;
    return n && pic == set[ail_turn() % n];
}
/* the scroll arrows (owner 12-26, scroll-arrows.png): one rule for every list in the controller look: both at its window's right edge, up at the top and
 * down at the bottom, as far from the frame (SCROLL_GAP), solid, the game's own blink. The menu pages' lists: ctrlui_w.c 0x4062a8; our settings: v2_scroll_mark.
 * Here JobsMenuListControl::Draw's two DrawIcon calls (x = the arrow's middle, y = the up arrow's top / the down arrow's tip, alpha: arg 5), in the
 * list's own units: wx = its window's right edge, y0 / y1 = the window's top and bottom */
#define LIST_ARROW_IN 25.4f   /* the arrow's middle from the right edge: the menu pages' place */
static void list_arrow(cui_hook_t c, uint64_t l, int down) {
    float wx, y0 = 0, y1 = 109;
    if (!ctrlui_active() || !l) return;
    const int b = bl_find(l);
    if (padui_worldmap_on() && g_wm.frame == g_hook_frame) { wx = (float)(g_wm.W - 8 + WM_IN); y0 = -4; y1 = 272; }  /* its window: 44 .. 320, the list from 48 */
    else if (is_docked(l)) wx = cui_rdf(l + O(CUI_ITEM_30)) + DOCK_IN;
    else if (b >= 0) wx = (float)(ws_band_w(cui_ws_dx()) + BL_HAND_IN) - g_bl[b].v[BL_X];
    else return;
    cui_hook_set_argf(c, 0, wx - LIST_ARROW_IN);
    cui_hook_set_argf(c, 1, down ? y1 - SCROLL_GAP : y0 + SCROLL_GAP);
    cui_hook_set_arg(c, 5, 255);
}
void rt_ctrlui_pre(cui_hook_t c, uint64_t addr) {
    if (equippage_pre(c, addr)) return;  /* .. the Equipment page (equippage.c) */
    if (magicpage_pre(c, addr)) return;  /* .. the Magic page (magicpage.c): 0 where the older rules below have the same place and the page is the game's */
    if (abilpage_pre(c, addr)) return;  /* portraits: the Ability page (abilpage.c); none of its places is anyone else's */
    if (addr == 0x3e1a8c || addr == 0x3e1ac0) {  /* #11 P1: DrawWindow's two gradient fills */
        if (ctrlui_active()) win_fill(c, addr == 0x3e1a8c ? 100 : 55, addr == 0x3e1a8c ? 55 : 30);
        return;
    }
    if (addr == 0x3ea19c || addr == 0x3ea1c4) {  /* #11 P1: DrawMenuBG's two halves (320 x 384, a horizontal gradient dark edge -> lighter centre): the window colour, dim */
        if (ctrlui_active()) {
            uint32_t a = (uint32_t)cui_hook_arg(c, 5) & 0xff, e = win_col(14, a), m = win_col(26, a), l = addr == 0x3ea19c ? e : m, r = addr == 0x3ea19c ? m : e;
            cui_hook_set_arg(c, 5, l); cui_hook_set_arg(c, 6, r); cui_hook_set_arg(c, 7, l);
#ifdef FFD_V113
            cui_hook_set_arg(c, 8, r);
#else
            cui_wr32(cui_hook_sp(c), (int32_t)r);
#endif
        }
        return;
    }
    if (addr == 0x3f4980 && !ctrlui_active()) {  /* #11 P2: a battle skill / item list halved in the controller look gets its pitch back in the touch look (auto) */
        uint64_t l = cui_hook_arg(c, 0), f = field_class();
        if (l && f && !is_docked(l) && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4) {
            bl_restore(l);
        }
        return;
    }
    /* owner 12-13: with the skill / item list in the band, DrawSkillInfoWindow's two windows (name + MP at y 275, the description at y 300) move to
     * the top of the picture: a translate around its call in BattleSceneDraw (bl at 0x385580, x1 = gfx; back at 0x385584) */
    if (addr == 0x385580) {
        if (ctrlui_active()) {
            g_info_gfx = cui_hook_arg(c, 1); g_info_pushed = 1;
            if (battle_equip_state()) {  /* issue #24: the equipment change: its header stands in the name window's place (0x3887d4) */
                g_info_pushed = 2; g_band_nobleed = 1;
                cui_gfx_matrix(c, g_info_gfx, 0, 0);
                cui_gfx_translate(c, g_info_gfx, (float)band_left(), -2000.0f);  /* no name window; the line comes back at 0x387ec0 */
                equip_info_pick(); g_eqi_name = 0;
                { const uint64_t t = cui_rd_ptr(field_class() - O(CUI_GAME_FIELD) + O(CUI_GAME_4DE00)), rm = t ? cui_rd_ptr(t + cui_ptr_size * 113) : 0;
                  if (rm) g_eqi_w[1] = (float)cui_str_width(c, rm) * g_eqh.ratio; }  /* "Remove" */
                return;
            }
            g_band_nobleed = 1;  /* owner 12-14 (W, 20:9): its two windows keep their fill inside the frame (frame only), as the band's */
            cui_gfx_matrix(c, g_info_gfx, 0, 0);
            cui_gfx_translate(c, g_info_gfx, (float)band_left(), (float)(BAND_Y - (300 + HELP_H)));  /* FF6PR: directly above the band list; v0.1.5: from the band's left edge;
                                                                                                   * #16 (owner via ORCH 12-14): sharing its top edge (the help belongs to its list; was 2 above) */
        }
        return;
    }
    if (addr == 0x3887d4 || addr == 0x3887f8) {  /* issue #24 (owner 12-24): the equipment change's header window (0, 56, 640, 41) / list window (0, 95, 640, 173) */
        if (!ctrlui_active()) return;
        cui_hook_set_arg(c, 2, (uint32_t)band_left()); cui_hook_set_arg(c, 3, (uint32_t)(addr == 0x3887d4 ? EQ_HDR_Y : BAND_Y));
        cui_hook_set_arg(c, 4, (uint32_t)ws_band_w(cui_ws_dx())); cui_hook_set_arg(c, 5, addr == 0x3887d4 ? EQ_HDR_H : 109);
        g_band_nobleed = 1; g_bl_nobleed = 1;
        return;
    }
    if (addr == 0x38886c) {  /* owner 12-13: the skill / item list's window DrawWindow(gc, gfx, 0, 56, 640, 216, 0xa0) (BattleMenuDraw 0x388740) follows the
                              * list into the band: the band's left edge, y, full width, 109 high */
        uint64_t f7 = field_class();
        int st7 = f7 ? (int)cui_rd32(f7 - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18)) : 0;
        if (ctrlui_active() && (st7 == 2 || st7 == 3)) {  /* finding 7: not the equipment change (5) */
            int el, ew, pl, pw;
            band_rects(&el, &ew, &pl, &pw);
            /* BAND_Y, not BAND_YI: BattleMenuDraw runs inside BattleDraw's dy translate (order B), so dy is added there; BAND_YI (+dy) put the
             * window dy below its rows on screens taller than 16:9 (owner 12-14, v0.1.4: the rows above an empty window) */
            cui_hook_set_arg(c, 2, (uint32_t)band_left()); cui_hook_set_arg(c, 3, (uint32_t)BAND_Y);
            cui_hook_set_arg(c, 4, (uint32_t)ws_band_w(cui_ws_dx())); cui_hook_set_arg(c, 5, 109);
            g_band_nobleed = 1; g_bl_nobleed = 1;  /* owner 12-14 (W, 20:9): no fill past the frame; back on after the list's rows (0x3f4f8c) */
        }
        return;
    }
    /* v0.1.5 (owner 12-14): DrawSkillInfoWindow's name window DrawWindow(0, 275, 640, 25) at the band list's width (x from the translate); for
     * items the "MP cur" pair (DrawString x 226 at 0x387c7c, the value x 298 at 0x387cb8) goes: an item costs no MP (the name stays) */
    if (addr == 0x3f50b8 || addr == 0x3f5118) { list_arrow(c, cui_hook_reg(c, 20), addr == 0x3f5118); return; }
    if (addr == 0x40fc78) {  /* B69 (owner 12-14): DrawWorldMap's right panel DrawWindow(388 + dx, 44, 252, 292) in the controller look = two
                              * style-A windows from the map's right edge (384 - dx: no gap strip) to the screen edge: a tab window (y 0..44) and
                              * the list window (44..336; the hint line sits below it) */
        if (!padui_worldmap_on()) return;
        int x = (int32_t)cui_hook_arg(c, 2), dx = x - 388, L = 384 - dx, W = 640 + dx - L;
        uint64_t a[7] = {cui_hook_arg(c, 0), cui_hook_arg(c, 1), (uint64_t)(uint32_t)L, 0, (uint64_t)(uint32_t)W, 44, cui_hook_arg(c, 6)};
        uint64_t sv[8];
        cui_regs_save(c, sv, 8);
        int nb = g_band_nobleed;
        g_band_nobleed = 1;  /* #16 (M, U17 at B / D): the tab window keeps its fill inside its frame like the list window (enhance.c turns the
                              * bleed off only for the game's own call, lr 0x40fc7c; this nested call bled a frameless band to the screen edge) */
        cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
        g_band_nobleed = nb;
        cui_regs_restore(c, sv, 8);
        cui_hook_set_arg(c, 2, (uint32_t)L); cui_hook_set_arg(c, 3, 44); cui_hook_set_arg(c, 4, (uint32_t)W); cui_hook_set_arg(c, 5, 276);  /* 8 rows from 48, the scroll arrow below them (0x3f5118), 4 below it */
        g_wm.frame = g_hook_frame; g_wm.L = L; g_wm.W = W;  /* the widgets drawn next (MenuWidget::Draw 0x40fc84) are laid out in these windows */
        return;
    }
    if (addr == 0x387c00 || addr == 0x387c7c || addr == 0x387cb8) {
        if (!g_info_pushed) return;
        if (addr == 0x387c00) { cui_hook_set_arg(c, 4, (uint32_t)ws_band_w(cui_ws_dx())); return; }
        uint64_t f = field_class();
        if (f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18)) != 2) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        return;
    }
    /* v0.1.5 (owner 12-14): JobsMenuListControl::Draw's centred header label (the battle item list's full-width "Equipment" cell: DrawString x
     * = w25 + w / 2, anchor 0x12; x20 = the list) stays centred; in a band list it is noted for the hand (ctrlui_head_note) */
    if (addr == 0x3f4db0) {
        if (ctrlui_band_list(cui_hook_reg(c, 20))) {
            /* #16: the rows start at the band window's left (bl_to_band), the list keeps the game's width: the centred header moves dx right
             * so it stays centred on the (2 dx wider) window */
            int x = (int)(int32_t)cui_hook_arg(c, 3) + ctrlui_band_dx();
            cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)x);
            ctrlui_head_note(x, cui_str_width(c, cui_hook_arg(c, 2)), (int)(int32_t)cui_hook_reg(c, 25));
        }
        return;
    }
    /* ... and DrawMoveCursor(gc, x w1, y w2, type) after the rows (x24 = row, [sp+0x40] = column) */
    if (addr == 0x3f5018) {
        int hd = ctrlui_hand_dx(cui_hook_reg(c, 20));
        if (hd) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + hd));
        hd = ctrlui_hand_dy(cui_hook_reg(c, 20));
        if (hd) cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + hd));
        if (ctrlui_band_list(cui_hook_reg(c, 20))) {
            int dx = ctrlui_head_hand_dx((int)(int32_t)cui_hook_reg(c, 24), (int)cui_rd32(cui_hook_sp(c) + 0x40));
            if (dx) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + dx));
        }
        return;
    }
    /* FF6PR: DrawSkillInfoWindow (0x387bc0) as a one-line help: the description window DrawWindow(0, 300, 640, 84) at 0x387ec0 gets HELP_H,
     * its skill-name line (DrawString y 308 at 0x387ef8) goes (the name is in the list), the description (tail call at 0x387f30, y w4 336) moves up */
    if (addr == 0x387ec0 || addr == 0x387ef8 || addr == 0x387f30) {
        if (!g_info_pushed) return;
        if (addr == 0x387ec0 && g_info_pushed == 2) cui_gfx_translate(c, g_info_gfx, 0.0f, 2000.0f + (float)(BAND_Y - (300 + HELP_H)));
        if (addr == 0x387ec0) { cui_hook_set_arg(c, 5, HELP_H); cui_hook_set_arg(c, 4, (uint32_t)ws_band_w(cui_ws_dx())); }  /* v0.1.5: the band list's width */
        else if (addr == 0x387ef8) { g_eqi_name = cui_hook_arg(c, 2); if (g_info_pushed == 2) g_eqi_w[0] = (float)cui_str_width(c, g_eqi_name) * g_eqh.ratio; cui_hook_set_arg(c, 3, (uint32_t)-2000); }
        else if (!help_one_line(c)) cui_hook_set_arg(c, 4, 300 + (HELP_H - 18) / 2);
        return;
    }
    /* FF6PR layout: the action-name banner (BattleClass 0x387360: DrawWindow(0, 0, 640, 32) at 0x3873b0, then an optional icon ([this+0x7d74] >= 1)
     * and the name at this+0x7c6d, centred on x 319) is only as wide as its contents */
    if (addr == 0x3873b0) {
        if (!ctrlui_active()) return;
        uint64_t f = field_class();
        if (!f) return;
        uint64_t bc = f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE);
        g_cur_banner_sw = cui_str_width(c, bc + O(CUI_BATTLE_7C6D));
        int tw = g_cur_banner_sw + ((int32_t)cui_rd32(bc + O(CUI_BATTLE_7D74)) >= 1 ? 22 : 0);
        if (tw <= 0) return;
        int w = tw + 64;
        if (w < 160) w = 160;
        if (w > 640) return;
        cui_hook_set_arg(c, 2, (uint32_t)(320 - w / 2)); cui_hook_set_arg(c, 4, (uint32_t)w);
        /* owner finding 9 (v0.1.5): the banner sits 4 units off the top edge; its icon and name (y 16, centred on the game's 0..32 window)
         * move with it through a translate (window y 0 inside it), so the text is centred in the banner; popped after the name (0x3874a0) */
        g_banner_gfx = cui_hook_arg(c, 1);
        cui_gfx_matrix(c, g_banner_gfx, 0, 0); cui_gfx_translate(c, g_banner_gfx, 0.0f, 4.0f);
        cui_hook_set_arg(c, 3, 0);
        return;
    }
    if (addr == 0x3887fc) {  /* BattleMenuDraw's inlined equipment change after its two windows (x20 = this): the slot header's item stands where its window is
        * (0x3887d4), the touch look gets the game's own rect back; hit tests read the same fields. The list: bl_to_band (0x3f4980) */
        static const int k_id[4] = {CUI_ITEM_28, CUI_ITEM_2C, CUI_ITEM_30, CUI_ITEM_34};
        static struct { uint64_t it; float orig[4], set[4]; } eq;
        const uint64_t it = cui_rd_ptr(cui_hook_reg(c, 20) + O(CUI_BATTLE_EQLIST));  /* the slot header = the battle's JobsMenuEquipList; the list: bl_to_band */
        if (!it) return;
        const float want[4] = {(float)band_left(), (float)(EQ_HDR_Y + cui_ws_dy()), (float)ws_band_w(cui_ws_dx()), (float)EQ_HDR_H};
        for (int k = 0; k < 4; k++) {
            const float v = cui_rdf(it + O(k_id[k]));
            if (eq.it != it || v != eq.set[k]) eq.orig[k] = v;
            eq.set[k] = ctrlui_active() ? want[k] : eq.orig[k];
            if (v != eq.set[k]) cui_wrf(it + O(k_id[k]), eq.set[k]);
        }
        eq.it = it;
        return;
    }
    /* #16 B5: JobsMenuEquipList::Draw (x20 = the list): 0x3ae0d8 a hand's label DrawString (x w3 = w27 + 32, anchor w5 0x12; hand = w27 / 294),
     * 0x3ae0dc after it; 0x3ae1a8 / 0x3ae288 the R / L item icon DrawIcon (float x s0: 70 / 364); 0x3ae1ec / 0x3ae2f0 the R / L item name
     * DrawString (x w3: 92 / 386, the second a tail call) */
    if ((addr == 0x3ae0d8 || addr == 0x3ae0dc || addr == 0x3ae1a8 || addr == 0x3ae288 || addr == 0x3ae1ec || addr == 0x3ae2f0) && ctrlui_eq_swap()) {
        if (addr == 0x3ae0d8) {
            int h = ((int)(int32_t)cui_hook_arg(c, 3) - 32) / 294;  /* x = 32 + 294 hand (1.2.0 w27 + 0x20; 1.1.3 [sp+0x50]) */
            if (h < 0 || h > 1) return;
            if (h == 0 && g_eqh.frame != g_hook_frame) {  /* a new draw: last frame's items decide the groups' widths */
                g_eqh.frame = g_hook_frame; g_eqh.has[0] = g_eqh.seen[0]; g_eqh.has[1] = g_eqh.seen[1]; g_eqh.seen[0] = g_eqh.seen[1] = 0;
            }
            float L0 = eqh_L0(h);
            cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)(int)lroundf(L0 + g_eqh.wl[h] * 0.5f));
            cui_hook_set_arg(c, 5, (cui_hook_arg(c, 5) & ~(uint64_t)7) | 1);
            int gw = cui_str_width(c, cui_hook_arg(c, 2));
            g_eqh.lab_i = h; g_eqh.lab_on = gw > 0 ? gw : 1;
            padui_centre_text(1);
        } else if (addr == 0x3ae0dc) {
            if (!g_eqh.lab_on) return;
            float w = padui_centre_text(0);
            if (w > 0.0f) { g_eqh.wl[g_eqh.lab_i] = w; g_eqh.ratio = w / (float)g_eqh.lab_on; }
            g_eqh.lab_on = 0;
        } else if (addr == 0x3ae1a8 || addr == 0x3ae288) {
            int h = addr == 0x3ae1a8 ? 0 : 1;
            cui_hook_set_argf(c, 0, eqh_L0(h) + g_eqh.wl[h] + 10.0f);
        } else {
            int h = addr == 0x3ae1ec ? 0 : 1;
            g_eqh.seen[h] = 1;
            int gw = cui_str_width(c, cui_hook_arg(c, 2));
            if (gw > 0) g_eqh.wn[h] = (float)gw * g_eqh.ratio;
            cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)(int)lroundf(eqh_L0(h) + g_eqh.wl[h] + 10.0f + 22.0f));
        }
        return;
    }
    /* #16 hand rule, member-portrait lists (owner 12-15, mock approved): JobsMenuMemberInfoItem::Draw (x19 = the item, +0xa4 = its look:
     * 0 = DrawMemberInfo (main menu party / member pick, Row), 1 / 2 = DrawMemberInfoSub / Sub2 (Magic / Item target pick)). Look 0: the
     * portrait (layout record 0x16, DrawLayoutData x w3 at 0x3ef774, only while an item draws it: 0x3ae904 .. 0x3ae908) MI_PORTRAIT right;
     * the row hand (+0xb8: DrawCursor tail call 0x3ae9f0, x w1 = 0 set at 0x3ae9bc; hooked at 0x3ae9c0 while x19 is still the item) stays
     * 6 from the frame. Looks 1 / 2: the hand MI_HAND right. Both: hand-left ->
     * portrait-left ~27.7 */
    if (addr == 0x3ae904 || addr == 0x3ae908) { g_mi_draw = addr == 0x3ae904 && ctrlui_active(); return; }
    if (addr == 0x3ef7e4) {  /* portraits (M, 0.9.3; B's reading 12-26): a member row's ailment sign. The game draws every set one at a fixed place under the name
                              * (row x + 96 + 16 i, row y + 48; w3 = the picture, 0x34 + i; the place as two floats at [sp + SX]). In the rows laid out around
                              * the faces: one at a time on line 1, right of the level, taking turns by the battle bar's clock (ORCH 12-26) */
        if (!portraits_rows_on() || !cmdlay_member_rows()) return;
#ifdef FFD_V113
        enum { SX = 0x44, SY = 0x48 };  /* 1.1.3 (0xcc7ec, B): the floats at [sp + 0x44]; no register holds the member: [sp + 0x2c] = the address of its status word (the site's map gives it as register 19) */
        const uint64_t sp = cui_hook_sp(c), mem = cui_hook_reg(c, 19) > 0x120 ? cui_hook_reg(c, 19) - 0x120 : 0;
#else
        enum { SX = 0x18, SY = 0x1c };
        const uint64_t mem = cui_hook_reg(c, 19), sp = cui_hook_sp(c);
#endif
        const int pic = (int)(int32_t)cui_hook_arg(c, 3) - 0x34;  /* (the six pictures are 0x34 .. 0x39) */
        const unsigned st = mem ? cui_rd8(mem + 0x120) : 0;
        { static int told; if (told++ < 8 && test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: sign: picture %#x, status %02x, at %.1f, %.1f\n", pic + 0x34, st, cui_rdf(sp + SX), cui_rdf(sp + SY)); }
        if (pic < 0 || pic > 5 || !(st & 0x7d)) return;
        if (!ctrlui_ail_mine(pic, st)) { cui_wrf(sp + SY, -2000.0f); return; }  /* not its turn */
        static float ax = -1e9f, ay;  /* TEST FFD_PORTRAITS_AILXY=x,y: the sign's place from the row's own (game units), while it is worked out */
        if (ax < -1e8f) { const char *e = test_getenv("FFD_PORTRAITS_AILXY"); ax = portraits_units(PT_ROW_AIL_X); ay = portraits_units(PT_ROW_AIL_Y); if (e) sscanf(e, "%f,%f", &ax, &ay); }
        cui_wrf(sp + SX, cui_rdf(sp + SX) - 96.0f - 16.0f * (float)pic + ax);
        cui_wrf(sp + SY, cui_rdf(sp + SY) - 48.0f + ay);
        return;
    }
    /* ---- portraits (M, 0.9.3): the Job page's grid (ORCH's drawing 12-26; B's reading). The game takes a cell's place from its literals and draws figure,
     * level and hand from it: the two registers with that place get the new one at the cell's first draw. 1.1.3 keeps copies in its frame. */
    if (addr == 0x40ad74 && portraits_rows_on() && cmdlay_menu_mode() == 1) {
#ifdef FFD_V113
        const uint64_t sp = cui_hook_sp(c);
        const int i = (int)cui_rd32(sp + 0x48);
#else
        const int i = (int)cui_hook_reg(c, 22);
#endif
        int x, y;
        if (portraits_job_cell(i, &x, &y)) {
            cui_hook_set_reg(c, 25, (uint64_t)(uint32_t)x); cui_hook_set_reg(c, 24, (uint64_t)(uint32_t)y);
#ifdef FFD_V113
            cui_wr32(sp + 0x5c, x); cui_wr32(sp + 0x44, y);
#endif
        }
    }
    if (addr == 0x40ae94 || addr == 0x40aec4 || addr == 0x40af04 || addr == 0x40ae48) {  /* the level under its figure: from "right of it" (x + 76 / 80 / 112, "--/--" x + 83) */
        if (!portraits_rows_on() || cmdlay_menu_mode() != 1) return;
        const int d = addr == 0x40ae94 ? 24 - 76 : addr == 0x40aec4 ? 28 - 80 : addr == 0x40af04 ? 54 - 112 : 30 - 83;  /* n ends 6 left of the figure's middle, the most ends 24 right of it */
        cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + d));
        cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) + PT_JOB_LV_UNITS));
        return;
    }
    if (addr == 0x40ae0c) {  /* a mastered job's icon in the level's place, centred */
        if (!portraits_rows_on() || cmdlay_menu_mode() != 1) return;
        cui_hook_set_argf(c, 0, cui_hook_argf(c, 0) - 50.0f); cui_hook_set_argf(c, 1, cui_hook_argf(c, 1) + (float)PT_JOB_LV_UNITS);
        return;
    }
    if (addr == 0x40af40) {  /* the hand: left of the figure, never on it (the game: 8 left of the cell, 12 under its top) */
        if (!portraits_rows_on() || cmdlay_menu_mode() != 1) return;
        cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + PT_JOB_HAND_UNITS));
        return;
    }
    if (addr == 0x3fd490 || addr == 0x3fd4dc || addr == 0x3fd594) {  /* Up / Down: rows of seven. First hook: 8 in the game's index register, so that every case comes past
                                                                      * the comparison (second hook), where the new index and the real one stand: the game does the sound and the store */
        static int from = -1, down;
        if (addr != 0x3fd594) {
            from = -1;
            if (!portraits_rows_on() || cmdlay_menu_mode() != 1) return;
            from = (int)(int32_t)cui_hook_reg(c, 8); down = addr == 0x3fd4dc;
            cui_hook_set_reg(c, 8, 8);
        } else if (from >= 0) {
            const uint64_t mn = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))) + O(CUI_GAME_MENU);
            cui_hook_set_reg(c, 20, (uint64_t)(uint32_t)portraits_job_move(from, (int)cui_rd32(mn + 0x3c0), down));
            cui_hook_set_reg(c, 8, (uint64_t)(uint32_t)from);
            from = -1;
        }
        return;
    }
    if (addr == 0x3f7188 || addr == 0x3fd42c) {  /* the list was just made: the hand starts on the hero's current job (+ 0x74: its place, 0 when it is not in the list) */
        const uint64_t mn = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))) + O(CUI_GAME_MENU);
        const int n = (int)cui_rd32(mn + 0x3c0), at = (int)cui_rd32(mn + 0x74);
        if (portraits_rows_on() && n > 0 && at >= 0 && at < n) {
            cui_wr32(mn + O(CUI_MENU_28), at);
#ifdef FFD_V113
            if (addr == 0x3fd42c) cui_hook_set_reg(c, 0, (uint64_t)(uint32_t)at);  /* 1.1.3: the hook stands on the game's own store of 0 (r0) */
#endif
        }
        return;
    }
    if (addr == 0x40b260) {  /* portraits: the Job page's two jobs, the abilities' view: SetScissor(gfx, 0, y, 640, h) */
        if (portraits_rows_on() && cmdlay_menu_mode() == 1) {
            cui_hook_set_arg(c, 2, PT_CMP_VIEW_Y); cui_hook_set_arg(c, 4, PT_CMP_VIEW_H);
            const uint64_t mn = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))) + O(CUI_GAME_MENU);
            cui_wr32(mn + O(CUI_MENU_BF8), 5 * (int)cui_rd32(mn + O(CUI_MENU_BF4)));  /* .. and for the scrolling: five of the game's rows */
        }
        return;
    }
    if (addr == 0x40a94c) {  /* portraits (M, 0.9.3): the Job page's figure in its top window (record 0x58; DrawLayoutData(gc, 0x58, slide, 0); the member x23: B): the face */
        if (!portraits_rows_on() || cmdlay_menu_mode() != 1 || cui_hook_arg(c, 1) != 0x58) return;
        const uint64_t mem = cui_hook_reg(c, 23);
        { static int told; if (told++ < 3 && test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: job page: args %d %d %d, x23 %llx, id byte %d\n", (int32_t)cui_hook_arg(c, 1), (int32_t)cui_hook_arg(c, 2), (int32_t)cui_hook_arg(c, 3), (unsigned long long)mem, mem > 0x10000 ? (int)cui_rd8(mem + 0x30) : -1); }
        if (mem <= 0x10000) return;
        const int id = (int)cui_rd8(mem + 0x30), hp = (int)cui_rd32(mem + 0x118), hpmax = (int)cui_rd32(mem + 0x1f0);
        const int ko = hp == 0 || (cui_rd8(mem + 0x120) & 0x80), low = !ko && hp <= hpmax / 8;
        const int sx = (int32_t)cui_hook_arg(c, 2), sy = (int32_t)cui_hook_arg(c, 3);
        abilpage_job_level(c, sx);  /* "LV" and the number, which the game does not show here */
        if (!portraits_hero_face(id, ko, low, PT_AB_FACE_X + (float)sx, PT_AB_FACE_Y + (float)sy, PT_MID_TOP_PX)) {  /* no face: the game's figure stands there */
            cui_hook_set_arg(c, 2, (uint32_t)(sx + PT_JOB_FIG_DX)); cui_hook_set_arg(c, 3, (uint32_t)(sy + PT_JOB_FIG_DY));
            return;
        }
        cui_hook_set_arg(c, 3, (uint32_t)-2000);
        return;
    }
    if (addr == 0x40e920) {  /* portraits (M, 0.9.3): the status page's figure (record 0xd4; the member's record x21): its portrait, and the page's lines (drawing B) */
        if (!portraits_rows_on()) return;
        const uint64_t mem = cui_hook_reg(c, 21);
        static int told;
        if (told++ < 4) rt_log("portraits: status page: args %lld %lld %lld %lld, member id %d\n", (long long)(int32_t)cui_hook_arg(c, 0), (long long)(int32_t)cui_hook_arg(c, 1), (long long)(int32_t)cui_hook_arg(c, 2), (long long)(int32_t)cui_hook_arg(c, 3), mem ? (int)cui_rd8(mem + 0x30) : -1);
        if (!mem || cui_hook_arg(c, 1) != 0xd4) return;
        const int id = (int)cui_rd8(mem + 0x30), hp = (int)cui_rd32(mem + 0x118), hpmax = (int)cui_rd32(mem + 0x1f0);
        const int ko = hp == 0 || (cui_rd8(mem + 0x120) & 0x80), low = !ko && hp <= hpmax / 8;
        /* the page's view: MenuClass + 0x3ec, 0 = the stats, 1 = equipment and abilities (Left / Right) */
        const uint64_t mn = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))) + O(CUI_GAME_MENU);
        enum { VIEW = 0x3ec };  /* the same place in both versions (found with TEST FFD_PORTRAITS_SCAN: it logs the menu object's bytes that change) */
        if (test_getenv("FFD_PORTRAITS_SCAN")) {
            static uint8_t was[0xc40]; static int have, said;
            for (int k = 0; k < 0xc40; k++) { const uint8_t b = cui_rd8(mn + (uint64_t)k); if (have && b != was[k] && said < 60 && (k < 8 || k > 0x1b)) { rt_log("portraits: scan: menu +%#x: %d -> %d\n", k, was[k], b); said++; } was[k] = b; }
            have = 1;
        }
        const int view2 = cui_rd8(mn + VIEW) != 0;
        if (!view2)
        {   /* the page's lines (drawing B), under everything else of the page. A window pixel px of the drawing is px / 1.875 - 21.34 (down: - 16.54) in
             * the units a host picture is drawn in here (measured), plus the page's slide (the call's dx) */
            static const float line[3] = {PT_ST_LINE_RGB}, dot[3] = {PT_ST_DOT_RGB};
            static const int hy[] = PT_ST_LINE_Y, col[][2] = PT_ST_STAT_COLS;
            const float sx = (float)(int32_t)cui_hook_arg(c, 2), sy = (float)(int32_t)cui_hook_arg(c, 3);
#define PT_U(px) ((float)(px) / 1.875f - 21.34f + sx)
#define PT_V(py) ((float)(py) / 1.875f - 16.54f + sy)
            const uint32_t w = portraits_white(), d = portraits_dots();
            if (w) {
                for (size_t i = 0; i < sizeof hy / sizeof hy[0]; i++) gl1_host_quad(w, PT_U(PT_ST_LINE_X0), PT_V(hy[i] - 1), (PT_ST_LINE_X1 - PT_ST_LINE_X0) / 1.875f, 2 / 1.875f, line[0] / 255, line[1] / 255, line[2] / 255, 1);
                gl1_host_quad(w, PT_U(PT_ST_LINE_VX - 1), PT_V(hy[0]), 2 / 1.875f, (float)(hy[1] - hy[0]) / 1.875f, line[0] / 255, line[1] / 255, line[2] / 255, 1);
            }
            if (d)
                for (int r = 0; r < 5; r++) {
                    for (size_t k = 0; k < sizeof col / sizeof col[0]; k++) {  /* under the ten stat rows */
                        const int len = col[k][1] - col[k][0];
                        gl1_host_quad_uv(d, PT_U(col[k][0]), PT_V(PT_ST_ROW_Y0 + PT_ST_ROW_STEP * r + PT_ST_DOT_DY - 1), (float)len / 1.875f, 3 / 1.875f, 0, 0, (float)len / 512, 1, dot[0] / 255, dot[1] / 255, dot[2] / 255, 1);
                    }
                    /* under EXP, TNL, JP, JLV and AP (the right block); none under LV / HP / MP (ORCH 12-26) */
                    gl1_host_quad_uv(d, PT_U(PT_ST_TOP_X0), PT_V(PT_ST_TOP_Y0 + PT_ST_TOP_STEP * r + PT_ST_DOT_DY - 1), (float)(PT_ST_TOP_X1 - PT_ST_TOP_X0) / 1.875f, 3 / 1.875f, 0, 0, (float)(PT_ST_TOP_X1 - PT_ST_TOP_X0) / 512, 1, dot[0] / 255, dot[1] / 255, dot[2] / 255, 1);
                }
        }
        if (!view2) {  /* the hero's battle commands at the lower right (drawing B; B's reading 12-26): the member's list (a count at + 0x412, then 16-bit command
                        * ids), without Defend (3) and the row change (4), ids 0 and above 0x3f left out as the battle does, a command once; the names from the
                        * game's own table in the language in use (read at every draw, never kept); the word "Commands" is the game's UI string 466 */
#ifdef FFD_V113
            enum { CMD_TAB = 0x32010, CMD_N = 0x3200c, CMD_REC = 0x28 };
#else
            enum { CMD_TAB = 0x343e8, CMD_N = 0x343e4, CMD_REC = 0x30 };
#endif
            static const float lab[3] = {PT_LABEL_RGB}, dot[3] = {PT_ST_DOT_RGB};
            const uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), tab = gc ? cui_rd_ptr(gc + CMD_TAB) : 0, strs = gc ? cui_rd_ptr(gc + O(CUI_GAME_4DE00)) : 0;
            const int nrec = gc ? (int)cui_rd32(gc + CMD_N) : 0, cnt = (int16_t)(cui_rd8(mem + 0x412) | cui_rd8(mem + 0x413) << 8);
            const float sx = (float)(int32_t)cui_hook_arg(c, 2), sy = (float)(int32_t)cui_hook_arg(c, 3);
            int ids[10], n = 0;
            for (int i = 0; tab && i < cnt && i < 64 && n < 10; i++) {
                const int id = (int16_t)(cui_rd8(mem + 0x414 + 2u * (uint32_t)i) | cui_rd8(mem + 0x415 + 2u * (uint32_t)i) << 8);
                int dup = id <= 0 || id > 0x3f || id == 3 || id == 4 || id >= nrec;
                for (int k = 0; k < n; k++) dup |= ids[k] == id;
                if (!dup) ids[n++] = id;
            }
            {   /* TEST FFD_PORTRAITS_CMDS="1,5,6,.." (command ids): this list in place of the member's, to see eight and nine rows */
                static int tn = -1, tid[10];
                if (tn < 0) { const char *e = test_getenv("FFD_PORTRAITS_CMDS"); tn = 0; while (e && *e && tn < 10) { tid[tn++] = atoi(e); e = strchr(e, ','); if (e) e++; } }
                if (tn) { n = 0; for (int k = 0; k < tn; k++) if (tid[k] > 0 && tid[k] < nrec) ids[n++] = tid[k]; }
            }
            const int per = n > PT_ST_CMD_PER ? PT_ST_CMD_PER9 : PT_ST_CMD_PER, step = n > 2 * PT_ST_CMD_PER ? PT_ST_CMD_STEP9 : PT_ST_CMD_STEP, y0 = n > 2 * PT_ST_CMD_PER ? PT_ST_CMD_Y9 : PT_ST_CMD_Y;
            const int rows_per = n > 2 * PT_ST_CMD_PER ? PT_ST_CMD_PER9 : PT_ST_CMD_PER;
            (void)per;
            const uint64_t word = strs ? cui_rd_ptr(strs + cui_ptr_size * (uint64_t)466) : 0;
            const uint32_t d = portraits_dots();
#define PT_TX(px) ((uint64_t)(uint32_t)(int)lroundf((float)(px) / 1.875f - 21.3f + sx))
#define PT_TY(py) ((uint64_t)(uint32_t)(int)lroundf((float)(py) / 1.875f - 24.0f + sy))
#define PT_DU(px) ((float)(px) / 1.875f - 21.34f + sx)
#define PT_DV(py) ((float)(py) / 1.875f - 16.54f + sy)
            if (word && n) {
                uint64_t a[4] = {gc, word, PT_TX(PT_ST_CMD_X0), PT_TY(PT_ST_ROW_Y0)};
                const float s = font_custom_started > 0 ? 1 : PT_ROW_LABEL_PX / PT_FONT_PX;
                gl1_text_fit(s, s, 0); gl1_text_tint(lab[0] / 255, lab[1] / 255, lab[2] / 255);
                cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
                gl1_text_fit_off();
                if (d) gl1_host_quad_uv(d, PT_DU(PT_ST_CMD_X0), PT_DV(PT_ST_ROW_Y0 + PT_ST_DOT_DY - 1), (float)(PT_ST_TOP_X1 - PT_ST_CMD_X0) / 1.875f, 3 / 1.875f, 0, 0, (float)(PT_ST_TOP_X1 - PT_ST_CMD_X0) / 512, 1, dot[0] / 255, dot[1] / 255, dot[2] / 255, 1);
            }
            for (int k = 0; k < n; k++) {
                const uint64_t name = cui_rd_ptr(tab + (uint64_t)ids[k] * CMD_REC);
                const int px = k / rows_per ? PT_ST_CMD_X1 : PT_ST_CMD_X0, py = y0 + step * (k % rows_per);
                if (!name || k / rows_per > 1) continue;
                uint64_t a[4] = {gc, name, PT_TX(px), PT_TY(py)};
                const int w = cui_str_width(c, name);  /* a name longer than its column: drawn smaller, never cut (ORCH 12-26) */
                const float room = (float)(font_custom_started > 0 ? PT_ST_CMD_X1 - PT_ST_CMD_X0 : PT_ST_CMD_ROOM) / 1.875f;  /* (the player's own font: a shrunken word loses strokes, so only beyond the next column) */
                if (w > 0 && (float)w > room) gl1_text_fit(room / (float)w, room / (float)w, 0);
                cui_call_nested(c, CUI_FN_DRAW_STRING, 4, a);
                if (w > 0 && (float)w > room) gl1_text_fit_off();
                if (d) gl1_host_quad_uv(d, PT_DU(px), PT_DV(py + PT_ST_DOT_DY - 1), (float)PT_ST_CMD_W / 1.875f, 3 / 1.875f, 0, 0, (float)PT_ST_CMD_W / 512, 1, dot[0] / 255, dot[1] / 255, dot[2] / 255, 1);
            }
        }
        {
            const float dx = (float)(int32_t)cui_hook_arg(c, 2), dy = (float)(int32_t)cui_hook_arg(c, 3), u0 = -21.34f, v0 = -16.54f;
            if (!portraits_hero_face(id, ko, low, u0 + dx, v0 + dy, PT_MID_TOP_PX)) {  /* no picture of this member: the game's figure stands there (its middle, measured: 71.2, 56.3) */
                cui_hook_set_arg(c, 2, (uint32_t)lroundf(dx + PT_HERO_FIG_PX / 1.875f + u0 - 71.2f)); cui_hook_set_arg(c, 3, (uint32_t)lroundf(dy + PT_MID_TOP_PX / 1.875f + v0 - 56.3f));
                return;
            }
        }
        cui_hook_set_arg(c, 3, (uint32_t)-2000);
        return;
    }
    if (addr == 0x3ef774) {
        if (g_mi_draw && cui_hook_arg(c, 2) == 0x16) cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) + MI_PORTRAIT));
        if (cui_hook_arg(c, 2) == 0x16 && portraits_rows_on()) {  /* portraits (M, 0.9.3): the member's picture in place of the figure; layout numbers: portraits.h */
            const uint64_t mem = cui_hook_reg(c, 19);
            if (!mem) return;
            { static int ail = -2; if (ail == -2) { const char *e = test_getenv("FFD_PORTRAITS_AIL"); ail = e ? (int)strtol(e, NULL, 16) : -1; }  /* TEST: every member shows these ailment bits in the rows */
              if (ail >= 0) cui_wr8(mem + 0x120, (uint8_t)((cui_rd8(mem + 0x120) & 0x82) | (ail & 0x7d))); }
            { static int told; if (told++ < 6 && test_getenv("FFD_PORTRAITS_LOG")) rt_log("portraits: row: member record %llx, id %d, back %d, HP %d / %d, dx %d dy %d\n", (unsigned long long)mem, cui_rd8(mem + 0x30), (int)cui_rd32(mem + 0x134), (int)cui_rd32(mem + 0x118), (int)cui_rd32(mem + 0x1f0), (int32_t)cui_hook_arg(c, 3), (int32_t)cui_hook_arg(c, 4)); }
            /* +0x30: the member's id (0..7 the heroes, then the guests), not its place in the party; +0x134: 1 = back row. The member's state by
             * the game's own test for its figure (B: DrawMemberInfo 0x3ef6bc..): lying = HP 0 or the status byte's 0x80, kneeling = HP at or below
             * an eighth of the most. The picture: without colour and darker / a little darker. */
            const int id = (int)cui_rd8(mem + 0x30), back = (int)cui_rd32(mem + 0x134) != 0, hp = (int)cui_rd32(mem + 0x118), hpmax = (int)cui_rd32(mem + 0x1f0);
            const int ko = hp == 0 || (cui_rd8(mem + 0x120) & 0x80), low = !ko && hp <= hpmax / 8;
            const uint32_t t = portraits_menu_tex(id, ko);
            const float bx = portraits_units(portraits_save_rows() ? PT_SAVE_BACK : PT_ROW_BACK);
            if (!portraits_faces_on()) pt_row_line(c, id, back);  /* owner 12-27: no lines between the rows with the faces */
            if (!t) {  /* no picture of this member: the game's figure, in the middle of the face's place (front and back row) */
                const float mid = portraits_units(PT_ROW_LEFT) + portraits_units(PT_ROW_FACE) / 2 + (back ? bx : 0);
                const int own = (int32_t)cui_hook_arg(c, 3) - (back ? 16 : 0) - (g_mi_draw ? MI_PORTRAIT : 0);  /* the row's own x */
                cui_hook_set_arg(c, 3, (uint32_t)(own + (int)lroundf(mid - 33.9f)));  /* (33.9: the figure's record stands at 36, and a host picture's x 0 lies 2.1 left of a record's: measured) */
                return;
            }
            /* the row's own x: the game's dx holds its back-row step (16) and, in an item list, the #16 shift (MI_PORTRAIT) */
            const float row_x = (float)((int32_t)cui_hook_arg(c, 3) - (back ? 16 : 0) - (g_mi_draw ? MI_PORTRAIT : 0)), row_y = (float)(int32_t)cui_hook_arg(c, 4);
            const float S = portraits_units(PT_ROW_FACE), Sb = back ? portraits_units(PT_ROW_BACKFACE) : S, tint = ko ? 0.62f : low ? 0.72f : 1;
            float ml = 0, mr = 1;
            portraits_span(id, &ml, &mr);  /* lined up by what is drawn: the see-through margin differs from face to face */
            gl1_host_quad(t, row_x + portraits_units(PT_ROW_LEFT) + (back ? bx : 0) - ml * Sb, row_y + 35 - 3 - S / 2 + (S - Sb), Sb, Sb, tint, tint, tint, 1);
            cui_hook_set_arg(c, 4, (uint32_t)-2000);  /* the figure: off the screen */
        }
        return;
    }
    if (addr == 0x3ae9a8) { g_mi_look = (int)cui_rd32(cui_hook_reg(c, 19) + O(CUI_MIITEM_LOOK)); return; }  /* the row-hand test (+0xb8): x19 = the item (1.1.3: r4 is gone by the call) */
    if (addr == 0x3ae9c0) {
        if (ctrlui_active() && g_mi_look != 0) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + (portraits_cast_rows(-1) ? PT_MG_ROW_HAND : MI_HAND)));
        return;
    }
    if (addr == 0x3ade50 && ctrlui_eq_swap()) {  /* #16 B5: JobsMenuEquipList::TouchUp's hand index (w20 = local x / 294): the half of the header
        * the tap is in (its own width), left = L-Hand (1), right = R-Hand (0) */
        uint64_t l = cui_hook_reg(c, 19);
        float x = cui_rdf(l + O(CUI_EQLIST_TX)), H = (float)ws_band_w(cui_ws_dx()) * 0.5f;
        if (x >= 0.0f && x < 2.0f * H) cui_hook_set_reg(c, 20, x < H ? 1u : 0u);
        return;
    }
    if (addr == 0x387450 && g_banner_gfx) {  /* #16 B6: the banner's DrawIcon (float x): icon + 2 + drawn name centred on 320 */
#ifdef FFD_V113
        int iw = (int)cui_rd32(cui_hook_sp(c) + 0x34);
#else
        int iw = (int)cui_rd32(cui_hook_sp(c) + 4);
#endif
        int sw = g_cur_banner_sw;
        float ink = (g_banner_sw == sw && g_banner_ink > 0.0f) ? g_banner_ink : (float)sw;
        /* the item icons start ~2 units into their box (transparent edge, measured on the Potion icon): centre from the drawn edge */
        float x = 320.0f - ((float)iw - 2.0f + 2.0f + ink) * 0.5f - 2.0f;
        cui_hook_set_argf(c, 0, x);
        g_banner_tx = x + (float)iw + 2.0f + ink * 0.5f; g_banner_icon = 1;
        return;
    }
    if (addr == 0x38749c && g_banner_gfx) {  /* #16 B6: the banner's name: left anchor at the wanted centre, the renderer centres its glyphs there */
        uint64_t anc = cui_hook_arg(c, 5);
        cui_hook_set_arg(c, 3, (uint64_t)(uint32_t)(int)lroundf(g_banner_icon ? g_banner_tx : 320.0f));
        cui_hook_set_arg(c, 5, (anc & ~(uint64_t)7) | 1);
        padui_centre_text(1); g_banner_ct = 1;
        return;
    }
    if (addr == 0x3874a0) {  /* after TopMessageDraw's DrawString (both the icon and the plain path): pop the banner translate */
        if (g_banner_ct) { float w = padui_centre_text(0); if (w > 0.0f) { g_banner_ink = w; g_banner_sw = g_cur_banner_sw; } g_banner_ct = 0; }
        g_banner_icon = 0;
        if (g_banner_gfx) { cui_gfx_matrix(c, g_banner_gfx, 2, 0); g_banner_gfx = 0; }
        return;
    }
    /* owner 12-14 ("push the characters further back", FF6PR): the party stands k units further right in the controller look (B61: x is a code
     * literal, home 400 / 412 + slot * 12, stepped forward 376 / 400 + slot * 12; sprites, numbers, effects, hit rects follow the stored x).
     * k is latched when a home x is written (battle start, row change, a guest), so a look flip mid-battle never splits home and step.
     * Home: SetPlayerBasePos 0x39b700 (w8; 1.1.3 0x91b3c r0), AppearBtlCharacter 0x399f8c (w10). Step: the 376 / 400 literals below. */
    if (addr == 0x39b700 || addr == 0x399f8c) {
#ifdef FFD_V113  /* str r0, [r1, r2]: the home field's address */
        party_note(cui_hook_reg(c, 1) + cui_hook_reg(c, 2) - O(CUI_WHO_HOME));
#else  /* 0x39b700 str w8, [x1, #0x63c]; 0x399f8c str w10, [x9, #0x7e4] (the same field, 0x1a8 past x9) */
        party_note(addr == 0x39b700 ? cui_hook_reg(c, 1) : cui_hook_reg(c, 9) + 0x7e4 - 0x63c);
#endif
        g_party_k = ctrlui_active() ? party_k() : 0;
        if (g_party_k) { int r = addr == 0x39b700 ? 8 : 10; cui_hook_set_reg(c, r, (uint32_t)((int32_t)cui_hook_reg(c, r) + g_party_k)); }
        return;
    }
    /* the step literal: after its add where nothing else joins (0x39a138 w9, 0x391e08 / 0x3a7b10 / 0x390b64 w8, 0x3a7904 w9); where a join brings
     * the stored (already shifted) home, on the add itself: `add wN, wN, #376 / #400` (0x3a3c24 / 0x3a3c2c, 0x3a591c / 0x3a5924, 0x3a60a0 /
     * 0x3a60a8: w9; 0x3a5448: w8) or the add's source (0x3a4fcc `add w9, w10, #376`: w10, not read after). 1.1.3: 0x3a3c30 (MoveActionPos, r0) */
    if (addr == 0x39a138 || addr == 0x391e08 || addr == 0x3a7904 || addr == 0x3a7b10 || addr == 0x390b64 || addr == 0x3a3c24 || addr == 0x3a3c2c ||
        addr == 0x3a591c || addr == 0x3a5924 || addr == 0x3a60a0 || addr == 0x3a60a8 || addr == 0x3a5448 || addr == 0x3a4fcc || addr == 0x3a3c30) {
        if (g_party_k) {
            int r = (addr == 0x391e08 || addr == 0x3a5448 || addr == 0x3a7b10 || addr == 0x390b64) ? 8 : addr == 0x3a4fcc ? 10 : 9;
            cui_hook_set_reg(c, r, (uint32_t)((int32_t)cui_hook_reg(c, r) + g_party_k));
        }
        return;
    }
    if (addr == 0x385584) {
        equip_info_back();
        if (g_info_pushed) { g_info_pushed = 0; g_band_nobleed = 0; cui_gfx_matrix(c, g_info_gfx, 2, 0); }
        return;
    }
    if (addr == 0x3e9d60) {  /* #11 P3: DrawBorderWindow's mode test (w7: 0 frame only, 1 / 2 / other = gradient or pulsing highlight fill): hand only */
        if (ctrlui_active()) cui_hook_set_reg(c, 7, 0);
        return;
    }
    if (ctrlui_w_pre(c, addr)) return;  /* W #11 part 2 (ctrlui_w.c) */
    if (addr == 0x394034) g_cmd_stale = 0;  /* the game built the command list: in the current look */
    if (addr == 0x3971e8) { g_tgt_stale = 0; g_tgt_list = cui_hook_reg(c, 21); }
    if (!ctrlui_active() && (addr == 0x418c38 || addr == 0x418c74 || addr == 0x418ca8 || addr == 0x3f84e0 || addr == 0x3f876c ||
                             addr == 0x3f8538 || addr == 0x3f8584 || addr == 0x3f8824 || addr == 0x3880c4 || addr == 0x387f48 || addr == 0x387ffc || addr == 0x38869c ||
                             addr == 0x388700 || addr == 0x388724 || addr == 0x38778c || addr == 0x3877dc || addr == 0x387898 || addr == 0x394034 || addr == 0x3940c4 || addr == 0x3971e8 ||
                             addr == 0x3f4980 || addr == 0x37f984 || addr == 0x38555c ||
                             addr == 0x388368 || addr == 0x3884e4 || addr == 0x388520 || addr == 0x3885bc || addr == 0x388614 ||
                             addr == 0x388048 || addr == 0x387b30))
        return;  /* step 6d hooks: controller presentation only */
    switch (addr) {
    case 0x3f4f8c:  /* JobsMenuListControl::Draw after the rows: the docked list's frame is done, bleed rule back on */
        if (is_docked(cui_hook_reg(c, 20)) || g_bl_nobleed) { g_band_nobleed = 0; g_bl_nobleed = 0; }
        /* step 3, at the `if (+0xb1)` test (x20 = list, w8 = +0xb1): the list holding padui's focus draws the game hand at the focused cell
         * (x24 = row, [sp+0x40] = column are what the loop left for the +0xf8 cell; written here for lists with no selection). Every look
         * since BACKLOG #15 (padui_list_hand decides: the pad in use) */
        { int col, row;
          if (padui_list_hand(cui_hook_reg(c, 20), &col, &row)) {
              cui_hook_set_reg(c, 8, 1);
              cui_hook_set_reg(c, 24, (uint32_t)row);
              uint32_t cc = (uint32_t)col;
              cui_wr32(cui_hook_sp(c) + 0x40, (int32_t)cc);
          } }
        break;
    case 0x3d8c70:  /* GameClass::MainDraw after DialogDraw, before the wipe: step 3, the hand at the focused item of touch-only screens (every look
                     * since BACKLOG #15: padui_hand_draw decides) */
        padui_hand_draw(c);
        break;
    case 0x388648: case 0x387bbc:  /* DrawPlayerParamWindow's / ...TargetMode's epilogue (the ret): pops the translate pushed at its entry (also if the controller UI flipped meanwhile) */
        if (g_band_pushed) { g_band_pushed = 0; g_band_nobleed = 0; cui_gfx_matrix(c, g_band_gfx, 2, 0); }
        break;
    case 0x385278:  /* BattleDraw: `bl DrawBtlBg` (x1 = gfx): the background through a translate up by band_up() (owner 12-08) */
        battle_flip_rebuild(c);
        party_flip();
        g_bg_gfx = 0;
        g_field_shift = 0;
        if (ctrlui_active() && bar_up()) {
            g_field_shift = bar_up();
            g_bg_gfx = cui_hook_arg(c, 1); cui_gfx_matrix(c, g_bg_gfx, 0, 0); cui_gfx_translate(c, g_bg_gfx, 0, (float)-g_field_shift);
        }
        break;
    case 0x38527c:  /* after DrawBtlBg returns: pop (ungated, so push / pop stay balanced if `auto` flips meanwhile) */
        if (g_bg_gfx) { cui_gfx_matrix(c, g_bg_gfx, 2, 0); g_bg_gfx = 0; }
        break;
    case 0x3886a0:  /* after the enemy window's DrawWindow: bleed rule back on (the party function keeps it off until its epilogue: the row frames' own DrawWindow would bleed at wide aspects) */
        g_band_nobleed = 0;
        break;
    case 0x3880c4:  /* step 6j: DrawPlayerParamWindow member rows (x 170, w 466 -> right edge 636) end at the 640 box; the window itself bleeds to the wide edge, and
                     * with the drawer hidden the strip right of the rows was an empty block. Rows follow the bleed (battle only, ctrlui_active, wide only) */
        { int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);  /* fix 5 step 1: the rows span the party window (x 170 = window + 2, w = window - 6) only */
          cui_hook_set_arg(c, 4, (uint32_t)(pw - 6));
          cui_hook_set_arg(c, 2, (uint32_t)-2000); }  /* #11 P3 / P5: no row frames or highlight slab; the acting member's name stays yellow */
        return;
    case 0x40a0bc:  /* step 4a: DrawMainMenu's per-entry DrawBorderWindow (normal loop / mode 7 loop): w2 = x off screen, the rows sit in one window.
                     * Follows the layout (rt_cmd_layout), which outlives ctrlui_active() by a few frames after a tap, not ctrlui_active() itself */
    case 0x40a428:
        if (rt_cmd_layout()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        return;
    case 0x40a6c8:  /* the main-menu hand: x (w1 = record x - 8) 22 more to the left so it sits before the label, not on it */
#ifdef FFD_V113
#define MM_HAND 28  /* 1.1.3's hand x comes 2 further right (measured 12-14) */
#else
#define MM_HAND 26
#endif
        if (rt_cmd_layout()) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) - MM_HAND));  /* #16 hand rule: was 22 */
        /* our own row (cmdlay.h): the hand stands there. 1.2.0 makes the height after this place, from the record's y in w21 */
#ifdef FFD_V113
        if (rt_cmd_layout()) cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + cmdlay_own_hand()));
#else
        if (rt_cmd_layout()) c->x[21] = (uint32_t)((int32_t)c->x[21] + cmdlay_own_hand());
#endif
        /* issue #20: the still hand of the pick / Row fully opaque (the body's own alpha there: 0xc0) */
#ifdef FFD_V113
        if (rt_cmd_layout()) cui_hook_set_arg(c, 4, 0xff);
#else
        if (rt_cmd_layout()) cui_wr32(c->x[29] - 0xc, 0xff);
#endif
        return;
    /* step 6c (LAYOUT / STATE, not gated by ctrlui_active: g_sv_on is the latch chosen at the first AddWidget): the compact save list, 6 rows of SAVE_P. AddWidget(w0 menu, w1 id, w2 x, w3 y, w4 w, w5 h, w6 type): row k was at y0 + 88k */
    case 0x3ecd50: g_sv_on = ctrlui_active(); if (g_sv_on) cui_hook_set_arg(c, 5, SAVE_P); break;
    case 0x3ecdb8: if (!g_sv_on) break; cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) - SAVE_P)); cui_hook_set_arg(c, 5, SAVE_P); break;
    case 0x3ece20: if (!g_sv_on) break; cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) - 2 * SAVE_P)); cui_hook_set_arg(c, 5, SAVE_P); break;
    case 0x3ece88:
        if (!g_sv_on) break;
        cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) - 3 * SAVE_P));
        cui_hook_set_arg(c, 5, SAVE_P);
        g_sv_menu = cui_hook_arg(c, 0); g_sv_x = (int32_t)cui_hook_arg(c, 2); g_sv_y = (int32_t)cui_hook_arg(c, 3);  /* rows 5 and 6 follow the call */
        g_sv_pend = 1;
        break;
    case 0x3ece8c:  /* after the 4th AddWidget: rows 5 and 6 (ids 0x4e24 / 0x4e25) */
        if (g_sv_pend) {
            uint64_t sv[32];
            cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
            g_sv_pend = 0;
            for (int k = 4; k < 6; k++) {
                cui_hook_set_arg(c, 0, g_sv_menu); cui_hook_set_arg(c, 1, (uint32_t)(0x4e20 + k)); cui_hook_set_arg(c, 2, (uint32_t)g_sv_x); cui_hook_set_arg(c, 3, (uint32_t)(g_sv_y + (k - 3) * SAVE_P));
                cui_hook_set_arg(c, 4, 0x250); cui_hook_set_arg(c, 5, SAVE_P); cui_hook_set_arg(c, 6, 8);
                cui_hook_set_lr(c, cui_site(CUI_SITE_SAVE_ROW));
                cui_hook_invoke(c, CUI_HF_ADD_WIDGET);
            }
            cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        }
        break;
    case 0x3ecec0: if (g_sv_on) cui_hook_set_arg(c, 2, SAVE_P); break;  /* SetScroll pitch */
    case 0x3eebb0: if (g_sv_on) cui_hook_set_reg(c, 10, SAVE_P); break;  /* DrawSaveSlot: row y = slot * pitch - scroll */
    case 0x3eec5c: if (g_sv_on) cui_hook_set_arg(c, 4, SAVE_P); break;  /* DrawSaveSlot: DrawEdge height */
    case 0x3eec60: if (g_sv_on) cui_hook_set_arg(c, 2, (uint32_t)-2000); break;  /* B69 (12-14): ... and the slot's DrawEdge frame itself goes (y w2; classic: hand only) */
    }
    if (addr == 0x406000 && cmdlay_own_zone((int)cui_rd32(cui_hook_reg(c, 26)))) {  /* the touch look's "Bestiary" button (cmdlay.c): drawString(gfx, mtx, str, ..) of a button's label */
        const uint64_t own = menu_label_str(CMDLAY_OWN, 0);
        if (own) cui_hook_set_arg(c, 2, own);
    }
    if (!ctrlui_active()) return;
    switch (addr) {
    /* fix 5 step 1: the battle band. DrawPlayerParamWindow 0x387f48 (party window (168,275,472,109) + rows + columns, all literals relative to 168): the whole
     * function is drawn through one translate to the slot's left, the window itself resized to the slot (bleed off); DrawEnemyParamWindow 0x388654 (window
     * (0,275,168,109), name x 6, count x 162 right-aligned) is placed in slot 1, the count right after the name */
    /* finding 15 (owner 12-14, B72 look): BattleScaduleWinDraw 0x3888a8 (the results after a win; B): the two windows (x 0 or 268, y 40 372x72 and
     * y 128 372x132, 5 rows fixed) as one group at the band's left margin (owner: clear of the party sprites), each sized to its rows (16 above the first / below the last
     * text centre), 8 apart; "NEXT" (sys 480, right-anchored at 148 over nothing) right before "EXP" (478, at 248, over the to-next numbers),
     * so the pair reads "NEXT EXP" over its column. Row count = the last row drawn the frame before (empty slots still advance). */
    /* finding 12 (owner 12-14, the chapter prompt between scenarios, FieldClass::DrawConnectCertify 0x3b5dd4): the choice list (x 475, y 192,
     * 143 x 100, rows 48 apart: the two labels sat far apart, the window taller than its content) gets the classic pitch 32, its window sized
     * to the rows with equal margins (n * 32 + 4) and its foot kept 4 above the message window (292); the message (DrawStringR(gfx, str,
     * 111, 304, anchor 9 top-left, wrap 418) in the window (69, 292, 502, 92)) is centred in its window both ways (padui_centre_text: drawn at
     * the centre x, the renderer centres its glyphs). */
    case 0x3b5e38: {  /* MenuWidget::Draw(widget x0, gfx): the choice list */
        if (!padui_rowless_list() || padui_worldmap_on()) break;
        for (uint64_t node = cui_rd_ptr(cui_hook_arg(c, 0) + O(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
            uint64_t l = cui_rd_ptr(node + O(CUI_NODE_ITEM));
            int n = l ? (int)cui_rd32(l + O(CUI_ITEM_C0)) : 0;
            if (!l || n < 1 || n > 6 || cui_rdf(l + O(CUI_ITEM_D4)) < 30.0f) continue;
            float h = (float)(n * 32 + 4);
            cui_wrf(l + O(CUI_ITEM_D4), 32.0f); cui_wrf(l + O(CUI_ITEM_DC), 16.0f);
            cui_wrf(l + O(CUI_ITEM_2C), 292.0f - 4.0f - h); cui_wrf(l + O(CUI_ITEM_34), h);
            /* 12b (owner): its right edge = the message window's (69 + 502). #16 hand rule: the rows CC_IN left of the window, which
             * 0x3f4980 draws (the list's own frame off) at local CC_IN */
            cui_wrf(l + O(CUI_ITEM_28), 571.0f - cui_rdf(l + O(CUI_ITEM_30)) - CC_IN);
            cui_wr32(l + O(CUI_ITEM_AC), 0);
            g_cc_list = l;
        }
        break; }
    case 0x3b5ebc:  /* the message: centred in (69, 292, 502, 92) */
        if (!padui_rowless_list()) break;
        cui_hook_set_arg(c, 2, 320); cui_hook_set_arg(c, 3, 338);
        cui_hook_set_arg(c, 4, (cui_hook_arg(c, 4) & ~(uint64_t)0xff) | 0x11);  /* left + vertical centre; the renderer centres the glyphs on x */
        padui_centre_text(1);
        g_cc_centre = 1;
        break;
    case 0x3b5ec0: if (g_cc_centre) { g_cc_centre = 0; padui_centre_text(0); } break;
    case 0x388930: {  /* top DrawWindow: x21 = x, x19 = this */
        int k = (int32_t)cui_rd32(cui_hook_reg(c, 19) + O(CUI_BATTLE_7E0C)) > 0 ? 3 : 2;
        g_res.h1 = 20 * (k - 1) + 32; g_res.frame = g_hook_frame;
        cui_hook_set_reg(c, 21, RES_X); cui_hook_set_arg(c, 2, RES_X); cui_hook_set_arg(c, 5, (uint32_t)g_res.h1);
        g_band_nobleed = 1;  /* at the band's margin the window is past the 16:9 box: no edge bleed (cleared at the next site) */
        break; }
    case 0x388958: cui_hook_set_reg(c, 22, 56); g_band_nobleed = 0; break;  /* the first row's y (56 with AP, 66 without in the 72-high window) */
    case 0x388ac8: {  /* bottom DrawWindow: x22 = x */
        int n = g_res.rows > 0 ? g_res.rows : res_slots();
        g_res.ox = (int32_t)cui_hook_arg(c, 2);  /* (M 12-21: 268 after a back attack) */
        g_res.y2 = 40 + g_res.h1 + 8;
        cui_hook_set_reg(c, 22, RES_X); cui_hook_set_arg(c, 2, RES_X); cui_hook_set_arg(c, 3, (uint32_t)g_res.y2); cui_hook_set_arg(c, 5, (uint32_t)(20 * n + 32));
        g_band_nobleed = 1;
        g_res.last = -1;
        break; }
    case 0x388af4: {  /* "NEXT" (x w2 = x + 148, right-anchored) right before "EXP" */
        uint64_t gc = field_class() - O(CUI_GAME_FIELD), tab = cui_rd_ptr(gc + O(CUI_GAME_4DE00)), exp = tab ? cui_rd_ptr(tab + cui_ptr_size * 478ull) : 0;
        int we = exp ? cui_str_width(c, exp) : 0;
        if (we > 0) cui_hook_set_arg(c, 2, (uint32_t)((int)RES_X + 248 - we - 8));
        cui_hook_set_arg(c, 3, (uint32_t)(g_res.y2 + 16));
        g_band_nobleed = 0;
        break; }
    case 0x388b24: case 0x388b54:  /* "EXP", "AP" */
        cui_hook_set_arg(c, 3, (uint32_t)(g_res.y2 + 16));
#ifdef FFD_V113
        /* M 12-21: 1.1.3 takes these columns' x from the game's window x (268 after a back attack), not the register set at 0x388ac8 (1.2.0):
         * moved by the same amount as the window */
        cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) - g_res.ox + (int)RES_X));
#endif
        break;
    case 0x388b8c: cui_hook_set_reg(c, 19, (uint32_t)(g_res.y2 + 36)); break;  /* the rows' y (160) */
    case 0x388988: case 0x3889f0: case 0x388a60:
        if ((cui_hook_arg(c, 4) & 0xff) != 0x11) break;
        cui_hook_set_arg(c, 2, (uint32_t)((int)RES_X + 16));
        if ((int32_t)cui_hook_arg(c, 3) == 66) cui_hook_set_arg(c, 3, 56);  /* 1.1.3: the Gil label's y is taken before 0x8280c (no-AP 66 -> 56) */
        break;  /* Gil / EXP / AP labels (anchor 0x11; 1.1.3 maps all its top strings here): the game's x | 16 is
                              * not x + 16 for a negative x (the band's margin in widescreen) */
    case 0x388bfc: {  /* a row's name: the last row drawn (and its x, as the labels); 1.1.3 maps all its row strings here: names = anchor 0x11 */
#ifdef FFD_V113
        if ((cui_hook_arg(c, 4) & 0xff) != 0x11) { cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) - g_res.ox + (int)RES_X)); break; }  /* the numbers (as "EXP" / "AP") */
#endif
        if ((cui_hook_arg(c, 4) & 0xff) != 0x11) break;
        cui_hook_set_arg(c, 2, (uint32_t)((int)RES_X + 16));
        int slot = ((int32_t)cui_hook_arg(c, 3) - (g_res.y2 + 36)) / 20;
        if (slot > g_res.last) g_res.last = slot;
        g_res.rows = g_res.last + 1;
        break; }
    case 0x387f48: {  /* entry: x1 = gfx */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        g_st_row = 0;
        g_st_m = 0;  /* target select leaves its last member here: an empty first place (the Row page allows one) showed that member's ailments for a frame */
        g_band_gfx = cui_hook_arg(c, 1); g_band_pushed = 1; g_band_nobleed = 1;
        cui_gfx_matrix(c, g_band_gfx, 0, 0);
        cui_gfx_translate(c, g_band_gfx, (float)party_shift(), (float)-BAND_UP);  /* #11 P5: contents right of the command window (was pl - 168) */
        break; }
    /* DrawPlayerParamWindowTargetMode 0x38778c replaces both windows in target select: window (0,275,640,109), rows x 2 w 634, contents from x 12:
     * the same slot 2 / translate / compact columns, so the band does not jump on Attack */
    case 0x38778c: {
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        g_band_gfx = cui_hook_arg(c, 1); g_band_pushed = 1; g_band_nobleed = 1;
        cui_gfx_matrix(c, g_band_gfx, 0, 0);
        cui_gfx_translate(c, g_band_gfx, (float)pl, (float)-BAND_UP);  /* FF6PR layout: the party window at pl, contents from x 12 */
        break; }
    case 0x3877dc: {
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        cui_hook_set_arg(c, 2, 0); cui_hook_set_arg(c, 4, (uint32_t)pw);  /* the window itself at pl */
        break; }
    case 0x387898: {
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        cui_hook_set_arg(c, 4, (uint32_t)(pw - 6));
        cui_hook_set_arg(c, 2, (uint32_t)-2000);  /* #11 P3 / P5: no row frames (classic: text rows in one window) */
        break; }
    case 0x387ffc: {  /* the party DrawWindow(x2 168, y, w4 472, h) */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        cui_hook_set_arg(c, 2, (uint32_t)(pl - party_shift())); cui_hook_set_arg(c, 4, (uint32_t)pw);  /* #11 P5: drawn at pl under the shifted translate */
        break; }
    case 0x38869c: {  /* the enemy DrawWindow(0, 275, 168, 109) */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        if (res_up()) { cui_hook_set_arg(c, 2, (uint32_t)-2000); break; }  /* finding 15: no enemies left, the empty window goes during the results */
        cui_hook_set_arg(c, 2, (uint32_t)el); cui_hook_set_arg(c, 3, (uint32_t)BAND_Y); cui_hook_set_arg(c, 4, (uint32_t)ew); g_band_nobleed = 1;
        break; }
    case 0x388700: {  /* the enemy name DrawString(gc, str x1, x w2 = 6, y, anchor): at the window's left padding */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        g_band_name_w = cui_str_width(c, cui_hook_arg(c, 1));
        cui_hook_set_arg(c, 2, (uint32_t)(el + 6)); cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) - BAND_UP));
        break; }
    case 0x388724: {  /* the count DrawValueString(gc, value, x w2 = 162, y, anchor 12 = right): left-anchored right after the name */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
        cui_hook_set_arg(c, 2, (uint32_t)(el + ew - 8)); cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) - BAND_UP));  /* FF6PR: right-aligned (the game's anchor 12) */
        break; }
    /* fix 5 step 2: the command list (SetBtlPlayerCommand after the name pill's AddItem: x19 = BattleClass, x21 = the pill) and the target list
     * (InitTargetCursor after AddItem(list): x21 = list) dock into slot 3; the name pill becomes a small tab on top of the command window */
    case 0x394034: {
        int cl, cw;
        band_slot3(&cl, &cw);
        dock_list(cui_rd_ptr(cui_hook_reg(c, 19) + O(CUI_BATTLE_6E50)));
        cui_wrf(cui_hook_reg(c, 21) + O(CUI_ITEM_28), (float)(cl + (cw - 100) / 2)); cui_wrf(cui_hook_reg(c, 21) + O(CUI_ITEM_2C), (float)(BAND_YI - 3 - TAB_H));  /* tab centred on the command window, 3 units above it (24 high; owner 12-08) */
        cui_wrf(cui_hook_reg(c, 21) + O(CUI_ITEM_30), 100.0f); cui_wrf(cui_hook_reg(c, 21) + O(CUI_ITEM_34), (float)TAB_H);
        cui_wrf(cui_hook_reg(c, 21) + O(CUI_ITEM_28), -2000.0f);  /* #11 P4 (owner 12-13): no name capsule; the acting member's name is yellow in the party window, LB / RB switch */
        break; }
    case 0x3940c4: {  /* the tail AddItem of the member L / R arrows (x19 = BattleClass): they flank the tab; the left one is added already (final x), the right one gets + dx at AddItem */
        int cl, cw;
        band_slot3(&cl, &cw);
        uint64_t l = cui_rd_ptr(cui_hook_reg(c, 19) + O(CUI_BATTLE_6E58)), r = cui_rd_ptr(cui_hook_reg(c, 19) + O(CUI_BATTLE_6E60));
        if (l && r) {
            int tx = cl + (cw - 100) / 2;  /* the centred tab; arrows keep their offsets around it (-18 / +102: symmetric for 16-wide arrows) */
            cui_wrf(l + O(CUI_ITEM_28), (float)(tx - 18)); cui_wrf(l + O(CUI_ITEM_2C), (float)(BAND_YI - 11 - TAB_H / 2));
            cui_wrf(r + O(CUI_ITEM_28), (float)(tx + 102 - cui_ws_dx())); cui_wrf(r + O(CUI_ITEM_2C), (float)(BAND_Y - 11 - TAB_H / 2));  /* + dy at its AddItem, as x */
            cui_wrf(l + O(CUI_ITEM_28), -2000.0f); cui_wrf(r + O(CUI_ITEM_28), -2000.0f - (float)cui_ws_dx());  /* #11 P4: the capsule's swipe arrows go with it */
        }
        break; }
    /* fix 5 step 3: target select (DrawPlayerParamWindowTargetMode returned; x20 = BattleClass, x19 = gfx): the game draws no enemy window there, slot 1
     * would show bare grass: draw the normal one (the enemy names help while aiming) */
    case 0x38555c: {
        uint64_t sv[32], bcv = cui_hook_reg(c, 20), gfv = cui_hook_reg(c, 19);
        cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
        cui_hook_set_arg(c, 0, bcv); cui_hook_set_arg(c, 1, gfv); cui_hook_set_lr(c, cui_site(CUI_SITE_ENEMY_WIN));
        cui_hook_invoke(c, CUI_HF_DRAW_ENEMY_PARAM);
        cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        (void)target_info;  /* owner 12-14 (v0.1.5): no target info window (the party window already shows HP / MP); the command slot stays empty */
        break; }
    case 0x388368:  /* the gauge frame (x 422), once per row */
        g_st_row++;
        cui_hook_set_argf(c, 0, cui_hook_argf(c, 0) - (float)gauge_pad() + (float)GAUGE_DX);
        if (st_gauge_dy()) cui_hook_set_argf(c, 1, cui_hook_argf(c, 1) + (float)st_gauge_dy());
        break;
    case 0x3884e4: case 0x388520: case 0x3885bc: case 0x388614:  /* the gauge fills */
        cui_hook_set_arg(c, 1, cui_hook_arg(c, 1) - (uint32_t)gauge_pad() + (uint32_t)GAUGE_DX);
        if (st_gauge_dy()) cui_hook_set_arg(c, 2, cui_hook_arg(c, 2) + (uint32_t)st_gauge_dy());
        break;
    case 0x388048: st_icons(c, 180, 478); break;  /* `bl DrawPlayerMagicStatusIcon` of a party row; target select's */
    case 0x387b30: st_icons(c, 12, 278); break;
    case 0x38804c: {
        st_pop(c);
        const int wide = ail_row(c);
        g_st_m = 0;
        if (g_hp_wait) {  /* the row's "HP" (pr_col), white as the game set it for the "/" */
            g_hp_wait = 0;
            uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
            if (!wide && gc) { int o[PR_N]; pr_layout(o); uint64_t col[2] = {gc, 0xffffffffu}; cui_call_nested(c, CUI_FN_SET_COLOR, 2, col); pr_text(c, hpmp_word(0), 180 + o[PR_HPL], g_hp_y, 0); }
        }
        break; }  /* after it: the row's ailments (0.9.2); an empty slot comes here without the call before */
    case 0x387820: st_pop(c); break;  /* after the ailment word */
    case 0x387b34: st_ailments(c, 0); break;  /* after target select's: the ailment icons follow */
    case 0x38781c: st_ailments(c, 1); break;  /* `bl DrawPlayerErrorStatus2Msg` */
    /* the party row columns (normal window: member x20, name 180; target mode: member x27, name 12) */
    case 0x38827c: pr_col(c, 0, 180, 0); break;
    case 0x3882b4: pr_col(c, 1, 180, 0); break;
    case 0x3882e8: pr_col(c, 2, 180, 0); break;
#ifdef FFD_V113  /* B ffd0c92: party r4 = BTLACT (MP max +0x30); target [sp+0x5c] = BTLACT + 0xb0 */
    case 0x388330: pr_col(c, 3, 180, cui_hook_reg(c, 4) ? cui_hook_reg(c, 4) + 0x30 : 0); break;
#else  /* the member (x20 / x27): MP max +0x1dc */
    case 0x388330: pr_col(c, 3, 180, cui_hook_reg(c, 20) ? cui_hook_reg(c, 20) + 0x1dc : 0); break;
#endif
    case 0x387a64: pr_col(c, 0, 12, 0); break;
    case 0x387a9c: pr_col(c, 1, 12, 0); break;
    case 0x387ad0: pr_col(c, 2, 12, 0); break;
#ifdef FFD_V113
    case 0x387b18: { uint64_t p = (uint64_t)(uint32_t)cui_rd32(cui_hook_sp(c) + 0x5c); pr_col(c, 3, 12, p ? p - 0x80 : 0); break; }
#else
    case 0x387b18: pr_col(c, 3, 12, cui_hook_reg(c, 27) ? cui_hook_reg(c, 27) + 0x1dc : 0); break;
#endif
    case 0x3971e8:  /* InitTargetCursor after AddItem(list) ([sp+0x20] = the menu) */
        dock_target(cui_hook_reg(c, 21));
        /* #11 P4: no name capsule in target select either (target_tab kept for a revert) */
        break;
    case 0x4081c4: case 0x4082a8:  /* DrawShopBg `cbz w28` (w28 = this tab is inactive): its dark alpha-0x80 slab sat against the window edge once the tab frames
                                    * were gone (6a); the greyed label alone marks the inactive tab. w28 is not read again (reset / restored after) */
        cui_hook_set_reg(c, 28, 0);
        break;
    case 0x3f4980:  /* JobsMenuListControl::Draw entry: the docked list's DrawWindow must not bleed to the wide edge */
        { /* #11 P2 (battle): the skill / item list (StartBattleMenuSkill, rect (0, 56, 592, 216), pitch 212 / (g+5) = 42) gets half the pitch:
           * twice the rows in the same window. Draw, scissor, scrolling and CalcTouchIndex read +0xd4 / +0xdc (B58), so touch follows */
          uint64_t l = cui_hook_arg(c, 0), f = field_class();
          if (l && f && !is_docked(l) && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4) {
              float p = cui_rdf(l + O(CUI_ITEM_D4));
              int st = (int)cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E18));
              /* owner finding 7 (v0.1.5): only the skill (2) and item (3) lists go into the band; the equipment change (5, Item > Equipment)
               * keeps the game's own screen (its rows sat under its window) */
              if (st >= 2 && st <= 5) { if (bl_find(l) >= 0 || (p >= 40.0f && p <= 44.0f)) bl_to_band(l); }
              else if (bl_find(l) >= 0) bl_restore(l);
          }
        }
        if (g_cc_list && cui_hook_arg(c, 0) == g_cc_list && padui_rowless_list() && !padui_worldmap_on()) {  /* #16: the chapter prompt's window */
            uint64_t l = g_cc_list, sv[32];
            int w = (int)cui_rdf(l + O(CUI_ITEM_30)), h = (int)cui_rdf(l + O(CUI_ITEM_34));
            cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
            cui_hook_set_arg(c, 0, sv[1]); cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_DRAW));
            cui_hook_invoke(c, CUI_HF_RESET_SCISSOR);
            cui_hook_set_arg(c, 0, cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))));
            cui_hook_set_arg(c, 2, (uint32_t)(int)lroundf(CC_IN)); cui_hook_set_arg(c, 3, 0); cui_hook_set_arg(c, 4, (uint32_t)w); cui_hook_set_arg(c, 5, (uint32_t)h); cui_hook_set_arg(c, 6, 0xa0);
            cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_DRAW));
            cui_hook_invoke(c, CUI_HF_DRAW_WINDOW);
            cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        }
        if (is_docked(cui_hook_arg(c, 0))) {
            int cw = (int)cui_rdf(cui_hook_arg(c, 0) + O(CUI_ITEM_30));  /* the docked list's own width */
            uint64_t f = field_class(), sv[32];
            if (!f) break;
            cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
            g_band_nobleed = 1;
            cui_hook_set_arg(c, 0, sv[1]); cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_DRAW));  /* the widget's scissor (the item rect) would cut the 109 high window */
            cui_hook_invoke(c, CUI_HF_RESET_SCISSOR);
            cui_hook_set_arg(c, 0, cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)))); cui_hook_set_arg(c, 2, DOCK_IN); cui_hook_set_arg(c, 3, 0); cui_hook_set_arg(c, 4, (uint32_t)cw); cui_hook_set_arg(c, 5, 109); cui_hook_set_arg(c, 6, 0xa0);
            cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_DRAW));
            cui_hook_invoke(c, CUI_HF_DRAW_WINDOW);
            cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
        }
        break;
    case 0x37f984: {  /* SetTouchRect(x v0, y v1, w v2, h v3): the battle field rect stops at slot 3, the bottom-right rect under the old pane goes away */
        uint64_t f = field_class();
        if (!f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) break;
        float x = cui_hook_argf(c, 0), y = cui_hook_argf(c, 1), w = cui_hook_argf(c, 2), h = cui_hook_argf(c, 3);
        int cl, cw;
        band_slot3(&cl, &cw);
        /* order B: the widescreen edit ran first (y / h may already reach the top / bottom margins, the back rect is dy lower) */
        if (x <= 0 && ((y <= 0 && h >= 384) || (y == 38 && h >= 346)) && x + w > 600 && x + w < 700) cui_hook_set_argf(c, 2, (float)cl - x);
        else if (y >= 274 && w == 142 && h == 110 && x >= 498) cui_hook_set_argf(c, 0, -3000.0f);
        break; }
    case 0x3c5854:  /* MoveMessageSelect, right after its MenuWidget::Update: x20 = the list widget (FieldClass+0xfc00); step 2d: B = the last row */
        padui_select_apply(cui_hook_reg(c, 20));
        break;
    /* step 4b: frameless list rows. The per-row DrawBorderWindow call (w2 = x) of each page's draw loop is moved off screen; text, icons and
     * counts are separate calls. Item 0x40c51c (list rows, record 0x8e), Ability 0x40bb5c, Magic 0x40d208 / 0x40d7f0, Equip 0x40dda0 (slot rows) /
     * 0x40e6ac (list rows), Help DrawHelpColumn 0x405c4c. */
    case 0x40c51c: case 0x40bb5c: case 0x40d208: case 0x40d7f0: case 0x40dda0: case 0x40e6ac: case 0x405c4c:
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x405cb0:  /* step 5b, DrawHelpColumn: DrawLayoutData(0x17c) = the game's row highlight / hand at row +0x890; not drawn while the host Controls pill has focus or its page is open */
        if (padui_help_host()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x4081c0: case 0x4082a4: {  /* gap step (owner 12-08 night): DrawShopBg's Buy (+117) / Sell (+348) labels, centred at the halves of the
                                        * tab strip, become one pair centred on the strip: 56 units from Buy's end to Sell's start (as the config
                                        * values); the tap zones 0x2710 / 0x2711 follow (padui shop_tab_row) */
        if (!ctrlui_active()) break;
        int wb = cui_str_width(c, cui_rd_ptr(cui_hook_reg(c, 8) + O(CUI_SHOPBG_640))), ws = cui_str_width(c, cui_rd_ptr(cui_hook_reg(c, 8) + O(CUI_SHOPBG_648)));
        if (wb <= 0 || ws <= 0) break;
        float base = (float)(int32_t)cui_hook_arg(c, 2) - (addr == 0x4081c0 ? 117.f : 348.f), mid = base + 232.5f, d = wb * 0.5f + 56.f + ws * 0.5f;
        float cb = mid - d * 0.5f - (ws - wb) * 0.25f, cs = cb + d;
        cui_hook_set_arg(c, 2, (uint32_t)(int32_t)lroundf(addr == 0x4081c0 ? cb : cs));
        padui_shop_tabs(cb - (base + 117.f), cs - (base + 348.f), wb, ws);
        g_shop_hand[0] = (int)lroundf(cb - wb * 0.5f) - 34; g_shop_hand[1] = (int)lroundf(cs - ws * 0.5f) - 34;
        int sell = addr != 0x4081c0, list = padui_shop_list();
        if (list && list != 1 + sell) {  /* a list has the hand: the other word is a little darker, not as grey as a Sell without anything to sell (last: the nested call resets 1.1.3's register map) */
            uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET))), col[2] = {gc, 0xb4b4b4ffu};
            if (gc) cui_call_nested(c, CUI_FN_SET_COLOR, 2, col);
        }
        break; }
    case 0x408164: case 0x408238: case 0x408874: case 0x409354:  /* step 6a: shop tab frames (DrawShopBg) / buy and sell row frames: DrawBorderWindow w2 = x */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x3ae07c:  /* JobsMenuEquipList::Draw: the slot row bar */
    case 0x3ae044:  /* finding 10 (v0.1.5): ... and its R-Hand / L-Hand label cell (a touch button panel): plain text tabs */
    case 0x4103e0: case 0x4105a8:  /* DrawAbilityWindow: the Ability page slot bars */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    /* step 4b: Item page mode pills: the frame of the mode pill (two DrawBorderWindow calls) and the mode hand are not drawn; the host tag shows the mode */
    case 0x3ae098: {  /* finding 10: JobsMenuEquipList::Draw's label SetColor(gfx, w2) per hand (w27 = i * 294, x20 = the list, +0xb0 = current hand):
                       * the other hand's tab dim, the current one as the game colours it (grey when it cannot equip) */
#ifdef FFD_V113
        static int n10, fr10 = -1;  /* 1.1.3 0x9f656: no register holds the hand index; the loop colours hand 0 then hand 1, once per draw */
        if (fr10 != g_hook_frame) { fr10 = g_hook_frame; n10 = 0; }
        int i = n10++ & 1;
#else
        int i = (int)(int32_t)cui_hook_reg(c, 27) / 294;
#endif
        uint64_t f10 = field_class(), el = f10 ? cui_rd_ptr(f10 - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_EQLIST)) : 0;
        if (el && i != (int)(cui_rd32(el + O(CUI_EQLIST_HAND)) ? 1 : 0)) cui_hook_set_arg(c, 2, 0x808080ffu);
        break; }
    case 0x40c268: case 0x40c2f8:
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40c1b4: case 0x40c1cc:  /* DrawLayoutData(0x93 / 0x95, dx w2, dy w3): the Use / Discard pill labels */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40c390:  /* DrawCursor(w1 = y, w2 = x) at record 0x93 + [+0x2bc] */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x3f4c08: case 0x3f4d6c:  /* step 6b: JobsMenuListControl::Draw per-row DrawBorderWindow (w2 = x, x20 = list): only the field YES_NO / DIVERGE list
                                    * (FieldClass+0xfc08) loses its row frames, so its text rows sit in the list's own window; other lists keep theirs */
        { uint64_t f = field_class(); if (f && cui_hook_reg(c, 20) && cui_hook_reg(c, 20) == cui_rd_ptr(f + O(CUI_FIELD_FC08))) cui_hook_set_arg(c, 2, (uint32_t)-2000);
          /* step 6e: in a battle (scene 4) every JobsMenuListControl row (command, skill, item, target lists) loses its frame / gradient */
          else if (padui_rowless_list()) {  /* B69: chapter prompt list, world-map viewer place list (+ its small scroll arrows) */
              cui_hook_set_arg(c, 2, (uint32_t)-2000);
              if (padui_worldmap_on()) {
                  uint64_t l = cui_hook_reg(c, 20);
                  cui_wr8(l + O(CUI_ITEM_B0), 1);
                  cui_wr32(l + O(CUI_ITEM_AC), 0);  /* no inner frame: the panel window is its window */
              }
          }
          else if (f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4) {
              int col, row;  /* the pad's focused cell (rows w22, columns x28 at the item cells' call 0x3f4d6c) gets the party window's selected-row bar */
              if (addr == 0x3f4d6c && padui_list_hand(cui_hook_reg(c, 20), &col, &row) && (int32_t)cui_hook_reg(c, 22) == row && (int32_t)cui_hook_reg(c, 28) == col && 0) list_sel_bar(c);  /* #11 P3: hand only, no bar */
              cui_hook_set_arg(c, 2, (uint32_t)-2000);
          } }
        break;
    /* step 4b: the config page rows keep the game's own row hand (the widget with +0xb4 set after a tap selects it; JobsMenuButton::Draw / the
     * row container / the 0x417278 widget end in DrawCursor, w1 = x): padui's hand is the only one, so these three are moved off screen on the config page */
    case 0x3ac854: case 0x3ae9f0: case 0x417278:
        { uint64_t f = field_class(), gc = f ? f - O(CUI_GAME_FIELD) : 0;
          if (gc && (cui_rd32(gc + O(CUI_GAME_MENU)) & 0xff) && cui_rd32(gc + O(CUI_GAME_MENU) + O(CUI_MENU_10)) == 8) cui_hook_set_arg(c, 1, (uint32_t)-2000); }
        break;
    /* step 6d: JobsMenuHolizontalBar::Draw (x20 = item, value +0xa8 of +0xa4, width / height floats at +0x30 / +0x34): the gradient bar becomes
     * ten lit / unlit segments, the thumb icon and its frame are moved off screen. Only the config sliders use this item class. */
    case 0x418c38: {  /* the gradient FillRect(gfx x0, 2, 2, fillW w3, h-4 w4, c w5 w6 w7, [sp]): segments drawn here, the game's own call moved off screen */
        int32_t max = cui_rd32(cui_hook_reg(c, 20) + O(CUI_ITEM_A4)), val = cui_rd32(cui_hook_reg(c, 20) + O(CUI_ITEM_A8)), W = (int32_t)(cui_rdf(cui_hook_reg(c, 20) + O(CUI_ITEM_30))) - 4;
        int k = max > 0 ? (int)((int64_t)val * 10 / max) : 0;
        if (k < 0) k = 0;
        if (k > 10) k = 10;
        uint64_t sv[8];
        cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
#ifdef FFD_V113  /* 1.1.3: h and the colours are outgoing stack words [sp..sp+0x10] (arg 4 = h = [sp], 5..7 = [sp+4..+0xc], the 4th colour [sp+0x10] is set by cui_hook_invoke); saved here, put back below */
        uint32_t sk[5];
        for (int i = 0; i < 5; i++) sk[i] = (uint32_t)cui_hook_arg(c, 4 + i);
#endif
        for (int i = 0; i < 10; i++) {
            int sx = 2 + i * W / 10, ex = i == 9 ? 2 + W : 2 + (i + 1) * W / 10 - 3;
            uint32_t l = 0x2c2c3cff, r = 0x2c2c3cff;
            if (i < k) {  /* the game's gradient (0x00c8c8ff -> white), sampled at this segment's edges */
                uint32_t a0 = 0x00c8c8ff, a1 = 0xffffffff;
                l = r = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    int c0 = (a0 >> sh) & 0xff, c1 = (a1 >> sh) & 0xff;
                    l |= (uint32_t)(c0 + (c1 - c0) * i / 10) << sh;
                    r |= (uint32_t)(c0 + (c1 - c0) * (i + 1) / 10) << sh;
                }
            }
            cui_hook_set_arg(c, 1, (uint32_t)sx); cui_hook_set_arg(c, 2, 2); cui_hook_set_arg(c, 3, (uint32_t)(ex - sx));
            cui_hook_set_arg(c, 5, l); cui_hook_set_arg(c, 6, r); cui_hook_set_arg(c, 7, l);
#ifndef FFD_V113
            { uint32_t rr = r; cui_wr32(cui_hook_sp(c), (int32_t)rr); }
#endif
            cui_hook_set_lr(c, cui_site(CUI_SITE_SLIDER_SEG));
            cui_hook_invoke(c, CUI_HF_FILL_RECT);
            cui_hook_set_arg(c, 0, sv[0]);
#ifndef FFD_V113
            cui_hook_set_arg(c, 4, sv[4]);
#endif
        }
        cui_regs_restore(c, sv, sizeof sv / sizeof sv[0]);
#ifdef FFD_V113
        for (int i = 0; i < 5; i++) cui_hook_set_arg(c, 4 + i, sk[i]);  /* the game's own call: its stack words back (it is drawn off screen by x = -2000 below) */
#else
        { uint32_t m1 = 0xffffffffu; cui_wr32(cui_hook_sp(c), (int32_t)m1); }
#endif
        cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break; }
    case 0x418c74:  /* the thumb icon: DrawIconEx s0 = x */
        cui_hook_set_argf(c, 0, -2000.0f);
        break;
    case 0x418ca8:  /* the thumb frame: DrawWindowFrame w3 = x */
        cui_hook_set_arg(c, 3, (uint32_t)-2000);
        break;
    /* step 6d: InitMenuItemCtrl case 2 (config), page 0 (MenuClass x26 +0x28 == 0): the Control row is the label 0x1a9 and the option group 0 (ids
     * 0x1b4..0x1b6, touch walk style, no meaning with a pad); skipped, and the minimap label 0x1aa / group 1 (0x1b7 / 0x1b8) move up by one row (65) */
    case 0x3f84e0:  /* the label loop's id increment (w21 = id just built): 0x1a8 -> 0x1a9 so the +1 lands on 0x1aa */
        if (cui_rd32(cui_hook_reg(c, 26) + O(CUI_MENU_28)) == 0 && (int32_t)cui_hook_reg(c, 21) == 0x1a8) cui_hook_set_reg(c, 21, 0x1a9);
        break;
    case 0x3f876c:  /* the option groups loop: start index w8 (page 0: 0) -> 1 */
        if (cui_rd32(cui_hook_reg(c, 26) + O(CUI_MENU_28)) == 0 && (int32_t)cui_hook_reg(c, 8) == 0) cui_hook_set_reg(c, 8, 1);
        break;
    case 0x3f8538:  /* label y (w6) */
    case 0x3f8584:  /* (B41) the label's text-less type-7 value frame (ctor 0x3f8598, y w6): it stayed in row 4 as an empty band */
        if (cui_rd32(cui_hook_reg(c, 26) + O(CUI_MENU_28)) == 0 && (int32_t)cui_hook_reg(c, 21) == 0x1aa) cui_hook_set_arg(c, 6, (uint32_t)((int32_t)cui_hook_arg(c, 6) - 65));
        break;
    case 0x3f8824:  /* option button y (w6); x26 is the group record cursor here, the ids 0x1b7 / 0x1b8 exist on page 0 only */
        if (((int32_t)cui_hook_reg(c, 21) == 0x1b7 || (int32_t)cui_hook_reg(c, 21) == 0x1b8)) cui_hook_set_arg(c, 6, (uint32_t)((int32_t)cui_hook_arg(c, 6) - 65));
        break;
    case 0x3dbe7c:  /* the cloud icon's DrawImage(572, 4, 64, 64): x (s0) off screen; after enhance.c's widescreen shift */
        cui_hook_set_argf(c, 0, -1000.0f);
        break;
    case 0x40a310:  /* step 6i: DrawStringMultiLine(gfx, sysmsg 35 "Tap a different location ...", x, y w3 ...): off screen */
        if (ctrlui_active()) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        break;
    case 0x401d8c:  /* step 6i: NameInputFunc state 0, after ldrb w8,[GetTouchInfo()+0x10]: one fake touch tick per entry opens the box */
        if (ctrlui_active() && padui_name_auto()) cui_hook_set_reg(c, 8, 1);
        break;
    case 0x3dbd20:  /* TitleSceneDraw's drawString(gc, message 38 "TOUCH TO START", x, y), blinking: in the controller look "PRESS (A) TO START"
                     * (title_prompt), the game's own call off screen (y = arg 3); the touch look keeps the original */
        if (!ctrlui_active()) break;
        title_prompt(c);
        cui_hook_set_arg(c, 3, (uint32_t)-2000);
        break;
    /* step 2b: DrawWidget's table loop; x26 = the entry {id, x, y, w, h, flags}. A hidden pill loses its frame, arrow icon and label
     * (all three draws moved off screen); the entry, its hit rect and everything else stay (padui_pill_hidden: table in padui.c). */
    case 0x402c58: case 0x3fd7e4: case 0x3fdd6c: case 0x400458: {  /* walk W14 (owner): B from Job / Ability / Magic / Equip / Status goes back
                                     * one step, to the member pick: MenuFunc turns +0x44 = 1 into +0x40 = 1 + ResetWidget (B42 Q-w1). Not from the pick itself (mode 0). */
        uint64_t m = cui_hook_reg(c, 19);
        int mode = (int)cui_rd32(m + O(CUI_MENU_10));
        if (ctrlui_active() && (mode == 1 || mode == 2 || mode == 4 || mode == 5 || mode == 6)) { uint32_t one = 1; cui_wr32(m + O(CUI_MENU_44), (int32_t)one); }
        break; }
    case 0x3ae8b4: {  /* walk W9: JobsMenuMemberInfoItem::Draw's row DrawBorderWindow (x w2, style w7): in the field target pick (widget MenuClass+0xc18)
                       * no row frame. Owner finding 17: the lit row's 1-px frame went too (it overlapped the row above); the hand is the only
                       * cursor, on every row in All mode. 1.1.3 (0x9fd46) drew a frame on every slot, the empty ones too */
        uint64_t f = field_class();
        (void)f;
        if (ctrlui_active()) cui_hook_set_arg(c, 2, (uint32_t)-2000);  /* owner finding 20 (12-14): every member list (main menu, Job, Row, ...) loses its band frames too */
        break; }
    case 0x409f54:  /* walk W11: DrawMainMenu, DrawLayoutData(gc, id w1, x w2, y w3): Row (mode 7) draws the empty window 0x2e where the touch
                     * Back pill was (its art is hidden since step 6j): off screen in controller mode */
        if (ctrlui_active() && (int32_t)cui_hook_arg(c, 1) == 0x2e) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40ecb4: case 0x40ef58:  /* walk W12: DrawStatus page 2 (equipment / commands) per-row table cells DrawBorderWindow(gfx, mtx, x w2, ...): frameless */
        if (ctrlui_active()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x407d88:  /* walk W18: DrawShop's tab hand DrawCursor(gc, x w1, ...) on the Buy / Sell header (dim, blinking): a second hand next to the
                     * list's; the lit tab text and the bar's LB Buy / RB Sell show the tab. Off screen in controller mode, but for the Buy / Sell choice */
        if (!ctrlui_active()) break;
        if (padui_shop_choice()) {  /* the Buy / Sell choice: this is the hand, as bright and lively as a list's */
            uint64_t g = field_class();
            int sell = g && cui_rd32(g - O(CUI_GAME_FIELD) + O(CUI_GAME_MENU) + O(CUI_MENU_20)) != 0;
            cui_hook_set_arg(c, 1, (uint32_t)g_shop_hand[sell]); cui_hook_set_arg(c, 4, 0xff); cui_hook_set_arg(c, 5, 1);
        } else cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break;
    case 0x40d36c: {  /* walk W8: DrawMagic's spell-grid hand DrawCursor(gfx, x w1, ...) at the selected spell (GameClass+0x17658), drawn in every
                       * state: while the type list has the focus (MenuClass+0x40 == 0) it was a second hand on the dimmed grid; off screen then */
        uint64_t f = field_class();
        if (ctrlui_active() && f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_MENU) + O(CUI_MENU_40)) == 0) cui_hook_set_arg(c, 1, (uint32_t)-2000);
        else if (ctrlui_active()) { cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + MG_DX_HAND)); cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + MG_DY)); }  /* finding 22a: with the grid rows */
        break; }
    /* owner finding 22b (12-14): the Magic page's type list: "[hand] White Magic". The names move into the slot of the game's "E" (list x + 0x1f, they were
     * at + 0x37). The "E" is gone since 0.9.3; what the hero can't use is grey (magicpage.c, before this) */
    case 0x40d8a4:  /* DrawString(gc, name, x w2, y w3) */
        if (ctrlui_active()) { cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) - E_SLOT)); cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) + MG_DY)); }
        break;
    case 0x40d9ac:  /* DrawMagic's type-list hand DrawCursor (x w1, y w2): inside the frame (owner, 22b follow-up), + the 22a top inset */
        if (ctrlui_active()) { cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) + E_HAND)); cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + MG_DY)); }
        break;
    case 0x3c54bc:  /* owner finding 24 (3): DrawMessageText's first-line y (w21 = window y + the top margin, before the centring offset): the field
                     * message's text box 6 higher, 16 below the frame top as the lists (LIST_TOP; its ink was 16 below, the lists' 9.5). Not centred */
        if (ctrlui_active()) cui_hook_set_reg(c, 21, (uint64_t)(uint32_t)((int32_t)cui_hook_reg(c, 21) - MSG_UP));
        break;
    case 0x3c4bf4: {  /* owner finding 24 (12-14): StartMessageSelect's Yes / No (DIVERGE, inn, Moogle) list widget x22 is built: pitch 48
                       * (+0xd4), text dy 24 (+0xdc, centred), h = 48 n + 4, y = 292 - h. Controller look: the classic pitch 32, the text centred in
                       * it, h = 32 n + 8 (4 above / below), the bottom kept on the message window (292); x / right edge stay (B75) */
        if (!ctrlui_active()) break;
        uint64_t l = cui_hook_reg(c, 22);  /* 1.1.3 (B79): 0xae398, the widget in r1 (k_pre maps it) */
        float oh = cui_rdf(l + O(CUI_ITEM_34));
        int n = ((int)(oh + 0.5f) - 4) / 48;
        if (n < 1 || n > 6) break;
        int h = 32 * n + 8;
        cui_wrf(l + O(CUI_ITEM_D4), 32.0f); cui_wrf(l + O(CUI_ITEM_D8), 32.0f); cui_wrf(l + O(CUI_ITEM_DC), 20.0f);  /* dy 20: the row centre 4 + 16 below the window top (measured) */
        cui_wrf(l + O(CUI_ITEM_2C), cui_rdf(l + O(CUI_ITEM_2C)) + oh - (float)h); cui_wrf(l + O(CUI_ITEM_34), (float)h);
        break; }
    case 0x40c4c4: case 0x40e3bc: case 0x40b9bc: case 0x4087cc: case 0x409270:
        /* finding 22a (B78): the menu lists take their first row's y once from a layout record (GetLayoutDataParam(rec, 3) in w0, right after the
         * call): Item 0x8e (per row), Equipment candidates 0xa3, Ability right list 0x87, shop buy 0x153 / sell 0x157. + IL_DY moves rows, row
         * boxes, icons, counts and the hand (not the frame): the first row's text 12 -> 16 below the frame (LIST_TOP). 1.1.3: r0 for Item, the
         * stack copy (set_windowListData's buf[1]) for the others */
        if (ctrlui_active()) cui_hook_set_reg(c, 0, (uint64_t)(uint32_t)((int32_t)cui_hook_reg(c, 0) + IL_DY));
        break;
    case 0x40d2b0:  /* finding 22a: DrawMagic's spell-grid circles DrawIcon (y s1) */
        if (ctrlui_active()) { cui_hook_set_argf(c, 0, cui_hook_argf(c, 0) + MG_DX); cui_hook_set_argf(c, 1, cui_hook_argf(c, 1) + MG_DY); }
        break;
    case 0x40d334:  /* ... and the spell names DrawString(str, x w2, y w3) */
        if (ctrlui_active()) { cui_hook_set_arg(c, 2, (uint32_t)((int32_t)cui_hook_arg(c, 2) + MG_DX)); cui_hook_set_arg(c, 3, (uint32_t)((int32_t)cui_hook_arg(c, 3) + MG_DY)); }
        break;
    case 0x385678:  /* B75 (12-14): BattleResultDraw's spoils list DrawWindow(gfx, 48 w2, 53, 544 w4, 200): the full width under its header
                     * (DrawWindow 0, 0, 640 x 32 at 0x385618), the contents stay */
        if (ctrlui_active() && sp_on()) {  /* finding 23 : the list sized to its rows under the header block */
            int n = g_sp_n;
            cui_hook_set_arg(c, 2, SP_X); cui_hook_set_arg(c, 3, SP_Y + 32); cui_hook_set_arg(c, 4, SP_W);
            g_band_nobleed = 1;  /* at x 0 the edge rule would stretch it to the screen edge (cleared at the first row) */
            cui_hook_set_arg(c, 5, (uint32_t)((n > SP_MAX ? SP_MAX : n) * SP_P + 20));  /* 16 above the first row, 16 below the last (text ~20) */
        } else if (ctrlui_active()) { cui_hook_set_arg(c, 2, 0); cui_hook_set_arg(c, 4, 640); }
        break;
    case 0x3848b0: {  /* finding 23 (B80): IsBtlWait's A test (x19 = BattleClass; 1.2.0 w0 bit 0 = pressed, w8 = the ticks; 1.1.3 r0 == 0 = pressed,
                       * r1 = ticks): on the spoils page (results phase 3, state 2) with a second page to show, the first A turns the page (w8 = 8 keeps
                       * waiting), the next closes as before */
        uint64_t bc = cui_hook_reg(c, 19);
        if (!bc) break;
        if (cui_rd32(bc + O(CUI_BATTLE_6DFC)) != 3 || cui_rd32(bc + O(CUI_BATTLE_6DF4)) != 2) { g_sp_page = 0; break; }
#ifdef FFD_V113
        int pressed = (uint32_t)cui_hook_reg(c, 0) == 0;
#else
        int pressed = (int)(cui_hook_reg(c, 0) & 1);
#endif
        if (ctrlui_active() && pressed && (int32_t)cui_hook_reg(c, 8) < 1 && g_sp_page == 0 && g_sp_n > 2 * SP_MAX) { g_sp_page = 1; cui_hook_set_reg(c, 8, 8); }
        break; }
    case 0x385618:  /* finding 23 : the "Received an item." header DrawWindow(gfx, 0 w2, 0 w3, 640 w4, 32 w5): the block's top at the results' y */
        if (ctrlui_active() && sp_on()) { g_sp_n = sp_rows(cui_hook_reg(c, 20)); cui_hook_set_arg(c, 2, SP_X); cui_hook_set_arg(c, 3, SP_Y); cui_hook_set_arg(c, 4, SP_W); g_band_nobleed = 1; }
        break;
    case 0x385654:  /* ... its label DrawString(str, 320 w2, 16 w3, centred): centred in the block */
        if (ctrlui_active() && sp_on()) { cui_hook_set_arg(c, 2, (uint32_t)(SP_X + SP_W / 2)); cui_hook_set_arg(c, 3, SP_Y + 16); g_band_nobleed = 0; }
        break;
    case 0x3856b4: case 0x3856d0: case 0x385774: {  /* the row's name DrawString (x w3, y w4) / count DrawValueString (x w2, y w3) / icon (x s0, y s1);
                                                     * slot index = x25 + 10; one column, pitch SP_P, the count right-aligned 16 in */
        if (!(ctrlui_active() && sp_on())) break;
        static int fit;  /* the name is drawn smaller: until its count's call, the next string */
        g_band_nobleed = 0;
        if (fit && addr == 0x3856d0) { fit = 0; gl1_text_fit_off(); }
        int i = (int)(int64_t)cui_hook_reg(c, 25) + 10;
        int j = i - g_sp_page * 2 * SP_MAX, col = j / SP_MAX, row = j % SP_MAX, cw = sp_cols() == 2 ? SP_CW : SP_W1;
        if (j < 0 || col >= 2) { if (addr == 0x385774) cui_hook_set_argf(c, 0, -2000.0f); else cui_hook_set_arg(c, addr == 0x3856d0 ? 2 : 3, (uint32_t)-2000); break; }  /* TODO paging */
        int y = SP_Y + 32 + row * SP_P + SP_TY, x = SP_X + col * cw + 16;
        if (addr == 0x3856b4) {
            cui_hook_set_arg(c, 3, (uint32_t)(x + 16)); cui_hook_set_arg(c, 4, (uint32_t)y);
            const int w = cui_str_width(c, cui_hook_arg(c, 2)), room = cw - 48 - 16;  /* up to a count of two digits (the width has the last letter's space in it): a longer name (Spanish) is drawn smaller */
            if (w > room) { const float f = (float)room / (float)w; gl1_text_fit(f, f > 0.75f ? f : 0.75f, 0); fit = 1; }
            if (g_sp_page == 0 && j == 2 * SP_MAX - 1 && g_sp_n > 2 * SP_MAX) {  /* the last row shown and more follow: the down arrow at the foot, right as in every list */
                uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)));
                uint64_t a[5] = {gc, cui_hook_arg(c, 1), 2, (uint64_t)(uint32_t)(SP_X + SP_W - 39), (uint64_t)(uint32_t)(SP_Y + 32 + SP_MAX * SP_P + 20 - 15)};
                if (gc) cui_call_nested(c, CUI_FN_LAYOUT_CURSOR, 5, a);
            }
        }
        else if (addr == 0x3856d0) { cui_hook_set_arg(c, 2, (uint32_t)(SP_X + (col + 1) * cw - 16)); cui_hook_set_arg(c, 3, (uint32_t)y); }
        else { cui_hook_set_argf(c, 0, (float)x); cui_hook_set_argf(c, 1, (float)y); }
        break; }
    case 0x3ef724: case 0x3ef754:  /* owner finding 20 (12-14): DrawMemberInfo's portrait boxes (DrawWindowFrame(gfx, x 153 / 28 w2, y w3, 72 x 56 / 54 x 54): y off screen): the sprite
                                    * stands on the window (controller look) */
        if (ctrlui_active()) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        break;
    case 0x3f61b0:  /* B69 (12-14): JobsMenuItemListControl::Draw's own window (frame type 1, DrawWindow(0, 0, w, h)) of the field Item /
                     * Magic target pick's member list (widget MenuClass+0xc18, walk W9): the box inside the page window goes */
        if (padui_pick_widget()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40b794:  /* finding 19: DrawJob's popup hand DrawCursor(gc, x w1, y w2, ..): the labels start 40 into the box (cmdlay_jobpop),
                     * the hand 34 before them (as the other classic lists) */
        if (cmdlay_jobpop_on()) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) - 34));
        break;
    case 0x418bd8:  /* B69 (12-14): JobsMenuHolizontalBar::Draw's track frame (DrawBorderWindow, x w2) around the config slider's segments: off */
    case 0x40ad74:  /* B69 (12-14, classic: no frames, hand only): DrawJob's grid cell frames (DrawBorderWindow, x w2) off; icons, levels and the hand stay */
    case 0x40b640: case 0x40b6d0:  /* walk W13: DrawJob's popup (state +0x40 == 0): DrawBorderWindow(gfx, mtx, x w2, ...) of the Change jobs (record
                                     * 0x45) / Max JLV up (0x46) rows: off screen; the popup window (record 0x43), labels and hand stay */
        if (ctrlui_active()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    /* owner finding 13 (option D, "any other lists like this"): the dim fill a screen draws over a list that waits while the hand is elsewhere is
     * not drawn; the text inside its box is grey (0x808080, the game's "Remove" grey) instead, icons and windows stay bright (gl1_grey_capture).
     * DrawEquip candidate list (0x7f, 276 wide: it stopped short of the right column, two-toned; 1.1.3 0xe52dc), DrawAbility list (0x7f, 0xf8 wide;
     * 0xe3134), DrawMagic spell window 0x9b in state 0 (0x80; 0xe454e), DrawJob grid 0x44 in state 0 (0x80; 0xe2cde), DrawMainMenu command
     * column 0x2d under Row (mode 7, 0x80; 0xe1d4a) */
    case 0x40e6f0: case 0x40bc60: case 0x40d670: case 0x40b580: case 0x40a204:
        if (ctrlui_active()) gl1_grey_capture();
        break;
    case 0x3e8400:  /* #16 U1 (B72 section 9): DrawLayoutData's DrawWindow(gfx, x w2, y w3, w w4, h w5, 255): the main menu's command and info
                     * records (490 + 149) end at 639, one short of the page's right edge (the party window and every other page end at 640) */
        /* #16 U2 / M1: the same one short on a centred window: the member pick at 4:3 is 8 + 623 (margins 8 / 9) -> 8 .. 632 */
        if (ctrlui_active()) {
            int32_t x = (int32_t)cui_hook_arg(c, 2), w = (int32_t)cui_hook_arg(c, 4);
            if (x + w == 639 || (x > 0 && 2 * x + w == 639)) cui_hook_set_arg(c, 4, (uint32_t)(w + 1));
        }
        /* #16 U18: the save / load list (0 .. 375) and its info column (376 ..) share an edge (M2: 0 between menu windows) */
        if (ctrlui_active() && (int32_t)cui_hook_arg(c, 2) == 0 && (int32_t)cui_hook_arg(c, 4) == 375) cui_hook_set_arg(c, 4, 376);
        break;
    case 0x409a20: {  /* B75 (owner rule: windows that belong together share their edges): DrawItemDetail's DrawWindow(gc, x w1, y, w w3, h)
                       * (104, 112, 416 x 202; 1.1.3 0xe1856) over the list it covers: x / w = that list's (Item page 0..640, shop 96..640), so
                       * the edge rule widens it with the list at wide shapes; the contents (x 128 .. ~500) stay */
        uint64_t f = field_class();
        if (!ctrlui_active() || !f) break;
        int mode = (int)cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_MENU) + O(CUI_MENU_10));
        if (mode == 3) { cui_hook_set_arg(c, 1, 0); cui_hook_set_arg(c, 3, 640); }
        else if (mode == 13) { cui_hook_set_arg(c, 1, 96); cui_hook_set_arg(c, 3, 544); }
        break; }
    case 0x40619c:  /* DrawButton(gfx, mtx, x w2, y w3, w, h, ...) */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_frame_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_arg(c, 2, (uint32_t)-2000);  /* + walk W16: frame only; save Yes / No */
        break;
    case 0x406100: case 0x406134: {  /* owner 12-08 night: DrawWidget's pressed / highlight FillRect(gfx, x w1, y, w, h, c0..c3): a zone whose pill is
                                       * hidden (k_pills) or drawn frameless (name entry, save Yes / No) showed its pressed rect while a host tap was down */
        /* + owner 12-25 (the shop's Buy / Sell lit up between the two): any zone while the press is padui's own tap; the player's mouse or finger keeps the mark */
        int id = cui_rd32(cui_hook_reg(c, 26));
        if (padui_pill_hidden(id) || padui_frame_hidden(id) || padui_save_yn(id) || (ctrlui_active() && g_padui_own_press)) cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break; }
    case 0x405f7c:  /* DrawIcon-style call, x = s0 */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_argf(c, 0, -1000.0f);
        break;
    case 0x406004:  /* after the label drawString: the Yes / No label's drawn width (finding 8b) */
        if (g_yn_lab) { padui_save_label_ink(g_yn_lab, padui_centre_text(0)); g_yn_lab = 0; }
        break;
    case 0x406000:  /* drawString(gfx, mtx, str, x w3, y w4, anchor) */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        if (padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) {
            int id = (int)cui_rd32(cui_hook_reg(c, 26));
            padui_save_label_w(id, cui_str_width(c, cui_hook_arg(c, 2)));  /* gap step: Yes / No label widths, per language */
            /* finding 8b: left-anchored at its x, the renderer centres the glyphs there and reports the drawn width (0x406004) */
            padui_save_label_x(id, (int)(int32_t)cui_hook_arg(c, 3));  /* x = its zone's centre + the widget's draw offset */
            cui_hook_set_arg(c, 5, (cui_hook_arg(c, 5) & ~(uint64_t)7) | 1);
            padui_centre_text(1); g_yn_lab = id;
        }
        if (padui_frame_hidden(cui_rd32(cui_hook_reg(c, 26)))) padui_name_label_w(cui_rd32(cui_hook_reg(c, 26)), cui_str_width(c, cui_hook_arg(c, 2)));  /* gap step: Reset / Accept widths */
        break;
    /* GameClass::DrawScrollBar: x27 / x28 = top / bottom cap rect records (h at +8), w21 = bar height minus both caps, w22 = bar y */
    case 0x3ea424:  /* the track: from the bar's top, the whole height (it used to start below the top cap and stop above the bottom one) */
        cui_hook_set_argf(c, 1, (float)(int32_t)cui_hook_reg(c, 22));
        cui_hook_set_argf(c, 3, (float)((int32_t)cui_hook_reg(c, 21) + (int16_t)cui_rd16(cui_hook_reg(c, 27) + O(CUI_CAP_8)) + (int16_t)cui_rd16(cui_hook_reg(c, 28) + O(CUI_CAP_8))));
        break;
    case 0x3ea494:  /* top cap: y (s1) off screen */
    case 0x3ea50c:  /* bottom cap */
        cui_hook_set_argf(c, 1, -1000.0f);
        break;
    }
}

#ifdef FFD_REF
/* "ref" build (docs/REFERENCE.md): no generated C is linked, so the guest functions above do not exist as C. The hooks in this file are
 * called only from hook points inside the generated C, which the ref build does not run, so these are never reached; they exist to
 * link. Reaching one would be a bug: stop with its address. */
#define REF_ABSENT(a) void f_##a(ctx_t *c) { (void)c; rt_fatal("ref build: guest function 0x%s reached from a controller-UI hook", #a); }
REF_ABSENT(3e1998)
REF_ABSENT(3710cc)
REF_ABSENT(372d44)
REF_ABSENT(388654)
REF_ABSENT(411644)
REF_ABSENT(432f80)
REF_ABSENT(3abf0c)
REF_ABSENT(413988)
REF_ABSENT(393e9c)
REF_ABSENT(396ee4)
#endif
