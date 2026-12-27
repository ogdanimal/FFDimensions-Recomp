/* See reopen.h: what Windows and Linux share. Compiled into both engines' copies of src/host: the 1.1.3 library only asks (reopen_request) and places its
 * window; its wish reaches the outermost main through the process environment (FFD_REOPEN_ASK, FFD_REOPEN_WIN), which both see. */
#if !defined(__APPLE__) && !defined(__ANDROID__)
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "../runtime/win32.h"
#include "reopen.h"
#include "datadir.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32  /* (the library has its own C runtime, whose getenv works on a copy) */
int reopen_env(const char *k, char *o, size_t n) { DWORD r = GetEnvironmentVariableA(k, o, (DWORD)n); if (!r || r >= n) { o[0] = 0; return 0; } return 1; }
static void env_set(const char *k, const char *v) { SetEnvironmentVariableA(k, v); }
#else
int reopen_env(const char *k, char *o, size_t n) { const char *e = getenv(k); snprintf(o, n, "%s", e ? e : ""); return o[0] != 0; }
static void env_set(const char *k, const char *v) { if (v) setenv(k, v, 1); else unsetenv(k); }
#endif
static SDL_Window *g_win;
static void (*g_quit)(void);
void reopen_host(SDL_Window *win, void (*quit)(void)) { g_win = win; g_quit = quit; }

/* ---- the window's place: "x y w h maximized"; w 0 = not a window that can be moved (fullscreen: only its display counts) */
void reopen_request(void) {
    SDL_Window *win = g_win;
    char t[96] = "";
    int x = 0, y = 0, w = 0, h = 0;
    const SDL_WindowFlags f = win ? SDL_GetWindowFlags(win) : 0;
    if (win && SDL_GetWindowPosition(win, &x, &y)) {
        if (!(f & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) SDL_GetWindowSize(win, &w, &h);
        snprintf(t, sizeof t, "%d %d %d %d %d", x, y, w, h, (f & SDL_WINDOW_MAXIMIZED) != 0);
        env_set("FFD_REOPEN_WIN", t);
    }
    char id[24];
    env_set("FFD_REOPEN_ASK", datadir_run_pending(id, sizeof id) ? "2" : "1");
#ifdef _WIN32
    AllowSetForegroundWindow(ASFW_ANY);  /* the new window may come to the front, as this one was */
#endif
    rt_log("reopen: the game closes and opens again (window %s)\n", win ? t : "none");
    if (g_quit) g_quit();
}
const char *reopen_failed(int ask) { return ask == 2 ? "Please open the game again. It starts in your run." : "Please open the game again. It starts in your normal game."; }
int reopen_again(void) { char t[8]; return reopen_env("FFD_REOPENED", t, sizeof t); }
void reopen_window(SDL_Window *win) {
    char t[96];
    int x, y, w, h, m;
    if (!reopen_again() || !reopen_env("FFD_REOPEN_WIN", t, sizeof t)) return;
    env_set("FFD_REOPEN_WIN", NULL);  /* once */
    if (sscanf(t, "%d %d %d %d %d", &x, &y, &w, &h, &m) != 5) return;
    if (w >= 200 && h >= 120) SDL_SetWindowSize(win, w, h);
    SDL_SetWindowPosition(win, x, y);
    if (m) SDL_MaximizeWindow(win);
    rt_log("reopen: the window is where it was (%s)\n", t);
}
char *reopen_test_args(int k) {
    static char t[8192];
    if (!test_getenv("FFD_TEST_REOPEN_ARGS") || !reopen_env("FFD_TEST_REOPEN_ARGS", t, sizeof t)) return NULL;
    char *p = t;
    for (; k > 1 && p; k--) { p = strstr(p, "||"); if (p) p += 2; }
    if (!p || !*p) return NULL;
    char *e = strstr(p, "||");
    if (e) *e = 0;
    return p;
}
void reopen_frame(SDL_Window *win) {
    {   /* TEST FFD_TEST_MOVE_AT=MS:AGAIN:FOLDER: the data folder moves to FOLDER from the running game (as the settings page does it: by THIS
         * module's copy of datadir.c), then the game ends, or with AGAIN 1 opens again by itself. For the data folder's lock (tools/smoke/one-window.sh) */
        static int mv;  /* 0 not yet, 1 moving, 2 over */
        const char *m = mv < 2 ? test_getenv("FFD_TEST_MOVE_AT") : NULL;
        int at = 0, again = 0, used = 0;
        if (m && !reopen_again() && sscanf(m, "%d:%d:%n", &at, &again, &used) >= 2 && used) {
            if (!mv && SDL_GetTicks() >= (Uint64)at) { mv = 1; datadir_move_start(m + used); }
            if (mv == 1) {
                char msg[1400];
                const int st = datadir_move_status(NULL, msg, sizeof msg);
                if (st == DM_DONE || st == DM_FAILED) {
                    mv = 2;
                    rt_log("reopen: test move: %s: %s\n", st == DM_DONE ? "done" : "failed", msg);
                    if (again && st == DM_DONE) reopen_request(); else if (g_quit) g_quit();
                }
            }
        } else mv = 2;
    }
    static int asked;
    const char *e = asked ? NULL : test_getenv("FFD_TEST_REOPEN");
    int ms = 0, n = 0;
    char t[16];
    (void)win;
    if (!e || sscanf(e, "%d:%d", &ms, &n) != 2 || SDL_GetTicks() < (Uint64)ms) return;
    asked = 1;
    if ((reopen_env("FFD_REOPENED", t, sizeof t) ? atoi(t) : 0) < n) reopen_request();
}
#endif
