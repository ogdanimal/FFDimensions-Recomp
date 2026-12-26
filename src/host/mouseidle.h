/* The mouse pointer goes away over the game's window after MOUSE_IDLE_MS without a movement, a click or a turn of the wheel, and is
 * back at once with the next one (owner 12-25, 0.9.3). All of it is here. A loop that shows the game's window calls
 *   mouse_idle_tick(window)   once a turn (host/main_sdl.c, v113/main_win.c)
 *   mouse_idle_end()          when it ends
 * and nothing else: the events are read by a watch (SDL_AddEventWatch), which sees each one as it enters SDL's queue, whoever takes it out
 * later. So no event is swallowed (the click that brings the pointer back is a normal click), a loop that only waits for a system dialog
 * and throws its events away loses nothing for us, and a held button is never left over.
 * Rules: only over our window while it is the one in front (elsewhere the pointer is shown as usual: SDL hides it for our window alone);
 * never while a button is held (a drag, a slider); a motion event without a change of place does not wake it (some systems send one when
 * a window changes or when the pointer is shown or hidden); a touch's made-up mouse does not count. The moment our window stops being
 * the one in front or the pointer leaves it (a system dialog, another program) the watch shows the pointer, also while our loop stands
 * still inside a dialog. Where a dialog blocks without anybody reading our events (Linux message boxes), its caller shows the pointer
 * first: SDL_ShowCursor(), nothing more, since no state of ours says "hidden": SDL's own flag is asked. Not on Android.
 * TEST FFD_TEST_MOUSE=<ms>[,real] (test builds): the time is <ms>, and every change is a log line "mouse: hidden (why) at T ms" /
 * "mouse: shown (why) at T ms", every button "mouse: button down|up at T ms", first "mouse: watching". Without ",real" the pointer counts as over the window in
 * front (a hidden test window never is). Made-up events: the keys move-X-Y, click-X-Y, drag-X0-Y0-X1-Y1 of both hosts. No test moves
 * the real pointer: nothing here ever places it. */
#ifndef FFD_MOUSEIDLE_H
#define FFD_MOUSEIDLE_H
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include "../runtime/testhooks.h"

enum { MOUSE_IDLE_MS = 5000 };
static struct { Uint64 last; float x, y; unsigned held; SDL_WindowID id; int have, on, log, forced, ms; } g_mouse_idle;

static void mouse_idle_set(int show, const char *why) {
#ifndef __ANDROID__
    if (show == (SDL_CursorVisible() ? 1 : 0)) return;
    if (show) SDL_ShowCursor(); else SDL_HideCursor();
    if (g_mouse_idle.log) SDL_Log("mouse: %s (%s) at %llu ms", show ? "shown" : "hidden", why, (unsigned long long)SDL_GetTicks());
#else
    (void)show; (void)why;
#endif
}
static void mouse_idle_wake(const char *why) { g_mouse_idle.last = SDL_GetTicks(); if (SDL_IsMainThread()) mouse_idle_set(1, why); }
static bool SDLCALL mouse_idle_watch(void *user, SDL_Event *ev) {
    (void)user;
    const SDL_WindowID id = g_mouse_idle.id;
    switch (ev->type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (ev->motion.which == SDL_TOUCH_MOUSEID || ev->motion.windowID != id) break;
        if (g_mouse_idle.have && ev->motion.x == g_mouse_idle.x && ev->motion.y == g_mouse_idle.y) break;  /* no change of place: not a movement */
        g_mouse_idle.have = 1; g_mouse_idle.x = ev->motion.x; g_mouse_idle.y = ev->motion.y;
        mouse_idle_wake("a movement");
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (ev->button.which == SDL_TOUCH_MOUSEID || ev->button.windowID != id) break;
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN) g_mouse_idle.held |= 1u << (ev->button.button & 31); else g_mouse_idle.held &= ~(1u << (ev->button.button & 31));
        g_mouse_idle.have = 1; g_mouse_idle.x = ev->button.x; g_mouse_idle.y = ev->button.y;
        if (g_mouse_idle.log) SDL_Log("mouse: button %s at %llu ms", ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? "down" : "up", (unsigned long long)SDL_GetTicks());
        mouse_idle_wake("a click");
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (ev->wheel.which != SDL_TOUCH_MOUSEID && ev->wheel.windowID == id) mouse_idle_wake("the wheel");
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (ev->window.windowID != id) break;
        g_mouse_idle.held = 0;  /* (a button let go elsewhere is not told to us) */
        if (!g_mouse_idle.forced) mouse_idle_wake(ev->type == SDL_EVENT_WINDOW_FOCUS_LOST ? "our window is not in front" : "left the window");
        break;
    default: break;
    }
    return true;
}
static void mouse_idle_tick(SDL_Window *win) {
    if (!win) return;
    if (!g_mouse_idle.on) {
        const char *t = test_getenv("FFD_TEST_MOUSE");
        g_mouse_idle.on = 1; g_mouse_idle.ms = MOUSE_IDLE_MS; g_mouse_idle.id = SDL_GetWindowID(win); g_mouse_idle.last = SDL_GetTicks();
        if (t) { g_mouse_idle.log = 1; g_mouse_idle.forced = !strstr(t, ",real"); if (atoi(t) > 0) g_mouse_idle.ms = atoi(t); }
        SDL_AddEventWatch(mouse_idle_watch, NULL);
        if (g_mouse_idle.log) SDL_Log("mouse: watching, %d ms, over the window: %s", g_mouse_idle.ms, g_mouse_idle.forced ? "always (the test)" : "as it is");
    }
    const SDL_WindowFlags fl = SDL_GetWindowFlags(win);
    if (!g_mouse_idle.forced && !((fl & SDL_WINDOW_MOUSE_FOCUS) && (fl & SDL_WINDOW_INPUT_FOCUS))) { mouse_idle_wake("not over the window in front"); return; }
    if (g_mouse_idle.held) { g_mouse_idle.last = SDL_GetTicks(); return; }
    if (SDL_GetTicks() - g_mouse_idle.last >= (Uint64)g_mouse_idle.ms) mouse_idle_set(0, "no movement");
}
static void mouse_idle_end(void) {
    if (!g_mouse_idle.on) return;
    SDL_RemoveEventWatch(mouse_idle_watch, NULL);
    g_mouse_idle.on = 0;
    mouse_idle_set(1, "the end");
}
#endif
