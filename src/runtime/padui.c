/* Gamepad / keyboard UI (owner decision 12-07, option 1 "native keypad cursor"). docs/NOTES.md "Gamepad UI".
 *
 * The game still reads a phone keypad layer (docs/decomp/GAMEPAD.md): GameClass::SetKeyData (inlined in
 * GameClass::run) merges App+0x24|0x2c (held) and App+0x28|0x30 (trigger) once per 30 Hz logic tick and clears
 * +0x2c/+0x30. Menus, the save list, shops and help move their own cursor from KeyRepeat/KeyTrigger. So:
 *
 *  - Keypad screens: each button press becomes a one-tick TRIGGER pulse in App+0x30 (directions repeat on the
 *    host: at once, after 15 ticks, then every 5 ticks), written before the render that runs the next tick.
 *  - Field: directions walk through keys.c (slide pad CalcDir override); A = 0x100020 held + trigger (field tap);
 *    B / Start = 0x400000 (opens the main menu).
 *  - Touch-only screens (title menu, dialogs' Yes, field YES_NO, battle command/skill/item/target lists, config,
 *    world map, name entry buttons, formation ...): a host focus frame over the game's own MenuWidget items and
 *    MenuClass touch zones; directions move it, A taps the item centre (held for 2 ticks), B = 0x400000. Battle targets are the
 *    target list's cells: moving there moves the game's own target hand (the list selection).
 *  - Keypad screens whose cursor Android does not draw (save-scene Yes/No): the host frame shows it.
 *
 * Which screen is up is read from the game itself: the generator calls rt_observe() at the entry of
 * MenuWidget::Update (0x4134a4) with the widget in x0 and the caller's return address in x30, so every logic tick
 * we know which widgets were live and which function drove them (table below). A tick is counted when the game
 * calls Java getKeyEvent (once per tick, MainScene::Run), see padui_tick().
 */
#include "anyjob.h"
#include "jobwork.h"
#include "placebtn.h"
#include "runtime.h"
#include "testhooks.h"
#include "wsaxis.h"
#include "font.h"
#include "../gfx/gl1.h"
#include "cmdlay.h"
#include "cui_eng.h"
#include "equipask.h"
#include "portraits.h"
#ifdef FFD_V113
#define statuspage_title_str statuspage_title_str113
#endif
uint64_t statuspage_title_str(int id);  /* statuspage.c */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "interp_more.h"  /* interp_more_small_off */

/* key bits (GAMEPAD.md section 1) */
#define KB_LEFT 0x10000u
#define KB_UP 0x20000u
#define KB_RIGHT 0x40000u
#define KB_DOWN 0x80000u
#define KB_OK 0x100020u     /* centre OK | digit 5 */
#define KB_SOFT1 0x200000u  /* left softkey: secondary */
#define KB_SOFT2 0x400000u  /* right softkey: cancel / back / field menu */
#define KB_PREV 0x82u       /* keys 1 + 7: previous member; battle: next waiting character */
#define KB_NEXT 0x208u      /* keys 3 + 9: next member */

/* ---- input state */
#define SRC_STICK KEYS_SOURCES
static uint32_t g_held[KEYS_SOURCES + 1];  /* PB_* bits per source */
static int g_presses[PB_COUNT];            /* press edges since the last step */
static int g_hold_ticks[PB_COUNT];
static int g_show = 1;                     /* focus frame visible (hidden after mouse/touch use) */
static int g_stick_dir = -1;
static int g_log;

static uint32_t held_all(void) {
    uint32_t h = 0;
    for (int i = 0; i <= KEYS_SOURCES; i++) h |= g_held[i];
    return h;
}

static const int k_walk_key[4] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};

static int g_press_src[PB_COUNT];  /* the source (KEYS_KEYBOARD / KEYS_GAMEPAD) of each button's last press */
void padui_button(int src, int b, int down) {
    if (src < 0 || src > KEYS_SOURCES || b < 0 || b >= PB_COUNT) return;
    if (down) ctrlui_input(src);  /* last-input tracking for the controller UI (stick presses arrive here past the threshold) */
    uint32_t was = held_all() & (1u << b);
    if (down) g_held[src] |= 1u << b;
    else g_held[src] &= ~(1u << b);
    if (down && !was) { g_presses[b]++; g_hold_ticks[b] = 0; g_press_src[b] = src; }
    if (padui_modal) return;  /* a host box has the buttons; no walking behind it */
    if (b <= PB_RIGHT && src < KEYS_SOURCES) keys_dir(src, k_walk_key[b], down);  /* field walking (keys.c) */
}

/* menus: the stick as a d-pad (dominant axis, 0.5 on / 0.35 off): the direction it has now, dir = the one it had */
static int stick_dir(int dir, float x, float y) {
    float ax = fabsf(x), ay = fabsf(y);
    if (dir >= 0) {
        float along = dir <= PB_DOWN ? ay : ax;
        if (along < 0.35f) dir = -1;
    }
    if (dir < 0 && (ax >= 0.5f || ay >= 0.5f)) dir = ay >= ax ? (y < 0 ? PB_UP : PB_DOWN) : (x < 0 ? PB_LEFT : PB_RIGHT);
    else if (dir >= 0 && (ax >= 0.5f || ay >= 0.5f)) {
        int d2 = ay >= ax ? (y < 0 ? PB_UP : PB_DOWN) : (x < 0 ? PB_LEFT : PB_RIGHT);
        if (d2 != dir) dir = d2;
    }
    return dir;
}
void padui_stick_held(float x, float y) { g_stick_dir = stick_dir(-1, x, y); }
void padui_stick(float x, float y) {
    keys_stick(x, y);  /* field walking */
    const int dir = stick_dir(g_stick_dir, x, y);
    if (dir != g_stick_dir) {
        if (g_stick_dir >= 0) padui_button(SRC_STICK, g_stick_dir, 0);
        if (dir >= 0) padui_button(SRC_STICK, dir, 1);
        g_stick_dir = dir;
    }
}

/* step 6h: right stick (pad analog + keys I J K L as a full deflection), read once per logic tick by worldmap_pan() */
static float g_s2x, g_s2y;
static int g_s2key[4];
void padui_stick2(float x, float y) { g_s2x = x; g_s2y = y; }
void padui_stick2_key(int dir, int down) { if (dir >= 0 && dir < 4) g_s2key[dir] = down != 0; }

void padui_release_all(void) {
    g_s2x = g_s2y = 0; memset(g_s2key, 0, sizeof g_s2key);
    memset(g_held, 0, sizeof g_held);
    memset(g_presses, 0, sizeof g_presses);
    g_stick_dir = -1;
    placebtn_drop();
    keys_release_all();
}

void ctrlui_off_pad(int on);
static int g_eq_armed;  /* what A has marked in the battle's equipment change (equip_keys): 1 + the hand, 3 + the cell of the list, 0 = none */
int g_padui_own_press;
void padui_pointer(void) { g_padui_own_press = 0; g_show = 0; g_eq_armed = 0; ctrlui_off_pad(0); ctrlui_input_pointer(); }

void (*padui_modal)(int b);
void (*padui_controls_open)(void);


/* ---- logic ticks and live widgets */
static int g_tick, g_step_tick = -1;
typedef struct { uint64_t widget, lr; } obs_t;
static obs_t g_obs[2][64];
static int g_nobs[2], g_cur;  /* g_obs[g_cur] = widgets of the tick running now / last run */

/* BACKLOG #14 (v0.1.5, ORCH): a battle in the touch look: the game's right column (commands, targets) is where the on-screen A/B/X/Y sit at
 * 16:9, so the Android overlay hides them (touch_android.c TOUCH_INFO_FACEHIDE). Set on the game thread, read on the UI thread. */
static _Atomic int g_touch_battle;
int padui_touch_battle(void) { return g_touch_battle; }
/* the game's own buttons on screen in a touch-look battle and on the name entry page, for Android's UI thread: x0, y0, x1, y1 in 1/65535 of the surface, one word each */
enum { N_GAME_BTN = 4 };
static _Atomic uint64_t g_game_btn[N_GAME_BTN];
int padui_game_button_at(float x, float y) {
    for (int i = 0; i < N_GAME_BTN; i++) {
        uint64_t r = g_game_btn[i];
        if (r && x * 65535.0f >= (float)(r >> 48) && y * 65535.0f >= (float)(r >> 32 & 0xffff) && x * 65535.0f <= (float)(r >> 16 & 0xffff) && y * 65535.0f <= (float)(r & 0xffff)) return 1;
    }
    return 0;
}
int padui_game_button_over(const float b[4]) {  /* a box (left, top, right, bottom, 0..1 of the window) lies on one of them */
    for (int i = 0; i < N_GAME_BTN; i++) {
        const uint64_t r = g_game_btn[i];
        if (r && b[2] * 65535.0f > (float)(r >> 48) && b[3] * 65535.0f > (float)(r >> 32 & 0xffff) && b[0] * 65535.0f < (float)(r >> 16 & 0xffff) && b[1] * 65535.0f < (float)(r & 0xffff)) return 1;
    }
    return 0;
}
/* a button that does nothing on the page up now (x_idle): on Android a tap on it is the game's, so the row under it is picked. Set each tick, read on the UI thread */
static _Atomic int g_idle_x;
int padui_idle_button(int pb) { return pb == PB_X && g_idle_x; }
/* 0.9.2 (owner 12-25, "Buttons in menus": the on-screen A / B / X / Y lay on the menu's words): what Android's overlay does with them while
 * a menu or save page is up (menu_row_step). 0 = as on the field (the diamond). Controller look: the low 15 bits = the page's bottom edge on
 * the surface in 1/16383 of its height, + 1: the buttons stand as a row X Y A B in the strip under the page (virtual y 336..384, the touch
 * look's button row, empty in this look; wsaxis.h ws_menu_off_px); bits 16..19 = which of A, B, X, Y are in it (Auto: A, B and what the
 * page's prompt line names; All: the four). Touch look, Auto: PADUI_ROW_HIDE, they are left out (every row and the game's own Back are
 * tapped, as in a touch-look battle); All: 0. The name entry page: 0 in both looks. Set each tick, read on the UI thread */
static _Atomic int g_menu_row;
int padui_menu_row(void) { return g_menu_row; }
static int g_list_open;  /* battle: an item, magic / ability or equipment list is up (touch_battle_step) */
static uint64_t game_ptr(void);
/* owner 12-14 ("can we replace Change with Row?"): the battle command that swaps a member's row is command-ability 4 "Change" (チェンジ);
 * its record's name (+0, read by SetBtlPlayerCommand, the Status and Magic pages; B) points at the game's own row word (system_message 457, the
 * main menu's entry in the running language) instead, in every look. Checked every tick: boot data and a language change reload the records. */
static void row_command_name(void) {
    uint64_t g = game_ptr();
    if (!g) return;
    uint64_t recs = cui_rd_ptr(g + cui_off(CUI_GAME_343E8)), tab = cui_rd_ptr(g + cui_off(CUI_GAME_4DE00));
    if (!recs || !tab) return;
#ifdef FFD_V113
    uint64_t r4 = recs + 4 * 0x28;
#else
    uint64_t r4 = recs + 4 * 0x30;
#endif
    uint64_t row = cui_rd_ptr(tab + cui_ptr_size * 457ull), cur = cui_rd_ptr(r4);
    /* review N8: the pointer we wrote. If the string table moves while the record keeps our old pointer (a reload of the table but not
     * the records), the record follows the new table without reading the old string (it may be freed). The language itself only
     * changes at a restart (F1: "applies after a restart"), so this is a guard. */
    static uint64_t written;
    if (row && written && cur == written && row != written) { cui_wr_ptr(r4, row); written = row; return; }
    if (!row || !cur || cur == row || !*cui_cstr(row)) return;
    /* only where the game's own name means "change" (en Change, es Cambiar, ja チェンジ, ko 체인지); fr "Position" and zh 换列 / 換列 ("switch
     * row") already say row and stay (ORCH 12-14: the game's words unless they mean "change"). 457 per language (12-14 run): en Row, es Fila,
     * ja 整列, ko 정렬 (the main menu's row entry) */
    static const char *const chg[] = {"Change", "Cambiar", "\xe3\x83\x81\xe3\x82\xa7\xe3\x83\xb3\xe3\x82\xb8", "\xec\xb2\xb4\xec\x9d\xb8\xec\xa7\x80"};
    int hit = 0;
    for (unsigned i = 0; i < sizeof chg / sizeof chg[0]; i++) if (!strcmp(cui_cstr(cur), chg[i])) hit = 1;
    if (!hit) return;
    static int logged;
    if (!logged++) rt_log("padui: command 4 '%s' -> '%s' (system_message 457)\n", cui_cstr(cur), cui_cstr(row));
    cui_wr_ptr(r4, row);
    written = row;
}
static void pick_sound(void);
static int g_beasts_wanted;  /* the main menu's "Bestiary" was chosen */
void padui_tick(void) {
    row_command_name();
    const int scene = padui_scene();
    ctrlui_in_battle(scene == 4);
    const int left_out = ctrlui_active() ? 0 : scene == 4 ? 2 + g_list_open : scene == 1;  /* the title too (M 12-23): A lay on the "Yes" of Resume and answered No */
    if (left_out != g_touch_battle) { g_touch_battle = left_out; rt_log("padui: on-screen buttons: %s, frame %d\n", left_out == 0 ? "all" : left_out == 1 ? "title" : left_out == 2 ? "battle" : "battle, list open", g_hook_frame); }
    /* NO call into the game from here: on 1.1.3 this runs inside the game's own getKeyEvent, while the JIT is executing (v0.9.0 to v0.9.2 played
     * the hero pick's sound here: the program ended at the first Up or Down in that pick). Calls belong in padui_frame */
    if (cmdlay_own_tapped()) g_beasts_wanted = 1;
    g_tick++;
    g_cur ^= 1;
    g_nobs[g_cur] = 0;
}

/* 12-15 (a crash ORCH found, world-map viewer: Down, then RB; Windows 0xC0000005 in widget_targets reading 0x10000002c, from classify):
 * the widgets recorded by MenuWidget::Update (rt_observe) can be freed later in the same tick (RB rebuilds the viewer's list), and padui
 * then walked a freed widget's item list: on Windows the freed block was reused (a wild pointer), on Linux it usually still held the
 * old values (no crash, stale targets). The guest's free / operator delete (imports_libc.c imp_free, shims_libc.c) report the pointer
 * here and a recorded widget it matches is dropped (0, skipped by every reader). */
static int padui_freed_more(uint64_t p, size_t n);  /* (below, with its tables) */
int padui_freed(uint64_t p, size_t n) {
    int d = 0;
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < g_nobs[k]; i++)
            if (g_obs[k][i].widget >= p && g_obs[k][i].widget < p + n) {  /* a widget can be a member of the freed object (Fable E3) */
                if (g_log) rt_log("padui: recorded widget %#llx freed (tick %s), frame %d\n", (unsigned long long)g_obs[k][i].widget, k == g_cur ? "now" : "before", g_hook_frame);
                g_obs[k][i].widget = 0; d++;
            }
    return d + padui_freed_more(p, n);
}
#ifndef FFD_V113
void rt_talk_step(ctx_t *c);  /* enhance.c */
#endif
void rt_observe(cui_hook_t c, uint64_t off) {
    (void)off;  /* only MenuWidget::Update for now */
#ifndef FFD_V113
    if (cui_hook_lr(c) == IMG(0x3b473c)) rt_talk_step(c);  /* called from FieldClass::MoveMainProcess: once in each step of the field */
#endif
    int n = g_nobs[g_cur];
    for (int i = 0; i < n; i++) if (g_obs[g_cur][i].widget == cui_hook_arg(c, 0)) return;
    if (n < 64) g_obs[g_cur][g_nobs[g_cur]++] = (obs_t){cui_hook_arg(c, 0), cui_hook_lr(c)};
}

/* Callers of MenuWidget::Update (image offset, size from Ghidra's function table) */
enum { C_UNKNOWN, C_FB, C_FB_AUX, C_KP, C_MENU };
#ifdef FFD_V113
/* 1.1.3: LR ranges [start, start+size) from B48 item 2 (V); LR is compared without the Thumb bit */
static const struct { uint32_t start, size; const char *name; int cls; } k_callers[] = {
    {0x7ee80, 0x524, "BattleMain", C_FB_AUX},
    {0x8a470, 0x604, "StartBattleMenuSkill", C_FB},
    {0x8b438, 0x87c, "SelectTargetExec", C_FB},
    {0x8bf90, 0x940, "BattleMenuMain", C_FB},
    {0x8c8d0, 0x55c, "BattleMenuSkill", C_FB},
    {0x8ce2c, 0x568, "BattleMenuItem", C_FB},
    {0x8d394, 0x4b8, "BattleMenuEquipChange", C_FB},
    {0xa3730, 0x728, "MoveMainProcess", C_KP},
    {0xac504, 0x4c8, "MoveConnectCertify", C_FB},
    {0xaee78, 0x60, "MoveMessageSelect", C_FB},
    {0xbcbf8, 0xe0, "DialogExec", C_FB},
    {0xbcce4, 0xb9c, "SaveSceneExec", C_KP},
    {0xbd880, 0x764, "TitleScene", C_FB},
    {0xd46cc, 0x290, "MenuFunc", C_MENU},
    {0xd7b20, 0x10a8, "ItemFunc", C_FB},
    {0xd8bc8, 0xbf4, "MagicFunc", C_KP},
    {0xdaa50, 0x6a0, "ConfigFunc", C_FB},
    {0xdb544, 0xa28, "ExecWorldMap", C_FB},
    {0xea940, 0xc4e, "PurchaseScene::Exec", C_FB},
    {0xec450, 0x6c4, "PasswordScene::Exec", C_FB},
};
#else
static const struct { uint32_t start, size; const char *name; int cls; } k_callers[] = {
    {0x384164, 1772, "BattleMain", C_FB_AUX},       /* battle's own buttons (auto, escape): only with a menu up */
    {0x392344, 1520, "StartBattleMenuSkill", C_FB},
    {0x393434, 2488, "SelectTargetExec", C_FB},
    {0x39410c, 2252, "BattleMenuMain", C_FB},
    {0x3949d8, 1372, "BattleMenuSkill", C_FB},
    {0x394f34, 1416, "BattleMenuItem", C_FB},
    {0x3954bc, 1256, "BattleMenuEquipChange", C_FB},
    {0x3b43c4, 2804, "MoveMainProcess", C_KP},      /* field: slide pad + on-screen buttons */
    {0x3c1a84, 1372, "MoveConnectCertify", C_FB},
    {0x3c5834, 124, "MoveMessageSelect", C_FB},     /* YES_NO / DIVERGE */
    {0x3d9ba8, 356, "DialogExec", C_FB},
    {0x3d9d1c, 2824, "SaveSceneExec", C_KP},        /* slot list + its Yes/No (mode 10: cursor +0x4e0f8) are keypad */
    {0x3daaf0, 2736, "TitleScene", C_FB},
    {0x3fa684, 740, "MenuFunc", C_MENU},
    {0x3fe0c0, 4504, "ItemFunc", C_FB},             /* its only widget is the use-on-member list (touch only) */
    {0x3ff258, 3184, "MagicFunc", C_KP},
    {0x4013d0, 1432, "ConfigFunc", C_FB},
    {0x401f10, 1972, "ExecWorldMap", C_FB},
    {0x415274, 5188, "PurchaseScene::Exec", C_FB},
    {0x4173d0, 2384, "PasswordScene::Exec", C_FB},
};
#endif
#define NCALLERS (int)(sizeof k_callers / sizeof k_callers[0])

static int caller_of(uint64_t lr) {
    uint64_t off = cui_img_off(lr);
    for (int i = 0; i < NCALLERS; i++)
        if (off >= k_callers[i].start && off < (uint64_t)k_callers[i].start + k_callers[i].size) return i;
    return -1;
}

/* ---- guest memory helpers */
static uint64_t app_ptr(void) { return cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)); }  /* g_myApplet */
static uint64_t game_ptr(void) { uint64_t a = app_ptr(); return a ? cui_rd_ptr(a) : 0; }

/* Help list (MenuClass mode 0xb, list state +0x88c == 0) in controller mode: a host "Controls" row above the game's first row.
 * Up on row 0 (+0x890) moves the focus to it (the pulse is swallowed, the game must not wrap), Down comes back, A opens the page. */
static int g_help_host;
static int help_list(void) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 0xb || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_88C)) >= 2) return 0;  /* +0x88c: 1 = list, 2 = a page (read live: 0 never seen in the list) */
    return 1;
}
/* Step 5b: keep the pad's row visible (the game's list scroll +0xbe4 only follows touch drags), and scroll a game help page with Up / Down.
 * Called once per tick; the list scroll is written only when +0x890 changed, so a touch drag is never fought. */
static int g_help_sel_last = -1;
static void help_scroll_tick(int *p) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 0xb) { g_help_sel_last = -1; return; }
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    int pitch = cui_rd32(m + cui_off(CUI_MENU_BF4)), view = cui_rd32(m + cui_off(CUI_MENU_BF8)), sel = cui_rd32(m + cui_off(CUI_MENU_890));
    if (pitch <= 0 || view <= 0) return;
    uint32_t *scroll = (uint32_t *)cui_hptr(m + cui_off(CUI_MENU_BE4));
    if (cui_rd32(m + cui_off(CUI_MENU_88C)) >= 2) {  /* a game page: Up / Down move the text one line (B34 Q29), clamped to the last line at the bottom */
        g_help_sel_last = -1;
        if (p[PB_UP] || p[PB_DOWN]) {
            int lines = (int)(cui_rd32(cui_rd_ptr(g + cui_off(CUI_GAME_7BFD8)) + 4 * (uint64_t)sel));  /* GetHelpTotalLineCount + 1 */
            int mx = pitch * (lines - 1) - view;
            if (mx < 0) mx = 0;
            int v = (int32_t)*scroll + (p[PB_DOWN] ? pitch : 0) - (p[PB_UP] ? pitch : 0);
            if (v > mx) v = mx;
            if (v < 0) v = 0;
            *scroll = (uint32_t)v;
            p[PB_UP] = p[PB_DOWN] = 0;
        }
        return;
    }
    if (g_help_sel_last >= 0 && sel != g_help_sel_last) {
        int top = sel * pitch, v = (int32_t)*scroll;
        if (top < v) v = top;
        else if (top + pitch > v + view) v = top + pitch - view;
        if (v < 0) v = 0;
        *scroll = (uint32_t)v;
    }
    g_help_sel_last = sel;
}
int padui_help_focus(void) {
    if (padui_modal || !help_list()) return -1;
    return g_help_host;
}
int padui_help_host(void) { return g_help_host && help_list(); }  /* the pill has the focus, also while its page is open */

static void write_bits(uint32_t trig, uint32_t held) {
    uint64_t app = app_ptr();
    if (!app) return;
    cui_wr32(app + cui_off(CUI_APP_TRIG), (uint32_t)cui_rd32(app + cui_off(CUI_APP_TRIG)) | trig);
    cui_wr32(app + cui_off(CUI_APP_HELD), (uint32_t)cui_rd32(app + cui_off(CUI_APP_HELD)) | held);
}

/* ---- focus targets */
enum { T_ITEM, T_CELL, T_ZONE };  /* widget item, list cell, MenuClass touch zone */
static const char *kind_name(int k) { return k == T_CELL ? "list cell" : k == T_ZONE ? "zone" : "item"; }
typedef struct {
    int kind, cell, id, vis, mode;
    uint64_t item;     /* MenuItem (T_ITEM, T_CELL: the list) */
    float x, y, w, h;  /* virtual 640x384 */
    uint64_t owner;    /* mode 3: the JobsMenuItemListControl whose selection (+0xec) follows the focus */
} target_t;
static target_t g_t[256];
static int g_nt;
static struct { int valid, kind, cell, id; uint64_t item; } g_focus;
static int g_ctx_kind, g_last_ctx = -1;
enum { CX_KEYPAD, CX_FIELD, CX_BATTLE, CX_FALLBACK };
static const char *k_cx_name[] = {"keypad", "field", "battle", "touch-only (focus frame)"};
static char g_fb_names[256];

/* Pixel-perfect: the canvas left and right of the 640x384 box, in units (0 with Fit: its targets stay as they were) */
static float pixel_mx(void) { return ws_pixel_k(cui_surface_w(), cui_surface_h()) ? (float)cui_ws_dx() : 0.0f; }
/* the same with Fit (12-22: from a picture of about 2.28 : 1 on, no battle command was a target in the controller look, nor a Yes / No; v0.7.5
 * and v0.7.6): battle and dialog windows with Width = Full reach the picture's real edges, also past 16:9. The menus keep their own box */
static float full_mx(void) {
    if (!ctrlui_active()) return 0.0f;
    uint64_t g = game_ptr();
    return (g && cui_rd32(g + cui_off(CUI_GAME_175F8)) == 4) || rt_msg_shown() ? (float)cui_ws_full_dx() : 0.0f;
}
static void add_target(target_t t) {
    /* clip to the 640x384 screen (the battle's slide-out panel sits partly off screen). Pixel-perfect shows more around it (1080p: 160 left and
     * right, 78 above and below), and the battle windows, the Yes / No list, ... sit out there: the whole canvas (Reddit 12-17, v0.6.0: at
     * 1080p no battle command and no Yes / No was a target, so neither the D-pad nor A did anything). */
    float mx = fmaxf(pixel_mx(), full_mx()), my = (float)cui_ws_dy();  /* my also with Fit: a 4:3 / 16:10 window has the battle windows dy lower too */
    float x1 = fminf(t.x + t.w, 640.0f + mx), y1 = fminf(t.y + t.h, 384.0f + my);
    t.x = fmaxf(t.x, -mx);
    t.y = fmaxf(t.y, -my);
    t.w = x1 - t.x;
    t.h = y1 - t.y;
    if (t.w < 4 || t.h < 4) t.vis = 0;
    if (g_nt < 256) g_t[g_nt++] = t;
}

/* walk W4 (12-08): on the Config page in controller mode the page tabs 1 2 3 (0x18d..0x18f, drawn hidden under the bar since step 6h,
 * reached by L / R) and the Back zone 0x186 (B) are not focus stops: Down past the last row parked the hand on an invisible tab.
 * They stay targets, so the L / R tab taps and B still find them. */
static int g_config;
/* walk W19 (12-08): the world-map viewer (menu mode 0x10) in controller mode. The list (JobsMenuListControl mode 1, select-first) is the
 * only focus stop: its selection +0xf8 follows the focus, so the game lights the row and points its own map hand at the place (no padui
 * hand on the list: one hand). The Town / Dungeon tabs (ids 1 / 2, MenuClass+0xc28, list type +0xc48) are LB / RB; the hidden Back item is B. */
static int worldmap_live(void) {
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd8(g + cui_off(CUI_GAME_4E0C8)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 0x10;
}
int padui_worldmap_on(void) { return worldmap_live(); }
/* the colour of the world-map viewer's margins around its 640x384 page (0xRRGGBBAA): the flat menu edge colour in the touch look; black in the
 * controller look, whose page has a black ground (12-17: blue bands around it with Pixel-perfect and in 4:3 / 16:10 windows) */
uint32_t wm_edge_col(void) { return padui_worldmap_on() ? 0x000000ffu : 0x182038ffu; }
static int nav_skip(const target_t *t) {
    if (t->kind == T_ITEM && worldmap_live()) return 1;
    if (t->kind == T_ITEM && ctrlui_active() && t->item && ctrlui_btl_hidden(t->item)) return 1;
    /* owner 12-08 night: the battle member name tab (JobsMenuButton id 7, 100x24, command and target modes) took the hand on Up from the top row
     * and did nothing there; LB / RB switch members */
    if (t->kind == T_ITEM && ctrlui_active() && t->id == 7 && t->h <= 32.f && padui_scene() == 4) return 1;
    if (t->kind == T_ITEM && ctrlui_active() && t->id < 0 && padui_scene() == 4) return 1;  /* target select pills (-2..-5): X / touch only */  /* walk W17: Right from the last item column parked the hand on the hidden Back */
    return g_config && ctrlui_active() && ((t->kind == T_ITEM && t->id >= 0x18d && t->id <= 0x18f) || (t->kind == T_ZONE && t->id == 0x186));
}


static void list_cells(uint64_t it, float x, float y, float w, float h) {
    int cols = cui_rd32(it + cui_off(CUI_ITEM_A8)), count = cui_rd32(it + cui_off(CUI_ITEM_C0)), mode = cui_rd32(it + cui_off(CUI_ITEM_18));
    float cw = cui_rdf(it + cui_off(CUI_ITEM_D0)), ch = cui_rdf(it + cui_off(CUI_ITEM_D4)), sx = cui_rdf(it + cui_off(CUI_ITEM_50)), sy = cui_rdf(it + cui_off(CUI_ITEM_54));
    if (cols < 1) cols = 1;
    if (count < 0 || count > 200 || cw <= 0 || ch <= 0) return;
    int hdr = cui_rd8(it + cui_off(CUI_ITEM_B8)) == 1 && cols > 1;  /* walk W17: header mode (battle item list "Equipment", B42 Q-w2): row 0 is one full-width row */
    for (int i = 0; i < count; i++) {
        if (hdr && i > 0 && i < cols) continue;
        float cx = x + sx + (float)(i % cols) * cw, cy = y + sy + (float)(i / cols) * ch, ww = hdr && i == 0 ? cw * cols : cw;
        int vis = cx >= x - 1 && cy >= y - 1 && cx + ww <= x + w + 1 && cy + ch <= y + h + 1;
        add_target((target_t){T_CELL, i, 0, vis, mode, it, cx, cy, ww, ch});
    }
}

/* MenuPanel (formation's party panel, ...): children in a list at +0xa8 (nodes like MenuWidget's), positions relative
 * to the panel plus its scroll (+0x50); MenuPanel::TouchDown 0x412d00 routes a touch to the child under it. */
static int panel_children(uint64_t panel, float x, float y, float w, float h) {
    float sx = cui_rdf(panel + cui_off(CUI_PANEL_50)), sy = cui_rdf(panel + cui_off(CUI_PANEL_54));
    int n = 0;
    for (uint64_t node = cui_rd_ptr(panel + cui_off(CUI_PANEL_A8)); node && n < 64; node = cui_rd_ptr(node)) {
        uint64_t c = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
        if (!c || !cui_rd8(c + cui_off(CUI_ITEM_C)) || !cui_rd8(c + cui_off(CUI_ITEM_14))) continue;
        float cx = x + sx + cui_rdf(c + cui_off(CUI_ITEM_28)), cy = y + sy + cui_rdf(c + cui_off(CUI_ITEM_2C)), cw = cui_rdf(c + cui_off(CUI_ITEM_30)), ch = cui_rdf(c + cui_off(CUI_ITEM_34));
        if (cw <= 0 || ch <= 0) continue;
        int vis = cx >= x - 1 && cy >= y - 1 && cx + cw <= x + w + 1 && cy + ch <= y + h + 1;
        add_target((target_t){T_ITEM, 0, cui_rd32(c + cui_off(CUI_ITEM_8)), vis, 0, c, cx, cy, cw, ch});
        n++;
    }
    return n;
}

/* Formation (MenuClass mode 7): widget item 0 is the party panel; FormationFunc reads its 8 member items from the
 * array at +0xb0 (JobsMenuMemberInfoItem; +0xb9 = the cursor it draws after a pick). A tap on a member picks it,
 * a tap on another swaps, a tap on the same one changes its row. Rects relative to the panel. */
static int g_formation;
/* ORCH 12-13 (issue #5 follow-up): the Row list we scrolled. The menu keeps that list for its other member picks (main menu, Job,
 * Ability, ...: the game's own cursor, which never scrolls it), so a scroll left over from Row hid the member the hand was on and A picked
 * an unseen one. When Row ends with the menu still open the scroll goes back to the top (where the game's hand starts). */
static uint64_t g_form_list;
static int g_name_auto;  /* step 6i: the name entry box was already auto-opened for this entry */
int padui_name_auto(void) { if (g_name_auto) return 0; g_name_auto = 1; return 1; }
__attribute__((unused)) static int formation_members(uint64_t panel, float x, float y) {
    uint64_t arr = cui_rd_ptr(panel + cui_off(CUI_PANEL_B0));
    if (!arr) return 0;
    int n = 0;
    /* issue #5 (B56): the panel is a scrolling list (+0x50 / +0x54, as itemlist_children); 8 rows, about 5 in view */
    float vy = y, vh = cui_rdf(panel + cui_off(CUI_ITEM_34));  /* the view, before the scroll */
    x += cui_rdf(panel + cui_off(CUI_ITEM_50));
    y += cui_rdf(panel + cui_off(CUI_ITEM_54));
    for (int k = 0; k < 8; k++) {
        uint64_t c = cui_rd_ptr(arr + cui_ptr_size * (uint64_t)k);
        if (!c) continue;
        float cx = x + cui_rdf(c + cui_off(CUI_ITEM_28)), cy = y + cui_rdf(c + cui_off(CUI_ITEM_2C)), cw = cui_rdf(c + cui_off(CUI_ITEM_30)), ch = cui_rdf(c + cui_off(CUI_ITEM_34));
        if (g_log > 2) rt_log("padui:   member %d: %.0f,%.0f %.0fx%.0f active %d/%d vis %d\n", k, cx, cy, cw, ch, cui_rd8(c + cui_off(CUI_ITEM_C)), cui_rd8(c + cui_off(CUI_ITEM_14)), cui_rd8(c + cui_off(CUI_ITEM_D)));
        if (cw <= 0 || ch <= 0 || !cui_rd8(c + cui_off(CUI_ITEM_D))) continue;
        int vis = cy >= vy - 1 && cy + ch <= vy + vh + 1;  /* a row outside the view is reached by Up / Down (move_focus scrolls it in) */
        add_target((target_t){T_ITEM, 0, k, vis, 0, c, cx, cy, cw, ch, panel});  /* owner: move_focus steps and scrolls the rows (issue #5) */
        n++;
    }
    return n;
}

/* Battle: BattleMain's slide-out panel (item 100, bottom right): sub-items in the array at +0xb0, rects relative
 * to the panel: 0 = the handle (opens / closes it), 1 AUTO, 2 PAUSE, 3 ESCAPE (BattleMain 0x384164 reads the pause
 * button's +0x12). Each is its own focus stop; the closed panel shows only the handle. */
static int g_battle;
static int battle_panel(uint64_t panel, float x, float y) {
    uint64_t arr = cui_rd_ptr(panel + cui_off(CUI_PANEL_B0));
    if (!arr) return 0;
    int n = 0;
    for (int k = 0; k < 4; k++) {
        uint64_t c = cui_rd_ptr(arr + cui_ptr_size * (uint64_t)k);
        if (!c) break;
        float cx = x + cui_rdf(c + cui_off(CUI_ITEM_28)), cy = y + cui_rdf(c + cui_off(CUI_ITEM_2C)), cw = cui_rdf(c + cui_off(CUI_ITEM_30)), ch = cui_rdf(c + cui_off(CUI_ITEM_34));
        if (cw <= 0 || ch <= 0 || !cui_rd8(c + cui_off(CUI_ITEM_D)) || cx + cw / 2 > 640.0f + pixel_mx()) continue;  /* closed: the buttons are off screen */
        add_target((target_t){T_ITEM, 0, 100 + k, 1, 0, c, cx, cy, cw, ch});
        n++;
    }
    return n;
}

/* JobsMenuItemListControl (TouchDown 0x3f583c; the Item menu's use-on-member list): children in the array at +0xb0,
 * count +0xac; TouchDown compares (touch - scroll +0x50) with each child's rect, relative to the list. The first tap
 * selects (+0xec = index; ItemFunc moves its hand there), a tap on the selection uses the item. Writing the selection
 * does not move ItemFunc's hand, so padui_frame taps a newly focused member once to select it (select_sync). */
static int itemlist_children(uint64_t it, float x, float y, float w, float h) {
    uint64_t arr = cui_rd_ptr(it + cui_off(CUI_ITEM_B0));
    int count = cui_rd32(it + cui_off(CUI_ITEM_AC)), n = 0;
    if (!arr || count < 1 || count > 64) return 0;
    float ox = x + cui_rdf(it + cui_off(CUI_ITEM_50)), oy = y + cui_rdf(it + cui_off(CUI_ITEM_54));
    /* the field Item / Magic target pick (menu mode 3 / 4): its rows are the party slots (JobsMenuMemberInfoItem, member at +0xa8) */
    uint64_t gp = game_ptr();
    int mm = gp && cui_rd8(gp + cui_off(CUI_GAME_MENU)) ? (int)cui_rd32(gp + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) : -1;
    int tgt_pick = !g_formation && (mm == 3 || mm == 4);
    for (int k = 0; k < count; k++) {
        uint64_t c = cui_rd_ptr(arr + cui_ptr_size * (uint64_t)k);
        if (!c || !cui_rd8(c + cui_off(CUI_ITEM_C))) continue;
        float cx = ox + cui_rdf(c + cui_off(CUI_ITEM_28)), cy = oy + cui_rdf(c + cui_off(CUI_ITEM_2C)), cw = cui_rdf(c + cui_off(CUI_ITEM_30)), ch = cui_rdf(c + cui_off(CUI_ITEM_34));
        if (g_log > 2) rt_log("padui:   item-list child %d: %.0f,%.0f %.0fx%.0f vis %d\n", k, cx, cy, cw, ch, cui_rd8(c + cui_off(CUI_ITEM_D)));
        if (cw <= 0 || ch <= 0) continue;
        if (tgt_pick && !cui_rd_ptr(c + cui_off(CUI_ITEM_A8))) continue;  /* owner finding 16: an empty party slot (no member) is no stop: with Sol
                                                                           * alone the pad moved the selection onto the empty rows and A did nothing */
        int vis = cy >= y - 1 && cy + ch <= y + h + 1;
        int tmode = 3;
#ifdef FFD_V113
        if (g_formation) tmode = 0;  /* 1.1.3 formation: the 8 member rows are an item list; a focus move must not tap (select_sync = mode 3 only) */
#endif
        add_target((target_t){T_ITEM, 0, k, vis, tmode, c, cx, cy, cw, ch, it});
        n++;
    }
    return n;
}

static void widget_targets(uint64_t w) {
    for (uint64_t node = cui_rd_ptr(w + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
        if (!it || !cui_rd8(it + cui_off(CUI_ITEM_C)) || !cui_rd8(it + cui_off(CUI_ITEM_14)) || !cui_rd8(it + cui_off(CUI_ITEM_D))) continue;
        uint64_t td = cui_rd_ptr(cui_rd_ptr(it) + cui_off(CUI_VT_TOUCHDOWN));
        float x = cui_rdf(it + cui_off(CUI_ITEM_28)), y = cui_rdf(it + cui_off(CUI_ITEM_2C)), ww = cui_rdf(it + cui_off(CUI_ITEM_30)), hh = cui_rdf(it + cui_off(CUI_ITEM_34));
        if (td == cui_img(CUI_IMG_TD_SLIDEPAD) || td == cui_img(CUI_IMG_TD_SCROLLBAR) || ww <= 0 || hh <= 0) continue;
        if (td == cui_img(CUI_IMG_TD_LIST)) { list_cells(it, x, y, ww, hh); continue; }
        if (td == cui_img(CUI_IMG_TD_PANEL) && panel_children(it, x, y, ww, hh)) continue;
#ifndef FFD_V113  /* (1.1.3: the Row page goes through itemlist_children, with what it needs there) */
        if (g_formation && cui_rd32(it + cui_off(CUI_ITEM_8)) == 0 && formation_members(it, x, y)) continue;
#endif
        if (g_battle && cui_rd32(it + cui_off(CUI_ITEM_8)) == 100 && (ctrlui_active() || battle_panel(it, x, y))) continue;  /* controller UI: the drawer is hidden (step 2c), no focus stops */  /* also a JobsMenuItemListControl */
        if (!g_battle && td == cui_img(CUI_IMG_TD_ITEMLIST) && itemlist_children(it, x, y, ww, hh)) continue;
        if (ww * hh >= 600.0f * 360.0f) continue;  /* full-screen catch area */
        if (g_log > 2) rt_log("padui:   item %d class TouchDown %#llx\n", cui_rd32(it + cui_off(CUI_ITEM_8)), (unsigned long long)(td - cui_img_off(0)));
        add_target((target_t){T_ITEM, 0, cui_rd32(it + cui_off(CUI_ITEM_8)), 1, 0, it, x, y, ww, hh, g_config ? w : 0});  /* W3: config items keep their widget */
    }
}

/* A button item that only frames other targets (config rows around their sliders and option buttons) is not a
 * focus stop of its own. */
static void drop_containers(void) {
    int n = 0;
    for (int i = 0; i < g_nt; i++) {
        target_t *a = &g_t[i];
        int container = 0;
        for (int j = 0; j < g_nt && a->kind == T_ITEM && !container; j++) {
            target_t *b = &g_t[j];
            if (j == i || !b->vis) continue;
            container = b->x >= a->x - 0.5f && b->y >= a->y - 0.5f && b->x + b->w <= a->x + a->w + 0.5f &&
                        b->y + b->h <= a->y + a->h + 0.5f && b->w * b->h < a->w * a->h;
        }
        if (!container) g_t[n++] = *a;
    }
    g_nt = n;
}

/* MenuClass's own touch zones (MenuClass::MoveWidget 0x3fa9d4): 32 entries of 0x18 bytes at MenuClass+0x8a4 =
 * id, x, y, w, h (ints, virtual coords), flags (bit 3 = a scrolling list zone). A release over a zone puts its id in
 * MenuClass+0xba8 (GameClass+0x35008), which the menu screens compare with button ids (0x142 Yes, 0x143 No, 0x186
 * Back, ...). */
static void name_row(uint64_t g, int on);
static void save_yn_row(uint64_t g, int on);
static int save_yn_up(void);
static void dialog_yn_row(uint64_t g, int on);
#define LABEL_K 0.81f  /* button / DrawWidget labels are drawn at ~0.81 of the game string width (fitted at 16:9 on Original / Arrange, On / Off) */
static int g_name_w[2];  /* measured label widths of Reset to default (0x162) / Accept (0x163), drawString hook; 0 = not yet */
static int g_syn_w[2];  /* measured label widths of the save-scene Yes / No (drawString hook), 0 = not yet */
static void shop_tab_row(uint64_t g, int on);
#define NAME_FIELD_ID 0x10000  /* not a game zone: the name entry's name field (host target) */
static int zone_rect(uint64_t menu, int k, int *id, float r[4], int *flags) {
    uint64_t e = menu + cui_off(CUI_MENU_ZONES) + (uint64_t)k * cui_off(CUI_ZONE_STRIDE);
    *id = cui_rd32(e);
    r[0] = (float)cui_rd32(e + cui_off(CUI_ZONE_X)); r[1] = (float)cui_rd32(e + cui_off(CUI_ZONE_Y)); r[2] = (float)cui_rd32(e + cui_off(CUI_ZONE_W)); r[3] = (float)cui_rd32(e + cui_off(CUI_ZONE_H));
    *flags = cui_rd32(e + cui_off(CUI_ZONE_14));
    return *id != 0 && r[2] > 0 && r[3] > 0;
}
static int zone_by_id(uint64_t menu, int want, float r[4]) {
    for (int k = 0; k < 32; k++) {
        int id, fl;
        if (zone_rect(menu, k, &id, r, &fl) && id == want) return 1;
    }
    return 0;
}
static void menu_zone_targets(uint64_t menu) {
    const int row = ctrlui_active() && cui_rd32(menu + cui_off(CUI_MENU_10)) == 7;
    for (int k = 0; k < 32; k++) {
        int id, fl;
        float r[4];
        if (!zone_rect(menu, k, &id, r, &fl) || (fl & 8)) continue;  /* list zones: not yet */
        if (r[2] * r[3] >= 600.0f * 360.0f) continue;
        if (row && id == 390) continue;  /* the Row page's "Back", which this look doesn't draw: right put the hand there, beside the prompts (M 12-27); B goes back */
        add_target((target_t){T_ZONE, 0, id, 1, 0, 0, r[0], r[1], r[2], r[3]});
    }
}

/* Keypad screens whose cursor the Android build does not draw: the host frame shows it (no input changes). */
static target_t g_shadow;
static int g_shadow_on;
/* the page "Really delete this data?" (save scene mode 2, ORCH 12-26): the game has no cursor there, A is always Yes. In the controller look it is
 * a Yes / No question as the others are: this cursor (1 = No, where it starts each time), any direction moves it, A = the word it stands at, B = No.
 * Yes opens the game's own second question (mode 3, its popup starts on No). The touch look keeps the game's page */
static int g_del_cur = 1;
static int save_mode(uint64_t g) { return g && cui_rd8(g + cui_off(CUI_GAME_4E0C8)) ? (int)cui_rd32(g + cui_off(CUI_GAME_4E0EC)) : -1; }
static int save_del_page(uint64_t g) { return ctrlui_active() && save_mode(g) == 2 && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)); }
static int save_yn_cur(uint64_t g) { return save_mode(g) == 2 ? g_del_cur : cui_rd32(g + cui_off(CUI_GAME_4E0F8)) != 0; }
static void keypad_shadow(uint64_t g) {
    g_shadow_on = 0;
    float r[4];
    if (save_mode(g) != 2) g_del_cur = 1;
    /* save scene mode 10 (resume / load / save "Yes / No"): cursor GameClass+0x4e0f8, 0 = Yes, 1 = No (default No) */
    if (((save_mode(g) == 10 && !cui_rd8(g + cui_off(CUI_GAME_4DEF0))) || save_del_page(g)) && zone_by_id(g + cui_off(CUI_GAME_MENU), save_yn_cur(g) ? 0x143 : 0x142, r)) {
        g_shadow = (target_t){T_ZONE, 0, 0, 1, 0, 0, r[0], r[1], r[2], r[3]};
        g_shadow_on = 1;
    }
}

static int classify_screen(void);
/* owner 12-15: the look is held everywhere but on the free field (ctrlui.c ctrlui_hold): a switch to touch made in a battle, a menu, a
 * shop, a choice, a save list or on the title shows once the player is back on the field or world map; a switch to the pad shows at once */
static int classify(void) {
    int cx = classify_screen();
    static int off = -1;  /* TEST FFD_LOOK_HOLD_OFF=1: no hold (before shots) */
    if (off < 0) off = test_getenv("FFD_LOOK_HOLD_OFF") != NULL;
    uint64_t g = game_ptr();
    int config = g && cui_rd8(g + cui_off(CUI_GAME_MENU)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 8;  /* the Config page (mode 8) */
    ctrlui_hold(off ? 0 : config ? 2 : cx != CX_FIELD);
    return cx;
}
static int classify_screen(void) {
    uint64_t g = game_ptr();
    g_nt = 0;
    g_fb_names[0] = 0;
    g_shadow_on = 0;
    if (!g) return CX_KEYPAD;
    int scene = cui_rd32(g + cui_off(CUI_GAME_175F8));
    static int last_scene = -1;
    if (scene != last_scene) {  /* script tag scene<n> (game.c): 1 title, 3 field, 4 battle */
        char tag[16];
        snprintf(tag, sizeof tag, "scene%d", scene);
        if (g_hook_mark) g_hook_mark(tag);
        last_scene = scene;
    }
    int menu = cui_rd8(g + cui_off(CUI_GAME_MENU)), mode = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10));
    int dialog = cui_rd8(g + cui_off(CUI_GAME_4DEF0)), purchase = cui_rd8(g + cui_off(CUI_GAME_4D968)), save = cui_rd8(g + cui_off(CUI_GAME_4E0C8));
    int was_formation = g_formation;
    g_formation = menu && mode == 7;
    if (was_formation && !g_formation && g_form_list) {
        /* Fable N5: the pointer is from an earlier frame: write only to a list one of this frame's live widgets still holds (the menu page
         * that ended may have freed it, and its memory may be in use again) */
        int live = 0;
        for (int i = 0; menu && !live && i < g_nobs[g_cur]; i++)
            for (uint64_t node = g_obs[g_cur][i].widget ? cui_rd_ptr(g_obs[g_cur][i].widget + cui_off(CUI_WIDGET_20)) : 0; node && !live; node = cui_rd_ptr(node))
                live = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM)) == g_form_list;
        if (live && cui_rd32(g_form_list + cui_off(CUI_ITEM_54)) != 0) {  /* the menu (and its list) is still there */
            cui_wr32(g_form_list + cui_off(CUI_ITEM_54), 0);
            rt_log("padui: Row ended, its list scroll back to the top, frame %d\n", g_hook_frame);
        }
        g_form_list = 0;
    }
    g_config = menu && mode == 8 && !dialog && !save;
    if (!(menu && mode == 0xf)) g_name_auto = 0;  /* step 6i: a new name entry may auto-open its box once again */
    g_battle = scene == 4;
    int menu_fb = menu && (mode == 7 || mode == 8 || mode == 0xf || mode == 0x10);  /* formation (picking is touch only), config, name entry, world map */
    uint64_t fbw[65] = {0}, aux[64];
    int nfb = 0, naux = 0;
    if (g_log > 1) {  /* FFD_PADUI_LOG=2: every change of the live widget set */
        static char last[512];
        char now[512] = "";
        for (int i = 0; i < g_nobs[g_cur]; i++)
            snprintf(now + strlen(now), sizeof now - strlen(now), " %#llx", (unsigned long long)(g_obs[g_cur][i].lr - cui_img_off(0)));
        if (strcmp(now, last)) {
            rt_log("padui: widgets from%s (scene %d menu %d/%d dialog %d save %d), frame %d\n", now, scene, menu, mode, dialog, save, g_hook_frame);
            snprintf(last, sizeof last, "%s", now);
        }
    }
    for (int i = 0; i < g_nobs[g_cur]; i++) {
        obs_t *o = &g_obs[g_cur][i];
        if (!o->widget) continue;  /* freed since it was recorded (padui_freed) */
        int ci = caller_of(o->lr), cls = ci < 0 ? C_UNKNOWN : k_callers[ci].cls;
        if (cls == C_MENU || (cls == C_UNKNOWN && menu)) cls = menu_fb ? C_FB : C_KP;
        if (cls == C_UNKNOWN) {
            static uint64_t logged[16];
            int seen = 0;
            for (int k = 0; k < 16; k++) if (logged[k] == o->lr) seen = 1;
            if (!seen) {
                for (int k = 0; k < 16; k++) if (!logged[k]) { logged[k] = o->lr; break; }
                rt_log("padui: MenuWidget::Update from unknown caller %#llx\n", (unsigned long long)(o->lr - cui_img_off(0)));
            }
            continue;
        }
        if (cls == C_FB) {
            fbw[nfb++] = o->widget;
            size_t l = strlen(g_fb_names);
            snprintf(g_fb_names + l, sizeof g_fb_names - l, "%s%s", l ? "+" : "", ci >= 0 ? k_callers[ci].name : "MenuClass");
        } else if (cls == C_FB_AUX) aux[naux++] = o->widget;
    }
    name_row(g, menu && mode == 0xf && !dialog && !save);  /* owner 12-08 (W16): Reset to default next to Accept in controller mode */
    save_yn_row(g, save && save_yn_up());  /* owner 12-08 night: Yes | No on one row (+ issue #13: the complete dialogs' modes) */
    dialog_yn_row(g, padui_dialog_fit() == 1);  /* owner finding 18: the popup's Yes / No centred on its window */
    shop_tab_row(g, menu && mode == 13 && !dialog && !save);  /* gap step: Buy / Sell zones follow the compact labels */
    if (menu_fb && !dialog && !save) {  /* name entry, config, formation, world map: also the menu's touch zones */
        nfb++;
        size_t l = strlen(g_fb_names);
        snprintf(g_fb_names + l, sizeof g_fb_names - l, "%sMenuClass mode %d", l ? "+" : "", mode);
        menu_zone_targets(g + cui_off(CUI_GAME_MENU));
        /* name entry (NameInputFunc 0x401c50): a tap that is on neither button opens the text box (createEditText),
         * so the name field is a stop of its own (where the game draws the name and its underline) */
        if (mode == 0xf && !cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40))) {  /* the name line = layout record 0x160 (moved in controller mode by enhance.c layout_name) */
            uint64_t tp = cui_rd_ptr(g + cui_off(CUI_GAME_4DE60));
            float nx = 444, ny = 56;
            if (tp) { uint64_t q = tp + 14 * cui_off(CUI_TP_REC_STRIDE) + cui_off(CUI_TP_REC_POS); nx = (float)(int16_t)((cui_rd8(q) << 8) | cui_rd8(q + 1)) - 4; ny = (float)(int16_t)((cui_rd8(q + 2) << 8) | cui_rd8(q + 3)); }
            add_target((target_t){T_ZONE, 0, NAME_FIELD_ID, 1, 0, 0, nx, ny, 136, 28});
        }
    }
    if (nfb) {
        for (int i = 0; i < nfb; i++) if (fbw[i]) widget_targets(fbw[i]);
        for (int i = 0; i < naux; i++) widget_targets(aux[i]);
        drop_containers();
        if (g_nt) return CX_FALLBACK;
    }
    if (scene == 3 && !menu && !dialog && !purchase && !save) return CX_FIELD;
    if (scene == 4) return CX_BATTLE;
    keypad_shadow(g);
    return CX_KEYPAD;
}

int padui_ntargets(void) { return g_nt; }  /* 1.1.3 FFD_LOG_PAD probe (cui_eng113.c) */
int padui_scene(void) {
    uint64_t g = game_ptr();
    return g ? cui_rd32(g + cui_off(CUI_GAME_175F8)) : -1;
}

int padui_minimap(void) {  /* FieldClass::IsMiniMapVisible, read (Settings > Interface > Mini map: its Preview and its greyed rows) */
    const uint64_t g = game_ptr();
    if (!g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 3) return -1;
    if (!cui_rd32(g + cui_off(CUI_GAME_1A15C))) return 0;
    return cui_rd8(g + cui_off(CUI_GAME_FIELD) + cui_off(CUI_FIELD_DC33)) ? 2 : 1;
}

int padui_minimap_flip(void) {
    const uint64_t g = game_ptr();
    if (!g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 3) return -2;
    if (!cui_rd8(g + cui_off(CUI_GAME_FIELD) + cui_off(CUI_FIELD_DC33))) return -1;
    const int on = !cui_rd32(g + cui_off(CUI_GAME_1A15C));
    cui_wr32(g + cui_off(CUI_GAME_1A15C), on);
    return on;
}

/* the title's menu (New Game, Resume ..), not its "press start" page: the touch look draws it on white (host/rifts_title.c) */
int padui_title_menu(void) { return padui_scene() == 1 && g_ctx_kind == CX_FALLBACK && !strncmp(g_fb_names, "TitleScene", 10); }

/* BACKLOG #9 (owner 12-13): the controller look's menu pages (the menu in every mode: items, magic, equipment, status, job, config, shop,
 * world map, name entry; and the save / load page) sit centred above the prompt bar (wsaxis.h ws_menu_off_px). Not battle (no bar) nor
 * the title or the field. Read at draw time (gl1), by the FillRect hooks and by touchq for the touch mapping, so all agree in a frame. */
int padui_menu_page(void) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || cui_rd32(g + cui_off(CUI_GAME_175F8)) == 4) return 0;
    return cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8));
}
int padui_menu_off_px(int win_w, int win_h) { return padui_menu_page() ? ws_menu_off_px(win_w, win_h) : 0; }
int padui_menu_off_touch(void) { return padui_menu_off_px(cui_surface_w(), cui_surface_h()); }
int padui_menu_off_u(void) {
    int w = cui_surface_w(), h = cui_surface_h(), px = padui_menu_off_px(w, h);
    if (!px) return 0;
    float s = ws_box(w, h, NULL, NULL);
    return (int)ceilf((float)abs(px) / s);
}

/* owner 12-08 (walk W16): on the name entry screen (menu mode 0xf) the game's "Reset to default" zone 0x162 (16,100 298x40) moves next to
 * Accept 0x163 (400,240 128x40), one row centred in the 640 window: Reset (168,240 160x40) | Accept (344,240 128x40). Both the DrawWidget draw and
 * the hit test read the zone table (MenuClass+0x8a4), so the entry's rect is rewritten while controller mode is on and put back when it is off. */
void padui_name_label_w(int id, int w) { if ((id == 0x162 || id == 0x163) && w > 0) g_name_w[id - 0x162] = (int)lroundf(w * LABEL_K); }
static void name_row(uint64_t g, int on) {
    /* gap step: with both widths measured, the block [hand slot 29][Reset] 20 [hand 36][Accept] is centred on the name window (zone x 319.7,
     * labels drawn centred in their zones); zones = label + 12 each side. Unmeasured: the W16 rects. */
    static uint64_t menu; static int32_t orig[4], saved;
    int32_t rx = 168, rw = 160, ax = 344, aw = 128;
    if (g_name_w[0] > 0 && g_name_w[1] > 0) {
        float wr = (float)g_name_w[0], wa = (float)g_name_w[1], blk = 29.f + wr + 20.f + 36.f + wa, lr = 319.7f - blk * 0.5f + 29.f;
        float la = lr + wr + 56.f;
        rx = (int32_t)lroundf(lr - 12.f); rw = (int32_t)lroundf(wr + 24.f);
        ax = (int32_t)lroundf(la - 12.f); aw = (int32_t)lroundf(wa + 24.f);
    }
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    for (int k = 0; k < 32; k++) {
        uint64_t e = m + cui_off(CUI_MENU_ZONES) + (uint64_t)k * cui_off(CUI_ZONE_STRIDE);
        int id = (int)cui_rd32(e);
        if (id != 0x162 && id != 0x163) continue;
        int32_t *r = (int32_t *)cui_hptr(e + cui_off(CUI_ZONE_X));
        if (id == 0x163) {
            if (on && ctrlui_active()) { r[0] = ax; r[1] = 240; r[2] = aw; }
            else if (r[1] == 240 && r[0] != 400) { r[0] = 400; r[2] = 128; }  /* back to the game's place */
            continue;
        }
        if (on && ctrlui_active()) {
            if (r[1] != 240) { memcpy(orig, r, sizeof orig); saved = 1; menu = m; }
            r[0] = rx; r[1] = 240; r[2] = rw; r[3] = 40;
        } else if (saved && menu == m && r[1] == 240) {
            memcpy(r, orig, sizeof orig); saved = 0;
        }
    }
}

/* owner 12-08 night: the save scene's Yes / No (zones 0x142 (480,162) / 0x143 (480,219), 152x40, stacked in the File panel; mode 10 = resume /
 * load / overwrite confirm) side by side in controller mode: Yes (437,165 90x40) | No (527,165 60x40). Measured: the File panel centre is zone x ~508 and the
 * scene draws a label ~7 right of its zone centre; with the gap step's rule (hand 36 before its label, ~20 clear after the previous label)
 * the en group (hand + Yes + No) is centred on 508. y 165 = the old Yes row. The test resume tap x 945 (1280 ref; RP5 1418) lands at zone
 * x 482.7 (16:9) / 523.3 (4:3): inside the old Yes (480..632) and the new one (437..527). Frameless there (padui_save_yn), so the
 * narrower rects only change where the labels and the hits are; zone table rewritten like name_row, restored when controller mode goes off. */
/* ---- shared (owner findings 8 / 12): centre a message block and a choice row in a window, both axes. The game's own measures place them
 * (DrawStringMultiLine's block height for the vertical), but the drawn width comes from the renderer (gl1_text_centre_w): the game's width
 * measure runs ~0.65 units per glyph wider than what is drawn (and keeps trailing spaces), so a game-centred line sits left of centre.
 *   padui_centre_v      vertical: window inside [top, bot], the message's glyph box ht, the choice row's label band hr (0: no row), the gap
 *                       between them; returns the message's glyph top, *row_top the label band's top
 *   padui_centre_pair   horizontal: two labels' drawn widths a / b with a gap g between them, centred on cx: their centres
 *   padui_centre_text   around one string draw: (1) before (the caller draws it left-anchored at the wanted centre x), (0) after: the
 *                       renderer centred its glyphs on that x; returns the drawn width in units (0 before the first draw) */
float padui_centre_v(float top, float bot, float ht, float hr, float gap, float *row_top) {
    float grp = ht + (hr > 0 ? gap + hr : 0), t = (top + bot - grp) * 0.5f;
    if (row_top) *row_top = t + ht + gap;
    return t;
}
void padui_centre_pair(float cx, float a, float b, float g, float *ca, float *cb) {
    float l = cx - (a + g + b) * 0.5f;
    *ca = l + a * 0.5f; *cb = l + a + g + b * 0.5f;
}
float padui_centre_text(int on) {
    if (on) { gl1_text_centre(1); return 0; }
    float w = gl1_text_centre_w();
    gl1_text_centre(0);
    return w;
}

/* owner finding 8 (0fb436b): the save scene's confirm (record 0x141's message at y 64 in the window 0x13a (48, h 230), Yes / No at y 165)
 * left the text pinned to the top and the lines left-aligned. In the controller look (mode 10 only: resume, load, overwrite) the message
 * and the Yes / No row are one group centred in the window: glyphs from y + 2.2 to y + h - 1.3 (h = DrawStringMultiLine's measure), a
 * SVM_GAP gap, then the labels (zone y + 10 .. + 24.5); every line and the label pair "Yes ... No" (hand not counted; the hand slot 36 is
 * part of the 56 gap) centred on the window. Measured on the 16:9 shot: window inside 376.5 .. 638.2 x 48.4 .. 276. */
static int save_yn_up(void);
#define SVM_REC_Y 64
#define SVM_GAP 16
#define SVM_ROW_GAP 56.f /* Yes's end to No's start: 20 + the hand slot 36 */
#define SVM_CX 507.35f   /* the window's centre (inside 376.5 .. 638.2) */
static int g_svm_r;  /* the Yes / No row's y for the measured message (0: the 165 default) */
static float g_syn_ink[2], g_syn_c[2], g_syn_zc[2];  /* the labels' drawn widths, wanted centres, their zones' centres */
int padui_save_msg(int y, int h, int *on) {
    uint64_t g = game_ptr();
    *on = 0;
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_4E0C8)) || h <= 0 || h > 200) return y;
    if (!save_yn_up()) return y;  /* the other save-scene modes keep the game's layout */
    *on = 1;
    float rt, t = padui_centre_v(48.4f, 276.f, (float)h - 3.5f, 14.5f, SVM_GAP, &rt);
    g_svm_r = (int)lroundf(rt - 10.f);
    return y - SVM_REC_Y + (int)lroundf(t - 2.2f);
}
int padui_save_msg_x(int x) { return x - 396 + (int)lroundf(SVM_CX); }  /* the message lines' centre x (record x 396) */
/* the label draw (DrawWidget 0x406000) at x = its zone's centre + the widget's draw offset (8 here: MenuClass page dx): that offset, so the
 * zones are placed with it (save_yn_row) and the renderer-centred label lands on its wanted centre */
static float g_syn_off = 8.f;
void padui_save_label_x(int id, int x) { int i = id - 0x142; if ((i == 0 || i == 1) && g_syn_zc[i] > 0) { float o = (float)x - g_syn_zc[i]; if (o > -40.f && o < 40.f) g_syn_off = o; } }
void padui_save_label_w(int id, int w) { if ((id == 0x142 || id == 0x143) && w > 0) g_syn_w[id - 0x142] = (int)lroundf(w * LABEL_K); }
void padui_save_label_ink(int id, float w) { if ((id == 0x142 || id == 0x143) && w > 1.f && w < 300.f) g_syn_ink[id - 0x142] = w; }
static int32_t g_syn_r[2][3];  /* the rects we wrote (x, y, w), to recognise our own entries */
static void save_yn_row(uint64_t g, int on) {
    /* default (labels not measured yet): Yes (437,165 90) | No (527,165 60). Measured: the block [hand slot 36][Yes] 20 [hand slot 36][No] is
     * centred on the File panel (zone x 507.5); a label is drawn ~7 right of its zone centre; the Yes zone also covers the test resume tap
     * points (zone x 482.7 at 16:9, 523.3 at 4:3) and stays inside the old Yes (480..632) there; No starts where Yes ends. */
    int32_t yx = 437, yw = 90, nx = 527, nw = 60;
    if (g_syn_w[0] > 0 && g_syn_w[1] > 0) {
        /* owner 12-14 (finding 8 sheet): the labels "Yes ... No" (not the hand) centred on the window, by their drawn widths once known;
         * each zone's centre is the widget's draw offset left of its label's centre (the label is drawn at zone centre + offset) */
        float wy = g_syn_ink[0] > 0 ? g_syn_ink[0] : (float)g_syn_w[0], wn = g_syn_ink[1] > 0 ? g_syn_ink[1] : (float)g_syn_w[1];
        padui_centre_pair(SVM_CX, wy, wn, SVM_ROW_GAP, &g_syn_c[0], &g_syn_c[1]);
        float cy = g_syn_c[0] - g_syn_off, cn = g_syn_c[1] - g_syn_off;
        float hy = fmaxf(fmaxf(cy - 481.7f, 524.3f - cy), wy * 0.5f + 6.f);
        yx = (int32_t)lroundf(cy - hy); yw = (int32_t)lroundf(2.f * hy);
        nx = yx + yw; nw = (int32_t)lroundf(2.f * (cn - (float)nx));
        if (nw < (int32_t)wn + 12) { nw = (int32_t)wn + 12; nx = (int32_t)lroundf(cn - (float)nw * 0.5f); }  /* still centred on its label */
    }
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    for (int k = 0; k < 32; k++) {
        uint64_t e = m + cui_off(CUI_MENU_ZONES) + (uint64_t)k * cui_off(CUI_ZONE_STRIDE);
        int id = (int)cui_rd32(e);
        if (id != 0x142 && id != 0x143) continue;
        int32_t *r = (int32_t *)cui_hptr(e + cui_off(CUI_ZONE_X));
        int i = id - 0x142, ours = r[0] == g_syn_r[i][0] && r[1] == g_syn_r[i][1] && r[2] == g_syn_r[i][2];
        if (on && ctrlui_active()) {
            if ((r[0] == 480 && r[2] == 152) || ours) {
                r[0] = i ? nx : yx; r[1] = g_svm_r > 0 ? g_svm_r : 165; r[2] = i ? nw : yw;
                g_syn_zc[i] = (float)(r[0] + r[2] / 2);  /* whole, as the game's own: with a half here the measured offset, and so the row, went back and forth each frame (owner 12-23, 4K) */
                g_syn_r[i][0] = r[0]; g_syn_r[i][1] = r[1]; g_syn_r[i][2] = r[2];
            }
        } else if (ours) {
            r[0] = 480; r[1] = i ? 219 : 162; r[2] = 152;
        }
    }
    if (!on) g_svm_r = 0;
}

/* owner findings 18 / 18b: the game's popup dialog (DialogDraw: window 96..544 x 96..256, title y 112, message centred at y 144 (160 with
 * a title), StartDialog's Yes / No = JobsMenuButtons ids 1 / 2, type 3, at x 136 / 352, 152 wide, y 204, label at half the width). In the
 * controller look, for the Yes / No type (GameClass+0x4def4 == 1): the title and message and the Yes / No row are one group (the save
 * confirm's 16 gap, 8b) in a window fitted to it, centred on the canvas: the height from the text's measured block (DrawStringMultiLine,
 * ctrlui_w.c 0x3e88c8) with equal top / bottom margins, the width from the widest of the text, the title and the Yes / No group plus equal
 * side margins (DLG_MIN_W .. the game's 448). Every line and "Yes ... No" are centred by their drawn widths (8b gap; the hand slot is part
 * of it). All in canvas units, so it scales with the UI. The game's rects come back when the look is off. */
#define DLG_CX 320.f
#define DLG_CY 192.f
#define DLG_MV 22.f      /* top / bottom margin, frame inner edge to glyphs (tuned on the shots) */
#define DLG_MH 24.f      /* side margin */
#define DLG_MIN_W 262.f  /* the save confirm's window width */
#define DLG_EDGE 3.f     /* DrawWindow's frame: its inner edge is this far inside the rect */
#define DLG_LAB_T 9.45f  /* a button label's glyph top below the button's y (measured, 16:9) */
#define DLG_LAB_H 15.3f  /* its glyph band */
static int g_dlg_lab;          /* the dialog label being drawn (id 1 / 2), 0 = none */
static float g_dlg_ink[2];     /* their drawn widths */
static float g_dlg_r[2][3];    /* the x / w / y we wrote */
static float g_dlg_row_y = -1; /* the buttons' y (the fitted layout), -1 = the game's 204 */
static float g_dlg_half;       /* that button's half width (the label's centre, button-local) */
void padui_dialog_lab(uint64_t item) { g_dlg_lab = item ? padui_dialog_btn(item) : 0; g_dlg_half = g_dlg_lab ? cui_rdf(item + cui_off(CUI_ITEM_30)) * 0.5f : 0; }
int padui_dialog_lab_on(void) { return g_dlg_lab; }
int padui_dialog_lab_x(void) { return (int)lroundf(g_dlg_half); }
void padui_dialog_ink(float w) { if ((g_dlg_lab == 1 || g_dlg_lab == 2) && w > 1.f && w < 300.f) g_dlg_ink[g_dlg_lab - 1] = w; }
int padui_dialog_btn(uint64_t item) {  /* the popup dialog's Yes (1) / No (2), else 0 */
    uint64_t g = game_ptr();
    if (!g || !item || !cui_rd8(g + cui_off(CUI_GAME_4DEF0))) return 0;
    uint64_t w = cui_rd_ptr(g + cui_off(CUI_GAME_4DEE8));
    if (!w || cui_rd32(item + cui_off(CUI_ITEM_A4)) != 3) return 0;
    int id = (int)cui_rd32(item + cui_off(CUI_ITEM_8));
    if (id != 1 && id != 2) return 0;
    for (uint64_t node = cui_rd_ptr(w + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node))
        if (cui_rd_ptr(node + cui_off(CUI_NODE_ITEM)) == item) return id;
    return 0;
}
/* 0.9.3 (owner 12-26): every message without Yes / No (a text, some with a title above it, and the arrow) gets a window as big as its text too */
#define DLG_ONE_MV 18.f   /* its margins, frame inner edge to glyphs: one line, on all four sides */
#define DLG_ARROW_W 27.f  /* the game's arrow (measured) */
#define DLG_ARROW_H 14.f
int padui_dialog_fit(void) {  /* a popup laid out by us is up: 1 = a Yes / No one, 2 = a message with the arrow */
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_4DEF0))) return 0;
    return cui_rd32(g + cui_off(CUI_GAME_4DEF4)) == 1 ? 1 : 2;
}
/* its widest line as drawn (the game's own measure is some 6 % wider): each line reports it, the next frame's window uses it */
static float g_dlg_line;
static int g_dlg_key[2];
static int g_dlg_count;  /* the lines drawn now are the dialog's (the save page under it draws centred lines too) */
void padui_dialog_count(int on) { g_dlg_count = on; }
void padui_dialog_line(float w) { if (g_dlg_count && w > g_dlg_line && w < 640.f) g_dlg_line = w; }
static float dlg_wide(int tw, int titw) {
    const int same = tw == g_dlg_key[0] && titw == g_dlg_key[1];
    const float w = same && g_dlg_line > 1.f ? g_dlg_line : (float)(tw > titw ? tw : titw) * 0.94f;
    g_dlg_key[0] = tw; g_dlg_key[1] = titw; g_dlg_line = 0;
    return w;
}
/* its arrow: in the window's lower right corner, inside the margin (the game's y goes up and down by 2) */
void padui_dialog_arrow(const int win[4], float *x, float *y) {
    const float bob = *y - 226.f;
    *x = (float)(win[0] + win[2]) - DLG_EDGE - 2.f - DLG_ARROW_W;
    *y = (float)(win[1] + win[3]) - 2.1f - DLG_EDGE - 1.f - DLG_ARROW_H + bob;
}
static void wrf(uint64_t a, float v) { uint32_t u; memcpy(&u, &v, 4); cui_wr32(a, (int32_t)u); }
static float dlg_pair(float c[2]) {  /* the label centres; returns the group's width with Yes's hand slot */
    float wy = g_dlg_ink[0] > 0 ? g_dlg_ink[0] : 30.f, wn = g_dlg_ink[1] > 0 ? g_dlg_ink[1] : 22.f;
    padui_centre_pair(DLG_CX, wy, wn, SVM_ROW_GAP, &c[0], &c[1]);
    return 36.f + wy + SVM_ROW_GAP + wn;
}
static void dialog_yn_row(uint64_t g, int on) {
    uint64_t w = cui_rd_ptr(g + cui_off(CUI_GAME_4DEE8));
    if (!w || !cui_rd8(g + cui_off(CUI_GAME_4DEF0))) { g_dlg_row_y = -1; return; }
    float c[2];
    dlg_pair(c);
    float bw = 2.f * floorf(fminf(152.f, c[1] - c[0]) * 0.5f);  /* even: the label origin (int)(w / 2) is exact */
    for (uint64_t node = cui_rd_ptr(w + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
        int id = it ? padui_dialog_btn(it) : 0;
        if (!id) continue;
        float *r = g_dlg_r[id - 1], x = cui_rdf(it + cui_off(CUI_ITEM_28)), ww = cui_rdf(it + cui_off(CUI_ITEM_30)), y = cui_rdf(it + cui_off(CUI_ITEM_2C));
        int ours = x == r[0] && ww == r[1] && y == r[2];
        if (on) {
            if (!ours && !((id == 1 && x == 136.f) || (id == 2 && x == 352.f))) continue;  /* not the StartDialog layout: leave it */
            r[0] = c[id - 1] - bw * 0.5f; r[1] = bw; r[2] = g_dlg_row_y >= 0 ? g_dlg_row_y : 204.f;
            wrf(it + cui_off(CUI_ITEM_28), r[0]); wrf(it + cui_off(CUI_ITEM_30), r[1]); wrf(it + cui_off(CUI_ITEM_2C), r[2]);
        } else if (ours) {
            wrf(it + cui_off(CUI_ITEM_28), id == 1 ? 136.f : 352.f); wrf(it + cui_off(CUI_ITEM_30), 152.f); wrf(it + cui_off(CUI_ITEM_2C), 204.f);
            r[0] = r[1] = r[2] = -1;
        }
    }
}
/* the fitted layout, at the message's measure: h / tw / lines = DrawStringMultiLine's block (height, game width, lines), titw = the title's
 * game width (0 = none). Out: the window rect, the message block's top (the y DrawStringMultiLine draws its first line at), the title's y;
 * the buttons are placed for this frame's MenuWidget::Draw (after the message in DialogDraw) */
void padui_dialog_layout(int h, int tw, int lines, int titw, int win[4], int *msg_y, int *tit_y) {
    float pitch = lines > 0 ? (float)(h + 2) / (float)lines : 18.f, tb = titw > 0 ? pitch : 0.f;
    float ht = (float)h + tb - 3.5f, grp = ht + SVM_GAP + DLG_LAB_H;  /* glyphs: block top + 2.2 .. top + h - 1.3 (8b); the labels' glyph band */
    if (padui_dialog_fit() == 2) {
        const float m = DLG_EDGE + DLG_ONE_MV, ww = fminf(632.f, dlg_wide(tw, titw) + 2.f * m);
        win[0] = (int)lroundf(DLG_CX - ww * 0.5f); win[2] = (int)lroundf(ww);
        win[1] = (int)lroundf(DLG_CY - (ht + 2.f * m) * 0.5f); win[3] = (int)lroundf(ht + 2.f * m + 2.1f);
        *tit_y = (int)lroundf((float)win[1] + m - 2.2f); *msg_y = *tit_y + (int)lroundf(tb);
        return;
    }
    float c[2], pair = dlg_pair(c), m = DLG_EDGE + DLG_MV;  /* m: frame line to glyphs, both ends */
    float cw = fmaxf(fmaxf((float)tw, (float)titw), pair), ww = fminf(448.f, fmaxf(DLG_MIN_W, cw + 2.f * (DLG_MH + DLG_EDGE)));
    win[0] = (int)lroundf(DLG_CX - ww * 0.5f); win[2] = (int)lroundf(ww);
    win[1] = (int)lroundf(DLG_CY - (grp + 2.f * m) * 0.5f);  /* DrawWindow's lines: top at y, bottom at y + h - 2.1 (measured) */
    win[3] = (int)lroundf(grp + 2.f * m + 2.1f);
    float gt = (float)win[1] + m;  /* the group's top (glyph top) */
    *tit_y = (int)lroundf(gt - 2.2f);
    *msg_y = (int)lroundf(gt - 2.2f + tb);
    g_dlg_row_y = gt + ht + SVM_GAP - DLG_LAB_T;  /* the labels' glyph top is DLG_LAB_T below the button's y */
    uint64_t g = game_ptr();
    if (g) dialog_yn_row(g, 1);
}

/* owner finding 14: every sub-menu page's title sits in a title window like the member pick's (cmdlay.c PK_*: x as its, y -20, h 30, the
 * title's game width + 12 each side), the text centred in it by its drawn width (padui_centre_text). The titles are layout text records
 * (Job 0x47, Ability 0x89, Item 0x92, Equipment 0xa6, Status 0xd2, Help 0x17a, Config 0x19c / 0x19d / 0x207: y 0, h 24 above the page)
 * and DrawMagic's title string (lay_id -1); the member pick's own title text (0x31, its window is record 0x2f) is centred the same way.
 * Controller look, a menu page (not a dialog / the save scene). The window is drawn just before the title text. */
#define TT_Y padui_title_y()
#define TT_H 30
#define TT_PAD 12
static int g_tt_on, g_tt_win[4], g_tt_frame = -100;
/* #16 (owner option 3, 12-14): the title window's y, -20 above the page, but its top never less than 4 units below the screen's top edge:
 * the evened page offset (ws_menu_off_px) leaves only ~17 units above a 16:9 page, so at -20 the window lost its top frame (A, B). The page
 * does not move; the gap from the title to the page shrinks there. Also the member pick's title (cmdlay.c PK_TY). */
#define TT_MIN_TOP 4.0f
int padui_title_y(void) {
    int w = cui_surface_w(), h = cui_surface_h();
    if (w <= 0 || h <= 0) return -20;
    float oy, s = ws_box(w, h, NULL, &oy);
    if (s <= 0.0f) return -20;
    float top = (oy + (float)padui_menu_off_px(w, h)) / s;  /* the page's y 0 below the screen's top edge, in units */
    int y = (int)ceilf(TT_MIN_TOP - top);
    return y > -20 ? y : -20;
}
static int title_rec(int id) {
    return id == 0x47 || id == 0x89 || id == 0x92 || id == 0x99 || id == 0xa6 || id == 0xd2 || id == 0x17a || id == 0x19c || id == 0x19d || id == 0x19e || id == 0x207;  /* 0x19c + page: Config 1-3 (0x19e: owner 12-15, page 3 had none) */
}
int padui_title_fill(int x, int y, int w, int h) {
    return g_hook_frame - g_tt_frame <= 1 && x >= g_tt_win[0] - 2 && x + w <= g_tt_win[0] + g_tt_win[2] + 2 && y >= g_tt_win[1] - 2 && y + h <= g_tt_win[1] + g_tt_win[3] + 2;
}
int padui_title_pre(void *hook, int lay_id, int si, int xi, int yi, int ai) {
    cui_hook_t c = (cui_hook_t)hook;
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    uint64_t anc = cui_hook_arg(c, ai);
    if (lay_id == 0x31) {  /* the member pick's title (x = its window's centre already): centred by drawn width */
        if (cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 0 || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)) != 1) return 0;
        cui_hook_set_arg(c, ai, (anc & ~(uint64_t)7) | 1);
        padui_centre_text(1);
        return g_tt_on = 1;
    }
    if (lay_id >= 0 && !title_rec(lay_id)) return 0;
    uint64_t str = cui_hook_arg(c, si);
    { uint64_t own = portraits_title_str(lay_id); if (!own) own = statuspage_title_str(lay_id); if (own) { str = own; cui_hook_set_arg(c, si, own); } }  /* portraits: the status page's tab says "Status" */
    int w = str ? cui_str_width(c, str) : 0;
    if (w <= 0 || w > 600) return 0;
    uint64_t gfx = cui_rd_ptr(g + cui_off(CUI_GAME_172F8));
    if (!gfx) return 0;
    int x0 = cmdlay_title_x(), ww = w + 2 * TT_PAD;
    int ty = TT_Y, th = TT_H;
    portraits_title_box(lay_id, &x0, &ty, &ww, &th);  /* portraits: the status page's tab at the top right; the Job page's name in a window of its own */
    g_tt_win[0] = x0; g_tt_win[1] = ty; g_tt_win[2] = ww; g_tt_win[3] = th; g_tt_frame = g_hook_frame;
    uint64_t sp = cui_hook_sp(c), a[7] = {g, gfx, (uint64_t)(uint32_t)x0, (uint64_t)(uint32_t)ty, (uint64_t)(uint32_t)ww, (uint64_t)(uint32_t)th, 0xff};
    cui_hook_set_sp(c, (sp - 0x80) & ~(uint64_t)15);  /* the call's stack arguments (1.1.3: y / anchor) stay intact */
    cui_call_nested(c, CUI_FN_DRAW_WINDOW, 7, a);
    cui_hook_set_sp(c, sp);
    cui_hook_set_arg(c, xi, (uint64_t)(uint32_t)(x0 + ww / 2));
    cui_hook_set_arg(c, yi, (uint64_t)(uint32_t)(ty + th / 2));
    cui_hook_set_arg(c, ai, (anc & ~(uint64_t)0x17) | 0x11);  /* left (the renderer centres the glyphs on x), vertically centred */
    padui_centre_text(1);
    return g_tt_on = 1;
}
void padui_title_post(void) { if (g_tt_on) { g_tt_on = 0; padui_centre_text(0); } }
static void to_window(float vx, float vy, float *px, float *py);
int ctrlui_title_menu_box(int r[4]);  /* ctrlui_w.c */
int padui_title_menu_box(int r[4]) {  /* the title's own menu in window pixels (l, t, r, b); 0 = not open */
    int u[4];
    float x0, y0, x1, y1;
    if (!ctrlui_title_menu_box(u)) return 0;
    to_window((float)u[0], (float)u[1], &x0, &y0);
    to_window((float)(u[0] + u[2]), (float)(u[1] + u[3]), &x1, &y1);
    r[0] = (int)(x0 + .5f); r[1] = (int)(y0 + .5f); r[2] = (int)(x1 + .5f); r[3] = (int)(y1 + .5f);
    return 1;
}
int padui_title_page(int r[4]) {  /* the white page behind that menu in window pixels (l, t, r, b), without the black bars; returns the y where the 384 units end */
    const float dx = (float)rt_ws_full_dx(), dy = (float)rt_ws_dy();
    float x0, y0, x1, y1, x, y;
    to_window(-dx, -dy, &x0, &y0);
    to_window(640 + dx, 384 + dy, &x1, &y1);
    to_window(0, 384, &x, &y);
    r[0] = (int)(x0 + .5f); r[1] = (int)(y0 + .5f); r[2] = (int)(x1 + .5f); r[3] = (int)(y1 + .5f);
    return (int)(y + .5f);
}
int padui_title_box(int r[4]) {  /* the last frame's title window in window pixels (l, t, r, b): the Help list's host Controls pill goes after it */
    if (g_hook_frame - g_tt_frame > 1) return 0;
    float x0, y0, x1, y1;
    to_window((float)g_tt_win[0], (float)g_tt_win[1], &x0, &y0);
    to_window((float)(g_tt_win[0] + g_tt_win[2]), (float)(g_tt_win[1] + g_tt_win[3]), &x1, &y1);
    r[0] = (int)x0; r[1] = (int)y0; r[2] = (int)x1; r[3] = (int)y1;
    return x1 > x0 && y1 > y0;
}

/* gap step: the shop's Buy / Sell tab zones (0x2710 (176,26 231x44) / 0x2711 (407,26 231x44), mode 13) follow the compact labels drawn by
 * ctrlui_hooks.c (0x4081c0 / 0x4082a4): each zone = its label + 16 each side, centred on it; the game's halves come back when off */
static float g_tab_d[2], g_tab_w[2];
static int g_tab_ok;
void padui_shop_tabs(float db, float ds, int wb, int ws) { g_tab_d[0] = db; g_tab_d[1] = ds; g_tab_w[0] = (float)wb; g_tab_w[1] = (float)ws; g_tab_ok = 1; }
static void shop_tab_row(uint64_t g, int on) {
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    for (int k = 0; k < 32; k++) {
        uint64_t e = m + cui_off(CUI_MENU_ZONES) + (uint64_t)k * cui_off(CUI_ZONE_STRIDE);
        int id = (int)cui_rd32(e);
        if (id != 0x2710 && id != 0x2711) continue;
        int32_t *r = (int32_t *)cui_hptr(e + cui_off(CUI_ZONE_X)), i = id - 0x2710, ox = i ? 407 : 176;
        if (on && ctrlui_active() && g_tab_ok) {
            if (r[2] == 231 || r[2] == (int32_t)(g_tab_w[i] + 32.f)) {
                float c = (float)ox + 115.5f + g_tab_d[i];
                r[0] = (int32_t)lroundf(c - g_tab_w[i] * 0.5f - 16.f); r[2] = (int32_t)(g_tab_w[i] + 32.f);
            }
        } else if (r[2] != 231 && r[1] == 26 && r[3] == 44) { r[0] = ox; r[2] = 231; }
    }
}

/* ---- focus */
static int same_focus(const target_t *t) {
    return g_focus.valid && t->kind == g_focus.kind && t->item == g_focus.item && t->cell == g_focus.cell &&
           (t->kind == T_CELL || t->id == g_focus.id);  /* an item too: a page change frees its items, and a new one can get the same address (12-17: Options
                                                        * page 2 sometimes opened with the hand on the last row) */
}
static void cui_focus_write(const target_t *t);
static int focus_index(void) {
    for (int i = 0; i < g_nt; i++) if (same_focus(&g_t[i])) return i;
    return -1;
}
static void set_focus(int i) {
    if (!same_focus(&g_t[i]))
        rt_log("padui: focus %s %d (%.0f,%.0f %.0fx%.0f), frame %d\n", kind_name(g_t[i].kind),
               g_t[i].kind == T_CELL ? g_t[i].cell : g_t[i].id, g_t[i].x, g_t[i].y, g_t[i].w, g_t[i].h, g_hook_frame);
    g_focus.valid = 1;
    g_focus.kind = g_t[i].kind;
    g_focus.item = g_t[i].item;
    g_focus.cell = g_t[i].cell;
    g_focus.id = g_t[i].id;
    cui_focus_write(&g_t[i]);
}


/* ---- controller UI step 3 (docs/NOTES.md): the game's own hand on the focused item.
 * Select-first lists (mode 1 / 2) get their own selection (+0xf8) written, so the first A is a tap on the selection = confirm;
 * title rows get GameClass+0x16a0c (the row whose second tap runs it, drawn with the hand by TitleSceneDraw). The two fields are the
 * truth: when the game or a mouse tap changes them, the focus follows (cui_sync). */
#define CFG_PAD 6.0f
#define CFG_WORD_IN 4.0f   /* owner 46: "Fast" (type-8, right-aligned) ends this far inside its box */
#define CFG_HAND_MIN 34.0f /* the hand (27.7 before its label, ink ~22) + 6 clear of the text before it */
#define CFG_GAP 56.0f  /* label end -> next label start: ~20 clear (2-3 characters) + the hand at label - 36 */
#define NCFGV 128
static struct { uint64_t it; float x, w, ax, aw; } g_cfgv[NCFGV];
static int g_ncfgv;
static int cfgv_find(uint64_t it) { for (int i = 0; i < g_ncfgv; i++) if (g_cfgv[i].it == it) return i; return -1; }
static uint64_t g_rowtry;  /* cui_focus_write: one try per focused member */
static int padui_freed_more(uint64_t p, size_t n) {
    int d = 0;
    for (int i = 0; i < g_ncfgv; i++) if (g_cfgv[i].it >= p && g_cfgv[i].it < p + n) { g_cfgv[i--] = g_cfgv[--g_ncfgv]; d++; }
    if (g_form_list >= p && g_form_list < p + n) { g_form_list = 0; d++; }
    /* the pad targets of this tick are read again by the draw (ASan 12-22: B closed a page, padui_hand_draw read its freed item) */
#define IN(v) ((v) >= p && (v) < p + n)
    for (int i = 0; i < g_nt; i++) if (IN(g_t[i].item) || IN(g_t[i].owner)) { g_t[i] = (target_t){.kind = -1}; d++; }  /* no kind: every reader passes it */
    if (IN(g_shadow.item) || IN(g_shadow.owner)) { g_shadow = (target_t){.kind = -1}; d++; }
#undef IN
    if (g_rowtry >= p && g_rowtry < p + n) { g_rowtry = 0; d++; }
    return d;
}
static int g_hand_drawn;  /* a game hand was drawn (or is drawn by the game) this frame: the thin outline stays away */

/* the title's menu: up = open, it takes a choice (state 3); shown = it is in the picture, too while the title fades out after a choice (10) and in
 * again on the way back (11), as TitleSceneDraw has it. What only belongs to its look asks for shown: with up the lines under the rows, the words'
 * other place and a second hand were there during the fades (owner, 12-28) */
static int title_menu(uint64_t *widget, int shown) {
    uint64_t g = game_ptr();
    if (!g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 1) return 0;
    const int st = (int)cui_rd32(g + cui_off(CUI_GAME_17634));
    if (st != 3 && !(shown && (st == 10 || st == 11))) return 0;
    uint64_t w = cui_rd_ptr(g + cui_off(CUI_GAME_169E8));
    if (widget) *widget = w;
    return w != 0;
}
/* TitleScene's step: 0 start, 1 touch to start, 2 the slide to the menu, 3 the menu. After those: 4 it ends, 10 / 11 the fade to the save list and back, 0x3e9 a save that
 * can't be read, 0x7d0 a page of the web. -1 = another scene */
int padui_title_step(void) {
    const uint64_t g = game_ptr();
    return !g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 1 ? -1 : (int)cui_rd32(g + cui_off(CUI_GAME_17634));
}
/* how far the title has come up, 0..1: the game's own copyright line fades in this way (TitleSceneDraw 0x3db8f4 / 0xbe244: 30 ticks of its clock) */
float padui_title_fade(void) {
    const uint64_t g = game_ptr();
    const int t = g ? (int)cui_rd32(g + cui_off(CUI_GAME_169E4)) : 0;
    return t <= 0 ? 0 : t >= 30 ? 1 : (float)t / 30;
}
static int title_menu_up(uint64_t *widget) { return title_menu(widget, 0); }
static int title_menu_shown(uint64_t *widget) { return title_menu(widget, 1); }
static int title_item_of(const target_t *t, int shown) {
    uint64_t w;
    if (t->kind != T_ITEM || t->id == 5 || !title_menu(&w, shown)) return 0;
    for (uint64_t node = cui_rd_ptr(w + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) if (cui_rd_ptr(node + cui_off(CUI_NODE_ITEM)) == t->item) return 1;
    return 0;
}
static int title_item(const target_t *t) { return title_item_of(t, 0); }
/* owner 12-14 (v0.1.5, BACKLOG #15: "touch UI with a controller, you can't move up or down"): in the touch look the pad's focus on
 * touch-only pages moved only a thin outline while the game's own hand stayed put (member pick, Config). The hand follows the pad focus
 * in every look once the pad is in use (ctrlui_off_pad: set by a pad / key press, cleared by a touch / click). */
int ctrlui_off_pad_on(void);
void ctrlui_off_pad(int on);
static int pad_nav(void) { return ctrlui_active() || ctrlui_off_pad_on(); }
int padui_pad_nav(void) { return pad_nav(); }  /* ctrlui_hooks.c: the member pick's hand in the touch look (#15) */
static void cui_focus_write(const target_t *t) {
    if (!pad_nav()) return;
    if (t->kind == T_CELL && (t->mode == 1 || t->mode == 2) && cui_rd32(t->item + cui_off(CUI_ITEM_F8)) != t->cell) cui_wr32(t->item + cui_off(CUI_ITEM_F8), t->cell);
    if (title_item(t) && cui_rd32(game_ptr() + cui_off(CUI_GAME_16A0C)) != t->id) cui_wr32(game_ptr() + cui_off(CUI_GAME_16A0C), t->id);
    /* walk W3 (12-08): Config rows are select-first: the widget's current item (MenuWidget+0x10, owner) must be the tapped item or
     * the tap only selects it (Help / Return to title needed A twice; the description lagged one row). Same idea as +0xf8 above. */
    if (g_config && t->kind == T_ITEM && t->owner && cui_rd_ptr(t->owner + cui_off(CUI_OWNER_ITEM)) != t->item) cui_wr_ptr(t->owner + cui_off(CUI_OWNER_ITEM), t->item);
}
static void cui_sync(void) {
    if (!pad_nav() || g_ctx_kind != CX_FALLBACK) return;
    int fi = focus_index();
    if (fi < 0) return;
    target_t *t = &g_t[fi];
    if (t->kind == T_CELL && (t->mode == 1 || t->mode == 2)) {
        int sel = cui_rd32(t->item + cui_off(CUI_ITEM_F8));
        if (sel < 0 || sel == t->cell) cui_focus_write(t);
        else for (int k = 0; k < g_nt; k++)
            if (g_t[k].kind == T_CELL && g_t[k].item == t->item && g_t[k].cell == sel) { set_focus(k); break; }
    } else if (title_item(t)) {
        int cur = cui_rd32(game_ptr() + cui_off(CUI_GAME_16A0C));
        if (cur < 0 || cur == t->id) cui_focus_write(t);
        else for (int k = 0; k < g_nt; k++)
            if (g_t[k].kind == T_ITEM && g_t[k].id == cur && title_item(&g_t[k])) { set_focus(k); break; }
        g_hand_drawn = 1;  /* TitleSceneDraw draws the hand at the row in 0x16a0c (states 3, 10, 11) */
    } else if (title_item_of(t, 1)) g_hand_drawn = 1;
}

/* JobsMenuListControl::Draw (ctrlui_hooks.c, 0x3f4f8c): the list holding the focus draws the game's hand at the focused cell */
static int g_side_win;  /* issue #16: the Row / Defend side window open (side_keys): the cursor is in it, the command list draws no hand */
int padui_list_hand(uint64_t list, int *col, int *row) {
    if (!pad_nav() || g_ctx_kind != CX_FALLBACK || padui_modal) return 0;
    if (g_side_win) { g_hand_drawn = 1; return 0; }  /* (the side window draws the hand: no outline either) */
    int fi = focus_index();
    if (fi < 0 || g_t[fi].kind != T_CELL || g_t[fi].item != list) return 0;
    /* walk W19 had no list hand (the lit row was the cue); B69 (owner 12-14): the rows have no frames now, the hand marks the row */
    int cols = cui_rd32(list + cui_off(CUI_ITEM_A8));
    if (cols < 1) cols = 1;
    *col = g_t[fi].cell % cols;
    *row = g_t[fi].cell / cols;
    g_hand_drawn = 1;
    return 1;
}

static int equip_focus(int *cur);
static int equip_hand_draw(cui_hook_t c, uint64_t g, const target_t *t) {  /* the battle's equipment change: the hand before the chosen hand's label */
    int cur;
    if (!equip_focus(&cur)) return 0;
    const float x = ctrlui_active() ? ctrlui_eq_label_left(cur) - 32.0f : t->x + (cur ? 294.0f : 0.0f) - 16.0f;
    uint64_t a[4] = {g, (uint64_t)(uint32_t)(int32_t)lroundf(x), (uint64_t)(uint32_t)(int)(t->y + t->h * 0.5f - 16.0f), (uint64_t)(uint32_t)cui_rd32(g + cui_off(CUI_GAME_17540))};
    cui_call_nested(c, CUI_FN_HAND_DRAW, 4, a);
    g_hand_drawn = 1;
    return 1;
}

/* end of MainDraw (ctrlui_hooks.c, 0x3d8c70): the game's hand (GameClass::DrawMoveCursor 0x3e918c, the art and bounce of every list hand)
 * 16 px left of the focused item's left edge (as the title rows do), centred vertically. Lists and title rows draw their own, the item-use list (mode 3) too. */
void padui_hand_draw(cui_hook_t c) {
    if (!pad_nav() || padui_modal) return;
    target_t *t = NULL;
    if (g_ctx_kind == CX_KEYPAD && g_shadow_on) t = &g_shadow;
    else if (g_ctx_kind == CX_FALLBACK) {
        int fi = focus_index();
        if (fi < 0) return;
        t = &g_t[fi];
        if (t->kind == T_CELL || t->mode == 3 || title_item_of(t, 1)) return;
    } else return;
    uint64_t g = game_ptr();
    if (!g || !t->vis) return;
    if (equip_hand_draw(c, g, t)) return;
    float hx = t == &g_shadow ? 52.0f : 16.0f;  /* the save-scene Yes / No pills carry an icon at their left end: the hand stands before the pill */
    float bx = t->x;
    if (t == &g_shadow) {  /* frameless (padui_save_yn): the hand 36 before the label (drawn ~7 right of the zone centre); before W2-style if not measured */
        int cur = save_yn_cur(g);
        bx = g_syn_w[cur] > 0 ? t->x + t->w * 0.5f + 7.0f - g_syn_w[cur] * 0.5f - 20.0f : t->x + t->w * 0.5f - 30.0f;
        hx = 16.0f;
    }
    if (t->kind == T_ITEM && t->item && cui_rd32(t->item + cui_off(CUI_ITEM_A4)) == 6 && cfgv_find(t->item) >= 0 && ctrlui_active()) hx = 36.0f - CFG_PAD;  /* gap step: the hand at label - 36 (as the save / name rows) */
    if (t->kind == T_ITEM && t->item && cui_rd32(t->item + cui_off(CUI_ITEM_A4)) == 3 && padui_frameless_button(t->item)) {  /* walk W2: no pill, the hand stands before the centred label */
        const int id = padui_dialog_btn(t->item);  /* 36 before the word's first letter, the room dlg_pair leaves for it (46 before its middle touched long words: いいえ, 아니오) */
        bx = t->x + t->w * 0.5f - (id && g_dlg_ink[id - 1] > 0 ? g_dlg_ink[id - 1] * 0.5f + 20.0f : 30.0f); hx = 16.0f;
    }
    if (t->kind == T_ZONE && t->id == 0x163 && padui_frame_hidden(0x163)) bx = t->x + t->w * 0.5f - 60.0f;  /* walk W16: Accept, frameless */
    if (t->kind == T_ZONE && (t->id == 0x162 || t->id == 0x163) && padui_frame_hidden(t->id) && g_name_w[t->id - 0x162] > 0) {
        bx = t->x + t->w * 0.5f - g_name_w[t->id - 0x162] * 0.5f - 20.0f; hx = 16.0f;  /* gap step: 36 before the label */
    }
    if (t->kind == T_ZONE && t->id == NAME_FIELD_ID) hx = 36.0f;  /* walk W16: the hand stood on the name's first letter */
    /* a row of a scrolling list: where the list was drawn this frame (motion smoothing), not where the game has it */
    const float oy = t->owner ? interp_more_small_off((uintptr_t)t->owner, 1) : 0;
    uint64_t a[4] = {g, (uint64_t)(uint32_t)(bx < hx ? 0 : (int)(bx - hx)), (uint64_t)(uint32_t)(int)(t->y + oy + t->h * 0.5f - 16.0f), (uint64_t)(uint32_t)cui_rd32(g + cui_off(CUI_GAME_17540))};
    cui_call_nested(c, CUI_FN_HAND_DRAW, 4, a);
    g_hand_drawn = 1;
}

static void scroll_to(uint64_t list, int cell);
static int g_wm_tab_hold;  /* until this tick a world-map list that comes up is the one after a tab switch (worldmap_tab_sync) */
static int g_eq_stay = -1;  /* until this tick the new list of the equipment change keeps the hand cursor on the hands (Left / Right there) */
static int equip_change(int *cur);
static int equip_header(void) {  /* the target of the equipment change's two hands, -1 = none */
    int c;
    if (!equip_change(&c)) return -1;
    const uint64_t el = cui_rd_ptr(game_ptr() + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_EQLIST));
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM && g_t[i].item == el) return i;
    return -1;
}
static int default_focus(void) {
    if (g_tick < g_eq_stay) { const int i = equip_header(); if (i >= 0) return i; }
    /* the new tab's list can come up a tick after worldmap_tab_sync reset the old one, with the old row still in +0xf8 (12-17: the hand on row 2
     * after Dungeon -> Town, depending on the new list's address): it starts at row 0 */
    if (g_tick < g_wm_tab_hold && worldmap_live())
        for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_CELL && g_t[i].cell == 0) {
            cui_wr32(g_t[i].item + cui_off(CUI_ITEM_F8), 0);
            scroll_to(g_t[i].item, 0);
            return i;
        }
    /* a known confirm button (name entry OK 0x163), No in a two-button dialog (id 2: discard, suspend, ... default to
     * the harmless answer, as the save scene's own keypad Yes/No does), a list's own selection, the first visible list
     * cell, then the top-left visible target */
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ZONE && g_t[i].id == 0x163 && g_t[i].vis) return i;
    if (!strncmp(g_fb_names, "DialogExec", 10))
        for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM && g_t[i].id == 2 && g_t[i].vis) return i;
    for (int i = 0; i < g_nt; i++) {
        target_t *t = &g_t[i];
        if (t->kind == T_CELL && t->vis && cui_rd32(t->item + cui_off(CUI_ITEM_F8)) == t->cell) return i;
    }
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_CELL && g_t[i].vis) return i;
    for (int i = 0; i < g_nt; i++) if (g_t[i].mode == 3 && g_t[i].vis && cui_rd32(g_t[i].owner + cui_off(CUI_OWNER_EC)) == g_t[i].id) return i;
    int best = -1;
    for (int i = 0; i < g_nt; i++) {
        if (!g_t[i].vis || nav_skip(&g_t[i])) continue;
        if (best < 0 || g_t[i].y + 4 < g_t[best].y || (fabsf(g_t[i].y - g_t[best].y) <= 4 && g_t[i].x < g_t[best].x)) best = i;
    }
    return best;
}


static void scroll_to(uint64_t list, int cell) {
    uint64_t a[2] = {list, (uint64_t)(uint32_t)cell};
    cui_call(CUI_FN_SET_VIEW_ENABLE_ITEM, 2, a);  /* JobsMenuListControl::SetViewEnableItemID */
}

static void tap_zone_id(uint64_t menu, int want, const char *key);
static void menu_se(int id) {
    uint64_t g = game_ptr(), a[2] = {g + cui_off(CUI_GAME_SOUND), (uint64_t)id};
    if (g) cui_call(CUI_FN_RESERVE_SE, 2, a);  /* SoundCtrlClass::ReserveSE: 1 cursor, 3 not possible */
}
static void cursor_se(void) { menu_se(1); }
/* 0.9.3: the Job page after A on a job, second view (Left / Right): the job's 20 levels, five in sight. The game scrolls them with a finger only: Up / Down
 * one level */
static void job_levels_scroll(int *p) {
    const uint64_t g = game_ptr(), m = g ? g + cui_off(CUI_GAME_MENU) : 0;
    if (!m || !cui_rd8(m) || cui_rd32(m + cui_off(CUI_MENU_10)) != 1 || cui_rd32(m + cui_off(CUI_MENU_40)) != 2 || cui_rd32(m + 0x2c) != 1 || (!p[PB_UP] && !p[PB_DOWN])) return;
    const int pitch = cui_rd32(m + cui_off(CUI_MENU_BF4)), most = pitch * cui_rd32(m + cui_off(CUI_MENU_BE8)) - cui_rd32(m + cui_off(CUI_MENU_BF8)), was = cui_rd32(m + cui_off(CUI_MENU_BE4));
    int v = was + (p[PB_DOWN] ? pitch : -pitch);
    if (v > most) v = most;
    if (v < 0) v = 0;
    p[PB_UP] = p[PB_DOWN] = 0;
    if (v != was) { cui_wr32(m + cui_off(CUI_MENU_BE4), v); cursor_se(); }
}
static int g_sound_want, g_name_accept;
void padui_sound(int se) { g_sound_want = se; }
void padui_name_accept(void) { g_name_accept = 1; }
int padui_name_mode(void) {
    const uint64_t g = game_ptr(), m = g ? g + cui_off(CUI_GAME_MENU) : 0;
    return m && cui_rd8(m) && cui_rd32(m + cui_off(CUI_MENU_10)) == 0xf;
}
int padui_name_soon(void) { return !g_name_auto && ctrlui_active() && padui_name_mode() && !cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)); }
int padui_name_info(padui_name_t *o) {
    if (!padui_name_mode()) return 0;
    const uint64_t m = game_ptr() + cui_off(CUI_GAME_MENU), def = cui_rd_ptr(m + cui_off(CUI_MENU_NAME_DEF)), text = cui_rd_ptr(m + cui_off(CUI_MENU_NAME_TEXT));
    memset(o, 0, sizeof *o);
    o->who = (int)cui_rd32(m + cui_off(CUI_MENU_NAME_WHO));
    if (o->who < 0 || o->who > 15) return 0;
    if (def) snprintf(o->def, sizeof o->def, "%s", cui_cstr(def));
    if (text) snprintf(o->text, sizeof o->text, "%s", cui_cstr(text));
    return 1;
}
static void name_step(void) {  /* a tick: the sound asked for, and Accept once the game has taken the name back from the page */
    static int wait;
    const uint64_t g = game_ptr();
    if (g_sound_want) menu_se(g_sound_want);
    g_sound_want = 0;
    if (!g_name_accept) { wait = 0; return; }
    if (!padui_name_mode()) { g_name_accept = 0; return; }
    if (cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)) || wait-- > 0) return;
    tap_zone_id(g + cui_off(CUI_GAME_MENU), 0x163, "name page");
    wait = 20;
}
/* the main menu's hero pick (MenuClass mode 0, +0x40 == 1; +0x38 = the hero): the game reads the d-pad there itself, but moves its hand without a sound, the
 * only list of its menus that does (owner 12-23) */
static void pick_sound(void) {
    static int last = -1;
    const uint64_t g = game_ptr(), m = g ? g + cui_off(CUI_GAME_MENU) : 0;
    const int pick = m && (padui_scene() == 3) && cui_rd8(m) && cui_rd32(m + cui_off(CUI_MENU_10)) == 0 && cui_rd32(m + cui_off(CUI_MENU_40)) == 1;
    const int at = pick ? (int)cui_rd32(m + cui_off(CUI_MENU_38)) : -1;
    if (at >= 0 && last >= 0 && at != last && pad_nav()) cursor_se();
    last = at;
}

/* Focus moved onto target i. A list whose first tap only selects (mode 1/2: battle targets, ...) gets its own
 * selection moved too, as the game's swipe code does (+0xf8 = index, SE, SetViewEnableItemID): the game draws its
 * own cursor there, and one A (a tap on the selected cell) confirms. */
static void focus_to(int i) {
    target_t *t = &g_t[i];
    if (t->kind == T_CELL && (t->mode == 1 || t->mode == 2) && cui_rd32(t->item + cui_off(CUI_ITEM_F8)) != t->cell) {
        cui_wr32(t->item + cui_off(CUI_ITEM_F8), t->cell);
        cursor_se();
        scroll_to(t->item, t->cell);
    } else {
        if (i != focus_index()) cursor_se();  /* our focus alone moves here (title, Yes / No, Config, choices, Row, who gets the item): the game was silent (owner 12-23) */
        if (t->kind == T_CELL && !t->vis) scroll_to(t->item, t->cell);
    }

    set_focus(i);
}

static void tap_focus(void);
/* issue #5: a JobsMenuItemListControl (TouchDown class, as itemlist_children). Issue #6 (crash, v0.1.2): on the game's Config page a
 * target's owner is its MenuWidget (walk W3, widget_targets), which has no vtable: reading one there crashed on Up / Down. Only item
 * owners (panel / item-list children) are asked. */
static int is_itemlist(uint64_t it) {
    if (!it || g_config) return 0;
    for (int i = 0; i < g_nobs[g_cur]; i++) if (g_obs[g_cur][i].widget == it) return 0;  /* a MenuWidget of this tick (no vtable), whatever the page */
    return cui_rd_ptr(cui_rd_ptr(it) + cui_off(CUI_VT_TOUCHDOWN)) == cui_img(CUI_IMG_TD_ITEMLIST);
}
/* issue #5: scroll the list (+0x54, the y offset itemlist_children adds; 0 at the top, negative further down) so the row t (rect as built
 * this tick) lies inside the list's view; the targets are rebuilt next tick with the new offset */
static void itemlist_show(uint64_t it, const target_t *t) {
    float y = cui_rdf(it + cui_off(CUI_ITEM_2C)), h = cui_rdf(it + cui_off(CUI_ITEM_34)), s = cui_rdf(it + cui_off(CUI_ITEM_54)), ns = s;
    float cy = y + s + cui_rdf(t->item + cui_off(CUI_ITEM_2C)), ch = cui_rdf(t->item + cui_off(CUI_ITEM_34));  /* the row, unclipped */
    if (cy < y) ns += y - cy;
    else if (cy + ch > y + h) ns -= cy + ch - (y + h);
    if (ns > 0) ns = 0;
    if (ns == s) return;
    uint32_t v;
    memcpy(&v, &ns, 4);
    cui_wr32(it + cui_off(CUI_ITEM_54), (int32_t)v);
    if (g_formation) g_form_list = it;  /* reset when the Row screen ends (classify) */
    rt_log("padui: item list scroll %.0f -> %.0f for row %d, frame %d\n", s, ns, t->id, g_hook_frame);
}
static int is_slider(const target_t *t) {
    return t->kind == T_ITEM && cui_rd_ptr(cui_rd_ptr(t->item) + cui_off(CUI_VT_TOUCHDOWN)) == cui_img(CUI_IMG_TD_HBAR);
}

static int g_fresh[PB_COUNT];  /* this tick's pulse is a new press (not the auto-repeat of a held direction; pulse_of) */
/* issue #16 (owner 12-21, the classic battle menu corrected): the battle's lists (commands, targets, magic / items) */
static int battle_lists(void) {
    return padui_scene() == 4 && g_ctx_kind == CX_FALLBACK && (!strncmp(g_fb_names, "Battle", 6) || !strncmp(g_fb_names, "SelectTargetExec", 16) ||
                                                               !strncmp(g_fb_names, "StartBattleMenuSkill", 20));
}
static int all_row(const target_t *t);
static void move_focus(int dir) {
    int fi = focus_index();
    if (fi < 0) { fi = default_focus(); if (fi >= 0) set_focus(fi); return; }
    target_t *f = &g_t[fi];
    if ((dir == PB_LEFT || dir == PB_RIGHT) && is_slider(f)) {
        /* slider: value +0xa8 in 0..+0xa4; a tap without movement only commits it (TouchUp -> widget result) */
        int max = cui_rd32(f->item + cui_off(CUI_ITEM_A4)), v = cui_rd32(f->item + cui_off(CUI_ITEM_A8)), step = max >= 10 ? max / 10 : 1;
        v += dir == PB_LEFT ? -step : step;
        v = v < 0 ? 0 : v > max ? max : v;
        cui_wr32(f->item + cui_off(CUI_ITEM_A8), v);
        rt_log("padui: slider %d = %d / %d, frame %d\n", f->id, v, max, g_hook_frame);
        tap_focus();
        return;
    }
    if (f->kind == T_CELL && f->cell == 0 && (dir == PB_LEFT || dir == PB_RIGHT) && cui_rd8(f->item + cui_off(CUI_ITEM_B8)) == 1 && cui_rd32(f->item + cui_off(CUI_ITEM_A8)) > 1) return;  /* walk W17: the full-width header row */
    if (f->kind == T_CELL) {  /* grid move inside the list first */
        int cols = cui_rd32(f->item + cui_off(CUI_ITEM_A8)), count = cui_rd32(f->item + cui_off(CUI_ITEM_C0)), i = f->cell, ni = -1;
        if (cols < 1) cols = 1;
        if (dir == PB_LEFT && i % cols > 0) ni = i - 1;
        if (dir == PB_RIGHT && i % cols < cols - 1 && i + 1 < count) ni = i + 1;
        if (dir == PB_UP && i - cols >= 0) ni = i - cols;
        if (ni > 0 && ni < cols && cui_rd8(f->item + cui_off(CUI_ITEM_B8)) == 1) ni = dir == PB_UP ? 0 : -1;  /* walk W17: the header row is cell 0 only */
        if (dir == PB_DOWN && i + cols < count) ni = i + cols;
        /* issue #16: in a battle Up on the first row goes to the last, Down on the last to the first (the same column); a new press only, a
         * held direction stops at the end. A header row (cell 0 alone, +0xb8 == 1) counts as the first row */
        const int head = cui_rd8(f->item + cui_off(CUI_ITEM_B8)) == 1;
        if (ni >= 0 && dir == PB_DOWN && all_row(f) == 0) {  /* a target list's All row is reached by the side key only (below) */
            for (int k = 0; k < g_nt; k++) if (g_t[k].kind == T_CELL && g_t[k].item == f->item && g_t[k].cell == ni && all_row(&g_t[k]) == 1) { ni = -1; break; }
        }
        if (ni < 0 && (dir == PB_UP || dir == PB_DOWN) && g_fresh[dir] && battle_lists() && count > 1) {
            int last = count - 1;
            for (int k = 0; k < g_nt; k++) if (g_t[k].kind == T_CELL && g_t[k].item == f->item && g_t[k].cell == last && all_row(&g_t[k]) == 1) { last--; break; }
            if (dir == PB_UP) {
                if (head && i == 0) ni = last - last % cols;
                else { int c = i % cols; ni = c + (last - c) / cols * cols; if (ni > last || ni < 0) ni = last; if (head && ni > 0 && ni < cols) ni = 0; }
            } else ni = head ? 0 : i % cols;
            if (ni == i || ni > last) ni = -1;
            else rt_log("padui: battle list wraps %s: cell %d -> %d, frame %d\n", dir == PB_UP ? "up" : "down", i, ni, g_hook_frame);
        }
        if (ni >= 0) {
            for (int k = 0; k < g_nt; k++)
                if (g_t[k].kind == T_CELL && g_t[k].item == f->item && g_t[k].cell == ni) {
                    focus_to(k);
                    return;
                }
        }
    }
    /* issue #5 (asbel12, 12-13): the rows of a JobsMenuItemListControl (the Row screen's 8 members, the Item menu's use-on-member list)
     * step by index with Up / Down, and a row outside the list's view is scrolled into it (itemlist_show): the game scrolls these lists
     * only on touch drags, and the spatial move below skips rows that are not visible, so with more than ~5 members the lower ones
     * could not be reached with a pad (B56). */
    if (f->kind == T_ITEM && f->owner && (dir == PB_UP || dir == PB_DOWN) && (is_itemlist(f->owner) || g_formation)) {
        int best_k = -1;
        for (int k = 0; k < g_nt; k++) {
            target_t *t = &g_t[k];
            if (k == fi || t->kind != T_ITEM || t->owner != f->owner) continue;
            if (dir == PB_DOWN ? t->id > f->id && (best_k < 0 || t->id < g_t[best_k].id) : t->id < f->id && (best_k < 0 || t->id > g_t[best_k].id)) best_k = k;
        }
        if (best_k >= 0) {
            if (!g_t[best_k].vis) itemlist_show(f->owner, &g_t[best_k]);
            focus_to(best_k);
        }
        return;  /* ORCH 12-13: past the first / last row the focus stays on it (the spatial move below found the button bar or a hidden
                  * Back under the 8th member, and A A then acted elsewhere) */
    }
    /* spatial: nearest visible target whose centre lies in that direction */
    float fx = f->x + f->w / 2, fy = f->y + f->h / 2, best_score = 1e30f;
    int best = -1;
    for (int k = 0; k < g_nt; k++) {
        target_t *t = &g_t[k];
        if (k == fi || !t->vis || nav_skip(t) || (f->kind == T_CELL && t->kind == T_CELL && t->item == f->item)) continue;
        float dx = t->x + t->w / 2 - fx, dy = t->y + t->h / 2 - fy, along, across;
        switch (dir) {
        case PB_UP: along = -dy; across = dx; break;
        case PB_DOWN: along = dy; across = dx; break;
        case PB_LEFT: along = -dx; across = dy; break;
        default: along = dx; across = dy; break;
        }
        if (along < 1.0f) continue;
        float score = along + 2.0f * fabsf(across);
        if (score < best_score) { best_score = score; best = k; }
    }
    if (best >= 0) focus_to(best);
}

/* ---- taps: down now, up two ticks later */
void (*padui_touch)(int action, float x, float y);
static int g_tap_up_tick = -1, g_tap_hero = -1;  /* g_tap_hero: the last tick in which the game may answer our tap on a hero (Item) */
int padui_hero_tap(void) { return g_tick <= g_tap_hero; }
static float g_tap_x, g_tap_y;
/* 1.2.0 engine side of cui_surface_w / _h (cui_eng.h) */
int cui_sw = 1280, cui_sh = 720;
void padui_surface(int w, int h) { cui_sw = w; cui_sh = h; }

static void to_surface(float vx, float vy, float *px, float *py) {
    float s = ws_box(cui_surface_w(), cui_surface_h(), NULL, NULL);  /* the fit box, or the whole-scale box with scaling=pixel */
    float lf = rt_bui_large_f();
    if (lf > 0.0f) s = lf * fminf((float)cui_surface_w() / 640.0f, (float)cui_surface_h() / 384.0f);  /* F1 Large: the battle UI is drawn in the fit box x f
                                                                                                    * (the host hands padui's taps to the game unconverted) */
    int vpw = (int)(s * 640.0f), vph = (int)(s * 384.0f);
    int ox = (int)(((float)cui_surface_w() - s * 640.0f) * 0.5f), oy = (int)(((float)cui_surface_h() - s * 384.0f) * 0.5f);
    *px = (float)ox + vx * (float)vpw / 640.0f;
    *py = (float)oy + vy * (float)vph / 384.0f;
}

/* owner 12-24 (Buttons in battle): what Android's overlay asks about a touch-look battle: a list that lies under the stick, and where the game's own
 * buttons are (JobsMenuButtons: 7 the member's name, 2 Back, below 0 the target list's small ones), so that a touch there is the game's. The name
 * entry page's own (Reset to default, Accept, the name line) likewise: the stick and Y lie on them */
static void touch_battle_step(int cx) {
    static int gone;
    const int battle = padui_scene() == 4 && !ctrlui_active(), name = !battle && !ctrlui_active() && padui_name_mode();
    if (!battle) g_list_open = gone = 0;
    else if (cx == CX_FALLBACK) { g_list_open = strstr(g_fb_names, "BattleMenuSkill") || strstr(g_fb_names, "BattleMenuItem") || strstr(g_fb_names, "BattleMenuEquipChange"); gone = 0; }
    else if (g_list_open && ++gone > 15) g_list_open = 0;  /* a tick or two without any window lie between two of them */
    int n = 0;
    for (int i = 0; (battle || name) && cx == CX_FALLBACK && i < g_nt && n < N_GAME_BTN; i++) {
        const target_t *t = &g_t[i];
        if (name ? t->kind != T_ZONE || !(t->id == 0x162 || t->id == 0x163 || t->id == NAME_FIELD_ID)
                 : t->kind != T_ITEM || !t->vis || !(t->id == 7 || t->id == 2 || (t->id <= -2 && t->id >= -5))) continue;
        float x0, y0, x1, y1;
        to_surface(t->x, t->y, &x0, &y0);
        to_surface(t->x + t->w, t->y + t->h, &x1, &y1);
        const float kx = 65535.0f / (float)cui_surface_w(), ky = 65535.0f / (float)cui_surface_h();
        const uint64_t a = (uint64_t)(fminf(fmaxf(x0 * kx, 0), 65535)), b = (uint64_t)(fminf(fmaxf(y0 * ky, 0), 65535)), c = (uint64_t)(fminf(fmaxf(x1 * kx, 0), 65535)), d = (uint64_t)(fminf(fmaxf(y1 * ky, 0), 65535));
        g_game_btn[n++] = a << 48 | b << 32 | c << 16 | d;
    }
    while (n < N_GAME_BTN) g_game_btn[n++] = 0;
}

/* finding 10 (v0.1.5): the battle equipment change (BattleClass+0x6e18 4 = R-Hand, 5 = L-Hand, B): its JobsMenuEquipList's current hand */
static int equip_change(int *cur) {
    uint64_t g = game_ptr();
    if (!g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 4) return 0;
    uint64_t bc = g + cui_off(CUI_GAME_BATTLE);
    int st = (int)cui_rd32(bc + cui_off(CUI_BATTLE_6E18));
    if (st != 4 && st != 5) return 0;
    if (g_ctx_kind == CX_FALLBACK && !strncmp(g_fb_names, "SelectTargetExec", 16)) return 0;  /* issue #24: the state stays while the target of the item in hand is chosen */
    uint64_t el = cui_rd_ptr(bc + cui_off(CUI_BATTLE_EQLIST));
    if (!el) return 0;
    *cur = (int)cui_rd32(el + cui_off(CUI_EQLIST_HAND)) ? 1 : 0;
    return 1;
}

/* issue #24: the item in the chosen hand has magic to use (Healing Staff, the rods ..; the game's own test, IsItemSelectForCommand for the Item command) */
static int equip_usable(int hand) {
    const uint64_t g = game_ptr(), el = cui_rd_ptr(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_EQLIST)), act = el ? cui_rd_ptr(el + cui_off(CUI_EQLIST_ACT)) : 0;
    const uint32_t id = act ? cui_rd32(act + cui_off(CUI_BTLACT_EQUIP) + 4u * (uint32_t)hand) : 0;
    return id > 0 && id < 0x280 && (cui_rd8(g + cui_off(CUI_GAME_ITEMS) + (uint64_t)id * cui_off(CUI_ITEMDATA_SIZE) + cui_off(CUI_ITEMDATA_FLAGS)) & 4);
}

/* the battle's equipment change as in the classic games (owner 12-24, issue #24; it was LB / RB and X): Up from the list's first row goes to the
 * hands above it, Left / Right picks one there (its weapons are the list), Down goes back. A on a hand whose item has magic marks it ("A Use"
 * stands beside it), a second A uses it: a tap on the chosen hand's cell, as a finger does; on another hand A goes to its list. A weapon in the list
 * and "Remove" go the same way (owner 12-24): marked, then equipped / removed by the tap that one A was before. The touch look has the same ways, but no marks: one A */
static uint64_t g_eq_mark;  /* .. whose: the character and the chosen hand; the mark counts only while they are the same */
static int equip_focus(int *cur) {  /* the hand cursor is on the hands: 1 */
    int c;
    if (g_ctx_kind != CX_FALLBACK || !equip_change(cur ? cur : &c)) return 0;
    const int fi = focus_index();
    return fi >= 0 && fi == equip_header();
}
static void equip_tap(int hand) {
    const float tx = ctrlui_active() ? (float)ctrlui_eq_left() + (hand ? 0.25f : 0.75f) * (float)ctrlui_eq_width() : hand ? 441.0f : 147.0f;  /* L-Hand stands left in the controller look */
    to_surface(tx, ctrlui_active() ? ctrlui_eq_mid_y() : 76.0f + (float)cui_ws_dy(), &g_tap_x, &g_tap_y);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
}
static int equip_row(int last) {  /* the target of the list's first row / its last one, -1 = none */
    int best = -1;
    for (int i = 0; i < g_nt; i++) {
        if (g_t[i].kind != T_CELL) continue;
        const int cols = cui_rd32(g_t[i].item + cui_off(CUI_ITEM_A8)), n = cui_rd32(g_t[i].item + cui_off(CUI_ITEM_C0));
        if (g_t[i].cell == (last && cols > 0 && n > 0 ? (n - 1) / cols * cols : 0)) best = i;
    }
    return best;
}
static uint64_t equip_whose(int hand) {
    const uint64_t el = cui_rd_ptr(game_ptr() + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_EQLIST));
    return (el ? cui_rd_ptr(el + cui_off(CUI_EQLIST_ACT)) : 0) * 2 + (uint64_t)hand;
}
static int equip_item(int hand) {  /* the item in that hand, 0 = none */
    const uint64_t g = game_ptr(), el = cui_rd_ptr(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_EQLIST)), act = el ? cui_rd_ptr(el + cui_off(CUI_EQLIST_ACT)) : 0;
    const int id = act ? (int)cui_rd32(act + cui_off(CUI_BTLACT_EQUIP) + 4u * (uint32_t)hand) : 0;
    return id > 0 ? id : 0;
}
static int equip_cell(const target_t *t, int hand) {  /* what A does on this cell of the list: 1 equip, 2 remove, 0 nothing (an empty cell, nothing to remove) */
    const uint64_t rows = cui_rd_ptr(t->item + cui_off(CUI_ITEM_C8)), row = rows + (uint64_t)t->cell * cui_off(CUI_ROW_SIZE);
    if (!rows || t->cell >= (int)cui_rd32(t->item + cui_off(CUI_ITEM_C0)) || !cui_rd8(row)) return 0;  /* (padui_list_row); the row's own "can be chosen" */
    return (int)cui_rd32(row + cui_off(CUI_ROW_ID)) > 0 ? 1 : equip_item(hand) ? 2 : 0;  /* no item id: "Remove" */
}
static void equip_keys(int *p) {
    static int used = -100;  /* the tick of the last tap: the game takes some to go on, a second press must not reach it as another */
    int cur;
    if (g_ctx_kind != CX_FALLBACK || !equip_change(&cur)) { g_eq_armed = 0; return; }
    p[PB_L] = p[PB_R] = p[PB_X] = 0;
    if (g_eq_armed && g_eq_mark != equip_whose(cur)) g_eq_armed = 0;
    if (focus_index() < 0) { const int d = default_focus(); if (d >= 0) set_focus(d); }
    if (!equip_focus(NULL)) {
        const int fi = focus_index(), dir = p[PB_UP] ? PB_UP : PB_DOWN;
        if (fi < 0 || g_t[fi].kind != T_CELL || g_eq_armed != 3 + g_t[fi].cell || p[PB_UP] || p[PB_DOWN] || p[PB_LEFT] || p[PB_RIGHT]) g_eq_armed = 0;
        if (p[PB_B] && g_eq_armed) { g_eq_armed = 0; cursor_se(); p[PB_B] = 0; }
        if (p[PB_A] && fi >= 0 && g_t[fi].kind == T_CELL && g_t[fi].vis) {
            const int can = equip_cell(&g_t[fi], cur);
            if (!can) { menu_se(3); p[PB_A] = 0; }
            else if (!g_eq_armed && ctrlui_active()) {  /* (the touch look has no sign for the mark: one A there, as before) */
                g_eq_armed = 3 + g_t[fi].cell; g_eq_mark = equip_whose(cur); cursor_se(); p[PB_A] = 0; g_show = 1;
                rt_log("padui: A marks cell %d (%s), frame %d\n", g_t[fi].cell, can == 2 ? "remove" : "equip", g_hook_frame);
            } else if (cui_touch_ok() && g_tap_up_tick < 0) g_eq_armed = 0;  /* the tap: tap_focus, as before */
        }
        if (fi < 0 || g_t[fi].kind != T_CELL || !(p[PB_UP] || p[PB_DOWN])) return;
        const int cols = cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_A8)), n = cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_C0)), i = g_t[fi].cell;
        if (dir == PB_UP ? i >= cols : cols < 1 || i / cols < (n - 1) / cols || !g_fresh[PB_DOWN]) return;
        const int k = equip_header();
        if (k >= 0) { focus_to(k); p[dir] = 0; g_show = 1; }
        return;
    }
    g_show = 1;
    if (p[PB_B] && g_eq_armed) { g_eq_armed = 0; cursor_se(); p[PB_B] = 0; }
    if (p[PB_UP] || p[PB_DOWN]) {
        const int k = p[PB_DOWN] ? equip_row(0) : g_fresh[PB_UP] ? equip_row(1) : -1;
        if (k >= 0) { focus_to(k); g_eq_armed = 0; }
    } else if (p[PB_LEFT] || p[PB_RIGHT]) {
        const int want = ctrlui_active() ? p[PB_LEFT] : p[PB_RIGHT];
        if (want != cur && cui_touch_ok() && g_tap_up_tick < 0) {
            equip_tap(want); g_eq_armed = 0; used = g_tick; g_eq_stay = g_tick + 30;
            rt_log("padui: %s = the %s, frame %d\n", p[PB_LEFT] ? "left" : "right", want ? "L-Hand" : "R-Hand", g_hook_frame);
        }
    } else if (p[PB_A] && (g_tick < used || g_tick - used > 12)) {
        if (!equip_usable(cur)) { const int k = equip_row(0); if (k >= 0) focus_to(k); }
        else if (g_eq_armed != 1 + cur && ctrlui_active()) { g_eq_armed = 1 + cur; g_eq_mark = equip_whose(cur); cursor_se(); rt_log("padui: A marks the item in the %s, frame %d\n", cur ? "L-Hand" : "R-Hand", g_hook_frame); }
        else if (cui_touch_ok() && g_tap_up_tick < 0) {
            equip_tap(cur); g_eq_armed = 0; used = g_tick;
            rt_log("padui: A = use the item in the %s, frame %d\n", cur ? "L-Hand" : "R-Hand", g_hook_frame);
        }
    }
    p[PB_UP] = p[PB_DOWN] = p[PB_LEFT] = p[PB_RIGHT] = p[PB_A] = 0;
}

/* a game point -> window pixels for a host overlay (qty_arrows, the focus frame): to_surface plus the menu page's move (BACKLOG #9). Taps
 * (cui_touch) stay on to_surface: they go to the game, which never sees the move. */
static void to_window(float vx, float vy, float *px, float *py) {
    to_surface(vx, vy, px, py);
    *py += (float)padui_menu_off_touch();
}

/* the title's PRESS (A) TO START (ctrlui_hooks.c title_prompt): the glyph slot, set when the game draws the line (it blinks), taken by
 * the host's promptbar_draw after the frame. Mapped as to_surface, with the window size the host draws in */
int (*padui_glyph_width)(int h, int style, int button);
static float g_tg[4];
static int g_tg_on;
void padui_title_glyph_set(float x, float y, float w, float h) { g_tg[0] = x; g_tg[1] = y; g_tg[2] = w; g_tg[3] = h; g_tg_on = 1; }
int padui_title_glyph(int win_w, int win_h, int r[4]) {
    if (!g_tg_on) return 0;
    g_tg_on = 0;
    float ox, oy, s = ws_box(win_w, win_h, &ox, &oy);
    r[0] = (int)lroundf(ox + g_tg[0] * s); r[1] = (int)lroundf(oy + g_tg[1] * s); r[2] = (int)lroundf(g_tg[2] * s); r[3] = (int)lroundf(g_tg[3] * s);
    return 1;
}

static void tap_focus(void) {
    int fi = focus_index();
    if (fi < 0 || !cui_touch_ok() || g_tap_up_tick >= 0) return;
    target_t *t = &g_t[fi];
    if (!t->vis) { if (t->kind == T_CELL) scroll_to(t->item, t->cell); return; }
    /* W 12-11: title rows are select-first (a tap on a row other than GameClass+0x16a0c only selects it). The controller look keeps
     * 0x16a0c on the focus (cui_focus_write); the touch look leaves it alone until A, so the first A on Resume / New Game only selected
     * the row. Select it here, in both looks, so this tap runs it. */
    if (title_item(t) && cui_rd32(game_ptr() + cui_off(CUI_GAME_16A0C)) != t->id) cui_wr32(game_ptr() + cui_off(CUI_GAME_16A0C), t->id);
    to_surface(t->x + t->w / 2, t->y + t->h / 2, &g_tap_x, &g_tap_y);
    rt_log("padui: A = tap (%.0f, %.0f) on %s %d (%.0f,%.0f %.0fx%.0f) [%s], frame %d\n", g_tap_x, g_tap_y,
           kind_name(t->kind), t->kind == T_CELL ? t->cell : t->id,
           t->x, t->y, t->w, t->h, g_fb_names, g_hook_frame);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
    g_tap_hero = t->kind == T_ITEM && t->mode == 3 ? g_tick + 4 : -1;  /* (the finger goes up in 2 ticks, the game reads it with its next) */
}

/* Focus on a member of an item-use list that is not its selection yet: tap it once (selects only; the game's hand
 * follows), so the next A uses the item on it. */
static void select_sync(void) {
    int fi = focus_index();
    /* g_rowtry: one try per focused member (an empty party slot never becomes the selection) */
    if (fi < 0 || g_t[fi].mode != 3 || !g_t[fi].vis || !g_show || g_tap_up_tick >= 0) return;
    if (cui_rd32(g_t[fi].owner + cui_off(CUI_OWNER_EC)) == g_t[fi].id) { g_rowtry = 0; return; }
    if (g_rowtry == g_t[fi].item) return;
    g_rowtry = g_t[fi].item;
    rt_log("padui: select member %d (tap)\n", g_t[fi].id);
    tap_focus();
}

/* ---- one step per logic tick (called before every render; acts once per tick the game ran) */
static int pulse_of(int b) {
    int held = (held_all() >> b) & 1, p = g_presses[b] > 0;
    g_presses[b] = 0;
    g_fresh[b] = p;
    if (b <= PB_RIGHT && held && !p) {  /* host auto-repeat for directions */
        int n = ++g_hold_ticks[b];
        if (n == 15 || (n > 15 && (n - 15) % 5 == 0)) return 1;
    }
    return p;
}

static void log_targets(void) {
    rt_log("padui: %d targets [%s]\n", g_nt, g_fb_names);
    if (!g_log) return;
    for (int i = 0; i < g_nt; i++) {
        target_t *t = &g_t[i];
        rt_log("padui:   %s item %#llx id %d cell %d mode %d vis %d rect %.0f,%.0f %.0fx%.0f\n",
               kind_name(t->kind), (unsigned long long)t->item,
               t->id, t->cell, t->mode, t->vis, t->x, t->y, t->w, t->h);
    }
}

/* Issue #2 (12-13, final boss "Elgo: Such power the Crystals display!"): a battle-script message (op 0x0f -> StartBottomMessage, the full-width
 * box at the bottom with the down arrow) pages ONLY on a touch: BattleClass::BottomMsgExec (1.2.0 0x38614c, 1.1.3 0x80500) reads
 * GetTouchInfo +0x10 / +0x14 and no key bit, so the KB_OK that A writes in battle never reached it (pad, keyboard Enter / Z alike).
 * Up = BattleClass +0x7d78 (u8) == 1 and +0x7d79 (done) == 0 (StartBottomMessage writes 1, EndBottomMessage 0x100). */
static int battle_bottom_msg(void) {
    uint64_t g = game_ptr();
    if (!g || cui_rd32(g + cui_off(CUI_GAME_175F8)) != 4) return 0;
    uint64_t b = g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_7D78);
    return cui_rd8(b) == 1 && cui_rd8(b + 1) == 0;
}

/* BattleClass (GameClass+0x44d80) state +0x6de8 = 5 while the panel's PAUSE box is up (BattleMain sets it from the
 * pause button); BattleScene (0x383b08) resumes (state 2) on any touch release */
static int battle_paused(void) {
    uint64_t g = game_ptr();
    return g && cui_rd32(g + cui_off(CUI_GAME_175F8)) == 4 && cui_rd32(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_6DE8)) == 5;
}

/* Keypad menus with extra touch-only buttons (MenuClass zones): L / R / Start tap them.
 *  - Shop (mode 13): the lists, quantity and Details (X = 0x200000) are keypad; L / R = Buy / Sell tabs, Start =
 *    Equipment (opens the Equip menu).
 *  - Item (mode 3): L / R = Use / Discard, Start = Organize. */
static const struct { int mode, zone[3]; } k_zone_buttons[] = {  /* zone for L, R, Start */
    {13, {0x2710, 0x2711, 0x18c}},
    {3, {0, 0, 0x94}},  /* owner 12-14: no L / R Use / Discard modes (X discards, item_discard_step) */
};
static int menu_zone_button(int b) {
    uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    int mode = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)), want = 0;
    for (size_t i = 0; i < sizeof k_zone_buttons / sizeof k_zone_buttons[0]; i++)
        if (k_zone_buttons[i].mode == mode) want = k_zone_buttons[i].zone[b == PB_L ? 0 : b == PB_R ? 1 : 2];
    float r[4];
    if (!want || !zone_by_id(g + cui_off(CUI_GAME_MENU), want, r) || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    to_surface(r[0] + r[2] / 2, r[1] + r[3] / 2, &g_tap_x, &g_tap_y);
    rt_log("padui: menu mode %d %s = tap zone %#x (%.0f, %.0f), frame %d\n", mode, b == PB_L ? "L" : b == PB_R ? "R" : "Start", want,
           g_tap_x, g_tap_y, g_hook_frame);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
    return 1;
}

/* ---- the shop's Buy / Sell choice (owner 12-23, "just like in the old FF"; controller look, both engines). The game opens a shop on the buy list
 * and Back in either list closes it. In front of its two list states (MenuClass mode 13, +0x40: 0 buy, 6 sell) stands a choice of ours: the hand on Buy or
 * Sell (the game's own tab hand, ctrlui_hooks.c 0x407d88), the list visible without its hand and without the keys. Nothing in the game changes: a tab is
 * switched by a tap on its zone (Left / Right there; LB / RB are a screen of the list, owner 12-29). After "bought" / "sold" the game is back in 0 / 6 by itself: the hand is in the same list. */
static struct { int seen, away, on, tab, row, want, want_end, own_end, sell; } g_shop = {.want = -1};
static void shop_sync(void) {  /* also from the draw hooks: a shop's first picture has the hand right */
    uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    if (!g || !cui_rd8(m)) { g_shop.seen = g_shop.on = 0; g_shop.want = -1; return; }
    if (cui_rd32(m + cui_off(CUI_MENU_10)) != 13) { g_shop.away = 1; return; }  /* Equipment, from the shop: the menu stays up and the shop comes back, on the buy list */
    int st = (int)cui_rd32(m + cui_off(CUI_MENU_40)), tab = (int)cui_rd32(m + cui_off(CUI_MENU_20)), row = (int)cui_rd32(m + cui_off(CUI_MENU_24));
    int sell = cui_rd8(m + cui_off(CUI_MENU_300)) != 0, list = st == 0 || st == 6;
    if (!g_shop.seen) { g_shop.seen = g_shop.on = g_shop.away = 1; g_shop.sell = 0; g_shop.own_end = 0; }
    if (g_shop.away) { g_shop.away = 0; g_shop.tab = tab; g_shop.row = row; g_shop.want = -1; }
    int own = g_shop.want >= 0 || g_tick <= g_shop.own_end;
    if (g_shop.want >= 0 && (tab == g_shop.want || g_tick > g_shop.want_end || !list)) { g_shop.want = -1; g_shop.own_end = g_tick + 3; }
    /* a click puts the hand into the list: on the other tab, on a row, or (nothing changes there) on the tab that is open already */
    if (!own && (tab != g_shop.tab || row != g_shop.row || (int)cui_rd32(m + cui_off(CUI_MENU_BB0)) == 0x2710 + tab)) {
        if (g_shop.on && list && ctrlui_active()) rt_log("padui: shop, a click: into the %s list, frame %d\n", tab ? "sell" : "buy", g_hook_frame);
        g_shop.on = 0;
    }
    if (!list) g_shop.on = 0;
    if (g_shop.sell && !sell && st == 0) { g_shop.on = 1; rt_log("padui: shop, nothing left to sell, hand to Buy, frame %d\n", g_hook_frame); }  /* the last thing is sold: the game goes to the buy list, the hand to Buy */
    if (!ctrlui_active()) g_shop.on = 0;
    if (list || sell) g_shop.sell = sell;
    g_shop.tab = tab; g_shop.row = row;
}
static int shop_up(void) {
    uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    return g && cui_rd8(m) && cui_rd32(m + cui_off(CUI_MENU_10)) == 13 && ctrlui_active();
}
int padui_shop_choice(void) { shop_sync(); return shop_up() && g_shop.on; }
int padui_shop_list(void) {
    if (padui_shop_choice() || !shop_up()) return 0;
    int st = (int)cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40));
    return st == 0 ? 1 : st == 6 ? 2 : 0;
}
static void shop_step(void) {  /* every tick: the tap on the tab the hand goes to */
    shop_sync();
    float r[4];
    if (g_shop.want < 0 || !shop_up() || g_tap_up_tick >= 0 || !cui_touch_ok()) return;
    if (!zone_by_id(game_ptr() + cui_off(CUI_GAME_MENU), 0x2710 + g_shop.want, r)) return;
    to_surface(r[0] + r[2] / 2, r[1] + r[3] / 2, &g_tap_x, &g_tap_y);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
}
/* a message with one button only ("Already learned.", "Save complete.", ..): the game closes it on OK or a tap and has nothing for Back (DialogExec, type 0) */
static int one_button_box(void) {
    const uint64_t g = game_ptr();
    return g && cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd32(g + cui_off(CUI_GAME_4DEF4));
}
static void shop_keys(int *p) {
    uint64_t m = game_ptr() + cui_off(CUI_GAME_MENU);
    float r[4];
    if (!shop_up()) return;
    int back = p[PB_B] || (p[PB_START] && !zone_by_id(m, 0x18c, r));  /* Start without an Equipment button is Back */
    if (!g_shop.on) {
        if (!back || !padui_shop_list() || !zone_by_id(m, 0x2710, r)) return;  /* (no tab zones: the Details window) */
        g_shop.on = 1; g_shop.want = -1; g_shop.own_end = g_tick + 1;
        cursor_se();
        rt_log("padui: shop, back to %s, frame %d\n", g_shop.tab ? "Sell" : "Buy", g_hook_frame);
        memset(p, 0, PB_COUNT * sizeof *p);
        return;
    }
    int now = g_shop.want >= 0 ? g_shop.want : g_shop.tab, to = p[PB_LEFT] ? 0 : p[PB_RIGHT] ? 1 : now;
    if (p[PB_A]) {
        g_shop.on = 0;
        cursor_se();
        rt_log("padui: shop, into the %s list, frame %d\n", now ? "sell" : "buy", g_hook_frame);
    } else if (to != now) {
        if (to && !cui_rd8(m + cui_off(CUI_MENU_300))) { if (g_fresh[PB_RIGHT]) { menu_se(3); rt_log("padui: shop, nothing to sell, frame %d\n", g_hook_frame); } }
        else { g_shop.want = to; g_shop.want_end = g_tick + 30; rt_log("padui: shop, hand to %s, frame %d\n", to ? "Sell" : "Buy", g_hook_frame); }
    }
    for (int b = 0; b < PB_COUNT; b++) if (b != PB_B && b != PB_START) p[b] = 0;
}

/* ---- controller UI step 2e (docs/NOTES.md): pad keys for three touch-only buttons, the way a tap release reaches them (a tap on the zone's
 * centre; MoveWidget puts the id in MenuClass+0xba8 = GameClass+0x35008 itself). Zone flag bit 2 (value 4) = greyed (flags 7, drawn dim): no key then.
 *  Equip (menu mode 5, EquipFunc state +0x40 == 1, the slot list): Y = Optimize 0xa8, Start = Remove all 0xa9. Start was the same as B
 *    (KB_SOFT2) there; in controller mode Start in the Equip pages is now only Remove all (nothing in the item list, where the pills are greyed).
 *  Save list (save flag, SaveSceneExec mode +0x4e0ec == 1): X = Delete 0x191 (X was KB_SOFT1, which that mode never reads). */
static int zone_live(uint64_t menu, int want) {
    for (int k = 0; k < 32; k++) {
        int id, fl;
        float r[4];
        if (zone_rect(menu, k, &id, r, &fl) && id == want) return !(fl & 4);
    }
    return 0;
}
static int equip_page(void) {  /* Equip menu, no dialog: the slot page (EquipFunc state 1) */
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd8(g + cui_off(CUI_GAME_4E0C8)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 5;
}
static int equip_button_live(int id) { uint64_t g = game_ptr(); return equip_page() && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)) == 1 && zone_live(g + cui_off(CUI_GAME_MENU), id); }
static int save_delete_live(void) {
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_4E0C8)) && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && cui_rd32(g + cui_off(CUI_GAME_4E0EC)) == 1 && zone_live(g + cui_off(CUI_GAME_MENU), 0x191);
}
static void tap_zone_id(uint64_t menu, int want, const char *key) {
    float r[4];
    if (!zone_by_id(menu, want, r) || !cui_touch_ok() || g_tap_up_tick >= 0) return;
    to_surface(r[0] + r[2] / 2, r[1] + r[3] / 2, &g_tap_x, &g_tap_y);
    rt_log("padui: %s = tap zone %#x (%.0f, %.0f), frame %d\n", key, want, g_tap_x, g_tap_y, g_hook_frame);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
}
/* step 6g: Config page (MenuClass mode 8): L / R = previous / next page tab (ids 0x18d..0x18f, MenuClass+0x28 = page), by a tap on the tab
 * (ConfigFunc sets +0x28 and calls ResetWidget itself); clamped at the ends (no wrap: the tabs are 1 2 3 left to right). */
static int config_page_live(void) {
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd8(g + cui_off(CUI_GAME_4E0C8)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 8;
}
static int config_tab_tap(int dir) {
    uint64_t g = game_ptr();
    if (!config_page_live() || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    int cur = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_28)), nxt = cur + dir;
    if (cur < 0 || cur > 2 || nxt < 0 || nxt > 2) return 1;  /* at the end: swallowed */
    for (int i = 0; i < g_nt; i++) {
        target_t *t = &g_t[i];
        if (t->id != 0x18d + nxt || t->kind == T_CELL) continue;
        to_surface(t->x + t->w / 2, t->y + t->h / 2, &g_tap_x, &g_tap_y);
        rt_log("padui: config %s = tap tab %d (%.0f, %.0f), frame %d\n", dir < 0 ? "L" : "R", nxt, g_tap_x, g_tap_y, g_hook_frame);
        cui_touch(0, g_tap_x, g_tap_y);
        g_tap_up_tick = g_tick + 2;
        return 1;
    }
    rt_log("padui: config page tab %d: no target\n", nxt);
    return 1;
}
/* walk W19: LB / RB = a tap on the Town / Dungeon tab (the game's own switch: CreateWorldMapPlaceList + the lit tab). The new list has no
 * selection lit: once +0xc48 shows the new list, row 0 gets the selection and the focus. */
static int g_wm_tab_pending = -1;
static void worldmap_tab_sync(void) {
    if (g_wm_tab_pending < 0) return;
    if (!worldmap_live()) { g_wm_tab_pending = -1; return; }
    if (cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C48)) != g_wm_tab_pending || g_tap_up_tick >= 0) return;
    g_wm_tab_pending = -1;
    g_wm_tab_hold = g_tick + 6;
    for (int i = 0; i < g_nt; i++) {  /* the list control keeps its old +0xf8 across CreateWorldMapPlaceList: start the new list at row 0 */
        if (g_t[i].kind != T_CELL || g_t[i].cell != 0) continue;
        cui_wr32(g_t[i].item + cui_off(CUI_ITEM_F8), 0);
        scroll_to(g_t[i].item, 0);
        set_focus(i);
        break;
    }
    rt_log("padui: world map list %d up, focus reset, frame %d\n", cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C48)), g_hook_frame);
}
static int worldmap_tab_tap(int dir) {
    uint64_t g = game_ptr();
    if (!worldmap_live() || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    int cur = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C48)), nxt = cur + dir;
    if (cur < 0 || cur > 1 || nxt < 0 || nxt > 1) return 1;  /* at the end: swallowed */
    for (int i = 0; i < g_nt; i++) {
        target_t *t = &g_t[i];
        if (t->kind != T_ITEM || t->id != 1 + nxt || t->y > 40.f) continue;  /* the tab row (the hidden Back is id 1 too, at the bottom) */
        to_surface(t->x + t->w / 2, t->y + t->h / 2, &g_tap_x, &g_tap_y);
        rt_log("padui: world map %s = tap tab %d (%.0f, %.0f), frame %d\n", dir < 0 ? "L" : "R", nxt, g_tap_x, g_tap_y, g_hook_frame);
        cui_touch(0, g_tap_x, g_tap_y);
        g_tap_up_tick = g_tick + 2;
        g_wm_tab_pending = nxt;
        return 1;
    }
    rt_log("padui: world map tab %d: no target\n", nxt);
    return 1;
}
/* owner 12-08 night: battle target select (SelectTargetExec): the game's "all" pill (JobsMenuButton id -2 / -4, icon 0xa1, 64x40 at y 233;
 * B32: ChangeTargetOne_or_All) is touch only. X taps it (single -> all: the list's All row lights, the pill goes away); with the hand on the
 * All row (the pill gone), X moves the hand back to the first row (all -> single). Only in a target session that showed the pill. */
/* issue #16: the target list's "All" row: its last cell while the game offers all on this side (the all pill, id -2 allies / -4 enemies, is
 * there; runtime 12-21: the list holds the row the whole time, the pill too, X / the pill moves the selection onto it) */
static int all_row(const target_t *t) {
    if (t->kind != T_CELL || padui_scene() != 4 || g_ctx_kind != CX_FALLBACK || strncmp(g_fb_names, "SelectTargetExec", 16)) return 0;
    int pill = 0;
    for (int i = 0; i < g_nt && !pill; i++) pill = g_t[i].kind == T_ITEM && (g_t[i].id == -2 || g_t[i].id == -4);
    return pill && t->cell == cui_rd32(t->item + cui_off(CUI_ITEM_C0)) - 1;
}
static int g_tgt_pill_seen;
static int target_pill(void) {
    if (!ctrlui_active() || padui_scene() != 4 || g_ctx_kind != CX_FALLBACK || strncmp(g_fb_names, "SelectTargetExec", 16)) { g_tgt_pill_seen = 0; return -2; }
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM && (g_t[i].id == -2 || g_t[i].id == -4) && g_t[i].vis && g_t[i].y > 200.f) { g_tgt_pill_seen = 1; return i; }
    return -1;
}
static int tap_pill(int k, const char *what) {
    to_surface(g_t[k].x + g_t[k].w / 2, g_t[k].y + g_t[k].h / 2, &g_tap_x, &g_tap_y);
    rt_log("padui: target %s = tap pill %d (%.0f, %.0f), frame %d\n", what, g_t[k].id, g_tap_x, g_tap_y, g_hook_frame);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
    return 1;
}
/* owner 12-09: Left / Right in target select = the game's side switch pill (JobsMenuButton id -5 / -3; B32 Q41), so a spell / item the game
 * lets you aim at both sides jumps between enemies and allies as in the console FFs. In practice (12-09 runtime) -5 shows on the ALLY list
 * (tapping it goes to the enemies) and -3 on the ENEMY list (tapping it goes to the allies); B32's group names for the ids are reversed.
 * Only while the pill is up (the game's own rule); the target lists are one column, so the keys are free there (a list with more than one
 * column keeps them for its own columns). Keys follow the screen side: enemies stand on the left, on the right in a back attack
 * (BattleClass+0x7de8 bit 2, which also moves the pill to x 422). Returns the pill index or -1. */
static int side_pill(void) {
    if (!ctrlui_active() || padui_scene() != 4 || g_ctx_kind != CX_FALLBACK || strncmp(g_fb_names, "SelectTargetExec", 16)) return -1;
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM && (g_t[i].id == -5 || g_t[i].id == -3) && g_t[i].vis && g_t[i].y > 200.f) return i;
    return -1;
}
static int target_side(int dir) {
    int k = side_pill();
    /* the ally list shows pill -5 (= to the enemies), the enemy list pill -3 (= to the allies); enemies are on the left, mirrored (back attack): the right */
    uint64_t g = game_ptr();
    int mirrored = g ? (cui_rd32(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_7DE8)) >> 2) & 1 : 0;
    int to_enemies = mirrored ? dir == PB_RIGHT : dir == PB_LEFT;
    if (k < 0 || !cui_touch_ok() || g_tap_up_tick >= 0 || g_t[k].id != (to_enemies ? -5 : -3)) return 0;
    int fi = focus_index();
    if (fi >= 0 && g_t[fi].kind == T_CELL) {
        int cols = cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_A8)), count = cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_C0)), i = g_t[fi].cell;
        if (cols > 1 && ((dir == PB_LEFT && i % cols > 0) || (dir == PB_RIGHT && i % cols < cols - 1 && i + 1 < count))) return 0;
    }
    return tap_pill(k, dir == PB_LEFT ? "Left" : "Right");
}
static int target_x(void) {
    int k = target_pill();
    if (k == -2 || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    if (k >= 0) return tap_pill(k, "X");
    if (!g_tgt_pill_seen) return 0;
    for (int i = 0; i < g_nt; i++)
        if (g_t[i].kind == T_CELL && g_t[i].cell == 0 && g_t[i].mode == 1) { focus_to(i); rt_log("padui: target X = back to one target, frame %d\n", g_hook_frame); return 1; }
    return 0;
}
/* issue #16 (owner 12-21): Left / Right toward this side's own screen edge (enemies: the left, allies: the right; mirrored in a back attack) =
 * all on this side (the all pill), where the spell allows it; the other way while all is chosen = back to the one target it came from,
 * before the side switch (target_side: the next press). The X key stays as it is */
static int g_all_from = -1;
/* every tick: the one target the hand stood on last, whichever way all is chosen then (a direction, X, a touch); nothing outside target select, so
 * the way back never goes to a target of an earlier spell */
static void all_from_tick(void) {
    if (!ctrlui_active() || padui_scene() != 4 || g_ctx_kind != CX_FALLBACK || strncmp(g_fb_names, "SelectTargetExec", 16)) { g_all_from = -1; return; }
    const int fi = focus_index();
    if (fi >= 0 && g_t[fi].kind == T_CELL && !all_row(&g_t[fi])) g_all_from = g_t[fi].cell;
}
static int target_all(int dir) {
    int k = target_pill();
    if (k == -2 || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    int ally = 0, enemy = 0;
    for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM) { ally |= g_t[i].id == -5 || g_t[i].id == -2; enemy |= g_t[i].id == -3 || g_t[i].id == -4; }
    if (ally == enemy) return 0;  /* (neither: one target or self; both: unknown) */
    uint64_t g = game_ptr();
    int mirrored = g ? (cui_rd32(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_7DE8)) >> 2) & 1 : 0;
    int enemy_dir = mirrored ? PB_RIGHT : PB_LEFT, out = enemy ? enemy_dir : (enemy_dir == PB_LEFT ? PB_RIGHT : PB_LEFT);
    int fi = focus_index(), on_all = fi >= 0 && all_row(&g_t[fi]);
    if (dir == out) {
        if (on_all) return 1;  /* (all already) */
        if (k < 0) return 0;   /* (no all for this spell) */
        g_all_from = fi >= 0 && g_t[fi].kind == T_CELL ? g_t[fi].cell : -1;
        return tap_pill(k, dir == PB_LEFT ? "Left (all)" : "Right (all)");
    }
    if (!on_all) return 0;
    for (int pass = 0; pass < 2; pass++)  /* the one it came from, else the first */
        for (int i = 0; i < g_nt; i++)
            if (g_t[i].kind == T_CELL && g_t[i].item == g_t[fi].item && g_t[i].cell == (pass ? 0 : g_all_from) && !all_row(&g_t[i])) {
                focus_to(i);
                rt_log("padui: target %s = back to one target (cell %d), frame %d\n", dir == PB_LEFT ? "Left" : "Right", g_t[i].cell, g_hook_frame);
                return 1;
            }
    return 0;
}
/* issue #16 (owner 12-21, the SNES / Pixel Remaster way): in the controller look Defend and Row are not in the command list
 * (ctrlui_hooks.c CheckBattleMenuCommand); from any command Left opens a small window with "Row" beside the list, Right one with "Defend";
 * A there runs it (the whole action, no target step), B or the other direction closes it (the hand back on the same command). A member
 * without the command: the key does nothing */
enum { SIDE_DEFEND = 1, SIDE_ROW = 2 };
static int g_side_cmds;  /* the hidden commands this member has (bits, set each tick by the hook); g_side_win (above): the window open, 0 none */
void padui_battle_side_cmds(int bits) { g_side_cmds = bits; }
static uint64_t g_side_whose;  /* the member the window was opened for */
static uint64_t side_act(void) { const uint64_t g = game_ptr(); return g ? cui_rd_ptr(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_6E20)) : 0; }
/* Active time: that member dropped out and the next one's menu came at once: not that one's window (A would have made the wrong member defend) */
static void side_mine(void) {
    if (!g_side_win || side_act() == g_side_whose) return;
    rt_log("padui: battle side window closed, another member's menu, frame %d\n", g_hook_frame);
    g_side_win = 0;
}
/* for the window's drawing: which one (0 none) and the focused command's row among the list's shown rows */
int padui_battle_side_win(int *row) {
    side_mine();
    if (!g_side_win) return 0;
    int fi = focus_index(), r = 0;
    if (fi >= 0 && g_t[fi].kind == T_CELL)
        for (int k = 0; k < g_nt; k++) r += g_t[k].kind == T_CELL && g_t[k].item == g_t[fi].item && g_t[k].vis && g_t[k].y + 1.0f < g_t[fi].y;
    if (row) *row = r;
    return g_side_win;
}
/* the command run as the game does on a chosen row and a confirmed target (B, BATTLEMENU-B.md 4): between the logic ticks (padui_frame) */
static void side_run(int which) {
    const int cmd = which == SIDE_ROW ? 4 : 3;
    uint64_t g = game_ptr();
    if (!g) return;
    uint64_t b = g + cui_off(CUI_GAME_BATTLE), act = cui_rd_ptr(b + cui_off(CUI_BATTLE_6E20));
    int has = 0;
    for (int i = 0; act && i < 64; i++) { int32_t id = (int32_t)cui_rd32(act + cui_off(CUI_BTLACT_2B4) + 4u * (uint32_t)i); if (id < 0) break; has |= id == cmd; }
    if (cui_rd32(b + cui_off(CUI_BATTLE_6DFC)) != 2 || !cui_rd8(b + cui_off(CUI_BATTLE_6E0D)) || cui_rd32(b + cui_off(CUI_BATTLE_6E18)) != 1 ||
        cui_rd8(b + cui_off(CUI_BATTLE_7C4C)) || !act || !has) {
        rt_log("padui: battle side window: %s not run (the menu is not waiting), frame %d\n", cmd == 4 ? "Row" : "Defend", g_hook_frame);
        return;
    }
    const uint64_t acts = b + cui_off(CUI_BATTLE_ACTS), size = cui_off(CUI_BTLACT_SIZE);
    if (act < acts || (act - acts) % size) return;
    const uint64_t slot = (act - acts) / size;
    for (uint64_t o = 0; o < cui_off(CUI_BTLACT_SEL_LEN); o += 4) cui_wr32(act + cui_off(CUI_BTLACT_SEL) + o, 0);  /* the selection block cleared */
    cui_wr8(b + cui_off(CUI_BATTLE_6E2D), 0);
    cui_wr32(b + cui_off(CUI_BATTLE_6E28), (uint32_t)cmd);
    cui_wr32(b + cui_off(CUI_BATTLE_6E30), 2);
    uint64_t a[2] = {b, 0};
    cui_call(CUI_FN_START_SELECT_COMMAND, 1, a);  /* 3 / 4 aim at the member (target byte 0x20): a one-row target selection */
    a[1] = slot;
    cui_call(CUI_FN_SET_SELECT_TARGET, 2, a);     /* confirmed at once: the member */
    /* the commit after a confirmed target (BattleMain): one target for 3 / 4 */
    int i = (int)cui_rd32(act + cui_off(CUI_BTLACT_NSEL));
    if (i < 0 || i > 3) i = 0;
    uint32_t g58 = cui_rd32(b + cui_off(CUI_BATTLE_7C58)), grp = (g58 | 2) == 0xb ? g58 : cui_rd32(b + cui_off(CUI_BATTLE_7C54));
    cui_wr32(act + cui_off(CUI_BTLACT_SGRP) + 4u * (uint32_t)i, grp);
    cui_wr_ptr(act + cui_off(CUI_BTLACT_SPTR) + (uint64_t)cui_ptr_size * (uint64_t)i, cui_rd_ptr(b + cui_off(CUI_BATTLE_7C60)));
    cui_wr32(act + cui_off(CUI_BTLACT_SID) + 4u * (uint32_t)i, cui_rd32(b + cui_off(CUI_BATTLE_7C5C)));
    cui_wr32(act + cui_off(CUI_BTLACT_NSEL), (uint32_t)(i + 1));
    cui_wr8(b + cui_off(CUI_BATTLE_7C4C), 0);
    a[1] = 1;
    cui_call(CUI_FN_END_BATTLE_MENU, 2, a);
    cursor_se();
    rt_log("padui: battle side window: %s run for slot %d (group %u), frame %d\n", cmd == 4 ? "Row" : "Defend", (int)slot, grp, g_hook_frame);
}
static int side_keys(int *p) {
    const int menu = ctrlui_active() && padui_scene() == 4 && g_ctx_kind == CX_FALLBACK && !strcmp(g_fb_names, "BattleMenuMain");
    if (!menu) { g_side_win = 0; return 0; }
    side_mine();
    if (!g_side_win) {
        int want = p[PB_LEFT] ? SIDE_ROW : p[PB_RIGHT] ? SIDE_DEFEND : 0;
        if (!want) return 0;
        p[PB_LEFT] = p[PB_RIGHT] = 0;  /* (no spatial move from the command list) */
        if (!(g_side_cmds & want)) return 1;
        g_side_win = want;
        g_side_whose = side_act();
        cursor_se();
        rt_log("padui: battle side window %s open, frame %d\n", want == SIDE_ROW ? "Row" : "Defend", g_hook_frame);
        return 1;
    }
    const int back = g_side_win == SIDE_ROW ? PB_RIGHT : PB_LEFT;
    if (p[PB_B] || p[back]) {
        rt_log("padui: battle side window closed, frame %d\n", g_hook_frame);
        g_side_win = 0;
        p[PB_B] = 0;
    } else if (p[PB_A]) {
        int w = g_side_win;
        g_side_win = 0;
        side_run(w);
    } else if (p[PB_L] || p[PB_R]) g_side_win = 0;  /* (the next member: L / R go on to the game) */
    p[PB_A] = p[PB_UP] = p[PB_DOWN] = p[PB_LEFT] = p[PB_RIGHT] = p[PB_X] = p[PB_Y] = 0;
    return 1;
}
/* the side pill's window rect for the host's d-pad Left / Right badge; 0 = none */
int padui_side_badge(float r[4]) {
    int k = side_pill();
    if (k < 0) return 0;
    float x0, y0, x1, y1;
    to_surface(g_t[k].x, g_t[k].y, &x0, &y0); to_surface(g_t[k].x + g_t[k].w, g_t[k].y + g_t[k].h, &x1, &y1);
    r[0] = x0; r[1] = y0; r[2] = x1 - x0; r[3] = y1 - y0;
    return 1;
}
/* owner 12-11 (ORCH): no pad button disembarks: on a chocobo / the airship the game's only way off is the touch pill "Disembark" (field
 * widget of MoveMainProcess, item id 0x10000 at 436,6 96x40, both engines; it exists only while riding, item 3 at the same spot stays
 * inactive; checked at runtime: A / B / L / R do nothing there, a tap on the pill gets off). X (free on the field) taps it while it is
 * shown, controller UI on or off (a binding, not a look). Owner 12-11: in the controller look the pill is hidden (ctrlui_hooks.c, as the
 * Menu button; X still taps it, also as Embark 488 by a parked vehicle) and the Controls page lists X = Change / Disembark. */
static int field_pill(uint32_t id, float r[4]) {
    if (g_ctx_kind != CX_FIELD) return 0;
    for (int i = 0; i < g_nobs[g_cur]; i++) {
        obs_t *o = &g_obs[g_cur][i];
        int ci = caller_of(o->lr);
        if (!o->widget || ci < 0 || strcmp(k_callers[ci].name, "MoveMainProcess")) continue;
        for (uint64_t node = cui_rd_ptr(o->widget + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
            uint64_t it = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
            if (!it || cui_rd32(it + cui_off(CUI_ITEM_8)) != id) continue;
            if (!cui_rd8(it + cui_off(CUI_ITEM_C)) || !cui_rd8(it + cui_off(CUI_ITEM_14)) || !cui_rd8(it + cui_off(CUI_ITEM_D))) return 0;
            r[0] = cui_rdf(it + cui_off(CUI_ITEM_28)); r[1] = cui_rdf(it + cui_off(CUI_ITEM_2C)); r[2] = cui_rdf(it + cui_off(CUI_ITEM_30)); r[3] = cui_rdf(it + cui_off(CUI_ITEM_34));
            return r[2] > 0 && r[3] > 0;
        }
    }
    return 0;
}
/* owner 12-11: script button 1 (0x10001, x 332, sysmsg 489 "Map", event 280: the world-map viewer) the same way on R (free on the field;
 * fast-forward is the right TRIGGER / Tab, not the shoulder) */
static int g_map_wanted;
int padui_take_map(void) { const int r = g_map_wanted; g_map_wanted = 0; return r; }
int padui_take_beasts(void) { const int r = g_beasts_wanted; g_beasts_wanted = 0; return r; }
void padui_ask_beasts(void) { g_beasts_wanted = 1; }  /* a click on the row (host/promptbar.c) */
void padui_ask_map(void) { g_map_wanted = 1; }  /* the touch look's button (host/mapbtn.c) */
int padui_game_map(void) { float r[4]; return field_pill(0x10001, r); }
int padui_game_menu_at(float box[4]) {  /* where the game has its Menu button: left, top, right, bottom in the window; 0 = it is not there now */
    float r[4];
    if (!ctrlui_field_menu_box(r)) return 0;
    to_surface(r[0], r[1], &box[0], &box[1]); to_surface(r[0] + r[2], r[1] + r[3], &box[2], &box[3]);
    return box[2] > box[0] && box[3] > box[1];
}
int padui_game_map_at(float x, float y) {  /* that point of the window is on it (it takes taps there although it is not drawn) */
    float r[4], x0, y0, x1, y1;
    if (!field_pill(0x10001, r)) return 0;
    to_surface(r[0], r[1], &x0, &y0); to_surface(r[0] + r[2], r[1] + r[3], &x1, &y1);
    return x >= x0 && y >= y0 && x < x1 && y < y1;
}
static int field_tap(uint32_t id, const char *what) {
    float r[4];
    if (!field_pill(id, r) || !cui_touch_ok() || g_tap_up_tick >= 0) return 0;
    to_surface(r[0] + r[2] / 2, r[1] + r[3] / 2, &g_tap_x, &g_tap_y);
    rt_log("padui: field %s (%.0f, %.0f), frame %d\n", what, g_tap_x, g_tap_y, g_hook_frame);
    cui_touch(0, g_tap_x, g_tap_y);
    g_tap_up_tick = g_tick + 2;
    return 1;
}
int padui_tap_game_map(void) { return field_tap(0x10001, "tap on our Map button = its Map"); }
/* FF6PR layout (owner 12-13 night): the target select's pills are hidden in the controller look (ctrlui_hooks.c); one hint line sits above the
 * target window instead: *xl 1 = "X All" (the all pill is up), 2 = "X Single" (all is on); *sl 1 = Left / Right to the enemies, 2 = to the allies.
 * (*hx, *hy) = the window's top-left in window pixels. Returns 0 when there is nothing to show. */
int padui_target_hint(float *hx, float *hy, int *xl, int *sl) {
    int k = target_pill(), s = side_pill();
    *xl = k >= 0 ? 1 : (k == -1 && g_tgt_pill_seen) ? 2 : 0;
    if (*xl == 1) {  /* the hand on the list's last row ("All"): X goes back to one target */
        int fi = focus_index();
        if (fi >= 0 && g_t[fi].kind == T_CELL && g_t[fi].cell == cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_C0)) - 1) *xl = 2;
    }
    *sl = s >= 0 ? (g_t[s].id == -5 ? 1 : 2) : 0;
    if (!*xl && !*sl) return 0;
    float gx, gy;
    if (!ctrlui_target_hint_pos(&gx, &gy)) return 0;
    to_surface(gx, gy, hx, hy);
    return 1;
}
/* owner 12-14: the direction that switches sides now (-1 Left, 1 Right, 0 none): to the enemies from the ally list (pill -5) = the enemies'
 * screen side (left; right in a back attack), to the allies (pill -3) = the other one */
int padui_target_side_dir(void) {
    int s = side_pill();
    if (s < 0) return 0;
    uint64_t g = game_ptr();
    int mirrored = g ? (cui_rd32(g + cui_off(CUI_GAME_BATTLE) + cui_off(CUI_BATTLE_7DE8)) >> 2) & 1 : 0, enemy_side = mirrored ? 1 : -1;
    return g_t[s].id == -5 ? enemy_side : -enemy_side;
}
/* the pill's window rect for the host's X badge (promptbar.c); 0 = none */
int padui_target_badge(float r[4]) {
    int k = target_pill();
    if (k < 0) return 0;
    float x0, y0, x1, y1;
    to_surface(g_t[k].x, g_t[k].y, &x0, &y0); to_surface(g_t[k].x + g_t[k].w, g_t[k].y + g_t[k].h, &x1, &y1);
    r[0] = x0; r[1] = y0; r[2] = x1 - x0; r[3] = y1 - y0;
    return 1;
}
static void pad_buttons_2e(int *p) {
    uint64_t g = game_ptr();
    if (!g) return;
    if (p[PB_Y] && equip_page()) {
        if (equip_button_live(0xa8)) tap_zone_id(g + cui_off(CUI_GAME_MENU), 0xa8, "Y");
        p[PB_Y] = 0;
    }
    if (p[PB_START] && equip_page()) {
        if (equip_button_live(0xa9)) tap_zone_id(g + cui_off(CUI_GAME_MENU), 0xa9, "Start");
        p[PB_START] = 0;
    }
    if (p[PB_X] && save_delete_live()) { tap_zone_id(g + cui_off(CUI_GAME_MENU), 0x191, "X"); p[PB_X] = 0; }
}

/* main menu entry list (MenuClass mode 0, MenuSelectFunc state MenuClass+0x40 = 0) */
static int main_menu_grid(void) {
    uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    return cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 0 && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_14)) == 0 && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)) == 0;
}

/* the main menu page (MenuClass mode 0): its entry list (+0x40 == 0) or the member pick (+0x40 == 1), where MenuSelectFunc reads X
 * (0x200000) as Change: MenuClass+0x5f0 ^= 1 (HP / MP <-> JLV / AP in the rows, and the job models re-read); nothing else there reads it */
static int main_menu_page(void) {
    uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    return cui_rd32(m + cui_off(CUI_MENU_10)) == 0 && cui_rd32(m + cui_off(CUI_MENU_40)) <= 1;
}
/* owner v0.1.5: no Change (member display toggle) on it in the controller look: the rows show every field */
static int x_idle(void) { return ctrlui_active() && main_menu_page(); }

/* ---- controller UI step 2c: battle keys (docs/NOTES.md "Controller UI step 2c"; B32 Q33-Q37)
 * Only with ctrlui_active() in a battle (scene 4, no menu / dialog). BattleClass = GameClass + 0x44d80; the drawer item (+0x6e40)
 * keeps its buttons in the array at +0xb0: [1] AUTO, [2] PAUSE, [3] ESCAPE, each with a toggle byte at +0x12.
 *  Y = AUTO: flip child[1]+0x12 (what the tap does; BattleMain copies it to +0x6e35 each tick).
 *  Start = PAUSE: one tick of key bit 0 (BattleScene state 2: KeyTrigger(1) -> SE, Stop(2), state 5). Start or A while paused = a tap
 *    (state 5 leaves on any touch release and clears child[2]+0x12 itself).
 *  L + R held BATTLE_ESC_TICKS: child[3]+0x12 = 1 (CheckEscape counts +0x7e84 up to +0x7e88), 0 when either is released.
 *  The next waiting character = KB_PREV (it pops the ready queue's head): p[PB_L] here, whatever button it is on (placebtn.c; Y by default, owner 12-28: "I don't
 *    think we need two buttons to swap between characters"). */
#define BATTLE_ESC_TICKS 9     /* 300 ms with both down before child[3]+0x12 = 1 */
static int g_bl_both, g_bl_esc;

static uint64_t battle_base(void) { uint64_t g = game_ptr(); return g ? g + cui_off(CUI_GAME_BATTLE) : 0; }
static uint64_t battle_child(int k) {
    uint64_t b = battle_base(), dr = b ? cui_rd_ptr(b + cui_off(CUI_BATTLE_6E40)) : 0, arr = dr ? cui_rd_ptr(dr + cui_off(CUI_DRAWER_B0)) : 0;
    return arr ? cui_rd_ptr(arr + cui_ptr_size * (uint64_t)k) : 0;
}
static int battle_auto_on(void) { uint64_t c = battle_child(1); return c && cui_rd8(c + cui_off(CUI_ITEM_12)); }
static int battle_esc_on(void) { uint64_t c = battle_child(3); return c && cui_rd8(c + cui_off(CUI_ITEM_12)); }
static int battle_scene_free(void) {  /* a battle, no menu and no dialog over it */
    uint64_t g = game_ptr();
    return g && cui_rd32(g + cui_off(CUI_GAME_175F8)) == 4 && !cui_rd8(g + cui_off(CUI_GAME_MENU)) && !cui_rd8(g + cui_off(CUI_GAME_4DEF0));
}
static int battle_ctl_scene(void) { return battle_scene_free() && ctrlui_active(); }

/* The touch look: A on the drawer's AUTO turns it on, but while it runs no window is open, so the hand has no place and no button turned it off
 * again; and it stays on in the next battle. Y (its button in the controller look) or B turns it off. The game reads B in battle only in its
 * windows (target, skill, item, equipment): with one open B keeps its use. */
static void touch_auto_off(int *p, int cx) {
    if (!(p[PB_Y] || (p[PB_B] && cx == CX_BATTLE)) || ctrlui_active() || !battle_scene_free() || !battle_auto_on()) return;
    if (cui_rd32(battle_base() + cui_off(CUI_BATTLE_6DE8)) != 2) return;  /* (paused, results) */
    cui_wr8(battle_child(1) + cui_off(CUI_ITEM_12), 0);
    rt_log("padui: battle %s = Auto off (touch look), frame %d\n", p[PB_Y] ? "Y" : "B", g_hook_frame);
    p[PB_Y] = p[PB_B] = 0;
}

/* the menu's magic page asks who gets a spell that can go to all */
int padui_magic_whom(uint64_t m) { return cui_rd32(m + cui_off(CUI_MENU_10)) == 4 && (cui_rd32(m + cui_off(CUI_MENU_40)) & ~1u) == 2; }
static int magic_target_all(void) {
    const uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4DEF0))) return 0;
    const uint64_t m = g + cui_off(CUI_GAME_MENU);
    return padui_magic_whom(m) && cui_rd32(m + cui_off(CUI_MENU_2C4));
}

/* p[] = this tick's presses; consumed ones are cleared. Runs every tick (the L+R timers need it). */
static void battle_ctl(int *p) {
    uint64_t b = battle_base();
    if (!b || !battle_ctl_scene() || !battle_child(3)) {
        g_bl_both = 0;
        g_bl_esc = 0;
        return;
    }
    uint32_t h = held_all();
    int hl = (h >> PB_L) & 1, hr = (h >> PB_R) & 1;
    if (g_bl_esc && !(hl && hr)) {
        cui_wr8(battle_child(3) + cui_off(CUI_ITEM_12), 0);
        g_bl_esc = 0;
        rt_log("padui: battle L+R released: escape off, frame %d\n", g_hook_frame);
    }
    int st = cui_rd32(b + cui_off(CUI_BATTLE_6DE8));
    if (g_log) {  /* FFD_PADUI_LOG=1: which character's command list is open (BTLACT +4 = party slot) and the ready queue */
        static uint64_t last_cur; static int last_q = -1;
        uint64_t cur = cui_rd8(b + cui_off(CUI_BATTLE_6E0D)) ? cui_rd_ptr(b + cui_off(CUI_BATTLE_6E20)) : 0;
        int q = (cui_rd32(b + cui_off(CUI_BATTLE_7FEC)) - cui_rd32(b + cui_off(CUI_BATTLE_7FE8)) + 13) % 13;
        if (cur != last_cur || q != last_q) {
            rt_log("padui: battle menu character %d, %d waiting [", cur ? cui_rd32(cur + cui_off(CUI_CHAR_4)) : -1, q);
            for (int i = cui_rd32(b + cui_off(CUI_BATTLE_7FE8)), k = 0; k < q; k++, i = (i + 1) % 13) { uint64_t e = cui_rd_ptr(b + cui_off(CUI_BATTLE_7FF0) + cui_ptr_size * (uint64_t)i); rt_log(" %d", e ? cui_rd32(e + cui_off(CUI_ZONE_X)) : -1); }
            rt_log(" ], frame %d\n", g_hook_frame);
            last_cur = cur; last_q = q;
        }
    }
    if (st == 5) {  /* paused: Start or A closes the PAUSE box (a tap; any touch release does it) */
        g_bl_both = 0;
        if ((p[PB_A] || p[PB_START]) && cui_touch_ok() && g_tap_up_tick < 0) {
            to_surface(320.0f, 192.0f, &g_tap_x, &g_tap_y);
            rt_log("padui: %s = tap (%.0f, %.0f) to resume the paused battle, frame %d\n", p[PB_START] ? "Start" : "A", g_tap_x, g_tap_y, g_hook_frame);
            cui_touch(0, g_tap_x, g_tap_y);
            g_tap_up_tick = g_tick + 2;
        }
        p[PB_A] = p[PB_START] = p[PB_L] = p[PB_R] = 0;
        return;
    }
    if (st != 2) {
        g_bl_both = 0;
        return;
    }
    if (p[PB_Y]) {
        uint64_t c = battle_child(1);
        if (c) { cui_wr8(c + cui_off(CUI_ITEM_12), cui_rd8(c + cui_off(CUI_ITEM_12)) ? 0 : 1); rt_log("padui: battle Y = Auto %s, frame %d\n", cui_rd8(c + cui_off(CUI_ITEM_12)) ? "on" : "off", g_hook_frame); }
        p[PB_Y] = 0;
    }
    if (p[PB_START]) {
        write_bits(1, 0);  /* KeyTrigger(1) in BattleScene state 2: the game's own pause */
        rt_log("padui: battle Start = pause (key bit 0), frame %d\n", g_hook_frame);
        p[PB_START] = 0;
    }
    { int cur; if (equip_change(&cur)) return; }  /* (equip_keys has the pad there) */
    if (hl && hr) {
        if (++g_bl_both >= BATTLE_ESC_TICKS && !g_bl_esc) {
            cui_wr8(battle_child(3) + cui_off(CUI_ITEM_12), 1);
            g_bl_esc = 1;
            rt_log("padui: battle L+R held: escape on, frame %d\n", g_hook_frame);
        }
    } else g_bl_both = 0;
    if (g_bl_esc && g_log && g_bl_both % 15 == 0)  /* FFD_PADUI_LOG=1: the escape counter (+0x7e84 of +0x7e88 ticks) and the can't-escape bits (+0x7de8 bit 4 = boss script) */
        rt_log("padui: battle escape %d / %d, flags %#x, frame %d\n", cui_rd32(b + cui_off(CUI_BATTLE_7E84)), cui_rd32(b + cui_off(CUI_BATTLE_7E88)), cui_rd32(b + cui_off(CUI_BATTLE_7DE8)), g_hook_frame);
}


/* ---- controller UI step 2d (docs/NOTES.md): B cancels a field select list (YES_NO / DIVERGE, MoveMessageSelect 0x3c5834) by writing the
 * list widget's result for its LAST row (B33 Q56): widget FieldClass+0xfc00 (+0x40 = 1, +0x44 = 1, +0x48 = count - 1), count = FieldClass+0x39c.
 * YES_NO (FieldClass+0x390 == 0): last row = No, always. DIVERGE: allowed except the 6 lists whose last row is not an exit plus 2 pagination
 * "Back" lists (B33 Q56, shipped data, scenarios 0-15; 'Leave / No / Do nothing' end the other 78+). The running list is identified by
 * (scenario GameClass+0x19fe0, map id FieldClass+0xdc10, row count, the rows' target script lines at FieldClass+0x3a8+8i+4): the game keeps no
 * "current script line" for a waiting list, but the target lines are the DIVERGE operand (EVENTS.md: pairs of text id + target line), so
 * they pin the list the same way (scn/map/event/line below were read from the data with evdump; language independent). */
typedef struct { int scn, map, count, lines[5]; } nocancel_t;
static const nocancel_t k_nocancel[] = {
    {7, 399, 2, {118, 125}},                 /* ev 1 line 117: High / Low (forced bet) */
    {7, 9999, 2, {118, 125}},                /* ev 1 line 117 (same event, test map id) */
    {7, 327, 3, {28, 3, 25}},                /* ev 8 line 1: Wager / Information / Hear an explanation */
    {7, 392, 3, {28, 3, 25}},
    {7, 327, 5, {48, 50, 52, 54, 0}},        /* ev 8 line 46: pagination, last row 'Back' is not the exit */
    {7, 392, 5, {48, 50, 52, 54, 0}},
    {11, 2113, 3, {33, 49, 33}},             /* ev 12 line 32: story choice */
};
static uint64_t sel_field(void) { uint64_t g = game_ptr(); return g ? g + cui_off(CUI_GAME_FIELD) : 0; }
/* the select list on screen now: its widget and row count (0 = none) */
static int sel_list(uint64_t *w) {
    uint64_t f = sel_field();
    if (!f || g_ctx_kind != CX_FALLBACK || !strstr(g_fb_names, "MoveMessageSelect")) return 0;
    int n = cui_rd32(f + cui_off(CUI_FIELD_39C));
    uint64_t wid = cui_rd_ptr(f + cui_off(CUI_FIELD_FC00));
    if (n < 2 || n > 32 || !wid) return 0;
    if (w) *w = wid;
    return n;
}
/* Screens where the game itself draws its hand, whatever look is on and whatever was used last: a question's answers, the target of an attack or a spell, the title's menu. After a finger or the
 * mouse the first press there does its work at once; elsewhere in the touch look nothing shows what A would do, and the first press only shows it (g_show).
 * For the first ticks of such a list not yet: a press made with the tap that opened it does not answer it */
static int g_game_hand;  /* ticks it has been there */
static int target_hand(void) {  /* the row its hand is on */
    const int fi = focus_index();
    return padui_scene() == 4 && g_ctx_kind == CX_FALLBACK && !strncmp(g_fb_names, "SelectTargetExec", 16) && fi >= 0 && g_t[fi].kind == T_CELL && (int32_t)cui_rd32(g_t[fi].item + cui_off(CUI_ITEM_F8)) >= 0;
}
static void game_hand_tick(void) { g_game_hand = sel_list(NULL) || target_hand() || (title_menu_up(NULL) && (int32_t)cui_rd32(game_ptr() + cui_off(CUI_GAME_16A0C)) >= 0) ? g_game_hand + 1 : 0; }
/* last row index when B may cancel the list now, else -1 */
static int sel_cancel_row(void) {
    if (!ctrlui_active()) return -1;
    int n = sel_list(NULL);
    if (!n) return -1;
    uint64_t f = sel_field();
    if (cui_rd32(f + cui_off(CUI_FIELD_390)) == 0) return n - 1;  /* YES_NO: No */
    int scn = cui_rd32(game_ptr() + cui_off(CUI_GAME_19FE0)), map = cui_rd32(f + cui_off(CUI_FIELD_DC10));
    for (size_t i = 0; i < sizeof k_nocancel / sizeof k_nocancel[0]; i++) {
        const nocancel_t *e = &k_nocancel[i];
        if (e->scn != scn || e->map != map || e->count != n) continue;
        int same = 1;
        for (int k = 0; k < n; k++) if (cui_rd32(f + cui_off(CUI_FIELD_3A8) + cui_off(CUI_FIELD_3A8_STRIDE) * (uint64_t)k + cui_off(CUI_FIELD_3A8_LINE)) != e->lines[k]) same = 0;
        if (same) return -1;
    }
    return n - 1;
}

/* the list control (FieldClass+0xfc08): rows at +0xc8 (0x18 each, the row's string pointer at +8), count at +0xc0 */
static const char *sel_last_text(void) {
    uint64_t f = sel_field(), l = f ? cui_rd_ptr(f + cui_off(CUI_FIELD_FC08)) : 0, rows = l ? cui_rd_ptr(l + cui_off(CUI_LIST_C8)) : 0;
    int n = sel_list(NULL), c = l ? cui_rd32(l + cui_off(CUI_ITEM_C0)) : 0;
    if (!n || !rows || c != n) return NULL;
    uint64_t sp = cui_rd_ptr(rows + cui_off(CUI_ROW_STRIDE) * (uint64_t)(n - 1) + cui_off(CUI_ROWS_8));
    return sp && *cui_cstr(sp) ? cui_cstr(sp) : NULL;
}
static int g_sel_pending = -1;  /* row to choose at the next MoveMessageSelect, -1 none */
/* B pressed on a select list: ask for the last row (B33 Q56). The result is written by padui_select_apply, right after MoveMessageSelect's
 * own MenuWidget::Update (that call rewrites the result fields each tick, so a write from padui_frame would be lost; CTRLUI_PRE 0x3c5854). */
static int sel_cancel(void) {
    int row = sel_cancel_row();
    if (row < 0) return 0;
    g_sel_pending = row;
    rt_log("padui: B on a select list = choose the last row %d, frame %d\n", row, g_hook_frame);
    return 1;
}
void padui_select_apply(uint64_t widget) {
    if (g_sel_pending < 0 || !widget) return;
    cui_wr32(widget + cui_off(CUI_WIDGET_40), 1);
    cui_wr32(widget + cui_off(CUI_WIDGET_44), 1);
    cui_wr32(widget + cui_off(CUI_WIDGET_48), g_sel_pending);
    rt_log("padui: select list result written: row %d, frame %d\n", g_sel_pending, g_hook_frame);
    g_sel_pending = -1;
}
#ifdef FFD_V113
/* 1.1.3: no callee-saved widget register is known at the after-Update point (0xaee8e), so the widget is read from FieldClass+0xd88c */
void padui_select_apply_field(void) { uint64_t f = sel_field(); if (f) padui_select_apply(cui_rd_ptr(f + cui_off(CUI_FIELD_FC00))); }
#endif

/* ---- controller UI step 6f (docs/decomp/CTRLUI-B31.md Q9): world-map viewer pad zoom. Zoom +0xc60/+0xc64 (both, as the pinch does),
 * pan now +0xc58/+0xc5c and target +0xc68/+0xc6c; ExecWorldMap clamps zoom to [1, 3.5] and pan to [384 - zoom * 384, 0]. The view
 * centre stays put: pan' = 192 - (192 - pan) * zoom' / zoom. Y = in, X = out, 0.5 per press. No pad pan: only the left stick reaches padui. */
static void worldmap_zoom(int dir) {
    uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    if (!g || !cui_rd8(m) || cui_rd32(m + cui_off(CUI_MENU_10)) != 0x10) return;
    float z = cui_rdf(m + cui_off(CUI_MENU_C60)), nz = z + 0.5f * dir;
    if (nz < 1.f) nz = 1.f;
    if (nz > 3.5f) nz = 3.5f;
    if (z < 1.f || nz == z) return;
    float k = nz / z;
    cui_wrf(m + cui_off(CUI_MENU_C60), nz); cui_wrf(m + cui_off(CUI_MENU_C64), nz);
    cui_wrf(m + cui_off(CUI_MENU_C68), 192.f - (192.f - cui_rdf(m + cui_off(CUI_MENU_C68))) * k); cui_wrf(m + cui_off(CUI_MENU_C6C), 192.f - (192.f - cui_rdf(m + cui_off(CUI_MENU_C6C))) * k);
    cui_wrf(m + cui_off(CUI_MENU_C58), 192.f - (192.f - cui_rdf(m + cui_off(CUI_MENU_C58))) * k); cui_wrf(m + cui_off(CUI_MENU_C5C), 192.f - (192.f - cui_rdf(m + cui_off(CUI_MENU_C5C))) * k);
    rt_log("padui: world map zoom %.2f -> %.2f, frame %d\n", z, nz, g_hook_frame);
}

/* step 6h: right stick pans the world-map viewer. The pan values are in screen units (the clamp is [384 - zoom * 384, 0]), so a fixed
 * step per tick is the same screen speed at every zoom. Only the target +0xc68 / +0xc6c is written (ExecWorldMap eases and clamps).
 * Stick right = the view moves right = the map content moves left = pan decreases. */
static void worldmap_pan(void) {
    uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    if (!g || !cui_rd8(m) || cui_rd32(m + cui_off(CUI_MENU_10)) != 0x10 || !ctrlui_active()) return;
    float x = g_s2x + (g_s2key[PB_RIGHT] - g_s2key[PB_LEFT]), y = g_s2y + (g_s2key[PB_DOWN] - g_s2key[PB_UP]);
    float len = sqrtf(x * x + y * y);
    if (len > 1.f) { x /= len; y /= len; len = 1.f; }
    float dz = keys_deadzone();  /* the F1 Controls dead zone row (owner 12-12; default 0.25) */
    if (len < dz) return;
    float k = (len - dz) / (1.f - dz) / len;  /* radial deadzone, rescaled so the edge is still full speed */
    float z = cui_rdf(m + cui_off(CUI_MENU_C60)), tx = cui_rdf(m + cui_off(CUI_MENU_C68)) - x * k * 12.f, ty = cui_rdf(m + cui_off(CUI_MENU_C6C)) - y * k * 12.f;
    float lo = 384.f - (z < 1.f ? 1.f : z > 3.5f ? 3.5f : z) * 384.f;
    tx = tx < lo ? lo : tx > 0.f ? 0.f : tx;
    ty = ty < lo ? lo : ty > 0.f ? 0.f : ty;
    cui_wrf(m + cui_off(CUI_MENU_C68), tx); cui_wrf(m + cui_off(CUI_MENU_C6C), ty);
}

static int save_yn_up(void);
static int job_popup(void);
static int g_reveal;  /* a touch-only screen just opened: its focused row is scrolled into view once */
static char g_last_log[128];  /* padui_frame's input line: a held direction auto-repeats every 5 ticks, so a line is logged only when it
                               * says something new (cleared when nothing is held: the next press logs again) */
static void item_discard_step(int *p);
static void list_page(int *p);
static void battle_page(int dir);
static void menu_row_step(void);
void ctrlui_off_shift(int on);
void ctrlui_on_page(int on);
void padui_frame(void) {
    rt_freed_frame();  /* freed.c */
    {   /* ctrlui.c: kept until the window size changes, so it does not go on and off between screens */
        static int w, h, on;
        if (w != cui_surface_w() || h != cui_surface_h()) { w = cui_surface_w(); h = cui_surface_h(); on = 0; }
        if (cui_ws_dy() != 0) on = 1;  /* owner 12-18: also the touch panel's lift (-6 with Fit / Large): the target hand is taken back by it */
        ctrlui_off_shift(on);
    }
    ctrlui_on_page(equipask_page());
    static int init;
    if (!init) { init = 1; g_log = getenv("FFD_PADUI_LOG") ? atoi(getenv("FFD_PADUI_LOG")) : 0; }
    if (g_tick == g_step_tick) return;  /* our last writes are not consumed yet */
    g_step_tick = g_tick;
    pick_sound();  /* (before every return below: the hero pick is open while none of them holds; it only reads, and calls the game here, between its frames) */
    anyjob_frame();
    worldmap_pan();  /* step 6h */
    worldmap_tab_sync();  /* walk W19 */
    shop_step();

    if (g_tap_up_tick >= 0 && g_tick >= g_tap_up_tick) {
        if (cui_touch_ok()) cui_touch(2, g_tap_x, g_tap_y);
        g_tap_up_tick = -1;
    }

    name_step();
    if (padui_modal && g_menu_row) menu_row_step();  /* (a host box: the row goes with the prompt line) */
    if (padui_modal) {  /* name entry keyboard (textbox.c): every pulse goes there, directions auto-repeat */
        for (int b = 0; b < PB_COUNT; b++)
            if (pulse_of(b) && padui_modal) padui_modal(b);
        placebtn_drop();
        return;
    }
    int cx = classify();
    touch_battle_step(cx);
    g_idle_x = x_idle();
    menu_row_step();
    if (g_log > 2 && game_ptr()) {  /* FFD_PADUI_LOG=3: MenuClass touch zones whenever they change */
        uint64_t g = game_ptr();
        static char last[2048];
        char now[2048];
        snprintf(now, sizeof now, "padui: menu %d mode %d state %d sub %d, zones:", cui_rd8(g + cui_off(CUI_GAME_MENU)), cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)),
                 cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_14)), cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40)));
        for (int k = 0; k < 32; k++) {
            int id, fl;
            float r[4];
            if (zone_rect(g + cui_off(CUI_GAME_MENU), k, &id, r, &fl))
                snprintf(now + strlen(now), sizeof now - strlen(now), " %#x(%x)@%.0f,%.0f,%.0fx%.0f", id, fl, r[0], r[1], r[2], r[3]);
        }
        if (strcmp(now, last)) { rt_log("%s, frame %d\n", now, g_hook_frame); snprintf(last, sizeof last, "%s", now); }
    }
    static int last_nt = -1;
    static char last_names[256];
    if (cx != g_last_ctx || (cx == CX_FALLBACK && (g_nt != last_nt || strcmp(last_names, g_fb_names)))) {
        rt_log("padui: screen = %s, frame %d\n", k_cx_name[cx], g_hook_frame);
        for (int b = 0; b <= PB_RIGHT; b++) g_hold_ticks[b] = -100000;  /* a direction held across a screen change does not repeat */
        if (cx == CX_FALLBACK) {
            /* a touch-only screen that comes back starts from its default again: the same field YES_NO list is
             * reused at the same address, and a focus left on No from the last time (while the game's own hand
             * starts on Yes) made the first A only select No */
            if (cx != g_last_ctx) g_focus.valid = 0;
            log_targets();
            g_reveal = 1;
            /* script tag = the first touch-only screen's function name (BattleMenuMain, SelectTargetExec, ...) */
            char tag[32];
            snprintf(tag, sizeof tag, "%.*s", (int)strcspn(g_fb_names, "+ :"), g_fb_names);
            if (g_hook_mark && tag[0]) g_hook_mark(tag);
        }
        g_last_ctx = cx;
        last_nt = g_nt;
        snprintf(last_names, sizeof last_names, "%s", g_fb_names);
    }
    g_ctx_kind = cx;
    if (g_sel_pending >= 0 && !sel_list(NULL)) g_sel_pending = -1;

    if (g_help_host && !help_list()) g_help_host = 0;  /* any screen change drops the host focus */
    int p[PB_COUNT];
    for (int b = 0; b < PB_COUNT; b++) p[b] = pulse_of(b);
    if (cx == CX_FIELD && p[PB_X] && field_tap(0x10000, "X = tap Disembark")) { p[PB_X] = 0; placebtn_drop(); }  /* (before the map, also on X) */
    const int magic_all = magic_target_all();
    if (placebtn_tick(p, cx == CX_FIELD, magic_all || padui_scene() == 4, held_all())) p[PB_R] = 1;  /* the map as on R */
    if (padui_scene() != 4) list_page(p);
    if (magic_all) p[PB_Y] = p[PB_L] = p[PB_R] = 0;  /* (Auto is no key there; the game reads no L / R in that step) */
    touch_auto_off(p, cx);  /* (in a battle p[PB_Y] = Auto, p[PB_X] = one / all, p[PB_L] = the next hero from here on: placebtn.h) */
    battle_ctl(p);
    help_scroll_tick(p);
    int any = 0;
    for (int b = 0; b < PB_COUNT; b++) any |= p[b];
    static uint32_t next_trig;  /* a second pulse for the tick after (main menu up/down = two steps) */
    if (next_trig) {
        if (cx == CX_KEYPAD) write_bits(next_trig, 0);
        next_trig = 0;
    }
    if (cx == CX_FIELD) {  /* B36: the field UI is suspended (FieldClass+0xe46c > 0, e.g. the card game): MoveMainProcess writes no d-pad bits, so hold one here (never a trigger, never with A) */
        uint64_t g = game_ptr();
        if (g && (int32_t)cui_rd32(g + cui_off(CUI_GAME_FIELD) + cui_off(CUI_FIELD_E46C)) > 0 && !p[PB_A] && !((held_all() >> PB_A) & 1)) {
            uint32_t kb = keys_walk_keybit();
            if (kb) write_bits(0, kb);
        }
    }
    if (g_reveal && cx == CX_FALLBACK) {  /* ORCH 12-13: a screen that opens with its focused row scrolled out of view shows it (once, so touch
                                           * drags are not undone): the hand and A on the same, visible member */
        g_reveal = 0;
        int fi = focus_index();
        if (fi < 0) { fi = default_focus(); if (fi >= 0) set_focus(fi); }
        if (fi >= 0 && g_t[fi].kind == T_ITEM && !g_t[fi].vis && g_t[fi].owner && (is_itemlist(g_t[fi].owner) || g_formation))
            itemlist_show(g_t[fi].owner, &g_t[fi]);
    } else if (cx != CX_FALLBACK) g_reveal = 0;
    item_discard_step(p);  /* owner 12-14: X = Discard on the Item page */
    all_from_tick();
    game_hand_tick();
    if (!any) {
        if (!held_all()) g_last_log[0] = 0;
        if (cx == CX_FALLBACK && focus_index() < 0) { int d = default_focus(); if (d >= 0) set_focus(d); }
        {   /* finding 10 follow-up (B): a list re-Created under the focus (the battle equip change after an equip: the game restores its scroll a
             * tick after padui re-picked cell 0) leaves the focused cell out of view and no hand: after a few idle ticks re-pick (the list's
             * selection, else the first visible cell). Not at once: a pad scroll makes its target visible within a tick or two. */
            static int hid;
            static float at;  /* the list's scroll: a long way (Up from the first row to the last) takes more ticks, wait while it moves (12-24) */
            int fi = focus_index();
            const float now = fi >= 0 && g_t[fi].kind == T_CELL ? cui_rdf(g_t[fi].item + cui_off(CUI_ITEM_54)) : 0;
            if (now != at) { at = now; hid = 0; }
            if (cx == CX_FALLBACK && fi >= 0 && g_t[fi].kind == T_CELL && !g_t[fi].vis) {
                if (++hid >= 4) { int d = default_focus(); if (d >= 0 && g_t[d].vis) { set_focus(d); rt_log("padui: focused cell out of view, re-picked, frame %d\n", g_hook_frame); } hid = 0; }
            } else hid = 0;
        }
        if (cx == CX_FALLBACK) cui_sync();
        if (cx == CX_FALLBACK) select_sync();
        return;
    }
    ctrlui_off_pad(1);  /* #15: controller_ui=off + a pad: the hand hooks follow the pad from now on (a touch clears it) */
    equip_keys(p);
    if (p[PB_A] && battle_bottom_msg()) {  /* issue #2: A = a tap on the battle message box (any screen padui thinks it is on), as a touch pages it */
        if (cui_touch_ok() && g_tap_up_tick < 0) {
            to_surface(320.0f, 356.0f, &g_tap_x, &g_tap_y);
            rt_log("padui: A = tap (%.0f, %.0f) on the battle message, frame %d\n", g_tap_x, g_tap_y, g_hook_frame);
            cui_touch(0, g_tap_x, g_tap_y);
            g_tap_up_tick = g_tick + 2;
        }
        p[PB_A] = 0;
    }
    if (cx != CX_FALLBACK) g_show = 1;
    static const uint32_t dirbits[4] = {KB_UP, KB_DOWN, KB_LEFT, KB_RIGHT};
    static const char *bn[PB_COUNT] = {"up", "down", "left", "right", "A", "B", "X", "L", "R", "Start", "Y"};
    char names[64] = "";
    for (int b = 0; b < PB_COUNT; b++)
        if (p[b]) snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", names[0] ? "+" : "", bn[b]);
    uint32_t trig = 0, held = 0;
    switch (cx) {
    case CX_FIELD:
        if (p[PB_R] && !field_tap(0x10001, "R = tap Map")) g_map_wanted = 1;  /* no Map button of the game here (towns, dungeons): our own page, if it can (host/mappage.h) */
        if (p[PB_A]) { trig |= KB_OK; held |= KB_OK; }
        /* owner 12-08 night: the pad's north face button (Y / Triangle / Nintendo X) or Start opens the menu on the field and world map, B no
         * longer does from a gamepad; the keyboard keeps Esc / X (they arrive as B) and test scripts (--key b) keep B. Controller UI on and off
         * alike (a binding, not a look). */
        if (p[PB_Y] || p[PB_START] || (p[PB_B] && g_press_src[PB_B] != KEYS_GAMEPAD)) trig |= KB_SOFT2;
        break;
    case CX_BATTLE:
        if (p[PB_A] && battle_paused()) {  /* the PAUSE button's "Pause" box closes on any tap */
            if (cui_touch_ok() && g_tap_up_tick < 0) {
                to_surface(320.0f, 192.0f, &g_tap_x, &g_tap_y);
                rt_log("padui: A = tap (%.0f, %.0f) to resume the paused battle, frame %d\n", g_tap_x, g_tap_y, g_hook_frame);
                cui_touch(0, g_tap_x, g_tap_y);
                g_tap_up_tick = g_tick + 2;
            }
        } else if (p[PB_A]) trig |= KB_OK;  /* message waits / result read KeyRepeat(0x100000) */
        if (p[PB_B]) trig |= KB_SOFT2;
        if (p[PB_L]) trig |= KB_PREV;
        break;
    case CX_KEYPAD:
        if (one_button_box()) {  /* B and Start close it as A does (owner 12-28); the page under it stands still, so nothing else goes out */
            if (p[PB_A] || p[PB_B] || p[PB_START]) trig |= KB_OK;
            break;
        }
        shop_keys(p);
        job_levels_scroll(p);
        {   /* the Job page: Y = the details of the job under the hand, and back. Until then A changes nothing, in either look and on both of its views (a finger on the
             * touch look's "Change jobs" does what it says), and back goes first: the game asks for A and the d-pad before B */
            const int at = jobinfo_page();
            if (at == 2) {
                p[PB_A] = 0;
                if (p[PB_Y] || p[PB_B]) { p[PB_B] = 1; p[PB_UP] = p[PB_DOWN] = p[PB_LEFT] = p[PB_RIGHT] = 0; }
            }
            else if (at == 1 && p[PB_Y] && !p[PB_A] && !p[PB_B]) { jobinfo_ask(); p[PB_A] = 1; }
            if (at) p[PB_Y] = 0;
        }
        if (job_popup()) {  /* issue #5 (B56): the Job screen's Change jobs / Max JLV up popup is drawn as a column but the game reads only
                             * Left / Right (0x50050, a toggle): Up / Down send those */
            if (p[PB_UP]) { p[PB_UP] = 0; trig |= KB_LEFT; }
            if (p[PB_DOWN]) { p[PB_DOWN] = 0; trig |= KB_RIGHT; }
        }
        if (save_yn_up() && cui_rd32(game_ptr() + cui_off(CUI_GAME_4E0EC)) == 10) {  /* owner 12-08 night: the save scene's Yes | No row: Left / Right = the game's own Up / Down (cursor +0x4e0f8).
                              * W 12-11 (M's report): every look, so Left = Yes / Right = No also where Yes sits above No (touch look) */
            if (p[PB_LEFT]) { p[PB_LEFT] = 0; trig |= KB_UP; }
            if (p[PB_RIGHT]) { p[PB_RIGHT] = 0; trig |= KB_DOWN; }
        }
        if (save_del_page(game_ptr())) {
            int d = p[PB_UP] || p[PB_DOWN] || p[PB_LEFT] || p[PB_RIGHT];
            p[PB_UP] = p[PB_DOWN] = p[PB_LEFT] = p[PB_RIGHT] = 0;
            if (d) { g_del_cur ^= 1; cursor_se(); }
            if (p[PB_A] && g_del_cur) { p[PB_A] = 0; p[PB_B] = 1; }  /* No */
        }
        if (help_list()) {
            if (g_help_host) {
                if (p[PB_UP]) p[PB_UP] = 0;
                if (p[PB_DOWN]) { p[PB_DOWN] = 0; g_help_host = 0; }
                if (p[PB_A]) { p[PB_A] = 0; if (padui_controls_open) padui_controls_open(); }
                p[PB_LEFT] = p[PB_RIGHT] = 0;
            } else if (p[PB_UP] && cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_890)) == 0 && padui_controls_open) {
                p[PB_UP] = 0;
                g_help_host = 1;
            }
        }
        if (main_menu_grid() && ctrlui_active()) {  /* controller UI: one vertical command window, in our own order */
            if (p[PB_A] && cmdlay_own_row()) { p[PB_A] = 0; g_beasts_wanted = 1; }  /* our own row: the page opens over the menu (host/settings_beasts.inc) */
            if (p[PB_UP] != p[PB_DOWN] && !p[PB_A]) { cmdlay_row_step(p[PB_DOWN] ? 1 : -1); cursor_se(); }
        } else if (main_menu_grid()) {
            /* touch look: the main menu's 10 entries are drawn as a 2-column grid but the game steps them as one list (up = -1,
             * down = +1, wrapping; left/right unused): left/right = one step, up/down = two steps (two ticks) */
            if (p[PB_LEFT]) trig |= KB_UP;
            if (p[PB_RIGHT]) trig |= KB_DOWN;
            if (p[PB_UP]) { trig |= KB_UP; next_trig = KB_UP; }
            if (p[PB_DOWN]) { trig |= KB_DOWN; next_trig = KB_DOWN; }
        } else
            for (int d = 0; d < 4; d++) if (p[d]) trig |= dirbits[d];
        if (p[PB_A]) trig |= KB_OK;
        pad_buttons_2e(p);
        if (p[PB_START] && menu_zone_button(PB_START)) p[PB_START] = 0;
        if (p[PB_START] && jobwork_page() >= 0) { jobwork_ask(); cursor_se(); p[PB_START] = 0; }  /* the Job page: our "Job points" (the host opens it) */
        if (p[PB_L] && menu_zone_button(PB_L)) p[PB_L] = 0;
        if (p[PB_R] && menu_zone_button(PB_R)) p[PB_R] = 0;
        if (p[PB_Y] && main_menu_grid()) trig |= KB_SOFT2;  /* owner 12-08 night: Y also closes the main menu from its top level (open / close toggle) */
        if (p[PB_B] || p[PB_START]) trig |= KB_SOFT2;
        if (p[PB_X] && x_idle()) p[PB_X] = 0;
        if (p[PB_X] && anyjob_page() > 0) { anyjob_ask(); p[PB_X] = 0; }  /* the Job page: the other side's jobs */
        if (p[PB_X]) trig |= KB_SOFT1;
        if (p[PB_L]) trig |= KB_PREV;
        if (p[PB_R]) trig |= KB_NEXT;
        break;
    case CX_FALLBACK: {
        battle_page(placebtn_page);
        side_keys(p);  /* issue #16: the Row / Defend side windows in the battle command list */
        if (p[PB_LEFT] && (target_all(PB_LEFT) || target_side(PB_LEFT))) p[PB_LEFT] = 0;
        else if (p[PB_RIGHT] && (target_all(PB_RIGHT) || target_side(PB_RIGHT))) p[PB_RIGHT] = 0;
        if (p[PB_X] && target_x()) p[PB_X] = 0;  /* owner 12-08 night: X = the single <-> all pill in battle target select */
        int was_shown = g_show || ctrlui_active() || g_game_hand > 5;  /* step 3: the hand is drawn also after a mouse use, so the first press moves it (the outline-only first press is for controller_ui off) */
        if (p[PB_B] && sel_cancel()) p[PB_B] = 0;  /* step 2d: the result is written, no key bit (it would do nothing anyway) */
        if (p[PB_UP] || p[PB_DOWN] || p[PB_LEFT] || p[PB_RIGHT] || p[PB_A]) g_show = 1;
        if (focus_index() < 0) { int d = default_focus(); if (d >= 0) set_focus(d); }
        cui_sync();
        if (was_shown) {
            for (int d = 0; d < 4; d++) if (p[d]) move_focus(d);
            if (p[PB_A]) tap_focus();
        }
        if (p[PB_L] && config_tab_tap(-1)) p[PB_L] = 0;  /* step 6g */
        if (p[PB_R] && config_tab_tap(1)) p[PB_R] = 0;
        if (p[PB_L] && worldmap_tab_tap(-1)) p[PB_L] = 0;  /* walk W19 */
        if (p[PB_R] && worldmap_tab_tap(1)) p[PB_R] = 0;
        if (p[PB_B] || p[PB_START]) trig |= KB_SOFT2;
        if (p[PB_L]) trig |= KB_PREV;
        if (p[PB_R]) trig |= KB_NEXT;
        if ((p[PB_X] || p[PB_Y]) && ctrlui_active()) worldmap_zoom(p[PB_Y] ? 1 : -1);  /* step 6f */
        break;
    }
    }
    if (trig || held) write_bits(trig, held);
    char line[128];
    snprintf(line, sizeof line, "%s on %s -> trigger %#x held %#x", names, k_cx_name[cx], trig, held);
    if (strcmp(line, g_last_log)) { rt_log("padui: %s, frame %d\n", line, g_hook_frame); snprintf(g_last_log, sizeof g_last_log, "%s", line); }
}

/* ---- prompt bar (controller UI step 1c, docs/NOTES.md): what the buttons do on the screen that is up right now.
 * Only what the pad already does through padui is listed. The label is a system_message section 0 id (the game's own text in the
 * running language, read live from the string table at GameClass+0x4de00); 0 = glyph alone (no game string fits).
 * Label sources: 441 Select, 440 Back, 448 Change, 121 Use, 123 Discard, 122 Organize, 200 Buy, 201 Sell, 451 Details,
 * 27 Equipment, 457 Row; step 2b: 106 Change jobs, 112 Accept, 24 Ability (status page toggle), PB_LEFT = left / right. */
const char *padui_sysmsg(int id) {
    uint64_t g = game_ptr();
    if (!g || id <= 0 || id >= 596) return NULL;
    uint64_t tab = cui_rd_ptr(g + cui_off(CUI_GAME_4DE00));
    if (!tab) return NULL;
    uint64_t p = cui_rd_ptr(tab + cui_ptr_size * (uint64_t)id);
    if (!p || !*cui_cstr(p)) return NULL;
    return cui_cstr(p);
}

/* ---- controller UI step 2b (docs/NOTES.md): table pills (MenuClass widget table, DrawWidget) that are not drawn while ctrlui_active().
 * Only pills whose function the pad ALREADY reaches on that screen; hit rects stay live (draw skip only, see ctrlui_hooks.c). The
 * pad key that replaces each is shown by padui_prompts (PB_LEFT = left / right). Screen = MenuClass mode (+0x10), `grid` = main
 * menu entry list up, `save` = the save / load scene (GameClass+0x4e0c8) instead of a MenuClass mode.
 * Kept on purpose (no pad key yet or they are the choice): Use 0x93, Discard 0x95 (the Item mode display), Yes / No 0x142 / 0x143, name entry 0x162 / 0x163, Config tabs 0x18d..0x18f (MenuWidget items), Item Accept 0x170,
 * Back on screens padui_prompts does not list (formation, config, help, world map, name entry). */
#define PM_SAVE (1ull << 32)  /* k_pills masks: bits 0..31 = MenuClass mode, flags in the high half (step 6g) */
#define PM_GRID (1ull << 33)
static const struct { int id; uint64_t modes; int key; } k_pills[] = {
    {0x186, PM_SAVE | 1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 4 | 1u << 5 | 1u << 6 | 1u << 8 | 1u << 11 | 1u << 13 | 1u << 16, PB_B},  /* Back: 0x400000 (8 = config, 11 = help list and its pages, 16 = world map viewer) */
    {0x187, 1u << 0 | PM_GRID, PB_X},                    /* main menu Change (member display): 0x200000 while the list is up */
    {0x94,  1u << 3, PB_START},                          /* Item Organize: Start taps the zone */
    {0x93,  1u << 3, PB_L},                              /* Item Use / Discard (step 4b): L / R tap the zones; the host tag (padui_item_mode) shows the mode */
    {0x95,  1u << 3, PB_R},
    {0x18a, 1u << 2 | 1u << 5, PB_X},                    /* Ability / Equip Row: 0x200000 */
    {0x18b, 1u << 13, PB_X},                             /* shop Details: 0x200000 */
    {0x18c, 1u << 13, PB_START},                         /* shop Equipment: Start taps the zone */
    {0x193, 1u << 13, PB_LEFT},                          /* shop quantity +: right */
    {0x194, 1u << 13, PB_LEFT},                          /* shop quantity -: left */
    {0x195, 1u << 13, PB_A},                             /* shop Accept: confirm */
    {0x188, 1u << 1 | 1u << 6, PB_LEFT},                 /* Job state 2 / Status Change: left / right toggles the view / page */
    {0x189, 1u << 1, PB_A},                              /* Job "Change jobs": confirm in state 2 (checked 12-08) */
    {0x190, 1u << 6, PB_LEFT},                           /* Status page toggle (Ability): left / right */
    {0xa8,  1u << 5, PB_Y},                              /* Equip Optimize: Y taps the zone (step 2e) */
    {0xa9,  1u << 5, PB_START},                          /* Equip Remove all: Start taps the zone (step 2e) */
    {0x191, PM_SAVE, PB_X},                              /* save list Delete: X taps the zone (list mode 1; step 2e) */
};
/* step 6g: the world-map viewer's Back is a JobsMenuButton (type 3, id 1, 128x40; the Town / Dungeon tabs are 126 wide), not a table pill:
 * ctrlui_hooks.c skips its Draw (hit rect stays) while the controller UI is active in MenuClass mode 0x10 */
/* walk batch A (W2, W13, W15; controller mode): buttons drawn as their label only (ctrlui_hooks.c 0x3ac178 runs the draw with type 0):
 * the generic two-button dialog's Yes / No pills (type 3, dialog widget GameClass+0x4dee8 while +0x4def0), the title menu rows' selected
 * lines (type 4, TitleScene widget +0x169e8) and the type-5 rows of the list in the party widget MenuClass+0xc10 (member-pick name column,
 * Job popup; B42 Q-w5). The game hand shows the focus. */
uint64_t g_draw_widget;  /* the MenuWidget whose Draw is running (ctrlui_hooks.c 0x4138e4, controller mode), else 0 */
int padui_pick_widget(void) {  /* B69: the widget being drawn is the field target pick (MenuClass+0xc18, walk W9), controller look */
    uint64_t g = game_ptr();
    return g && ctrlui_active() && g_draw_widget && cui_rd8(g + cui_off(CUI_GAME_MENU)) && (g_draw_widget == cui_rd_ptr(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C18)) ||
           g_draw_widget == cui_rd_ptr(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C10)));  /* + finding 20: the member list (main menu, Job, Row) */
}
static int widget_has(uint64_t w, uint64_t it) {
    if (!w) return 0;
    for (uint64_t node = cui_rd_ptr(w + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) if (cui_rd_ptr(node + cui_off(CUI_NODE_ITEM)) == it) return 1;
    return 0;
}
/* walk W16 (controller mode): the name entry's Reset to default / Accept pills (DrawWidget zones 0x162 / 0x163, menu mode 0xf) lose their
 * DrawButton frame (ctrlui_hooks.c 0x40619c); label, hit rect and the pad mapping stay */
int padui_frame_hidden(int id) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    return cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 0xf && (id == 0x162 || id == 0x163);
}
/* walk leftover (12-08 night, as W2): the save scene's Yes / No (zones 0x142 / 0x143, mode 10: resume / load / overwrite confirm) without the
 * pill frame and its check / X icon (ctrlui_hooks.c DrawButton 0x40619c, icon 0x405f7c); label, hit rect and the keypad cursor stay */
static int job_popup(void) {  /* issue #5: the Job screen (MenuClass mode 1, JobFunc) in state 0 (+0x40): its popup */
    uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_MENU))) return 0;
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    return cui_rd32(m + cui_off(CUI_MENU_10)) == 1 && cui_rd32(m + cui_off(CUI_MENU_40)) == 0 && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd8(g + cui_off(CUI_GAME_4E0C8));
}
/* ---- L / R = one screen of a list (owner 12-28: "using lb and rb for paging should be fine on pages with lists"; controller look). Only where the two have no
 * other job: the Item page's list, a shop's two lists, the save list, a battle's item and skill lists. One jump and one sound; the hand keeps its place on the screen; at the first and
 * the last entry it stops */
static int page_to(int at, int count, int cols, int rows, int top, int dir, int *ntop) {  /* the entry the hand goes to, -1 = none; *ntop: the first row in sight then */
    if (count < 1 || cols < 1 || rows < 1 || at < 0 || at >= count) return -1;
    const int last = (count - 1) / cols, row = at / cols, most = last + 1 > rows ? last + 1 - rows : 0;
    int to = row + dir * rows;
    to = to < 0 ? 0 : to > last ? last : to;
    if (to == row) return -1;
    top += dir * rows;
    *ntop = top < 0 ? 0 : top > most ? most : top;
    to = to * cols + at % cols;
    return to < count ? to : count - 1;
}
/* the game's own lists: its hand (Item: MenuClass+0x28, two columns; saves: GameClass+0x4e0f0) and the scroll in units, as ItemFunc writes them. rows: in sight */
static uint32_t *menu_list(int *count, int *cols, int *rows, int *pitch) {
    const uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    if (!g || !ctrlui_active() || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4D968))) return NULL;
    uint32_t *at;
    if (cui_rd8(g + cui_off(CUI_GAME_4E0C8))) {
        if (cui_rd32(g + cui_off(CUI_GAME_4E0EC)) != 1) return NULL;
        at = (uint32_t *)cui_hptr(g + cui_off(CUI_GAME_4E0F0)); *cols = 1; *count = cui_rd32(m + cui_off(CUI_MENU_BE8));
    } else {
        const int st = cui_rd32(m + cui_off(CUI_MENU_40));
        if (!cui_rd8(m) || cui_rd32(m + cui_off(CUI_MENU_10)) != 3 || (st != 0 && st != 1)) return NULL;  /* (0 the list, 1 where to put an item) */
        at = (uint32_t *)cui_hptr(m + cui_off(CUI_MENU_28)); *cols = 2; *count = cui_rd32(m + cui_off(CUI_MENU_2C8));
    }
    *pitch = cui_rd32(m + cui_off(CUI_MENU_BF4));
    *rows = *pitch > 0 ? cui_rd32(m + cui_off(CUI_MENU_BF8)) / *pitch : 0;
    return *rows > 0 && *count > 0 ? at : NULL;
}
static int menu_list_pages(void) { int n, c, r, p; return menu_list(&n, &c, &r, &p) && n > r * c; }
/* a shop's two lists (owner 12-29). A new row there brings its member figures and numbers with it (ShopFuncItemBuySelect / SealSelect), so the game goes to it
 * itself, sound included: as if the row had been tapped, at the end of MoveWidget in the same step */
static struct { int to, scroll, end; } g_shop_page = {.to = -1};
static int shop_list(int *count, int *cols, int *rows, int *pitch) {  /* 1 = the hand is in one of them */
    const uint64_t g = game_ptr(), m = g + cui_off(CUI_GAME_MENU);
    const int l = padui_shop_list();
    float r[4];
    if (!l || cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8)) || !zone_by_id(m, 0x2710, r)) return 0;  /* (no tab zones: the Details window) */
    *cols = l == 2 ? 2 : 1;
    *count = l == 2 ? (int)cui_rd32(g + cui_off(CUI_GAME_17654)) : (int)cui_rd32(m + cui_off(CUI_MENU_BE8));
    *pitch = (int)cui_rd32(m + cui_off(CUI_MENU_BF4));
    *rows = *pitch > 0 ? (int)cui_rd32(m + cui_off(CUI_MENU_BF8)) / *pitch : 0;
    return 1;
}
static int shop_list_pages(void) { int n, c, r, p; return shop_list(&n, &c, &r, &p) && r > 0 && n > r * c; }
void padui_shop_page(void) {  /* MoveWidget's end (ctrlui_hooks.c 0x3fadfc) */
    const uint64_t m = game_ptr() + cui_off(CUI_GAME_MENU);
    const int to = g_shop_page.to;
    g_shop_page.to = -1;
    if (to < 0 || g_tick > g_shop_page.end || !padui_shop_list() || (int)cui_rd32(m + cui_off(CUI_MENU_BA8)) > 0) return;  /* (a real tap goes first) */
    cui_wr32(m + cui_off(CUI_MENU_BE4), (uint32_t)g_shop_page.scroll);
    cui_wr32(m + cui_off(CUI_MENU_BA8), (uint32_t)(20000 + to));
}
static void list_page(int *p) {
    const int dir = p[PB_L] ? -1 : p[PB_R] ? 1 : 0;
    int count, cols, rows, pitch, top = 0;
    if (dir && shop_list(&count, &cols, &rows, &pitch)) {
        const uint64_t m = game_ptr() + cui_off(CUI_GAME_MENU);
        const int row = (int)cui_rd32(m + cui_off(CUI_MENU_24));
        const int to = count > rows * cols && g_shop_page.to < 0 ? page_to(row, count, cols, rows, ((int)cui_rd32(m + cui_off(CUI_MENU_BE4)) + pitch / 2) / pitch, dir, &top) : -1;
        p[PB_L] = p[PB_R] = 0;
        if (to < 0) return;
        rt_log("padui: shop page %s: %d -> %d of %d, first row %d, frame %d\n", dir < 0 ? "up" : "down", row, to, count, top, g_hook_frame);
        g_shop_page.to = to; g_shop_page.scroll = top * pitch; g_shop_page.end = g_tick + 3;
        return;
    }
    uint32_t *at = dir ? menu_list(&count, &cols, &rows, &pitch) : NULL;
    if (!at) return;
    p[PB_L] = p[PB_R] = 0;
    uint32_t *scroll = (uint32_t *)cui_hptr(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_BE4));
    const int to = page_to((int)*at, count, cols, rows, ((int)*scroll + pitch / 2) / pitch, dir, &top);
    if (to < 0) return;
    rt_log("padui: list page %s: %d -> %d of %d, first row %d, frame %d\n", dir < 0 ? "up" : "down", (int)*at, to, count, top, g_hook_frame);
    *at = (uint32_t)to;
    *scroll = (uint32_t)(top * pitch);
    cursor_se();
}
static void battle_page(int dir) {
    const int fi = focus_index();
    if (!dir || fi < 0 || g_t[fi].kind != T_CELL || !ctrlui_active() || padui_scene() != 4 ||
        (strncmp(g_fb_names, "BattleMenuItem", 14) && strncmp(g_fb_names, "BattleMenuSkill", 15) && strncmp(g_fb_names, "StartBattleMenuSkill", 20))) return;
    const uint64_t list = g_t[fi].item;
    const int count = cui_rd32(list + cui_off(CUI_ITEM_C0)), head = cui_rd8(list + cui_off(CUI_ITEM_B8)) == 1;
    int cols = cui_rd32(list + cui_off(CUI_ITEM_A8)), lo = count, hi = -1, top = 0;
    if (cols < 1) cols = 1;
    for (int k = 0; k < g_nt; k++) if (g_t[k].kind == T_CELL && g_t[k].item == list && g_t[k].vis) { if (g_t[k].cell < lo) lo = g_t[k].cell; if (g_t[k].cell > hi) hi = g_t[k].cell; }
    if (hi < 0) return;
    const int at = g_t[fi].cell, rows = hi / cols - lo / cols + 1;
    int to = page_to(at, count, cols, rows, lo / cols, dir, &top);
    if (to < 0) return;
    if (head && to > 0 && to < cols) to = 0;  /* (a header row is entry 0 alone) */
    const int edge = dir < 0 ? top * cols : (top + rows) * cols - 1;
    for (int k = 0; k < g_nt; k++)
        if (g_t[k].kind == T_CELL && g_t[k].item == list && g_t[k].cell == to) {
            rt_log("padui: battle list page %s: %d -> %d of %d, %d rows in sight, frame %d\n", dir < 0 ? "up" : "down", at, to, count, rows, g_hook_frame);
            focus_to(k);
            scroll_to(list, edge < count ? edge : count - 1);  /* a whole screen on, the hand in it (the game keeps only the last wish of a tick, so after the hand's own) */
            return;
        }
}
static int save_yn_up(void) {  /* the save scene's Yes / No is up: mode 10 in any look, the delete page's in the controller look */
    uint64_t g = game_ptr();
    if (!g || !cui_rd8(g + cui_off(CUI_GAME_4E0C8))) return 0;
    /* issue #13 (v0.5.2): after Yes, SaveSceneExec opens "Load complete." / "Save complete." (StartDialog) and asks for mode 0x1e (0x14
     * on an error dialog); UpdateSaveSceneMode rebuilds the widget table for those modes with Yes / No (0x142 / 0x143) again, drawn
     * until the scene fades out. Mode 10 only: the touch pills flashed back at their own place in the controller look. Same row there */
    int mode = (int)cui_rd32(g + cui_off(CUI_GAME_4E0EC));
    if (mode == 2 || mode == 3) return ctrlui_active();  /* the delete page, and under its second question */
    return mode == 10 || mode == 0x14 || mode == 0x1e;
}
int padui_save_yn(int id) {
    return ctrlui_active() && (id == 0x142 || id == 0x143) && save_yn_up();  /* also under the "Save complete" dialog */
}
/* owner 12-08 night (gap step): the config page's option values (type-6 JobsMenuButtons, frameless since W5) still sat on the old pill pitch.
 * In controller mode each row is re-laid from the labels' real widths (the game's string width, text at button +0x78): rect = label + 6 each
 * side, 56 units from one label's end to the next label's start (room for the hand), the group centred where the row's old span was. Rects drive both the draw
 * and the hit test. Pristine x / w are kept per item and written back when controller mode is off (touch look = the game's pills). */
void padui_config_row(void *ctx, uint64_t item) {
    uint64_t g = game_ptr();
    if (!g || cui_rd32(item + cui_off(CUI_ITEM_A4)) != 6 || !g_draw_widget) return;
    int on = ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 8 && !cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && !cui_rd8(g + cui_off(CUI_GAME_4E0C8));
    uint32_t id0 = cui_rd32(item + cui_off(CUI_ITEM_8));
    if (id0 >= 0x18d && id0 <= 0x18f) return;
    uint64_t row[8]; int n = 0;
    float y0 = cui_rdf(item + cui_off(CUI_ITEM_2C));
    for (uint64_t node = cui_rd_ptr(g_draw_widget + cui_off(CUI_WIDGET_20)); node && n < 8; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
        if (!it || cui_rd32(it + cui_off(CUI_ITEM_A4)) != 6 || fabsf(cui_rdf(it + cui_off(CUI_ITEM_2C)) - y0) > 0.5f) continue;
        uint32_t id = cui_rd32(it + cui_off(CUI_ITEM_8));
        if (id >= 0x18d && id <= 0x18f) continue;
        row[n++] = it;
    }
    if (n < 2) return;
    {   /* Fable E1 (owner 12-21, v0.7.6): the table wrapped in the middle of a row (each page build gives the items new addresses), and the
         * row's other items were then looked up as -1 (a read and a write before the array). Room for the whole row, or a fresh table */
        int unknown = 0;
        for (int i = 0; i < n; i++) unknown += cfgv_find(row[i]) < 0;
        if (g_ncfgv + unknown > NCFGV) { g_ncfgv = 0; rt_log("[padui] Config rows: the label table is full, starting it fresh\n"); }
    }
    for (int i = 0; i < n; i++) {  /* first sight, or the page was rebuilt (rect neither pristine nor ours): record the pristine rect */
        int k = cfgv_find(row[i]);
        float x = cui_rdf(row[i] + cui_off(CUI_ITEM_28)), w = cui_rdf(row[i] + cui_off(CUI_ITEM_30));
        if (k >= 0 && ((x == g_cfgv[k].x && w == g_cfgv[k].w) || (x == g_cfgv[k].ax && w == g_cfgv[k].aw))) continue;
        if (k < 0) { if (g_ncfgv >= NCFGV) return; k = g_ncfgv++; }
        g_cfgv[k].it = row[i]; g_cfgv[k].x = x; g_cfgv[k].w = w; g_cfgv[k].ax = g_cfgv[k].aw = -1.f;
    }
    if (!on) {
        for (int i = 0; i < n; i++) { int k = cfgv_find(row[i]); if (k >= 0) { cui_wrf(row[i] + cui_off(CUI_ITEM_28), g_cfgv[k].x); cui_wrf(row[i] + cui_off(CUI_ITEM_30), g_cfgv[k].w); } }
        return;
    }
    float tw[8], total = 0.f, lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < n; i++) {
        int k = cfgv_find(row[i]);
        if (k < 0) return;  /* (not recorded: keep the game's rects) */
        lo = fminf(lo, g_cfgv[k].x); hi = fmaxf(hi, g_cfgv[k].x + g_cfgv[k].w);
        int w = cui_str_width(ctx, cui_rd_ptr(row[i] + cui_off(CUI_ITEM_78)));
        if (w <= 0) return;  /* unknown width: keep the game's rects */
        tw[i] = (float)w * LABEL_K;
        total += tw[i] + 2.f * CFG_PAD;
    }
    total += (float)(n - 1) * (CFG_GAP - 2.f * CFG_PAD);
    for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++)  /* left to right by the pristine x */
        if (g_cfgv[cfgv_find(row[b])].x < g_cfgv[cfgv_find(row[a])].x) { uint64_t t = row[a]; row[a] = row[b]; row[b] = t; float f = tw[a]; tw[a] = tw[b]; tw[b] = f; }
    /* owner playtest 46 (12-15): the speed rows (Battle speed / Battle messages, 1..6) have the game's own end words beside them, type-8
     * text items on the row ("Fast" right-aligned in its box, its text ending 4 before the box's right; "Slow" left-aligned at its box's
     * left). The 56 pitch ran the 6 into "Slow": there the labels share the room between the two words in n + 1 equal gaps (en ~42, so
     * the hand, 27.7 before its label, stays ~14 clear of the word or number before it) */
    float wl = -1e9f, wr = 1e9f;
    for (uint64_t node = cui_rd_ptr(g_draw_widget + cui_off(CUI_WIDGET_20)); node; node = cui_rd_ptr(node)) {
        uint64_t it = cui_rd_ptr(node + cui_off(CUI_NODE_ITEM));
        float iy = it ? cui_rdf(it + cui_off(CUI_ITEM_2C)) : 0.f;
        if (!it || cui_rd32(it + cui_off(CUI_ITEM_A4)) != 8 || iy < y0 - 0.5f || iy > y0 + 24.f) continue;
        float ix = cui_rdf(it + cui_off(CUI_ITEM_28)), iw = cui_rdf(it + cui_off(CUI_ITEM_30));
        if (ix + iw <= lo + 1.f) wl = fmaxf(wl, ix + iw - CFG_WORD_IN);  /* "Fast" */
        else if (ix >= hi - 1.f) wr = fminf(wr, ix);                     /* "Slow" */
    }
    if (wl > -1e8f && wr < 1e8f) {
        float sum = 0.f;
        for (int i = 0; i < n; i++) sum += tw[i];
        float gap = (wr - wl - sum) / (float)(n + 1);
        if (gap >= CFG_HAND_MIN) {
            float t = wl;
            for (int i = 0; i < n; i++) {
                int k = cfgv_find(row[i]);
                t += gap;
                float rx = roundf(t - CFG_PAD), w = tw[i] + 2.f * CFG_PAD;
                cui_wrf(row[i] + cui_off(CUI_ITEM_28), rx); cui_wrf(row[i] + cui_off(CUI_ITEM_30), w);
                if (k >= 0) { g_cfgv[k].ax = rx; g_cfgv[k].aw = w; }
                t += tw[i];
            }
            return;
        }
    }
    /* centre: the block [visible hand slot 29][labels] on the value column; measured at 16:9 the column (divider .. window edge) is centred
     * ~5.9 units left of the game's own pill span, so the labels' centre = span centre - 5.9 + 29 / 2 */
    float x = roundf((lo + hi) * 0.5f + 8.6f - total * 0.5f);
    for (int i = 0; i < n; i++) {
        int k = cfgv_find(row[i]);
        float w = tw[i] + 2.f * CFG_PAD;
        cui_wrf(row[i] + cui_off(CUI_ITEM_28), x); cui_wrf(row[i] + cui_off(CUI_ITEM_30), w);
        if (k >= 0) { g_cfgv[k].ax = x; g_cfgv[k].aw = w; }
        x += w + CFG_GAP - 2.f * CFG_PAD;
    }
}
/* 0.9.2 (owner 12-25): the title's menu lines are centred by their drawn width, as the popup's Yes / No (finding 18). JobsMenuButton::Draw
 * places a centred label at half the button's width less half the game's own measure, which is wider than the drawn letters (more with every
 * letter and space), so the lines stood 1 to 4 units left of the middle: "Dimensional Rifts" most. Both looks. */
static uint64_t g_btn_item;
static int g_btn_title, g_btn_type;
void padui_button_draw(uint64_t item) {  /* (the controller look draws its frameless buttons a second time from inside, with the type field 0 for that draw) */
    const int type = cui_rd32(item + cui_off(CUI_ITEM_A4));
    uint64_t w;
    if (item == g_btn_item && !type) return;
    g_btn_item = item; g_btn_type = type;
    g_btn_title = type == 4 && title_menu_shown(&w) && widget_has(w, item);
}
void padui_label_log(const char *text, int game_x) {  /* TEST FFD_LABEL_LOG: every centred JobsMenuButton label: where the game puts its left end */
    if (!g_btn_item) return;
    uint64_t g = game_ptr();
    rt_log("label: \"%s\" type %d id %#x width %.0f game x %d (scene %d, menu %d page %d, battle %d, title row %d)\n", text, g_btn_type, (unsigned)cui_rd32(g_btn_item + cui_off(CUI_ITEM_8)),
           cui_rdf(g_btn_item + cui_off(CUI_ITEM_30)), game_x, g ? (int)cui_rd32(g + cui_off(CUI_GAME_175F8)) : -1, g ? cui_rd8(g + cui_off(CUI_GAME_MENU)) : -1,
           g ? (int)cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) : -1, g ? cui_rd8(g + cui_off(CUI_GAME_4DEF0)) : -1, g_btn_title);
}
int padui_title_lab_x(void) {  /* the centre (button-local) of the title row being drawn, -1 = not one */
    if (!g_btn_item || !g_btn_title) return -1;
    if (test_getenv("FFD_LABEL_LOG")) {  /* TEST (tools/smoke/title-centre.sh): the row's box in window pixels */
        const float x = cui_rdf(g_btn_item + cui_off(CUI_ITEM_28)), y = cui_rdf(g_btn_item + cui_off(CUI_ITEM_2C));
        float l, t, r, b;
        to_window(x, y, &l, &t);
        to_window(x + cui_rdf(g_btn_item + cui_off(CUI_ITEM_30)), y + cui_rdf(g_btn_item + cui_off(CUI_ITEM_34)), &r, &b);
        rt_log("title row: id %d box %.2f %.2f %.2f %.2f\n", (int)cui_rd32(g_btn_item + cui_off(CUI_ITEM_8)), l, t, r, b);
    }
    return (int)lroundf(cui_rdf(g_btn_item + cui_off(CUI_ITEM_30)) * 0.5f);
}
int padui_frameless_button(uint64_t item) {
    uint64_t g = game_ptr(), w;
    if (!g || !ctrlui_active()) return 0;
    int type = cui_rd32(item + cui_off(CUI_ITEM_A4));
    if (type == 3 && cui_rd8(g + cui_off(CUI_GAME_4DEF0)) && widget_has(cui_rd_ptr(g + cui_off(CUI_GAME_4DEE8)), item)) return 1;
    if (type == 4 && title_menu_shown(&w) && widget_has(w, item)) return 1;
    if (type == 5 && cui_rd8(g + cui_off(CUI_GAME_MENU)) && g_draw_widget && g_draw_widget == cui_rd_ptr(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C10))) return 1;
    /* walk W9: the field target pick (Magic / Item use, widget MenuClass+0xc18): the "All" pane (type 7, id 1) frameless; the member rows'
     * unlit frames go in ctrlui_hooks.c 0x3ae8b4 (the lit ones mark the target / All) */
    /* walk W5: the config page's option values (type-6 JobsMenuButtons: BGM Mode, minimap, battle mode, cursor, speeds 1..6) without the button
     * frames; the page tabs 0x18d..0x18f are skipped elsewhere */
    if (type == 6 && cui_rd8(g + cui_off(CUI_GAME_MENU)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 8 && !(cui_rd32(item + cui_off(CUI_ITEM_8)) >= 0x18d && cui_rd32(item + cui_off(CUI_ITEM_8)) <= 0x18f)) return 1;
    if (type == 7 && cui_rd8(g + cui_off(CUI_GAME_MENU)) && g_draw_widget && g_draw_widget == cui_rd_ptr(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C18))) return 1;
    /* B69 (owner 12-14): the world-map viewer's Town / Dungeon tabs (type-5 ids 1 / 2) as plain text in the tab window */
    if (type == 5 && worldmap_live() && (cui_rd32(item + cui_off(CUI_ITEM_8)) == 1 || cui_rd32(item + cui_off(CUI_ITEM_8)) == 2)) return 1;
    return 0;
}

/* step 6h: the config page tabs 1 2 3 (MenuWidget ids 0x18d..0x18f, mode 8) sit under the prompt bar; the header shows the page, so their draw is skipped (hit rects stay) */
int padui_config_page(void) {  /* B69: the config page is up (menu mode 8), controller look */
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 8;
}
int padui_config_tab(uint64_t item) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 8) return 0;
    uint32_t id = cui_rd32(item + cui_off(CUI_ITEM_8));
    return id >= 0x18d && id <= 0x18f;
}
int padui_worldmap_back(uint64_t item) {
    uint64_t g = game_ptr();
    return g && ctrlui_active() && cui_rd8(g + cui_off(CUI_GAME_MENU)) && cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) == 0x10 && cui_rd32(item + cui_off(CUI_ITEM_8)) == 1 && cui_rdf(item + cui_off(CUI_ITEM_30)) == 128.0f &&
           cui_rdf(item + cui_off(CUI_ITEM_34)) == 40.0f;
}
int padui_pill_hidden(int id) {
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active()) return 0;
    uint64_t scr;
    if (cui_rd8(g + cui_off(CUI_GAME_4E0C8))) scr = PM_SAVE;
    else if (cui_rd8(g + cui_off(CUI_GAME_MENU))) scr = (cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) < 32 ? 1ull << cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) : 0) | (main_menu_grid() ? PM_GRID : 0);
    else return 0;
    /* step 6j: formation (mode 7) Back pill: art hidden only, draw-only (not in k_pills: B there keeps the game's meaning); its touch zone stays live */
    if (id == 0x186 && (scr & (1ull << 7))) return 1;
    if ((id == 0x142 || id == 0x143) && (scr & PM_SAVE)) {  /* issue #13 (v0.5.2): after the confirm (modes 0x1e / 0x14: "Load complete." /
        * "Save complete." / an error, then the fade) Yes / No are no choice any more; the table is rebuilt with them at the game's own
        * rects, which drew the touch pills (and, for one frame, the labels stacked at the pills' place): nothing there in the controller look */
        int sm = (int)cui_rd32(g + cui_off(CUI_GAME_4E0EC));
        if (sm == 0x14 || sm == 0x1e) return 1;
    }
    if (id == 0x187 && (scr & 1)) return 1;  /* walk W1: the Change pill also in the member pick (X does it: MenuSelectFunc reads 0x200000; bar "X Change") */
    for (size_t i = 0; i < sizeof k_pills / sizeof k_pills[0]; i++) {
        if (k_pills[i].id != id) continue;
        uint64_t m = k_pills[i].modes;
        if (!(m & scr & (PM_SAVE | 0xffffffffull))) return 0;
        return !(m & PM_GRID) || (scr & PM_GRID);
    }
    return 0;
}

/* owner 12-14 ("yes to the classic item page buttons"): on the Item page in the controller look A uses, X discards the item under the hand and
 * there are no LB / RB modes. The game only discards in its Discard mode, so X runs: tap the Discard zone (0x95), then the game's own OK on
 * the focused item (its confirm dialog follows as usual), then, once the dialog is gone, tap Use (0x93) to go back. Given up after ~1 s at
 * any step (the mode is put back to Use). X was KB_SOFT1 there, which the Item page does not read. */
static int g_xd, g_xd_t, g_xd_dialog;
static void item_discard_step(int *p) {
    uint64_t g = game_ptr();
    if (!g) { g_xd = 0; return; }
    uint64_t menu = g + cui_off(CUI_GAME_MENU);
    int mode = padui_item_mode();
    switch (g_xd) {
    case 0:
        if (p[PB_X] && mode == 0 && g_tap_up_tick < 0) {
            p[PB_X] = 0;
            tap_zone_id(menu, 0x95, "X (discard 1/3: Discard mode)");
            g_xd = 1; g_xd_t = g_tick; g_xd_dialog = 0;
        }
        return;
    case 1:  /* Discard mode on: the game's OK on the focused item */
        if (mode == 2 && g_tap_up_tick < 0) { write_bits(KB_OK, 0); rt_log("padui: X (discard 2/3: OK on the item), frame %d\n", g_hook_frame); g_xd = 2; g_xd_t = g_tick; }
        else if (g_tick - g_xd_t > 60) g_xd = 3;
        return;
    case 2:  /* the confirm dialog (padui_item_mode -1 while it is up), then back */
        if (mode < 0) g_xd_dialog = 1;
        if ((g_xd_dialog && mode == 2) || (!g_xd_dialog && g_tick - g_xd_t > 60)) g_xd = 3;
        return;
    case 3:
        if (mode != 2) { if (mode == 0 || mode == 1) g_xd = 0; return; }
        if (g_tap_up_tick < 0) { tap_zone_id(menu, 0x93, "X (discard 3/3: back to Use)"); g_xd = 0; }
        return;
    }
}

/* step 4b: Item page mode for the host tag: MenuClass+0x2bc (0 Use, 1 Organize, 2 Discard) while the Item page with its mode zones is up
 * in controller mode, else -1 */
int padui_item_mode(void) {
    uint64_t g = game_ptr();
    float r[4];
    if (!g || !ctrlui_active() || padui_modal || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 3) return -1;
    if (cui_rd8(g + cui_off(CUI_GAME_4DEF0)) || cui_rd8(g + cui_off(CUI_GAME_4D968)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8)) ) return -1;
    int mode = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_2BC));
    return zone_by_id(g + cui_off(CUI_GAME_MENU), 0x93, r) ? mode : 1;  /* Organize (state 3 after its tap) removes the Use / Discard zones: the tag stays, no plate */
}

/* walk W6: no game string says "page"; the word in the game's language (font_language: 0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko; as textbox.c) */
static const char *page_word(void) {
    switch (font_language) {
    case 0: return "\u30da\u30fc\u30b8";
    case 6: return "\u7ffb\u9875";
    case 7: return "\u7ffb\u9801";
    case 8: return "\ud398\uc774\uc9c0";
    default: return "Page";
    }
}

/* v0.1.5 (ORCH 12-14): the word on the Help list's host "Controls" pill (icon-only read as a leftover; no game string), languages as
 * page_word(), Spanish from the language pack (English engine) */
const char *padui_controls_word(void) {
    switch (font_language) {
    case 0: return "\u64cd\u4f5c\u65b9\u6cd5";
    case 2: return "Commandes";
    case 6: case 7: return "\u64cd\u4f5c";
    case 8: return "\uc870\uc791";
    default: return langpack_active() ? "Controles" : "Controls";
    }
}

/* walk W19: world-map viewer zoom in / zoom out / scroll (no game strings), languages as page_word() */
static const char *wm_word(int k) {
    static const char *w[][4] = {  /* [3] = the Y/X pair's word (B69) */
        {"\u62e1\u5927", "\u7e2e\u5c0f", "\u79fb\u52d5", "\u62e1\u5927/\u7e2e\u5c0f"},          /* 0 ja */
        {"Zoom in", "Zoom out", "Scroll", "Zoom"},                                  /* 1 en */
        {"Zoom avant", "Zoom arri\u00e8re", "D\u00e9placer", "Zoom"},             /* 2 fr */
        {"\u653e\u5927", "\u7f29\u5c0f", "\u79fb\u52a8", "\u7f29\u653e"},          /* 6 zh-Hans */
        {"\u653e\u5927", "\u7e2e\u5c0f", "\u79fb\u52d5", "\u7e2e\u653e"},          /* 7 zh-Hant */
        {"\ud655\ub300", "\ucd95\uc18c", "\uc774\ub3d9", "\ud655\ub300/\ucd95\uc18c"},          /* 8 ko */
    };
    int l = font_language == 0 ? 0 : font_language == 2 ? 2 : font_language == 6 ? 3 : font_language == 7 ? 4 : font_language == 8 ? 5 : 1;
    static const char *const es[4] = {"Ampliar", "Reducir", "Mover", "Zoom"};
    return l == 1 && langpack_active() ? es[k] : w[l][k];
}

/* walk W7: the header's portrait tabs and edge arrows are hidden in controller mode; LB / RB (KeyRepeat 0x82 / 0x208, B42 Q-w6) switch members:
 * "LB RB Character" */
const char *padui_char_word(void) {
    /* owner 12-14 (finding 13): the LB / RB pair's word "Character"; the game has no word for character / member (only Party 344 / 452),
     * so host words, in the game's languages as wm_word (also the Help Controls page's LB RB row) */
    static const char *w[] = {"\u30ad\u30e3\u30e9\u30af\u30bf\u30fc", "Character", "Personnage", "\u89d2\u8272", "\u89d2\u8272", "\uce90\ub9ad\ud130"};
    int l = font_language == 0 ? 0 : font_language == 2 ? 2 : font_language == 6 ? 3 : font_language == 7 ? 4 : font_language == 8 ? 5 : 1;
    return l == 1 && langpack_active() ? "Personaje" : w[l];
}
/* the battle target line's words (promptbar.c): 0 all, 1 one target, 2 to the enemies, 3 to the allies. The game's own words (454, 455, 468, 467);
 * its two sides are singular ("Enemy", "Ally"), so where a plural looks different the word is ours */
const char *padui_target_word(int k) {
    static const char *const side[3][2] = {{"Enemies", "Allies"}, {"Ennemis", "Alli\u00e9s"}, {"Enemigos", "Aliados"}};
    static const int id[4] = {454, 455, 468, 467};
    const int l = font_language == 2 ? 1 : font_language != 1 ? -1 : langpack_active() ? 2 : 0;
    if (k >= 2 && l >= 0) return side[l][k - 2];
    const char *w = padui_sysmsg(id[k]);
    return w ? w : k >= 2 ? side[0][k - 2] : k ? "Single" : "All";
}
static void member_lr(padui_prompt_t *out, int *n) {  /* one pair "LB RB Character" (no lone LB) */
    uint64_t g = game_ptr();
    if (!g || !ctrlui_active()) return;
    /* not where the game does not answer them (12-26, tried in both versions): the job preview, the Ability and the Equipment list (21, 11: its sort order was just
     * changed), a spell's target */
    const uint64_t m = g + cui_off(CUI_GAME_MENU);
    const int mode = (int)cui_rd32(m + cui_off(CUI_MENU_10)), st = (int)cui_rd32(m + cui_off(CUI_MENU_40));
    float r[4];
    if ((mode == 1 && zone_by_id(m, 0x189, r)) || (mode == 2 && (st == 1 || st == 21)) || (mode == 5 && (st == 2 || st == 11)) || (mode == 4 && st == 2)) return;
    out[(*n)++] = (padui_prompt_t){PB_L, 0, PP_PLUS_R, padui_char_word()};
}

/* B69 (v0.1.5): lists whose JobsMenuListControl row frames go in the controller look besides battle / YES_NO (ctrlui_hooks.c 0x3f4c08): the
 * chapter prompt between scenarios (MoveConnectCertify). (The world-map viewer is being redone as style-A windows: owner 12-14.) */
int padui_rowless_list(void) {
    return ctrlui_active() && (worldmap_live() || strstr(g_fb_names, "MoveConnectCertify") != NULL);
}

/* the LB / RB glyph boxes (window px: x, y centre, height) for the host overlay; 0 = not up */
int padui_worldmap_tab_dim(uint64_t item) {  /* B69: the tab that is not the current list (MenuClass+0xc48: 0 Town, 1 Dungeon) */
    if (!worldmap_live()) return 0;  /* (no type test: the frameless draw runs with the type set to 0) */
    uint32_t id = cui_rd32(item + cui_off(CUI_ITEM_8));
    if ((id != 1 && id != 2) || cui_rdf(item + cui_off(CUI_ITEM_2C)) > 10.0f) return 0;
    return (int)id != cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C48)) + 1;
}
float ctrlui_eq_right(int h);  /* issue #24: the right end of its item name */
int padui_equip_glyphs(float r[2][3], int *cur) {
    float x0, y0, x1, y1;
    int L, W;
    if (ctrlui_active() && worldmap_live() && ctrlui_wm_rect(&L, &W)) {  /* B69: the world-map viewer's tab window: LB / RB at its ends */
        *cur = cui_rd32(game_ptr() + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_C48)) == 1;
        to_window((float)(L + 34), 22.0f, &r[0][0], &r[0][1]);
        to_window((float)(L + W - 34), 22.0f, &r[1][0], &r[1][1]);
        to_window(0.0f, 0.0f, &x0, &y0); to_window(0.0f, 14.0f, &x1, &y1);
        r[0][2] = r[1][2] = y1 - y0;
        return 1;
    }
    return 0;
}

int padui_list_row(uint64_t list) {  /* the row of this list the hand is on, -1 = none. The targets are a tick old: after "Remove" the game's list is
                                      * already shorter, and its row array ends before the hand's old row (crash 12-24) */
    const int fi = focus_index();
    return fi >= 0 && g_t[fi].kind == T_CELL && g_t[fi].item == list && g_t[fi].cell < (int)cui_rd32(list + cui_off(CUI_ITEM_C0)) ? g_t[fi].cell : -1;
}

int padui_equip_use(float r[4]) {  /* issue #24: "A Use" / "A Equip" / "A" behind what A has marked: x, y (middle), height, the right end it may reach (window pixels); the word's
                                    * message, -1 = none (Remove names itself); 0 = nothing marked */
    int cur;
    float x0, y0, x1, y1;
    if (!ctrlui_active() || !g_eq_armed || !equip_change(&cur) || g_eq_mark != equip_whose(cur)) return 0;
    const int fi = focus_index();
    const int cell = g_eq_armed >= 3 && fi >= 0 && g_t[fi].kind == T_CELL && g_t[fi].cell == g_eq_armed - 3 ? equip_cell(&g_t[fi], cur) : 0;
    if (!cell && (!equip_focus(&cur) || g_eq_armed != 1 + cur)) return 0;
    if (cell) {  /* behind the name, before the count */
        const target_t *t = &g_t[fi];
        to_window(t->x + (cell == 2 ? 34.0f : 59.0f) + ctrlui_eq_row_w(cell == 2) + 12.0f, t->y + t->h * 0.5f, &r[0], &r[1]);
        to_window(t->x + t->w - 48.0f, 0.0f, &r[3], &y0);
    } else {
        to_window(ctrlui_eq_right(cur) + 14.0f, ctrlui_eq_mid_y(), &r[0], &r[1]);
        to_window((float)(ctrlui_eq_left() + ctrlui_eq_width() - 4), 0.0f, &r[3], &y0);
    }
    to_window(0.0f, 0.0f, &x0, &y0); to_window(0.0f, 14.0f, &x1, &y1);
    r[2] = y1 - y0;
    return cell == 1 ? 453 : cell == 2 ? -1 : 121;
}

int padui_prompts(padui_prompt_t *out, int max) {
    uint64_t g = game_ptr();
    int n = 0;
    if (!g || padui_modal || max < 6) return 0;
#define ADD(b, id) (out[n++] = (padui_prompt_t){(b), (id)})
    int scene = cui_rd32(g + cui_off(CUI_GAME_175F8));
    int menu = cui_rd8(g + cui_off(CUI_GAME_MENU)), mode = cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)), dialog = cui_rd8(g + cui_off(CUI_GAME_4DEF0));
    int purchase = cui_rd8(g + cui_off(CUI_GAME_4D968)), save = cui_rd8(g + cui_off(CUI_GAME_4E0C8));
    uint64_t m = g + cui_off(CUI_GAME_MENU);
    float r[4];
    if (dialog && !purchase && g_ctx_kind == CX_FALLBACK && !strncmp(g_fb_names, "DialogExec", 10)) {
        /* v0.1.5 (ORCH): the game's dialogs (Really discard?, suspend, ...) had no hint row: A Select, and B Back where there is a second
         * (No) button (B is No there: padui sends the game's Back) */
        int two = 0;
        for (int i = 0; i < g_nt; i++) if (g_t[i].kind == T_ITEM && g_t[i].id == 2 && g_t[i].vis) two = 1;
        ADD(PB_A, 441);
        if (two) ADD(PB_B, 440);
        return n;
    }
    if (dialog && !purchase && g_ctx_kind == CX_KEYPAD && one_button_box()) { ADD(PB_A, 441); ADD(PB_B, 440); return n; }
    if (dialog || purchase || g_ctx_kind == CX_FIELD) return 0;
    if (sel_list(NULL)) {  /* controller UI step 2d: field YES_NO / DIVERGE list; B = the last row (No / Leave, its own text) when allowed */
        ADD(PB_A, 441);
        if (sel_cancel_row() >= 0) out[n++] = (padui_prompt_t){PB_B, 0, 0, sel_last_text()};
        return n;
    }
    if (save) {  /* save / load list and its Yes / No */
        ADD(PB_A, 441); ADD(PB_B, 440);
        if (save_delete_live()) ADD(PB_X, 227);  /* step 2e: Delete (layout record 0x191 -> string 227) */
        if (menu_list_pages()) { ADD(PB_L, 0); out[n++] = (padui_prompt_t){PB_R, 0, 0, page_word()}; }
        return n;
    }
    if (menu) {
        switch (mode) {
        case 0:  /* main menu: X changes the member display while the entry list is up (MenuSelectFunc state 0) */
            ADD(PB_A, 441); ADD(PB_B, 440);
            if (!ctrlui_active() && (main_menu_grid() || cui_rd32(m + cui_off(CUI_MENU_40)) == 1)) ADD(PB_X, 448);  /* + walk W1: the member pick (+0x40 == 1); none in the controller look since v0.1.5 */
            break;
        case 1:  /* job: state 2 has Change jobs (A, string 106) and, for a member with several jobs, Change (left / right, 448) */
            if (jobinfo_page() != 2) ADD(PB_A, zone_by_id(m, 0x189, r) ? 106 : 441);
            ADD(PB_B, 440);
            if (jobinfo_page() == 1) ADD(PB_Y, 451);  /* Details */
            if (zone_by_id(m, 0x188, r)) ADD(PB_LEFT, 448);
            if (anyjob_page() > 0) out[n++] = (padui_prompt_t){PB_X, 0, 0, anyjob_word(3 - anyjob_page())};
            if (jobwork_page() >= 0) out[n++] = (padui_prompt_t){PB_START, 0, 0, anyjob_points_word()};
            member_lr(out, &n);
            break;
        case 6:  /* status: left / right flips the page (the game's pill: Change 448 or Ability 24). Owner 12-15 ("replace Change with Status"):
                  * the hint names the page it goes to, in the game's words: Abilities page (zone 0x188) -> Status 28, Status page (0x190) ->
                  * Abilities 152 (the pages' own titles; same ids in 1.1.3 and every language) */
            ADD(PB_A, 441); ADD(PB_B, 440);
            if (zone_by_id(m, 0x188, r)) ADD(PB_LEFT, 28);
            else if (zone_by_id(m, 0x190, r)) { int id; if (portraits_rows_on()) out[n++] = (padui_prompt_t){PB_LEFT, 0, 0, portraits_status_word(PT_SW_TITLE, &id)}; else ADD(PB_LEFT, 152); }  /* (controller look: that page has a name of its own) */
            member_lr(out, &n);
            break;
        case 4:  /* magic; walk W9: in the target pick of a spell that can target all (+0x40 == 2, +0x2c4), X / Left / Right toggle All (MagicFunc) */
            ADD(PB_A, 441); ADD(PB_B, 440);
            if (padui_magic_whom(m) && cui_rd32(m + cui_off(CUI_MENU_2C4))) {
                /* ORCH 12-14: as in battle, "X Single" while All is on (MenuClass+0x2b4 = 1 after the toggle), "X All" otherwise */
                if (cui_rd8(m + cui_off(CUI_MENU_2B4))) ADD(PB_ALL, 455);  /* "Single", the other side of "All" */
                else ADD(PB_ALL, 0x1c6);
            } else member_lr(out, &n);
            break;
        case 2: case 5:  /* ability, equipment: X = the list's sort order (zone 0x18a: +0x2d4 = (n + 1) % 3; needs the button present) */
            ADD(PB_A, 441); ADD(PB_B, 440);
            /* owner 12-14: "Sort". String 457 means sort in ja / fr / zh / ko (整列, Trier, 整理, 정렬) but reads "Row" in English, which is
             * the party row elsewhere (the Row page keeps 457): the English engine shows a host word (Spanish from the language pack) */
            if (zone_by_id(m, 0x18a, r)) {
                if (font_language == 1) out[n++] = (padui_prompt_t){PB_X, 0, 0, langpack_active() ? "Ordenar" : "Sort"};
                else ADD(PB_X, 457);
            }
            if (equip_button_live(0xa8)) ADD(PB_Y, 145);    /* step 2e: Optimize (record 0xa8 -> string 145) */
            if (equip_button_live(0xa9)) ADD(PB_START, 146);  /* Remove all (record 0xa9 -> 146) */
            member_lr(out, &n);
            break;
        case 3:  /* item: L / R / Start tap Use / Discard / Organize */
            ADD(PB_A, 441); ADD(PB_B, 440);
            /* L / R = Use / Discard are shown by the host tag at the top right (step 4b), not twice here */
            if (zone_by_id(m, 0x94, r)) ADD(PB_START, 122);
            if (menu_list_pages()) { ADD(PB_L, 0); out[n++] = (padui_prompt_t){PB_R, 0, 0, page_word()}; }
            break;
        case 13:  /* shop: L / R = a screen of the list (touch look: the Buy / Sell tabs), X = Details (keypad), Start = Equipment */
            ADD(PB_A, zone_by_id(m, 0x195, r) ? 112 : 441); ADD(PB_B, 440);  /* quantity / confirm page: A = Accept */
            if (padui_shop_choice()) {  /* the hand on Buy / Sell: the game's own two words */
                static char bs[96];
                snprintf(bs, sizeof bs, "%s/%s", padui_sysmsg(200) ? padui_sysmsg(200) : "Buy", padui_sysmsg(201) ? padui_sysmsg(201) : "Sell");
                out[n++] = (padui_prompt_t){PB_LEFT, 0, 0, bs};
            }
            if (zone_by_id(m, 0x193, r)) ADD(PB_LEFT, 0);  /* + / - are left / right (no game string for the pair: glyph alone) */
            if (!ctrlui_active()) {
                if (zone_by_id(m, 0x2710, r)) ADD(PB_L, 200);
                if (zone_by_id(m, 0x2711, r)) ADD(PB_R, 201);
            } else if (shop_list_pages()) { ADD(PB_L, 0); out[n++] = (padui_prompt_t){PB_R, 0, 0, page_word()}; }
            if (zone_by_id(m, 0x18b, r) && !padui_shop_choice()) ADD(PB_X, 451);
            if (zone_by_id(m, 0x18c, r)) ADD(PB_START, 27);
            break;
        case 0xb:  /* help list: A opens (a game page or the host Controls page), B leaves; a game page (+0x88c == 2): B only */
            if (cui_rd32(m + cui_off(CUI_MENU_88C)) < 2) ADD(PB_A, 441);
            else if (cui_rd32(cui_rd_ptr(g + cui_off(CUI_GAME_7BFD8)) + 4 * (uint64_t)cui_rd32(m + cui_off(CUI_MENU_890))) * cui_rd32(m + cui_off(CUI_MENU_BF4)) - cui_rd32(m + cui_off(CUI_MENU_BF4)) > cui_rd32(m + cui_off(CUI_MENU_BF8))) ADD(PB_UP, 0);  /* a long page: Up / Down scroll (no game string for it: glyph alone) */
            ADD(PB_B, 440);
            break;
        case 0x10:  /* world map viewer (step 6f; walk W19): B Back, LB RB = the other tab's name (490 Town / 491 Dungeon), Y zoom in,
                     * X zoom out, right stick scroll (no game string for those: host words). No A: the row selection follows the focus. */
            /* B69 (owner 12-14): "LB/RB Town/Dungeon", "Y/X Zoom", "B Back", stick Scroll: pairs, no lone LB */
            if (worldmap_live()) {
                static char td[96];
                snprintf(td, sizeof td, "%s/%s", padui_sysmsg(490) ? padui_sysmsg(490) : "Town", padui_sysmsg(491) ? padui_sysmsg(491) : "Dungeon");
                out[n++] = (padui_prompt_t){PB_L, 0, PP_PLUS_R, td};
            }
            out[n++] = (padui_prompt_t){PB_Y, 0, PP_PLUS_X, wm_word(3)};
            ADD(PB_B, 440);
            out[n++] = (padui_prompt_t){PB_STICK2, 0, 0, wm_word(2)};
            break;
        case 8:  /* config (step 6g): A Select, B Back, L / R page, Left / Right = sliders / values (walk W6: "Page" in the game's language, "Change") */
            ADD(PB_A, 441); ADD(PB_B, 440); ADD(PB_L, 0); out[n++] = (padui_prompt_t){PB_R, 0, 0, page_word()}; ADD(PB_LEFT, 448);
            break;
        case 7:  /* formation (step 6i): A picks / swaps (touch tap injected by the pad), B Back */
            ADD(PB_A, 441); ADD(PB_B, 440);
            break;
        default: break;  /* name entry pad keys: later steps */
        }
        return n;
    }
    if (scene == 1) {  /* title: press start (keypad) or the title menu */
        if (g_ctx_kind == CX_KEYPAD || !strncmp(g_fb_names, "TitleScene", 10)) ADD(PB_A, 0);
        return n;
    }
    if (scene == 4 && battle_ctl_scene() && battle_child(3)) {  /* controller UI step 2c: Auto / Pause / Escape + the lists' keys */
        int st = cui_rd32(battle_base() + cui_off(CUI_BATTLE_6DE8));
        if (st == 5) { ADD(PB_A, 0); ADD(PB_START, 0); return n; }  /* paused: A or Start closes the box (no game string) */
        if (st != 2) { if (st == 3) ADD(PB_A, 0); return n; }  /* result chain: A advances the waits (no game string); the battle keys do nothing there */
        int lists = g_ctx_kind == CX_FALLBACK && (!strncmp(g_fb_names, "Battle", 6) || !strncmp(g_fb_names, "SelectTargetExec", 16) ||
                                                  !strncmp(g_fb_names, "StartBattleMenuSkill", 20));
        if (lists) { ADD(PB_A, 441); ADD(PB_B, 440); ADD(PB_NEXT, 0); }
        out[n++] = (padui_prompt_t){PB_AUTO, 471, battle_auto_on() ? PP_ON : 0};  /* AUTO (B32: text ids 0x1d7 / 0x1d5 / 0x1d6 = Auto / Pause / Escape) */
        out[n++] = (padui_prompt_t){PB_START, 469, 0};
        out[n++] = (padui_prompt_t){PB_L, 470, PP_PLUS_R | (battle_esc_on() ? PP_ON : 0)};
        return n;
    }
    if (scene == 4 && g_ctx_kind == CX_FALLBACK && !strncmp(g_fb_names, "Battle", 6)) {  /* command / skill / item lists: the next ready member (no game string) */
        ADD(PB_A, 441); ADD(PB_B, 440); ADD(PB_NEXT, 0);
    } else if (scene == 4 && g_ctx_kind == CX_FALLBACK && (!strncmp(g_fb_names, "SelectTargetExec", 16) || !strncmp(g_fb_names, "StartBattleMenuSkill", 20))) {
        ADD(PB_A, 441); ADD(PB_B, 440); ADD(PB_NEXT, 0);
    }
    return n;
#undef ADD
}

/* the classic Item page (owner 12-14): A = Use, X = Discard (item_discard_step), no LB / RB modes: "A Use  X Discard  B Back  = Organize". The
 * host's prompt line and the on-screen row (menu_row_step) both take the entries through this */
int padui_prompt_item_rule(padui_prompt_t *p, int n, int max) {
    const int mode = padui_item_mode();
    if (padui_scene() == 4 || mode < 0 || mode == 1 || n >= max || !padui_sysmsg(121) || !padui_sysmsg(123)) return n;
    for (int i = 0; i < n; i++)
        if (p[i].button == PB_A) {
            p[i].sysmsg = 121; p[i].text = NULL;
            memmove(p + i + 2, p + i + 1, sizeof p[0] * (size_t)(n - i - 1));
            p[i + 1] = (padui_prompt_t){PB_X, 123, 0, NULL};
            return n + 1;
        }
    return n;
}

static void menu_row_step(void) {
    int v = 0;
    const uint64_t g = game_ptr();
    const int w = cui_surface_w(), h = cui_surface_h();
    if (g && w > 0 && h > 0 && !padui_modal && cui_rd32(g + cui_off(CUI_GAME_175F8)) != 4 && !padui_name_mode() &&
        (cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd8(g + cui_off(CUI_GAME_4E0C8)))) {  /* a menu or save page (padui_menu_page), in either look */
        const int all = ctrlui_menus_all_on();
        if (!ctrlui_active()) v = all ? 0 : PADUI_ROW_HIDE;
        else {
            float oy;
            const float s = ws_box(w, h, NULL, &oy), bottom = oy + (float)ws_menu_off_px(w, h) + 336.0f * s;
            if (bottom > 0.0f && bottom < (float)h) {
                int mask = 15;
                if (!all) {
                    static int quiet, held = 3;  /* ticks without a prompt line; the buttons of the last line */
                    padui_prompt_t p[16];
                    const int n = padui_prompt_item_rule(p, padui_prompts(p, 16), 16);
                    if (!(g_menu_row & 0x7fff)) { quiet = 0; held = 3; }  /* a page opens: A and B, they are always there (the two right places never change) */
                    if (n > 0) {
                        held = 3; quiet = 0;
                        for (int i = 0; i < n; i++) held |= (p[i].button == PB_X || (p[i].flags & PP_PLUS_X) ? 4 : 0) | (p[i].button == PB_Y || p[i].button == PB_ALL ? 8 : 0);
                        mask = held;
                    } else if (++quiet < 12) mask = held;  /* between two pages the line is away for a tick or two: X and Y must not flash. A page
                                                            * without a line (a question over the page) gets the four after that */
                }
                v = ((int)(bottom * 16383.0f / (float)h) + 1) | mask << 16;
            }
        }
    }
    if (v != g_menu_row) {
        rt_log("padui: buttons in menus: %s%s%s%s%s, frame %d\n", !v ? "as on the field" : v & PADUI_ROW_HIDE ? "A B X Y left out" : "a row under the page:",
               v & 4 << 16 ? " X" : "", v & 8 << 16 ? " Y" : "", v & 1 << 16 ? " A" : "", v & 2 << 16 ? " B" : "", g_hook_frame);
        g_menu_row = v;
    }
}

/* ---- focus frame: a thin light outline over the focused target (one overlay image; gl1 takes up to 256 per frame, NOTES "Controller UI step 1a") */
static uint8_t *g_img_buf;
static size_t g_img_cap;

/* walk W18 (controller mode): the shop quantity page (zone 0x193 = the +/- area) gets a small up / down stepper above and below the number
 * (DrawShopItemCount draws it right-aligned at x 0x200, or 0x1a0 on the sell page (+0x40 7 / 8), y 164); host overlay, window pixels */
static void qty_arrows(void) {
    uint64_t g = game_ptr();
    float r[4];
    if (!g || !ctrlui_active() || !cui_rd8(g + cui_off(CUI_GAME_MENU)) || cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) != 13 || !zone_by_id(g + cui_off(CUI_GAME_MENU), 0x193, r)) return;
    int st = (int)cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_40));
    float cx = (st == 7 || st == 8 ? 0x1a0 : 0x200) - 9.0f;
    for (int dir = -1; dir <= 1; dir += 2) {
        float x0, y0, x1, y1;
        to_window(cx - 6, 172 + dir * 17 - 4, &x0, &y0);
        to_window(cx + 6, 172 + dir * 17 + 4, &x1, &y1);
        int w = (int)(x1 - x0), h = (int)(y1 - y0);
        if (w < 4 || h < 3 || w > 512 || h > 512) return;
        static uint8_t buf[512 * 512 * 4];
        memset(buf, 0, (size_t)w * h * 4);
        for (int j = 0; j < h; j++) {
            float f = dir < 0 ? (float)(j + 1) / h : (float)(h - j) / h;  /* row width: up arrow widens downwards */
            int half = (int)(f * w / 2);
            for (int i = w / 2 - half; i < w / 2 + half; i++) { uint8_t *px = buf + ((size_t)j * w + i) * 4; px[0] = px[1] = px[2] = 255; px[3] = 230; }
        }
        gl1_overlay_rgba(buf, w, h, (int)x0, (int)y0);
    }
}

#define OUTLINE_WAIT 6  /* ticks after the last picture with a hand in which the outline stays away (controller look) */
void padui_draw(void) {
    qty_arrows();
    static int noframe = -1;  /* FFD_PADUI_NOFRAME=1: no focus frame (refdiff: the ref flavour has no rt_observe, so it never draws one) */
    if (noframe < 0) noframe = getenv("FFD_PADUI_NOFRAME") != NULL;
    int hand = g_hand_drawn;  /* controller UI step 3: the game's hand was drawn this frame (set by the hooks / cui_sync), no outline on top */
    g_hand_drawn = 0;
    static int hand_tick = -OUTLINE_WAIT;
    if (hand) hand_tick = g_tick;
    if (noframe || !g_show || padui_modal || hand) return;  /* the hand marks it (every look since #15) */  /* a host box is on top (its text would sit under the frame; gl1 itself can take many overlay images per frame) */
    target_t *t;
    if (g_ctx_kind == CX_KEYPAD && g_shadow_on) t = &g_shadow;
    else {
        if (g_ctx_kind != CX_FALLBACK) return;
        int fi = focus_index();
        if (fi < 0 || !g_t[fi].vis) return;
        t = &g_t[fi];
        if (ctrlui_active() && title_item_of(t, 1)) return;  /* walk W15: the title rows show the game's hand; no outline box around the row */
        if (ctrlui_active() && t->kind == T_ITEM && t->mode == 3 && t->owner) {  /* owner finding 17: the field Item / Magic target pick's member rows
                                                                                * (mode 3 / 4) show the game's hand; no outline (it also cut through the row above) */
            uint64_t g = game_ptr();
            int mm = g && cui_rd8(g + cui_off(CUI_GAME_MENU)) ? (int)cui_rd32(g + cui_off(CUI_GAME_MENU) + cui_off(CUI_MENU_10)) : -1;
            if (mm == 3 || mm == 4) return;
        }
    }
    if (ctrlui_active()) {  /* owner 12-25 (a white box for a moment around a battle choice): the targets are of the tick before, so a list that closes or
                             * changes leaves pictures with a focus and no hand. Right after a hand the outline waits; on a page without one it is the cursor, at once */
        const int wait = g_tick - hand_tick < OUTLINE_WAIT;
        if (g_log) rt_log("padui: no hand, outline %s, %s, frame %d\n", wait ? "held back" : "drawn", g_ctx_kind == CX_FALLBACK ? g_fb_names : "keypad", g_hook_frame);
        if (wait) return;
    }
    float x0, y0, x1, y1;
    to_window(t->x, t->y, &x0, &y0);
    to_window(t->x + t->w, t->y + t->h, &x1, &y1);
    const int b = 3;  /* 1 px dark edge + 2 px light line */
    int ix = (int)floorf(x0) - b, iy = (int)floorf(y0) - b;
    int w = (int)ceilf(x1) + b - ix, h = (int)ceilf(y1) + b - iy;
    if (w <= 2 * b || h <= 2 * b || w > 8192 || h > 8192) return;
    size_t need = (size_t)w * (size_t)h * 4;
    if (need > g_img_cap) { g_img_buf = realloc(g_img_buf, need); g_img_cap = need; }
    memset(g_img_buf, 0, need);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int e = i < j ? i : j;
            if (w - 1 - i < e) e = w - 1 - i;
            if (h - 1 - j < e) e = h - 1 - j;
            uint8_t *px = g_img_buf + ((size_t)j * w + i) * 4;
            if (e == 0) { px[0] = px[1] = px[2] = 20; px[3] = 150; }                 /* dark edge */
            else if (e < b) { px[0] = 250; px[1] = 245; px[2] = 225; px[3] = 235; }   /* light line */
        }
    gl1_overlay_rgba(g_img_buf, w, h, ix, iy);
}
