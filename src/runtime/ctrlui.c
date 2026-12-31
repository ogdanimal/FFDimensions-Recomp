/* Controller UI state (docs/CONTROLLER-UI.md step 1): is the controller presentation active, and which button glyph set.
 * Pure state; nothing is drawn from it yet. The host feeds the settings (ctrlui_configure) and the pad's type, padui feeds
 * the last input. Auto: active after a pad / keyboard press, inactive after a mouse or touch use (it starts inactive). */
#include "runtime.h"

#include <stdlib.h>

int g_cui_on;
/* owner 12-14 (v0.1.5, BACKLOG #15; ORCH: option A): controller_ui=off runs the controller-UI hooks only while a pad / key is in use
 * (padui: any press sets it, a touch / click clears it), so the game's hand follows the pad on touch-only pages; touch-only play in
 * off stays the original path (g_cui_on 0). ctrlui_active() stays 0 in off: the hooks take their touch-look paths. */
static int g_off_pad, g_off_shift, g_pad_hidden, g_host_pad;
static int g_own_map, g_on_page;
int g_ws_side_inset;  /* wsaxis.h ws_win_dx: the window's larger side inset (a notch), drawing pixels (host/winopts.c winopts_safe_insets sets both) */
int g_ws_hint_inset;                      /* wsaxis.h: the window's bottom inset under the hint line */                             /* mode != off: the generator's controller-UI hooks (ctrlui_hooks.c) run */
static int g_mode = CTRLUI_OFF;
static int g_glyph_setting;               /* 0 auto, else style + 1 */
static int g_last_pointer = 1;            /* last input was mouse/touch (start: the touch look) */
static int g_last_keyboard;               /* last press was a keyboard key (else a pad) */
static int g_pad_style = CTRLUI_XBOX;     /* the pad that sent the last button */
static int g_logged_active = -1, g_logged_style = -1;

/* owner 12-15 (playtest 7e47df2): a live switch (auto: mouse / touch <-> pad) in the middle of a battle left the controller look's battle
 * layout half applied: the look writes positions into the game's own widgets (lists moved into the band, the name tab, ...) and only a
 * new build puts them back, while the window fills follow the live look (a stretched blue fill, a missing enemy window, the spoils too).
 * So in a battle (and, padui decides, on every screen but the free field / world map: menus, shops, choices, saves, the title) the look
 * does not go back to touch: padui holds it until the player is on the field again (ctrlui_hold), and a switch to touch made there shows then, as a page built in one look keeps it (ctrlui_w.c) and an open message keeps
 * its size (pixel-perfect). The Config page holds both ways (its touch layout has a "Control" row the controller look leaves out, and a
 * live switch kept it; padui plays the touch page with the pad through its touch zones). Elsewhere touch -> pad does switch at once (the controller look's hooks rebuild what they move, checked on the command
 * menu, lists and spoils; held in touch a pad press had no visible cursor). A click in the held controller look hits the moved widgets
 * where they are drawn. */
static void changed(void);
static int g_hold = 0, g_held;
static int live_active(void) { return g_mode == CTRLUI_ON || (g_mode == CTRLUI_AUTO && !g_last_pointer); }
/* owner 12-24 (Buttons in battle = All): every battle in the controller look, whatever controller_ui says, so that the on-screen A/B/X/Y do not lie
 * on the game's commands. Kept until the battle is over: going back to touch inside one leaves its layout half applied (above) */
static int g_battle_all, g_forced;
int ctrlui_active(void) { return g_forced ? 1 : g_hold ? g_held : live_active(); }
/* owner 12-20 (M's RP5 item 5, option b): the F1 settings menu's own layout follows the last input everywhere; the game keeps its hold */
int ctrlui_live_active(void) { return live_active(); }
void ctrlui_hold(int on) {  /* 0 follow the input, 1 hold (a pad press still switches to the controller look), 2 hold both ways */
    if (on < 0 || on > 2) on = 1;
    if (on == g_hold) return;
    if (on && !g_hold) g_held = live_active();  /* latch only when a hold starts: 1 <-> 2 (menu <-> Config page) keeps the held look (Fable S1 12-15) */
    g_hold = on;
    if (live_active() != g_held) rt_log("ctrlui: look %s (%s), frame %d\n", on ? "held" : "released", g_held ? "controller" : "touch", g_hook_frame);
    changed();
}

int ctrlui_glyph_style(void) {
    if (g_glyph_setting) return g_glyph_setting - 1;
    return g_last_keyboard ? CTRLUI_KEYBOARD : g_pad_style;
}

int ctrlui_pad_style(void) { return g_glyph_setting ? g_glyph_setting - 1 : g_pad_style; }

/* one log line whenever the effective answers change (tests read it; FFD_CTRLUI_LOG=0 silences it) */
static void changed(void) {
    static const char *const st[] = {"xbox", "playstation", "nintendo", "keyboard"};
    static int quiet = -1;
    if (quiet < 0) { const char *e = getenv("FFD_CTRLUI_LOG"); quiet = e && e[0] == '0'; }
    int a = ctrlui_active(), s = ctrlui_glyph_style();
    if (a == g_logged_active && s == g_logged_style) return;
    g_logged_active = a;
    g_logged_style = s;
    if (!quiet) rt_log("ctrlui: active %d, glyphs %s (mode %d, frame %d)\n", a, st[s], g_mode, g_hook_frame);
}

static void hooks_on(void) { g_cui_on = g_mode != CTRLUI_OFF || g_off_pad || g_off_shift || g_pad_hidden || g_host_pad || g_battle_all || g_forced || g_own_map || g_on_page; }

void ctrlui_configure(int mode, int glyph_setting) {
    int was = g_mode;
    g_mode = mode < CTRLUI_OFF || mode > CTRLUI_ON ? CTRLUI_OFF : mode;
    if (g_hold && g_mode != was) g_held = live_active();  /* Fable N2: a mode chosen in F1 applies to a held screen too (Off = touch at once) */
    hooks_on();
    g_glyph_setting = glyph_setting < 0 || glyph_setting > 4 ? 0 : glyph_setting;
    changed();
}

void ctrlui_set_pad_type(int style) {
    g_pad_style = style >= CTRLUI_XBOX && style <= CTRLUI_KEYBOARD ? style : CTRLUI_XBOX;
    changed();
}

void ctrlui_battle_all(int on) {
    g_battle_all = on != 0;
    hooks_on();
}
int ctrlui_battle_all_on(void) { return g_battle_all; }
void ctrlui_in_battle(int on) {
    int f = on && (g_forced || g_battle_all);
    if (f == g_forced) return;
    g_forced = f;
    hooks_on();
    changed();
}

void ctrlui_input(int src) {
    g_last_pointer = 0;
    if (g_hold == 1 && live_active()) g_held = 1;  /* a held screen may still switch to the controller look (above) */
    g_last_keyboard = src == KEYS_KEYBOARD;
    changed();
}

void ctrlui_off_pad(int on) {
    on = on != 0;
    if (on == g_off_pad) return;
    g_off_pad = on;
    hooks_on();
    if (g_mode == CTRLUI_OFF) rt_log("ctrlui: off + pad %s (frame %d)\n", on ? "in use: hooks on" : "released: hooks off", g_hook_frame);
}
/* M's RP5 recheck 2 (12-20): the two-finger hold ends the game's press with resetTouch (touchq_cancel), but the field's slide pad stays
 * drawn ~1.8 s and then fades over ~1.1 s, so the menu (which pauses the game 150 ms later) kept it in its backdrop and Preview. From the
 * cancel to the next press handed to the game the pad is not drawn (rt_ctrlui 0x419458); the hooks run for it with controller_ui=off too. */
void ctrlui_hide_pad(int on) {
    on = on != 0;
    if (on == g_pad_hidden) return;
    g_pad_hidden = on;
    hooks_on();
}
int ctrlui_pad_hidden(void) { return g_pad_hidden; }
/* M 12-22: Android's on-screen gamepad is shown. Its shoulder row lies over the field's own Menu and Save buttons (touch look, every size), and
 * its START opens the same menu: they are not drawn then, as in the controller look (rt_ctrlui 0x3ac178) */
void ctrlui_host_pad(int on) {
    on = on != 0;
    if (on == g_host_pad) return;
    g_host_pad = on;
    hooks_on();
}
int ctrlui_host_pad_on(void) { return g_host_pad; }
/* owner 12-28: the Map button of the touch look can be moved (Android's layout editor). On the world map the host's stands for the game's then */
void ctrlui_own_map(int on) {
    on = on != 0;
    if (on == g_own_map) return;
    g_own_map = on;
    hooks_on();
}
int ctrlui_own_map_on(void) { return g_own_map; }
void ctrlui_on_page(int on) {  /* the Equipment page: its question (equipask.c) comes in every look, also with controller_ui=off */
    on = on != 0;
    if (on == g_on_page) return;
    g_on_page = on;
    hooks_on();
}
/* 0.9.2 "Buttons in menus" (owner 12-25): the setting (0 Auto, 1 All), and where Android's row of on-screen buttons begins under a menu page */
static int g_menus_all;
static float g_host_row;
void ctrlui_menus_all(int on) { g_menus_all = on != 0; }
int ctrlui_menus_all_on(void) { return g_menus_all; }
void ctrlui_host_row(float left) { g_host_row = left > 0.0f && left < 1.0f ? left : 0.0f; }
float ctrlui_host_row_left(void) { return g_host_pad ? g_host_row : 0.0f; }
int ctrlui_off_pad_on(void) { return g_mode == CTRLUI_OFF && !g_forced && (g_off_pad || g_off_shift); }
/* controller_ui=off, and the picture has a margin above and below the 384 units (Pixel-perfect at most sizes, Fit in a 4:3 / 16:10 window): the battle
 * windows are drawn lower there, and the target hand has to be taken back up (ctrlui_hooks.c target_hand), so the hooks run as they do in the touch look
 * of auto. Without the margin off stays the original path (M 12-17: the hand far below the target after a tap). */
void ctrlui_off_shift(int on) {
    on = on != 0;
    if (on == g_off_shift) return;
    g_off_shift = on;
    hooks_on();
}

int ctrlui_by_pointer(void) { return g_last_pointer; }
void ctrlui_input_pointer(void) {
    g_last_pointer = 1;
    changed();
}
