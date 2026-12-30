/* reopen.h on macOS: the process replaces itself (execve) with a new start of its own program file: the same process id, so one Dock icon, the app
 * stays in front, and a start from a terminal keeps it. M 12-23, docs/orch/RIFTS-REOPEN-M.md. Compiled into both engines' copies of src/host: the
 * 1.1.3 one only asks and places its window; its wish reaches the outermost main through the environment. */
#ifdef __APPLE__
#include "reopen.h"
#include "datadir.h"
#include "winlog.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include "../runtime/saves.h"  /* rt_no_boxes */
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <crt_externs.h>
#include <errno.h>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int update_mac_hand(char *env, size_t n);  /* update_mac.c */
static char **g_argv, **g_env, g_cwd[4096];  /* as the start came: this process adds its own (FFD_GAME_VERSION, FFD_DATADIR_RUN ...) */
static SDL_Window *g_win;
static void (*g_quit)(void);

int reopen_env(const char *k, char *o, size_t n) { const char *e = getenv(k); snprintf(o, n, "%s", e ? e : ""); return o[0] != 0; }
const char *reopen_failed(int ask) { return ask == 2 ? "Please open the game again. It starts in your run." : "Please open the game again. It starts in your normal game."; }
int reopen_again(void) { char t[16]; return reopen_env("FFD_REOPENED", t, sizeof t); }
/* After a crash macOS asks at the next start whether to open the app's windows again, and the game waits behind that box (M 12-23). It has nothing to
 * restore: no question. For this process only (registerDefaults), nothing is written to the player's preferences */
static void no_restore_box(void) {
    const void *k[] = {CFSTR("ApplePersistenceIgnoreState")}, *v[] = {kCFBooleanTrue};
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    id u = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSUserDefaults"), sel_registerName("standardUserDefaults"));
    if (u && d) ((void (*)(id, SEL, CFDictionaryRef))objc_msgSend)(u, sel_registerName("registerDefaults:"), d);
    if (d) CFRelease(d);
}
int reopen_begin(int argc, char **argv) {
    no_restore_box();
    char **env = *_NSGetEnviron(), t[96];
    int n = 0, full = 0;
    while (env && env[n]) n++;
    g_env = calloc((size_t)n + 4, sizeof *g_env);
    g_argv = calloc((size_t)argc + 1, sizeof *g_argv);
    if (!g_env || !g_argv) { g_env = NULL; return -1; }
    for (int i = 0, k = 0; i < n; i++) if (strncmp(env[i], "FFD_REOPEN", 10) && (strncmp(env[i], "FFD_UPDATE", 10) || !strncmp(env[i], "FFD_UPDATE_TEST", 15)) && (g_env[k] = strdup(env[i]))) k++;  /* (FFD_REOPENED too; the updater's test switches stay) */
    for (int i = 0; i < argc; i++) if (!(g_argv[i] = strdup(argv[i]))) { g_env = NULL; return -1; }
    if (!getcwd(g_cwd, sizeof g_cwd)) g_cwd[0] = 0;
    /* fullscreen: macOS slides the old window's space away when the old program is gone (0.3 s). A new window that asks for a space of its own
     * meanwhile is not heard, SDL waits for the answer for ever, and the game stays a black window (M 12-23). So: wait first, without a window */
    if (reopen_again() && reopen_env("FFD_REOPEN_WIN", t, sizeof t) && sscanf(t, "%*d %*d %*d %*d %*d %d", &full) == 1 && full) usleep(1000 * 1000);
    return -1;
}

static int usable(const char *p) {
    struct stat st;
    return p[0] && stat(p, &st) == 0 && S_ISREG(st.st_mode) && access(p, X_OK) == 0;
}
static int program(char *out, uint32_t n) {  /* 1 = the file to start */
    uint32_t c = n;
    if (_NSGetExecutablePath(out, &c) == 0 && usable(out)) return 1;
    out[0] = 0;  /* the app was renamed or moved while it runs: the system knows where to. In the Trash it is not opened again */
    return proc_pidpath(getpid(), out, n) > 0 && !strstr(out, "/.Trash/") && usable(out);
}
int reopen_possible(void) {
    char p[PROC_PIDPATHINFO_MAXSIZE];
    return program(p, sizeof p);
}

/* the window's place: "x y w h maximized fullscreen"; w 0 = not a window that can be moved (its display counts) */
void reopen_host(SDL_Window *win, void (*quit)(void)) { g_win = win; g_quit = quit; }
/* leaving fullscreen below is ours, not the player's: winopts_system_fullscreen would save "windowed" as their setting (M 12-23, 1.1.3) */
static bool SDLCALL not_the_player(void *u, SDL_Event *e) { (void)u; return e->type != SDL_EVENT_WINDOW_LEAVE_FULLSCREEN; }
void reopen_request(void) {
    char t[96] = "";
    int x = 0, y = 0, w = 0, h = 0;
    const int full = g_win && (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN);
    /* the process stays the same one, and macOS keeps its fullscreen space: the new window would be born in it, and asking for fullscreen would then
     * switch it OFF: a small window (M 12-23, every time). So leave fullscreen first */
    if (full) { SDL_SetEventFilter(not_the_player, NULL); SDL_SetWindowFullscreen(g_win, false); SDL_SyncWindow(g_win); }
    const SDL_WindowFlags f = g_win ? SDL_GetWindowFlags(g_win) : 0;
    if (g_win && SDL_GetWindowPosition(g_win, &x, &y)) {
        if (!(f & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) SDL_GetWindowSize(g_win, &w, &h);
        snprintf(t, sizeof t, "%d %d %d %d %d %d", x, y, w, h, (f & SDL_WINDOW_MAXIMIZED) != 0, full);
        setenv("FFD_REOPEN_WIN", t, 1);
    }
    char id[128];
    setenv("FFD_REOPEN_ASK", datadir_run_pending(id, sizeof id) ? "2" : "1", 1);  /* 2 = a run plays next */
    rt_log("reopen: the game closes and opens again (window %s)\n", t[0] ? t : "none");
    if (g_quit) g_quit();
}
void reopen_window(SDL_Window *win) {
    char t[96];
    int x, y, w, h, m;
    if (!reopen_again() || !reopen_env("FFD_REOPEN_WIN", t, sizeof t)) return;
    unsetenv("FFD_REOPEN_WIN");  /* once */
    if (sscanf(t, "%d %d %d %d %d", &x, &y, &w, &h, &m) != 5) return;
    if (w >= 200 && h >= 120) SDL_SetWindowSize(win, w, h);
    SDL_SetWindowPosition(win, x, y);
    if (m) SDL_MaximizeWindow(win);
    rt_log("reopen: the window is where it was (%s)\n", t);
}

char *reopen_test_args(int k) {
    static char t[8192];
    const char *e = test_getenv("FFD_TEST_REOPEN_ARGS");
    if (!e) return NULL;
    snprintf(t, sizeof t, "%s", e);
    char *p = t;
    for (; k > 1 && p; k--) { p = strstr(p, "||"); if (p) p += 2; }
    if (!p || !*p) return NULL;
    char *q = strstr(p, "||");
    if (q) *q = 0;
    return p;
}
int reopen_now(int rc) {
    static char win[120], again[40], words[60], p[PROC_PIDPATHINFO_MAXSIZE], *ta[512];
    char t[96];
    if (!reopen_env("FFD_REOPEN_ASK", t, sizeof t)) return rc;
    const char *msg = reopen_failed(atoi(t));
    unsetenv("FFD_REOPEN_ASK");
    int err = ENOENT;
    if (g_env && !test_getenv("FFD_TEST_REOPEN_FAIL") && program(p, sizeof p)) {
        int n = 0;
        while (g_env[n]) n++;
        if (reopen_env("FFD_REOPEN_WIN", t, sizeof t)) { snprintf(win, sizeof win, "FFD_REOPEN_WIN=%s", t); g_env[n++] = win; }
        const int k = (reopen_env("FFD_REOPENED", t, sizeof t) ? atoi(t) : 0) + 1;
        snprintf(again, sizeof again, "FFD_REOPENED=%d", k);
        g_env[n++] = again;
        const int pipe = update_mac_hand(words, sizeof words);  /* an update: the guard of the old version listens to what we become */
        if (pipe >= 0) g_env[n] = words;
        char **av = g_argv, *a = reopen_test_args(k);
        if (a) {
            int i = 0;
            ta[i++] = g_argv[0];
            for (char *q = strtok(a, " "); q && i < 511; q = strtok(NULL, " ")) ta[i++] = q;
            av = ta;
        }
        rt_log("reopen: a new start\n");
        winlog_drain(1000);
        fflush(NULL);
        if (g_cwd[0] && chdir(g_cwd)) {}
        for (int fd = 3, m = getdtablesize(); fd < m && fd < 4096; fd++) fcntl(fd, F_SETFD, fd == pipe ? 0 : FD_CLOEXEC);  /* nothing of this start stays open */
        execve(p, av, g_env);
        err = errno;
    }
    rt_log("reopen: failed (%s)\n", strerror(err));
    winlog_drain(1000);
    if (rt_no_boxes()) fprintf(stderr, "dialog (FFD_NO_DIALOGS): %s\n", msg);
    else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Final Fantasy Dimensions", msg, NULL);
    return rc;
}
void reopen_frame(SDL_Window *win) {
    static int asked;
    const char *e = asked ? NULL : test_getenv("FFD_TEST_REOPEN");
    int ms = 0, n = 0;
    char t[16];
    (void)win;
    if (!e || sscanf(e, "%d:%d", &ms, &n) != 2 || SDL_GetTicks() < (Uint64)ms) return;
    asked = 1;
    if ((reopen_env("FFD_REOPENED", t, sizeof t) ? atoi(t) : 0) >= n) return;
    if (reopen_possible()) reopen_request(); else rt_log("reopen: not possible\n");
}
#endif
