/* Controller UI state (docs/CONTROLLER-UI.md step 1): is the controller presentation active, and which button glyph set.
 * Pure state; nothing is drawn from it yet. The host feeds the settings (ctrlui_configure) and the pad's type, padui feeds
 * the last input. Auto: active after a pad / keyboard press, inactive after a mouse or touch use (it starts inactive). */
#include "runtime.h"

#include <stdlib.h>

int g_cui_on;
int g_ws_hint_inset;                      /* wsaxis.h: the window's bottom inset under the hint line (host/promptbar.c sets it) */                             /* mode != off: the generator's controller-UI hooks (ctrlui_hooks.c) run */
static int g_mode = CTRLUI_OFF;
static int g_glyph_setting;               /* 0 auto, else style + 1 */
static int g_last_pointer = 1;            /* last input was mouse/touch (start: the touch look) */
static int g_last_keyboard;               /* last press was a keyboard key (else a pad) */
static int g_pad_style = CTRLUI_XBOX;     /* the pad that sent the last button */
static int g_logged_active = -1, g_logged_style = -1;

int ctrlui_active(void) {
    return g_mode == CTRLUI_ON || (g_mode == CTRLUI_AUTO && !g_last_pointer);
}

int ctrlui_glyph_style(void) {
    if (g_glyph_setting) return g_glyph_setting - 1;
    return g_last_keyboard ? CTRLUI_KEYBOARD : g_pad_style;
}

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

void ctrlui_configure(int mode, int glyph_setting) {
    g_mode = mode < CTRLUI_OFF || mode > CTRLUI_ON ? CTRLUI_OFF : mode;
    g_cui_on = g_mode != CTRLUI_OFF;
    g_glyph_setting = glyph_setting < 0 || glyph_setting > 4 ? 0 : glyph_setting;
    changed();
}

void ctrlui_set_pad_type(int style) {
    g_pad_style = style >= CTRLUI_XBOX && style <= CTRLUI_KEYBOARD ? style : CTRLUI_XBOX;
    changed();
}

void ctrlui_input(int src) {
    g_last_pointer = 0;
    g_last_keyboard = src == KEYS_KEYBOARD;
    changed();
}

void ctrlui_input_pointer(void) {
    g_last_pointer = 1;
    changed();
}
