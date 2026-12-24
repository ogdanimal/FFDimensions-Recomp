/* See touchq.h. */
#include "touchq.h"
#include <string.h>
#include "../runtime/runtime.h"
#include <stdlib.h>

typedef struct { int action; float x, y; } touch_ev_t;
static touch_ev_t g_q[256];
static int g_qn;
static uint64_t g_down_ms;
static int g_game_down;     /* the game got a press (0) and no release (2) yet */
static float g_off;         /* BACKLOG #9 offset of the press the game holds (Fable N4: latched at the press, so a menu page that moves
                             * mid-gesture cannot split one press into two y frames) */

int (*touchq_filter)(int action, float x, float y);  /* 1 = taken by a host button on the game's page: the game never sees it */
void touchq_push(int action, float x, float y) {
    if (touchq_filter && touchq_filter(action, x, y)) return;
    if (action == 0) ctrlui_hide_pad(0);  /* a new press: the game's pad again (touchq_cancel) */
    if (g_qn < 256) g_q[g_qn++] = (touch_ev_t){action, x, y};
}
static void (*g_reset)(void);
static int g_reset_due;
void touchq_set_reset(void (*reset)(void)) { g_reset = reset; }
void touchq_cancel(void) {
    g_qn = 0;  /* the gesture's queued events: none reaches the game */
    if (g_game_down) { g_reset_due = 1; ctrlui_hide_pad(1); }  /* the pad lingers ~3 s after the reset: not drawn until the next press */
    g_game_down = 0;
}

void touchq_flush(uint64_t now, void (*deliver)(int action, float x, float y)) {
    if (g_reset_due) {  /* touchq_cancel / touchq_clear: the press the game holds ends with no release */
        g_reset_due = 0;
        if (g_reset) g_reset();
        else { deliver(1, -10000.0f, -10000.0f); deliver(2, -10000.0f, -10000.0f); }  /* (no reset registered: the old way) */
        if (getenv("FFD_LOG_TOUCH")) rt_log("touch: reset (no release)\n");
    }
    int i = 0;
    for (; i < g_qn; i++) {
        touch_ev_t *e = &g_q[i];
        if (e->action == 2 && now - g_down_ms < 60) break;  /* keep the rest queued */
        if (e->action == 0) { g_down_ms = now; g_game_down = 1; g_off = (float)padui_menu_off_touch(); }
        float off = g_game_down ? g_off : (float)padui_menu_off_touch();
        if (e->action == 2) g_game_down = 0;
        deliver(e->action, e->x, e->y - off);  /* BACKLOG #9: the menu page is drawn that much lower */
    }
    memmove(g_q, g_q + i, (size_t)(g_qn - i) * sizeof g_q[0]);
    g_qn -= i;
}

/* drop what came in while paused, but never strand a press the game already got (12-11, RP5 real touch: the two-finger hold queued the
 * first finger's release just as the menu paused the game, the clear at resume dropped it, and the game kept the press: virtual d-pad
 * up, the next tap swallowed). Since 12-20 the press ends with the game's resetTouch, not a release (a release is the A key on the field) */
void touchq_clear(void) {
    g_qn = 0;
    if (g_game_down) g_reset_due = 1;  /* ended with the game's resetTouch at the next flush (touchq_cancel), not a release (= the A key) */
    g_game_down = 0;
}
