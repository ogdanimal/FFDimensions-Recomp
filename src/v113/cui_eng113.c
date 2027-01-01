/* 1.1.3 side of src/runtime/cui_eng.h (controller UI, step a2b-1: build plumbing only).
 * The inline parts live in cui_eng.h under FFD_V113; this file holds the non-inline ones, the MenuWidget::Update observe hook and the
 * stubs for the host symbols padui.c needs that 1.1.3 does not have yet. Item A (12-11): padui itself (the MenuWidget::Update observe hook,
 * padui_tick / padui_frame) runs always, as on 1.2.0, so the touch look gets full pad play; the look hooks are installed only when
 * controller_ui != off (first switch-on) and check g_on. */
#include "g32.h"
#include "proto_game.h"
#include "../host/settings.h"
#include "../runtime/runtime.h"
#include "../runtime/cui_eng.h"
#include "../runtime/equipask.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cui_off ids that are not known on 1.1.3 come back as >= 2^32; every access lands here: log once, hand out zeros */
const void *cui_unknown_addr(uint64_t a) {
    static uint8_t zero[65536];
    static int logged;
    if (!logged) { logged = 1; g32_log("cui: access to an unknown 1.1.3 offset (addr %#llx), reads 0, writes dropped (logged once)\n", (unsigned long long)a); }
    return zero;
}

/* the string's width with the game's own MtxGraphics3D::GetStringWidth(gfx, str) 0x102dfc (B51; 1.2.0 0x3749c8); 0 when unknown.
 * gfx = GameClass + 0x164dc (CUI_GAME_172F8), GameClass = *g_myApplet. g32_call restores the caller's registers. */
int cui_str_width(void *hook, uint64_t str) {
    uint64_t app = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET));
    uint64_t gc = app ? cui_rd_ptr(app) : 0;
    uint64_t gfx = gc ? cui_rd_ptr(gc + cui_off(CUI_GAME_172F8)) : 0;
    if (!gfx || !str) return 0;
    uint32_t a[2] = {(uint32_t)gfx, (uint32_t)str};
    int w = (int)(int32_t)g32_call((g32 *)hook, IMG32(0x102dfc) | 1u, 2, a);
    return w > 0 && w < 2000 ? w : 0;
}

/* guest functions: FN_HAND_DRAW = GameClass hand draw 0xc7e89 (V, a2b-2); the others are not known on 1.1.3 */
static uint64_t cui_gcall(g32 *c, int fn, int nargs, const uint64_t *args) {
    uint32_t fa = fn == CUI_FN_HAND_DRAW ? 0xc7e89 : fn == CUI_FN_SET_VIEW_ENABLE_ITEM ? 0xd0995 : fn == CUI_FN_RESERVE_SE ? 0xeeef9 :
                  fn == CUI_FN_DRAW_STRING ? 0x9ecd5 : fn == CUI_FN_FONT_SIZE ? 0x72449 :
                  fn == CUI_FN_DRAW_WINDOW ? 0xc2c11 /* W #11: GameClass::DrawWindow(gc, gfx, x, y, w, h, a) 0xc2c10 */ :
                  fn == CUI_FN_RESET_WIDGET ? 0xd4f81 /* W #11: MenuClass::ResetWidget 0xd4f80 */ :
                  fn == CUI_FN_TITLE_SELECT_MODE ? 0xc2205 /* W #11: GameClass::SetTitleSceneSelectMode 0xc2204 */ :
                  fn == CUI_FN_MENU_SCROLL_CURSOR ? 0xe69b1 /* W #11: MenuClass::DrawScrollCursor 0xe69b0 */ :
                  fn == CUI_FN_LAYOUT_CURSOR ? 0xc71dd /* W #11: GameClass::DrawLayoutCursor 0xc71dc */ :
                  /* W v0.1.5, the thunks DrawMemberInfo calls: setColor (-> 0x9ec2c), DrawLayoutData(gc, gfx, id, dx, dy on the stack), check_jobMaster */
                  fn == CUI_FN_SET_COLOR ? 0x105c2d : fn == CUI_FN_DRAW_LAYOUT ? 0x1060fd : fn == CUI_FN_JOB_MASTER ? 0x10637d :
                  /* #16 (B, BATTLEMENU-B.md 4): StartSelectCommand 0x8bcb4, SetSelectTarget 0x8efe0, EndBattleMenu 0x82eac */
                  fn == CUI_FN_START_SELECT_COMMAND ? 0x8bcb5 : fn == CUI_FN_SET_SELECT_TARGET ? 0x8efe1 : fn == CUI_FN_END_BATTLE_MENU ? 0x82ead :
                  fn == CUI_FN_ERR_ICONS ? 0x8e551 : fn == CUI_FN_ERR_WORD ? 0x8e5dd :  /* DrawPlayerErrorStatusIcon 0x8e550 / ...2Msg 0x8e5dc (symbols) */
                  fn == CUI_FN_CREATE_JOB_LIST ? 0xd3731 : fn == CUI_FN_CHANGE_JOB ? 0xc24f5 : fn == CUI_FN_EQUIP_FITS_BAG ? 0xdca11 :  /* anyjob.c */
                  fn == CUI_FN_PASSIVE_DATA ? 0xc33e5 : fn == CUI_FN_ABILITY_DRAW ? 0xe6aa5 : fn == CUI_FN_KEY_SELECT ? 0xdca85 :  /* abilpage.c */
                  fn == CUI_FN_MAGIC_HELP ? 0xe7385 : fn == CUI_FN_USE_SELECT_DRAW ? 0xe7095 :  /* magicpage.c */
                  fn == CUI_FN_USER_VALUE ? 0xc6ca5 : fn == CUI_FN_USER_MESSAGE ? 0xc6cb5 : fn == CUI_FN_JOB_DATA ? 0xc4395 : fn == CUI_FN_SYSTEM_MESSAGE ? 0xc248d : fn == CUI_FN_FONT_SET_SIZE ? 0x71479 :  /* statuspage.c (symbols) */
                  fn == CUI_FN_START_DIALOG ? 0xcb499 :  /* equipask.c */
                  fn == CUI_FN_SET_JOB_STATUS ? 0xc2509 : fn == CUI_FN_INIT_ABILITY_SLOT ? 0xc44d1 :  /* jobwork.c */
                  fn == CUI_FN_CHECK_BTL_CMD ? 0x8a34d /* CheckBattleMenuCommand 0x8a34c (its hook runs: k_look) */ : 0;  /* GameClass::drawString(gc, str, x, y) 0x9ecd4 / MtxGraphics3D::GetFontSize(gfx) 0x72448 (Thumb, symbols) */  /* RESERVE_SE: SoundCtrlClass::ReserveSE(int) 0xeeef9 (V, hookmap) */  /* V: SetViewEnableItemID(list, cell), hookmap 0xd0995 (b1) */
    if (fn == CUI_FN_RESERVE_SE && nargs >= 2 && getenv("FFD_PADUI_LOG")) g32_log("cui: ReserveSE(this %#llx, id %d)\n", (unsigned long long)args[0], (int)args[1]);
    if (!fa) { g32_log("cui: guest fn %d not known on 1.1.3 (a2b-2)\n", fn); return 0; }
    uint32_t a[8] = {0};  /* W #11: up to 8 (DrawWindow takes 7) */
    if (nargs > 8) nargs = 8;
    for (int i = 0; i < nargs; i++) a[i] = (uint32_t)args[i];
    return g32_call(c, IMG32(fa), nargs, a);
}
uint64_t cui_call(int fn, int nargs, const uint64_t *args) { return cui_gcall(g32_current(), fn, nargs, args); }
uint64_t cui_call_nested(cui_hook_t c, int fn, int nargs, const uint64_t *args) { return cui_gcall(c, fn, nargs, args); }
/* host symbols padui.c needs */
int g_hook_frame;                      /* frame counter for padui's logs (1.2.0: ctrlui_hooks.c) */
void (*g_hook_mark)(const char *tag);  /* 1.2.0: a probe marker; unused here */
void rt_observe(cui_hook_t c, uint64_t off);  /* padui.c */
/* observe hook at MenuWidget::Update (0xe90ed): widget = r0, LR = r14 -> padui's rt_observe */
static int g_on;  /* controller_ui != off, followed live (cui113_poll) */
static void hk_menuwidget(g32 *c, gaddr pc, void *user) {
    (void)user;
    rt_observe(c, pc - G_IMAGE_BASE);  /* always (1.2.0's HOST_OBSERVE is not gated by g_cui_on) */
}

void padui_select_apply_field(void);
static void hk_selectapply(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; if (g_on) padui_select_apply_field(); }
void padui_hand_draw(cui_hook_t c);
static int hk_handdraw(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (g_on) padui_hand_draw(c); return G32_HOOK_CONTINUE; }
/* JobsMenuListControl::Draw at 0xd062a (`cmp r0,#0` after `ldrb r0,[r6,#0xa1]`, not yet run): r6 = list, r0 = hand flag; the loop's hand row/col slots are [sp+0x68]/[sp+0x64] (B49) */
int padui_list_hand(uint64_t list, int *col, int *row);
static int hk_pre(g32 *c, gaddr pc, void *user);
int cui113_listdraw_pre(g32 *c, gaddr pc) { return hk_pre(c, pc, (void *)(uintptr_t)0xcff30); }  /* enhance113.c hk_listdraw: one hook per pc */
static int hk_listhand(g32 *c, gaddr pc, void *user) {
    (void)user;
    int col, row;
    hk_pre(c, pc, (void *)(uintptr_t)0xd062a);  /* the k_pre row at the same pc (the list's after-rows case); one hook per pc */
    if (g_on && padui_list_hand(c->r[6], &col, &row)) {
        c->r[0] = 1;
        gst32(c->r[13] + 0x68, (uint32_t)row);
        gst32(c->r[13] + 0x64, (uint32_t)col);
    }
    return G32_HOOK_CONTINUE;
}
/* config page 0 in controller mode (the 1.2.0 hooks in ctrlui_hooks.c, B48 item 1): the touch-only "Control" row (label 0x1a9, option group 0 =
 * ids 0x1b4..0x1b6) is not built and the minimap row (label 0x1aa, options 0x1b7 / 0x1b8) moves up 65, in InitMenuItemCtrl 0xd2a64.
 * Every hook checks the page (end id [sp+0x1c] == 0x1aa) so other pages are untouched, and ctrlui_active() as 1.2.0 (12-17: the touch look of auto lost the row). Hook runs before the instruction. */
static int cfg_page0(g32 *c) { return g_on && ctrlui_active() && gld32(c->r[13] + 0x1c) == 0x1aa; }
static int hk_cfg_id(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (cfg_page0(c) && c->r[4] == 0x1a8) c->r[4] = 0x1a9; return G32_HOOK_CONTINUE; }  /* 0xd2e80 before adds r4,#1 */
static int hk_cfg_labely(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (cfg_page0(c) && c->r[3] == 0x1aa) c->r[1] -= 65; return G32_HOOK_CONTINUE; }  /* 0xd2ece before adds r2,r2,r1 */
static int hk_cfg_framey(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (cfg_page0(c) && gld32(c->r[13] + 0x4c) == 0x1aa) c->r[2] -= 65; return G32_HOOK_CONTINUE; }  /* 0xd2f1e before adds r0,r0,r2 */
static int hk_cfg_group(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (g_on && ctrlui_active() && c->r[0] == 2 && c->r[1] == 0) c->r[1] = 1; return G32_HOOK_CONTINUE; }  /* 0xd3338 before cmp r1,r0 (page 0: groups 0..2) */
static int hk_cfg_opty(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; if (g_on && ctrlui_active() && (c->r[4] == 0x1b7 || c->r[4] == 0x1b8)) c->r[1] -= 65; return G32_HOOK_CONTINUE; }  /* 0xd33ac before adds r2,r2,r1 */
int cui113_on(void) { return g_on; }

/* ---- ctrlui_hooks.c on 1.1.3 (step Lb1a): the look hooks. rt_ctrlui113(c, off) is the 1.2.0 case code keyed by the 1.2.0 address; each 1.1.3
 * hook below carries that address as its user data. Entry cases only (the Draw entries): the draw of the function is replaced (return 1)
 * or runs (return 0). The cases call the original through cui_hook_call_orig (guarded by their own flags: the nested call reaches the hook again). */
int rt_ctrlui113(cui_hook_t c, uint64_t off);
static const struct { uint32_t off120, fn113; const char *name; } k_look[] = {
    {0x4138e4, 0xe93ae, "MenuWidget::Draw (ctrlui look)"},
    {0x3ac178, 0x9db18, "JobsMenuButton::Draw (ctrlui look)"},
    {0x3ae7fc, 0x9fca8, "JobsMenuMemberInfoItem::Draw (ctrlui look)"},
    {0x40f06c, 0xe5af8, "MenuClass::DrawLR (ctrlui look)"},
    {0x40fcc0, 0xe6728, "MenuClass::DrawPlayerIconList (ctrlui look)"},
    {0x419458, 0xee078, "JobsMenuSlidePad::Draw (ctrlui look)"},
    {0x40ffa4, 0xe69b0, "MenuClass::DrawScrollCursor (ctrlui look)"},
    {0x4187e4, 0xed30c, "JobsMenuScrollBar::Draw (ctrlui look, #11: hidden in a battle; B59)"},
    /* Lb4 battlefield translate (case 0x37ba38 group; idle while band_up() is 0, as 1.2.0) */
    {0x37ba38, 0x79a60, "MtxSpriteManager::Draw (ctrlui battle)"},
    {0x3776b8, 0x76ee4, "MtxParticleManager::Draw (ctrlui battle)"},
    {0x386f3c, 0x8103c, "BattleClass::StatusDispDraw (ctrlui battle)"},
    {0x3f3a04, 0xcf104, "GameClass::DrawBtlIconAnime (ctrlui battle)"},
    {0x397850, 0x8ee4c, "BattleClass::DrawTargetCursor (ctrlui battle)"},
    {0x3921f8, 0x8a34c, "BattleClass::CheckBattleMenuCommand (#16: Defend / Row off the list)"},
    {0x388740, 0x826e0, "BattleClass::BattleMenuDraw (#16: the Row / Defend side window)"},
};
void cui_hook_call_orig(cui_hook_t c, uint64_t off) {
    for (unsigned i = 0; i < sizeof k_look / sizeof k_look[0]; i++)
        if (k_look[i].off120 == off) {
            uint32_t a[8] = {c->r[0], c->r[1], c->r[2], c->r[3]}, sp = c->r[13];
            for (int k = 0; k < 4; k++) a[4 + k] = gld32(sp + 4u * (uint32_t)k);  /* the stack arguments (DrawBtlIconAnime's floats) */
            g32_call(c, IMG32(k_look[i].fn113) | 1u, 8, a);  /* Thumb entry; g32_call restores c->r */
            return;
        }
    g32_log("cui: call_orig %#llx not known on 1.1.3\n", (unsigned long long)off);
}
static int hk_look(g32 *c, gaddr pc, void *user) {
    (void)pc;
    if (!g_on) return G32_HOOK_CONTINUE;
    return rt_ctrlui113(c, (uint64_t)(uintptr_t)user) ? G32_HOOK_RETURN : G32_HOOK_CONTINUE;
}
int cui113_particles_look(g32 *c, gaddr pc) { return hk_look(c, pc, (void *)(uintptr_t)0x3776b8); }  /* enhance113.c hk_particles: one hook per pc */
/* ---- Lb1b: mid-function sites (rt_ctrlui_pre113). A g32 call hook at the 1.1.3 instruction (Thumb bit set, runs before it); the per-site table
 * maps the 1.2.0 x-registers / arg indices the shared case reads to 1.1.3 registers / stack words (B50; targets: see cui_eng.h). Maps are set only
 * around the case call. Several rows may share one pc (one hook per pc, rows tried in order); `when_r1` = the row applies only if r1 holds that value
 * (the save list's one AddWidget call = rows k = 0..3 by id). `skip` = the instruction is a `bl` the case replaces by "x (arg 2) = -2000" in 1.2.0;
 * on 1.1.3 (DrawEdge has no x argument) it is skipped: r2 is set to a sentinel before the case and, if the case wrote -2000 there, the hook jumps
 * past the 4-byte bl (G32_HOOK_JUMP). `fix` runs before the case (fills g_cui_vreg). */
int8_t g_cui_regmap[32], g_cui_argmap[16];
uint32_t g_cui_vreg[4];
void rt_ctrlui_pre113(cui_hook_t c, uint64_t addr);
typedef struct { uint32_t off120, pc113; int8_t reg[4][2]; int8_t arg[4][2]; uint32_t when_r1; uint8_t skip; int (*fix)(g32 *c); uint32_t when_sp30, when_r6; } pre_site_t;  /* reg/arg: 4 {from, to} pairs each, from < 0 or {0, 0} = end */
#define NOM {{-1, 0}, {-1, 0}, {-1, 0}}  /* arg rows: the 4th pair zero-fills = {0, 0} = end */
#define AREG(n) (32 + (n))      /* arg target: register n (>= 4) */
#define FRM(off) (32 + (off) / 4)  /* reg target: the frame word [sp + off] */
#define SKIP 0, 1
static int fix_scrollbar(g32 *c);
static int fix_shoptab(g32 *c);
static int fix_cmdarrow(g32 *c);
static const pre_site_t k_pre[] = {
    /* DrawWidget zone table (item 1): entry pointer x26 -> r5 */
    {0x40619c, 0xde8a6, {{26, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x406100, 0xde974, {{26, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x406134, 0xde99c, {{26, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x405f7c, 0xdea4a, {{26, 5}, {-1, 0}, {-1, 0}}, {{0, 3}, {-1, 0}, {-1, 0}}},  /* x float s0 -> r3 bits */
    {0x406000, 0xdeaba, {{26, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x406004, 0xdeabe, {{26, 5}, {-1, 0}, {-1, 0}}, NOM},  /* after the label drawString (finding 8b) */
    {0x40e6f0, 0xe52dc, NOM, NOM},  /* waiting-list dim fills: DrawEquip, DrawAbility, DrawMagic, DrawJob, DrawMainMenu (finding 13) */
    {0x40bc60, 0xe3134, NOM, NOM},
    {0x40d670, 0xe454e, NOM, NOM},
    {0x40b580, 0xe2cde, NOM, NOM},
    {0x40a204, 0xe1d4a, NOM, NOM},
    {0x3ae8b4, 0x9fd46, NOM, NOM, SKIP},  /* JobsMenuMemberInfoItem::Draw's row DrawBorderWindow (finding 17) */
    /* item 2, save list: UpdateSaveSceneMode's AddWidget loop call (one pc, rows k = 0..3 by id in r1), rows 5 / 6 after the loop, SetScroll, DrawSaveSlot (r5 = pitch = DrawEdge h) */
    {0x3ecd50, 0xcaaa8, NOM, NOM, 0x4e20},
    {0x3ecdb8, 0xcaaa8, NOM, NOM, 0x4e21},
    {0x3ece20, 0xcaaa8, NOM, NOM, 0x4e22},
    {0x3ece88, 0xcaaa8, NOM, NOM, 0x4e23},
    {0x3ece8c, 0xcaabe, NOM, NOM},
    {0x3ecec0, 0xcaae0, NOM, NOM},
    {0x3eebb0, 0xcbf20, {{10, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x3eec5c, 0xcbf20, NOM, {{4, AREG(5)}, {-1, 0}, {-1, 0}}}, {0x3eec60, 0xcbfb2, NOM, NOM},  /* + B69: the slot DrawEdge (r2 = y) */
    /* item 3, frameless rows (DrawBorderWindow / DrawLayoutData / DrawCursor with the x or y in r2 / r1: the 1.2.0 arg index is the register) */
    {0x40c51c, 0xe372c, NOM, NOM}, {0x40bb5c, 0xe3018, NOM, NOM}, {0x40d208, 0xe425e, NOM, NOM}, {0x40d7f0, 0xe4642, NOM, NOM},
    {0x40dda0, 0xe4ade, NOM, NOM}, {0x40e6ac, 0xe529a, NOM, NOM}, {0x405c4c, 0xde54c, NOM, NOM}, {0x405cb0, 0xde5a2, NOM, NOM},
    {0x407d88, 0xe065c, NOM, NOM},  /* DrawShopTopCursor tab hand (x = r1) */
    {0x408164, 0xe03ce, NOM, NOM},  /* both shop tabs (0x408238 is its second iteration; same case) */
    /* DrawShopBg tab labels (centring, cui_str_width): x8 (the string table) -> vreg0 (fix); one pc, the pass in r6 (0xc8 Buy / 0xc9 Sell) */
    {0x4081c0, 0xe0444, {{8, 96}, {-1, 0}, {-1, 0}}, NOM, 0, 0, fix_shoptab, 0, 0xc8},
    {0x4082a4, 0xe0444, {{8, 96}, {-1, 0}, {-1, 0}}, NOM, 0, 0, fix_shoptab, 0, 0xc9},
    /* the same loop's test of [sp + 0x40] (this word is not the chosen one), in r0 at the cmp: its dark block over that half of the bar goes, as in 1.2.0 */
    {0x4081c4, 0xe044a, {{28, 0}, {-1, 0}, {-1, 0}}, NOM},
    /* B on Job / Ability / Magic / Equipment / Status: one step back, to the choice of the hero (UpdateMode 0xd4978 reads +0x44 as MenuFunc does in 1.2.0) */
    {0x402c58, 0xdc2e8, {{19, 4}, {-1, 0}, {-1, 0}}, NOM}, {0x3fd7e4, 0xd71d6, {{19, 4}, {-1, 0}, {-1, 0}}, NOM},
    {0x3fdd6c, 0xd73f2, {{19, 4}, {-1, 0}, {-1, 0}}, NOM}, {0x400458, 0xd9aea, {{19, 6}, {-1, 0}, {-1, 0}}, NOM},
    /* DrawStatus page 2: the equipment rows' and the command rows' DrawBorderWindow (x = r2): no frame around each row */
    {0x40ecb4, 0xe583c, NOM, NOM}, {0x40ef58, 0xe599c, NOM, NOM},
    {0x408874, 0xe094c, NOM, NOM}, {0x409354, 0xe12d2, NOM, NOM}, {0x3ae07c, 0x9f63a, NOM, NOM}, {0x3ae044, 0x9f5fa, NOM, NOM}, {0x40fc78, 0xe66cc, NOM, NOM},  /* B69: DrawWorldMap's panel DrawWindow (w / h / a on the stack) */ {0x3ae098, 0x9f656, NOM, NOM},  /* finding 10: label panel, label SetColor (r2) */ {0x4103e0, 0xe6d62, NOM, NOM}, {0x4105a8, 0xe6f0e, NOM, NOM},
    {0x40c1b4, 0xe3568, NOM, NOM}, {0x40c1cc, 0xe357e, NOM, NOM}, {0x40c390, 0xe3600, NOM, NOM},
    {0x3ac854, 0x9e2de, NOM, NOM}, {0x3ae9f0, 0x9fe6a, NOM, NOM}, {0x417278, 0xec302, NOM, NOM},  /* config rows' own hand (w1 = x = r1) */
    /* Lb3 config sliders (JobsMenuHolizontalBar::Draw, widget x20 -> r5): segments at the gradient FillRect (the case's h / colours are [sp..sp+0x10]), thumb icon x (s0 -> r3 bits), thumb frame x (r3) */
    {0x418c38, 0xed7c0, {{20, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x418c74, 0xed814, NOM, {{0, AREG(3)}, {-1, 0}, {-1, 0}}},
    {0x418ca8, 0xed844, NOM, NOM},
    /* DrawEdge(this, id) has no x: skip the call */
    {0x40c268, 0xe3584, NOM, NOM, SKIP}, {0x40c2f8, 0xe358c, NOM, NOM, SKIP},
    /* B69 (M, 12-14): DrawJob's grid cell DrawBorderWindow (r2 = x), the slider track DrawBorderWindow, the field target pick's item list
     * frame (DrawWindow type 1 / DrawBorderWindow type 2); its member rows' frames are finding 17's row (0x9fd46, above) */
    {0x40d36c, 0xe4382, {{28, FRM(0x8c)}, {-1, 0}, {-1, 0}}, NOM},  /* walk W8 on 1.1.3 (W saw it 12-14): DrawMagic's spell-grid hand (r1 = x), off while the type list has the focus */
    {0x40d8a4, 0xe4770, {{20, FRM(0x8c)}, {-1, 0}, {-1, 0}}, NOM}, {0x40d8a8, 0xe4774, NOM, NOM}, {0x40d950, 0xe4750, {{20, FRM(0x8c)}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {-1, 0}}}, {0x40d9ac, 0xe47c0, NOM, NOM}, {0x40d2b0, 0xe42f8, {{28, FRM(0x8c)}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {-1, 0}}}, {0x40d334, 0xe4350, {{28, FRM(0x8c)}, {-1, 0}, {-1, 0}}, NOM},
    {0x3c4bf4, 0xae398, {{22, 1}, {-1, 0}, {-1, 0}}, NOM}, {0x3c54bc, 0xaeb4c, {{21, 4}, {-1, 0}, {-1, 0}}, NOM},  /* finding 24 (B79): Yes / No list widget r1; message first-line y r4 */
    /* 22a (B78): the menu lists' first-row y: Item r0, the others the stack copy of set_windowListData's buf[1] */
    {0x40c4c4, 0xe36c6, NOM, NOM}, {0x40e3bc, 0xe4faa, {{0, FRM(0x7c)}, {-1, 0}, {-1, 0}}, NOM}, {0x40b9bc, 0xe2f38, {{0, FRM(0x84)}, {-1, 0}, {-1, 0}}, NOM},
    {0x4087cc, 0xe08b4, {{0, FRM(0x5c)}, {-1, 0}, {-1, 0}}, NOM}, {0x409270, 0xe121e, {{0, FRM(0x74)}, {-1, 0}, {-1, 0}}, NOM},  /* finding 22b (B76): DrawMagic type label (r2 x) / E icon (x r3, y [sp]) */
    {0x385678, 0x7fe64, NOM, NOM},
    /* finding 23 (B80): the spoils block; bc = [sp+0x1c], slot = r6 + 10, IsBtlWait r0 / r1 (ticks) / r4 (bc) */
    {0x385618, 0x7fe0e, {{20, FRM(0x1c)}, {-1, 0}, {-1, 0}}, NOM}, {0x385654, 0x7fe42, NOM, NOM},
    {0x385774, 0x7ff14, {{25, 6}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {-1, 0}}}, {0x3856b4, 0x7ff3e, {{25, 6}, {-1, 0}, {-1, 0}}, NOM},
    {0x3856d0, 0x7ff58, {{25, 6}, {-1, 0}, {-1, 0}}, NOM}, {0x3848b0, 0x7f402, {{19, 4}, {8, 1}, {0, 0}}, NOM},  /* B75: BattleResultDraw's spoils list window (r2 = x, [sp] = w) */
    {0x409f54, 0xe1c90, NOM, NOM},  /* walk W11 on 1.1.3 (ORCH 12-14): DrawMainMenu's shared DrawLayoutData (r1 = id): Row's empty window 0x2e */
    {0x3ef724, 0xcc70a, NOM, NOM}, {0x3ef754, 0xcc742, NOM, NOM},  /* finding 20: DrawMemberInfo's portrait boxes (DrawWindowFrame, arg 3 = y) */
    {0x40b794, 0xe2da2, NOM, NOM},  /* finding 19: DrawJob's popup hand DrawCursor (r1 = x) */
    {0x40ad74, 0xe28aa, {{25, 6}, {24, 5}, {-1, 0}}, NOM}, {0x418bd8, 0xed742, NOM, NOM}, {0x3f61b0, 0xd1616, NOM, NOM}, {0x3f61b0, 0xd15da, NOM, NOM},
    {0x40b640, 0xe2d04, NOM, NOM, SKIP}, {0x40b6d0, 0xe2d0a, NOM, NOM, SKIP},
    /* item 4B, main menu single list (rt_cmd_layout): the per-entry DrawEdge (skip, x = -2000) and the hand (x = r1) */
    {0x40a0bc, 0xe1d20, NOM, NOM, SKIP}, {0x40a428, 0xe1e92, NOM, NOM, SKIP}, {0x40a6c8, 0xe2006, NOM, NOM},
    /* item 5, list rows: the list x20 -> [sp+0x54]; item cells also row w22 -> [sp+0xac], column x28 -> [sp+0xd0] */
    {0x3f4c08, 0xd05c8, {{20, FRM(0x54)}, {-1, 0}, {-1, 0}}, NOM},
    {0x3f4d6c, 0xd0260, {{20, FRM(0x54)}, {22, FRM(0xac)}, {28, FRM(0xd0)}}, NOM},
    /* DrawScrollBar (DrawImageEx soft-float: s1 = y -> r3, s3 = h -> [sp+4]); the track: bar y w22 -> [sp+0xb8], caps x27 / x28 -> [sp+0x68] / [sp+0x54], w21 = vreg0 (fix) */
    {0x3ea424, 0xc8f04, {{22, FRM(0xb8)}, {27, FRM(0x68)}, {28, FRM(0x54)}, {21, 96}}, {{1, 3}, {3, 5}, {-1, 0}}, 0, 0, fix_scrollbar},
    {0x3ea494, 0xc8f7e, NOM, {{1, 3}, {-1, 0}, {-1, 0}}},
    {0x3ea50c, 0xc9002, NOM, {{1, 3}, {-1, 0}, {-1, 0}}},
    /* ---- Lb4 battle (maps: B51 Lb4 table). Entry rows = the function's first instruction (r1 = gfx); epilogue / bl rows as listed */
    {0x388648, 0x82606, NOM, NOM}, {0x387bbc, 0x81b9e, NOM, NOM}, {0x385278, 0x7fb1a, NOM, NOM}, {0x38527c, 0x7fb1e, NOM, NOM}, {0x3886a0, 0x82664, NOM, NOM},
    {0x3880c4, 0x820f2, NOM, NOM},
    /* #11 (B59): DrawWindow / DrawMenuBG gradient FillRects (c0..c3 = [sp+4..+0x10] = args 5..8, the default map), DrawBorderWindow's mode (x7 -> r0) */
    {0x3e1a8c, 0xc2cbc, NOM, NOM}, {0x3e1ac0, 0xc2cde, NOM, NOM}, {0x3ea19c, 0xc8cfa, NOM, NOM}, {0x3ea1c4, 0xc8d1a, NOM, NOM},
    {0x3e9d60, 0xc8970, {{7, 0}, {-1, 0}, {-1, 0}}, NOM},
    /* #11 (owner 12-13, B59 d2a5693): the battle skill / item list window (two 1.1.3 sites: skill, item; x r2, y r3, w [sp], h [sp+4]), the info window translate (gfx r1; pop uses the saved gfx) */
    {0x38886c, 0x8e1b8, NOM, NOM}, {0x38886c, 0x8e228, NOM, NOM}, {0x385580, 0x7fd5a, NOM, NOM}, {0x385584, 0x7fd5e, NOM, NOM},
    /* FF6PR layout (B59 7c330b8): DrawSkillInfoWindow's description window h ([sp+4]), name line x (r3), description y ([sp]) */
    {0x3873b0, 0x814f0, NOM, NOM},  /* (above) */
    {0x3874a0, 0x815ac, NOM, NOM}, {0x387450, 0x8156c, NOM, {{0, AREG(3)}, {-1, 0}, {-1, 0}}},  /* #16 B6: the banner's DrawIcon (soft-float x = r3) */ {0x38749c, 0x815a8, NOM, NOM}, {0x3ae904, 0x9fd92, NOM, NOM}, {0x3ae908, 0x9fd96, NOM, NOM}, {0x3ef774, 0xcc760, {{19, FRM(0x1c)}, {-1, 0}, {-1, 0}}, NOM}, {0x3ef7e4, 0xcc7ec, {{19, FRM(0x2c)}, {-1, 0}, {-1, 0}}, NOM}, {0x40e920, 0xe552c, {{21, 5}, {-1, 0}, {-1, 0}}, NOM}, {0x40ae94, 0xe29a4, NOM, NOM}, {0x40aec4, 0xe29c8, NOM, NOM}, {0x40af04, 0xe29fe, NOM, NOM}, {0x40ae48, 0xe2952, NOM, NOM},  /* portraits: the job grid's level texts */
    {0x40ae0c, 0xe2918, NOM, {{0, AREG(3)}, {1, 4}, {-1, 0}}}, {0x40af40, 0xe2a32, NOM, NOM},  /* .. the mastered icon (soft floats: x r3, y [sp]), the hand */
    {0x3fd490, 0xd6e56, {{8, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x3fd4dc, 0xd6ea8, {{8, 0}, {-1, 0}, {-1, 0}}, NOM},  /* .. Up / Down */
    {0x3fd594, 0xd6f2a, {{8, 0}, {20, 4}, {-1, 0}}, NOM}, {0x3fd594, 0xd6f46, {{8, 0}, {20, 4}, {-1, 0}}, NOM},
    {0x3f7188, 0xd22ba, NOM, NOM}, {0x3fd42c, 0xd6e10, NOM, NOM},  /* (the store of 0 itself: the next instruction is a shared exit) */
    {0x40b260, 0xe2a68, NOM, NOM},  /* portraits: DrawJob's SetScissor */
    {0x40a94c, 0xe223c, {{23, FRM(0x50)}, {-1, 0}, {-1, 0}}, NOM},  /* portraits: DrawJob's figure call (record 0x58; the member at [sp + 0x50]: B's reading, checked by the id it gives) */  /* portraits: DrawStatus's figure call (r0 gc, r1 0xd4, r2 dx, r3 dy; the member in r5: B) */  /* portraits: the row's ailment sign (bl DrawUVData; [sp + 0x2c] = the status word's address) */  /* #16 portrait lists: DrawMemberInfo call / after; its portrait DrawLayoutData (r2 id, r3 x) */
    {0x3ae9a8, 0x9fe30, {{19, 4}, {-1, 0}}, NOM}, {0x3ae9c0, 0x9fe6a, NOM, NOM},  /* ... the row-hand test (r4 = the item) / its DrawCursor (x r1) */
    {0x3ae0d8, 0x9f6b4, NOM, NOM}, {0x3ae0dc, 0x9f6b8, NOM, NOM},  /* #16 B5: JobsMenuEquipList::Draw's hand label DrawString (x r3 = 32 + 294 hand) / after it */
    {0x3ae1a8, 0x9f79e, NOM, {{0, AREG(3)}, {-1, 0}, {-1, 0}}, 0, 0, NULL, 0x58}, {0x3ae288, 0x9f79e, NOM, {{0, AREG(3)}, {-1, 0}, {-1, 0}}, 0, 0, NULL, 0x59},  /* ... the item icon (soft-float x r3; [sp + 0x30] = 0x58 + hand: r6 holds the anchor by then, so these never matched before 12-24) */
    {0x3ae1ec, 0x9f7f6, NOM, NOM, 0, 0, NULL, 0x58}, {0x3ae2f0, 0x9f7f6, NOM, NOM, 0, 0, NULL, 0x59},  /* ... the item name DrawString (x r3) */
    {0x3ade50, 0x9f458, {{19, 4}, {20, 5}, {-1, 0}}, NOM},  /* ... TouchUp's hand index (r4 = the list, r5 = local x / 294) */
    {0x3887d4, 0x8e296, NOM, NOM}, {0x3887f8, 0x8e2b6, NOM, NOM},  /* issue #24: DrawBattleMenuEquipChange's two DrawWindow calls (x r2, y r3, w [sp], h [sp+4]) */
    {0x3887fc, 0x8e2ba, {{20, FRM(0x18)}, {-1, 0}, {-1, 0}}, NOM},  /* #16 B5: DrawBattleMenuEquipChange after its windows (this = [sp+0x18]) */  /* ... its DrawString (x r3, anchor [sp+4]) */  /* finding 9: after TopMessageDraw's DrawString (0x815a8): pop the banner translate */
    /* party x shift (owner 12-14, B61 f9d880d): home SetPlayerBasePos (r0), the step literal in MoveBasePos (r0 = 376 before the adds) and MoveActionPos (r0) */
    {0x39b700, 0x91b3c, {{8, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x391e08, 0x89f0e, {{8, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x3a3c30, 0x97628, {{9, 0}, {-1, 0}, {-1, 0}}, NOM},
    /* party row columns (owner: HP / MP cur/max, B ffd0c92): x r3, y [sp] */
    {0x38827c, 0x82260, NOM, NOM}, {0x3882b4, 0x82296, NOM, NOM}, {0x3882e8, 0x822ce, NOM, NOM}, {0x388330, 0x82312, NOM, NOM},
    {0x387a64, 0x81aa0, NOM, NOM}, {0x387a9c, 0x81ac8, NOM, NOM}, {0x387ad0, 0x81afa, NOM, NOM}, {0x387b18, 0x81b3e, NOM, NOM},  /* the action banner's DrawWindow (x r2, w [sp]; B60) */
    {0x387c00, 0x81c1c, NOM, NOM}, {0x387c7c, 0x81ca2, NOM, NOM}, {0x387cb8, 0x81cd8, NOM, NOM},  /* v0.1.5: help name window width, no MP for items */
    {0x387ec0, 0x81f02, NOM, NOM}, {0x387ef8, 0x81f3a, NOM, NOM}, {0x387f30, 0x81f66, NOM, NOM},
    {0x387f48, 0x81fc0, NOM, NOM}, {0x38778c, 0x81858, NOM, NOM}, {0x3877dc, 0x81880, NOM, NOM}, {0x387898, 0x81924, NOM, NOM}, {0x387ffc, 0x8203e, NOM, NOM},
    /* finding 15 (B): BattleScaduleWinDraw 0x82750: `this` [sp+0x50], top window x [sp+0x38] (also r2 at 0x827be), first row y [sp+0x40]
     * (set at 0x8280c), window-2 x [sp+0x38] (0x8295a), rows' y start [sp+0x58] (0x829f8); top strings / row strings share one case each
     * (the case acts on the anchor-0x11 labels / names only) */
    {0x388930, 0x827be, {{19, FRM(0x50)}, {21, FRM(0x38)}, {-1, 0}}, NOM}, {0x388958, 0x8280c, {{22, FRM(0x40)}, {-1, 0}, {-1, 0}}, NOM},
    {0x388988, 0x8281e, NOM, NOM}, {0x388988, 0x82856, NOM, NOM}, {0x388988, 0x82884, NOM, NOM}, {0x388988, 0x828b4, NOM, NOM},
    {0x388ac8, 0x8295a, {{22, FRM(0x38)}, {-1, 0}, {-1, 0}}, NOM}, {0x388af4, 0x8298a, NOM, NOM}, {0x388b24, 0x829b6, NOM, NOM}, {0x388b54, 0x829de, NOM, NOM},
    {0x388b8c, 0x829f8, {{19, FRM(0x58)}, {-1, 0}, {-1, 0}}, NOM},
    {0x388bfc, 0x82a84, NOM, NOM}, {0x388bfc, 0x82ab8, NOM, NOM}, {0x388bfc, 0x82b12, NOM, NOM}, {0x388bfc, 0x82b5c, NOM, NOM}, {0x388bfc, 0x82b96, NOM, NOM},
    /* finding 12: DrawConnectCertify 0xa495c: the choice list's MenuWidget::Draw (r0 = widget), the message DrawStringR (r2 x, r3 y, [sp] anchor) and after it */
    {0x3b5e38, 0xa4996, NOM, NOM}, {0x3b5ebc, 0xa4a1a, NOM, NOM}, {0x3b5ec0, 0xa4a1e, NOM, NOM},
    {0x38869c, 0x82660, NOM, NOM}, {0x388700, 0x826a4, NOM, NOM}, {0x388724, 0x826c0, NOM, NOM},
    {0x394034, 0x8beb0, {{19, FRM(0x18)}, {21, 4}, {-1, 0}}, NOM},
    {0x3940c4, 0x8bf14, {{19, FRM(0x18)}, {-1, 0}, {-1, 0}}, NOM, 0, 0, fix_cmdarrow},
    {0x38555c, 0x7fd3e, {{20, 5}, {19, 4}, {-1, 0}}, NOM},
    /* Lb4c / Lb5: list Draw after the rows (this = r6), TOUCH TO START (y = [sp,#0] = arg 4), tap hint (y = r3) */
    {0x3f4980, 0xcff30, NOM, NOM},  /* list Draw entry (push, this r0, gfx r1): the docked list's window */
    {0x3f4f8c, 0xd062a, {{20, 6}, {-1, 0}, {-1, 0}}, NOM},
    {0x3dbd20, 0xbe572, NOM, {{3, 4}, {1, 2}, {-1, 0}}},  /* + the string (arg 1 -> r2: the French check) */
    /* W #11 (ctrlui_w.c), P7 compact title: SetTitleSceneSelectMode's JobsMenuButton ctor (x / y / w / h = stack args, as the default map) and
     * after its label colour store (item r4); TitleSceneDraw entry, its full-screen FillRect, the title menu's MenuWidget::Draw, its pop {.., pc} */
    {0x3e0ba8, 0xc2344, NOM, NOM}, {0x3e0bbc, 0xc2350, {{22, 4}, {-1, 0}, {-1, 0}}, NOM},
    {0x3db8f4, 0xbe244, NOM, NOM}, {0x3db9c4, 0xbe2ba, NOM, NOM}, {0x3dbd4c, 0xbe5ca, NOM, NOM}, {0x3dc000, 0xbe75e, NOM, NOM},
    /* 0.9.2 TitleSceneDraw: the logo's MtxEfcCtrl::Draw(efc, gfx r1, 0) and after; the plate's FillRect(gfx, x r1, y, w r3, ..); the (C) image's and the hand's
     * DrawUVData (position vector = the 5th argument, [sp]); the copyright drawString(gc, str, x r2, y) and after */
    {0x3db9e4, 0xbe2e2, NOM, NOM}, {0x3db9e8, 0xbe2e6, NOM, NOM}, {0x3dbad8, 0xbe3ae, NOM, NOM}, {0x3dbbb4, 0xbe484, NOM, NOM},
    {0x3dbc14, 0xbe4d2, NOM, NOM}, {0x3dbc18, 0xbe4d6, NOM, NOM}, {0x3dbddc, 0xbe610, NOM, NOM},
    /* portraits: the Ability page (abilpage.c): MoveWidget and its end; AbilityFunc's list keys, their answer, the scroll to them; DrawAbility 0xe2e00: windows,
     * the slots' frames (x r3) and texts, their hand, the call after them, the list's loop (`cmp r1, r0`; first row r0), its two texts, its hand, the
     * window at the bottom; DrawMemberInfoSub's figure (the member [sp + 0x14]) and ailment signs (the status word's address [sp + 0x2c]) */
    {0x3fa9d4, 0xd49ac, NOM, NOM}, {0x3fadfc, 0xd4e90, NOM, NOM},
    {0x3fdf2c, 0xd7704, NOM, NOM}, {0x3fdf38, 0xd7708, NOM, NOM}, {0x3fdf78, 0xd773e, {{9, 3}, {-1, 0}, {-1, 0}}, NOM},
    {0x40b85c, 0xe2e76, NOM, NOM}, {0x40b8c8, 0xe2eb0, NOM, {{1, 3}, {-1, 0}, {-1, 0}}}, {0x40b934, 0xe2eee, NOM, NOM}, {0x40b98c, 0xe2f2c, NOM, NOM},
    {0x40b9a0, 0xe2f34, NOM, NOM}, {0x40bb70, 0xe302a, {{28, 1}, {19, 0}, {-1, 0}}, NOM}, {0x40bb0c, 0xe308c, NOM, NOM}, {0x40bbbc, 0xe30ae, NOM, NOM},
    {0x40bb28, 0xe30c0, {{28, 1}, {8, 0}, {-1, 0}}, NOM}, {0x40bc14, 0xe3104, NOM, NOM}, {0x40bde0, 0xe32b0, NOM, NOM}, {0x40bf40, 0xe335e, NOM, NOM},
    {0x40c000, 0xe338a, NOM, NOM}, {0x40c028, 0xe33b8, NOM, NOM},
    {0x3efa90, 0xcc980, {{20, FRM(0x14)}, {-1, 0}, {-1, 0}}, NOM}, {0x3efb28, 0xcca0e, {{20, FRM(0x2c)}, {-1, 0}, {-1, 0}}, NOM},
    /* portraits: the Equipment page (equippage.c), DrawEquip 0xe48f4: DrawWidget; name, job and figure (the member [sp + 0x5c]); the stats' labels and values; a
     * slot's label and item; its hand, the pale one; a stat's arrow (its record [sp + 0x74]; x r3, y [sp], alpha [sp + 0xc]), colour, new value; count and name */
    {0x40dc14, 0xe4992, NOM, NOM}, {0x40dc7c, 0xe49e0, {{21, FRM(0x5c)}, {-1, 0}, {-1, 0}}, NOM}, {0x40dcb0, 0xe4a1a, NOM, NOM}, {0x40df40, 0xe4bdc, NOM, NOM},
    {0x40dec4, 0xe4b5e, NOM, NOM}, {0x40def4, 0xe4b88, NOM, NOM}, {0x40e014, 0xe4c9a, NOM, NOM}, {0x40e10c, 0xe4d9c, NOM, NOM},
    {0x40e24c, 0xe4eb8, {{21, FRM(0x74)}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {5, 7}}}, {0x40e25c, 0xe4ec2, NOM, NOM},
    {0x40e29c, 0xe4ef0, {{21, FRM(0x74)}, {-1, 0}, {-1, 0}}, NOM}, {0x40e46c, 0xe5142, NOM, NOM}, {0x40e48c, 0xe519a, NOM, NOM}, {0x40e490, 0xe519e, NOM, NOM},
    /* portraits: the Magic page (magicpage.c), DrawMagic 0xe3fec: DrawWidget, `state <= 1` (r0), the spells' second window, after a name, `state == 0` (r0), the kinds'
     * view, the help text; DrawMagicHelp 0xe7384: name, kind and level, a fusion's two, the cost's label (the spell's record [sp + 0x30]), the cost, the description;
     * DrawMemberInfoSub2's figure (the member [sp + 0x14]) and ailment signs (the status word's address [sp + 0x2c]) */
    {0x3ff6cc, 0xd9106, NOM, NOM},  /* MagicFunc 0xd8bc8: KeyTrigger(gc, X or Left or Right) of the target step */
    {0x40d028, 0xe40b2, NOM, NOM}, {0x40d034, 0xe40b8, {{8, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x40d0fc, 0xe4126, NOM, NOM}, {0x40d338, 0xe4354, NOM, NOM},
    {0x40d3bc, 0xe43ac, {{8, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x40d710, 0xe4590, NOM, NOM}, {0x40da68, 0xe4832, NOM, NOM},
    {0x410d8c, 0xe7402, NOM, NOM}, {0x410ef0, 0xe7518, NOM, NOM}, {0x410e70, 0xe74cc, NOM, NOM}, {0x410e98, 0xe74ec, NOM, NOM},
    {0x410f68, 0xe7596, {{21, FRM(0x30)}, {-1, 0}, {-1, 0}}, NOM}, {0x410f90, 0xe75c4, NOM, NOM}, {0x410fb0, 0xe75e0, NOM, NOM},
    {0x3efdcc, 0xccb94, {{20, FRM(0x14)}, {-1, 0}, {-1, 0}}, NOM}, {0x3efe64, 0xccc22, {{20, FRM(0x2c)}, {-1, 0}, {-1, 0}}, NOM},
    /* W #11 P2: s_ListRowCountAdj (0x28c6e4) per page: MenuClass::ResetWidget / DrawAbility / DrawItem / DrawMagic / DrawEquip entries (this = r0)
     * and their pop {r4-r7, pc} exits (1.1.3 has no tail calls there; ResetWidget runs to 0xd612c, past its symbol's size) */
    {0x3fae04, 0xd4f80, NOM, NOM}, {0x40b7c4, 0xe2e00, NOM, NOM}, {0x40c080, 0xe3460, NOM, NOM}, {0x40cf48, 0xe3fec, NOM, NOM}, {0x40db44, 0xe48f4, NOM, NOM},
    {0x4062a8, 0xdeb64, NOM, NOM},  /* MenuClass::DrawWidget's bl DrawScrollBar (gfx r1, x = arg 6 = [sp+8]) */
    /* W #11 second pass, shop buy (DrawShopItemBuy 0xe0888: row r5, `cmp r5, #6` 0xe0ae6, loop top 0xe0996; DrawString 0xe0a4e,
     * DrawIcon 0xe0a9c (soft-float, y = [sp]), DrawValueString 0xe0ab4, DrawCursor 0xe0ada) and sell (DrawShopItemSeal 0xe11f0:
     * `cmp r3, r2` 0xe145a with r2 = columns x 6; DrawIcon 0xe13a8, DrawString 0xe13fc, DrawValueString 0xe141c, DrawCursor 0xe1448) */
    {0x408768, 0xe0888, NOM, NOM}, {0x4088b0, 0xe0ae6, {{19, 5}, {-1, 0}, {-1, 0}}, NOM}, {0x4088b8, 0xe0996, {{19, 5}, {-1, 0}, {-1, 0}}, NOM},
    {0x4089b0, 0xe0a4e, NOM, NOM}, {0x4089e0, 0xe0a9c, NOM, {{1, 4}, {-1, 0}, {-1, 0}}}, {0x408a00, 0xe0ab4, NOM, NOM}, {0x408a2c, 0xe0ada, NOM, NOM},
    /* Help's column list (DrawHelpColumn 0xde434: row r0 at `cmp r0, #8` 0xde5ac, stored at the loop top 0xde4f0; row text DrawLayoutData
     * 0xde580, dy r3; the row mark 0xde5a2 is part 1's row above) */
    {0x405abc, 0xde434, NOM, NOM}, {0x405bd4, 0xde5ac, {{28, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x405bdc, 0xde4f0, {{28, 0}, {-1, 0}, {-1, 0}}, NOM}, {0x405c8c, 0xde580, NOM, NOM},
    {0x409214, 0xe11f0, NOM, NOM}, {0x4092e8, 0xe145a, {{11, 2}, {-1, 0}, {-1, 0}}, NOM},
    /* W v0.1.5 main-menu party rows (owner: job + JLV / AP in the middle, HP / MP always): GameClass::DrawMemberInfo's mode test (`cmp r0, #0`
     * 0xcc5b8: mode r0 = [sp+0x28], member [sp+0x1c], dx [sp+0x40], dy r4) and the join after both blocks (0xcc69e) */
    {0x3ef4c0, 0xcc5b8, {{19, FRM(0x1c)}, {20, FRM(0x40)}, {21, 4}, {24, 0}}, NOM}, {0x3ef6b8, 0xcc69e, NOM, NOM},
    /* finding 8: DrawStringMultiLine after the block measure: y [sp+0x28], wrap width [sp+0x14], x r4, line anchor 8 | a [sp+0x20]
     * (1.2.0: w19, w25, w20, w23); the height is read by the case at [sp+0x30] (1.2.0 [sp]) */
    {0x3e88c8, 0xc7936, {{19, FRM(0x28)}, {25, FRM(0x14)}, {20, 4}, {23, FRM(0x20)}}, NOM},
    {0x409a20, 0xe1856, NOM, NOM},  /* DrawItemDetail's DrawWindow (B75) */
    {0x3e8400, 0xc75d2, NOM, NOM},  /* DrawLayoutData's DrawWindow (#16 U1: w on the stack) */
    {0x40db14, 0xe4876, NOM, NOM}, {0x40db18, 0xe487a, NOM, NOM},  /* DrawMagic's title (finding 14) */
    {0x407fc4, 0xe028c, NOM, NOM}, {0x407fc8, 0xe0290, NOM, NOM},  /* DrawShopBg's shop name (finding 14) */
    {0x3ac788, 0x9e1e2, NOM, NOM}, {0x3ac78c, 0x9e1e6, NOM, NOM},  /* JobsMenuButton label DrawString (finding 18) */
    {0x3dc124, 0xbe888, NOM, NOM, SKIP}, {0x3dc180, 0xbe8f0, NOM, NOM, SKIP}, {0x3dc1a0, 0xbe914, NOM, NOM}, {0x3dc1a4, 0xbe918, NOM, NOM}, {0x3dc20c, 0xbe96e, NOM, NOM},  /* DialogDraw (finding 18b, N1; 0.9.3: its arrow) */
    {0x3e8900, 0xc7974, NOM, NOM}, {0x3e8904, 0xc7978, NOM, NOM},  /* its per-line DrawString and after it */
    {0x409454, 0xe13a8, NOM, {{1, 4}, {-1, 0}, {-1, 0}}}, {0x4094b0, 0xe13fc, NOM, NOM}, {0x4094d4, 0xe141c, NOM, NOM}, {0x40950c, 0xe1448, NOM, NOM},
    {0x3fc0cc, 0xd5ebe, NOM, NOM}, {0x40c078, 0xe33e4, NOM, NOM}, {0x40ce34, 0xe3ea8, NOM, NOM}, {0x40db40, 0xe4894, NOM, NOM}, {0x40e7cc, 0xe5388, NOM, NOM},
    {0x40a310, 0xe1de8, NOM, NOM},
    {0x3f50b8, 0xd0794, {{20, FRM(0x54)}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {5, 7}}},  /* soft floats: x r3, y [sp]; alpha [sp + 0xc] */
    {0x3f5118, 0xd07f4, {{20, FRM(0x54)}, {-1, 0}, {-1, 0}}, {{0, AREG(3)}, {1, 4}, {5, 7}}},
    {0x388368, 0x8234a, NOM, {{0, AREG(3)}, {1, 4}, {-1, 0}}},  /* + the status icons: float y = [sp] */
    {0x388048, 0x825dc, NOM, NOM}, {0x38804c, 0x825e0, NOM, NOM}, {0x387b30, 0x81b56, NOM, NOM}, {0x387b34, 0x81b5a, NOM, NOM},  /* DrawPlayerMagicStatusIcon's calls */
    {0x38781c, 0x81b7e, NOM, NOM}, {0x387820, 0x81b82, NOM, NOM},  /* target select's DrawPlayerErrorStatus2Msg call */
    {0x3884e4, 0x824c6, NOM, NOM}, {0x388520, 0x824f8, NOM, NOM}, {0x3885bc, 0x82578, NOM, NOM}, {0x388614, 0x825c8, NOM, NOM},
    {0x3971e8, 0x8e944, {{21, 5}, {-1, 0}, {-1, 0}}, NOM},
    /* MtxTouchPanel::SetTouchRect entry (this r0, x r1, y r2, w r3, h [sp,#0]; soft-float): the case's float args 0..3. The pc is enhance113's hk_touchrect
     * (one hook per pc): it calls cui113_pre_at after its widescreen edit, the 1.2.0 order (rt_enhance_pre before rt_ctrlui_pre) */
    {0x37f984, 0x7be7e, NOM, {{0, 1}, {1, 2}, {2, 3}, {3, 4}}},
    /* MenuClass::NameInputFunc state 0 at `cmp r0,#0` after `ldrb r0,[GetTouchInfo()+0x10]` (B48 item 16, B51): the case's w8 = r0 (one fake touch opens the box) */
    {0x401d8c, 0xdb424, {{8, 0}, {-1, 0}, {-1, 0}}, NOM},
};
/* 0x8bf14 (AddItem of the arrows) runs twice per command build; the R arrow is the second pass (r1 == *(BC+0x6420), BC = [sp+0x18]) */
static int fix_cmdarrow(g32 *c) { uint64_t bc = gld32(c->r[13] + 0x18); return bc && c->r[1] == (uint32_t)cui_rd_ptr(bc + cui_off(CUI_BATTLE_6E60)); }
/* the case computes h = w21 + both caps' h; 1.1.3 holds the total ([sp+0xbc]) already: w21 (reg 21 -> vreg0) = total - caps */
static int fix_scrollbar(g32 *c) {
    uint32_t sp = c->r[13];
    int32_t capa = cui_rd16(cui_rd_ptr(sp + 0x68) + cui_off(CUI_CAP_8)), capb = cui_rd16(cui_rd_ptr(sp + 0x54) + cui_off(CUI_CAP_8));
    g_cui_vreg[0] = (uint32_t)((int32_t)gld32(sp + 0xbc) - (int16_t)capa - (int16_t)capb);
    return 1;  /* run the row (fix() returning 0 skips it; this was missing: an undefined return could skip the scroll bar at random) */
}
/* x8 = the string table *(GameClass + 0x488a4) (Buy / Sell strings = slots 0x320 / 0x324 = CUI_SHOPBG_640 / 648); GameClass = **[sp+0x44] (e0422-e0426) */
static int fix_shoptab(g32 *c) { uint64_t gc = cui_rd_ptr(cui_rd_ptr(cui_rd_ptr(c->r[13] + 0x44)));
    g_cui_vreg[0] = (uint32_t)cui_rd_ptr(gc + cui_off(CUI_GAME_4DE00)); return g_cui_vreg[0] != 0; }  /* 0 = table not loaded: row skipped */
static int hk_pre(g32 *c, gaddr pc, void *user) {
    uint32_t pc113 = (uint32_t)(uintptr_t)user;
    if (!g_on && pc113 != 0xc2344) return G32_HOOK_CONTINUE;  /* (the title menu's entries: in every look, as 1.2.0's TITLE_PRE) */
    int jump = 0;
    for (unsigned i = 0; i < sizeof k_pre / sizeof k_pre[0]; i++) {
        const pre_site_t *s = &k_pre[i];
        if (s->pc113 != pc113 || (s->when_r1 && c->r[1] != s->when_r1) || (s->when_sp30 && gld32(c->r[13] + 0x30) != s->when_sp30) || (s->when_r6 && c->r[6] != s->when_r6)) continue;
        memset(g_cui_regmap, 0, sizeof g_cui_regmap);
        memset(g_cui_argmap, 0, sizeof g_cui_argmap);
        for (int k = 0; k < 4; k++) {
            if (s->reg[k][0] >= 0 && (s->reg[k][0] | s->reg[k][1])) g_cui_regmap[s->reg[k][0]] = (int8_t)(s->reg[k][1] + 1);
            if (s->arg[k][0] >= 0 && (s->arg[k][0] | s->arg[k][1])) g_cui_argmap[s->arg[k][0]] = (int8_t)(s->arg[k][1] + 1);  /* {0, 0} = identity = end (rows written with 3 pairs zero-fill the 4th) */
        }
        if (s->fix && !s->fix(c)) { memset(g_cui_regmap, 0, sizeof g_cui_regmap); memset(g_cui_argmap, 0, sizeof g_cui_argmap); continue; }
        uint32_t r2 = c->r[2];
        if (s->skip) c->r[2] = 0x12345678u;  /* sentinel: the case's "x = -2000" lands here */
        rt_ctrlui_pre113(c, s->off120);
        if (s->skip) { if (c->r[2] == (uint32_t)-2000) jump = 1; c->r[2] = r2; }
        memset(g_cui_regmap, 0, sizeof g_cui_regmap);
        memset(g_cui_argmap, 0, sizeof g_cui_argmap);
    }
    if (jump) { c->r[15] = (uint32_t)pc + 4; return G32_HOOK_JUMP; }  /* past the 4-byte Thumb bl */
    return G32_HOOK_CONTINUE;
}
extern int g_enh113_touchrect, g_enh113_wmpanel, g_fit113_magic;  /* + B69: hk_wm_panel owns 0xe66cc (widescreen on) */  /* enhance113.c: its hk_touchrect owns 0x7be7e (widescreen on); else the k_pre loop hooks it */
/* a k_pre row whose pc another module's hook owns (one hook per pc): that hook calls this */
void cui113_pre_at(g32 *c, uint32_t pc113) { hk_pre(c, IMG32(pc113), (void *)(uintptr_t)pc113); }
/* placeholders for the hook helpers of later Lb steps (sites, guest calls from a case, gfx matrix): logged once, no effect */
static void cui_later(const char *what) { static int n; if (n++ < 8) g32_log("cui: %s not implemented on 1.1.3 yet (a later Lb step)\n", what); }
uint64_t cui_site(int id) { (void)id; return 0; }  /* return-address sites: the nested g32_call has its own return address */
/* guest functions the cases call through cui_hook_invoke: arguments as the case set them (r0..r3, then the stack words from [sp]) */
void cui_hook_invoke(cui_hook_t c, int hf) {
    uint32_t a[9], sp = c->r[13];
    for (int i = 0; i < 4; i++) a[i] = c->r[i];
    for (int i = 0; i < 5; i++) a[4 + i] = gld32(sp + 4u * (uint32_t)i);
    if (hf == CUI_HF_ADD_WIDGET) g32_call(c, IMG32(0x10628c) | 1u, 7, a);  /* MenuClass::AddWidget(menu, id, x, y, w, h, type) via its thunk (B50) */
    else if (hf == CUI_HF_FILL_RECT) { a[8] = a[7]; g32_call(c, IMG32(0x104a6c) | 1u, 9, a); }  /* FillRect(gfx, x, y, w, h, c1, c2, c3, c4): the cases pass 3 colours, the 4th = the 3rd */
    else if (hf == CUI_HF_NEW) c->r[0] = g32_call(c, IMG32(0x10012c) | 1u, 1, a);  /* operator new(size): the pointer in r0 */
    else if (hf == CUI_HF_BUTTON_CTOR) g32_call(c, IMG32(0x10106c) | 1u, 9, a);  /* JobsMenuButton ctor(this, 3, 7, -1, [sp] str, x, y, w, h) */
    else if (hf == CUI_HF_ADD_ITEM) g32_call(c, IMG32(0x10108c) | 1u, 2, a);  /* AddItem(menu, item) */
    else if (hf == CUI_HF_DRAW_ENEMY_PARAM) g32_call(c, IMG32(0x8262d), 2, a);  /* DrawEnemyParamWindow(BC, gfx) */
    else if (hf == CUI_HF_RESET_SCISSOR) g32_call(c, IMG32(0x102ddc) | 1u, 1, a);  /* MtxGraphics3D::ResetScissor(gfx) thunk (B49) */
    else if (hf == CUI_HF_DRAW_WINDOW) g32_call(c, IMG32(0xc2c11), 7, a);  /* GameClass::DrawWindow(this, gfx, x, y, w, h, style) */
    else if (hf == CUI_HF_SET_BTL_CMD) g32_call(c, IMG32(0x8bd49), 1, a);  /* BattleClass::SetBtlPlayerCommand(BC) (TSV) */
    else if (hf == CUI_HF_INIT_TARGET) g32_call(c, IMG32(0x8e6a5), 2, a);  /* BattleClass::InitTargetCursor(BC, group) (B47 row 11) */
    else cui_later("cui_hook_invoke");
}
/* MtxGraphics3D::PushMatrix 0x725a1 (gfx) / Translate 0x72679 (gfx, x, y, z: soft-float r1..r3) / PopMatrix 0x725dd (gfx); g32_call restores the registers */
static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
void cui_gfx_matrix(cui_hook_t c, uint64_t gfx, int op, float tx) { (void)tx; uint32_t a[4] = {(uint32_t)gfx, 0, 0, 0}; g32_call(c, IMG32(op == 0 ? 0x725a1 : 0x725dd), 1, a); }
void cui_gfx_scale(cui_hook_t c, uint64_t gfx, float sx, float sy) { uint32_t a[5] = {(uint32_t)gfx, fb(sx), fb(sy), fb(1.0f), fb(1.0f)}; g32_call(c, IMG32(0x72711), 5, a); }  /* MtxGraphics3D::Scale 0x72710 (thumb; w on the stack) */
void cui_gfx_translate(cui_hook_t c, uint64_t gfx, float tx, float ty) { uint32_t a[4] = {(uint32_t)gfx, fb(tx), fb(ty), 0}; g32_call(c, IMG32(0x72679), 4, a); }
void *cui_cur_hook(void) { return proto_ctx(); }
int g_band_nobleed;

/* controller_ui off -> on at run time (F1 menu): the hooks are installed on the first switch-on, never at start when it is off; the
 * blocks the JIT already translated are invalidated so they pick the hooks up. Later switches only flip g_on (the hooks check it). */
static int g_installed;
static void install_hooks(void) {
    if (g_installed) return;
    g_installed = 1;
    g32_hook_observe(IMG32(0xaee8f), hk_selectapply, NULL, "MoveMessageSelect after Update (padui B)");
    g32_hook_call(IMG32(0xbc0b7), hk_handdraw, NULL, "GameClass::MainDraw after DialogDraw (padui hand)");
    g32_hook_call(IMG32(0xd062b), hk_listhand, NULL, "JobsMenuListControl::Draw hand test (padui list hand)");
    g32_hook_call(IMG32(0xd2e81), hk_cfg_id, NULL, "InitMenuItemCtrl config label id (padui)");
    g32_hook_call(IMG32(0xd2ecf), hk_cfg_labely, NULL, "InitMenuItemCtrl config label y (padui)");
    g32_hook_call(IMG32(0xd2f1f), hk_cfg_framey, NULL, "InitMenuItemCtrl config value frame y (padui)");
    g32_hook_call(IMG32(0xd3339), hk_cfg_group, NULL, "InitMenuItemCtrl config option group start (padui)");
    g32_hook_call(IMG32(0xd33ad), hk_cfg_opty, NULL, "InitMenuItemCtrl config option y (padui)");
    for (unsigned i = 0; i < sizeof k_look / sizeof k_look[0]; i++) {
        if (k_look[i].off120 == 0x3776b8) continue;  /* enhance113.c hk_particles calls it */
        g32_hook_call(IMG32(k_look[i].fn113), hk_look, (void *)(uintptr_t)k_look[i].off120, k_look[i].name);
        g32_invalidate(IMG32(k_look[i].fn113) & ~1u, 4);
    }
    for (unsigned i = 0; i < sizeof k_pre / sizeof k_pre[0]; i++) {
        unsigned j = 0;
        while (j < i && k_pre[j].pc113 != k_pre[i].pc113) j++;
        if (j < i || k_pre[i].pc113 == 0xc2344 || k_pre[i].pc113 == 0xd062a || k_pre[i].pc113 == 0xcff30 || (k_pre[i].pc113 == 0xe66cc && g_enh113_wmpanel) || (k_pre[i].pc113 == 0xe4770 && g_fit113_magic) || (k_pre[i].pc113 == 0x7be7e && g_enh113_touchrect)) continue;  /* rows sharing a pc: one hook; 0xd062a is hk_listhand's, 0x7be7e enhance113's hk_touchrect */
        g32_hook_call(IMG32(k_pre[i].pc113 | 1u), hk_pre, (void *)(uintptr_t)k_pre[i].pc113, "ctrlui look (mid-function site)");
        g32_invalidate(IMG32(k_pre[i].pc113) & ~1u, 4);
    }
    static const uint32_t at[] = {0xaee8f, 0xbc0b7, 0xd062b, 0xd2e81, 0xd2ecf, 0xd2f1f, 0xd3339, 0xd33ad};
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) g32_invalidate(IMG32(at[i]) & ~1u, 4);
    g32_log("controller ui: padui hooks installed (controller_ui=%d)\n", g_settings.controller_ui);
}
void cui113_install(void) {
    g32_hook_observe(IMG32(0xe90ed), hk_menuwidget, NULL, "MenuWidget::Update (padui)");  /* padui core: always (item A) */
    padui_touch = proto_touch_padui;  /* padui's 640x384 -> surface px conversion (to_surface) feeds it; F1 Large: no second mapping */
    g_on = g_settings.controller_ui != CTRLUI_OFF;
    if (g_on) install_hooks();
    g32_hook_call(IMG32(0xc2345), hk_pre, (void *)(uintptr_t)0xc2344, "SetTitleSceneSelectMode: the title menu's entries");  /* in every look: "Dimensional Rifts" */
}
/* every host frame (main thread, not inside a guest call): follow the live setting */
int ctrlui_off_pad_on(void);
static void cui113_poll(void) {
    /* #15: off + a pad in use (ctrlui.c); a two-finger cancel's hidden pad; ctrlui_active: a battle held in the controller look by "Buttons in battle = All"
     * keeps its hooks to its end, also when the setting is changed in it (1.2.0: g_forced in hooks_on; B's review 12-24) */
    int want = g_settings.controller_ui != CTRLUI_OFF || ctrlui_off_pad_on() || ctrlui_pad_hidden() || ctrlui_host_pad_on() || ctrlui_battle_all_on() || ctrlui_active()
        || equipask_page()  /* its question comes in every look (equipask.c) */
        || ctrlui_own_map_on();  /* the host's Map button stands for the game's own on the world map, which must not be drawn then (host/mapbtn.c) */
    if (want == g_on) return;
    if (want) install_hooks();
    else padui_release_all();
    g_on = want;
    g32_log("controller ui: %s at run time\n", want ? "on" : "off");
}

/* padui_tick; padui_frame + the FFD_LOG_PAD=1 target count (on change, and every 120 frames) */
int padui_ntargets(void);
void cui113_tick(void) { padui_tick(); }
void cui113_frame(void) {
    cui113_poll();  /* between renders, outside the JIT's Run: the cache invalidation is immediate */
    g_hook_frame++;
    padui_frame();
    static int logpad = -1, last = -1;
    if (logpad < 0) logpad = getenv("FFD_LOG_PAD") != NULL;
    if (logpad) {
        int n = padui_ntargets();
        if (n != last || g_hook_frame % 120 == 0) { g32_log("padui: frame %d targets %d\n", g_hook_frame, n); last = n; }
    }
}

/* the real canvas size (window pixels), from proto_boot / proto_size */
void cui113_surface(int w, int h) { padui_surface(w, h); }
