/* See touchq.h. */
#include "touchq.h"
#include <string.h>
#ifndef FFD_TOUCHQ_TEST  /* tools/ci/touchq-test.c */
#include "../runtime/runtime.h"
#endif
#include <stdlib.h>

typedef struct { int action; float x, y; } touch_ev_t;
static touch_ev_t g_q[256];
static int g_qn;
static uint64_t g_down_ms;
static int g_up_out;         /* the release went to the game, no press since */
static int g_game_down;     /* the game got a press (0) and no release (2) yet */
static float g_off;         /* BACKLOG #9 offset of the press the game holds (Fable N4: latched at the press, so a menu page that moves
                             * mid-gesture cannot split one press into two y frames) */

int (*touchq_filter)(int action, float x, float y);  /* 1 = taken by a host button on the game's page: the game never sees it */
void touchq_push(int action, float x, float y) {
    if (touchq_filter && touchq_filter(action, x, y)) return;
    if (action == 0) ctrlui_hide_pad(0);  /* a new press: the game's pad again (touchq_cancel) */
    if (action == 1 && g_qn > 64 && g_q[g_qn - 1].action == 1) { g_q[g_qn - 1] = (touch_ev_t){action, x, y}; return; }  /* the game stands still (it loads): only where the finger is last, so there is room for its release */
    if (g_qn < 256) g_q[g_qn++] = (touch_ev_t){action, x, y};
}
static void (*g_reset)(void);
static int g_reset_due;
void touchq_set_reset(void (*reset)(void)) { g_reset = reset; }
static int (*g_look)(void);
void touchq_set_look(int (*look)(void)) { g_look = look; }
static int look(void) { return g_look ? g_look() : 0; }
/* The game may not look for seconds (it loads). Waiting for it ends after LONGEST ms, and until it is seen to look again every event goes out after the 60 ms alone: else all the
 * taps made meanwhile would come one after the other when the load is over (M 12-31), and on the field each of them is the A key. Counted is how long the game is silent, not how
 * old an event is: at 63 ms a frame the second of two quick taps is older than that before the game has seen the first one go */
enum { LONGEST = 300 };
static int g_known;         /* look() after the last event that went out: another value now = the game has looked */
static int g_waits, g_blind;
static uint64_t g_wait_ms;
/* FFD_LOG_TOUCH=1: a line for each press, and for each release something waited for: when the game was seen to look at it (exact to one frame), or that it was not seen */
static int g_log = -1;
static struct { uint64_t press, up; int waited; } g_l;  /* when it went out; 0 = no line to come */
static void log_look(uint64_t now) {  /* before a flush sends anything */
    const int v = look();
    if (g_l.press && !(v & TOUCHQ_NEW)) { rt_log("touch: press at %llu ms: the game looked after %d ms\n", (unsigned long long)g_l.press, (int)(now - g_l.press)); g_l.press = 0; }
    if (g_l.up && !(v & TOUCHQ_HELD)) { if (g_l.waited) rt_log("touch: release at %llu ms: the game looked after %d ms, the next press waited for it\n", (unsigned long long)g_l.up, (int)(now - g_l.up)); g_l.up = 0; }
}
static void log_out(int action, uint64_t now) {  /* an event goes out now */
    if (action == 2 && g_l.press) rt_log("touch: press at %llu ms: not seen, let go after %d ms\n", (unsigned long long)g_l.press, (int)(now - g_l.press));
    if (action == 0 && g_l.up) rt_log("touch: release at %llu ms: not seen, the next press goes out after %d ms\n", (unsigned long long)g_l.up, (int)(now - g_l.up));
    if (action == 0) { g_l.press = now; g_l.up = 0; }
    if (action == 2) { g_l.press = 0; g_l.up = now; g_l.waited = 0; }
}
static int wait_for(int bit, uint64_t now) {
    if (g_blind || !(look() & bit)) return 0;
    if (!g_waits) { g_waits = 1; g_wait_ms = now; }
    if (now - g_wait_ms < LONGEST) { g_l.waited |= bit == TOUCHQ_HELD; return 1; }
    g_waits = 0; g_blind = 1;
    return 0;
}
void touchq_cancel(void) {
    g_qn = 0;  /* the gesture's queued events: none reaches the game */
    if (g_game_down) { g_reset_due = 1; ctrlui_hide_pad(1); }  /* the pad lingers ~3 s after the reset: not drawn until the next press */
    g_game_down = 0;
}

void touchq_flush(uint64_t now, void (*deliver)(int action, float x, float y)) {
    if (g_reset_due) {  /* touchq_cancel / touchq_clear: the press the game holds ends with no release */
        g_reset_due = 0; g_up_out = 0; g_l.press = g_l.up = 0;
        if (g_reset) g_reset();
        else { deliver(1, -10000.0f, -10000.0f); deliver(2, -10000.0f, -10000.0f); }  /* (no reset registered: the old way) */
        if (getenv("FFD_LOG_TOUCH")) rt_log("touch: reset (no release)\n");
    }
    if (look() != g_known) g_waits = g_blind = 0;
    if (g_log < 0) g_log = getenv("FFD_LOG_TOUCH") != NULL;
    if (g_log) log_look(now);
    int i = 0;
    for (; i < g_qn; i++) {
        touch_ev_t *e = &g_q[i];
        if (e->action == 2 && (wait_for(TOUCHQ_NEW, now) || now - g_down_ms < 60)) break;  /* keep the rest queued: the game has not seen the press yet */
        if (e->action == 0 && g_up_out && wait_for(TOUCHQ_HELD, now)) break;  /* .. nor the release of the tap before: two taps would be one long press */
        if (e->action == 0) { g_down_ms = now; g_game_down = 1; g_off = (float)padui_menu_off_touch(); }
        float off = g_game_down ? g_off : (float)padui_menu_off_touch();
        if (e->action != 1) g_up_out = e->action == 2;
        if (e->action == 2) g_game_down = 0;
        if (g_log && e->action != 1) log_out(e->action, now);
        deliver(e->action, e->x, e->y - off);  /* BACKLOG #9: the menu page is drawn that much lower */
    }
    g_known = look();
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
