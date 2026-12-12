/* 1.1.3 keyboard / gamepad input, phase (a) step 1 (docs/V113-CTRLUI.md section 3(a)).
 *  - Walking: replace hooks on JobsMenuSlidePad::CalcDir 0xedc2d / CalcSubDir 0xee4cd answer from the shared src/runtime/keys.c
 *    (keys_answer) while a direction key / the stick is held and no finger is on the pad (pad+0xb, 1.2.0 +0xf); otherwise the game runs.
 *  - Buttons, the stick and menus: the shared padui (below), which also feeds keys.c for walking.
 * Host side: main_win.c maps keys / pad buttons to PB_* (winopts.c, shared) and calls pad113_button / pad113_stick. */
#include "g32.h"
#include "../runtime/runtime.h"
#include "proto_game.h"

#include <string.h>

/* item A (12-11): buttons, the stick and the key words always go through the shared padui (src/runtime/padui.c), as on 1.2.0, whatever
 * controller_ui is: at off it gives the touch look full pad play (focus outline, A = tap the focused item); controller_ui only picks the look
 * (ctrlui_active(); the look hooks in cui_eng113.c). padui_tick runs from cui113_tick, padui_frame from cui113_frame. */
void pad113_button(int src, int b, int down) { padui_button(src, b, down); }
void pad113_stick(float x, float y) { padui_stick(x, y); }
void pad113_release_all(void) { padui_release_all(); }

/* CalcDir(float *mag) / CalcSubDir(): replace while keys.c has a direction and no finger is on the pad */
static int hk_calcdir(g32 *c, gaddr pc, void *user) {
    (void)pc;
    if (gld8(c->r[0] + 0xb)) return G32_HOOK_CONTINUE;  /* a finger is on the pad: the game's own answer */
    int dir, sub;
    float mag;
    if (!keys_answer((int)g32_clock_frame, &dir, &sub, &mag)) return G32_HOOK_CONTINUE;
    if (user == NULL) {  /* CalcDir */
        if (c->r[1]) { uint32_t u; memcpy(&u, &mag, 4); gst32(c->r[1], u); }
        c->r[0] = (uint32_t)dir;
    } else c->r[0] = (uint32_t)sub;
    return G32_HOOK_RETURN;
}

void pad113_install(void) {
    g32_hook_call(IMG32(0xedc2d), hk_calcdir, NULL, "JobsMenuSlidePad::CalcDir");
    g32_hook_call(IMG32(0xee4cd), hk_calcdir, (void *)1, "JobsMenuSlidePad::CalcSubDir");
}
