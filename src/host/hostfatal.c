/* See hostfatal.h */
#include "hostfatal.h"
#include "hidewin.h"
#include "datadir.h"
#include "../gfx/gl1.h"
#include "winlog.h"
#include "../runtime/win32.h"
#include "../runtime/saves.h"  /* rt_no_dialogs, the hooks */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#define TITLE "Final Fantasy Dimensions"
static SDL_Window *g_parent;

static void box_as(SDL_MessageBoxFlags kind, const char *title, const char *msg, SDL_Window *parent) {
    if (rt_no_boxes()) { fprintf(stderr, "dialog (FFD_NO_DIALOGS): %s: %s\n", title, msg); return; }
    rt_log("error box shown\n");
    if (SDL_IsMainThread()) SDL_ShowCursor();  /* (the pointer may be hidden over the game: mouseidle.h) */
    if (!SDL_ShowSimpleMessageBox(kind, title, msg, parent)) rt_log("error box: %s\n", SDL_GetError());
    else rt_log("error box closed\n");
}
static void box(const char *title, const char *msg, SDL_Window *parent) { box_as(SDL_MESSAGEBOX_ERROR, title, msg, parent); }
/* text, then the detail and where the log file is (Android: the folder is private, so the way to the settings row instead) */
static void compose(char *out, size_t n, const char *text, const char *detail) {
    char dir[1200];
    int o = snprintf(out, n, "%s", text);
    if (detail && *detail && o < (int)n) o += snprintf(out + o, n - (size_t)o, "\n\nDetails: %s", detail);
#ifdef __ANDROID__
    if (o < (int)n && winlog_folder(dir, sizeof dir, datadir_root()))
        snprintf(out + o, n - (size_t)o, "\n\nTo report it: start the game again, then Settings > Saves & Data > Save log file.");
#else
    if (o < (int)n && winlog_folder(dir, sizeof dir, datadir_root())) snprintf(out + o, n - (size_t)o, "\n\nThe log file last-run.txt has more:\n%s", dir);
#endif
}
static void error_hook(const char *title, const char *msg) { box(title, msg, g_parent); }
static void notice_hook(const char *title, const char *msg) { box_as(SDL_MESSAGEBOX_WARNING, title, msg, g_parent); }  /* a damaged save was hidden: the game goes on after OK */

/* a FATAL (rt_fatal, g32_fatal) on a thread of the game: handed to the main loop; when that does not come by (it may be waiting for this
 * very thread) the box is shown from here without a parent (not on macOS: its boxes always run on the main thread and would wait for ever) */
static char g_msg[2600];
static SDL_AtomicInt g_state;  /* 0 none, 1 waiting for the main loop, 2 the main loop has it */
static void fatal_hook(const char *detail) {
    char m[sizeof g_msg];
    compose(m, sizeof m, "The game ran into a problem it can't recover from and has to close.", detail);
    if (SDL_IsMainThread()) { box(TITLE, m, g_parent); return; }
    memcpy(g_msg, m, sizeof m);
    SDL_SetAtomicInt(&g_state, 1);
    for (int i = 0; i < 100 && SDL_GetAtomicInt(&g_state) == 1; i++) SDL_Delay(20);
    if (!SDL_CompareAndSwapAtomicInt(&g_state, 1, 0)) for (;;) SDL_Delay(1000);  /* the main loop shows it and ends the process */
#ifndef __APPLE__
    box(TITLE, m, NULL);
#endif
}
void host_fatal_poll(void) {
    if (gl1_gpu_lost()) {  /* the picture stood still while the game and its music went on (Fable C1) */
        const char *t = "The graphics driver stopped or was restarted, so nothing can be drawn any more. Start the game again. Your saves are not affected.";
        fprintf(stderr, "FATAL: graphics device lost\n");
        rt_fatal_end(t);
    }
    if (!SDL_GetAtomicInt(&g_state) || !SDL_CompareAndSwapAtomicInt(&g_state, 1, 2)) return;
    box(TITLE, g_msg, g_parent);
    fflush(stderr);
#ifdef _WIN32
    win32_log_drain(1000);
#endif
    saves_idle(2000);
    if (rt_no_boxes()) abort();  /* as rt_fatal_end */
    _exit(1);
}
void host_errors_init(void) { rt_error_hook = error_hook; rt_fatal_hook = fatal_hook; saves_notice_hook = notice_hook; }
void host_errors_window(SDL_Window *win) { g_parent = win; }
int host_start_failed(const char *text, const char *detail) {
    char m[2600];
    fprintf(stderr, "FATAL: %s%s%s\n", text, detail && *detail ? " " : "", detail ? detail : "");
    fflush(stderr);
#ifdef _WIN32
    win32_log_drain(1000);
#endif
    compose(m, sizeof m, text, detail);
    box(TITLE, m, g_parent);
    return 1;
}
