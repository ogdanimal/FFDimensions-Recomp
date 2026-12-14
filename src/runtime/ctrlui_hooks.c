/* Controller UI step 2a (docs/NOTES.md, docs/CONTROLLER-UI.md): hide the touch-only furniture of the field and the title while
 * ctrlui_active(). Hide = skip the draw only; hit tests and the items' visible byte are never touched (B31 Q2/Q6/Q8).
 * The generator emits `if (g_cui_on && rt_ctrlui(c, off)) return;` / `if (g_cui_on) rt_ctrlui_pre(c, addr);` (CTRLUI_HOOKS, CTRLUI_PRE);
 * g_cui_on is 0 with controller_ui=off, so the default game path is unchanged. */
#include "runtime.h"
#include "cui_eng.h"
#include "wsaxis.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef FFD_V113  /* 1.1.3: the same cases, a g32 call hook per address (cui_eng113.c); ffd_rt.h declares the 1.2.0 ctx_t signatures */
#define rt_ctrlui rt_ctrlui113
#define rt_ctrlui_pre rt_ctrlui_pre113
#endif
#define O(id) cui_off(id)  /* struct offset of a named id (cui_eng.h) */
#ifdef FFD_V113
int ctrlui_w_pre113(cui_hook_t c, uint64_t addr);
#define ctrlui_w_pre ctrlui_w_pre113
#else
int ctrlui_w_pre(cui_hook_t c, uint64_t addr);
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
/* owner 12-13 night (the FF6 Pixel Remaster layout): the band sits BAND_LIFT units off the bottom edge (also clears the RP5's
 * game-assistant strip, 54 px of 1080); the battlefield itself is not moved (bar_up, 0 with no prompt bar) */
#define BAND_LIFT 20
static int band_up(void) { return bar_up() + BAND_LIFT; }
#define BAND_UP band_up()
#define BAND_Y (275 - band_up())
/* order B (owner 12-11): below 5:3 the battle UI sits flush with the bottom edge, dy lower. The window draws (party / enemy / target mode)
 * run inside BattleDraw's translate by dy (enhance.c / enhance113.c), so they keep BAND_Y; widget items (docked list, name tab, L / R
 * arrows) are not translated and take BAND_YI. */
#define BAND_YI (BAND_Y + cui_ws_dy())
/* owner 12-13 night (FF6 Pixel Remaster layout): [command][enemy][party] side by side across the band. The command slot (CMD_W, band left) is
 * empty while waiting; the enemy window takes what the party window (PARTY_W: name .. status columns, 360 + margins) leaves */
#define CMD_W 124  /* owner 12-14: "Black Magic" at full size: labels left-aligned after the hand (textfit), ~82 units of room */
#define ENEMY_W 140  /* owner 12-13 night ("even out the spacing"): the enemy window keeps 140, the party window gets the rest (404 .. 440) */
static int band_left(void) { return -cui_ws_dx() + 4; }
static void band_rects(int *el, int *ew, int *pl, int *pw) {
    int dx = cui_ws_dx(), avail = 624 + 2 * dx;
    *el = band_left() + CMD_W + 4;
    *pw = avail - CMD_W - 4 - ENEMY_W - 4;
    if (*pw < 396) *pw = 396;  /* 4:3: the columns need ~340 + gaps; the enemy window gets ~96 there */
    if (*pw > 440) *pw = 440;
    *ew = avail - CMD_W - 4 - *pw - 4;
    *pl = *el + *ew + 4;
}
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
    cui_wrf(list + O(CUI_ITEM_28), (float)cl); cui_wrf(list + O(CUI_ITEM_2C), (float)BAND_YI);
    cui_wrf(list + O(CUI_ITEM_30), (float)cw); cui_wrf(list + O(CUI_ITEM_34), (float)(n * pitch + 4));  /* one row per party row (the band is above the prompt bar); the window (109 high) is drawn at the list's Draw entry */
    cui_wrf(list + O(CUI_ITEM_D0), (float)cw); cui_wrf(list + O(CUI_ITEM_D8), (float)cw * 0.5f);
    cui_wrf(list + O(CUI_ITEM_D4), (float)pitch); cui_wrf(list + O(CUI_ITEM_DC), (float)pitch * 0.5f);
    cui_wr32(list + O(CUI_ITEM_AC), 0);  /* no list frame of its own */
    g_dock_list = list;
}
static void dock_list(uint64_t list) { dock_list_at(list, band_left(), CMD_W); }  /* the command list: the band's left slot */
static void dock_target(uint64_t list) { int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw); dock_list_at(list, el, ew); }  /* the target list: over the enemy window */

/* FieldClass = GameClass + 0x350d0 (GameClass = *g_myApplet, as enhance.c / padui.c) */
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
    cui_wr8(lab, 'M'); cui_wr8(lab + 1, 'P'); cui_wr8(lab + 2, 0);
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
    if (k == 1) { pr_text(c, "HP", n + o[PR_HPL], y, 0); pr_text(c, "MP", n + o[PR_MPL], y, 0); }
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

/* a tap (window pixels) on the battlefield as last drawn: the game hit-tests fighters at their unshifted place, so a tap above the band moves down
 * by the shift the last frame was drawn with (not the current mode: in auto the tap itself flips to the touch look before the game reads it) */
float rt_battle_tap_y(float y) {
    uint64_t f = field_class();
    if (!g_field_shift || !f || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return y;
    int dw = 0, dh = 0;
    cui_window_size(&dw, &dh);
    if (dw <= 0 || dh <= 0) return y;
    float W = 640.0f + 2.0f * (float)cui_ws_dx(), sx = (float)dw / W, sy = (float)dh / 384.0f, sc = sx < sy ? sx : sy, oy = ((float)dh - 384.0f * sc) * 0.5f;
    float band_top = oy + (float)(275 - g_field_shift) * sc;
    return y < band_top ? y + (float)g_field_shift * sc : y;
}

/* issue #6: scroll the target pick's member list (the JobsMenuItemListControl in widget w; +0x54 = its y scroll, 0 at the top, negative
 * further down, as padui.c itemlist_show) so the row of the pad's cursor is in view; once per cursor move, so a touch drag still scrolls */
static uint64_t tgt_show(uint64_t w, int cur) {  /* returns the cursor's row */
    static uint64_t last_w;
    static int last_cur = -1;
    int moved = w != last_w || cur != last_cur;
    last_w = w;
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

int rt_ctrlui(cui_hook_t c, uint64_t off) {
    if (!ctrlui_active()) return 0;
    uint64_t item = cui_hook_arg(c, 0), f = field_class();
    if (!f || !item) return 0;
    switch (off) {
    case 0x4187e4:  /* #11 P4: JobsMenuScrollBar::Draw (item x0): in a battle the fat drag bar beside the skill / item list is not drawn; the list's own
                     * small blinking arrows (+0xb0, set where its pitch is halved) show that it scrolls. Touch drags on the bar's rect still work */
        return cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 4;
    case 0x4138e4:  /* MenuWidget::Draw: step 2c, the battle drawer widget (BattleClass = GameClass + 0x44d80, widget at +0x6e38), only in a battle */
        { uint64_t gc = f - O(CUI_GAME_FIELD);
          if ((cui_rd32(gc + O(CUI_GAME_175F8)) == 4 && item == cui_rd_ptr(gc + O(CUI_GAME_BATTLE) + O(CUI_BATTLE_6E38))) || padui_config_tab(item)) return 1;  /* + step 6h config page tabs */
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
        if (item == cui_rd_ptr(f + O(CUI_FIELD_FBE8)) || item == cui_rd_ptr(f + O(CUI_FIELD_FBF0)) || btl_hidden_pill(item) || padui_worldmap_back(item) || padui_config_tab(item))  /* + step 6g world-map Back, 6h config tabs */
            return 1;
        /* owner 12-11: the field's script button 0 (AddScriptButton id 0 | 0x10000, event op 0xa0: Embark sysmsg 488 / Disembark 484, the only
         * texts it has in all 16 scenarios) is hidden as the Menu button; X taps it (padui field_tap), the Controls page lists it */
        { uint32_t id = cui_rd32(item + O(CUI_ITEM_8));  /* + script button 1 (0x10001, sysmsg 489 Map, the world-map viewer; R taps it) */
          if ((id == 0x10000 || id == 0x10001) && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) == 3) return 1; }
        /* walk batch A (W2 / W13 / W15): frameless buttons. The draw runs with type (+0xa4) 0, which draws no frame / pill / line and the
         * label at full alpha (the switch's default), then the type is put back; hit rects and states are untouched. */
        static int inside;
        if (!inside) padui_config_row(c, item);  /* gap step: config option values re-spaced (controller mode) / put back (off) */
        if (inside || !padui_frameless_button(item)) return 0;
        uint32_t type = cui_rd32(item + O(CUI_ITEM_A4)), zero = 0;
        uint8_t cur = cui_rd8(item + O(CUI_ITEM_B4)), nocur = 0;
        uint64_t lr64 = cui_hook_lr(c);
        cui_wr32(item + O(CUI_ITEM_A4), (int32_t)zero);
        if (type == 5) cui_wr8(item + O(CUI_ITEM_B4), nocur);  /* walk W1: the name column's hand never followed the pad (touch only): one hand, on the party rows (0x3ae7fc) */
        inside = 1;
        cui_hook_call_orig(c, off);
        inside = 0;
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
     * (GameClass::DrawBtlIconAnime; x1 = gfx) and the target hand (DrawTargetCursor, GameClass+0x172f8 gfx) are
     * drawn through a translate; the background by the CTRLUI_PRE pair around BattleDraw's DrawBtlBg call. The top message / screen flashes stay. */
    case 0x37ba38: case 0x3776b8: case 0x386f3c: case 0x3f3a04: case 0x397850: {
        static int inside;
        int up = band_up();
        if (inside || !up || cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_175F8)) != 4) return 0;
        uint64_t gfx = off == 0x397850 ? cui_rd_ptr(f - O(CUI_GAME_FIELD) + O(CUI_GAME_172F8)) : cui_hook_arg(c, 1), lr = cui_hook_lr(c);  /* DrawTargetCursor(battle, i, j): the game's gfx */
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
static void battle_flip_rebuild(cui_hook_t c) {
    int a = ctrlui_active();
    if (g_flip_last >= 0 && a != g_flip_last) g_cmd_stale = g_tgt_stale = 1;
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
static int bl_find(uint64_t l) { for (int i = 0; i < 8; i++) if (g_bl[i].l == l) return i; return -1; }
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
    float w = (float)(624 + 2 * dx), cols = o[BL_D0] > 1.0f ? (float)(int)(o[BL_W] / o[BL_D0] + 0.5f) : 2.0f, p = o[BL_D4] * 0.5f;
    if (cols < 1.0f) cols = 1.0f;
    (void)w; (void)cols;  /* the game's own x / width / cell width stay (wider cells pushed the text away from the hand) */
    cui_wrf(l + O(CUI_ITEM_28), o[BL_X] + (float)(band_left() + dx)); cui_wrf(l + O(CUI_ITEM_2C), (float)BAND_YI);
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
#define HELP_H 30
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
static int party_k(void);
/* owner 12-14 / B c64e3c5: the auto look flipped mid-battle: move the party by the difference while nobody moves (every object's moving byte
 * 0); home int, the object's home, current, move start and target x (floats) all get d, so a member standing forward stays forward */
static void party_flip(void) {
    int want = ctrlui_active() ? party_k() : 0, d = want - g_party_k;
    if (!d || !g_party_n) return;
    for (int i = 0; i < g_party_n; i++) {
        uint64_t o = cui_rd_ptr(g_party_who[i] + O(CUI_WHO_OBJ));
        if (!o || cui_rd8(o + O(CUI_OBJ_MOV))) return;
    }
    for (int i = 0; i < g_party_n; i++) {
        uint64_t w = g_party_who[i], o = cui_rd_ptr(w + O(CUI_WHO_OBJ));
        cui_wr32(w + O(CUI_WHO_HOME), (int32_t)cui_rd32(w + O(CUI_WHO_HOME)) + d);
        static const int f[4] = {CUI_OBJ_HX, CUI_OBJ_CX, CUI_OBJ_MS, CUI_OBJ_MT};
        for (int k = 0; k < 4; k++) cui_wrf(o + O(f[k]), cui_rdf(o + O(f[k])) + (float)d);
    }
    g_party_k = want;
}
static int party_k(void) {
    const char *e = getenv("FFD_PARTY_K");
    int dx = cui_ws_dx(), k = e ? atoi(e) : (int)((640.0f + 2.0f * (float)dx) * 0.693f + 0.5f) - dx - 388;
    int mx = 640 + dx - 4 - (412 + 4 * 12) - 32;
    if (k > mx) k = mx;
    return k < 0 ? 0 : k;
}
static int g_info_pushed;
static uint64_t g_info_gfx;

void rt_ctrlui_pre(cui_hook_t c, uint64_t addr) {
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
            g_band_nobleed = 1;  /* owner 12-14 (W, 20:9): its two windows keep their fill inside the frame (frame only), as the band's */
            cui_gfx_matrix(c, g_info_gfx, 0, 0);
            cui_gfx_translate(c, g_info_gfx, 0.0f, (float)(BAND_Y - 2 - (300 + HELP_H)));  /* FF6PR: directly above the band list */
        }
        return;
    }
    if (addr == 0x38886c) {  /* owner 12-13: the skill / item list's window DrawWindow(gc, gfx, 0, 56, 640, 216, 0xa0) (BattleMenuDraw 0x388740) follows the
                              * list into the band: the band's left edge, y, full width, 109 high */
        if (ctrlui_active()) {
            int el, ew, pl, pw;
            band_rects(&el, &ew, &pl, &pw);
            cui_hook_set_arg(c, 2, (uint32_t)band_left()); cui_hook_set_arg(c, 3, (uint32_t)BAND_YI);
            cui_hook_set_arg(c, 4, (uint32_t)(624 + 2 * cui_ws_dx())); cui_hook_set_arg(c, 5, 109);
            g_band_nobleed = 1; g_bl_nobleed = 1;  /* owner 12-14 (W, 20:9): no fill past the frame; back on after the list's rows (0x3f4f8c) */
        }
        return;
    }
    /* FF6PR: DrawSkillInfoWindow (0x387bc0) as a one-line help: the description window DrawWindow(0, 300, 640, 84) at 0x387ec0 gets HELP_H,
     * its skill-name line (DrawString y 308 at 0x387ef8) goes (the name is in the list), the description (tail call at 0x387f30, y w4 336) moves up */
    if (addr == 0x387ec0 || addr == 0x387ef8 || addr == 0x387f30) {
        if (!g_info_pushed) return;
        if (addr == 0x387ec0) cui_hook_set_arg(c, 5, HELP_H);
        else if (addr == 0x387ef8) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        else cui_hook_set_arg(c, 4, 300 + (HELP_H - 18) / 2);
        return;
    }
    /* FF6PR layout: the action-name banner (BattleClass 0x387360: DrawWindow(0, 0, 640, 32) at 0x3873b0, then an optional icon ([this+0x7d74] >= 1)
     * and the name at this+0x7c6d, centred on x 319) is only as wide as its contents */
    if (addr == 0x3873b0) {
        if (!ctrlui_active()) return;
        uint64_t f = field_class();
        if (!f) return;
        uint64_t bc = f - O(CUI_GAME_FIELD) + O(CUI_GAME_BATTLE);
        int tw = cui_str_width(c, bc + O(CUI_BATTLE_7C6D)) + ((int32_t)cui_rd32(bc + O(CUI_BATTLE_7D74)) >= 1 ? 22 : 0);
        if (tw <= 0) return;
        int w = tw + 64;
        if (w < 160) w = 160;
        if (w > 640) return;
        cui_hook_set_arg(c, 2, (uint32_t)(320 - w / 2)); cui_hook_set_arg(c, 3, 4); cui_hook_set_arg(c, 4, (uint32_t)w);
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
                             addr == 0x3f4980 || addr == 0x37f984 || addr == 0x38555c || addr == 0x3f50b8 || addr == 0x3f5118 ||
                             addr == 0x388368 || addr == 0x3884e4 || addr == 0x388520 || addr == 0x3885bc || addr == 0x388614))
        return;  /* step 6d hooks: controller presentation only */
    switch (addr) {
    case 0x3f4f8c:  /* JobsMenuListControl::Draw after the rows: the docked list's frame is done, bleed rule back on */
        if (is_docked(cui_hook_reg(c, 20)) || g_bl_nobleed) { g_band_nobleed = 0; g_bl_nobleed = 0; }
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
        if (rt_cmd_layout()) cui_hook_set_arg(c, 1, (uint32_t)((int32_t)cui_hook_arg(c, 1) - 22));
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
    }
    if (!ctrlui_active()) return;
    switch (addr) {
    /* fix 5 step 1: the battle band. DrawPlayerParamWindow 0x387f48 (party window (168,275,472,109) + rows + columns, all literals relative to 168): the whole
     * function is drawn through one translate to the slot's left, the window itself resized to the slot (bleed off); DrawEnemyParamWindow 0x388654 (window
     * (0,275,168,109), name x 6, count x 162 right-aligned) is placed in slot 1, the count right after the name */
    case 0x387f48: {  /* entry: x1 = gfx */
        int el, ew, pl, pw; band_rects(&el, &ew, &pl, &pw);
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
        target_info(c, bcv, gfv);
        break; }
    /* the docked list's blinking scroll arrows (DrawImage(gfx, s0 = x, mtx, y w2, id w3 ...), x20 = list) at the right edge inside the window, up arrow at the
     * first row, down arrow at the last */
    case 0x3f50b8: case 0x3f5118:
        if (is_docked(cui_hook_reg(c, 20))) {
            int cw = (int)cui_rdf(cui_hook_reg(c, 20) + O(CUI_ITEM_30));  /* the docked list's own width (command slot or enemy window) */
            cui_hook_set_argf(c, 0, (float)(cw - 16));
            int n, pitch;
            dock_rows(&n, &pitch);
            cui_hook_set_arg(c, 2, (uint32_t)(addr == 0x3f50b8 ? 12 + (int32_t)(cui_hook_arg(c, 2) & 1) : n * pitch - 4 + (int32_t)(cui_hook_arg(c, 2) & 1) - 8));
        }
        break;
    case 0x388368: cui_hook_set_argf(c, 0, cui_hook_argf(c, 0) - (float)gauge_pad() + (float)GAUGE_DX); break;  /* the gauge frame (x 422) */
    case 0x3884e4: case 0x388520: case 0x3885bc: case 0x388614: cui_hook_set_arg(c, 1, cui_hook_arg(c, 1) - (uint32_t)gauge_pad() + (uint32_t)GAUGE_DX); break;  /* the gauge fills */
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
              if (bl_find(l) >= 0 || (p >= 40.0f && p <= 44.0f)) bl_to_band(l);
          }
        }
        if (is_docked(cui_hook_arg(c, 0))) {
            int cw = (int)cui_rdf(cui_hook_arg(c, 0) + O(CUI_ITEM_30));  /* the docked list's own width */
            uint64_t f = field_class(), sv[32];
            if (!f) break;
            cui_regs_save(c, sv, sizeof sv / sizeof sv[0]);
            g_band_nobleed = 1;
            cui_hook_set_arg(c, 0, sv[1]); cui_hook_set_lr(c, cui_site(CUI_SITE_LIST_DRAW));  /* the widget's scissor (the item rect) would cut the 109 high window */
            cui_hook_invoke(c, CUI_HF_RESET_SCISSOR);
            cui_hook_set_arg(c, 0, cui_rd_ptr(cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)))); cui_hook_set_arg(c, 2, 0); cui_hook_set_arg(c, 3, 0); cui_hook_set_arg(c, 4, (uint32_t)cw); cui_hook_set_arg(c, 5, 109); cui_hook_set_arg(c, 6, 0xa0);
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
    case 0x3f4f8c:  /* JobsMenuListControl::Draw, at the `if (+0xb1)` test (x20 = list, w8 = +0xb1): step 3, the list holding padui's focus draws the game hand
                     * at the focused cell (x24 = row, [sp+0x40] = column are what the loop left for the +0xf8 cell; written here for lists with no selection) */
        { int col, row;
          if (padui_list_hand(cui_hook_reg(c, 20), &col, &row)) {
              cui_hook_set_reg(c, 8, 1);
              cui_hook_set_reg(c, 24, (uint32_t)row);
              uint32_t cc = (uint32_t)col;
              cui_wr32(cui_hook_sp(c) + 0x40, (int32_t)cc);
          } }
        break;
    case 0x3d8c70:  /* GameClass::MainDraw after DialogDraw, before the wipe: step 3, the hand at the focused item of touch-only screens */
        padui_hand_draw(c);
        break;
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
        break; }
    case 0x408164: case 0x408238: case 0x408874: case 0x409354:  /* step 6a: shop tab frames (DrawShopBg) / buy and sell row frames: DrawBorderWindow w2 = x */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x3ae07c:  /* JobsMenuEquipList::Draw: the slot row bar (its label cell 0x3ae044 stays) */
    case 0x4103e0: case 0x4105a8:  /* DrawAbilityWindow: the Ability page slot bars */
        cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    /* step 4b: Item page mode pills: the frame of the mode pill (two DrawBorderWindow calls) and the mode hand are not drawn; the host tag shows the mode */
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
                       * the unlit rows lose their frame; lit rows (the target, or all of them in All mode) keep it as the selection mark */
        uint64_t f = field_class();
        if (ctrlui_active() && f && (int32_t)cui_hook_arg(c, 7) == 0 && g_draw_widget && g_draw_widget == cui_rd_ptr(f - O(CUI_GAME_FIELD) + O(CUI_GAME_MENU) + O(CUI_MENU_C18))) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break; }
    case 0x409f54:  /* walk W11: DrawMainMenu, DrawLayoutData(gc, id w1, x w2, y w3): Row (mode 7) draws the empty window 0x2e where the touch
                     * Back pill was (its art is hidden since step 6j): off screen in controller mode */
        if (ctrlui_active() && (int32_t)cui_hook_arg(c, 1) == 0x2e) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40ecb4: case 0x40ef58:  /* walk W12: DrawStatus page 2 (equipment / commands) per-row table cells DrawBorderWindow(gfx, mtx, x w2, ...): frameless */
        if (ctrlui_active()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x407d88:  /* walk W18: DrawShop's tab hand DrawCursor(gc, x w1, ...) on the Buy / Sell header (dim, blinking): a second hand next to the
                     * list's; the lit tab text and the bar's LB Buy / RB Sell show the tab. Off screen in controller mode */
        if (ctrlui_active()) cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break;
    case 0x40d36c: {  /* walk W8: DrawMagic's spell-grid hand DrawCursor(gfx, x w1, ...) at the selected spell (GameClass+0x17658), drawn in every
                       * state: while the type list has the focus (MenuClass+0x40 == 0) it was a second hand on the dimmed grid; off screen then */
        uint64_t f = field_class();
        if (ctrlui_active() && f && cui_rd32(f - O(CUI_GAME_FIELD) + O(CUI_GAME_MENU) + O(CUI_MENU_40)) == 0) cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break; }
    case 0x40b640: case 0x40b6d0:  /* walk W13: DrawJob's popup (state +0x40 == 0): DrawBorderWindow(gfx, mtx, x w2, ...) of the Change jobs (record
                                     * 0x45) / Max JLV up (0x46) rows: off screen; the popup window (record 0x43), labels and hand stay */
        if (ctrlui_active()) cui_hook_set_arg(c, 2, (uint32_t)-2000);
        break;
    case 0x40619c:  /* DrawButton(gfx, mtx, x w2, y w3, w, h, ...) */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_frame_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_arg(c, 2, (uint32_t)-2000);  /* + walk W16: frame only; save Yes / No */
        break;
    case 0x406100: case 0x406134: {  /* owner 12-08 night: DrawWidget's pressed / highlight FillRect(gfx, x w1, y, w, h, c0..c3): a zone whose pill is
                                       * hidden (k_pills) or drawn frameless (name entry, save Yes / No) showed its pressed rect while a host tap was down */
        int id = cui_rd32(cui_hook_reg(c, 26));
        if (padui_pill_hidden(id) || padui_frame_hidden(id) || padui_save_yn(id)) cui_hook_set_arg(c, 1, (uint32_t)-2000);
        break; }
    case 0x405f7c:  /* DrawIcon-style call, x = s0 */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26))) || padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_argf(c, 0, -1000.0f);
        break;
    case 0x406000:  /* drawString(gfx, mtx, str, x w3, y w4, anchor) */
        if (padui_pill_hidden(cui_rd32(cui_hook_reg(c, 26)))) cui_hook_set_arg(c, 3, (uint32_t)-2000);
        if (padui_save_yn(cui_rd32(cui_hook_reg(c, 26)))) padui_save_label_w(cui_rd32(cui_hook_reg(c, 26)), cui_str_width(c, cui_hook_arg(c, 2)));  /* gap step: Yes / No label widths, per language */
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
